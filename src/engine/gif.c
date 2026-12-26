#include "stream.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

#include "deflate.h"

typedef struct CqGif {
    CqBytes file;
    int offset_bytes;
    int width;
    int height;
    int x;
    int y;
    int w;
    int h;
    int interlaced;
    int transparent;
    int count;
    uint32_t colors[256];
    uint32_t background;
} CqGif;

static int palette(CqGif *gif, unsigned flags)
{
    if (!(flags & 128))
        return CQ_OK;
    gif->count = (int)(2u << (flags & 7u));
    if (!cq_priv_fits(gif->file, gif->offset_bytes, 3 * gif->count))
        return CQ_CORRUPT;
    for (int i = 0; i < gif->count; ++i) {
        const unsigned char *p = gif->file.data + gif->offset_bytes;
        gif->colors[i] = 0xff000000 | ((uint32_t)p[0] << 16) |
                         cq_priv_be16(p + 1);
        gif->offset_bytes += 3;
    }
    return CQ_OK;
}

static int blocks(CqGif *gif, unsigned char *out)
{
    int len_bytes = 0;
    for (int i = 0;
         i < gif->file.len_bytes && gif->offset_bytes < gif->file.len_bytes;
         ++i) {
        int n = gif->file.data[gif->offset_bytes++];
        if (!n)
            return len_bytes;
        if (!cq_priv_fits(gif->file, gif->offset_bytes, n))
            return CQ_CORRUPT;
        if (out)
            (void)memcpy(out + len_bytes, gif->file.data + gif->offset_bytes,
                         (size_t)n);
        len_bytes += n;
        gif->offset_bytes += n;
    }
    return CQ_CORRUPT;
}

static int frame(CqGif *gif)
{
    if (!cq_priv_fits(gif->file, gif->offset_bytes, 9))
        return CQ_CORRUPT;
    const unsigned char *p = gif->file.data + gif->offset_bytes;
    gif->x = (int)cq_priv_le16(p);
    gif->y = (int)cq_priv_le16(p + 2);
    gif->w = (int)cq_priv_le16(p + 4);
    gif->h = (int)cq_priv_le16(p + 6);
    gif->interlaced = (p[8] & 64) != 0;
    gif->offset_bytes += 9;
    if (!gif->w || !gif->h || gif->x + gif->w > gif->width ||
        gif->y + gif->h > gif->height)
        return CQ_CORRUPT;
    return palette(gif, p[8]);
}

static int header(CqGif *gif)
{
    if (gif->file.len_bytes < 13)
        return CQ_CORRUPT;
    const unsigned char *p = gif->file.data;
    gif->width = (int)cq_priv_le16(p + 6);
    gif->height = (int)cq_priv_le16(p + 8);
    int code = cq_priv_dimensions(gif->width, gif->height);
    if (code < 0)
        return code;
    gif->offset_bytes = 13;
    if (palette(gif, p[10]) < 0)
        return CQ_CORRUPT;
    if (p[11] < gif->count)
        gif->background = gif->colors[p[11]];
    for (int i = 0;
         i < gif->file.len_bytes && gif->offset_bytes < gif->file.len_bytes;
         ++i) {
        unsigned tag = p[gif->offset_bytes++];
        if (tag == 0x2c)
            return frame(gif);
        if (tag != 0x21 || !cq_priv_fits(gif->file, gif->offset_bytes, 1))
            return CQ_CORRUPT;
        int label = p[gif->offset_bytes++];
        if (label == 0xf9 && cq_priv_fits(gif->file, gif->offset_bytes, 5)) {
            const unsigned char *data = p + gif->offset_bytes;
            if (data[0] == 4 && (data[1] & 1))
                gif->transparent = data[4];
        }
        if (blocks(gif, NULL) < 0)
            return CQ_CORRUPT;
    }
    return CQ_CORRUPT;
}

static int fill(const CqGif *gif, const unsigned char *pixels, CqImage *image)
{
    static const int start[] = {0, 4, 2, 1, 0};
    static const int step[] = {8, 8, 4, 2, 1};
    int pos = 0;
    int first = gif->interlaced ? 0 : 4;
    int end = gif->interlaced ? 4 : 5;
    if (gif->transparent < 0 && gif->w * gif->h != gif->width * gif->height) {
        for (int i = 0; i < gif->width * gif->height; ++i)
            image->pixels[i] = gif->background;
    }
    for (int k = first; k < end; ++k) {
        for (int y = start[k]; y < gif->h; y += step[k]) {
            int row = (y + gif->y) * gif->width + gif->x;
            for (int x = 0; x < gif->w; ++x) {
                int id = pixels[pos++];
                if (id >= gif->count)
                    return CQ_CORRUPT;
                uint32_t c = gif->colors[id];
                if (id == gif->transparent)
                    c &= 0xffffff;
                image->pixels[row + x] = c;
            }
        }
    }
    assert(pos == gif->w * gif->h);
    return CQ_OK;
}

CqImage *cq_priv_gif_read(CqBytes bytes, int *status)
{
    CqGif gif = {.file = bytes, .transparent = -1};
    *status = header(&gif);
    if (*status < 0)
        return NULL;
    *status = CQ_CORRUPT;
    if (!gif.count || !cq_priv_fits(bytes, gif.offset_bytes, 2))
        return NULL;
    int bits = bytes.data[gif.offset_bytes++];
    if (bits < 2 || bits > 8)
        return NULL;
    int start = gif.offset_bytes;
    int len_bytes = blocks(&gif, NULL);
    if (len_bytes <= 0)
        return NULL;
    int nb_pixels = gif.w * gif.h;
    unsigned char *stream = malloc((size_t)len_bytes);
    unsigned char *pixels = stream ? malloc((size_t)nb_pixels) : NULL;
    CqImage *image = NULL;
    if (!pixels) {
        *status = CQ_MEMORY;
    } else {
        /* Only the first frame is needed. Skip any following animation. */
        gif.offset_bytes = start;
        CqBytes packed = {stream, blocks(&gif, stream)};
        if (packed.len_bytes == len_bytes &&
            cq_priv_lzw(packed, pixels, nb_pixels, bits, 0) == nb_pixels)
            image = cq_image_alloc(gif.width, gif.height, 0, status);
    }
    if (image)
        *status = fill(&gif, pixels, image);
    free(pixels);
    free(stream);
    if (*status < 0)
        cq_image_free(&image);
    return image;
}
