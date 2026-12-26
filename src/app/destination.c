#include "app.h"

#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/stat.h>
#endif

#ifdef _WIN32
static int expand(const char *text, wchar_t *absolute)
{
    wchar_t path[CQ_PATH];
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, path,
                                CQ_PATH);
    if (!n)
        return CQ_INVALID;
    DWORD size = GetFullPathNameW(path, CQ_PATH, absolute, NULL);
    return size > 0 && size < CQ_PATH ? CQ_OK : CQ_INVALID;
}

CqFileId cq_priv_file_id(const char *path)
{
    wchar_t name[CQ_PATH];
    if (expand(path, name) < 0)
        return (CqFileId){0};
    HANDLE f = CreateFileW(
        name, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE)
        return (CqFileId){0};
    BY_HANDLE_FILE_INFORMATION info;
    int success = GetFileInformationByHandle(f, &info);
    if (!CloseHandle(f) || !success)
        return (CqFileId){0};
    uint64_t number = ((uint64_t)info.nFileIndexHigh << 32) |
                      info.nFileIndexLow;
    return (CqFileId){info.dwVolumeSerialNumber, number, 1};
}

static int same(const char *a, const char *b)
{
    wchar_t left[CQ_PATH];
    wchar_t right[CQ_PATH];
    if (expand(a, left) < 0 || expand(b, right) < 0)
        return cq_priv_equal(a, b);
    int order = CompareStringW(LOCALE_INVARIANT, NORM_IGNORECASE, left, -1,
                               right, -1);
    if (order == CSTR_EQUAL)
        return 1;
    CqFileId x = cq_priv_file_id(a);
    CqFileId y = cq_priv_file_id(b);
    return x.valid && y.valid && x.volume == y.volume && x.number == y.number;
}
#else
CqFileId cq_priv_file_id(const char *path)
{
    struct stat s;
    if (stat(path, &s))
        return (CqFileId){0};
    return (CqFileId){(uint64_t)s.st_dev, (uint64_t)s.st_ino, 1};
}

static int identical(const char *a, const char *b)
{
    struct stat x;
    struct stat y;
    return stat(a, &x) == 0 && stat(b, &y) == 0 && x.st_dev == y.st_dev &&
           x.st_ino == y.st_ino;
}

static const char *split(char *folder, const char *name)
{
    const char *slash = strrchr(name, '/');
    if (!slash) {
        folder[0] = '.';
        folder[1] = '\0';
        return name;
    }
    size_t n = (size_t)(slash - name) + 1;
    (void)memcpy(folder, name, n);
    folder[n] = '\0';
    return slash + 1;
}

static int same(const char *a, const char *b)
{
    if (identical(a, b))
        return 1;
    /* Aliases for the parent directory can make two planned outputs refer to
       the same file before either has been written. */
    char left[CQ_PATH];
    char right[CQ_PATH];
    const char *first = split(left, a);
    const char *second = split(right, b);
    return !strcmp(first, second) && identical(left, right);
}
#endif

int cq_priv_same_path(const char *a, const char *b)
{
    if (!a || !b || !*a || !*b)
        return 0;
    if (strlen(a) >= CQ_PATH || strlen(b) >= CQ_PATH)
        return 1;
    return !strcmp(a, b) || same(a, b);
}

/* The desktop and CLI use the same batch raster suffix so the source extension
   remains available. */
int cq_priv_batch_path(char *dest, const char *folder, const char *path,
                       const char *ext)
{
    if (!folder || !*folder || !path || !*path || !ext || !*ext)
        return CQ_INVALID;
    if (strlen(path) >= CQ_PATH || strlen(folder) >= CQ_PATH)
        return CQ_LIMIT;
    if (strpbrk(ext, "/\\:.") || strlen(ext) > 5)
        return CQ_INVALID;
    const char *base = path;
    for (int k = 0; k < CQ_PATH && path[k]; ++k) {
        if (path[k] == '/' || path[k] == '\\')
            base = path + k + 1;
    }
    if (!*base)
        return CQ_INVALID;
    const char *dot = strrchr(base, '.');
    int length = dot && dot != base ? (int)(dot - base) : (int)strlen(base);
    char file[8];
    int n = snprintf(file, sizeof(file), "x.%s", ext);
    if (n < 0 || (size_t)n >= sizeof(file))
        return CQ_LIMIT;
    CqFormat format = cq_priv_format(file);
    if (format == CQ_FMT_UNKNOWN || format == CQ_FMT_GIF ||
        format == CQ_FMT_ICO)
        return CQ_FORMAT;
    const char *suffix = format >= CQ_FMT_SVG ? "" : "-render";
    char last = folder[strlen(folder) - 1];
    const char *slash = last == '/' || last == '\\' ? "" : "/";
    n = snprintf(dest, CQ_PATH, "%s%s%.*s%s.%s", folder, slash, length, base,
                 suffix, ext);
    return n >= 0 && n < CQ_PATH ? CQ_OK : CQ_LIMIT;
}
