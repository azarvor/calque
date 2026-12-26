#include "geometry.h"

#include <assert.h>
#include <float.h>
#include <math.h>

/* Each change in grid half-edge direction yields a vertex. Aligned sides form a
   single segment. */
static int aligned(const CqChain *chain, CqCurve *output)
{
    const CqKnot *knots = chain->knots;
    int count = 0;
    int n = chain->length;
    CqPoint a = knots[0].point;
    for (int i = 1; i <= n; ++i) {
        CqPoint d = knots[i].point;
        if (i < n) {
            CqPoint v = knots[i + 1].point;
            if ((a.x == d.x && d.x == v.x) || (a.y == d.y && d.y == v.y))
                continue;
        }
        assert(count < n);
        assert(a.x == d.x || a.y == d.y);
        output[count++] = (CqCurve){a, a, d, d, 1};
        a = d;
    }
    return count;
}

/* Rotate a closed loop in place so index 0 sits at the chosen starting vertex.
   When no corner exists, anchor at the leftmost/topmost extremum for symmetric
   splits on circles and ovals. */
static void rotate_loop(CqChain *chain, int pivot)
{
    int n = chain->length;
    CqKnot *k = chain->knots;
    if (pivot <= 0 || pivot >= n)
        return;
    cq_priv_reverse(k, pivot);
    cq_priv_reverse(k + pivot, n - pivot);
    cq_priv_reverse(k, n);
    k[n] = k[0];
}

static int loop_anchor(const CqChain *chain)
{
    int n = chain->length;
    const CqKnot *k = chain->knots;
    assert(chain->closed && n >= 4 && n < chain->capacity);
    if (k[0].corner)
        return 0;
    for (int i = n - 1; i > 0; --i) {
        if (k[i].corner)
            return i;
    }
    int best = 0;
    for (int i = 1; i < n; ++i) {
        if (k[i].point.x < k[best].point.x ||
            (k[i].point.x == k[best].point.x && k[i].point.y < k[best].point.y))
            best = i;
    }
    return best;
}

/* Map fit_end to an L-infinity pointwise tolerance in pixels. */
static double tolerance(const CqProfile *profile)
{
    if (profile->fit_end <= 0)
        return 0.22;
    double tol = 0.55 * sqrt(profile->fit_end);
    if (tol < 0.08)
        tol = 0.08;
    if (tol > 2.0)
        tol = 2.0;
    return tol;
}

/* Total unsigned turning angle inside (first, last). Splitting arcs that bend
   more than ~150 degrees prevents a single cubic from trying to wrap a loop. */
static double total_turn(const CqChain *chain, int first, int last)
{
    double sum = 0;
    const CqKnot *k = chain->knots;
    for (int i = first + 1; i < last; ++i) {
        CqPoint u = cq_priv_unit(cq_priv_minus(k[i].point, k[i - 1].point));
        CqPoint v = cq_priv_unit(cq_priv_minus(k[i + 1].point, k[i].point));
        if (cq_priv_square(u) < 0.5 || cq_priv_square(v) < 0.5)
            continue;
        double c = fmax(-1.0, fmin(1.0, cq_priv_inner(u, v)));
        sum += cq_priv_acos(c);
    }
    return sum;
}

static double evaluate_span(CqChain *chain, int first, int last, int *worst)
{
    CqCurve curve;
    double err = cq_priv_piece_max(chain, first, last, &curve, worst);
    if (chain->profile->keep_islands && chain->closed &&
        last - first == chain->length) {
        CqPoint a = cq_priv_minus(curve.b, curve.a);
        CqPoint b = cq_priv_minus(curve.c, curve.a);
        if (curve.line || fabs(a.x * b.y - a.y * b.x) < 1e-12)
            return DBL_MAX;
    }
    return err;
}

static int split_point(int first, int last, int worst)
{
    int len = last - first;
    assert(len >= 2);
    /* Avoid creating 1-edge segments inside smooth curves when a slightly
       shifted split keeps at least one interior vertex per side. */
    int lo = first + 1;
    int hi = last - 1;
    if (len >= 4) {
        lo = first + 2;
        hi = last - 2;
    }
    if (worst < lo || worst > hi)
        worst = first + len / 2;
    if (worst < lo)
        worst = lo;
    if (worst > hi)
        worst = hi;
    return worst;
}

static int antipodal(const CqChain *chain, int a)
{
    int n = chain->length;
    const CqKnot *k = chain->knots;
    CqPoint origin = k[a].point;
    int best = (a + n / 2) % n;
    double farthest = -1;
    for (int i = 2; i <= n - 2; ++i) {
        int idx = (a + i) % n;
        double d2 = cq_priv_square(cq_priv_minus(k[idx].point, origin));
        if (d2 > farthest) {
            farthest = d2;
            best = idx;
        }
    }
    return best;
}

static double subchain_tol(const CqChain *chain, int start, int end, double tol)
{
    double arc = 0;
    for (int i = start; i < end; ++i)
        arc += cq_priv_norm(
            cq_priv_minus(chain->knots[i + 1].point, chain->knots[i].point));
    if (arc < 36.0) {
        double tight = fmax(0.10, 0.018 * arc);
        if (tight < tol)
            return tight;
    }
    return tol;
}

/* Split an open corner-free sub-chain [a, b] top-down at maximum deviation
   using the back of chain->stack as an explicit work stack. */
static int split_subchain(CqChain *chain, int start, int end, double tol,
                          int out_count, int cap)
{
    assert(chain && chain->knots && chain->stack);
    assert(start >= 0 && start < end && end <= chain->length);
    tol = subchain_tol(chain, start, end, tol);
    CqInterval *stack = chain->stack;
    int top = cap;
    stack[--top] = (CqInterval){start, end, 0};
    int max_steps = 2 * (end - start);
    for (int step = 0; step < max_steps && top < cap; ++step) {
        CqInterval cur = stack[top++];
        int len = cur.last - cur.first;
        if (len <= 1) {
            stack[out_count++] = (CqInterval){cur.first, cur.last, 0};
            continue;
        }
        int worst = cur.first + len / 2;
        double err = evaluate_span(chain, cur.first, cur.last, &worst);
        int over_turn = !chain->profile->lines && len >= 4 &&
                        total_turn(chain, cur.first, cur.last) > 2.6;
        if (!over_turn && err <= tol) {
            stack[out_count++] = (CqInterval){cur.first, cur.last, err};
            continue;
        }
        int mid = split_point(cur.first, cur.last, worst);
        if (over_turn && err <= tol)
            mid = cur.first + len / 2;
        assert(out_count + (cap - top) + 2 <= cap);
        stack[--top] = (CqInterval){mid, cur.last, 0};
        stack[--top] = (CqInterval){cur.first, mid, 0};
    }
    assert(top == cap);
    return out_count;
}

static int try_merge_pair(CqChain *chain, CqInterval *a, CqInterval b,
                          double tol)
{
    if (chain->knots[b.first].corner)
        return 0;
    if (!chain->profile->lines && total_turn(chain, a->first, b.last) > 2.6)
        return 0;
    double mtol = subchain_tol(chain, a->first, b.last, tol);
    int dummy = 0;
    double combined = evaluate_span(chain, a->first, b.last, &dummy);
    if (combined > mtol)
        return 0;
    a->last = b.last;
    a->error = combined;
    return 1;
}

static int merge_adjacent(CqChain *chain, int count, double tol)
{
    CqInterval *ranges = chain->stack;
    int max_passes = count;
    for (int pass = 0; pass < max_passes && count > 1; ++pass) {
        int merged = 0;
        int kept = 1;
        for (int i = 1; i < count; ++i) {
            if (try_merge_pair(chain, &ranges[kept - 1], ranges[i], tol))
                merged = 1;
            else
                ranges[kept++] = ranges[i];
        }
        count = kept;
        if (!merged)
            break;
    }
    return count;
}

static void nudge_pair(CqChain *chain, CqInterval *a, CqInterval *b)
{
    int split = b->first;
    if (chain->knots[split].corner)
        return;
    double best = fmax(a->error, b->error);
    int best_s = split;
    double best_l = a->error;
    double best_r = b->error;
    for (int delta = -2; delta <= 2; ++delta) {
        if (!delta)
            continue;
        int s = split + delta;
        if (s - a->first < 2 || b->last - s < 2)
            continue;
        int dummy = 0;
        double le = evaluate_span(chain, a->first, s, &dummy);
        if (le >= best)
            continue;
        double re = evaluate_span(chain, s, b->last, &dummy);
        double worst = fmax(le, re);
        if (worst < best - 1e-6) {
            best = worst;
            best_s = s;
            best_l = le;
            best_r = re;
        }
    }
    if (best_s != split) {
        a->last = best_s;
        a->error = best_l;
        b->first = best_s;
        b->error = best_r;
    }
}

/* Post-split polish: merge redundant adjacent pairs within tolerance and nudge
   interior split knots to balance error. */
static int polish(CqChain *chain, int count, double tol)
{
    count = merge_adjacent(chain, count, tol);
    CqInterval *ranges = chain->stack;
    for (int pass = 0; pass < 2; ++pass) {
        for (int i = 1; i < count; ++i)
            nudge_pair(chain, &ranges[i - 1], &ranges[i]);
    }
    return count;
}

/* Refine smooth interior split tangents slightly to minimize max deviation on
   both incident curves while preserving exact G1 continuity. */
static void polish_tangents(CqChain *chain, int count)
{
    if (chain->profile->lines || count < 2)
        return;
    CqInterval *ranges = chain->stack;
    static const double rot[6][2] = {
        {0.99500416527802582, -0.099833416646828155},
        {0.99875026039496628, -0.049979169270678331},
        {0.99968751627570263, -0.024997395914712332},
        {0.99968751627570263, 0.024997395914712332},
        {0.99875026039496628, 0.049979169270678331},
        {0.99500416527802582, 0.099833416646828155}
    };
    for (int i = 1; i < count; ++i) {
        int mid = ranges[i].first;
        CqKnot *k = &chain->knots[mid];
        if (!k->smooth || k->corner || k->fixed)
            continue;
        CqInterval *a = &ranges[i - 1];
        CqInterval *b = &ranges[i];
        CqPoint orig = k->tangent;
        double best = fmax(a->error, b->error);
        CqPoint best_t = orig;
        double best_l = a->error;
        double best_r = b->error;
        for (size_t d = 0; d < sizeof(rot) / sizeof(*rot); ++d) {
            double c = rot[d][0];
            double s = rot[d][1];
            k->tangent = (CqPoint){orig.x * c - orig.y * s,
                                   orig.x * s + orig.y * c};
            int dummy = 0;
            double le = evaluate_span(chain, a->first, a->last, &dummy);
            if (le >= best)
                continue;
            double re = evaluate_span(chain, b->first, b->last, &dummy);
            double worst = fmax(le, re);
            if (worst < best - 1e-5) {
                best = worst;
                best_t = k->tangent;
                best_l = le;
                best_r = re;
            }
        }
        k->tangent = best_t;
        a->error = best_l;
        b->error = best_r;
    }
}

/* Divide a chain into curves using L-infinity Schneider splitting and exact G1
   tangents. Smooth closed loops split at antipodal points. */
int cq_priv_divide(CqChain *chain)
{
    const CqProfile *profile = chain->profile;
    int n = chain->length;
    assert(n > 0 && n < chain->capacity);
    assert(profile->fit_start > 0 && profile->fit_steps > 0);
    cq_priv_chain_tangents(chain);
    double tol = tolerance(profile);
    int out_count = 0;
    if (chain->closed) {
        int has_corner = 0;
        for (int i = 0; i < n; ++i)
            has_corner |= chain->knots[i].corner;
        if (!has_corner && n >= 4) {
            double loop_arc = 0;
            for (int i = 0; i < n; ++i)
                loop_arc += cq_priv_norm(cq_priv_minus(
                    chain->knots[i + 1].point, chain->knots[i].point));
            if (loop_arc < 48.0) {
                double small_tol = fmax(0.08, 0.006 * loop_arc);
                if (small_tol < tol)
                    tol = small_tol;
            }
            int a = loop_anchor(chain);
            int b = antipodal(chain, a);
            /* Make sure a -> b -> a + n wraps cleanly via chain rotation. */
            if (a != 0) {
                rotate_loop(chain, a);
                b = (b - a + n) % n;
            }
            if (b < 2)
                b = n / 2;
            if (n - b < 2)
                b = n / 2;
            out_count = split_subchain(chain, 0, b, tol, out_count,
                                       chain->capacity);
            out_count = split_subchain(chain, b, n, tol, out_count,
                                       chain->capacity);
            out_count = polish(chain, out_count, tol);
            polish_tangents(chain, out_count);
            return out_count;
        }
    }
    int start = 0;
    for (int i = 1; i < n; ++i) {
        if (chain->knots[i].corner) {
            out_count = split_subchain(chain, start, i, tol, out_count,
                                       chain->capacity);
            start = i;
        }
    }
    out_count = split_subchain(chain, start, n, tol, out_count,
                               chain->capacity);
    out_count = polish(chain, out_count, tol);
    polish_tangents(chain, out_count);
    return out_count;
}

int cq_priv_fit(CqChain *chain, CqCurve *output, int capacity)
{
    const CqProfile *profile = chain->profile;
    int n = chain->length;
    assert(n > 0 && n < chain->capacity);
    assert(profile->fit_start > 0 && profile->fit_steps > 0);
    if (capacity < n)
        return CQ_GEOMETRY;
    if (chain->exterior || profile->grid)
        return aligned(chain, output);
    if (chain->closed)
        rotate_loop(chain, loop_anchor(chain));
    int count = cq_priv_divide(chain);
    /* Two complementary straight chords would collapse a loop onto itself. */
    if (chain->closed && count == 2 &&
        (profile->keep_islands || profile->lines)) {
        int split = chain->stack[0].last;
        if (profile->lines || (split <= 3 && n - split <= 3)) {
            count = n;
            for (int i = 0; i < n; ++i)
                chain->stack[i] = (CqInterval){i, i + 1, 0};
        }
    }
    for (int i = 0; i < count; ++i) {
        CqInterval span = chain->stack[i];
        double cost = cq_priv_piece(chain, span.first, span.last, &output[i]);
        if (!(cost < DBL_MAX))
            return CQ_GEOMETRY;
    }
    return count;
}
