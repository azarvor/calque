#include "core.h"

#include <assert.h>
#include <math.h>

#include "color.h"

typedef struct CqSupport {
    int first;
    int count;
    float center;
    float scale;
    float norm;
} CqSupport;

static float triangle(const CqSupport *s, int i)
{
    float x = (float)((i + 0.5 - s->center) * s->scale);
    float weight = 1.0f - fabsf(x);
    return weight > 0 ? weight : 0;
}

/* Compute the window start before rounding the center to single precision. Use
   the rounded center for the opposite endpoint. */
static CqSupport support(int index, int input, int output)
{
    assert(input >= output && output > 0);
    assert(input <= CQ_SIDE && index >= 0 && index < output);
    float ratio = (float)output / (float)input;
    float radius = 1.0f / ratio;
    double x = (index + 0.5) * radius;
    CqSupport s = {.center = (float)x, .scale = 1.0f / radius};
    s.first = (int)fmax(0, x - radius - 1e-6 + 0.5);
    int last = (int)fmin(input, (double)s.center + radius + 0.5);
    s.count = last - s.first;
    assert(s.first >= 0 && s.count > 0 && last <= input);
    float sum = 0;
    for (int i = s.first; i < last; ++i)
        sum += triangle(&s, i);
    assert(sum > 0);
    s.norm = 1.0f / sum;
    return s;
}

/* Reference sums pass through double precision registers between single
   precision stores. Each channel rounds at different positions within a group
   of four. */
static uint32_t opaque(const uint32_t *pixels, int stride, const CqSupport *s)
{
    CqColor sum = {0};
    int grouped = s->count - s->count % 4;
    assert(s->first >= 0 && s->count > 0);
    assert(stride > 0 && stride <= CQ_PIXELS / (s->first + s->count));
    for (int j = 0; j < s->count; ++j) {
        int i = j + s->first;
        float weight = triangle(s, i) * s->norm;
        CqColor v = cq_priv_color(pixels[i * stride]);
        sum = cq_priv_add(sum, cq_priv_scale(v, weight));
        int lane = j < grouped ? j % 4 : -1;
        if (lane != 1)
            sum.b = (float)sum.b;
        if (lane != 0 && lane != 1)
            sum.g = (float)sum.g;
        if (lane == 1 || lane == 2)
            sum.r = (float)sum.r;
    }
    sum.a = 255;
    return cq_priv_pixel(sum);
}

/* Alpha is the complement of rounded inverse opacity. Halfway between bytes,
   rounding alpha directly would give one more unit. */
static uint32_t blend(const uint32_t *pixels, int stride, const CqSupport *s)
{
    CqColor sum = {0};
    double total = 0;
    int grouped = s->count - s->count % 4;
    assert(s->first >= 0 && s->count > 0);
    assert(stride > 0 && stride <= CQ_PIXELS / (s->first + s->count));
    for (int j = 0; j < s->count; ++j) {
        int i = j + s->first;
        float weight = triangle(s, i) * s->norm;
        CqColor v = cq_priv_color(pixels[i * stride]);
        float part = (float)(v.a * weight * (1.0 / 255.0));
        sum.b = (float)(sum.b + v.b * part);
        sum.g = (float)(sum.g + v.g * part);
        sum.r = (float)(sum.r + v.r * part);
        sum.a += (255 - v.a) * weight;
        total += part;
        if (j < grouped && (j % 4 == 1 || j % 4 == 2))
            total = (float)total;
        else
            sum.a = (float)sum.a;
    }
    double factor = total < 1e-6 ? 1 : 1 / total;
    CqColor result = cq_priv_scale(sum, factor);
    result.a = 255 - cq_priv_byte(sum.a);
    return cq_priv_pixel(result);
}

static void filter(const CqImage *src, CqImage *dst, int horizontal, int alpha)
{
    int input = horizontal ? src->width : src->height;
    int output = horizontal ? dst->width : dst->height;
    int stride = horizontal ? 1 : src->width;
    int lines = horizontal ? dst->height : dst->width;
    for (int i = 0; i < output; ++i) {
        CqSupport s = support(i, input, output);
        for (int j = 0; j < lines; ++j) {
            int start = horizontal ? j * src->width : j;
            int k = horizontal ? i + j * dst->width : i * dst->width + j;
            const uint32_t *p = src->pixels + start;
            dst->pixels[k] = alpha ? blend(p, stride, &s) :
                                     opaque(p, stride, &s);
        }
    }
}

/* Resampling a label map must never introduce intermediate colors. */
static void nearest(const CqImage *src, CqImage *dst)
{
    int w = dst->width;
    int h = dst->height;
    assert(w <= CQ_SIDE && h <= CQ_SIDE);
    assert(src->width <= CQ_SIDE && src->height <= CQ_SIDE);
    for (int y = 0; y < h; ++y) {
        int v = (2 * y + 1) * src->height / (2 * h);
        for (int x = 0; x < w; ++x) {
            int u = (2 * x + 1) * src->width / (2 * w);
            dst->pixels[y * w + x] = src->pixels[v * src->width + u];
        }
    }
}

CqImage *cq_priv_sample_alloc(const CqImage *src, int w, int h, int aa,
                              int *code)
{
    if (aa && (w > src->width || h > src->height)) {
        cq_priv_status(code, CQ_INVALID);
        return NULL;
    }
    CqImage *dst = cq_image_alloc(w, h, 0, code);
    if (!dst)
        return NULL;
    dst->attributes = src->attributes & CQ_IMAGE_KNOWN_SUFFIX;
    if (!aa) {
        nearest(src, dst);
        return dst;
    }
    int alpha = cq_priv_alpha_kind(src);
    if (w == src->width || h == src->height) {
        filter(src, dst, h == src->height, alpha);
        return dst;
    }
    /* Preserve 8-bit rounding between passes. */
    int horizontal = w * src->height > h * src->width;
    int columns = horizontal ? w : src->width;
    int rows = horizontal ? src->height : h;
    CqImage *mid = cq_image_alloc(columns, rows, 0, code);
    if (!mid) {
        cq_image_free(&dst);
        return NULL;
    }
    filter(src, mid, horizontal, alpha);
    filter(mid, dst, !horizontal, alpha);
    cq_image_free(&mid);
    return dst;
}
