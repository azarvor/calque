#include "language.h"

#include <string.h>

#include "app.h"

const char *cq_priv_translate(const CqLanguage *lang, CqMessage id)
{
    if (lang && (unsigned)id < CQ_MSG_COUNT && lang->offset_bytes[id]) {
        const char *value = lang->storage + lang->offset_bytes[id];
        if (*value)
            return value;
    }
    return cq_priv_english(id);
}

const char *cq_priv_status_text(const CqLanguage *lang, int status)
{
    static const CqMessage messages[] = {
        [-CQ_OK] = CQ_MSG_STATUS_DONE,
        [-CQ_INVALID] = CQ_MSG_STATUS_ARGUMENT,
        [-CQ_MEMORY] = CQ_MSG_STATUS_MEMORY,
        [-CQ_LIMIT] = CQ_MSG_STATUS_LIMIT,
        [-CQ_IO] = CQ_MSG_STATUS_IO,
        [-CQ_FORMAT] = CQ_MSG_STATUS_FORMAT,
        [-CQ_CORRUPT] = CQ_MSG_STATUS_CORRUPT,
        [-CQ_EXISTS] = CQ_MSG_STATUS_EXISTS,
        [-CQ_GEOMETRY] = CQ_MSG_STATUS_GEOMETRY,
        [-CQ_CANCELLED] = CQ_MSG_STATUS_CANCELLED};
    if (status > CQ_OK || status < CQ_CANCELLED)
        return cq_priv_translate(lang, CQ_MSG_STATUS_UNKNOWN);
    return cq_priv_translate(lang, messages[-status]);
}

/* Accept the previous short code and the web language tag as aliases. */
static int built_in_english(const char *code)
{
    return !strcmp(code, cq_priv_english(CQ_MSG_LANGUAGE_CODE)) ||
           !strcmp(code, "en") || !strcmp(code, "en-US");
}

static void use_english(CqLanguage *lang)
{
    (void)memset(lang->offset_bytes, 0, sizeof(lang->offset_bytes));
    lang->count = 0;
}

int cq_priv_language_code(const char *code)
{
    size_t n = strspn(code, "abcdefghijklmnopqrstuvwxyz");
    if (n < 2 || n > 3)
        return 0;
    return !code[n] ||
           ((code[n] == '-' || code[n] == '_') &&
            code[n + 1] >= 'A' && code[n + 1] <= 'Z' &&
            code[n + 2] >= 'A' && code[n + 2] <= 'Z' && !code[n + 3]);
}

static int valid_line(const char *text, int bytes)
{
    for (int i = 0; i < bytes;) {
        int length;
        int code = cq_priv_decode_utf8(text + i, bytes - i, &length);
        if ((code == 0xfffd && length == 1) || code < 32 ||
            (code >= 127 && code < 160))
            return 0;
        i += length;
    }
    return 1;
}

/* Translated format strings may enter printf. Match each conversion, including
   its width and precision, to its trusted counterpart before storing it.
   A single percent sign in a plain label is literal. */
static int placeholders_match(const char *source, const char *value)
{
    const char *a = strchr(source, '%');
    const char *b = strchr(value, '%');
    while (a && b) {
        size_t length = 1 + strspn(a + 1, ".0123456789");
        if (a[length] && strchr("sduXgf%", a[length]))
            ++length;
        if (strncmp(a, b, length))
            return 0;
        a = strchr(a + length, '%');
        b = strchr(b + length, '%');
    }
    return !a && !b;
}

static CqMessage entry(CqLanguage *lang, char *line)
{
    while (*line == ' ')
        ++line;
    if (!*line || *line == '#')
        return CQ_MSG_COUNT;
    char *equal = strchr(line, '=');
    if (!equal || equal == line)
        return CQ_MSG_LANGUAGE_SYNTAX;
    *equal = '\0';
    char *end = equal;
    while (end > line && end[-1] == ' ')
        *--end = '\0';
    CqMessage id = cq_priv_message_id(line);
    if (id == CQ_MSG_COUNT)
        return CQ_MSG_LANGUAGE_UNKNOWN;
    if (lang->offset_bytes[id])
        return CQ_MSG_LANGUAGE_DUPLICATE;
    const char *value = equal + 1;
    if (strlen(value) > CQ_TRANSLATION_BYTES)
        return CQ_MSG_LANGUAGE_LENGTH;
    if (*value) {
        if (id == CQ_MSG_LANGUAGE_CODE && !cq_priv_language_code(value))
            return CQ_MSG_LANGUAGE_WRONG_CODE;
        if (!placeholders_match(cq_priv_english(id), value))
            return CQ_MSG_LANGUAGE_PLACEHOLDERS;
        ++lang->count;
    }
    lang->offset_bytes[id] = (int)(value - lang->storage);
    return CQ_MSG_COUNT;
}

static int parse(CqLanguage *lang, int bytes, CqLanguageError *error)
{
    char *start = lang->storage;
    char *end = start + bytes;
    if (bytes >= 3 && !memcmp(start, "\xef\xbb\xbf", 3))
        start += 3;
    while (start < end) {
        ++error->line;
        char *stop = memchr(start, '\n', (size_t)(end - start));
        char *next = stop ? stop + 1 : end;
        if (!stop)
            stop = end;
        if (stop > start && stop[-1] == '\r')
            --stop;
        *stop = '\0';
        if (!valid_line(start, (int)(stop - start))) {
            error->reason = CQ_MSG_LANGUAGE_INVALID;
            return CQ_CORRUPT;
        }
        error->reason = entry(lang, start);
        if (error->reason != CQ_MSG_COUNT)
            return CQ_CORRUPT;
        start = next;
    }
    if (!lang->count) {
        error->reason = CQ_MSG_LANGUAGE_EMPTY;
        return CQ_CORRUPT;
    }
    *error = (CqLanguageError){0, CQ_MSG_COUNT};
    return CQ_OK;
}

/* The editor, command line and menu index share the same search order. */
static int read_bundled(const char *file, char *data, size_t capacity_bytes)
{
    static const char *const paths[] = {
#ifdef __APPLE__
        "../Resources/languages/",
#endif
        "languages/", "../languages/"};
    char path[CQ_PATH];
    if (cq_priv_executable(path)) {
        size_t base = strlen(path);
        while (base && path[base - 1] != '/' && path[base - 1] != '\\')
            --base;
        for (size_t i = 0; i < sizeof(paths) / sizeof(*paths); ++i) {
            int n = snprintf(path + base, CQ_PATH - base, "%s%s", paths[i],
                             file);
            if (n <= 0 || (size_t)n >= CQ_PATH - base)
                continue;
            int bytes = cq_priv_read_text(path, data, capacity_bytes);
            if (bytes != CQ_IO)
                return bytes;
        }
    }
    int n = snprintf(path, sizeof(path), "languages/%s", file);
    if (n <= 0 || (size_t)n >= sizeof(path))
        return CQ_LIMIT;
    return cq_priv_read_text(path, data, capacity_bytes);
}

int cq_priv_language_list(CqLanguageItem items[CQ_MAX_LANGUAGES])
{
    /* A tab and a newline occupy the two terminator bytes in each row. */
    char data[CQ_MAX_LANGUAGES * sizeof(CqLanguageItem) + 1];
    int bytes = read_bundled("index.txt", data, sizeof(data));
    if (bytes <= 0 || memchr(data, '\0', (size_t)bytes))
        return 0;
    int count = 0;
    char *code = data;
    while (*code && count < CQ_MAX_LANGUAGES) {
        char *end = strchr(code, '\n');
        if (!end)
            break;
        *end = '\0';
        char *name = strchr(code, '\t');
        if (name) {
            *name++ = '\0';
            size_t n = strlen(name);
            if (n && n <= CQ_LANGUAGE_NAME_BYTES && valid_line(name, (int)n) &&
                cq_priv_language_code(code) && !built_in_english(code)) {
                (void)memcpy(items[count].code, code, strlen(code) + 1);
                (void)memcpy(items[count].name, name, n + 1);
                ++count;
            }
        }
        code = end + 1;
    }
    return count;
}

static int load(CqLanguage *lang, const char *path, int bundled,
                CqLanguageError *error)
{
    *error = (CqLanguageError){0, CQ_MSG_LANGUAGE_LOAD_ERROR};
    CqLanguage next = {0};
    int len_bytes;
    if (bundled)
        len_bytes = read_bundled(path, next.storage, sizeof next.storage);
    else
        len_bytes = cq_priv_read_text(path, next.storage, sizeof next.storage);
    if (len_bytes < 0) {
        if (len_bytes == CQ_LIMIT)
            error->reason = CQ_MSG_STATUS_LIMIT;
        return len_bytes;
    }
    int status = parse(&next, len_bytes, error);
    if (status == CQ_OK)
        *lang = next;
    return status;
}

int cq_priv_language_file(CqLanguage *lang, const char *path,
                          CqLanguageError *error)
{
    return load(lang, path, 0, error);
}

int cq_priv_language_load(CqLanguage *lang, const char *name,
                          CqLanguageError *error)
{
    if (built_in_english(name)) {
        use_english(lang);
        *error = (CqLanguageError){0, CQ_MSG_COUNT};
        return CQ_OK;
    }
    if (!cq_priv_language_code(name))
        return cq_priv_language_file(lang, name, error);
    char file[CQ_LANGUAGE_CODE_BYTES + sizeof(".lang")];
    int n = snprintf(file, sizeof(file), "%s.lang", name);
    if (n <= 0 || (size_t)n >= sizeof(file)) {
        *error = (CqLanguageError){0, CQ_MSG_STATUS_LIMIT};
        return CQ_LIMIT;
    }
    return load(lang, file, 1, error);
}
