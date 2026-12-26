#include "jpeg.h"

#include <assert.h>

#include "color.h"

/* Inverse cosine basis scaled by 8192. Nonzero frequency weights were measured
   on single-frequency blocks. The other four rows differ in the signs of odd
   terms. */
static void cosine_line(const int64_t *a, int64_t *result)
{
    static const int weights[4][8] = {
        {8192, 11363, 10703, 9633, 8192, 6437, 4433, 2260},
        {8192, 9633, 4433, -2259, -8192, -11362, -10704, -6436},
        {8192, 6437, -4433, -11362, -8192, 2261, 10704, 9633},
        {8192, 2260, -10703, -6436, 8192, 9633, -4433, -11363}
    };
    assert(a && result);
    assert(a != result);
    for (int i = 0; i < 4; ++i) {
        const int *w = weights[i];
        int64_t even = a[0] * w[0] + a[2] * w[2] + a[4] * w[4] + a[6] * w[6];
        int64_t odd = a[1] * w[1] + a[3] * w[3] + a[5] * w[5] + a[7] * w[7];
        result[i] = even + odd;
        result[7 - i] = even - odd;
    }
}

/* Keep two fractional bits in the first pass. Integer division truncates toward
   zero, so adjust the quotient for negative sums. */
static int64_t quarter(int64_t sum)
{
    sum += 1024;
    if (sum < 0)
        sum -= 2047;
    return sum / 2048;
}

static unsigned char component(int64_t sum)
{
    sum += 128 * 262144 + 131072;
    if (sum <= 0)
        return 0;
    if (sum >= 255 * 262144)
        return 255;
    return (unsigned char)(sum / 262144);
}

static void inverse(const int16_t *coeff, const uint16_t *quant,
                    unsigned char *dst, int stride_bytes)
{
    int64_t tmp[8][8];
    int64_t column[8];
    int64_t output[8];
    assert(coeff && quant && dst);
    assert(stride_bytes >= 8);
    /* Even with maximum coefficients and weights, sums stay below 2^48 in
       columns and 2^55 in rows. */
    for (int u = 0; u < 8; ++u) {
        int ac = 0;
        for (int v = 0; v < 8; ++v) {
            int j = 8 * v + u;
            column[v] = (int64_t)coeff[j] * quant[j];
            if (v && column[v])
                ac = 1;
        }
        if (!ac) {
            for (int i = 0; i < 8; ++i)
                tmp[i][u] = 4 * column[0];
            continue;
        }
        cosine_line(column, output);
        for (int i = 0; i < 8; ++i)
            tmp[i][u] = quarter(output[i]);
    }
    for (int y = 0; y < 8; ++y) {
        cosine_line(tmp[y], output);
        for (int x = 0; x < 8; ++x)
            dst[stride_bytes * y + x] = component(output[x]);
    }
}

static void plane_decode(const CqPlane *plane, const uint16_t *quant)
{
    int stride_bytes = plane->columns * 8;
    assert(plane->coeffs && plane->samples);
    assert(plane->columns > 0 && plane->rows > 0);
    for (int y = 0; y < plane->height; y += 8) {
        for (int x = 0; x < plane->width; x += 8) {
            int id = (y / 8) * plane->columns + x / 8;
            const int16_t *coeff = plane->coeffs + 64 * id;
            unsigned char *dst = plane->samples + y * stride_bytes + x;
            inverse(coeff, quant, dst, stride_bytes);
        }
    }
}

static int adjacent(int position, int limit)
{
    int center = position / 2;
    int side = center + (position % 2 ? 1 : -1);
    return side < 0 || side >= limit ? center : side;
}

/* Consecutive samples round half units in opposite directions. On two axes,
   defer rounding until both passes finish. */
static int channel(const CqJpeg *image, const CqPlane *p, int x, int y)
{
    int stride_bytes = p->columns * 8;
    assert(x >= 0 && x < image->width);
    assert(y >= 0 && y < image->height);
    if (p->h == image->h && p->v == image->v)
        return p->samples[y * stride_bytes + x];
    if (p->h == image->h && image->v == 2 * p->v) {
        int base = p->samples[y / 2 * stride_bytes + x];
        int side = p->samples[adjacent(y, p->height) * stride_bytes + x];
        return (3 * base + side + 1 + y % 2) / 4;
    }
    int column = x * p->h / image->h;
    int row = y * p->v / image->v;
    const unsigned char *a = p->samples + row * stride_bytes;
    if (image->h != 2 * p->h || p->width <= 2 ||
        (image->v != 2 * p->v && image->v != p->v))
        return a[column];
    int other = adjacent(x, p->width);
    int center = 3 * a[column] + a[other];
    if (image->v == p->v)
        return (center + 1 + x % 2) / 4;
    const unsigned char *b = p->samples + adjacent(y, p->height) * stride_bytes;
    int side = 3 * b[column] + b[other];
    return (3 * center + side + 8 - x % 2) / 16;
}

static CqColor ycbcr(double y, double cb, double cr)
{
    cb -= 128;
    cr -= 128;
    double r = cq_priv_byte(y + 91881 * cr / 65536);
    double g = cq_priv_byte(y - (22554 * cb + 46802 * cr) / 65536);
    double b = cq_priv_byte(y + 116130 * cb / 65536);
    return (CqColor){b, g, r, 255};
}

static uint32_t pixel(const CqJpeg *image, int x, int y)
{
    const CqPlane *p = image->plane;
    double a = channel(image, p, x, y);
    if (image->count == 1)
        return (uint32_t)a * 0x010101u | 0xff000000u;
    double b = channel(image, p + 1, x, y);
    double c = channel(image, p + 2, x, y);
    CqColor color = {c, b, a, 255};
    if (image->count == 3) {
        int direct = p[0].id == 'R' && p[1].id == 'G' && p[2].id == 'B';
        if (!direct && image->adobe != 0)
            color = ycbcr(a, b, c);
    } else {
        double k = channel(image, p + 3, x, y) / 255.0;
        if (image->adobe == 2) {
            CqColor white = {255, 255, 255, 255};
            color = cq_priv_sub(white, ycbcr(a, b, c));
        }
        color = cq_priv_scale(color, k);
        color.a = 255;
    }
    return cq_priv_pixel(color);
}

static void orient(const CqJpeg *image, CqImage *dst)
{
    int o = image->orientation;
    int flip_x = o == 2 || o == 3 || o == 7 || o == 8;
    int flip_y = o == 3 || o == 4 || o == 6 || o == 7;
    for (int y = 0; y < image->height; ++y) {
        int v = flip_y ? image->height - y - 1 : y;
        for (int x = 0; x < image->width; ++x) {
            int u = flip_x ? image->width - x - 1 : x;
            int index = o < 5 ? v * dst->width + u : u * dst->width + v;
            dst->pixels[index] = pixel(image, x, y);
        }
    }
}

CqImage *cq_priv_jpeg_pixels(CqJpeg *image, int *status)
{
    for (int i = 0; i < image->count; ++i) {
        const CqPlane *p = &image->plane[i];
        if (!p->coeffs || !p->samples || p->progression[0] < 0) {
            *status = CQ_CORRUPT;
            return NULL;
        }
        plane_decode(p, image->quant[p->quant]);
    }
    int w = image->orientation >= 5 ? image->height : image->width;
    int h = image->orientation >= 5 ? image->width : image->height;
    CqImage *result = cq_image_alloc(w, h, 0, status);
    if (result)
        orient(image, result);
    return result;
}
