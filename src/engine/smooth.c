#include "geometry.h"

#include <assert.h>

static int index_of(const CqChain *chain, int i)
{
    if (i < 0)
        return i + chain->length;
    if (i >= chain->length && chain->closed)
        return i - chain->length;
    return i;
}

/* Both edges depend on the center vertex. Apply each separately to preserve
   gradient accumulation order. */
static void apply(CqKnot *a, CqKnot *b, CqKnot *c, CqPoint left, CqPoint right)
{
    a->gradient = cq_priv_plus(a->gradient, left);
    b->gradient = cq_priv_minus(b->gradient, left);
    b->gradient = cq_priv_minus(b->gradient, right);
    c->gradient = cq_priv_plus(c->gradient, right);
}

double cq_priv_laplacian(CqKnot *a, CqKnot *b, CqKnot *c, double weight,
                         int gradient, int previous, int next)
{
    assert(previous > 0 && next > 0);
    assert(weight > 0);
    double l = 1.0 / previous;
    double r = 1.0 / next;
    CqPoint left = cq_priv_times(cq_priv_minus(a->point, b->point), l);
    CqPoint right = cq_priv_times(cq_priv_minus(c->point, b->point), r);
    CqPoint v = cq_priv_plus(left, right);
    if (gradient) {
        CqPoint force = cq_priv_times(v, 2);
        CqPoint p = cq_priv_times(cq_priv_times(force, l), weight);
        CqPoint q = cq_priv_times(cq_priv_times(force, r), weight);
        apply(a, b, c, p, q);
    }
    return weight * cq_priv_square(v);
}

double cq_priv_bend(CqKnot *a, CqKnot *b, CqKnot *c, double length,
                    int gradient, int previous, int next)
{
    assert(previous > 0 && next > 0);
    assert(length >= 0);
    CqPoint left = cq_priv_minus(b->point, a->point);
    CqPoint right = cq_priv_minus(c->point, b->point);
    double l = cq_priv_norm(left);
    double r = cq_priv_norm(right);
    if (l < 1e-14 || r < 1e-14)
        return 1e15;
    CqPoint u = cq_priv_times(left, 1 / l);
    CqPoint v = cq_priv_times(right, 1 / r);
    double cosine = cq_priv_inner(u, v);
    double turn = sqrt((2 - 2 * cosine) + 0.001);
    /* After simplification, compare lengths per original contour step. Each
       term has its own denominator. */
    double delta = r / next - l / previous;
    if (gradient) {
        CqPoint du = cq_priv_minus(v, cq_priv_times(u, cosine));
        CqPoint dv = cq_priv_minus(cq_priv_times(v, cosine), u);
        CqPoint dl = cq_priv_times(cq_priv_times(du, 1 / l), 1 / turn);
        CqPoint dr = cq_priv_times(cq_priv_times(dv, 1 / r), 1 / turn);
        double rate = 2 * length * delta;
        dl = cq_priv_plus(dl, cq_priv_times(cq_priv_times(u, rate),
                                            1.0 / previous));
        dr = cq_priv_plus(dr,
                          cq_priv_times(cq_priv_times(v, rate), 1.0 / next));
        apply(a, b, c, dl, dr);
    }
    return turn + length * delta * delta;
}

/* Strictly convex elastic bending energy proportional to theta^2 normalized by
   topological arc length. Unlike sqrt(2 - 2 cos theta), it spreads curvature
   evenly into circular arcs without shrinking closed loops. */
double cq_priv_elastic(CqKnot *a, CqKnot *b, CqKnot *c, double length,
                       int gradient, int previous, int next)
{
    assert(previous > 0 && next > 0);
    assert(length >= 0);
    CqPoint left = cq_priv_minus(b->point, a->point);
    CqPoint right = cq_priv_minus(c->point, b->point);
    double l = cq_priv_norm(left);
    double r = cq_priv_norm(right);
    if (l < 1e-14 || r < 1e-14)
        return 1e15;
    CqPoint u = cq_priv_times(left, 1 / l);
    CqPoint v = cq_priv_times(right, 1 / r);
    double cosine = cq_priv_inner(u, v);
    if (cosine > 1)
        cosine = 1;
    else if (cosine < -1)
        cosine = -1;
    double scale = 12.0 / (double)(previous + next);
    double bend;
    double coeff;
    double one_minus = 1.0 - cosine;
    if (one_minus < 1e-7) {
        bend = scale * 2.0 * one_minus * (1.0 + one_minus / 6.0);
        coeff = 2.0 * scale * (1.0 + one_minus / 3.0);
    } else if (cosine > -0.9999) {
        double theta = cq_priv_acos(cosine);
        double sine = sqrt(fmax(1e-16, 1.0 - cosine * cosine));
        bend = scale * theta * theta;
        coeff = 2.0 * scale * (theta / sine);
    } else {
        const double c0 = -0.9999;
        const double t0 = 3.127450477179923;
        const double s0 = 0.014141782065920828;
        const double slope = 2.0 * t0 / s0;
        bend = scale * (t0 * t0 + slope * (c0 - cosine));
        coeff = scale * slope;
    }
    double delta = r / next - l / previous;
    if (gradient) {
        CqPoint du = cq_priv_minus(v, cq_priv_times(u, cosine));
        CqPoint dv = cq_priv_minus(cq_priv_times(v, cosine), u);
        CqPoint dl = cq_priv_times(du, coeff / l);
        CqPoint dr = cq_priv_times(dv, coeff / r);
        double rate = 2 * length * delta;
        dl = cq_priv_plus(dl, cq_priv_times(cq_priv_times(u, rate),
                                            1.0 / previous));
        dr = cq_priv_plus(dr,
                          cq_priv_times(cq_priv_times(v, rate), 1.0 / next));
        apply(a, b, c, dl, dr);
    }
    return bend + length * delta * delta;
}

static double measurement(CqKnot *knot, double weight, int gradient)
{
    CqPoint offset = cq_priv_minus(knot->point, knot->target);
    if (gradient)
        knot->gradient = cq_priv_plus(knot->gradient,
                                      cq_priv_times(offset, 2 * weight));
    return weight * cq_priv_square(offset);
}

static double small_loop(CqChain *chain, int gradient)
{
    double area = 0;
    double energy = 0;
    CqKnot *knots = chain->knots;
    int n = chain->length;
    assert(n >= 4 && chain->closed);
    assert(chain->area > -8 && chain->area < 8);
    for (int i = 0; i < n; ++i) {
        CqKnot *a = &knots[index_of(chain, i - 1)];
        CqKnot *b = &knots[i];
        CqKnot *c = &knots[index_of(chain, i + 1)];
        area += b->point.x * c->point.y - b->point.y * c->point.x;
        energy += cq_priv_laplacian(a, b, c, 1, gradient, 1, 1);
    }
    double excess = area * 0.5 - chain->area;
    if (gradient) {
        for (int i = 0; i < n; ++i) {
            CqPoint a = knots[index_of(chain, i - 1)].point;
            CqPoint b = knots[index_of(chain, i + 1)].point;
            CqPoint normal = {b.y - a.y, a.x - b.x};
            CqPoint force = cq_priv_times(normal, 5 * excess);
            knots[i].gradient = cq_priv_plus(knots[i].gradient, force);
        }
    }
    return energy + 5 * excess * excess;
}

static double curvature(CqChain *chain, const CqPhase *phase, int gradient)
{
    CqKnot *knots = chain->knots;
    double energy = 0;
    if (chain->closed && fabs(chain->area) < 8 && chain->area != 0)
        return small_loop(chain, gradient);
    for (int i = !chain->closed; i < chain->length; ++i) {
        CqKnot *a = &knots[index_of(chain, i - 1)];
        CqKnot *b = &knots[i];
        CqKnot *c = &knots[index_of(chain, i + 1)];
        if (!b->corner) {
            if (phase->elastic)
                energy += cq_priv_elastic(a, b, c, phase->length, gradient,
                                          1 + b->skipped, 1 + c->skipped);
            else
                energy += cq_priv_bend(a, b, c, phase->length, gradient,
                                       1 + b->skipped, 1 + c->skipped);
        }
    }
    return energy;
}

double cq_priv_potential(CqChain *chain, const CqPhase *phase, int gradient)
{
    assert(chain->length > 0 && chain->length < chain->capacity);
    assert(phase->length >= 0 && phase->prior > 0);
    int n = chain->length + !chain->closed;
    CqKnot *knots = chain->knots;
    if (gradient) {
        for (int i = 0; i < n; ++i)
            knots[i].gradient = (CqPoint){0};
    }
    double energy = phase->prior * curvature(chain, phase, gradient);
    if (gradient) {
        for (int i = 0; i < n; ++i)
            knots[i].gradient = cq_priv_times(knots[i].gradient, phase->prior);
    }
    if (chain->coverage.count)
        return energy + cq_priv_mismatch(chain, gradient);
    for (int i = 0; i < n; ++i)
        energy += measurement(&knots[i], 1, gradient);
    return energy;
}

int cq_priv_puncture(const double *turn)
{
    double mid = turn[2];
    double sides = turn[0] + turn[4];
    double other = sides + turn[1] + turn[3];
    double three = sides + fmin(turn[1], turn[3]);
    if (mid < 0.611194) {
        if (mid < 0.282594 || other >= 0.322933)
            return 0;
        return other < 0.0286571 || mid >= 0.483023 || three < 0.00209524;
    }
    double low = fmin(turn[0], turn[4]);
    double high = fmax(turn[0], turn[4]);
    if (mid < fmax(high, fmax(turn[1], turn[3])))
        return mid >= 1.72002;
    if (fmin(low, fmin(turn[1], turn[3])) >= 0.097537)
        return 0;
    double far = turn[1] <= turn[3] ? turn[4] : turn[0];
    return mid >= 1.42496 || three < 0.122841 || other < 0.445642 ||
           far < 0.0046405;
}

/* Multi-scale corner classifier on turning angles in radians. Requires both a
   local angular peak above flank curvature and persistence across wider chords
   so 1-pixel JPEG ripples and small smooth circles are never punctured. */
int cq_priv_corner_test(const double *angles, double chord_2, double chord_far,
                        double area)
{
    double l2 = angles[0];
    double l1 = angles[1];
    double mid = angles[2];
    double r1 = angles[3];
    double r2 = angles[4];
    if (mid < 0.45 || chord_far < 0.48 || chord_2 < 0.40)
        return 0;
    if (chord_far < 0.62 * mid)
        return 0;
    if (mid < l1 || mid < r1)
        return 0;
    double flank_outer = l2 + r2;
    double flank_near = fmin(l1, r1);
    double flank_all = flank_outer + l1 + r1;
    /* Small closed shapes (tiny catchlights, nostrils, dots) have high natural
       curvature around their whole perimeter; require a crisp polygon corner
       with genuinely straight flanks. */
    if (area > 0 && area < 120.0)
        return mid >= 1.15 && chord_2 >= 1.05 && chord_far >= 1.10 &&
               flank_all < 0.35;
    if (mid >= 1.15 && chord_far >= 0.90 && fmin(l2, r2) < 0.35)
        return 1;
    if (mid >= 0.75 && chord_far >= 0.70 && flank_outer < 0.40 * mid &&
        flank_near < 0.40 * mid && flank_outer + flank_near < 0.55 * mid)
        return 1;
    return flank_all < 0.22;
}

static double corner_angle(CqPoint a, CqPoint b, CqPoint c)
{
    CqPoint left = cq_priv_unit(cq_priv_minus(b, a));
    CqPoint right = cq_priv_unit(cq_priv_minus(c, b));
    if (cq_priv_square(left) == 0 || cq_priv_square(right) == 0)
        return 0;
    double cos_v = fmax(-1.0, fmin(1.0, cq_priv_inner(left, right)));
    return cq_priv_acos(cos_v);
}

static CqPoint walk_chain(const CqChain *chain, int i, int step, double target,
                          int limit)
{
    int n = chain->length;
    const CqKnot *k = chain->knots;
    CqPoint origin = k[i].point;
    CqPoint prev = origin;
    double dist = 0;
    int pos = i;
    for (int s = 0; s < limit; ++s) {
        int next = pos + step;
        if (!chain->closed && (next < 0 || next > n))
            break;
        next = index_of(chain, next);
        CqPoint cur = k[next].point;
        dist += cq_priv_norm(cq_priv_minus(cur, prev));
        prev = cur;
        pos = next;
        if (k[pos].fixed || k[pos].corner)
            break;
        if (s >= 1 && dist >= target)
            break;
    }
    return prev;
}

static double turning(const CqChain *chain, int i)
{
    int n = chain->length;
    if (!chain->closed && (i <= 0 || i >= n))
        return 0;
    const CqKnot *k = chain->knots;
    CqPoint a = k[index_of(chain, i - 1)].point;
    CqPoint b = k[index_of(chain, i)].point;
    CqPoint c = k[index_of(chain, i + 1)].point;
    CqPoint left = cq_priv_unit(cq_priv_minus(b, a));
    CqPoint right = cq_priv_unit(cq_priv_minus(c, b));
    return fmax(0, 2 - 2 * cq_priv_inner(left, right));
}

static void corners(CqChain *chain)
{
    int n = chain->length;
    if (chain->closed && n < 7)
        return;
    int limit = n / 4;
    if (limit > 5)
        limit = 5;
    if (limit < 2)
        limit = 2;
    const CqKnot *k = chain->knots;
    for (int i = !chain->closed; i < n; ++i) {
        double angles[5];
        for (int j = 0; j < 5; ++j) {
            int p = i + j - 2;
            if (!chain->closed && (p <= 0 || p >= n)) {
                angles[j] = 0;
                continue;
            }
            int idx = index_of(chain, p);
            angles[j] = corner_angle(k[index_of(chain, idx - 1)].point,
                                     k[idx].point,
                                     k[index_of(chain, idx + 1)].point);
        }
        CqPoint b = k[i].point;
        CqPoint a2 = walk_chain(chain, i, -1, 0.0, 2);
        CqPoint c2 = walk_chain(chain, i, 1, 0.0, 2);
        CqPoint af = walk_chain(chain, i, -1, 2.5, limit);
        CqPoint cf = walk_chain(chain, i, 1, 2.5, limit);
        if (cq_priv_corner_test(angles, corner_angle(a2, b, c2),
                                corner_angle(af, b, cf),
                                chain->closed ? fabs(chain->area) : 0.0)) {
            if (i > !chain->closed && chain->knots[i - 1].corner &&
                angles[2] <= angles[1])
                continue;
            chain->knots[i].corner = 1;
        }
    }
}

static int orthogonal(const CqChain *chain)
{
    if (chain->coverage.count || !chain->profile->phase[1].enabled ||
        !chain->profile->phase[1].corners)
        return 0;
    int n = chain->length;
    if (n <= 8)
        return 1;
    if (!chain->closed)
        return 0;
    int turns = 0;
    for (int i = 0; i < n && turns <= 4; ++i)
        turns += turning(chain, i) > 0;
    return turns == 4;
}

void cq_priv_smooth(CqChain *chain)
{
    assert(chain->length > 0 && chain->length < chain->capacity);
    assert(chain->length >= 4 || !chain->closed);
    if (chain->exterior)
        return;
    if (orthogonal(chain)) {
        for (int i = !chain->closed; i < chain->length; ++i)
            chain->knots[i].corner = turning(chain, i) > 0;
        if (chain->closed)
            chain->knots[chain->length] = chain->knots[0];
        return;
    }
    for (int k = 0; k < CQ_PHASES; ++k) {
        const CqPhase *phase = &chain->profile->phase[k];
        if (!phase->enabled)
            continue;
        cq_priv_minimize(chain, phase);
        if (phase->corners)
            corners(chain);
    }
    if (chain->closed)
        chain->knots[chain->length] = chain->knots[0];
}
