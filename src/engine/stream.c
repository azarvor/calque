#include "stream.h"

#include <assert.h>
#include <errno.h>
#include <math.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>
#include <windows.h>
#endif

static int lower(int ch)
{
    return ch >= 'A' && ch <= 'Z' ? ch + 'a' - 'A' : ch;
}

int cq_priv_equal(const char *a, const char *b)
{
    for (int i = 0; i < CQ_PATH; ++i) {
        if (lower((unsigned char)a[i]) != lower((unsigned char)b[i]))
            return 0;
        if (!a[i])
            return 1;
    }
    return 0;
}

CqFormat cq_priv_format(const char *path)
{
    static const struct {
        const char *extension;
        CqFormat format;
    } formats[] = {
        {"png", CQ_FMT_PNG},  {"bmp", CQ_FMT_BMP},   {"dib", CQ_FMT_BMP},
        {"ppm", CQ_FMT_PPM},  {"pnm", CQ_FMT_PPM},   {"pam", CQ_FMT_PAM},
        {"jpg", CQ_FMT_JPEG}, {"jpeg", CQ_FMT_JPEG}, {"jpe", CQ_FMT_JPEG},
        {"gif", CQ_FMT_GIF},  {"tif", CQ_FMT_TIFF},  {"tiff", CQ_FMT_TIFF},
        {"tga", CQ_FMT_TGA},  {"ico", CQ_FMT_ICO},   {"svg", CQ_FMT_SVG},
        {"pdf", CQ_FMT_PDF},  {"eps", CQ_FMT_EPS},   {"ps", CQ_FMT_EPS},
        {"ai", CQ_FMT_AI},    {"emf", CQ_FMT_EMF},   {"dxf", CQ_FMT_DXF}};
    const char *dot = strrchr(path, '.');
    if (!dot || !dot[1])
        return CQ_FMT_UNKNOWN;
    for (size_t i = 0; i < sizeof(formats) / sizeof(*formats); ++i) {
        if (cq_priv_equal(dot + 1, formats[i].extension))
            return formats[i].format;
    }
    return CQ_FMT_UNKNOWN;
}

#ifdef _WIN32
static int wide(const char *s, wchar_t *path)
{
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, path,
                                CQ_PATH);
    return n > 0;
}

FILE *cq_priv_input_open(const char *path)
{
    wchar_t name[CQ_PATH];
    if (!wide(path, name))
        return NULL;
    return _wfopen(name, L"rb");
}

/* Best effort after an earlier failure. Never replace its diagnostic. */
static void discard(const char *path)
{
    wchar_t name[CQ_PATH];
    if (wide(path, name))
        (void)_wremove(name);
}

static FILE *exclusive(const char *path)
{
    wchar_t name[CQ_PATH];
    if (!wide(path, name)) {
        errno = EINVAL;
        return NULL;
    }
    int mode = _O_WRONLY | _O_BINARY | _O_CREAT | _O_EXCL;
    int fd = _wopen(name, mode, _S_IREAD | _S_IWRITE);
    if (fd < 0)
        return NULL;
    FILE *file = _fdopen(fd, "wb");
    if (!file) {
        int error = errno;
        /* The stream could not be created. Preserve the opening error. */
        (void)_close(fd);
        discard(path);
        errno = error;
    }
    return file;
}

static int commit(const char *temp, const char *path)
{
    wchar_t src[CQ_PATH];
    wchar_t dst[CQ_PATH];
    if (!wide(temp, src) || !wide(path, dst))
        return CQ_IO;
    if (!MoveFileExW(src, dst, MOVEFILE_REPLACE_EXISTING))
        return CQ_IO;
    return CQ_OK;
}
#else
FILE *cq_priv_input_open(const char *path)
{
    return fopen(path, "rb");
}

static FILE *exclusive(const char *path)
{
    return fopen(path, "wbx");
}

/* Best effort after an earlier failure. Never replace its diagnostic. */
static void discard(const char *path)
{
    (void)remove(path);
}

static int commit(const char *temp, const char *path)
{
    return rename(temp, path) == 0 ? CQ_OK : CQ_IO;
}
#endif

int cq_priv_input_close(FILE *file, int status)
{
    int failed = ferror(file);
    if (fclose(file) != 0)
        failed = 1;
    return failed && status == CQ_OK ? CQ_IO : status;
}

int cq_priv_read_text(const char *path, char *dst, size_t capacity_bytes)
{
    if (!path || !*path || !dst || !capacity_bytes || capacity_bytes > CQ_BYTES)
        return CQ_INVALID;
    FILE *file = cq_priv_input_open(path);
    if (!file)
        return CQ_IO;

    /* Read one byte beyond the maximum payload to detect a truncated prefix. */
    size_t len_bytes = fread(dst, 1, capacity_bytes, file);
    int status = ferror(file) || (!feof(file) && len_bytes < capacity_bytes) ?
                     CQ_IO :
                     CQ_OK;
    if (status == CQ_OK && len_bytes == capacity_bytes)
        status = CQ_LIMIT;
    status = cq_priv_input_close(file, status);
    if (status < 0)
        return status;
    dst[len_bytes] = '\0';
    return (int)len_bytes;
}

static int file_length(FILE *file)
{
    if (fseek(file, 0, SEEK_END) != 0)
        return CQ_IO;
    long len_bytes = ftell(file);
    if (len_bytes < 0)
        return CQ_IO;
    if (!len_bytes)
        return CQ_CORRUPT;
    if (len_bytes > CQ_BYTES)
        return CQ_LIMIT;
    if (fseek(file, 0, SEEK_SET) != 0)
        return CQ_IO;
    return (int)len_bytes;
}

unsigned char *cq_priv_read(const char *path, int *len_bytes, int *status)
{
    assert(len_bytes && status);
    *len_bytes = 0;
    *status = CQ_INVALID;
    if (!path || !*path || strlen(path) >= CQ_PATH)
        return NULL;
    FILE *file = cq_priv_input_open(path);
    if (!file) {
        *status = CQ_IO;
        return NULL;
    }

    unsigned char *data = NULL;
    int length = file_length(file);
    int code = length;
    if (length > 0) {
        data = malloc((size_t)length);
        if (!data)
            code = CQ_MEMORY;
        else if (fread(data, 1, (size_t)length, file) != (size_t)length)
            code = CQ_IO;
        else
            code = CQ_OK;
    }
    *status = cq_priv_input_close(file, code);
    if (*status < 0) {
        free(data);
        return NULL;
    }
    *len_bytes = length;
    return data;
}

int cq_priv_writer_open(CqWriter *out, const char *path, int replace)
{
    if (!out)
        return CQ_INVALID;
    *out = (CqWriter){.path = path};
    if (!path || !*path || strlen(path) >= CQ_PATH)
        return CQ_INVALID;
    if (!replace) {
        out->file = exclusive(path);
        if (!out->file)
            return errno == EEXIST ? CQ_EXISTS : CQ_IO;
        return CQ_OK;
    }
    /* Retain the old destination until the last write succeeds. */
    for (int i = 0; i < 32; ++i) {
        int n = snprintf(out->temp, sizeof(out->temp), "%s.cq%d.tmp", path, i);
        if (n < 0 || (size_t)n >= sizeof out->temp)
            return CQ_LIMIT;
        out->file = exclusive(out->temp);
        if (out->file)
            return CQ_OK;
        if (errno != EEXIST)
            return CQ_IO;
    }
    return CQ_EXISTS;
}

int cq_priv_writer_close(CqWriter *out)
{
    if (!out || !out->file)
        return CQ_INVALID;
    assert(out->path && *out->path);

    int failed = fflush(out->file) != 0;
    if (ferror(out->file))
        failed = 1;
    if (fclose(out->file) != 0)
        failed = 1;
    out->file = NULL;
    if (out->status == CQ_OK && failed)
        out->status = CQ_IO;
    if (out->status == CQ_OK && *out->temp)
        out->status = commit(out->temp, out->path);
    if (out->status < 0)
        discard(*out->temp ? out->temp : out->path);
    return out->status;
}

void cq_priv_write(CqWriter *out, const void *data, int len_bytes)
{
    if (out->status < 0 || !len_bytes)
        return;
    int offset_bytes = out->written_bytes;
    int limit = CQ_BYTES;
    if (!out->measure && out->buffer && out->capacity_bytes < limit)
        limit = out->capacity_bytes;
    if (offset_bytes < 0 || offset_bytes > limit || len_bytes < 0 ||
        len_bytes > limit - offset_bytes) {
        out->status = CQ_LIMIT;
        return;
    }
    if (out->measure) {
        out->written_bytes += len_bytes;
        return;
    }
    if (!data || (!out->file && !out->buffer)) {
        out->status = CQ_INVALID;
        return;
    }

    size_t count = (size_t)len_bytes;
    if (out->buffer) {
        memmove(out->buffer + offset_bytes, data, count);
    } else if (fwrite(data, 1, count, out->file) != count ||
               ferror(out->file)) {
        out->status = CQ_IO;
        return;
    }
    out->written_bytes += len_bytes;
}

void cq_priv_text(CqWriter *out, const char *s)
{
    if (out->status < 0)
        return;
    size_t len_bytes = strlen(s);
    if (len_bytes > CQ_BYTES) {
        out->status = CQ_LIMIT;
        return;
    }
    cq_priv_write(out, s, (int)len_bytes);
}

void cq_priv_print(CqWriter *out, const char *format, ...)
{
    if (out->status < 0)
        return;
    char buffer[1024];
    va_list list;
    va_start(list, format);
    int n = vsnprintf(buffer, sizeof(buffer), format, list);
    va_end(list);
    if (n < 0 || (size_t)n >= sizeof(buffer)) {
        out->status = CQ_LIMIT;
        return;
    }
    cq_priv_write(out, buffer, n);
}

void cq_priv_decimal(CqWriter *out, double value, int precision)
{
    static const int powers[] = {1, 10, 100, 1000, 10000, 100000, 1000000};
    if (out->status < 0)
        return;
    if (precision < 0 || precision > 6) {
        out->status = CQ_INVALID;
        return;
    }
    if (!(fabs(value) <= 1e11)) {
        out->status = CQ_LIMIT;
        return;
    }
    /* Files always use a decimal point regardless of the calling application's
       locale. */
    uint64_t scale = (uint64_t)powers[precision];
    uint64_t n = (uint64_t)(fabs(value) * powers[precision] + 0.5);
    char digits[32];
    int start = 32;
    int fraction = 0;
    if (n % scale) {
        for (int i = 0; i < precision; ++i) {
            unsigned digit = (unsigned)(n % 10);
            if (fraction || digit) {
                digits[--start] = (char)('0' + digit);
                fraction = 1;
            }
            n /= 10;
        }
        digits[--start] = '.';
    } else {
        n /= scale;
    }
    int sign = value < 0 && (n || fraction);
    for (int i = 0; i < 20 && (i == 0 || n); ++i) {
        digits[--start] = (char)('0' + (unsigned)(n % 10));
        n /= 10;
    }
    if (sign)
        digits[--start] = '-';
    assert(start >= 0 && start < 32);
    cq_priv_write(out, digits + start, 32 - start);
}

void cq_priv_u8(CqWriter *out, uint32_t value)
{
    unsigned char byte = (unsigned char)(value & 255);
    cq_priv_write(out, &byte, 1);
}

void cq_priv_u16(CqWriter *out, uint32_t value)
{
    unsigned char bytes[2] = {(unsigned char)value,
                              (unsigned char)(value >> 8)};
    cq_priv_write(out, bytes, 2);
}

void cq_priv_u32(CqWriter *out, uint32_t value)
{
    unsigned char bytes[4];
    for (int i = 0; i < 4; ++i)
        bytes[i] = (unsigned char)(value >> (8 * i));
    cq_priv_write(out, bytes, 4);
}

void cq_priv_be(CqWriter *out, uint32_t value)
{
    unsigned char bytes[4];
    for (int i = 0; i < 4; ++i)
        bytes[i] = (unsigned char)(value >> (24 - 8 * i));
    cq_priv_write(out, bytes, 4);
}
