#include "shadow.h"

#include <assert.h>
#include <float.h>
#include <math.h>
#include <stdlib.h>

#include "classify.h"

enum { CQ_BINS = 4, CQ_CELLS = CQ_BINS * CQ_BINS * CQ_BINS * CQ_BINS };

typedef struct CqShadowCenters {
    int first[CQ_CELLS];
    int *next;
} CqShadowCenters;

typedef struct CqCovariance {
    float value[4][4];
} CqCovariance;

static double light(CqTint v, int neighbor)
{
    double b = 0.11 * v.channel[0];
    double g = 0.59 * v.channel[1];
    double r = 0.30 * v.channel[2];
    return neighbor ? r + b + g : b + g + r;
}

int cq_priv_fringe(const CqFringe *f)
{
    assert(f && f->count > 0 && f->energy >= 0);
    assert(f->ratio >= 0 && f->ratio <= f->count);
    if (f->ratio >= 0.00402429) {
        if (f->ratio >= 0.0241458 || sqrt(f->laplace / f->count) >= 0.0473801)
            return 0;
        return f->variance >= 0.0138127 || f->distance >= 0.0102382;
    }
    if (f->deep >= 2) {
        if (!f->darker)
            return 0;
        if (!f->brighter)
            return f->laplace < 0.0112894;
        if (f->residual >= 0.449972)
            return 0;
        return f->light >= 0.118876 ? f->neighbors <= 5 : f->energy < 41.535;
    }
    if (f->broad < 2)
        return 0;
    if (sqrt(f->laplace / f->count) >= 0.0491163)
        return f->variance >= 0.196468;
    return f->darker < 2;
}

int cq_priv_accept(const CqRemoval *m, int quality)
{
    assert(m && m->flagged && m->count > 0 && m->area >= m->count);
    assert(quality >= 0 && quality <= 2);
    if (m->after - m->before >= 3.57554)
        return m->before * (1.0f / (float)m->area) < 0.00258463;
    if (sqrt(m->laplace) / m->count >= 0.0442212)
        return !quality || (m->after < 0.694472 && m->energy >= 3.09081);
    return m->distance >= 0.00627504 || quality ||
           sqrt(m->energy / m->count) >= 0.934367;
}

static void accumulate(CqCovariance *cov, CqTint pixel)
{
    for (int i = 0; i < 4; ++i) {
        for (int j = 0; j < 4; ++j)
            cov->value[i][j] += pixel.channel[i] * pixel.channel[j];
    }
}

static double product(CqTint a, CqTint b)
{
    double sum = 0;
    for (int k = 0; k < 4; ++k)
        sum += (double)a.channel[k] * b.channel[k];
    return sum;
}

static CqTint apply(const CqCovariance *cov, CqTint v)
{
    CqTint out = {0};
    for (int i = 0; i < 4; ++i) {
        for (int j = 0; j < 4; ++j)
            out.channel[i] += cov->value[i][j] * v.channel[j];
    }
    return out;
}

/* A fringe mixing two colors is nearly collinear. Power iteration finds its
   principal axis in four channels. */
static CqTint principal(const CqCovariance *cov)
{
    CqTint axis = {{1, 1, 1, 1}};
    CqTint next = apply(cov, axis);
    float previous = 0;
    for (int step = 0; step < 10; ++step) {
        float length = (float)sqrt(product(next, next));
        if (length <= 0)
            return (CqTint){0};
        float scale = 1.0f / length;
        for (int k = 0; k < 4; ++k)
            axis.channel[k] = next.channel[k] * scale;
        next = apply(cov, axis);
        float lambda = (float)product(next, axis);
        if (fabs((double)lambda - previous) < 0.000001f)
            break;
        previous = lambda;
    }
    return axis;
}

static double residual(const CqRefine *r, int id, CqTint mean, CqTint axis)
{
    const CqImage *image = r->part->image;
    int pixel = r->groups[id].first;
    int count = r->part->regions[id].count;
    assert(count > 0 && pixel >= 0);
    double total = 0;
    for (int i = 0; i < count; ++i) {
        CqTint v = cq_priv_normalized(image->pixels[pixel]);
        float along = 0;
        for (int k = 0; k < 4; ++k)
            along += axis.channel[k] * (v.channel[k] - mean.channel[k]);
        for (int k = 0; k < 4; ++k) {
            float estimate = mean.channel[k] + axis.channel[k] * along;
            v.channel[k] -= estimate;
        }
        total += product(v, v);
        pixel = r->next[pixel];
    }
    assert(pixel < 0);
    return total;
}

static void differences(CqFringe *f, const CqRefine *r, int id)
{
    const CqImage *image = r->part->image;
    CqTint mean = cq_priv_center(&r->part->regions[id]);
    int pixel = r->groups[id].first;
    int use_axis = f->ratio < 0.00402429 && f->deep >= 2 && f->darker &&
                   f->brighter;
    CqCovariance cov = {0};
    CqTint squares = {0};
    for (int i = 0; i < f->count; ++i) {
        assert(pixel >= 0 && r->part->labels[pixel] == id);
        CqTint v = cq_priv_normalized(image->pixels[pixel]);
        f->energy += cq_priv_gradient(image, pixel).energy;
        for (int c = 0; c < 4; ++c)
            squares.channel[c] += v.channel[c] * v.channel[c];
        if (use_axis)
            accumulate(&cov, v);
        pixel = r->next[pixel];
    }
    assert(pixel < 0 && f->count > 0);
    float inv = 1.0f / (float)f->count;
    for (int c = 0; c < 4; ++c) {
        float m = mean.channel[c];
        f->variance += squares.channel[c] * inv - m * m;
        if (use_axis) {
            for (int k = 0; k < 4; ++k)
                cov.value[c][k] = cov.value[c][k] * inv - m * mean.channel[k];
        }
    }
    if (use_axis)
        f->residual = residual(r, id, mean, principal(&cov));
}

static int cell(int b, int g, int r, int a)
{
    return ((b * CQ_BINS + g) * CQ_BINS + r) * CQ_BINS + a;
}

static void centers_init(CqShadowCenters *c, const CqRefine *r)
{
    for (int i = 0; i < r->part->count; ++i) {
        if (r->groups[i].inside <= 10)
            continue;
        CqColor v = cq_priv_expand(r->groups[i].color);
        int key = cell((int)v.b / 64, (int)v.g / 64, (int)v.r / 64,
                       (int)v.a / 64);
        assert(key >= 0 && key < CQ_CELLS);
        c->next[i] = c->first[key];
        c->first[key] = i + 1;
    }
}

static double nearest_in_cell(const CqShadowCenters *c, const CqRefine *r,
                              CqTint v, int key)
{
    double best = DBL_MAX;
    int item = c->first[key];
    for (int j = 0; item && j < r->part->count; ++j) {
        int i = item - 1;
        CqTint delta;
        for (int k = 0; k < 4; ++k)
            delta.channel[k] = v.channel[k] - r->groups[i].color.channel[k];
        double d = product(delta, delta);
        if (d < best)
            best = d;
        if (best == 0)
            break;
        item = c->next[i];
    }
    return best;
}

/* Both comparisons use radii below 26 levels per channel. Nonadjacent cells of
   64 levels are therefore out of range. Distances above threshold stay
   saturated. */
static double closest(const CqShadowCenters *c, const CqRefine *r, CqTint color)
{
    CqColor v = cq_priv_expand(color);
    int center[] = {(int)v.b / 64, (int)v.g / 64, (int)v.r / 64, (int)v.a / 64};
    double best = 0.0102382;
    for (int code = 0; code < 81 && best > 0; ++code) {
        int key = 0;
        int digits = code;
        for (int j = 0; j < 4; ++j) {
            int k = center[j] + digits % 3 - 1;
            if (k < 0 || k >= CQ_BINS) {
                key = -1;
                break;
            }
            key = key * CQ_BINS + k;
            digits /= 3;
        }
        if (key >= 0 && c->first[key])
            best = fmin(best, nearest_in_cell(c, r, color, key));
    }
    return best;
}

static void surroundings(CqFringe *f, const CqRefine *r, const CqPatch *patch)
{
    f->neighbors = patch->choices;
    for (int k = 0; k < patch->choices; ++k) {
        int id = r->candidates[k];
        const CqGroup *g = &r->groups[id];
        f->broad += r->part->regions[id].count >= 10;
        f->deep += g->inside >= 15;
        if (light(g->color, 1) > f->light)
            ++f->brighter;
        else
            ++f->darker;
    }
}

static int flag(CqRefine *r, CqRemoval *cases, const CqShadowCenters *c,
                const double *sums)
{
    int largest = 0;
    for (int id = 0; id < r->part->count; ++id) {
        int n = r->part->regions[id].count;
        const CqGroup *g = &r->groups[id];
        /* One region pixel covers at most nine neighboring cells. */
        if (!n || g->inside >= n * (9 * 0.0241458))
            continue;
        CqPatch patch = cq_priv_patch_init(r, id, CQ_PATCH_ALL);
        assert(patch.count >= n);
        int border = patch.count - g->inside;
        if (!patch.choices || !border)
            continue;
        CqFringe f = {.count = n,
                      .laplace = sums[id],
                      .light = light(g->color, 0),
                      .ratio = (double)g->inside / border};
        if (f.ratio >= 0.0241458)
            continue;
        surroundings(&f, r, &patch);
        differences(&f, r, id);
        f.distance = closest(c, r, g->color);
        if (!cq_priv_fringe(&f))
            continue;
        cases[id] = (CqRemoval){.energy = f.energy,
                                .laplace = f.laplace,
                                .distance = f.distance,
                                .count = n,
                                .flagged = 1};
        if (n > largest)
            largest = n;
    }
    return largest;
}

static int detect(CqRefine *r, CqRemoval *cases)
{
    const CqPartition *p = r->part;
    CqShadowCenters c = {0};
    c.next = cq_priv_array_alloc(p->count, sizeof(*c.next));
    double *sums = cq_priv_array_alloc(p->count, sizeof(*sums));
    int status = CQ_MEMORY;
    if (sums && c.next) {
        centers_init(&c, r);
        status = cq_priv_laplace(p->image, p->labels, sums, NULL);
        if (status >= 0)
            status = flag(r, cases, &c, sums);
    }
    free(sums);
    free(c.next);
    return status;
}

int cq_priv_shadows(CqRefine *r, int quality)
{
    assert(r && r->part && r->part->count > 0);
    assert(quality >= 0 && quality <= 2);
    CqRemoval *cases = cq_priv_array_alloc(r->part->count, sizeof(*cases));
    if (!cases)
        return CQ_MEMORY;
    int largest = detect(r, cases);
    int status = largest;
    if (largest > 0) {
        CqEdge *queue = cq_priv_array_alloc(largest, sizeof(*queue));
        if (queue)
            cq_priv_review(r, cases, queue, quality);
        else
            status = CQ_MEMORY;
        free(queue);
    }
    free(cases);
    return status;
}
