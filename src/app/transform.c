#include "app.h"

#include <assert.h>
#include <math.h>

#include "color.h"

typedef struct CqSampleRange {
    int lo;
    int hi;
    double start;
    double end;
} CqSampleRange;

static CqSampleRange sample_range(int index, int input, int output)
{
    double step = (double)input / output;
    double start = index * step;
    double end = (index + 1) * step;
    if (output > input) {
        start = (index + 0.5) * step - 0.5;
        end = start + 1;
    }
    start = fmax(0, start);
    end = fmin(input, end);
    return (CqSampleRange){(int)floor(start), (int)ceil(end), start, end};
}

static double coverage(CqSampleRange range, int i)
{
    return fmin(i + 1, range.end) - fmax(i, range.start);
}

static uint32_t resize_sample(const CqImage *src, CqSampleRange u,
                              CqSampleRange v)
{
    CqColor sum = {0};
    double opacity = 0;
    double total = 0;
    assert(u.lo >= 0 && u.hi <= src->width);
    assert(v.lo >= 0 && v.hi <= src->height);
    for (int j = v.lo; j < v.hi; ++j) {
        double dy = coverage(v, j);
        for (int i = u.lo; i < u.hi; ++i) {
            double weight = dy * coverage(u, i);
            CqColor c = cq_priv_color(src->pixels[j * src->width + i]);
            sum = cq_priv_add(sum, cq_priv_scale(c, c.a * weight));
            opacity += c.a * weight;
            total += weight;
        }
    }
    if (opacity <= 0 || total <= 0)
        return 0;
    CqColor result = cq_priv_scale(sum, 1 / opacity);
    result.a = opacity / total;
    return cq_priv_pixel(result);
}

CqImage *cq_priv_resize_alloc(const CqImage *src, int w, int h, int *status)
{
    CqImage *dst = cq_image_alloc(w, h, 0, status);
    if (!dst)
        return NULL;
    dst->attributes = src->attributes & CQ_IMAGE_KNOWN_SUFFIX;
    for (int y = 0; y < h; ++y) {
        CqSampleRange v = sample_range(y, src->height, h);
        for (int x = 0; x < w; ++x) {
            CqSampleRange u = sample_range(x, src->width, w);
            dst->pixels[y * w + x] = resize_sample(src, u, v);
        }
    }
    return dst;
}

CqImage *cq_priv_crop_alloc(const CqImage *src, int left, int top, int w, int h,
                            int turns, int *status)
{
    cq_priv_status(status, CQ_INVALID);
    if (left < 0 || top < 0 || w < 1 || h < 1 || turns < 0 || turns > 3 ||
        w > src->width - left || h > src->height - top)
        return NULL;
    CqImage *dst = cq_image_alloc(turns % 2 ? h : w, turns % 2 ? w : h, 0,
                                  status);
    if (!dst)
        return NULL;
    dst->attributes = src->attributes;
    for (int y = 0; y < h; ++y) {
        int row = (y + top) * src->width + left;
        for (int x = 0; x < w; ++x) {
            int k = turns % 2 ? x * h + (h - 1 - y) : y * w + x;
            if (turns >= 2)
                k = w * h - 1 - k;
            dst->pixels[k] = src->pixels[row + x];
        }
    }
    return dst;
}

int cq_priv_shrink_factor(const CqImage *src)
{
    assert(src && src->width > 0 && src->height > 0);
    assert(src->width <= CQ_PIXELS / src->height);
    int pixels = src->width * src->height;
    return (int)ceil(sqrt(pixels / 1600000.0));
}

static int end_of_block(int start, int step, int limit)
{
    return start + step < limit ? start + step : limit;
}

/* Retain the true size of an edge block even if just one pixel wide or high.
   Uniform scaling would shift block boundaries across the whole image. */
static uint32_t block(const CqImage *src, int x, int y, int step, int labels)
{
    int right = end_of_block(x, step, src->width);
    int bottom = end_of_block(y, step, src->height);
    assert(right > x && bottom > y);
    assert(right - x <= step && bottom - y <= step);
    if (labels) {
        int u = (x + right) / 2;
        int v = (y + bottom) / 2;
        return src->pixels[v * src->width + u];
    }
    /* Alpha premultiplication has already truncated the channels. Weights and
       channel sums use single precision. */
    float weight = (float)((1.0 / (right - x)) * (1.0 / (bottom - y)));
    CqTint sum = {0};
    for (int j = y; j < bottom; ++j) {
        for (int i = x; i < right; ++i) {
            uint32_t v = cq_priv_project(src, j * src->width + i, 0);
            for (int c = 0; c < 4; ++c)
                sum.channel[c] += weight * cq_priv_component(v, c);
        }
    }
    uint32_t color = cq_priv_pixel(cq_priv_expand(sum));
    uint32_t first = src->pixels[y * src->width + x];
    return cq_priv_averaged(first) == color ? first : cq_priv_straight(color);
}

CqImage *cq_priv_shrink_alloc(const CqImage *src, int labels, int *code)
{
    int step = cq_priv_shrink_factor(src);
    int w = (src->width + step - 1) / step;
    int h = (src->height + step - 1) / step;
    CqImage *dst = cq_image_alloc(w, h, 0, code);
    if (!dst)
        return NULL;
    dst->attributes = src->attributes;
    if (!labels)
        dst->attributes |= CQ_IMAGE_AVERAGED;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x)
            dst->pixels[y * w + x] = block(src, x * step, y * step, step,
                                           labels);
    }
    return dst;
}
