#include "geometry.h"

#include <assert.h>

typedef struct CqWalk {
    int dx;
    int dy;
    int count;
    unsigned horizontal;
    unsigned vertical;
} CqWalk;

typedef struct CqMotif {
    int length;
    unsigned axes;
    int first;
    int second;
} CqMotif;

/* The final return to a junction can join two points diagonally. Each axis
   therefore needs its own bit for a single step. Unused interior positions are
   zero. */
static const CqMotif *match(const CqWalk *walk)
{
    static const CqMotif motifs[] = {
        {5, 0, 0, 0},
        {9, 0xaa, 3, 6},
        {9, 0x92, 3, 6},
        {13, 0x1111, 5, 8},
        {10, 0x84, 5, 0},
        {10, 0x14a, 5, 0}
    };
    for (size_t i = 0; i < sizeof(motifs) / sizeof(*motifs); ++i) {
        const CqMotif *m = &motifs[i];
        if (m->length > walk->count)
            continue;
        unsigned mask = (1u << m->length) - 1u;
        if ((mask & walk->horizontal) == m->axes ||
            (mask & walk->vertical) == m->axes)
            return m;
    }
    return NULL;
}

static const CqMotif *follow(CqWalk *walk, const CqKnot *a, const CqKnot *b)
{
    if (a->fixed || b->fixed || a->removed || b->removed) {
        *walk = (CqWalk){0};
        return NULL;
    }
    int dx = (int)(b->grid.x - a->grid.x);
    int dy = (int)(b->grid.y - a->grid.y);
    assert(dx || dy);
    assert(dx >= -1 && dx <= 1 && dy >= -1 && dy <= 1);
    /* A reversal on either axis splits the staircase. */
    if (dx * walk->dx < 0 || dy * walk->dy < 0) {
        walk->horizontal = 0;
        walk->vertical = 0;
        walk->count = 0;
    }
    if (dx)
        walk->dx = dx;
    if (dy)
        walk->dy = dy;
    walk->horizontal = (walk->horizontal << 1) | (unsigned)(dx != 0);
    walk->vertical = (walk->vertical << 1) | (unsigned)(dy != 0);
    if (walk->count < 31)
        ++walk->count;
    assert(walk->count >= 1 && walk->count <= 31);
    return walk->count < 5 ? NULL : match(walk);
}

void cq_priv_compact_steps(CqChain *chain)
{
    CqKnot *knots = chain->knots;
    int n = chain->length + !chain->closed;
    int count = 0;
    int gap = 0;
    for (int i = 0; i < n; ++i) {
        if (knots[i].removed) {
            ++gap;
            continue;
        }
        assert(gap >= 0 && gap <= 12);
        knots[count] = knots[i];
        knots[count].skipped = (unsigned char)gap;
        gap = 0;
        ++count;
    }
    assert(count >= (chain->closed ? 4 : 2));
    chain->length = count - !chain->closed;
    if (chain->closed) {
        assert(gap + knots[0].skipped <= 12);
        knots[0].skipped = (unsigned char)(gap + knots[0].skipped);
        knots[count] = knots[0];
    }
}

static double chord_deviation(CqPoint a, CqPoint b, CqPoint p)
{
    CqPoint ab = cq_priv_minus(b, a);
    double len = cq_priv_norm(ab);
    if (len < 1e-12)
        return 0;
    CqPoint ap = cq_priv_minus(p, a);
    return fabs(ab.x * ap.y - ab.y * ap.x) / len;
}

static double span_max_deviation(const CqKnot *knots, int first, int last)
{
    double worst = 0;
    for (int k = first + 1; k < last; ++k) {
        double d = chord_deviation(knots[first].grid, knots[last].grid,
                                   knots[k].grid);
        if (d > worst)
            worst = d;
    }
    return worst;
}

static int find_shallow_end(const CqKnot *knots, int start, int last_idx)
{
    int dx_sign = 0;
    int dy_sign = 0;
    int best = start;
    int max_j = start + 10 < last_idx ? start + 10 : last_idx;
    for (int j = start + 1; j <= max_j; ++j) {
        if (knots[j].fixed || knots[j].removed)
            break;
        int dx = (int)(knots[j].grid.x - knots[j - 1].grid.x);
        int dy = (int)(knots[j].grid.y - knots[j - 1].grid.y);
        if ((dx && dy) || dx * dx_sign < 0 || dy * dy_sign < 0)
            break;
        if (dx)
            dx_sign = dx;
        if (dy)
            dy_sign = dy;
        if (j - start >= 5 && dx_sign && dy_sign &&
            span_max_deviation(knots, start, j) <= 0.55)
            best = j;
    }
    return best;
}

/* Simplify monotonic shallow-slope digital straight segments (e.g. 1:4 to 1:10)
   that fall outside the 6 short staircase motifs. Never crosses vertex 0 so
   loop closure spans stay exact. */
static void shallow_runs(CqChain *chain)
{
    assert(chain && chain->knots);
    int n = chain->length;
    int last_idx = chain->closed ? n - 1 : n;
    CqKnot *knots = chain->knots;
    int kept = 0;
    for (int k = 0; k <= last_idx; ++k)
        kept += !knots[k].removed;
    int i = 0;
    for (int step = 0; step <= last_idx && i + 5 <= last_idx; ++step) {
        if (knots[i].fixed || knots[i].removed) {
            ++i;
            continue;
        }
        int best = find_shallow_end(knots, i, last_idx);
        int drop = best - i - 1;
        if (best >= i + 5 && (!chain->closed || kept - drop >= 4)) {
            for (int k = i + 1; k < best; ++k)
                knots[k].removed = true;
            kept -= drop;
            i = best;
        } else {
            ++i;
        }
    }
}

/* A junction belongs to several chains and must stay fixed. On loops revisit at
   most thirty steps past the start to detect staircases spanning the closure.
   */
void cq_priv_mark_steps(CqChain *chain, int perimeter)
{
    int n = chain->length;
    assert(n > 0 && n < chain->capacity);
    assert(perimeter >= n && perimeter <= CQ_EDGES);
    if (chain->exterior || chain->profile->contour_aa || perimeter < 20)
        return;
    if (n < 5)
        return;
    CqWalk walk = {0};
    int steps = n + (chain->closed ? 30 : 0);
    int count = n + !chain->closed;
    CqKnot *knots = chain->knots;
    for (int i = 1; i <= steps; ++i) {
        CqKnot *a = &knots[(i - 1) % count];
        CqKnot *b = &knots[i % count];
        const CqMotif *m = follow(&walk, a, b);
        if (!m)
            continue;
        for (int j = 1; j < m->length; ++j) {
            if (j != m->first && j != m->second)
                knots[(i - m->length + j) % count].removed = true;
        }
        walk = (CqWalk){0};
    }
    shallow_runs(chain);
}
