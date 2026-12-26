#ifndef CQ_COLOR_H
#define CQ_COLOR_H

#include <math.h>
#include <stdint.h>

#include "core.h"

/** Double-precision BGRA channels used for filtering and compositing. */
typedef struct CqColor {
    double b;
    double g;
    double r;
    double a;
} CqColor;

/** Four single-precision channels. Normalized source tints use BGRA. */
typedef struct CqTint {
    float channel[4];
} CqTint;

/**
 * Advance a caller-owned deterministic sequence and return a value in [0, 1).
 */
static inline double cq_priv_sequence(unsigned *seed)
{
    *seed = (*seed * 2003u) % CQ_SEED_MODULUS;
    return *seed * (1.0 / (double)CQ_SEED_MODULUS);
}

static inline float cq_priv_component(uint32_t pixel, int index)
{
    uint32_t byte = (pixel >> (index * 8)) & 255u;
    return (float)byte * (1.0f / 255.0f);
}

static inline CqTint cq_priv_normalized(uint32_t pixel)
{
    CqTint v;
    for (int c = 0; c < 4; ++c)
        v.channel[c] = cq_priv_component(pixel, c);
    return v;
}

/* The selected palette uses 16-bit channels (257 times the byte). Direct
   division reproduces this rounding. The input pixel uses the rounded
   cq_priv_component factor even on a tie. */
static inline CqTint cq_priv_palette_tint(uint32_t pixel)
{
    CqTint v;
    for (int c = 0; c < 4; ++c) {
        uint32_t byte = (pixel >> (c * 8)) & 255u;
        v.channel[c] = (float)byte / 255.0f;
    }
    return v;
}

static inline CqColor cq_priv_expand(CqTint value)
{
    const float *v = value.channel;
    return (CqColor){255.0 * v[0], 255.0 * v[1], 255.0 * v[2], 255.0 * v[3]};
}

static inline float cq_priv_tint_dist(CqTint a, CqTint b)
{
    float d = 0;
    for (int c = 0; c < 4; ++c) {
        float delta = a.channel[c] - b.channel[c];
        d += delta * delta;
    }
    return d;
}

extern const float cq_priv_srgb_lut[256];

static inline float cq_priv_srgb_linear(float c)
{
    if (c <= 0.0f)
        return 0.0f;
    if (c >= 1.0f)
        return 1.0f;
    return c <= 0.04045f ? c * (1.0f / 12.92f) :
                           powf((c + 0.055f) * (1.0f / 1.055f), 2.4f);
}

static inline float cq_priv_cbrt_smooth(float x)
{
    /* Use the linear toe of CIELAB below (6/29)^3 to avoid amplifying
       small offsets near the singular derivative of cbrt at zero. */
    const float x0 = 0.00885645168f;
    const float slope = 23.3611111f;
    if (x <= 0.0f)
        return 0.0f;
    return x < x0 ? x * slope : cbrtf(x);
}

static inline CqTint cq_priv_oklab_linear(float b, float g, float r, float a)
{
    float l = 0.4122214708f * r + 0.5363325363f * g + 0.0514459929f * b;
    float m = 0.2119034982f * r + 0.6806995451f * g + 0.1073969566f * b;
    float s = 0.0883024619f * r + 0.2817188376f * g + 0.6299787005f * b;
    float l_ = cq_priv_cbrt_smooth(l);
    float m_ = cq_priv_cbrt_smooth(m);
    float s_ = cq_priv_cbrt_smooth(s);
    const float k = 1.73205080757f;
    CqTint out;
    out.channel[0] =
        k * (0.2104542553f * l_ + 0.7936177850f * m_ - 0.0040720468f * s_);
    out.channel[1] =
        k * (1.9779984951f * l_ - 2.4285922050f * m_ + 0.4505937099f * s_);
    out.channel[2] =
        k * (0.0259040371f * l_ + 0.7827717662f * m_ - 0.8086757660f * s_);
    out.channel[3] = a;
    return out;
}

/* Convert BGRA Tint in [0,1] to perceptual Oklab scaled by sqrt(3) so black-to-
   white Euclidean distance matches sRGB [0,1]^3 while keeping hue differences
   (such as yellow vs orange) perceptually uniform. */
static inline CqTint cq_priv_oklab_tint(CqTint bgra)
{
    return cq_priv_oklab_linear(cq_priv_srgb_linear(bgra.channel[0]),
                                cq_priv_srgb_linear(bgra.channel[1]),
                                cq_priv_srgb_linear(bgra.channel[2]),
                                bgra.channel[3]);
}

static inline CqTint cq_priv_oklab_pixel(uint32_t pixel)
{
    return cq_priv_oklab_linear(cq_priv_srgb_lut[pixel & 255u],
                                cq_priv_srgb_lut[(pixel >> 8) & 255u],
                                cq_priv_srgb_lut[(pixel >> 16) & 255u],
                                cq_priv_component(pixel, 3));
}

static inline float cq_priv_oklab_dist(CqTint a, CqTint b)
{
    return cq_priv_tint_dist(cq_priv_oklab_tint(a), cq_priv_oklab_tint(b));
}

static inline CqColor cq_priv_color(uint32_t c)
{
    CqColor v = {c & 255u, (c >> 8) & 255u, (c >> 16) & 255u, c >> 24};
    return v;
}

static inline uint32_t cq_priv_byte(double x)
{
    if (x >= 255)
        return 255;
    return x > 0 ? (uint32_t)(x + 0.5) : 0;
}

static inline uint32_t cq_priv_pixel(CqColor v)
{
    return cq_priv_byte(v.b) | (cq_priv_byte(v.g) << 8) |
           (cq_priv_byte(v.r) << 16) | (cq_priv_byte(v.a) << 24);
}

static inline CqColor cq_priv_scale(CqColor v, double k)
{
    return (CqColor){v.b * k, v.g * k, v.r * k, v.a * k};
}

static inline CqColor cq_priv_add(CqColor x, CqColor y)
{
    return (CqColor){x.b + y.b, x.g + y.g, x.r + y.r, x.a + y.a};
}

static inline CqColor cq_priv_sub(CqColor x, CqColor y)
{
    return (CqColor){x.b - y.b, x.g - y.g, x.r - y.r, x.a - y.a};
}

static inline double cq_priv_dot(CqColor x, CqColor y)
{
    return x.b * y.b + x.g * y.g + x.r * y.r + x.a * y.a;
}

static inline double cq_priv_dist(CqColor x, CqColor y)
{
    CqColor d = cq_priv_sub(x, y);
    return cq_priv_dot(d, d);
}

static inline CqColor cq_priv_mix(CqColor a, CqColor b, double t)
{
    return cq_priv_add(a, cq_priv_scale(cq_priv_sub(b, a), t));
}

/* Normalize alpha before multiplication and truncation. Order matters even for
   some products divisible by 255. */
static inline uint32_t cq_priv_associate(uint32_t pixel)
{
    uint32_t a = pixel >> 24;
    if (a == 255)
        return pixel;
    double scale = a * (1.0 / 255);
    uint32_t b = (uint32_t)((pixel & 255u) * scale);
    uint32_t g = (uint32_t)(((pixel >> 8) & 255u) * scale);
    uint32_t r = (uint32_t)(((pixel >> 16) & 255u) * scale);
    return (a << 24) | (r << 16) | (g << 8) | b;
}

static inline uint32_t cq_priv_ink(const CqDrawing *d, int id)
{
    return cq_priv_original_ink(d, id) ? d->inks[id].value :
                                         cq_priv_associate(d->colors[id]);
}

/* Recover the smallest channel value that yields the premultiplied byte. Use
   white for values unreachable after smoothing. */
static inline uint32_t straight_channel(uint32_t c, uint32_t a)
{
    if (c >= a)
        return 255;
    uint32_t v = (c * 255u + a - 1u) / a;
    if (v * (a * (1.0 / 255)) < c)
        ++v;
    return v;
}

static inline uint32_t cq_priv_straight(uint32_t pixel)
{
    uint32_t a = pixel >> 24;
    if (a == 255 || a == 0)
        return a ? pixel : 0;
    uint32_t b = straight_channel(pixel & 255u, a);
    uint32_t g = straight_channel((pixel >> 8) & 255u, a);
    uint32_t r = straight_channel((pixel >> 16) & 255u, a);
    return (a << 24) | (r << 16) | (g << 8) | b;
}

/* Block reduction has rounded all four premultiplied bytes. The integer inverse
   recovers them from RGB even where normalized multiplication by 255 would lose
   one unit. */
static inline uint32_t cq_priv_averaged(uint32_t pixel)
{
    uint32_t a = pixel >> 24;
    uint32_t b = (pixel & 255u) * a / 255u;
    uint32_t g = ((pixel >> 8) & 255u) * a / 255u;
    uint32_t r = ((pixel >> 16) & 255u) * a / 255u;
    return (a << 24) | (r << 16) | (g << 8) | b;
}

static inline uint32_t cq_priv_project(const CqImage *image, int index,
                                       uint32_t background)
{
    uint32_t pixel = image->pixels[index];
    if (image->attributes & CQ_IMAGE_PREPARED)
        return pixel;
    uint32_t a = pixel >> 24;
    uint32_t source = image->attributes & CQ_IMAGE_AVERAGED ?
                          cq_priv_averaged(pixel) :
                          cq_priv_associate(pixel);
    if (a == 255 || !background)
        return source;
    CqColor v = cq_priv_add(cq_priv_color(source),
                            cq_priv_scale(cq_priv_color(background),
                                          (255u - a) / 255.0));
    v.a = 255;
    return cq_priv_pixel(v);
}

static inline uint32_t cq_priv_flatten(uint32_t pixel, uint32_t background)
{
    uint32_t alpha = pixel >> 24;
    if (alpha == 255)
        return pixel;
    if (!background)
        return alpha ? pixel : 0;
    CqColor v = cq_priv_mix(cq_priv_color(background), cq_priv_color(pixel),
                            alpha / 255.0);
    v.a = 255;
    return cq_priv_pixel(v);
}

#endif
