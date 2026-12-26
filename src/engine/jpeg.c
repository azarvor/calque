#include "jpeg.h"

#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

int cq_priv_zigzag(int n)
{
    static const unsigned char order[] = {
        0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5,
        12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28,
        35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
        58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63
    };
    assert(n >= 0 && n < 64);
    return order[n];
}

void cq_priv_basis_init(CqBasis *basis)
{
    double pi = acos(-1);
    for (int u = 0; u < 8; ++u) {
        double scale = u ? 0.5 : sqrt(0.125);
        for (int x = 0; x < 8; ++x)
            basis->value[u][x] = scale * cos((2 * x + 1) * u * pi / 16);
    }
}

static int quantization(CqJpeg *image, CqBytes bytes)
{
    int pos = 0;
    while (pos < bytes.len_bytes) {
        unsigned info = bytes.data[pos++];
        int table = (int)(info & 15u);
        int wide = (int)(info >> 4);
        if (table >= CQ_JPEG_TABLES || wide > 1)
            return CQ_CORRUPT;
        if (!cq_priv_fits(bytes, pos, 64 * (1 + wide)))
            return CQ_CORRUPT;
        for (int i = 0; i < CQ_JPEG_BLOCK; ++i) {
            uint32_t v = wide ? cq_priv_be16(bytes.data + pos) :
                                bytes.data[pos];
            if (!v)
                return CQ_CORRUPT;
            image->quant[table][cq_priv_zigzag(i)] = (uint16_t)v;
            pos += 1 + wide;
        }
    }
    return CQ_OK;
}

static int tables(CqJpeg *image, CqBytes bytes)
{
    int pos = 0;
    while (pos < bytes.len_bytes) {
        if (!cq_priv_fits(bytes, pos, 17))
            return CQ_CORRUPT;
        int info = bytes.data[pos++];
        if ((info & 15) >= CQ_JPEG_TABLES || info > 19)
            return CQ_CORRUPT;
        CqHuffman *table = &image->tables[info >> 4][info & 15];
        int code = 0;
        int count = 0;
        for (int i = 1; i <= 16; ++i) {
            int n = bytes.data[pos++];
            table->index[i] = count;
            table->first[i] = code;
            table->end[i] = code + n;
            if ((uint32_t)(code + n) >= (1u << i))
                return CQ_CORRUPT;
            count += n;
            code = (code + n) * 2;
        }
        if (!count || count > 256 || !cq_priv_fits(bytes, pos, count))
            return CQ_CORRUPT;
        table->count = count;
        (void)memcpy(table->codes, bytes.data + pos, (size_t)count);
        pos += count;
    }
    return CQ_OK;
}

static int planes_init(CqJpeg *image)
{
    /* Budget the padded arrays of all components together. Defer storage
       until the decoder has seen a validated scan for each component. */
    const int block_bytes = CQ_JPEG_BLOCK * (int)(sizeof(int16_t) + 1);
    int available = CQ_BYTES / block_bytes;
    int w = image->h * 8;
    int h = image->v * 8;
    image->columns = (image->width + w - 1) / w;
    image->rows = (image->height + h - 1) / h;
    for (int k = 0; k < image->count; ++k) {
        CqPlane *p = &image->plane[k];
        p->columns = image->columns * p->h;
        p->rows = image->rows * p->v;
        p->width = (image->width * p->h + image->h - 1) / image->h;
        p->height = (image->height * p->v + image->v - 1) / image->v;
        if (p->rows < 1 || p->columns < 1 || p->columns > available / p->rows)
            return CQ_LIMIT;
        available -= p->columns * p->rows;
        for (int i = 0; i < CQ_JPEG_BLOCK; ++i)
            p->progression[i] = -1;
    }
    return CQ_OK;
}

/* Samples are unnecessary until all entropy-coded data has been read. */
static int samples_init(CqJpeg *image)
{
    for (int i = 0; i < image->count; ++i) {
        const CqPlane *p = &image->plane[i];
        if (!p->coeffs || p->progression[0] < 0)
            return CQ_CORRUPT;
    }
    for (int i = 0; i < image->count; ++i) {
        CqPlane *p = &image->plane[i];
        p->samples = cq_priv_array_alloc(p->columns * p->rows, CQ_JPEG_BLOCK);
        if (!p->samples)
            return CQ_MEMORY;
    }
    return CQ_OK;
}

static int frame(CqJpeg *image, CqBytes bytes, int progressive)
{
    if (image->width || bytes.len_bytes < 6)
        return CQ_CORRUPT;
    const unsigned char *p = bytes.data;
    int n = p[5];
    if (p[0] != 8 || (n != 1 && n != 3 && n != 4))
        return CQ_FORMAT;
    image->width = (int)cq_priv_be16(p + 3);
    image->height = (int)cq_priv_be16(p + 1);
    int status = cq_priv_dimensions(image->width, image->height);
    if (status < 0)
        return status;
    if (bytes.len_bytes != 6 + n * 3)
        return CQ_CORRUPT;
    image->count = n;
    image->progressive = progressive;
    int units = 0;
    for (int i = 0; i < n; ++i) {
        CqPlane *plane = &image->plane[i];
        plane->id = p[6 + 3 * i];
        plane->h = p[7 + 3 * i] >> 4;
        plane->v = p[7 + 3 * i] & 15;
        plane->quant = p[8 + 3 * i];
        if (plane->quant >= CQ_JPEG_TABLES || plane->h < 1 || plane->h > 4 ||
            plane->v < 1 || plane->v > 4)
            return CQ_CORRUPT;
        if (plane->h > image->h)
            image->h = plane->h;
        if (plane->v > image->v)
            image->v = plane->v;
        units += plane->h * plane->v;
        for (int j = 0; j < i; ++j) {
            if (plane->id == image->plane[j].id)
                return CQ_CORRUPT;
        }
    }
    if (units > 10)
        return CQ_FORMAT;
    return planes_init(image);
}

int cq_priv_marker(CqJpeg *image)
{
    CqBytes file = image->file;
    if (image->offset_bytes >= file.len_bytes ||
        file.data[image->offset_bytes] != 255)
        return CQ_CORRUPT;
    while (image->offset_bytes < file.len_bytes) {
        int value = file.data[image->offset_bytes++];
        if (value != 255)
            return value;
    }
    return CQ_CORRUPT;
}

static int orientation(CqBytes b)
{
    if (b.len_bytes < 16 || memcmp(b.data, "Exif\0\0", 6))
        return 1;
    const unsigned char *p = b.data + 6;
    int little = p[0] == 'I' && p[1] == 'I';
    uint32_t offset = little ? cq_priv_le32(p + 4) : cq_priv_be32(p + 4);
    if (offset > (uint32_t)(b.len_bytes - 8))
        return 1;
    int pos = (int)offset + 6;
    int n = (int)(little ? cq_priv_le16(b.data + pos) :
                           cq_priv_be16(b.data + pos));
    for (int i = 0; i < n; ++i) {
        int start = pos + 2 + i * 12;
        if (!cq_priv_fits(b, start, 12))
            break;
        const unsigned char *entry = b.data + start;
        uint32_t tag = little ? cq_priv_le16(entry) : cq_priv_be16(entry);
        if (tag != 274)
            continue;
        uint32_t v = little ? cq_priv_le16(entry + 8) : cq_priv_be16(entry + 8);
        if (v >= 1 && v <= 8)
            return (int)v;
    }
    return 1;
}

static int process(CqJpeg *image, int marker, CqBytes b)
{
    switch (marker) {
    case 0xc0:
    case 0xc1:
    case 0xc2:
        return frame(image, b, marker == 0xc2);
    case 0xc4:
        return tables(image, b);
    case 0xda:
        if (!image->count || image->scans >= 1024)
            return CQ_CORRUPT;
        ++image->scans;
        return cq_priv_scan_jpeg(image, b);
    case 0xdb:
        return quantization(image, b);
    case 0xdd:
        if (b.len_bytes != 2)
            return CQ_CORRUPT;
        image->interval = (int)cq_priv_be16(b.data);
        return CQ_OK;
    case 0xe1:
        if (b.len_bytes >= 6 && !memcmp(b.data, "Exif\0\0", 6))
            image->orientation = orientation(b);
        return CQ_OK;
    case 0xee:
        if (b.len_bytes >= 12 && !memcmp(b.data, "Adobe", 5))
            image->adobe = b.data[11];
        return CQ_OK;
    default:
        return marker >= 0xe0 && marker <= 0xfe ? CQ_OK : CQ_FORMAT;
    }
}

static int decode(CqJpeg *image)
{
    CqBytes bytes = image->file;
    if (cq_priv_marker(image) != 0xd8)
        return CQ_CORRUPT;
    while (image->offset_bytes < bytes.len_bytes) {
        int marker = cq_priv_marker(image);
        if (marker == 0xd9)
            return image->scans ? samples_init(image) : CQ_CORRUPT;
        if (marker < 0 || !cq_priv_fits(bytes, image->offset_bytes, 2))
            return CQ_CORRUPT;
        int n = (int)cq_priv_be16(bytes.data + image->offset_bytes);
        if (n < 2 || !cq_priv_fits(bytes, image->offset_bytes, n))
            return CQ_CORRUPT;
        CqBytes payload = {bytes.data + image->offset_bytes + 2, n - 2};
        image->offset_bytes += n;
        int status = process(image, marker, payload);
        if (status < 0)
            return status;
    }
    return CQ_CORRUPT;
}

CqImage *cq_priv_jpeg_read(CqBytes bytes, int *status)
{
    CqJpeg image = {.file = bytes, .adobe = -1, .orientation = 1};
    *status = decode(&image);
    CqImage *result = NULL;
    if (*status == CQ_OK)
        result = cq_priv_jpeg_pixels(&image, status);
    for (int i = 0; i < CQ_JPEG_PLANES; ++i) {
        free(image.plane[i].samples);
        free(image.plane[i].coeffs);
    }
    return result;
}
