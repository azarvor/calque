#include "geometry.h"

#include <assert.h>
#include <stdlib.h>

#include "color.h"

typedef struct CqCoverageEdge {
    CqKnot *a;
    CqKnot *b;
    double u0;
    double u1;
    double v0;
    double v1;
    double cuts[5];
    int count;
} CqCoverageEdge;

int cq_priv_coverage_init(CqChain *chain, int pixels)
{
    CqCoverage *c = &chain->coverage;
    assert(pixels > 0 && pixels <= CQ_PIXELS);
    assert(chain->capacity > 1 && chain->capacity <= CQ_EDGES + 1);
    /* One node can displace area in its four incident pixels. A single pixel
       receives flux from several edges. */
    c->capacity = 4 * chain->capacity;
    if (c->capacity > pixels)
        c->capacity = pixels;
    c->map = cq_priv_array_alloc(pixels, sizeof(*c->map));
    c->cells = cq_priv_array_alloc(c->capacity, sizeof(*c->cells));
    c->strips = cq_priv_array_alloc(chain->capacity, sizeof(*c->strips));
    return c->map && c->cells && c->strips ? CQ_OK : CQ_MEMORY;
}

void cq_priv_coverage_uninit(CqChain *chain)
{
    CqCoverage *c = &chain->coverage;
    free(c->map);
    free(c->cells);
    free(c->strips);
    *c = (CqCoverage){0};
}

static int cell(CqCoverage *c, const CqDrawing *d, const CqImage *image,
                int index, CqColor unit)
{
    if (c->map[index])
        return c->map[index] - 1;
    int k = c->count;
    assert(k < c->capacity);
    assert(index >= 0 && index < d->width * d->height);
    CqColor base = cq_priv_color(cq_priv_ink(d, d->labels[index]));
    uint32_t pixel = cq_priv_project(image, index, d->background);
    CqColor offset = cq_priv_sub(cq_priv_color(pixel), base);
    c->cells[k] = (CqCell){.index = index, .target = cq_priv_dot(offset, unit)};
    c->map[index] = ++c->count;
    return k;
}

void cq_priv_strip(CqStrip *strip, const CqDrawing *d, CqPoint p, CqPoint q)
{
    int dx = (int)(q.x - p.x);
    int dy = (int)(q.y - p.y);
    assert(dx * dx + dy * dy == 1);
    assert(d->width > 0 && d->height > 0);
    for (int j = 0; j < 6; ++j) {
        int u = 2 * (j % 3) - 1;
        int v = j < 3 ? 1 : -1;
        int x = 2 * (int)p.x + dx * u - dy * v;
        int y = 2 * (int)p.y + dy * u + dx * v;
        strip->cells[j] = -1;
        if (x >= 0 && y >= 0 && x < 2 * d->width && y < 2 * d->height)
            strip->cells[j] = (y / 2) * d->width + x / 2;
    }
}

void cq_priv_coverage_start(CqChain *chain, const CqDrawing *d,
                            const CqImage *image, int right, int left)
{
    CqCoverage *c = &chain->coverage;
    for (int i = 0; i < c->count; ++i)
        c->map[c->cells[i].index] = 0;
    c->count = 0;
    c->contrast = 0;
    if (!c->map || !image || chain->exterior)
        return;
    assert(right >= 0 && right < d->count);
    assert(left >= 0 && left < d->count);
    CqColor a = cq_priv_color(cq_priv_ink(d, right));
    CqColor b = cq_priv_color(cq_priv_ink(d, left));
    CqColor difference = cq_priv_sub(a, b);
    double norm = cq_priv_dot(difference, difference);
    if (norm == 0)
        return;
    c->contrast = norm / 65025;
    CqColor unit = cq_priv_scale(difference, 1 / norm);
    for (int i = 0; i < chain->length; ++i) {
        CqStrip *strip = &c->strips[i];
        cq_priv_strip(strip, d, chain->knots[i].grid, chain->knots[i + 1].grid);
        for (int j = 0; j < 6; ++j) {
            int k = strip->cells[j];
            if (k >= 0)
                strip->cells[j] = cell(c, d, image, k, unit);
        }
    }
}

static void cut(CqCoverageEdge *e, double t)
{
    if (t <= 0 || t >= 1)
        return;
    assert(e->count >= 2 && e->count < 5);
    int i = e->count;
    for (; i > 0 && e->cuts[i - 1] > t; --i)
        e->cuts[i] = e->cuts[i - 1];
    e->cuts[i] = t;
    ++e->count;
}

static CqCoverageEdge edge_of(CqKnot *a, CqKnot *b)
{
    CqPoint axis = cq_priv_minus(b->grid, a->grid);
    CqPoint right = {-axis.y, axis.x};
    CqPoint p = cq_priv_minus(a->point, a->grid);
    CqPoint q = cq_priv_minus(b->point, b->grid);
    CqCoverageEdge e = {a,
                        b,
                        cq_priv_inner(p, axis),
                        1 + cq_priv_inner(q, axis),
                        cq_priv_inner(p, right),
                        cq_priv_inner(q, right),
                        {0, 1},
                        2};
    assert(e.u0 > -1 && e.u0 < 1 && e.u1 > 0 && e.u1 < 2);
    assert(e.v0 > -1 && e.v0 < 1 && e.v1 > -1 && e.v1 < 1);
    if (e.u0 < 0)
        cut(&e, -e.u0 / (e.u1 - e.u0));
    if (e.u1 > 1)
        cut(&e, (1 - e.u0) / (e.u1 - e.u0));
    if (e.v0 * e.v1 < 0)
        cut(&e, e.v0 / (e.v0 - e.v1));
    return e;
}

static int slot(double u, double v)
{
    int side = v < 0 ? 3 : 0;
    return side + (u < 0 ? 0 : (u < 1 ? 1 : 2));
}

static void joint(double *areas, double u, double v, int end)
{
    double distance = u - end;
    if (distance == 0 || v == 0)
        return;
    areas[slot(u, v)] += (end ? 0.5 : -0.5) * v * distance;
}

/* In the original edge frame, signed area equals the integral of -v du over the
   swept contour. Each line segment stays in one cell, so midpoint integration
   is exact. */
void cq_priv_sweep(CqKnot *a, CqKnot *b, double *areas)
{
    CqCoverageEdge line = edge_of(a, b);
    const CqCoverageEdge *e = &line;
    joint(areas, e->u0, e->v0, 0);
    joint(areas, e->u1, e->v1, 1);
    double du = e->u1 - e->u0;
    double dv = e->v1 - e->v0;
    for (int k = 1; k < e->count; ++k) {
        double t = (e->cuts[k] + e->cuts[k - 1]) * 0.5;
        double u = e->u0 + t * du;
        double v = e->v0 + t * dv;
        areas[slot(u, v)] -= v * du * (e->cuts[k] - e->cuts[k - 1]);
    }
}

/* Joins have opposite orientations on consecutive edges. Only normal flux on
   the displaced edge remains, weighted by 1-t and t. */
void cq_priv_flux(CqKnot *a, CqKnot *b, const double *errors, double weight)
{
    CqCoverageEdge line = edge_of(a, b);
    const CqCoverageEdge *e = &line;
    double first = 0;
    double second = 0;
    for (int k = 1; k < e->count; ++k) {
        double t = (e->cuts[k] + e->cuts[k - 1]) * 0.5;
        double u = e->u0 + t * (e->u1 - e->u0);
        double v = e->v0 + t * (e->v1 - e->v0);
        int spot = slot(u, v);
        double error = errors[spot];
        if (v == 0 && e->v0 == 0 && e->v1 == 0)
            error = (error + errors[spot + 3]) * 0.5;
        double flux = error * (e->cuts[k] - e->cuts[k - 1]);
        first += (1 - t) * flux;
        second += t * flux;
    }
    CqPoint edge = cq_priv_minus(e->b->point, e->a->point);
    CqPoint normal = {edge.y * weight, -edge.x * weight};
    e->a->gradient = cq_priv_plus(e->a->gradient, cq_priv_times(normal, first));
    e->b->gradient = cq_priv_plus(e->b->gradient,
                                  cq_priv_times(normal, second));
}

double cq_priv_mismatch(CqChain *chain, int derivative)
{
    CqCoverage *c = &chain->coverage;
    assert(c->count > 0 && c->count <= c->capacity);
    assert(c->contrast > 0 && c->contrast <= 4);
    for (int i = 0; i < c->count; ++i)
        c->cells[i].error = -c->cells[i].target;
    for (int i = 0; i < chain->length; ++i) {
        double areas[6] = {0};
        int end = chain->closed && i + 1 == chain->length ? 0 : i + 1;
        cq_priv_sweep(&chain->knots[i], &chain->knots[end], areas);
        for (int j = 0; j < 6; ++j) {
            int id = c->strips[i].cells[j];
            if (id >= 0)
                c->cells[id].error += areas[j];
        }
    }
    double energy = 0;
    for (int i = 0; i < c->count; ++i)
        energy += c->cells[i].error * c->cells[i].error;
    if (derivative) {
        for (int i = 0; i < chain->length; ++i) {
            double errors[6] = {0};
            int end = chain->closed && i + 1 == chain->length ? 0 : i + 1;
            for (int j = 0; j < 6; ++j) {
                int id = c->strips[i].cells[j];
                if (id >= 0)
                    errors[j] = c->cells[id].error;
            }
            cq_priv_flux(&chain->knots[i], &chain->knots[end], errors,
                         c->contrast);
        }
    }
    return 0.5 * c->contrast * energy;
}
