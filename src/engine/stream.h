#ifndef CQ_STREAM_H
#define CQ_STREAM_H

#include <stdio.h>

#include "core.h"

enum { CQ_PATH = 4096, CQ_BYTES = 268435456 };

typedef enum CqFormat {
    CQ_FMT_UNKNOWN,
    CQ_FMT_PNG,
    CQ_FMT_BMP,
    CQ_FMT_PPM,
    CQ_FMT_PAM,
    CQ_FMT_JPEG,
    CQ_FMT_GIF,
    CQ_FMT_TIFF,
    CQ_FMT_TGA,
    CQ_FMT_ICO,
    CQ_FMT_SVG,
    CQ_FMT_PDF,
    CQ_FMT_EPS,
    CQ_FMT_AI,
    CQ_FMT_EMF,
    CQ_FMT_DXF
} CqFormat;

/** Borrowed byte range. NULL is valid only for an empty view. */
typedef struct CqBytes {
    const unsigned char *data;
    int len_bytes;
} CqBytes;

/**
 * A writer either counts bytes, borrows a memory range or owns an open file.
 * The first error stops output. Always close a successfully opened file.
 */
typedef struct CqWriter {
    FILE *file;
    const char *path; ///< Destination borrowed until close.
    char temp[CQ_PATH]; ///< Empty when creating a new file exclusively.
    int status;
    int written_bytes;
    unsigned char *buffer;
    int capacity_bytes;
    int measure; ///< Count bytes without reading the payload.
} CqWriter;

static inline uint32_t cq_priv_le16(const unsigned char *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8);
}

static inline uint32_t cq_priv_be16(const unsigned char *p)
{
    return ((uint32_t)p[0] << 8) | p[1];
}

static inline uint32_t cq_priv_le32(const unsigned char *p)
{
    return cq_priv_le16(p) | (cq_priv_le16(p + 2) << 16);
}

static inline uint32_t cq_priv_be32(const unsigned char *p)
{
    return (cq_priv_be16(p) << 16) | cq_priv_be16(p + 2);
}

/** Check a subrange without adding offsets or forming any pointers. */
static inline int cq_priv_fits(CqBytes b, int offset_bytes, int len_bytes)
{
    return offset_bytes >= 0 && offset_bytes <= b.len_bytes && len_bytes >= 0 &&
           len_bytes <= b.len_bytes - offset_bytes &&
           (b.data || b.len_bytes == 0);
}

CqFormat cq_priv_format(const char *path);
int cq_priv_equal(const char *a, const char *b);
FILE *cq_priv_input_open(const char *path);
/** Close the input even after a parse error, preserving the first error. */
int cq_priv_input_close(FILE *file, int status);

/**
 * Read a bounded text file, including its last line even without a newline.
 * @param path Nonempty UTF-8 path.
 * @param dst Scratch space. On error its contents are unspecified.
 * @param capacity_bytes Destination size including room for a trailing NUL.
 * @return Byte count without the terminator, or a negative status.
 */
int cq_priv_read_text(const char *path, char *dst, size_t capacity_bytes);

/** Return an owned block to free(), or NULL with *len_bytes set to zero. */
unsigned char *cq_priv_read(const char *path, int *len_bytes, int *status);
int cq_priv_writer_open(CqWriter *out, const char *path, int replace);
int cq_priv_writer_close(CqWriter *out);
/** Append a possibly overlapping range. A zero length allows NULL. */
void cq_priv_write(CqWriter *out, const void *data, int len_bytes);
void cq_priv_print(CqWriter *out, const char *format, ...);
void cq_priv_text(CqWriter *out, const char *s);
void cq_priv_decimal(CqWriter *out, double value, int precision);
void cq_priv_u8(CqWriter *out, uint32_t value);
void cq_priv_u16(CqWriter *out, uint32_t value);
void cq_priv_u32(CqWriter *out, uint32_t value);
void cq_priv_be(CqWriter *out, uint32_t value);

/**
 * Return an owned export buffer to free(). The trailing NUL is excluded
 * from *len_bytes. On failure return NULL, zero *len_bytes and set *status.
 */
unsigned char *cq_priv_vector_alloc(const CqDrawing *d, const CqOptions *opts,
                                    CqFormat format, int *len_bytes,
                                    int *status);
/** Decode the borrowed file without retaining any view of it. */
CqImage *cq_priv_decode(CqBytes bytes, int *status);

typedef enum CqPixelOrder { CQ_RGBA8, CQ_BGRA8 } CqPixelOrder;

/** Serialize straight 0xAARRGGBB pixels. Output must not overlap pixels. */
void cq_priv_write_pixels(CqWriter *out, const uint32_t *pixels, int nb_pixels,
                          CqPixelOrder order);

CqImage *cq_priv_png_read(CqBytes bytes, int *status);
CqImage *cq_priv_pnm_read(CqBytes bytes, int *status);
CqImage *cq_priv_bmp_read(CqBytes bytes, int *status);
CqImage *cq_priv_jpeg_read(CqBytes bytes, int *status);
CqImage *cq_priv_gif_read(CqBytes bytes, int *status);
CqImage *cq_priv_tiff_read(CqBytes bytes, int *status);
CqImage *cq_priv_tga_read(CqBytes bytes, int *status);
CqImage *cq_priv_ico_read(CqBytes bytes, int *status);
void cq_priv_bmp_write(CqWriter *out, const CqImage *image, int dpi);
void cq_priv_pnm_write(CqWriter *out, const CqImage *image, int alpha);
void cq_priv_png_write(CqWriter *out, const CqImage *image, int dpi);
void cq_priv_tiff_write(CqWriter *out, const CqImage *image, int dpi);
void cq_priv_jpeg_write(CqWriter *out, const CqImage *image, int dpi);
void cq_priv_tga_write(CqWriter *out, const CqImage *image);

#endif
