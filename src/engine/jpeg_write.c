#include "jpeg.h"

#include <assert.h>
#include <math.h>

#include "color.h"

typedef struct CqCode {
    uint32_t bits;
    unsigned width;
} CqCode;

typedef struct CqCompression {
    CqWriter *out;
    CqBasis basis;
    int previous[3];
    int quant[64];
    CqCode dc[12];
    CqCode ac[256];
    unsigned bits;
    uint32_t buffer;
} CqCompression;

static void big(CqWriter *out, unsigned value)
{
    cq_priv_u8(out, value >> 8);
    cq_priv_u8(out, value);
}

static void header(CqCompression *c, const CqImage *image, int dpi)
{
    CqWriter *out = c->out;
    big(out, 0xffd8);
    big(out, 0xffe0);
    big(out, 16);
    cq_priv_write(out, "JFIF\0\1\1\1", 8);
    big(out, (unsigned)dpi);
    big(out, (unsigned)dpi);
    big(out, 0);
    big(out, 0xffdb);
    big(out, 67);
    cq_priv_u8(out, 0);
    for (int i = 0; i < 64; ++i) {
        int index = cq_priv_zigzag(i);
        int x = index % 8;
        int y = index / 8;
        c->quant[index] = 2 + (x * x + y * y) / 5;
        cq_priv_u8(out, (unsigned)c->quant[index]);
    }
    big(out, 0xffc0);
    big(out, 17);
    cq_priv_u8(out, 8);
    big(out, (unsigned)image->height);
    big(out, (unsigned)image->width);
    cq_priv_u8(out, 3);
    for (unsigned i = 1; i <= 3; ++i) {
        cq_priv_u8(out, i);
        cq_priv_u8(out, 0x11);
        cq_priv_u8(out, 0);
    }
}

static unsigned length(int id)
{
    if (id == 0 || id == 1)
        return 2;
    if (id == 2)
        return 3;
    if (id == 3)
        return 4;
    if (id == 4 || id == 0x11)
        return 5;
    if (id == 0xf0 || ((id & 15) > 0 && (id & 15) <= 10))
        return 10;
    return 0;
}

static void tables(CqCompression *c)
{
    CqWriter *out = c->out;
    big(out, 0xffc4);
    big(out, 2 + 17 + 12 + 17 + 162);
    cq_priv_u8(out, 0);
    for (int i = 1; i <= 16; ++i)
        cq_priv_u8(out, i == 4 ? 12 : 0);
    for (unsigned i = 0; i < 12; ++i) {
        c->dc[i] = (CqCode){i, 4};
        cq_priv_u8(out, i);
    }
    cq_priv_u8(out, 0x10);
    unsigned sizes[17] = {0};
    for (int i = 0; i < 256; ++i)
        ++sizes[length(i)];
    for (int i = 1; i <= 16; ++i)
        cq_priv_u8(out, sizes[i]);
    unsigned code = 0;
    for (unsigned width = 1; width <= 16; ++width) {
        for (int i = 0; i < 256; ++i) {
            if (length(i) != width)
                continue;
            c->ac[i] = (CqCode){code++, width};
            cq_priv_u8(out, (unsigned)i);
        }
        code *= 2;
    }
    big(out, 0xffda);
    big(out, 12);
    cq_priv_u8(out, 3);
    for (unsigned i = 1; i <= 3; ++i) {
        cq_priv_u8(out, i);
        cq_priv_u8(out, 0);
    }
    cq_priv_u8(out, 0);
    cq_priv_u8(out, 63);
    cq_priv_u8(out, 0);
}

static void emit(CqCompression *c, CqCode code)
{
    assert(code.width <= 16 && c->bits < 8);
    assert(code.bits < (1u << code.width));
    c->buffer = (c->buffer << code.width) | code.bits;
    c->bits += code.width;
    for (int i = 0; i < 2 && c->bits >= 8; ++i) {
        c->bits -= 8;
        unsigned value = (c->buffer >> c->bits) & 255;
        cq_priv_u8(c->out, value);
        if (value == 255)
            cq_priv_u8(c->out, 0);
    }
}

static void coefficient(CqCompression *c, int run, int value)
{
    unsigned v = (unsigned)(value < 0 ? -value : value);
    unsigned n = 0;
    for (; n < 11 && (v >> n); ++n)
        continue;
    assert(n < 12 && v < (1u << n));
    if (run < 0) {
        emit(c, c->dc[n]);
    } else {
        for (int i = 0; i < 4 && run >= 16; ++i) {
            emit(c, c->ac[0xf0]);
            run -= 16;
        }
        assert(run >= 0 && run < 16 && n <= 10);
        emit(c, c->ac[(unsigned)run * 16u + n]);
    }
    if (n) {
        unsigned bits = value < 0 ? (1u << n) - v - 1u : v;
        emit(c, (CqCode){bits, n});
    }
}

static void transform(const CqCompression *c, const double *samples, int *out)
{
    double tmp[8][8];
    for (int y = 0; y < 8; ++y) {
        for (int u = 0; u < 8; ++u) {
            double sum = 0;
            for (int x = 0; x < 8; ++x)
                sum += c->basis.value[u][x] * samples[y * 8 + x];
            tmp[y][u] = sum;
        }
    }
    for (int v = 0; v < 8; ++v) {
        for (int u = 0; u < 8; ++u) {
            double sum = 0;
            for (int y = 0; y < 8; ++y)
                sum += c->basis.value[v][y] * tmp[y][u];
            int i = v * 8 + u;
            out[i] = (int)round(sum / c->quant[i]);
        }
    }
}

static void write_block(CqCompression *c, const double *samples, int id)
{
    int freq[64];
    transform(c, samples, freq);
    coefficient(c, -1, freq[0] - c->previous[id]);
    c->previous[id] = freq[0];
    int run = 0;
    for (int i = 1; i < 64; ++i) {
        int v = freq[cq_priv_zigzag(i)];
        if (v == 0) {
            ++run;
        } else {
            coefficient(c, run, v);
            run = 0;
        }
    }
    if (run)
        emit(c, c->ac[0]);
}

static void block(CqCompression *c, const CqImage *image, int x, int y)
{
    double samples[3][64];
    for (int i = 0; i < 64; ++i) {
        int u = x + i % 8;
        int v = y + i / 8;
        if (u >= image->width)
            u = image->width - 1;
        if (v >= image->height)
            v = image->height - 1;
        uint32_t pixel = image->pixels[v * image->width + u];
        CqColor p = cq_priv_color(cq_priv_flatten(pixel, 0xffffffff));
        double luma = 0.299 * p.r + 0.587 * p.g + 0.114 * p.b;
        samples[0][i] = luma - 128;
        samples[1][i] = (p.b - luma) / 1.772;
        samples[2][i] = (p.r - luma) / 1.402;
    }
    for (int i = 0; i < 3; ++i)
        write_block(c, samples[i], i);
}

void cq_priv_jpeg_write(CqWriter *out, const CqImage *image, int dpi)
{
    CqCompression c = {.out = out};
    cq_priv_basis_init(&c.basis);
    header(&c, image, dpi);
    tables(&c);
    for (int y = 0; y < image->height && !out->status; y += 8) {
        for (int x = 0; x < image->width; x += 8)
            block(&c, image, x, y);
    }
    if (c.bits) {
        unsigned n = 8 - c.bits;
        emit(&c, (CqCode){(1u << n) - 1u, n});
    }
    big(out, 0xffd9);
}
