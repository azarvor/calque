#include "stream.h"

#include <assert.h>

typedef struct CqTga {
    CqBytes file;
    int pos;
    int indexed;
    int gray;
    int rle;
    int sample_bytes;
    int first;
    int count;
    int entry_bytes;
    int depth;
    int flags;
} CqTga;

static int parse(CqTga *tga)
{
    if (tga->file.len_bytes < 18)
        return CQ_FORMAT;
    const unsigned char *p = tga->file.data;
    int type = p[2] & 7;
    if (type < 1 || type > 3 || p[2] > 11 || p[1] > 1 || (p[17] & 192))
        return CQ_FORMAT;
    tga->indexed = type == 1;
    tga->gray = type == 3;
    tga->rle = (p[2] & 8) != 0;
    tga->flags = p[17];
    tga->sample_bytes = (p[16] + 7) / 8;
    tga->depth = tga->indexed ? p[7] : p[16];
    if (tga->indexed && (!p[1] || (p[16] != 8 && p[16] != 16)))
        return CQ_FORMAT;
    int bits = tga->depth;
    if (tga->gray) {
        if (bits != 8 && bits != 16)
            return CQ_FORMAT;
    } else if (bits != 15 && bits != 16 && bits != 24 && bits != 32) {
        return CQ_FORMAT;
    }
    tga->pos = 18 + p[0];
    if (p[1]) {
        tga->first = (int)cq_priv_le16(p + 3);
        tga->count = (int)cq_priv_le16(p + 5);
        tga->entry_bytes = (p[7] + 7) / 8;
        tga->pos += tga->count * tga->entry_bytes;
    }
    if (tga->pos >= tga->file.len_bytes)
        return CQ_CORRUPT;
    return CQ_OK;
}

static uint32_t direct(const CqTga *tga, const unsigned char *p)
{
    if (tga->gray) {
        uint32_t a = tga->depth == 16 ? p[1] : 255u;
        return (a << 24) | (0x010101u * p[0]);
    }
    if (tga->depth >= 24) {
        uint32_t a = tga->depth == 32 ? p[3] : 255u;
        return (a << 24) | ((uint32_t)p[2] << 16) | cq_priv_le16(p);
    }
    uint32_t v = cq_priv_le16(p);
    uint32_t r = ((v >> 10) & 31) * 255 / 31;
    uint32_t g = ((v >> 5) & 31) * 255 / 31;
    uint32_t b = (v & 31) * 255 / 31;
    uint32_t a = (tga->flags & 15) && !(v & 0x8000) ? 0u : 255u;
    return (a << 24) | (r << 16) | (g << 8) | b;
}

static int read_pixel(CqTga *tga, uint32_t *value)
{
    if (!cq_priv_fits(tga->file, tga->pos, tga->sample_bytes))
        return CQ_CORRUPT;
    const unsigned char *p = tga->file.data + tga->pos;
    tga->pos += tga->sample_bytes;
    if (tga->indexed) {
        int id = (tga->sample_bytes == 1 ? p[0] : (int)cq_priv_le16(p)) -
                 tga->first;
        if (id < 0 || id >= tga->count)
            return CQ_CORRUPT;
        int offset = 18 + tga->file.data[0] + id * tga->entry_bytes;
        p = tga->file.data + offset;
    }
    *value = direct(tga, p);
    return CQ_OK;
}

static int decode(CqTga *tga, CqImage *image)
{
    int total = image->width * image->height;
    int pos = 0;
    for (int i = 0; i < total && pos < total; ++i) {
        if (tga->pos >= tga->file.len_bytes)
            return CQ_CORRUPT;
        int command = tga->rle ? tga->file.data[tga->pos++] : 0;
        int count = 1 + (command & 127);
        if (count > total - pos)
            return CQ_CORRUPT;
        uint32_t value = 0;
        for (int j = 0; j < count; ++j) {
            if ((!j || command < 128) && read_pixel(tga, &value) < 0)
                return CQ_CORRUPT;
            int x = pos % image->width;
            int y = pos / image->width;
            if (tga->flags & 16)
                x = image->width - 1 - x;
            if (!(tga->flags & 32))
                y = image->height - 1 - y;
            image->pixels[y * image->width + x] = value;
            ++pos;
        }
    }
    return CQ_OK;
}

CqImage *cq_priv_tga_read(CqBytes bytes, int *status)
{
    CqTga tga = {.file = bytes};
    *status = parse(&tga);
    if (*status < 0)
        return NULL;
    int w = (int)cq_priv_le16(bytes.data + 12);
    int h = (int)cq_priv_le16(bytes.data + 14);
    *status = cq_priv_dimensions(w, h);
    if (*status < 0)
        return NULL;
    int available_bytes = bytes.len_bytes - tga.pos;
    if (!tga.rle && w * h > available_bytes / tga.sample_bytes) {
        *status = CQ_CORRUPT;
        return NULL;
    }
    CqImage *image = cq_image_alloc(w, h, 0, status);
    if (!image)
        return NULL;
    *status = decode(&tga, image);
    if (*status < 0)
        cq_image_free(&image);
    return image;
}

void cq_priv_tga_write(CqWriter *out, const CqImage *image)
{
    assert(image->width > 0 && image->width <= CQ_SIDE);
    assert(image->height > 0 && image->height <= CQ_SIDE);
    cq_priv_u16(out, 0);
    cq_priv_u8(out, 2);
    cq_priv_u32(out, 0);
    cq_priv_u32(out, 0);
    cq_priv_u8(out, 0);
    cq_priv_u16(out, (uint32_t)image->width);
    cq_priv_u16(out, (uint32_t)image->height);
    cq_priv_u8(out, 32);
    cq_priv_u8(out, 40);
    cq_priv_write_pixels(out, image->pixels, image->width * image->height,
                         CQ_BGRA8);
    cq_priv_u32(out, 0);
    cq_priv_u32(out, 0);
    cq_priv_write(out, "TRUEVISION-XFILE.", 18);
}
