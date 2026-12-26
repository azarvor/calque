#include "stream.h"

#include <assert.h>
#include <string.h>

typedef struct CqBitmap {
    CqBytes file;
    int width;
    int height;
    int top;
    int depth;
    int method;
    int stride_bytes;
    int offset_bytes;
    int icon;
    int colors;
    uint32_t palette[256];
    uint32_t masks[4];
} CqBitmap;

static int dimensions(CqBitmap *bmp, const unsigned char *p, int header)
{
    uint32_t w = header == 12 ? cq_priv_le16(p + 4) : cq_priv_le32(p + 4);
    uint32_t h = header == 12 ? cq_priv_le16(p + 6) : cq_priv_le32(p + 8);
    if (h > 0x7fffffffu) {
        h = 0u - h;
        bmp->top = 1;
    }
    if (bmp->icon)
        h /= 2;
    if (!w || !h || w > CQ_SIDE || h > CQ_SIDE || w > CQ_PIXELS / h)
        return CQ_LIMIT;
    bmp->width = (int)w;
    bmp->height = (int)h;
    bmp->depth = (int)cq_priv_le16(p + (header == 12 ? 10 : 14));
    int bits = bmp->depth;
    if (bits != 1 && bits != 4 && bits != 8 && bits != 16 && bits != 24 &&
        bits != 32)
        return CQ_FORMAT;
    bmp->stride_bytes = ((bmp->width * bits + 31) / 32) * 4;
    return CQ_OK;
}

static int masks(CqBitmap *bmp, const unsigned char *p, int header, int *offset)
{
    if (bmp->method == 3 || bmp->method == 6) {
        if (bmp->depth != 16 && bmp->depth != 32)
            return CQ_FORMAT;
        int n = header >= 56 || bmp->method == 6 ? 4 : 3;
        if (header != 40 && header < 40 + n * 4)
            return CQ_CORRUPT;
        if (header == 40) {
            if (!cq_priv_fits(bmp->file, *offset, n * 4))
                return CQ_CORRUPT;
            *offset += n * 4;
        }
        for (int i = 0; i < n; ++i)
            bmp->masks[i] = cq_priv_le32(p + 40 + 4 * i);
        if (!bmp->masks[0] || !bmp->masks[1] || !bmp->masks[2])
            return CQ_CORRUPT;
    } else if (bmp->depth == 16) {
        bmp->masks[0] = 0x7c00;
        bmp->masks[1] = 0x03e0;
        bmp->masks[2] = 0x001f;
    } else {
        bmp->masks[0] = 0xff0000;
        bmp->masks[1] = 0xff00;
        bmp->masks[2] = 0xff;
        if (bmp->icon)
            bmp->masks[3] = 0xff000000;
    }
    return CQ_OK;
}

static int palette(CqBitmap *bmp, const unsigned char *p, int header,
                   int *offset)
{
    if (bmp->depth > 8)
        return CQ_OK;
    int step = header == 12 ? 3 : 4;
    uint32_t n = header == 12 ? 0 : cq_priv_le32(p + 32);
    if (!n)
        n = 1u << bmp->depth;
    if (n > 256 || !cq_priv_fits(bmp->file, *offset, (int)n * step))
        return CQ_CORRUPT;
    bmp->colors = (int)n;
    for (int i = 0; i < bmp->colors; ++i) {
        const unsigned char *entry = bmp->file.data + *offset;
        uint32_t rgb = ((uint32_t)entry[2] << 16) | cq_priv_le16(entry);
        bmp->palette[i] = 0xff000000 | rgb;
        *offset += step;
    }
    return CQ_OK;
}

static int parse(CqBitmap *bmp)
{
    int base = bmp->icon ? 0 : 14;
    if (!cq_priv_fits(bmp->file, base, 12))
        return CQ_CORRUPT;
    const unsigned char *p = bmp->file.data + base;
    uint32_t len = cq_priv_le32(p);
    if (len != 12 && len != 40 && len != 52 && len != 56 && len != 108 &&
        len != 124)
        return CQ_FORMAT;
    int header = (int)len;
    if (!cq_priv_fits(bmp->file, base, header))
        return CQ_CORRUPT;
    int status = dimensions(bmp, p, header);
    if (status < 0)
        return status;
    uint32_t method = len == 12 ? 0 : cq_priv_le32(p + 16);
    if (method > 6 || method == 4 || method == 5)
        return CQ_FORMAT;
    if ((method == 1 && bmp->depth != 8) || (method == 2 && bmp->depth != 4))
        return CQ_CORRUPT;
    bmp->method = (int)method;
    int offset = base + header;
    status = masks(bmp, p, header, &offset);
    if (status < 0)
        return status;
    status = palette(bmp, p, header, &offset);
    if (status < 0)
        return status;
    if (!bmp->icon) {
        uint32_t actual = cq_priv_le32(bmp->file.data + 10);
        if (actual > (uint32_t)bmp->file.len_bytes || actual < (uint32_t)offset)
            return CQ_CORRUPT;
        offset = (int)actual;
    }
    /* Reject incomplete uncompressed rows before allocating a raster. */
    if (method != 1 && method != 2 &&
        bmp->height > (bmp->file.len_bytes - offset) / bmp->stride_bytes)
        return CQ_CORRUPT;
    bmp->offset_bytes = offset;
    return CQ_OK;
}

static uint32_t channel(uint32_t value, uint32_t mask)
{
    if (!mask)
        return 255;
    value &= mask;
    for (int i = 0; i < 32 && !(mask & 1); ++i) {
        mask >>= 1;
        value >>= 1;
    }
    return (uint32_t)(((uint64_t)value * 255 + mask / 2) / mask);
}

static uint32_t direct(const CqBitmap *bmp, const unsigned char *p)
{
    if (bmp->depth == 24)
        return 0xff000000 | ((uint32_t)p[2] << 16) | cq_priv_le16(p);
    uint32_t raw = bmp->depth == 16 ? cq_priv_le16(p) : cq_priv_le32(p);
    uint32_t r = channel(raw, bmp->masks[0]);
    uint32_t g = channel(raw, bmp->masks[1]);
    uint32_t b = channel(raw, bmp->masks[2]);
    uint32_t a = channel(raw, bmp->masks[3]);
    return (a << 24) | (r << 16) | (g << 8) | b;
}

static int raw_bitmap(const CqBitmap *bmp, CqImage *image)
{
    int w = bmp->width;
    int h = bmp->height;
    for (int y = 0; y < h; ++y) {
        int row = bmp->top ? y : h - 1 - y;
        const unsigned char *p = bmp->file.data + bmp->offset_bytes +
                                 row * bmp->stride_bytes;
        for (int x = 0; x < w; ++x) {
            int bit = bmp->depth * x;
            if (bmp->depth > 8) {
                image->pixels[y * w + x] = direct(bmp, p + bit / 8);
                continue;
            }
            int shift = 8 - bmp->depth - bit % 8;
            int id = (int)(((uint32_t)p[bit / 8] >> shift) &
                           ((1u << bmp->depth) - 1u));
            if (id >= bmp->colors)
                return CQ_CORRUPT;
            image->pixels[y * w + x] = bmp->palette[id];
        }
    }
    return CQ_OK;
}

static int run(const CqBitmap *bmp, uint32_t *dst, int pos, int count)
{
    int n = bmp->file.data[pos];
    int packed = bmp->depth == 4;
    int bytes = packed ? (count + 1) / 2 : count;
    int length = n ? 2 : 2 + bytes + (bytes & 1);
    if (!cq_priv_fits(bmp->file, pos, length))
        return CQ_CORRUPT;
    for (int i = 0; i < count; ++i) {
        int offset = packed ? i / 2 : i;
        int id = bmp->file.data[pos + (n ? 1 : 2 + offset)];
        if (packed)
            id = (i & 1) ? id & 15 : id >> 4;
        if (id >= bmp->colors)
            return CQ_CORRUPT;
        dst[i] = bmp->palette[id];
    }
    return length;
}

static int encoded(const CqBitmap *bmp, CqImage *image)
{
    int x = 0;
    int y = 0;
    int pos = bmp->offset_bytes;
    for (int i = 0; i < bmp->width * bmp->height; ++i)
        image->pixels[i] = bmp->palette[0];
    for (int i = 0; i < bmp->file.len_bytes / 2; ++i) {
        if (!cq_priv_fits(bmp->file, pos, 2))
            return CQ_CORRUPT;
        const unsigned char *p = bmp->file.data + pos;
        if (p[0] || p[1] > 2) {
            int count = p[0] ? p[0] : p[1];
            if (y >= bmp->height || count > bmp->width - x)
                return CQ_CORRUPT;
            int row = bmp->top ? y : bmp->height - y - 1;
            uint32_t *dst = image->pixels + row * bmp->width + x;
            int size = run(bmp, dst, pos, count);
            if (size < 0)
                return size;
            x += count;
            pos += size;
        } else if (p[1] == 1) {
            return CQ_OK;
        } else if (p[1] == 0) {
            x = 0;
            ++y;
            pos += 2;
        } else {
            if (!cq_priv_fits(bmp->file, pos, 4))
                return CQ_CORRUPT;
            x += p[2];
            y += p[3];
            pos += 4;
        }
        if (x > bmp->width || y > bmp->height)
            return CQ_CORRUPT;
    }
    return CQ_CORRUPT;
}

static void icon_mask(const CqBitmap *bmp, CqImage *image)
{
    int w = image->width;
    int h = image->height;
    if (bmp->depth == 32) {
        for (int i = 0; i < w * h; ++i) {
            if (image->pixels[i] >> 24)
                return;
        }
    }
    int start = bmp->offset_bytes + h * bmp->stride_bytes;
    int stride_bytes = (w + 31) / 32 * 4;
    if (!cq_priv_fits(bmp->file, start, h * stride_bytes))
        return;
    for (int y = 0; y < h; ++y) {
        int row = bmp->top ? y : h - 1 - y;
        const unsigned char *p = bmp->file.data + start + row * stride_bytes;
        for (int x = 0; x < w; ++x) {
            uint32_t *pixel = &image->pixels[y * w + x];
            if (p[x / 8] & (128 >> (x % 8)))
                *pixel &= 0xffffff;
            else
                *pixel |= 0xff000000;
        }
    }
}

static CqImage *decode(CqBytes bytes, int icon, int *status)
{
    CqBitmap bmp = {.file = bytes, .icon = icon};
    *status = parse(&bmp);
    if (*status < 0)
        return NULL;
    CqImage *image = cq_image_alloc(bmp.width, bmp.height, 0, status);
    if (!image)
        return NULL;
    if (bmp.method == 1 || bmp.method == 2)
        *status = encoded(&bmp, image);
    else
        *status = raw_bitmap(&bmp, image);
    if (*status < 0)
        cq_image_free(&image);
    else if (icon)
        icon_mask(&bmp, image);
    return image;
}

CqImage *cq_priv_bmp_read(CqBytes bytes, int *status)
{
    return decode(bytes, 0, status);
}

CqImage *cq_priv_ico_read(CqBytes bytes, int *status)
{
    *status = CQ_CORRUPT;
    if (bytes.len_bytes < 22)
        return NULL;
    int count = (int)cq_priv_le16(bytes.data + 4);
    if (count < 1 || !cq_priv_fits(bytes, 6, 16 * count))
        return NULL;
    CqBytes chosen = {0};
    int best = 0;
    for (int i = 0; i < count; ++i) {
        const unsigned char *p = bytes.data + 6 + 16 * i;
        int width = p[0] ? p[0] : 256;
        int height = p[1] ? p[1] : 256;
        uint32_t size = cq_priv_le32(p + 8);
        uint32_t offset = cq_priv_le32(p + 12);
        if (offset > (uint32_t)bytes.len_bytes ||
            size > (uint32_t)bytes.len_bytes - offset)
            continue;
        int score = width * height * 64 + (int)cq_priv_le16(p + 6);
        if (size >= 12 && score > best) {
            chosen = (CqBytes){bytes.data + offset, (int)size};
            best = score;
        }
    }
    if (!chosen.data)
        return NULL;
    if (!memcmp(chosen.data, "\x89PNG", 4))
        return cq_priv_png_read(chosen, status);
    return decode(chosen, 1, status);
}

static void bmp_header(CqWriter *out, const CqImage *image, int dpi)
{
    uint32_t size = (uint32_t)(image->width * image->height) * 4u;
    uint32_t res = (uint32_t)(dpi * 10000 + 127) / 254u;
    cq_priv_text(out, "BM");
    cq_priv_u32(out, 122 + size);
    cq_priv_u32(out, 0);
    cq_priv_u32(out, 122);
    cq_priv_u32(out, 108);
    cq_priv_u32(out, (uint32_t)image->width);
    cq_priv_u32(out, (uint32_t)image->height);
    cq_priv_u16(out, 1);
    cq_priv_u16(out, 32);
    cq_priv_u32(out, 3);
    cq_priv_u32(out, size);
    cq_priv_u32(out, res);
    cq_priv_u32(out, res);
    cq_priv_u32(out, 0);
    cq_priv_u32(out, 0);
    cq_priv_u32(out, 0xff0000);
    cq_priv_u32(out, 0xff00);
    cq_priv_u32(out, 0xff);
    cq_priv_u32(out, 0xff000000);
    cq_priv_u32(out, 0x73524742);
    for (int i = 0; i < 12; ++i)
        cq_priv_u32(out, 0);
}

void cq_priv_bmp_write(CqWriter *out, const CqImage *image, int dpi)
{
    assert(image->width > 0 && image->width <= CQ_SIDE);
    assert(image->height > 0 && image->height <= CQ_SIDE);
    bmp_header(out, image, dpi);
    for (int y = image->height - 1; y >= 0 && !out->status; --y) {
        const uint32_t *row = image->pixels + y * image->width;
        cq_priv_write_pixels(out, row, image->width, CQ_BGRA8);
    }
}
