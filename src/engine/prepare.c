#include "core.h"

#include <assert.h>
#include <stdlib.h>

#include "color.h"

static int clamp(int x, int length)
{
    if (x < 0)
        return 0;
    return x < length ? x : length - 1;
}

static double distance(CqColor a, CqColor b)
{
    CqColor mid = cq_priv_scale(cq_priv_add(a, b), 0.5);
    CqColor d = cq_priv_sub(a, b);
    double r = (512 + mid.r) * d.r * d.r;
    double g = 1020 * d.g * d.g;
    double blue = (767 - mid.b) * d.b * d.b;
    double opacity = (512 + mid.a) * d.a * d.a;
    return r + g + blue + opacity;
}

static uint32_t average(double sum, double half, double inverse)
{
    /* Multiplication by the rounded reciprocal can yield the floating point
       value just below an integer before truncation. */
    return (uint32_t)((sum + half - 1) * inverse);
}

static uint32_t enhance(const CqImage *src, int x, int y)
{
    static const int kernel[5][5] = {
        {5, 8, 10, 8, 5},
        {8, 20, 40, 20, 8},
        {10, 40, 80, 40, 10},
        {8, 20, 40, 20, 8},
        {5, 8, 10, 8, 5}
    };
    CqColor center = cq_priv_color(src->pixels[y * src->width + x]);
    CqColor sum = {0};
    int weight = 0;

    for (int j = 0; j < 5; ++j) {
        int row = clamp(y + j - 2, src->height) * src->width;
        for (int i = 0; i < 5; ++i) {
            int k = row + clamp(x + i - 2, src->width);
            CqColor neighbor = cq_priv_color(src->pixels[k]);
            if (distance(center, neighbor) >= 2601 * 255)
                continue;
            weight += kernel[j][i];
            sum = cq_priv_add(sum, cq_priv_scale(neighbor, kernel[j][i]));
        }
    }
    assert(weight >= 80 && weight <= 444);
    assert(sum.a >= 0 && sum.a <= weight * 255);
    double inverse = 1.0 / weight;
    double half = 0.5 * weight;
    uint32_t a = 255u - average(weight * 255 - sum.a, half, inverse);
    return (a << 24) | (average(sum.r, half, inverse) << 16) |
           (average(sum.g, half, inverse) << 8) | average(sum.b, half, inverse);
}

/* Return 0 for an opaque image, 1 for a binary mask or 2 as soon as a pixel has
   intermediate opacity. */
int cq_priv_alpha_kind(const CqImage *src)
{
    assert(src && src->pixels);
    assert(src->height > 0 && src->width <= CQ_PIXELS / src->height);
    int kind = 0;
    for (int i = 0; i < src->width * src->height; ++i) {
        uint32_t alpha = src->pixels[i] >> 24;
        if (alpha == 0)
            kind = 1;
        else if (alpha < 255)
            return 2;
    }
    return kind;
}

int cq_priv_prepare(CqImage *dst, const CqImage *src, const CqOptions *options,
                    int noise)
{
    assert(dst->width == src->width && dst->height == src->height);
    assert(noise >= 0 && noise <= 3);
    int n = src->width * src->height;
    if (src->width < 5 || src->height < 5)
        noise = 0;
    dst->attributes = (src->attributes & CQ_IMAGE_KNOWN_SUFFIX) |
                      CQ_IMAGE_PREPARED;
    CqImage previous = *dst;
    uint32_t *buffer = NULL;
    if (noise) {
        buffer = cq_priv_array_alloc(n, sizeof(*buffer));
        if (!buffer)
            return CQ_MEMORY;
        if (noise % 2)
            previous.pixels = buffer;
    }
    uint32_t bg = options->background;
    if (bg == CQ_BACKGROUND_AUTO)
        bg = 0;
    for (int i = 0; i < n; ++i)
        previous.pixels[i] = cq_priv_project(src, i, bg);
    for (int k = 0; k < noise; ++k) {
        uint32_t *out = previous.pixels == buffer ? dst->pixels : buffer;
        for (int y = 0; y < src->height; ++y) {
            int offset = y * src->width;
            for (int x = 0; x < src->width; ++x)
                out[offset + x] = enhance(&previous, x, y);
        }
        previous.pixels = out;
    }
    assert(previous.pixels == dst->pixels);
    free(buffer);
    return CQ_OK;
}
