#include "stream.h"

#include <stdlib.h>
#include <string.h>

CqImage *cq_priv_decode(CqBytes bytes, int *status)
{
    if (bytes.len_bytes > CQ_BYTES) {
        *status = CQ_LIMIT;
        return NULL;
    }
    *status = CQ_CORRUPT;
    if (!cq_priv_fits(bytes, 0, 4))
        return NULL;
    const unsigned char *p = bytes.data;
    if (!memcmp(p, "\x89PNG", 4))
        return cq_priv_png_read(bytes, status);
    if (p[0] == 255 && p[1] == 216)
        return cq_priv_jpeg_read(bytes, status);
    if (p[0] == 'B' && p[1] == 'M')
        return cq_priv_bmp_read(bytes, status);
    if (!memcmp(p, "GIF8", 4))
        return cq_priv_gif_read(bytes, status);
    if ((p[0] == 'I' || p[0] == 'M') && p[0] == p[1])
        return cq_priv_tiff_read(bytes, status);
    if (p[0] == 'P' && p[1] >= '1' && p[1] <= '7')
        return cq_priv_pnm_read(bytes, status);
    if (!memcmp(p, "\0\0\1\0", 4))
        return cq_priv_ico_read(bytes, status);
    return cq_priv_tga_read(bytes, status);
}

CqImage *cq_image_read(const char *path, unsigned flags, int *status)
{
    cq_priv_status(status, CQ_INVALID);
    if (!path || !*path || flags)
        return NULL;
    int code;
    int length;
    unsigned char *data = cq_priv_read(path, &length, &code);
    CqImage *image = NULL;
    if (data)
        image = cq_priv_decode((CqBytes){data, length}, &code);
    free(data);
    const char *suffix = strrchr(path, '.');
    /* The tree receives the literal suffix after two loader substitutions. The
       decoder accepts more variants. */
    if (image && suffix &&
        (!strcmp(suffix, ".bmp") || !strcmp(suffix, ".jpeg") ||
         !strcmp(suffix, ".jpg") || !strcmp(suffix, ".png") ||
         !strcmp(suffix, ".tif") || !strcmp(suffix, ".tiff")))
        image->attributes |= CQ_IMAGE_KNOWN_SUFFIX;
    cq_priv_status(status, code);
    return image;
}

/* TIFF and PAM store RGBA. TGA and BMP store BGRA. Use a fixed block so
   even a very wide row never needs a separate allocation or per-pixel I/O. */
void cq_priv_write_pixels(CqWriter *out, const uint32_t *pixels, int nb_pixels,
                          CqPixelOrder order)
{
    enum { CQ_BLOCK_PIXELS = 1024 };
    unsigned char block[4 * CQ_BLOCK_PIXELS];
    if (out->status < 0 || !nb_pixels)
        return;
    if (!pixels || nb_pixels < 0 || nb_pixels > CQ_PIXELS ||
        (order != CQ_RGBA8 && order != CQ_BGRA8)) {
        out->status = CQ_INVALID;
        return;
    }

    int first = order == CQ_RGBA8 ? 16 : 0;
    int third = 16 - first;
    while (nb_pixels && !out->status) {
        int count = nb_pixels < CQ_BLOCK_PIXELS ? nb_pixels : CQ_BLOCK_PIXELS;
        for (int i = 0; i < count; ++i) {
            uint32_t color = pixels[i];
            block[4 * i] = (unsigned char)(color >> first);
            block[4 * i + 1] = (unsigned char)(color >> 8);
            block[4 * i + 2] = (unsigned char)(color >> third);
            block[4 * i + 3] = (unsigned char)(color >> 24);
        }
        cq_priv_write(out, block, 4 * count);
        pixels += count;
        nb_pixels -= count;
    }
}

int cq_image_write(const CqImage *image, const char *path,
                   const CqOptions *options, unsigned flags)
{
    if (!image || !image->pixels || !path || !*path || flags)
        return CQ_INVALID;
    if (cq_priv_dimensions(image->width, image->height) < 0)
        return CQ_INVALID;
    CqFormat format = cq_priv_format(path);
    if (format < CQ_FMT_PNG || format > CQ_FMT_TGA || format == CQ_FMT_GIF)
        return CQ_FORMAT;
    int replace = options ? options->v[CQ_REPLACE] : 0;
    int dpi = options ? options->v[CQ_DPI] : 72;
    CqWriter out;
    int status = cq_priv_writer_open(&out, path, replace);
    if (status < 0)
        return status;
    switch (format) {
    case CQ_FMT_PNG:
        cq_priv_png_write(&out, image, dpi);
        break;
    case CQ_FMT_BMP:
        cq_priv_bmp_write(&out, image, dpi);
        break;
    case CQ_FMT_PPM:
    case CQ_FMT_PAM:
        cq_priv_pnm_write(&out, image, format == CQ_FMT_PAM);
        break;
    case CQ_FMT_JPEG:
        cq_priv_jpeg_write(&out, image, dpi);
        break;
    case CQ_FMT_TIFF:
        cq_priv_tiff_write(&out, image, dpi);
        break;
    case CQ_FMT_TGA:
        cq_priv_tga_write(&out, image);
        break;
    default:
        out.status = CQ_FORMAT;
    }
    return cq_priv_writer_close(&out);
}
