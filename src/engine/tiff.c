#include "stream.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

#include "deflate.h"

typedef struct CqTiffField {
    int pos;
    int count;
    int element_bytes;
} CqTiffField;

typedef struct CqTiff {
    CqBytes file;
    int little;
    int width;
    int height;
    int channels;
    int depth;
    int photo;
    int compression;
    int predictor;
    int orientation;
    int alpha;
    int rows;
    int stride_bytes;
    CqTiffField offsets;
    CqTiffField sizes;
    CqTiffField palette;
} CqTiff;

static uint32_t word(const CqTiff *t, const unsigned char *p)
{
    return t->little ? cq_priv_le16(p) : cq_priv_be16(p);
}

static uint32_t integer(const CqTiff *t, const unsigned char *p)
{
    return t->little ? cq_priv_le32(p) : cq_priv_be32(p);
}

static uint32_t value(const CqTiff *t, CqTiffField f, int i)
{
    assert(i >= 0 && i < f.count);
    assert(f.element_bytes == 1 || f.element_bytes == 2 ||
           f.element_bytes == 4);
    const unsigned char *p = t->file.data + f.pos + i * f.element_bytes;
    if (f.element_bytes == 1)
        return p[0];
    return f.element_bytes == 2 ? word(t, p) : integer(t, p);
}

static int field(const CqTiff *t, int pos, CqTiffField *f)
{
    const unsigned char *p = t->file.data + pos;
    uint32_t type = word(t, p + 2);
    if (type != 1 && type != 3 && type != 4)
        return 0;
    int size = type == 3 ? 2 : (int)type;
    uint32_t count = integer(t, p + 4);
    if (!count || count > (uint32_t)(t->file.len_bytes / size))
        return CQ_CORRUPT;
    int bytes = (int)count * size;
    uint32_t offset = bytes > 4 ? integer(t, p + 8) : (uint32_t)(pos + 8);
    if (offset > (uint32_t)(t->file.len_bytes - bytes))
        return CQ_CORRUPT;
    *f = (CqTiffField){(int)offset, (int)count, size};
    return 1;
}

static int tag(CqTiff *t, int id, CqTiffField f)
{
    uint32_t raw = value(t, f, 0);
    int v = raw > CQ_BYTES ? CQ_BYTES : (int)raw;
    if (id == 256)
        t->width = v;
    else if (id == 257)
        t->height = v;
    else if (id == 258) {
        if (f.count > 4)
            return CQ_FORMAT;
        for (int i = 1; i < f.count; ++i) {
            if (value(t, f, i) != raw)
                return CQ_FORMAT;
        }
        t->depth = v;
    } else if (id == 259) {
        t->compression = v;
    } else if (id == 262) {
        t->photo = v;
    } else if (id == 273) {
        t->offsets = f;
    } else if (id == 274) {
        t->orientation = v;
    } else if (id == 277) {
        t->channels = v;
    } else if (id == 278) {
        t->rows = v;
    } else if (id == 279) {
        t->sizes = f;
    } else if (id == 317) {
        t->predictor = v;
    } else if (id == 320) {
        t->palette = f;
    } else if (id == 338) {
        t->alpha = v;
    } else if ((id == 266 || id == 284 || id == 339) && v != 1) {
        return CQ_FORMAT;
    }
    return CQ_OK;
}

static int layout(CqTiff *t)
{
    int code = cq_priv_dimensions(t->width, t->height);
    if (code < 0)
        return code;
    int depth = t->depth;
    if (depth != 1 && depth != 2 && depth != 4 && depth != 8 && depth != 16)
        return CQ_FORMAT;
    if (t->channels < 1 || t->channels > 4 || (depth < 8 && t->channels != 1))
        return CQ_FORMAT;
    if (t->photo < 0 || t->photo > 3 || (t->photo == 2 && t->channels < 3))
        return CQ_FORMAT;
    if (t->photo == 3 && (t->palette.count < (int)(3u << depth) ||
                          t->channels != 1 || t->palette.element_bytes != 2))
        return CQ_FORMAT;
    if (t->compression != 1 && t->compression != 5 && t->compression != 8 &&
        t->compression != 32946 && t->compression != 32773)
        return CQ_FORMAT;
    if (t->orientation < 1 || t->orientation > 8)
        return CQ_FORMAT;
    if (t->predictor != 1 && (t->predictor != 2 || depth < 8))
        return CQ_FORMAT;
    if (t->rows > t->height)
        t->rows = t->height;
    if (t->rows < 1)
        return CQ_FORMAT;
    int strips = 1 + (t->height - 1) / t->rows;
    if (t->offsets.count < strips || t->sizes.count < strips)
        return CQ_CORRUPT;
    t->stride_bytes = (t->width * depth * t->channels + 7) / 8;
    if (t->stride_bytes > CQ_BYTES / t->rows)
        return CQ_LIMIT;
    return CQ_OK;
}

static int directory(CqTiff *t)
{
    if (t->file.len_bytes < 8)
        return CQ_CORRUPT;
    const unsigned char *p = t->file.data;
    t->little = p[0] == 'I';
    if (p[1] != p[0] || word(t, p + 2) != 42)
        return CQ_FORMAT;
    uint32_t pos = integer(t, p + 4);
    if (pos > (uint32_t)t->file.len_bytes - 2)
        return CQ_CORRUPT;
    int n = (int)word(t, p + pos);
    int first = (int)pos + 2;
    if (!cq_priv_fits(t->file, first, n * 12))
        return CQ_CORRUPT;
    for (int i = 0; i < n; ++i) {
        int base = first + i * 12;
        CqTiffField f;
        int status = field(t, base, &f);
        if (status < 0)
            return status;
        if (status) {
            status = tag(t, (int)word(t, p + base), f);
            if (status < 0)
                return status;
        }
    }
    return layout(t);
}

static int packbits(CqBytes bytes, unsigned char *raw, int len_bytes)
{
    int pos = 0;
    int used_bytes = 0;
    for (int i = 0; i < bytes.len_bytes && used_bytes < len_bytes; ++i) {
        if (pos >= bytes.len_bytes)
            return CQ_CORRUPT;
        int c = bytes.data[pos++];
        if (c == 128)
            continue;
        int n = c < 128 ? c + 1 : 257 - c;
        if (n > len_bytes - used_bytes ||
            !cq_priv_fits(bytes, pos, c < 128 ? n : 1))
            return CQ_CORRUPT;
        if (c < 128) {
            (void)memcpy(raw + used_bytes, bytes.data + pos, (size_t)n);
            pos += n;
        } else {
            (void)memset(raw + used_bytes, bytes.data[pos++], (size_t)n);
        }
        used_bytes += n;
    }
    return used_bytes;
}

static int decompress(const CqTiff *t, int id, unsigned char *raw,
                      int len_bytes)
{
    uint32_t offset = value(t, t->offsets, id);
    uint32_t count = value(t, t->sizes, id);
    if (offset > (uint32_t)t->file.len_bytes ||
        count > (uint32_t)t->file.len_bytes - offset)
        return CQ_CORRUPT;
    CqBytes src = {t->file.data + offset, (int)count};
    int used_bytes = 0;
    switch (t->compression) {
    case 1:
        if (src.len_bytes < len_bytes)
            return CQ_CORRUPT;
        (void)memcpy(raw, src.data, (size_t)len_bytes);
        return CQ_OK;
    case 5:
        used_bytes = cq_priv_lzw(src, raw, len_bytes, 8, 1);
        break;
    case 8:
    case 32946:
        used_bytes = cq_priv_inflate(src, raw, len_bytes);
        break;
    case 32773:
        used_bytes = packbits(src, raw, len_bytes);
        break;
    default:
        return CQ_FORMAT;
    }
    return used_bytes == len_bytes ? CQ_OK : CQ_CORRUPT;
}

static void restore(const CqTiff *t, unsigned char *row)
{
    if (t->predictor != 2)
        return;
    if (t->depth == 8) {
        for (int i = t->channels; i < t->stride_bytes; ++i)
            row[i] = (unsigned char)(row[i] + row[i - t->channels]);
        return;
    }
    int step = 2 * t->channels;
    for (int i = step; i < t->stride_bytes; i += 2) {
        uint32_t n = word(t, row + i) + word(t, row + i - step);
        row[i + !t->little] = (unsigned char)n;
        row[i + t->little] = (unsigned char)(n >> 8);
    }
}

static uint32_t sample(const CqTiff *t, const unsigned char *row, int i)
{
    if (t->depth == 16)
        return word(t, row + i * 2);
    int bit = i * t->depth;
    int shift = 8 - t->depth - bit % 8;
    return ((unsigned)row[bit / 8] >> shift) & ((1u << t->depth) - 1u);
}

static uint32_t pixel(const CqTiff *t, const unsigned char *row, int x)
{
    uint32_t c[] = {0, 0, 0, 255};
    uint32_t max = (1u << t->depth) - 1u;
    if (t->photo == 3) {
        int index = (int)sample(t, row, x);
        for (int i = 0; i < 3; ++i)
            c[i] = value(t, t->palette,
                         index + (int)((uint32_t)i << t->depth)) >>
                   8;
    } else {
        for (int i = 0; i < t->channels; ++i) {
            uint32_t v = sample(t, row, x * t->channels + i);
            c[i] = (v * 255 + max / 2) / max;
        }
    }
    if (t->photo < 2) {
        c[3] = t->channels == 2 ? c[1] : 255;
        if (!t->photo)
            c[0] = 255 - c[0];
        c[1] = c[0];
        c[2] = c[0];
    }
    if (t->alpha == 1 && c[3]) {
        for (int i = 0; i < 3; ++i) {
            uint32_t v = (c[i] * 255 + c[3] / 2) / c[3];
            c[i] = v > 255 ? 255 : v;
        }
    }
    return (c[3] << 24) | (c[0] << 16) | (c[1] << 8) | c[2];
}

static void put_row(const CqTiff *t, CqImage *image, unsigned char *row, int y)
{
    int o = t->orientation;
    int flip_x = o == 2 || o == 3 || o == 7 || o == 8;
    int flip_y = o == 3 || o == 4 || o == 6 || o == 7;
    int v = flip_y ? t->height - y - 1 : y;
    restore(t, row);
    for (int x = 0; x < t->width; ++x) {
        int u = flip_x ? t->width - x - 1 : x;
        int i = o < 5 ? v * t->width + u : u * t->height + v;
        image->pixels[i] = pixel(t, row, x);
    }
}

CqImage *cq_priv_tiff_read(CqBytes bytes, int *status)
{
    CqTiff t = {.file = bytes,
                .rows = CQ_SIDE,
                .compression = 1,
                .predictor = 1,
                .depth = 1,
                .channels = 1,
                .orientation = 1};
    *status = directory(&t);
    if (*status < 0)
        return NULL;
    int w = t.orientation < 5 ? t.width : t.height;
    int h = t.orientation < 5 ? t.height : t.width;
    CqImage *image = cq_image_alloc(w, h, 0, status);
    if (!image)
        return NULL;
    unsigned char *raw = cq_priv_array_alloc(t.rows, (size_t)t.stride_bytes);
    if (!raw) {
        cq_image_free(&image);
        *status = CQ_MEMORY;
        return NULL;
    }
    for (int y = 0; y < t.height; y += t.rows) {
        int n = t.rows < t.height - y ? t.rows : t.height - y;
        *status = decompress(&t, y / t.rows, raw, n * t.stride_bytes);
        if (*status < 0)
            break;
        for (int j = 0; j < n; ++j)
            put_row(&t, image, raw + j * t.stride_bytes, y + j);
    }
    free(raw);
    if (*status < 0)
        cq_image_free(&image);
    return image;
}

static void entry(CqWriter *out, uint32_t tag_id, uint32_t type, uint32_t n,
                  uint32_t data)
{
    cq_priv_u16(out, tag_id);
    cq_priv_u16(out, type);
    cq_priv_u32(out, n);
    cq_priv_u32(out, data);
}

void cq_priv_tiff_write(CqWriter *out, const CqImage *image, int dpi)
{
    uint32_t w = (uint32_t)image->width;
    uint32_t h = (uint32_t)image->height;
    assert(w > 0 && w <= CQ_SIDE);
    assert(h > 0 && h <= CQ_SIDE);
    uint32_t end = 8 + 2 + 15 * 12 + 4;
    cq_priv_text(out, "II");
    cq_priv_u16(out, 42);
    cq_priv_u32(out, 8);
    cq_priv_u16(out, 15);
    entry(out, 256, 4, 1, w);
    entry(out, 257, 4, 1, h);
    entry(out, 258, 3, 4, end);
    entry(out, 259, 3, 1, 1);
    entry(out, 262, 3, 1, 2);
    entry(out, 273, 4, 1, end + 16);
    entry(out, 274, 3, 1, 1);
    entry(out, 277, 3, 1, 4);
    entry(out, 278, 4, 1, h);
    entry(out, 279, 4, 1, w * h * 4);
    entry(out, 282, 5, 1, end + 8);
    entry(out, 283, 5, 1, end + 8);
    entry(out, 284, 3, 1, 1);
    entry(out, 296, 3, 1, 2);
    entry(out, 338, 3, 1, 2);
    cq_priv_u32(out, 0);
    for (int i = 0; i < 4; ++i)
        cq_priv_u16(out, 8);
    cq_priv_u32(out, (uint32_t)dpi);
    cq_priv_u32(out, 1);
    cq_priv_write_pixels(out, image->pixels, image->width * image->height,
                         CQ_RGBA8);
}
