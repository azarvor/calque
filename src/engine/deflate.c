#include "deflate.h"

#include <assert.h>
#include <stdlib.h>

enum { CQ_HASHES = 65536, CQ_WINDOW = 32768, CQ_LONGEST = 258 };

typedef struct CqEncoder {
    unsigned char *data;
    int capacity_bytes;
    int used_bytes;
    unsigned bits;
    uint32_t word;
    int *last;
    int failed;
} CqEncoder;

uint32_t cq_priv_adler(CqBytes bytes)
{
    uint32_t a = 1;
    uint32_t b = 0;
    for (int i = 0; i < bytes.len_bytes; ++i) {
        a += bytes.data[i];
        if (a >= 65521)
            a -= 65521;
        b += a;
        if (b >= 65521)
            b -= 65521;
    }
    return (b << 16) | a;
}

uint32_t cq_priv_crc(uint32_t initial, CqBytes bytes)
{
    static const uint32_t table[] = {
        0x00000000, 0x1db71064, 0x3b6e20c8, 0x26d930ac,
        0x76dc4190, 0x6b6b51f4, 0x4db26158, 0x5005713c,
        0xedb88320, 0xf00f9344, 0xd6d6a3e8, 0xcb61b38c,
        0x9b64c2b0, 0x86d3d2d4, 0xa00ae278, 0xbdbdf21c
    };
    uint32_t crc = ~initial;
    for (int i = 0; i < bytes.len_bytes; ++i) {
        crc ^= bytes.data[i];
        crc = (crc >> 4) ^ table[crc & 15u];
        crc = (crc >> 4) ^ table[crc & 15u];
    }
    return ~crc;
}

static void put(CqEncoder *e, unsigned value, unsigned width)
{
    assert(e->bits < 8 && width <= 16);
    assert(value < (1u << width));
    e->word |= value << e->bits;
    e->bits += width;
    for (int i = 0; i < 2 && e->bits >= 8; ++i) {
        if (e->used_bytes >= e->capacity_bytes)
            e->failed = 1;
        else
            e->data[e->used_bytes++] = (unsigned char)e->word;
        e->bits -= 8;
        e->word >>= 8;
    }
}

static void code(CqEncoder *e, unsigned value, unsigned width)
{
    unsigned reverse = 0;
    for (unsigned i = 0; i < width; ++i) {
        reverse = (reverse << 1) | (value & 1u);
        value >>= 1;
    }
    put(e, reverse, width);
}

static void literal(CqEncoder *e, unsigned value)
{
    if (value <= 143)
        code(e, value + 48, 8);
    else if (value <= 255)
        code(e, value + 256, 9);
    else if (value <= 279)
        code(e, value - 256, 7);
    else
        code(e, value - 88, 8);
}

static void match(CqEncoder *e, unsigned length, unsigned distance)
{
    assert(length >= 3 && length <= CQ_LONGEST);
    assert(distance >= 1 && distance <= CQ_WINDOW);
    if (length == CQ_LONGEST) {
        literal(e, 285);
    } else if (length <= 10) {
        literal(e, length + 254);
    } else {
        unsigned n = length - 3;
        unsigned bits = 1;
        for (; bits < 5 && (n >> bits) >= 8; ++bits)
            continue;
        literal(e, 257 + 4 * bits + (n >> bits));
        put(e, n & ((1u << bits) - 1u), bits);
    }
    if (distance <= 4) {
        code(e, distance - 1, 5);
        return;
    }
    unsigned n = distance - 1;
    unsigned bits = 1;
    for (; bits < 13 && (n >> bits) >= 4; ++bits)
        continue;
    code(e, 2 * bits + (n >> bits), 5);
    put(e, n & ((1u << bits) - 1u), bits);
}

static unsigned key(const unsigned char *p)
{
    return (p[0] * 65521u + p[1] * 257u + p[2]) & 65535u;
}

static int encode_piece(CqEncoder *e, CqBytes raw, int pos)
{
    int available = raw.len_bytes - pos;
    int n = 0;
    int old = -1;
    if (available >= 3) {
        unsigned k = key(raw.data + pos);
        old = e->last[k] - 1;
        if (old >= 0 && pos - old <= CQ_WINDOW) {
            for (; n < CQ_LONGEST && n < available; ++n) {
                if (raw.data[old + n] != raw.data[pos + n])
                    break;
            }
        }
    }
    if (n < 3) {
        literal(e, raw.data[pos]);
        n = 1;
    } else {
        match(e, (unsigned)n, (unsigned)(pos - old));
    }
    for (int i = 0; i < n && i + 2 < available; ++i)
        e->last[key(raw.data + pos + i)] = pos + i + 1;
    return n;
}

unsigned char *cq_priv_deflate_alloc(CqBytes raw, int *len_bytes)
{
    if (!len_bytes)
        return NULL;
    *len_bytes = 0;
    if (!raw.data || raw.len_bytes <= 0 || raw.len_bytes > CQ_BYTES / 2)
        return NULL;
    /* A literal needs at most 9 bits and a three-byte copy at most 25 bits.
       This leaves room for headers and the Adler checksum. */
    int capacity_bytes = raw.len_bytes + raw.len_bytes / 8 + 16;
    CqEncoder e = {.capacity_bytes = capacity_bytes};
    e.data = malloc((size_t)capacity_bytes);
    if (!e.data)
        return NULL;
    e.last = cq_priv_array_alloc(CQ_HASHES, sizeof(*e.last));
    if (!e.last) {
        free(e.data);
        return NULL;
    }
    put(&e, 0x78, 8);
    put(&e, 1, 8);
    put(&e, 3, 3);
    int pos = 0;
    for (int i = 0; i < raw.len_bytes && pos < raw.len_bytes; ++i)
        pos += encode_piece(&e, raw, pos);
    literal(&e, 256);
    if (e.bits)
        put(&e, 0, 8 - e.bits);
    uint32_t adler = cq_priv_adler(raw);
    for (int bit = 24; bit >= 0; bit -= 8)
        put(&e, (adler >> bit) & 255u, 8);
    free(e.last);
    assert(e.used_bytes <= capacity_bytes && pos == raw.len_bytes);
    assert(e.bits == 0);
    if (e.failed) {
        free(e.data);
        return NULL;
    }
    *len_bytes = e.used_bytes;
    return e.data;
}
