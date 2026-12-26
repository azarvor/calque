#include "deflate.h"

#include <assert.h>

enum { CQ_DICTIONARY = 4096 };

typedef struct CqCodes {
    CqBytes stream;
    int offset_bytes;
    int msb;
    unsigned bits;
    uint32_t buffer;
} CqCodes;

typedef struct CqDictionary {
    uint16_t parent[CQ_DICTIONARY];
    unsigned char suffix[CQ_DICTIONARY];
    unsigned char stack[CQ_DICTIONARY];
    int next;
    int clear;
} CqDictionary;

static int code_read(CqCodes *codes, unsigned width)
{
    assert(width >= 3 && width <= 12);
    assert(codes->bits < 8);
    for (int i = 0; i < 2 && codes->bits < width; ++i) {
        if (codes->offset_bytes >= codes->stream.len_bytes)
            return CQ_CORRUPT;
        uint32_t c = codes->stream.data[codes->offset_bytes++];
        if (codes->msb)
            codes->buffer = (codes->buffer << 8) | c;
        else
            codes->buffer |= c << codes->bits;
        codes->bits += 8;
    }
    uint32_t mask = (1u << width) - 1u;
    codes->bits -= width;
    if (codes->msb)
        return (int)((codes->buffer >> codes->bits) & mask);
    int value = (int)(codes->buffer & mask);
    codes->buffer >>= width;
    return value;
}

static int expand(CqDictionary *dict, int value, int previous,
                  unsigned char *first)
{
    int n = 0;
    if (value == dict->next) {
        if (previous < 0)
            return CQ_CORRUPT;
        dict->stack[n++] = *first;
        value = previous;
    }
    for (int k = 0; k < CQ_DICTIONARY && value >= dict->clear; ++k) {
        if (value >= dict->next || value < dict->clear + 2 ||
            n >= CQ_DICTIONARY - 1)
            return CQ_CORRUPT;
        dict->stack[n++] = dict->suffix[value];
        value = dict->parent[value];
    }
    if (value >= dict->clear)
        return CQ_CORRUPT;
    *first = (unsigned char)value;
    dict->stack[n++] = *first;
    return n;
}

int cq_priv_lzw(CqBytes stream, unsigned char *dst, int capacity_bytes,
                int bits, int msb)
{
    if (bits < 2 || bits > 8 || (msb != 0 && msb != 1) || !stream.data ||
        stream.len_bytes < 1 || stream.len_bytes > CQ_BYTES || !dst ||
        capacity_bytes < 1 || capacity_bytes > CQ_BYTES)
        return CQ_CORRUPT;
    CqCodes codes = {.stream = stream, .msb = msb};
    CqDictionary dict;
    dict.clear = (int)(1u << bits);
    dict.next = dict.clear + 2;
    unsigned width = (unsigned)bits + 1u;
    int previous = -1;
    unsigned char first = 0;
    int used_bytes = 0;
    /* Each code consumes at least three bits. CQ_BYTES * 3 fits in int. */
    for (int k = 0; k < stream.len_bytes * 3; ++k) {
        int value = code_read(&codes, width);
        if (value < 0 || value > dict.next)
            return CQ_CORRUPT;
        if (value == dict.clear + 1)
            return used_bytes;
        if (value == dict.clear) {
            dict.next = dict.clear + 2;
            width = (unsigned)bits + 1u;
            previous = -1;
            continue;
        }
        int n = expand(&dict, value, previous, &first);
        if (n < 0 || n > capacity_bytes - used_bytes)
            return CQ_CORRUPT;
        for (int j = n - 1; j >= 0; --j)
            dst[used_bytes++] = dict.stack[j];
        if (previous >= 0 && dict.next < CQ_DICTIONARY) {
            dict.parent[dict.next] = (uint16_t)previous;
            dict.suffix[dict.next++] = first;
            if (width < 12 && (uint32_t)(dict.next + msb) >= (1u << width))
                ++width;
        }
        previous = value;
    }
    return CQ_CORRUPT;
}
