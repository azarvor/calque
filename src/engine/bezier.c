#include "geometry.h"

#include <assert.h>
#include <float.h>
#include <math.h>

typedef struct CqNormal {
    double left;
    double cross;
    double right;
    CqPoint u;
    CqPoint v;
} CqNormal;

static double parameters(CqChain *chain, int first, int last)
{
    const CqKnot *knots = chain->knots;
    double length = 0;
    chain->time[first] = 0;
    for (int i = first + 1; i <= last; ++i) {
        CqPoint v = cq_priv_minus(knots[i].point, knots[i - 1].point);
        length += cq_priv_norm(v);
        chain->time[i] = length;
    }
    if (length == 0)
        return 0;
    double scale = 1.0 / length;
    for (int i = first + 1; i < last; ++i)
        chain->time[i] *= scale;
    chain->time[last] = 1;
    return length;
}

static int endpoint_tangent(const CqChain *chain, int idx, int neighbor,
                            int end, CqPoint *out)
{
    const CqKnot *k = &chain->knots[idx];
    if (!k->smooth || k->corner)
        return 0;
    CqPoint t = cq_priv_unit(k->tangent);
    if (cq_priv_square(t) < 0.5)
        return 0;
    CqPoint step = end ? cq_priv_minus(k->point, chain->knots[neighbor].point) :
                         cq_priv_minus(chain->knots[neighbor].point, k->point);
    CqPoint dir = cq_priv_unit(step);
    if (cq_priv_square(dir) < 0.5)
        return 0;
    double dot = cq_priv_inner(t, dir);
    if (fabs(dot) < 0.70)
        return 0;
    *out = dot < 0 ? cq_priv_times(t, -1) : t;
    return 1;
}

static CqPoint walk_tangent(const CqChain *chain, int i, int step)
{
    int n = chain->length;
    const CqKnot *k = chain->knots;
    CqPoint prev = k[i].point;
    double dist = 0;
    int pos = i;
    for (int s = 0; s < 4; ++s) {
        int next = pos + step;
        if (!chain->closed && (next < 0 || next > n))
            break;
        if (next < 0)
            next += n;
        else if (next >= n && chain->closed)
            next -= n;
        CqPoint cur = k[next].point;
        dist += cq_priv_norm(cq_priv_minus(cur, prev));
        prev = cur;
        pos = next;
        if (k[pos].corner || k[pos].fixed || dist >= 3.0)
            break;
    }
    return prev;
}

/* Estimate smooth unit tangents on a standalone chain when not already
   populated from the shared mesh. */
void cq_priv_chain_tangents(CqChain *chain)
{
    int n = chain->length;
    CqKnot *k = chain->knots;
    for (int i = 0; i <= n; ++i) {
        if (k[i].smooth)
            return;
    }
    int start = chain->closed ? 0 : 1;
    for (int i = start; i < n; ++i) {
        if (k[i].corner || k[i].fixed)
            continue;
        int prev = i == 0 ? n - 1 : i - 1;
        int next = i + 1 == n && chain->closed ? 0 : i + 1;
        CqPoint u = cq_priv_unit(cq_priv_minus(k[i].point, k[prev].point));
        CqPoint v = cq_priv_unit(cq_priv_minus(k[next].point, k[i].point));
        if (cq_priv_square(u) < 0.5 || cq_priv_square(v) < 0.5)
            continue;
        if (cq_priv_inner(u, v) < 0.25)
            continue;
        CqPoint t = cq_priv_unit(cq_priv_plus(u, v));
        if (cq_priv_square(t) < 0.5)
            continue;
        if (!k[prev].corner && !k[next].corner && !k[prev].fixed &&
            !k[next].fixed) {
            CqPoint p2 = walk_tangent(chain, i, -1);
            CqPoint n2 = walk_tangent(chain, i, 1);
            CqPoint chord = cq_priv_unit(cq_priv_minus(n2, p2));
            if (cq_priv_inner(t, chord) > 0.90)
                t = cq_priv_unit(cq_priv_plus(cq_priv_times(t, 0.55),
                                              cq_priv_times(chord, 0.45)));
        }
        k[i].tangent = t;
        k[i].smooth = true;
    }
    if (chain->closed) {
        k[n].tangent = k[0].tangent;
        k[n].smooth = k[0].smooth;
    }
}

/* Solve a 3x3 symmetric positive-definite linear system in place. */
static int solve3(double a[3][3], const double b[3], double x[3])
{
    double m[3][4];
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j)
            m[i][j] = a[i][j];
        m[i][3] = b[i];
    }
    for (int i = 0; i < 3; ++i) {
        int piv = i;
        for (int r = i + 1; r < 3; ++r) {
            if (fabs(m[r][i]) > fabs(m[piv][i]))
                piv = r;
        }
        if (fabs(m[piv][i]) < 1e-14)
            return 0;
        if (piv != i) {
            for (int c = i; c < 4; ++c) {
                double tmp = m[i][c];
                m[i][c] = m[piv][c];
                m[piv][c] = tmp;
            }
        }
        double inv = 1.0 / m[i][i];
        for (int r = i + 1; r < 3; ++r) {
            double f = m[r][i] * inv;
            for (int c = i + 1; c < 4; ++c)
                m[r][c] -= f * m[i][c];
        }
    }
    for (int i = 2; i >= 0; --i) {
        double sum = m[i][3];
        for (int c = i + 1; c < 3; ++c)
            sum -= m[i][c] * x[c];
        x[i] = sum / m[i][i];
    }
    return 1;
}

static double clamp_handle(double v, double arc)
{
    double lo = fmax(1e-4, 0.03 * arc);
    double hi = 0.85 * arc;
    if (v < lo)
        return lo;
    if (v > hi)
        return hi;
    return v;
}

/* Schneider G1 cubic with fixed unit tangents at both endpoints:
   B = A + alpha * t0, C = D - beta * t1, alpha > 0, beta > 0. */
static void fit_g1_both(const CqChain *chain, int first, int last, CqPoint t0,
                        CqPoint t1, double arc, CqCurve *c)
{
    double reg = 1e-5;
    double alpha0 = arc / 3.0;
    double c00 = reg;
    double c01 = 0;
    double c11 = reg;
    double x0 = reg * alpha0;
    double x1 = reg * alpha0;
    CqPoint a = c->a;
    CqPoint d = c->d;
    for (int i = first + 1; i < last; ++i) {
        double t = chain->time[i];
        double s = 1 - t;
        double b0 = s * s * s;
        double b1 = 3 * s * s * t;
        double b2 = 3 * s * t * t;
        double b3 = t * t * t;
        CqPoint a1 = cq_priv_times(t0, b1);
        CqPoint a2 = cq_priv_times(t1, -b2);
        CqPoint base = cq_priv_plus(cq_priv_times(a, b0 + b1),
                                    cq_priv_times(d, b2 + b3));
        CqPoint r = cq_priv_minus(chain->knots[i].point, base);
        c00 += cq_priv_inner(a1, a1);
        c01 += cq_priv_inner(a1, a2);
        c11 += cq_priv_inner(a2, a2);
        x0 += cq_priv_inner(r, a1);
        x1 += cq_priv_inner(r, a2);
    }
    double det = c00 * c11 - c01 * c01;
    double alpha = alpha0;
    double beta = alpha0;
    if (det > 1e-14) {
        alpha = (x0 * c11 - x1 * c01) / det;
        beta = (c00 * x1 - c01 * x0) / det;
    }
    double lo = fmax(1e-4, 0.03 * arc);
    double hi = 0.85 * arc;
    if (alpha < lo || beta < lo || alpha > hi || beta > hi) {
        /* Coordinate-projected fallback keeping both handles strictly positive
           and preventing loops or cusps. */
        alpha = clamp_handle(alpha, arc);
        beta = clamp_handle((x1 - c01 * alpha) / c11, arc);
        alpha = clamp_handle((x0 - c01 * beta) / c00, arc);
    }
    c->b = cq_priv_plus(a, cq_priv_times(t0, alpha));
    c->c = cq_priv_minus(d, cq_priv_times(t1, beta));
}

/* Semi-G1 cubic: start tangent fixed (B = A + alpha * t0), end handle C free
   with chord-centered regularization around lerp(A, D, 2/3). */
static void fit_g1_start(const CqChain *chain, int first, int last, CqPoint t0,
                         double arc, CqCurve *c)
{
    CqPoint a = c->a;
    CqPoint d = c->d;
    CqPoint c_line = cq_priv_lerp(a, d, 2.0 / 3.0);
    double reg = 1e-5;
    double alpha0 = arc / 3.0;
    double mat[3][3] = {{reg, 0, 0}, {0, reg, 0}, {0, 0, reg}};
    double rhs[3] = {reg * alpha0, 0, 0};
    for (int i = first + 1; i < last; ++i) {
        double t = chain->time[i];
        double s = 1 - t;
        double b0 = s * s * s;
        double b1 = 3 * s * s * t;
        double b2 = 3 * s * t * t;
        double b3 = t * t * t;
        CqPoint base = cq_priv_plus(cq_priv_plus(cq_priv_times(a, b0 + b1),
                                                 cq_priv_times(c_line, b2)),
                                    cq_priv_times(d, b3));
        CqPoint r = cq_priv_minus(chain->knots[i].point, base);
        CqPoint a1 = cq_priv_times(t0, b1);
        mat[0][0] += cq_priv_inner(a1, a1);
        mat[0][1] += a1.x * b2;
        mat[0][2] += a1.y * b2;
        mat[1][1] += b2 * b2;
        mat[2][2] += b2 * b2;
        rhs[0] += cq_priv_inner(r, a1);
        rhs[1] += r.x * b2;
        rhs[2] += r.y * b2;
    }
    mat[1][0] = mat[0][1];
    mat[2][0] = mat[0][2];
    double sol[3] = {alpha0, 0, 0};
    if (!solve3(mat, rhs, sol))
        sol[0] = alpha0;
    double lo = fmax(1e-4, 0.03 * arc);
    double hi = 0.85 * arc;
    if (sol[0] < lo || sol[0] > hi) {
        sol[0] = clamp_handle(sol[0], arc);
        sol[1] = (rhs[1] - mat[1][0] * sol[0]) / mat[1][1];
        sol[2] = (rhs[2] - mat[2][0] * sol[0]) / mat[2][2];
    }
    c->b = cq_priv_plus(a, cq_priv_times(t0, sol[0]));
    c->c = cq_priv_plus(c_line, (CqPoint){sol[1], sol[2]});
}

/* Semi-G1 cubic: end tangent fixed (C = D - beta * t1), start handle B free
   with chord-centered regularization around lerp(A, D, 1/3). */
static void fit_g1_end(const CqChain *chain, int first, int last, CqPoint t1,
                       double arc, CqCurve *c)
{
    CqPoint a = c->a;
    CqPoint d = c->d;
    CqPoint b_line = cq_priv_lerp(a, d, 1.0 / 3.0);
    double reg = 1e-5;
    double beta0 = arc / 3.0;
    double mat[3][3] = {{reg, 0, 0}, {0, reg, 0}, {0, 0, reg}};
    double rhs[3] = {reg * beta0, 0, 0};
    for (int i = first + 1; i < last; ++i) {
        double t = chain->time[i];
        double s = 1 - t;
        double b0 = s * s * s;
        double b1 = 3 * s * s * t;
        double b2 = 3 * s * t * t;
        double b3 = t * t * t;
        CqPoint base = cq_priv_plus(cq_priv_plus(cq_priv_times(a, b0),
                                                 cq_priv_times(b_line, b1)),
                                    cq_priv_times(d, b2 + b3));
        CqPoint r = cq_priv_minus(chain->knots[i].point, base);
        CqPoint a2 = cq_priv_times(t1, -b2);
        mat[0][0] += cq_priv_inner(a2, a2);
        mat[0][1] += a2.x * b1;
        mat[0][2] += a2.y * b1;
        mat[1][1] += b1 * b1;
        mat[2][2] += b1 * b1;
        rhs[0] += cq_priv_inner(r, a2);
        rhs[1] += r.x * b1;
        rhs[2] += r.y * b1;
    }
    mat[1][0] = mat[0][1];
    mat[2][0] = mat[0][2];
    double sol[3] = {beta0, 0, 0};
    if (!solve3(mat, rhs, sol))
        sol[0] = beta0;
    double lo = fmax(1e-4, 0.03 * arc);
    double hi = 0.85 * arc;
    if (sol[0] < lo || sol[0] > hi) {
        sol[0] = clamp_handle(sol[0], arc);
        sol[1] = (rhs[1] - mat[1][0] * sol[0]) / mat[1][1];
        sol[2] = (rhs[2] - mat[2][0] * sol[0]) / mat[2][2];
    }
    c->b = cq_priv_plus(b_line, (CqPoint){sol[1], sol[2]});
    c->c = cq_priv_minus(d, cq_priv_times(t1, sol[0]));
}

/* Chord-centered quadratic elevated to degree three (translation & rotation
   invariant). Measures all interior points including inner == 1, 2, 3. */
static void quadratic(const CqChain *chain, int first, int last, CqCurve *c)
{
    double pivot = 0.00001;
    CqPoint sum = {0};
    for (int i = first + 1; i < last; ++i) {
        double t = chain->time[i];
        double s = 1 - t;
        double b = 2 * t * s;
        CqPoint linear = cq_priv_lerp(c->a, c->d, t);
        CqPoint y = cq_priv_minus(chain->knots[i].point, linear);
        pivot += b * b;
        sum = cq_priv_plus(sum, cq_priv_times(y, b));
    }
    CqPoint mid = cq_priv_lerp(c->a, c->d, 0.5);
    CqPoint control = cq_priv_plus(mid, cq_priv_times(sum, 1 / pivot));
    c->b = cq_priv_lerp(c->a, control, 2.0 / 3);
    c->c = cq_priv_lerp(c->d, control, 2.0 / 3);
}

/* Chord-centered unconstrained cubic fit: regularizes offsets around chord
   thirds lerp(A, D, 1/3) and lerp(A, D, 2/3) for exact translation and
   rotation invariance. */
static void cubic(const CqChain *chain, int first, int last, CqCurve *c)
{
    CqNormal g = {.left = 0.00001, .right = 0.00001};
    for (int i = first + 1; i < last; ++i) {
        double t = chain->time[i];
        double s = 1 - t;
        double b = 3 * s * s * t;
        double e = 3 * s * t * t;
        CqPoint linear = cq_priv_lerp(c->a, c->d, t);
        CqPoint y = cq_priv_minus(chain->knots[i].point, linear);
        g.left += b * b;
        g.cross += b * e;
        g.right += e * e;
        g.u = cq_priv_plus(g.u, cq_priv_times(y, b));
        g.v = cq_priv_plus(g.v, cq_priv_times(y, e));
    }
    assert(g.left > 0 && g.right > 0);
    double ratio = g.cross / g.left;
    double pivot = g.right - ratio * g.cross;
    assert(pivot > 0);
    CqPoint v = cq_priv_minus(g.v, cq_priv_times(g.u, ratio));
    CqPoint dc = cq_priv_times(v, 1 / pivot);
    CqPoint u = cq_priv_minus(g.u, cq_priv_times(dc, g.cross));
    CqPoint db = cq_priv_times(u, 1 / g.left);
    c->b = cq_priv_plus(cq_priv_lerp(c->a, c->d, 1.0 / 3), db);
    c->c = cq_priv_plus(cq_priv_lerp(c->a, c->d, 2.0 / 3), dc);
}

static void solve_curve(const CqChain *chain, int first, int last, int has_t0,
                        CqPoint t0, int has_t1, CqPoint t1, double arc,
                        CqCurve *c)
{
    int inner = last - first - 1;
    if (has_t0 && has_t1)
        fit_g1_both(chain, first, last, t0, t1, arc, c);
    else if (has_t0)
        fit_g1_start(chain, first, last, t0, arc, c);
    else if (has_t1)
        fit_g1_end(chain, first, last, t1, arc, c);
    else if (inner <= 3)
        quadratic(chain, first, last, c);
    else
        cubic(chain, first, last, c);
}

static void eval_derivs(const CqCurve *c, double t, CqPoint *q, CqPoint *q1,
                        CqPoint *q2)
{
    double s = 1 - t;
    CqPoint ab = cq_priv_minus(c->b, c->a);
    CqPoint bc = cq_priv_minus(c->c, c->b);
    CqPoint cd = cq_priv_minus(c->d, c->c);
    *q = cq_priv_evaluate(c, t);
    *q1 = cq_priv_plus(cq_priv_plus(cq_priv_times(ab, 3 * s * s),
                                    cq_priv_times(bc, 6 * s * t)),
                       cq_priv_times(cd, 3 * t * t));
    *q2 = cq_priv_plus(cq_priv_times(cq_priv_minus(bc, ab), 6 * s),
                       cq_priv_times(cq_priv_minus(cd, bc), 6 * t));
}

/* One Newton-Raphson reparameterization pass keeping parameters strictly
   ordered inside (0, 1). */
static int reparameterize(CqChain *chain, int first, int last, const CqCurve *c)
{
    int moved = 0;
    for (int i = first + 1; i < last; ++i) {
        double t = chain->time[i];
        CqPoint q, q1, q2;
        eval_derivs(c, t, &q, &q1, &q2);
        CqPoint diff = cq_priv_minus(q, chain->knots[i].point);
        double err0 = cq_priv_square(diff);
        if (err0 < 1e-16)
            continue;
        double num = cq_priv_inner(diff, q1);
        double den = cq_priv_inner(q1, q1) + cq_priv_inner(diff, q2);
        if (den <= 1e-12)
            continue;
        double step = num / den;
        double t_new = t - step;
        double lo = chain->time[i - 1] + 1e-5;
        double hi = chain->time[i + 1] - 1e-5;
        if (lo >= hi)
            continue;
        if (t_new < lo)
            t_new = lo;
        else if (t_new > hi)
            t_new = hi;
        if (fabs(t_new - t) < 1e-7)
            continue;
        CqPoint q_new = cq_priv_evaluate(c, t_new);
        if (cq_priv_square(cq_priv_minus(q_new, chain->knots[i].point)) <
            err0) {
            chain->time[i] = t_new;
            moved = 1;
        }
    }
    return moved;
}

static double measure_curve(const CqChain *chain, int first, int last,
                            const CqCurve *c, double *max_err, int *worst)
{
    double sum = 0;
    double peak = 0;
    int pick = first + (last - first) / 2;
    for (int i = first + 1; i < last; ++i) {
        CqPoint p = cq_priv_evaluate(c, chain->time[i]);
        double d2 = cq_priv_square(cq_priv_minus(p, chain->knots[i].point));
        sum += d2;
        if (d2 > peak) {
            peak = d2;
            pick = i;
        }
    }
    *max_err = sqrt(peak);
    if (worst)
        *worst = pick;
    return sum;
}

static int straight_enough(const CqChain *chain, int first, int last,
                           int has_t0, CqPoint t0, int has_t1, CqPoint t1,
                           double *line_max, double *line_sum, int *worst)
{
    CqPoint a = chain->knots[first].point;
    CqPoint d = chain->knots[last].point;
    CqPoint ab = cq_priv_minus(d, a);
    double len2 = cq_priv_square(ab);
    if (len2 < 1e-14)
        return 0;
    double len = sqrt(len2);
    if ((has_t0 || has_t1) && len < 4.0)
        return 0;
    CqPoint dir = cq_priv_times(ab, 1.0 / len);
    if ((has_t0 && cq_priv_inner(t0, dir) < 0.9995) ||
        (has_t1 && cq_priv_inner(t1, dir) < 0.9995))
        return 0;
    double tol = chain->profile->fit_end > 0 ?
                     fmin(0.035, 0.12 * sqrt(chain->profile->fit_end)) :
                     1e-6;
    if (len < 3.5 && tol > 0.005)
        tol = 0.005;
    double peak = 0;
    double sum = 0;
    int pick = first + (last - first) / 2;
    for (int i = first + 1; i < last; ++i) {
        CqPoint ap = cq_priv_minus(chain->knots[i].point, a);
        double u = cq_priv_inner(ap, ab) / len2;
        if (u < -0.05 || u > 1.05)
            return 0;
        double perp = fabs(ab.x * ap.y - ab.y * ap.x) / len;
        double d2 = perp * perp;
        sum += d2;
        if (perp > peak) {
            peak = perp;
            pick = i;
        }
    }
    if (peak > tol)
        return 0;
    *line_max = peak;
    *line_sum = sum;
    if (worst)
        *worst = pick;
    return 1;
}

/* Reject wild handle overshoots on open segments so the splitter divides
   high-curvature arcs instead of creating bulging curves. */
static int handles_sane(const CqCurve *c, double arc, int loop)
{
    if (loop)
        return 1;
    double h1 = cq_priv_norm(cq_priv_minus(c->b, c->a));
    double h2 = cq_priv_norm(cq_priv_minus(c->d, c->c));
    double limit = fmax(1.25 * arc, 1.0);
    return h1 <= limit && h2 <= limit;
}

static double fit_segment(CqChain *chain, int first, int last, CqCurve *curve,
                          double *out_max, int *worst)
{
    assert(first >= 0 && first < last && last <= chain->length);
    assert(chain->knots && chain->time && curve);
    CqPoint a = chain->knots[first].point;
    CqPoint d = chain->knots[last].point;
    *curve = (CqCurve){a, a, d, d, 1};
    int inner = last - first - 1;
    if (!inner) {
        *out_max = 0;
        if (worst)
            *worst = first;
        return 0;
    }
    int loop = chain->closed && last - first == chain->length;
    if (cq_priv_square(cq_priv_minus(d, a)) < 1e-14 &&
        (!loop || inner < 3 || chain->profile->lines)) {
        *out_max = DBL_MAX;
        return DBL_MAX;
    }
    double arc = parameters(chain, first, last);
    if (arc == 0) {
        *out_max = 0;
        if (worst)
            *worst = first + 1;
        return 0;
    }
    if (chain->profile->lines)
        return measure_curve(chain, first, last, curve, out_max, worst);
    CqPoint t0 = {0};
    CqPoint t1 = {0};
    int has_t0 = endpoint_tangent(chain, first, first + 1, 0, &t0);
    int has_t1 = endpoint_tangent(chain, last, last - 1, 1, &t1);
    double line_max = 0;
    double line_sum = 0;
    int line_worst = first + 1;
    if (!loop && straight_enough(chain, first, last, has_t0, t0, has_t1, t1,
                                 &line_max, &line_sum, &line_worst)) {
        *out_max = line_max;
        if (worst)
            *worst = line_worst;
        return line_sum;
    }
    curve->line = 0;
    solve_curve(chain, first, last, has_t0, t0, has_t1, t1, arc, curve);
    double best_max = 0;
    int best_worst = first + 1;
    double best_sum = measure_curve(chain, first, last, curve, &best_max,
                                    &best_worst);
    CqCurve best = *curve;
    if (inner >= 2) {
        for (int iter = 0; iter < 3; ++iter) {
            if (!reparameterize(chain, first, last, &best))
                break;
            CqCurve cand = best;
            solve_curve(chain, first, last, has_t0, t0, has_t1, t1, arc, &cand);
            double cand_max = 0;
            int cand_worst = first + 1;
            double cand_sum = measure_curve(chain, first, last, &cand,
                                            &cand_max, &cand_worst);
            if (cand_max < best_max ||
                (cand_max <= best_max + 1e-12 && cand_sum < best_sum)) {
                best = cand;
                best_max = cand_max;
                best_sum = cand_sum;
                best_worst = cand_worst;
            } else {
                break;
            }
        }
    }
    *curve = best;
    if (!handles_sane(curve, arc, loop)) {
        *out_max = DBL_MAX;
        if (worst)
            *worst = best_worst;
        return DBL_MAX;
    }
    *out_max = best_max;
    if (worst)
        *worst = best_worst;
    return best_sum;
}

double cq_priv_piece(CqChain *chain, int first, int last, CqCurve *curve)
{
    double max_err = 0;
    return fit_segment(chain, first, last, curve, &max_err, NULL);
}

double cq_priv_piece_max(CqChain *chain, int first, int last, CqCurve *curve,
                         int *worst)
{
    double max_err = 0;
    double sum = fit_segment(chain, first, last, curve, &max_err, worst);
    return sum < DBL_MAX ? max_err : DBL_MAX;
}
