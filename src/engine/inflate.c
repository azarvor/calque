#include "deflate.h"

#include <assert.h>
#include <string.h>

enum { CQ_MAX_BITS = 15, CQ_MAX_CODES = 288 };

typedef struct CqTree {
    int count[CQ_MAX_BITS + 1];
    int order[CQ_MAX_CODES];
    int maximum;
} CqTree;

typedef struct CqDecoder {
    CqBytes src;
    unsigned char *dst;
    int capacity_bytes;
    int offset_bytes;
    int used_bytes;
    unsigned bits;
    uint32_t word;
    int failed;
    CqTree literal;
    CqTree distance;
} CqDecoder;

static int take(CqDecoder *d, unsigned width)
{
    if (d->failed)
        return 0;
    assert(width <= 16 && d->bits < 8);
    assert(d->offset_bytes >= 0 && d->offset_bytes <= d->src.len_bytes);
    for (int i = 0; i < 2 && d->bits < width; ++i) {
        if (d->offset_bytes >= d->src.len_bytes) {
            d->failed = 1;
            return 0;
        }
        d->word |= (uint32_t)d->src.data[d->offset_bytes++] << d->bits;
        d->bits += 8;
    }
    unsigned value = d->word & ((1u << width) - 1u);
    d->word >>= width;
    d->bits -= width;
    return (int)value;
}

static int build(CqTree *tree, const unsigned char *lengths, int n)
{
    assert(n >= 1 && n <= CQ_MAX_CODES);
    assert(tree && lengths);
    *tree = (CqTree){0};
    for (int i = 0; i < n; ++i) {
        int bits = lengths[i];
        if (bits > CQ_MAX_BITS)
            return CQ_CORRUPT;
        ++tree->count[bits];
        if (bits > tree->maximum)
            tree->maximum = bits;
    }
    int start[CQ_MAX_BITS + 1] = {0};
    int left = 1;
    for (int i = 1; i <= tree->maximum; ++i) {
        left = 2 * left - tree->count[i];
        if (left < 0)
            return CQ_CORRUPT;
        if (i > 1)
            start[i] = start[i - 1] + tree->count[i - 1];
    }
    if (left && tree->maximum > 1)
        return CQ_CORRUPT;
    for (int i = 0; i < n; ++i) {
        int bits = lengths[i];
        if (bits)
            tree->order[start[bits]++] = i;
    }
    return CQ_OK;
}

static int symbol(CqDecoder *d, const CqTree *tree)
{
    int code = 0;
    int first = 0;
    int index = 0;
    for (int len = 1; len <= CQ_MAX_BITS && len <= tree->maximum; ++len) {
        code = 2 * code + take(d, 1);
        int n = tree->count[len];
        if (code >= first && code - first < n &&
            index + code - first < CQ_MAX_CODES) {
            assert(code >= first);
            assert(index + code - first < CQ_MAX_CODES);
            return tree->order[index + code - first];
        }
        index += n;
        first = 2 * (first + n);
    }
    d->failed = 1;
    return 0;
}

static int fixed(CqDecoder *d)
{
    unsigned char lengths[CQ_MAX_CODES];
    for (int i = 0; i < 288; ++i) {
        if (i < 144)
            lengths[i] = 8;
        else if (i < 256)
            lengths[i] = 9;
        else
            lengths[i] = i < 280 ? 7 : 8;
    }
    if (build(&d->literal, lengths, 288) < 0)
        return CQ_CORRUPT;
    (void)memset(lengths, 5, 32);
    return build(&d->distance, lengths, 32);
}

static int expand(CqDecoder *d, const CqTree *tree, unsigned char *lengths,
                  int total)
{
    int used = 0;
    for (int i = 0; i < total && used < total; ++i) {
        int c = symbol(d, tree);
        int repeats = 1;
        int value = 0;
        if (c < 16) {
            value = c;
        } else if (c == 16) {
            if (!used)
                return CQ_CORRUPT;
            value = lengths[used - 1];
            repeats = 3 + take(d, 2);
        } else if (c == 17) {
            repeats = 3 + take(d, 3);
        } else {
            repeats = 11 + take(d, 7);
        }
        if (d->failed || repeats > total - used)
            return CQ_CORRUPT;
        (void)memset(lengths + used, value, (size_t)repeats);
        used += repeats;
    }
    return used == total ? CQ_OK : CQ_CORRUPT;
}

static int dynamic(CqDecoder *d)
{
    static const int order[] = {16, 17, 18, 0, 8,  7, 9,  6, 10, 5,
                                11, 4,  12, 3, 13, 2, 14, 1, 15};
    int literals = 257 + take(d, 5);
    int distances = 1 + take(d, 5);
    int codes = 4 + take(d, 4);
    if (d->failed || literals > 286 || distances > 32)
        return CQ_CORRUPT;
    unsigned char sizes[19] = {0};
    for (int i = 0; i < codes; ++i)
        sizes[order[i]] = (unsigned char)take(d, 3);
    CqTree lengths;
    if (d->failed || build(&lengths, sizes, 19) < 0)
        return CQ_CORRUPT;
    unsigned char expanded[286 + 32] = {0};
    if (expand(d, &lengths, expanded, literals + distances) < 0)
        return CQ_CORRUPT;
    if (expanded[256] == 0 || build(&d->literal, expanded, literals) < 0)
        return CQ_CORRUPT;
    return build(&d->distance, expanded + literals, distances);
}

static int repeat(CqDecoder *d, int code)
{
    static const int base[] = {3,  4,  5,  6,   7,   8,   9,   10,  11, 13,
                               15, 17, 19, 23,  27,  31,  35,  43,  51, 59,
                               67, 83, 99, 115, 131, 163, 195, 227, 258};
    if (code < 0 || code > 28)
        return CQ_CORRUPT;
    unsigned bits = code < 8 || code == 28 ? 0u : (unsigned)code / 4u - 1u;
    int length = base[code] + take(d, bits);
    int id = symbol(d, &d->distance);
    if (d->failed || id > 29)
        return CQ_CORRUPT;
    int distance = id + 1;
    if (id > 3) {
        bits = (unsigned)id / 2u - 1u;
        int offset = (2 + (id & 1)) << bits;
        distance = offset + 1 + take(d, bits);
    }
    if (d->failed || distance > d->used_bytes ||
        length > d->capacity_bytes - d->used_bytes)
        return CQ_CORRUPT;
    assert(distance > 0 && distance <= 32768);
    assert(length > 0 && length <= 258);
    for (int i = 0; i < length; ++i) {
        d->dst[d->used_bytes] = d->dst[d->used_bytes - distance];
        ++d->used_bytes;
    }
    return CQ_OK;
}

static int compressed_block(CqDecoder *d, int type)
{
    int status = type == 1 ? fixed(d) : dynamic(d);
    if (status < 0)
        return status;
    for (int i = 0; i <= d->capacity_bytes; ++i) {
        int value = symbol(d, &d->literal);
        if (d->failed)
            return CQ_CORRUPT;
        if (value == 256)
            return CQ_OK;
        if (value < 256) {
            if (d->used_bytes >= d->capacity_bytes)
                return CQ_CORRUPT;
            d->dst[d->used_bytes++] = (unsigned char)value;
        } else if (repeat(d, value - 257) < 0) {
            return CQ_CORRUPT;
        }
    }
    return CQ_CORRUPT;
}

static int stored_block(CqDecoder *d)
{
    d->word = 0;
    d->bits = 0;
    int n = take(d, 16);
    int inverse = take(d, 16);
    if (d->failed || n + inverse != 65535 ||
        n > d->capacity_bytes - d->used_bytes)
        return CQ_CORRUPT;
    if (!cq_priv_fits(d->src, d->offset_bytes, n))
        return CQ_CORRUPT;
    (void)memcpy(d->dst + d->used_bytes, d->src.data + d->offset_bytes,
                 (size_t)n);
    d->used_bytes += n;
    d->offset_bytes += n;
    return CQ_OK;
}

int cq_priv_inflate(CqBytes compressed, unsigned char *dst, int capacity_bytes)
{
    if (!dst || capacity_bytes < 1 || capacity_bytes > CQ_BYTES ||
        compressed.len_bytes > CQ_BYTES || !cq_priv_fits(compressed, 0, 8))
        return CQ_CORRUPT;
    const unsigned char *p = compressed.data;
    if ((p[0] & 15) != 8 || (p[0] >> 4) > 7 || (p[1] & 32) ||
        cq_priv_be16(p) % 31 != 0)
        return CQ_CORRUPT;
    uint32_t expected = cq_priv_be32(p + compressed.len_bytes - 4);
    CqDecoder d = {.src = {p + 2, compressed.len_bytes - 6},
                   .dst = dst,
                   .capacity_bytes = capacity_bytes};
    for (int k = 0; k < d.src.len_bytes; ++k) {
        int last = take(&d, 1);
        int type = take(&d, 2);
        if (d.failed || type == 3)
            return CQ_CORRUPT;
        int code = type ? compressed_block(&d, type) : stored_block(&d);
        if (code < 0 || d.failed)
            return CQ_CORRUPT;
        if (last) {
            CqBytes raw = {dst, d.used_bytes};
            if (d.offset_bytes != d.src.len_bytes ||
                cq_priv_adler(raw) != expected)
                return CQ_CORRUPT;
            return d.used_bytes;
        }
    }
    return CQ_CORRUPT;
}
