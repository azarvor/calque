#include "studio.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

static int separator(char c)
{
#ifdef _WIN32
    return c == '/' || c == '\\';
#else
    return c == '/';
#endif
}

int cq_priv_join(char *path, const char *folder, const char *name)
{
    size_t n = strlen(folder);
    size_t m = strlen(name);
    if (!n || n >= CQ_PATH || m >= CQ_PATH)
        return CQ_INVALID;
    int slash = !separator(folder[n - 1]);
    if (n + m + (unsigned)slash >= CQ_PATH)
        return CQ_LIMIT;
    (void)memmove(path, folder, n);
    if (slash)
        path[n++] = '/';
    (void)memmove(path + n, name, m + 1);
    return CQ_OK;
}

void cq_priv_parent(char *path)
{
    int n = (int)strlen(path);
    int base = 1;
#ifdef _WIN32
    if (n >= 3 && path[1] == ':' && separator(path[2]))
        base = 3;
#endif
    for (; n > base && separator(path[n - 1]); --n)
        continue;
    for (; n > base && !separator(path[n - 1]); --n)
        continue;
    if (n > base)
        --n;
    if (n == 1 && !separator(path[0]))
        path[0] = '.';
    if (n > 0)
        path[n] = '\0';
}

static int allow(const CqBrowser *b, const char *name)
{
    if (b->intent == CQ_BATCH_FOLDER)
        return 0;
    CqFormat format = cq_priv_format(name);
    if (b->intent == CQ_LOAD_IMAGE || b->intent == CQ_IMPORT_LABELS ||
        b->intent == CQ_BATCH_INPUT)
        return format >= CQ_FMT_PNG && format <= CQ_FMT_ICO;
    const char *ext = strrchr(name, '.');
    if (!ext)
        return 0;
    if (b->intent == CQ_LOAD_LANGUAGE)
        return cq_priv_equal(ext, ".lang");
    if (b->intent == CQ_SAVE_SETTINGS || b->intent == CQ_LOAD_SETTINGS)
        return cq_priv_equal(ext, ".cq") || cq_priv_equal(ext, ".ini");
    if (b->intent == CQ_SAVE_FAVORITES || b->intent == CQ_LOAD_FAVORITES)
        return cq_priv_equal(ext, ".cqs");
    if (b->intent == CQ_SAVE_PALETTE || b->intent == CQ_LOAD_PALETTE)
        return cq_priv_equal(ext, ".pal") || cq_priv_equal(ext, ".txt");
    return format != CQ_FMT_UNKNOWN;
}

static int append(CqBrowser *b, const char *name, int directory)
{
    if (!directory && !allow(b, name))
        return 1;
    size_t n = strlen(name) + 1;
    if (b->count >= CQ_MAX_ENTRIES ||
        n > (size_t)(CQ_LIST_BYTES - b->name_bytes)) {
        b->truncated = 1;
        return 0;
    }
    assert(n <= CQ_LIST_BYTES);
    assert(b->name_bytes >= 0);
    (void)memcpy(b->names + b->name_bytes, name, n);
    b->entries[b->count++] = (CqEntry){b->name_bytes, directory};
    b->name_bytes += (int)n;
    return 1;
}

static int folded(unsigned char c)
{
    return c >= 'A' && c <= 'Z' ? c + 'a' - 'A' : c;
}

static int compare(const CqBrowser *b, CqEntry a, CqEntry e)
{
    if (a.directory != e.directory)
        return e.directory - a.directory;
    const unsigned char *x = (const unsigned char *)b->names + a.name;
    const unsigned char *y = (const unsigned char *)b->names + e.name;
    for (int i = 0; i < CQ_PATH; ++i) {
        int d = folded(x[i]) - folded(y[i]);
        if (d || !x[i])
            return d;
    }
    return 0;
}

static void order(CqBrowser *b)
{
    for (int i = 1; i < b->count; ++i) {
        CqEntry e = b->entries[i];
        int lo = 0;
        int hi = i;
        for (int k = 0; lo < hi && k < 16; ++k) {
            int mid = (lo + hi) / 2;
            if (compare(b, e, b->entries[mid]) < 0)
                hi = mid;
            else
                lo = mid + 1;
        }
        assert(lo == hi);
        if (lo < i) {
            size_t bytes = (size_t)(i - lo) * sizeof(e);
            (void)memmove(b->entries + lo + 1, b->entries + lo, bytes);
            b->entries[lo] = e;
        }
    }
}

static void begin_list(CqBrowser *b)
{
    b->count = 0;
    b->name_bytes = 0;
    b->scroll = 0;
    b->truncated = 0;
    b->active = -1;
}

#ifdef _WIN32
int cq_priv_directory(const char *path)
{
    wchar_t file[CQ_PATH];
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, file,
                                CQ_PATH);
    if (!n)
        return 0;
    DWORD attrs = GetFileAttributesW(file);
    return attrs != INVALID_FILE_ATTRIBUTES &&
           (attrs & FILE_ATTRIBUTE_DIRECTORY);
}

int cq_priv_current_dir(char *path)
{
    wchar_t dir[CQ_PATH];
    DWORD n = GetCurrentDirectoryW(CQ_PATH, dir);
    if (!n || n >= CQ_PATH)
        return CQ_IO;
    int len = WideCharToMultiByte(CP_UTF8, 0, dir, -1, path, CQ_PATH, NULL,
                                  NULL);
    return len > 0 ? CQ_OK : CQ_LIMIT;
}

static int enumerate(CqBrowser *b, const char *path)
{
    char pattern[CQ_PATH];
    int status = cq_priv_join(pattern, path, "*");
    if (status < 0)
        return status;
    wchar_t file[CQ_PATH];
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, pattern, -1,
                                file, CQ_PATH);
    if (!n)
        return CQ_INVALID;
    WIN32_FIND_DATAW entry;
    HANDLE handle = FindFirstFileW(file, &entry);
    if (handle == INVALID_HANDLE_VALUE)
        return CQ_IO;
    begin_list(b);
    for (int i = 0; i < 65536; ++i) {
        DWORD attrs = entry.dwFileAttributes;
        if (entry.cFileName[0] != '.' && !(attrs & FILE_ATTRIBUTE_HIDDEN)) {
            char name[CQ_PATH];
            int len = WideCharToMultiByte(CP_UTF8, 0, entry.cFileName, -1, name,
                                          CQ_PATH, NULL, NULL);
            int dir = (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
            if (len > 0 && !append(b, name, dir))
                break;
        }
        if (!FindNextFileW(handle, &entry)) {
            if (GetLastError() != ERROR_NO_MORE_FILES)
                status = CQ_IO;
            break;
        }
        if (i == 65535)
            b->truncated = 1;
    }
    if (!FindClose(handle))
        return CQ_IO;
    return status;
}
#else
int cq_priv_directory(const char *path)
{
    struct stat info;
    return !stat(path, &info) && S_ISDIR(info.st_mode);
}

int cq_priv_current_dir(char *path)
{
    if (!getcwd(path, CQ_PATH))
        return CQ_IO;
    const char *home = getenv("HOME");
    if (!strcmp(path, "/") && home && *home)
        return cq_priv_copy_string(path, home);
    return CQ_OK;
}

static int enumerate(CqBrowser *b, const char *path)
{
    DIR *dir = opendir(path);
    if (!dir)
        return CQ_IO;
    int status = CQ_OK;
    begin_list(b);
    for (int i = 0; i < 65536; ++i) {
        errno = 0;
        const struct dirent *entry = readdir(dir);
        if (!entry) {
            if (errno)
                status = CQ_IO;
            break;
        }
        if (i == 65535)
            b->truncated = 1;
        if (entry->d_name[0] == '.')
            continue;
        char full[CQ_PATH];
        if (cq_priv_join(full, path, entry->d_name) < 0)
            continue;
        struct stat info;
        if (stat(full, &info))
            continue;
        if (!S_ISDIR(info.st_mode) && !S_ISREG(info.st_mode))
            continue;
        if (!append(b, entry->d_name, S_ISDIR(info.st_mode) != 0))
            break;
    }
    if (closedir(dir))
        return CQ_IO;
    return status;
}
#endif

int cq_priv_read_dir(CqBrowser *b, const char *path)
{
    if (!path || !*path || strlen(path) >= CQ_PATH)
        return CQ_INVALID;
    int status = enumerate(b, path);
    if (status < 0)
        return status;
    order(b);
    return cq_priv_copy_string(b->folder, path);
}
