#include "language.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "calque.h"

int cq_priv_decode_utf8(const char *text, int len_bytes, int *used_bytes)
{
    if (!text || len_bytes <= 0) {
        *used_bytes = 0;
        return 0;
    }
    const unsigned char *p = (const unsigned char *)text;
    *used_bytes = 1;
    if (p[0] < 128)
        return p[0];
    if (p[0] < 194 || p[0] > 244)
        return 0xfffd;
    int n = p[0] < 224 ? 2 : (p[0] < 240 ? 3 : 4);
    if (len_bytes < n)
        return 0xfffd;
    int code = (int)(p[0] & (127u >> n));
    for (int i = 1; i < n; ++i) {
        if ((p[i] & 192u) != 128)
            return 0xfffd;
        code = code * 64 + (p[i] & 63);
    }
    if ((code < 2048 && n == 3) || (code < 65536 && n == 4) ||
        (code >= 0xd800 && code < 0xe000) || code > 0x10ffff)
        return 0xfffd;
    *used_bytes = n;
    return code;
}

int cq_priv_caption(char *dst, size_t capacity_bytes, const char *format, ...)
{
    if (!dst || !capacity_bytes)
        return CQ_INVALID;
    dst[0] = '\0';
    if (!format)
        return CQ_INVALID;
    va_list args;
    va_start(args, format);
    int n = vsnprintf(dst, capacity_bytes, format, args);
    va_end(args);
    if (n < 0) {
        dst[0] = '\0';
        return CQ_INVALID;
    }
    if ((size_t)n < capacity_bytes)
        return n;

    static const char ellipsis[] = "\xe2\x80\xa6";
    if (capacity_bytes < sizeof ellipsis) {
        dst[0] = '\0';
        return CQ_LIMIT;
    }
    size_t pos = capacity_bytes - sizeof ellipsis;
    while (pos && ((unsigned char)dst[pos] & 0xc0u) == 0x80u)
        --pos;
    memcpy(dst + pos, ellipsis, sizeof ellipsis);
    return (int)(pos + sizeof ellipsis - 1);
}
