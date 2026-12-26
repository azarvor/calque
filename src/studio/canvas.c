#include "canvas.h"

#include <assert.h>
#include <float.h>
#include <math.h>

CqRect cq_priv_intersect(CqRect a, CqRect b)
{
    int x = a.x > b.x ? a.x : b.x;
    int y = a.y > b.y ? a.y : b.y;
    int64_t right_a = (int64_t)a.x + a.w;
    int64_t right_b = (int64_t)b.x + b.w;
    int64_t bottom_a = (int64_t)a.y + a.h;
    int64_t bottom_b = (int64_t)b.y + b.h;
    int64_t right = right_a < right_b ? right_a : right_b;
    int64_t bottom = bottom_a < bottom_b ? bottom_a : bottom_b;
    /* The intersection cannot exceed the smaller of the two extents. */
    int width = right > x ? (int)(right - x) : 0;
    int height = bottom > y ? (int)(bottom - y) : 0;
    return cq_priv_rect(x, y, width, height);
}

uint32_t cq_priv_blend(uint32_t bg, uint32_t fg, uint32_t opacity)
{
    assert(opacity <= 255);
    uint32_t inv = 255 - opacity;
    uint32_t r = ((bg >> 16) & 255u) * inv + ((fg >> 16) & 255u) * opacity;
    uint32_t g = ((bg >> 8) & 255u) * inv + ((fg >> 8) & 255u) * opacity;
    uint32_t b = (bg & 255u) * inv + (fg & 255u) * opacity;
    return 0xff000000u | (((r + 127) / 255) << 16) | (((g + 127) / 255) << 8) |
           ((b + 127) / 255);
}

void cq_priv_fill(CqCanvas *c, CqRect r, uint32_t rgb)
{
    r = cq_priv_intersect(c->clip, r);
    if (!r.w || !r.h)
        return;
    uint32_t pixel = rgb | 0xff000000u;
    for (int y = r.y; y < r.y + r.h; ++y) {
        uint32_t *p = c->image->pixels + y * c->image->width + r.x;
        for (int i = 0; i < r.w; ++i)
            p[i] = pixel;
    }
}

void cq_priv_tint(CqCanvas *c, CqRect r, uint32_t rgb, uint32_t alpha)
{
    r = cq_priv_intersect(c->clip, r);
    if (!r.w || !r.h)
        return;
    for (int y = r.y; y < r.y + r.h; ++y) {
        uint32_t *p = c->image->pixels + y * c->image->width + r.x;
        for (int i = 0; i < r.w; ++i)
            p[i] = cq_priv_blend(p[i], rgb, alpha);
    }
}

static void pixel(CqCanvas *c, int x, int y, uint32_t rgb, double opacity)
{
    assert(x >= 0 && x < c->image->width);
    assert(y >= 0 && y < c->image->height);
    if (!(opacity > 0))
        return;
    uint32_t *p = c->image->pixels + y * c->image->width + x;
    if (opacity >= 1)
        *p = rgb | 0xff000000u;
    else if (!(*p >> 24))
        *p = (rgb & 0xffffffu) | ((uint32_t)(opacity * 255 + 0.5) << 24);
    else
        *p = cq_priv_blend(*p, rgb, (uint32_t)(opacity * 255 + 0.5));
}

static double axis(double pos, int start, int span, double radius)
{
    double mid = start + 0.5 * span;
    double delta = fabs(pos - mid) - (0.5 * span - radius);
    return delta > 0 ? delta : 0;
}

void cq_priv_shade_rect(CqCanvas *c, CqRect r, double radius, uint32_t top,
                        uint32_t bottom)
{
    if (r.w <= 0 || r.h <= 0)
        return;
    if (radius <= 0 && top == bottom) {
        cq_priv_fill(c, r, top);
        return;
    }
    radius = fmax(0, fmin(radius, 0.5 * fmin(r.w, r.h)));
    CqRect area = cq_priv_intersect(c->clip, r);
    for (int y = area.y; y < area.y + area.h; ++y) {
        uint32_t rgb = top;
        if (top != bottom && r.h > 1) {
            uint32_t weight = (uint32_t)(y - r.y) * 255u / (uint32_t)(r.h - 1);
            rgb = cq_priv_blend(top, bottom, weight);
        }
        double dy = axis(y + 0.5, r.y, r.h, radius);
        if (dy == 0) {
            cq_priv_fill(c, cq_priv_rect(area.x, y, area.w, 1), rgb);
            continue;
        }
        for (int x = area.x; x < area.x + area.w; ++x) {
            double dx = axis(x + 0.5, r.x, r.w, radius);
            double distance = sqrt(dx * dx + dy * dy);
            pixel(c, x, y, rgb, radius + 0.5 - distance);
        }
    }
}

void cq_priv_round(CqCanvas *c, CqRect r, double radius, uint32_t rgb)
{
    cq_priv_shade_rect(c, r, radius, rgb, rgb);
}

void cq_priv_box(CqCanvas *c, CqRect r, double radius, uint32_t edge,
                 uint32_t fill)
{
    cq_priv_round(c, r, radius, edge);
    cq_priv_round(c, cq_priv_inset(r, 1), radius - 1, fill);
}

void cq_priv_shadow(CqCanvas *c, CqRect r, int radius, int blur, int shade)
{
    assert(blur > 0 && shade >= 0 && shade <= 255);
    assert(radius >= 0);
    CqRect area = cq_priv_intersect(c->clip, cq_priv_inset(r, -blur));
    for (int y = area.y; y < area.y + area.h; ++y) {
        double dy = axis(y + 0.5, r.y, r.h, radius);
        int right = r.x + r.w - radius;
        for (int x = area.x; x < area.x + area.w; ++x) {
            if (dy == 0 && x >= r.x + radius && x < right)
                x = right;
            if (x >= area.x + area.w)
                break;
            double dx = axis(x + 0.5, r.x, r.w, radius);
            double d = fmax(0, sqrt(dx * dx + dy * dy) - radius);
            double value = fmax(0, 1 - d / blur);
            pixel(c, x, y, 0x080a0f, value * value * shade / 255);
        }
    }
}

void cq_priv_line(CqCanvas *c, CqPoint p, CqPoint q, double width, uint32_t rgb)
{
    double dx = q.x - p.x;
    double dy = q.y - p.y;
    double squared = dx * dx + dy * dy;
    if (!(width > 0 && width <= DBL_MAX && squared <= DBL_MAX))
        return;

    /* Clip in floating point. Only visible bounds are converted to ints. */
    CqRect clip = c->clip;
    double radius = 0.5 * (width + 1);
    double left = fmax(clip.x, fmin(p.x, q.x) - radius);
    double top = fmax(clip.y, fmin(p.y, q.y) - radius);
    double right = fmin(clip.x + clip.w, fmax(p.x, q.x) + radius);
    double bottom = fmin(clip.y + clip.h, fmax(p.y, q.y) + radius);
    if (left >= right || top >= bottom)
        return;
    int x0 = (int)floor(left);
    int x1 = (int)ceil(right);
    int y0 = (int)floor(top);
    int y1 = (int)ceil(bottom);
    double inverse = squared > 0 ? 1 / squared : 0;
    for (int y = y0; y < y1; ++y) {
        double v = y + 0.5 - p.y;
        for (int x = x0; x < x1; ++x) {
            double u = x + 0.5 - p.x;
            double t = (u * dx + v * dy) * inverse;
            t = t < 0 ? 0 : (t > 1 ? 1 : t);
            double a = u - t * dx;
            double b = v - t * dy;
            double d = a * a + b * b;
            if (d < radius * radius)
                pixel(c, x, y, rgb, radius - sqrt(d));
        }
    }
}

void cq_priv_circle(CqCanvas *c, CqPoint p, double radius, uint32_t rgb)
{
    cq_priv_line(c, p, p, 2 * radius, rgb);
}

void cq_priv_bezier(CqCanvas *c, CqCurve curve, double width, uint32_t rgb)
{
    int steps = cq_priv_steps(&curve, 1, 0.15);
    CqPoint last = curve.a;
    for (int i = 1; i <= steps; ++i) {
        CqPoint next = cq_priv_evaluate(&curve, (double)i / steps);
        cq_priv_line(c, last, next, width, rgb);
        last = next;
    }
}
