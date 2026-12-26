#include "stream.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

#include "deflate.h"

static const unsigned char signature[] = {137, 80, 78, 71, 13, 10, 26, 10};

typedef struct CqPngPass {
    int x;
    int y;
    int dx;
    int dy;
} CqPngPass;

static const CqPngPass passes[] = {{0, 0, 8, 8}, {4, 0, 8, 8}, {0, 4, 4, 8},
                                   {2, 0, 4, 4}, {0, 2, 2, 4}, {1, 0, 2, 2},
                                   {0, 1, 1, 2}, {0, 0, 1, 1}};

typedef struct CqPng {
    int width;
    int height;
    int depth;
    int channels;
    int type;
    int interlaced;
    uint32_t palette[256];
    int colors;
    uint32_t key[3];
    int transparent;
    CqBytes first_data; ///< First nonempty IDAT, borrowed from the file.
    int compressed_bytes;
} CqPng;

static int header(CqPng *png, CqBytes chunk)
{
    if (chunk.len_bytes != 13)
        return CQ_CORRUPT;
    const unsigned char *p = chunk.data;
    uint32_t w = cq_priv_be32(p);
    uint32_t h = cq_priv_be32(p + 4);
    if (!w || !h)
        return CQ_CORRUPT;
    if (w > CQ_SIDE || h > CQ_SIDE || w > CQ_PIXELS / h)
        return CQ_LIMIT;
    png->width = (int)w;
    png->height = (int)h;
    png->depth = p[8];
    png->type = p[9];
    png->interlaced = p[12];
    if (p[10] || p[11] || p[12] > 1)
        return CQ_FORMAT;
    static const int channels[] = {1, 0, 3, 1, 2, 0, 4};
    if (p[9] > 6 || !channels[p[9]])
        return CQ_FORMAT;
    png->channels = channels[p[9]];
    if (p[8] != 8 && p[8] != 16 && p[8] != 1 && p[8] != 2 && p[8] != 4)
        return CQ_FORMAT;
    if ((p[8] < 8 && png->channels != 1) || (p[9] == 3 && p[8] > 8))
        return CQ_CORRUPT;
    return CQ_OK;
}

static int table(CqPng *png, CqBytes chunk)
{
    if (!chunk.len_bytes || chunk.len_bytes > 768 || chunk.len_bytes % 3 ||
        png->colors)
        return CQ_CORRUPT;
    png->colors = chunk.len_bytes / 3;
    if (png->type == 3 && (uint32_t)png->colors > (1u << png->depth))
        return CQ_CORRUPT;
    for (int i = 0; i < png->colors; ++i) {
        const unsigned char *p = chunk.data + i * 3;
        uint32_t rgb = ((uint32_t)p[0] << 16) | cq_priv_be16(p + 1);
        png->palette[i] = rgb | 0xff000000u;
    }
    return CQ_OK;
}

static int transparency(CqPng *png, CqBytes chunk)
{
    if (png->transparent || png->compressed_bytes)
        return CQ_CORRUPT;
    png->transparent = 1;
    if (png->type == 3) {
        if (chunk.len_bytes > png->colors)
            return CQ_CORRUPT;
        for (int i = 0; i < chunk.len_bytes; ++i) {
            uint32_t alpha = (uint32_t)chunk.data[i] << 24;
            png->palette[i] = (png->palette[i] & 0xffffff) | alpha;
        }
    } else {
        if (png->type > 2 || chunk.len_bytes != png->channels * 2)
            return CQ_CORRUPT;
        for (int i = 0; i < png->channels; ++i)
            png->key[i] = cq_priv_be16(chunk.data + i * 2);
    }
    return CQ_OK;
}

static int chunk_read(CqPng *png, const unsigned char *name, CqBytes chunk)
{
    if (!png->width) {
        if (memcmp(name, "IHDR", 4) != 0)
            return CQ_CORRUPT;
        return header(png, chunk);
    }
    if (!memcmp(name, "IDAT", 4)) {
        if (png->type == 3 && !png->colors)
            return CQ_CORRUPT;
        if (chunk.len_bytes > CQ_BYTES - png->compressed_bytes)
            return CQ_LIMIT;
        if (!png->compressed_bytes)
            png->first_data = chunk;
        png->compressed_bytes += chunk.len_bytes;
        return CQ_OK;
    }
    if (!memcmp(name, "PLTE", 4))
        return table(png, chunk);
    if (!memcmp(name, "tRNS", 4))
        return transparency(png, chunk);
    if (!memcmp(name, "IEND", 4))
        return png->compressed_bytes > 0 && !chunk.len_bytes ? 1 : CQ_CORRUPT;
    return (name[0] & 32) ? CQ_OK : CQ_FORMAT;
}

/* Advance by a complete chunk, including its length, type and CRC. The
   returned views borrow the original file. Never cast an unchecked length. */
static int next_chunk(CqBytes file, int *offset_bytes,
                      const unsigned char **type, CqBytes *payload)
{
    int pos = *offset_bytes;
    if (!cq_priv_fits(file, pos, 12))
        return CQ_CORRUPT;
    uint32_t len_bytes = cq_priv_be32(file.data + pos);
    if (len_bytes > (uint32_t)(file.len_bytes - pos - 12))
        return CQ_CORRUPT;
    *type = file.data + pos + 4;
    *payload = (CqBytes){*type + 4, (int)len_bytes};
    *offset_bytes += payload->len_bytes + 12;
    return CQ_OK;
}

static int chunks(CqPng *png, CqBytes file)
{
    if (!cq_priv_fits(file, 0, 33) || memcmp(file.data, signature, 8))
        return CQ_CORRUPT;
    int offset_bytes = 8;
    while (offset_bytes < file.len_bytes) {
        const unsigned char *type;
        CqBytes chunk;
        if (next_chunk(file, &offset_bytes, &type, &chunk) < 0)
            return CQ_CORRUPT;
        uint32_t crc = cq_priv_crc(0, (CqBytes){type, chunk.len_bytes + 4});
        if (crc != cq_priv_be32(chunk.data + chunk.len_bytes))
            return CQ_CORRUPT;
        int result = chunk_read(png, type, chunk);
        if (result != CQ_OK)
            return result > 0 ? CQ_OK : result;
    }
    return CQ_CORRUPT;
}

static int predictor(int type, int a, int b, int c)
{
    if (type == 0)
        return 0;
    if (type == 1)
        return a;
    if (type == 2)
        return b;
    if (type == 3)
        return (a + b) / 2;
    int x = abs(b - c);
    int y = abs(a - c);
    int z = abs(a + b - 2 * c);
    if (x <= y && x <= z)
        return a;
    return y <= z ? b : c;
}

static int unfilter(unsigned char *row, const unsigned char *prev,
                    int row_bytes, int pixel_bytes)
{
    int type = row[-1];
    if (type > 4)
        return CQ_CORRUPT;
    for (int i = 0; i < row_bytes; ++i) {
        int a = i >= pixel_bytes ? row[i - pixel_bytes] : 0;
        int b = prev ? prev[i] : 0;
        int c = prev && i >= pixel_bytes ? prev[i - pixel_bytes] : 0;
        row[i] = (unsigned char)(row[i] + predictor(type, a, b, c));
    }
    return CQ_OK;
}

static uint32_t sample(const unsigned char *row, int index, int depth)
{
    if (depth == 16)
        return cq_priv_be16(row + index * 2);
    if (depth == 8)
        return row[index];
    int bit = index * depth;
    int shift = 8 - depth - bit % 8;
    return ((unsigned)row[bit / 8] >> shift) & ((1u << depth) - 1u);
}

static int unpack(const CqPng *png, const unsigned char *row, int x,
                  uint32_t *pixel)
{
    uint32_t channel[4] = {0, 0, 0, 255};
    int key = png->transparent;
    uint32_t max = (1u << png->depth) - 1u;
    for (int i = 0; i < png->channels; ++i) {
        uint32_t value = sample(row, x * png->channels + i, png->depth);
        if (png->type == 3) {
            if (value >= (uint32_t)png->colors)
                return CQ_CORRUPT;
            *pixel = png->palette[value];
            return CQ_OK;
        }
        if (i < 3 && png->key[i] != value)
            key = 0;
        channel[i] = (value * 255 + max / 2) / max;
    }
    if (png->type == 4)
        channel[3] = channel[1];
    if (png->type == 0 || png->type == 4) {
        channel[1] = channel[0];
        channel[2] = channel[0];
    }
    if (key)
        channel[3] = 0;
    *pixel = (channel[3] << 24) | (channel[0] << 16) | (channel[1] << 8) |
             channel[2];
    return CQ_OK;
}

static int pass_size(const CqPng *png, CqPngPass pass, int *width,
                     int *stride_bytes)
{
    int cols = (png->width - pass.x + pass.dx - 1) / pass.dx;
    int rows = (png->height - pass.y + pass.dy - 1) / pass.dy;
    if (cols <= 0 || rows <= 0)
        return 0;
    *width = cols;
    *stride_bytes = 1 + (cols * png->channels * png->depth + 7) / 8;
    assert(cols <= png->width && rows <= png->height);
    assert(*stride_bytes > 0 && rows <= CQ_BYTES / *stride_bytes);
    return rows;
}

static int pixels(const CqPng *png, unsigned char *raw, CqImage *image)
{
    int pixel_bytes = (png->channels * png->depth + 7) / 8;
    int first = png->interlaced ? 0 : 7;
    int end = png->interlaced ? 7 : 8;
    for (int k = first; k < end; ++k) {
        CqPngPass pass = passes[k];
        int width = 0;
        int stride_bytes = 0;
        int rows = pass_size(png, pass, &width, &stride_bytes);
        const unsigned char *prev = NULL;
        for (int y = 0; y < rows; ++y) {
            unsigned char *row = raw + 1;
            if (unfilter(row, prev, stride_bytes - 1, pixel_bytes) < 0)
                return CQ_CORRUPT;
            int base = (pass.y + y * pass.dy) * png->width + pass.x;
            for (int x = 0; x < width; ++x) {
                int i = base + x * pass.dx;
                if (unpack(png, row, x, &image->pixels[i]) < 0)
                    return CQ_CORRUPT;
            }
            prev = row;
            raw += stride_bytes;
        }
    }
    return CQ_OK;
}

/* Chunk bounds and checksums were verified by chunks(). A single IDAT
   already is a contiguous zlib stream. For split streams, join exactly the
   payload bytes, excluding metadata and trailing data after IEND. */
static int inflate_data(const CqPng *png, CqBytes file, unsigned char *raw,
                        int capacity_bytes)
{
    if (png->first_data.len_bytes == png->compressed_bytes)
        return cq_priv_inflate(png->first_data, raw, capacity_bytes);

    unsigned char *data = malloc((size_t)png->compressed_bytes);
    if (!data)
        return CQ_MEMORY;

    int used_bytes = 0;
    int offset_bytes = 8;
    while (used_bytes < png->compressed_bytes) {
        const unsigned char *type;
        CqBytes chunk;
        if (next_chunk(file, &offset_bytes, &type, &chunk) < 0 ||
            !memcmp(type, "IEND", 4))
            break;
        if (memcmp(type, "IDAT", 4))
            continue;
        if (chunk.len_bytes > png->compressed_bytes - used_bytes)
            break;
        memcpy(data + used_bytes, chunk.data, (size_t)chunk.len_bytes);
        used_bytes += chunk.len_bytes;
    }
    int result = CQ_CORRUPT;
    if (used_bytes == png->compressed_bytes)
        result = cq_priv_inflate((CqBytes){data, used_bytes}, raw,
                                 capacity_bytes);
    free(data);
    return result;
}

static int decode(const CqPng *png, CqBytes file, CqImage *image)
{
    int raw_bytes = 0;
    int first = png->interlaced ? 0 : 7;
    int end = png->interlaced ? 7 : 8;
    for (int i = first; i < end; ++i) {
        int width = 0;
        int stride_bytes = 0;
        int rows = pass_size(png, passes[i], &width, &stride_bytes);
        if (rows && rows > (CQ_BYTES - raw_bytes) / stride_bytes)
            return CQ_LIMIT;
        raw_bytes += rows * stride_bytes;
    }
    if (raw_bytes <= 0)
        return CQ_CORRUPT;
    unsigned char *raw = malloc((size_t)raw_bytes);
    if (!raw)
        return CQ_MEMORY;
    int n = inflate_data(png, file, raw, raw_bytes);
    int status = n < 0 ? n : CQ_CORRUPT;
    if (n == raw_bytes)
        status = pixels(png, raw, image);
    free(raw);
    return status;
}

CqImage *cq_priv_png_read(CqBytes bytes, int *status)
{
    CqPng png = {0};
    *status = chunks(&png, bytes);
    if (*status < 0)
        return NULL;
    CqImage *image = cq_image_alloc(png.width, png.height, 0, status);
    if (!image)
        return NULL;
    *status = decode(&png, bytes, image);
    if (*status < 0)
        cq_image_free(&image);
    return image;
}

static void chunk_write(CqWriter *out, const char *type, CqBytes data)
{
    CqBytes name = {(const unsigned char *)type, 4};
    uint32_t crc = cq_priv_crc(cq_priv_crc(0, name), data);
    cq_priv_be(out, (uint32_t)data.len_bytes);
    cq_priv_write(out, type, 4);
    cq_priv_write(out, data.data, data.len_bytes);
    cq_priv_be(out, crc);
}

static void big(unsigned char *dst, uint32_t n)
{
    for (int i = 0; i < 4; ++i)
        dst[i] = (unsigned char)(n >> (24 - 8 * i));
}

static void start_png(CqWriter *out, const CqImage *image, int dpi)
{
    unsigned char ihdr[13] = {0};
    unsigned char phys[9] = {0};
    big(ihdr, (uint32_t)image->width);
    big(ihdr + 4, (uint32_t)image->height);
    ihdr[8] = 8;
    ihdr[9] = 6;
    uint32_t resolution = (uint32_t)(dpi * 10000 + 127) / 254u;
    big(phys, resolution);
    big(phys + 4, resolution);
    phys[8] = 1;
    cq_priv_write(out, signature, 8);
    chunk_write(out, "IHDR", (CqBytes){ihdr, 13});
    chunk_write(out, "pHYs", (CqBytes){phys, 9});
}

static unsigned char component(uint32_t value, int i)
{
    static const int shifts[] = {16, 8, 0, 24};
    return (unsigned char)(value >> shifts[i % 4]);
}

static int filter_row(const uint32_t *p, const uint32_t *prev, int width,
                      unsigned char *dst, int type)
{
    int score = 0;
    for (int i = 0; i < width * 4; ++i) {
        int x = i / 4;
        int a = x ? component(p[x - 1], i) : 0;
        int b = prev ? component(prev[x], i) : 0;
        int c = prev && x ? component(prev[x - 1], i) : 0;
        int delta = component(p[x], i) - predictor(type, a, b, c);
        unsigned char value = (unsigned char)delta;
        dst[i] = value;
        score += value <= 127 ? value : 256 - value;
    }
    return score;
}

static void compress_png(CqWriter *out, const CqImage *image, int dpi,
                         unsigned char *raw, int raw_bytes)
{
    int stride_bytes = image->width * 4 + 1;
    unsigned char *test = raw + raw_bytes;
    const uint32_t *prev = NULL;
    for (int y = 0; y < image->height; ++y) {
        const uint32_t *p = image->pixels + y * image->width;
        unsigned char *row = raw + y * stride_bytes;
        int best = 128 * stride_bytes;
        for (int k = 0; k < 5; ++k) {
            int score = filter_row(p, prev, image->width, test, k);
            if (score < best) {
                best = score;
                row[0] = (unsigned char)k;
                (void)memcpy(row + 1, test, (size_t)stride_bytes - 1);
            }
            if (!score)
                break;
        }
        prev = p;
    }
    int length = 0;
    unsigned char *z = cq_priv_deflate_alloc((CqBytes){raw, raw_bytes},
                                             &length);
    if (!z) {
        out->status = CQ_MEMORY;
        return;
    }
    start_png(out, image, dpi);
    chunk_write(out, "IDAT", (CqBytes){z, length});
    chunk_write(out, "IEND", (CqBytes){0});
    free(z);
}

void cq_priv_png_write(CqWriter *out, const CqImage *image, int dpi)
{
    if (out->status < 0)
        return;
    if (!image || !image->pixels || dpi < 1 || dpi > CQ_MAX_DPI) {
        out->status = CQ_INVALID;
        return;
    }
    out->status = cq_priv_dimensions(image->width, image->height);
    if (out->status < 0)
        return;
    int stride_bytes = image->width * 4 + 1;
    if (image->height > CQ_BYTES / stride_bytes - 1) {
        out->status = CQ_LIMIT;
        return;
    }
    int raw_bytes = image->height * stride_bytes;
    unsigned char *raw = cq_priv_array_alloc(raw_bytes + stride_bytes,
                                             sizeof(*raw));
    if (!raw) {
        out->status = CQ_MEMORY;
        return;
    }
    compress_png(out, image, dpi, raw, raw_bytes);
    free(raw);
}
