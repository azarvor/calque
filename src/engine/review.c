#include "shadow.h"

#include <assert.h>
#include <math.h>
#include <string.h>

enum { CQ_RADIUS = 2, CQ_WINDOW = 25 };

static double core_error(const CqRefine *r, int id)
{
    const CqGroup *g = &r->groups[id];
    int count = g->inside;
    if (!count)
        return 0;
    CqTint sum = {0};
    CqTint square = {0};
    int pixel = g->first;
    for (int j = 0; j < r->part->regions[id].count; ++j) {
        assert(pixel >= 0);
        if (cq_priv_interior(r->part, pixel, CQ_RADIUS)) {
            CqTint v = cq_priv_normalized(r->part->image->pixels[pixel]);
            for (int k = 0; k < 4; ++k) {
                sum.channel[k] += v.channel[k];
                square.channel[k] += v.channel[k] * v.channel[k];
            }
        }
        pixel = r->next[pixel];
    }
    assert(pixel < 0);
    double total = 0;
    double inverse = 1.0 / count;
    for (int k = 0; k < 4; ++k) {
        double mean = sum.channel[k] * inverse;
        double spread = square.channel[k] - count * (mean * mean);
        double delta = g->color.channel[k] - mean;
        total += (k == 3 ? spread : fmax(0, spread)) + count * (delta * delta);
    }
    return total;
}

/* Reuse the temporary map for original indices. Make all decisions together on
   the same replacement trial. */
static void mark(CqRefine *r, const CqRemoval *cases)
{
    const CqImage *image = r->part->image;
    int w = image->width;
    int h = image->height;
    assert(w > 0 && h > 0);
    for (int i = 0; i < w * h; ++i) {
        if (!cases[r->area[i]].flagged)
            continue;
        int x = i % w;
        int y = i / w;
        int left = x >= CQ_RADIUS ? x - CQ_RADIUS : 0;
        int right = x + CQ_RADIUS < w ? x + CQ_RADIUS : w - 1;
        int top = y >= CQ_RADIUS ? y - CQ_RADIUS : 0;
        assert(left <= right && right < w);
        for (int v = top; v <= y + CQ_RADIUS && v < h; ++v) {
            unsigned char *start = r->seen + v * w + left;
            (void)memset(start, 1, (size_t)(right - left + 1));
        }
    }
}

/* A pixel may belong to several rings. Compute its error once and count it only
   once per fringe. */
static int adjacent(const CqRefine *r, const CqRemoval *cases, int i, int *ids)
{
    int w = r->part->image->width;
    int h = r->part->image->height;
    int x = i % w;
    int y = i / w;
    int count = 0;
    int left = x >= CQ_RADIUS ? x - CQ_RADIUS : 0;
    int top = y >= CQ_RADIUS ? y - CQ_RADIUS : 0;
    for (int v = top; v <= y + CQ_RADIUS && v < h; ++v) {
        for (int u = left; u <= x + CQ_RADIUS && u < w; ++u) {
            int id = r->area[v * w + u];
            if (id == r->area[i] || !cases[id].flagged)
                continue;
            int k = 0;
            for (; k < count && ids[k] != id; ++k)
                continue;
            if (k == count)
                ids[count++] = id;
        }
    }
    assert(count < CQ_WINDOW);
    return count;
}

static void before(CqRefine *r, CqRemoval *cases)
{
    const CqPartition *p = r->part;
    int n = p->image->width * p->image->height;
    int ordinal = 0;
    for (int id = 0; id < p->count; ++id) {
        CqRemoval *m = &cases[id];
        if (!m->flagged)
            continue;
        /* Index interior error by fringe rank and edge error by region number
           on the initial map. */
        assert(ordinal <= id);
        m->before = (float)core_error(r, ordinal);
        m->area = m->count;
        ++ordinal;
    }
    mark(r, cases);
    for (int i = 0; i < n; ++i) {
        if (!r->seen[i])
            continue;
        int ids[CQ_WINDOW];
        int count = adjacent(r, cases, i, ids);
        CqRemoval *m = &cases[r->area[i]];
        int own = m->flagged && !cq_priv_interior(p, i, CQ_RADIUS);
        if (!own && !count)
            continue;
        float value = (float)cq_priv_score(r, i, -1, -1, CQ_PATCH_WIDE);
        if (own)
            m->before = (float)(m->before + value);
        for (int k = 0; k < count; ++k) {
            CqRemoval *other = &cases[ids[k]];
            other->before = (float)(other->before + value);
            ++other->area;
        }
    }
}

/* After propagation count fringe pixels before their surrounding ring. Round
   each addition in single precision. */
static void after(CqRefine *r, CqRemoval *cases)
{
    int n = r->part->image->width * r->part->image->height;
    mark(r, cases);
    for (int i = 0; i < n; ++i) {
        CqRemoval *m = &cases[r->area[i]];
        if (m->flagged) {
            double cost = cq_priv_score(r, i, -1, -1, CQ_PATCH_WIDE);
            m->after = (float)(m->after + cost);
        }
    }
    for (int i = 0; i < n; ++i) {
        if (!r->seen[i])
            continue;
        int ids[CQ_WINDOW];
        int count = adjacent(r, cases, i, ids);
        if (!count)
            continue;
        double cost = cq_priv_score(r, i, -1, -1, CQ_PATCH_WIDE);
        for (int k = 0; k < count; ++k) {
            CqRemoval *m = &cases[ids[k]];
            m->after = (float)(m->after + cost);
        }
    }
}

void cq_priv_review(CqRefine *r, CqRemoval *cases, CqEdge *queue, int quality)
{
    CqPartition *p = r->part;
    int n = p->image->width * p->image->height;
    assert(r->area && cases && queue);
    assert(p->count > 0 && p->count <= n);
    (void)memcpy(r->area, p->labels, (size_t)n * sizeof(*p->labels));
    cq_priv_index_regions(r, CQ_RADIUS);
    before(r, cases);
    for (int id = 0; id < p->count; ++id) {
        if (cases[id].flagged && !cq_priv_flood(r, cases, queue, id))
            cases[id].flagged = -1;
    }
    /* Every transferred pixel shares a side with its receiving region.
       Neighbors stay connected and retain their numbers. */
    cq_priv_recount(p);
    cq_priv_index_regions(r, CQ_RADIUS);
    after(r, cases);
    for (int i = 0; i < p->count; ++i) {
        if (cases[i].flagged > 0)
            cases[i].flagged = cq_priv_accept(&cases[i], quality) ? 1 : -1;
    }
    for (int i = 0; i < n; ++i) {
        int id = r->area[i];
        if (cases[id].flagged < 0)
            p->labels[i] = id;
    }
}
