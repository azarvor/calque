#ifndef CQ_GEOMETRY_H
#define CQ_GEOMETRY_H

#include <math.h>
#include <stdbool.h>

#include "core.h"

enum { CQ_FIX_NONE, CQ_FIX_POINT, CQ_FIX_X, CQ_FIX_Y };

/* These links replace solver directions once the mesh stops moving. A junction
   receives at most four grid half-edges. */
typedef struct CqIncoming {
    int from;
    int ref;
} CqIncoming;

typedef struct CqBinding {
    int ref;
    union {
        CqIncoming lines[4];
        struct {
            int from;
            int to;
        };
    };
    int owner;
    int run;
} CqBinding;

/**
 * A grid vertex and its fitted subpixel position. Optimization uses the
 * gradient, direction and trial fields before routing replaces them with
 * bindings. A removed knot no longer contributes a segment.
 */
typedef struct CqKnot {
    CqPoint grid;
    union {
        CqPoint target;
        CqPoint steepest;
    };
    CqPoint point;
    CqPoint tangent;
    union {
        struct {
            CqPoint gradient;
            CqPoint direction;
            CqPoint trial;
        };
        CqBinding binding;
    };
    unsigned char fixed;
    bool corner;
    bool smooth;
    bool removed;
    unsigned char skipped;
    unsigned char degree;
    bool blocked;
    bool visited;
    unsigned char pressure;
} CqKnot;

/** One candidate segment on the explicit curve-fitting stack. */
typedef struct CqInterval {
    int first;
    int last;
    double error;
} CqInterval;

typedef struct CqCell {
    int index;
    double target;
    double error;
} CqCell;

typedef struct CqStrip {
    int cells[6];
} CqStrip;

typedef struct CqCoverage {
    int *map;
    CqCell *cells;
    CqStrip *strips;
    int capacity;
    int count;
    double contrast;
} CqCoverage;

/**
 * Reusable workspace for a contour. Knots include both endpoints,
 * so a chain of length n needs capacity for n + 1 knots. The stack
 * bounds subdivision without recursive calls.
 */
typedef struct CqChain {
    const CqProfile *profile;
    CqKnot *knots;
    CqInterval *stack;
    double *time;
    int capacity;
    int length;
    int closed;
    int exterior;
    double area;
    unsigned seed;
    CqCoverage coverage;
} CqChain;

static inline CqPoint cq_priv_plus(CqPoint a, CqPoint b)
{
    return (CqPoint){a.x + b.x, a.y + b.y};
}

static inline CqPoint cq_priv_minus(CqPoint a, CqPoint b)
{
    return (CqPoint){a.x - b.x, a.y - b.y};
}

static inline CqPoint cq_priv_times(CqPoint p, double scale)
{
    return (CqPoint){p.x * scale, p.y * scale};
}

static inline double cq_priv_inner(CqPoint a, CqPoint b)
{
    return a.x * b.x + a.y * b.y;
}

static inline double cq_priv_square(CqPoint p)
{
    return cq_priv_inner(p, p);
}

static inline double cq_priv_norm(CqPoint p)
{
    return sqrt(cq_priv_square(p));
}

static inline CqPoint cq_priv_unit(CqPoint p)
{
    double length = cq_priv_norm(p);
    if (length < 1e-12)
        return (CqPoint){0};
    return cq_priv_times(p, 1 / length);
}

static inline CqPoint cq_priv_lerp(CqPoint a, CqPoint b, double t)
{
    return cq_priv_plus(cq_priv_times(a, 1 - t), cq_priv_times(b, t));
}

static inline double cq_priv_asin_half(double x)
{
    static const double coeffs[14] = {
        0.55357142857142849, -0.84151785714285698,
        0.58580671037946419, -0.22166708944456417,
        0.066081563041885172, 9.424980309721831e-05,
        0.012649163267707281, 0.013878961226330234,
        0.017357701734868249, 0.022371913520227233,
        0.030381956106153282, 0.044642856721486636,
        0.075000000008157097, 0.1666666666666132
    };
    double z = x * x;
    double acc = coeffs[0];
    for (int i = 1; i < 14; ++i)
        acc = acc * z + coeffs[i];
    return x + x * z * acc;
}

/* Deterministic IEEE-754 acos (error < 5e-16) using only +, -, *, sqrt so
   native and WebAssembly builds produce identical trajectories. */
static inline double cq_priv_acos(double x)
{
    const double pi = 3.14159265358979323846;
    const double half_pi = 1.57079632679489661923;
    if (x >= 1.0)
        return 0.0;
    if (x <= -1.0)
        return pi;
    if (x > 0.5)
        return 2.0 * cq_priv_asin_half(sqrt(0.5 * (1.0 - x)));
    if (x < -0.5)
        return pi - 2.0 * cq_priv_asin_half(sqrt(0.5 * (1.0 + x)));
    return half_pi - cq_priv_asin_half(x);
}

static inline void cq_priv_reverse(CqKnot *knots, int count)
{
    for (int i = 0; i < count / 2; ++i) {
        CqKnot k = knots[i];
        knots[i] = knots[count - 1 - i];
        knots[count - 1 - i] = k;
    }
}

void cq_priv_strip(CqStrip *strip, const CqDrawing *d, CqPoint p, CqPoint q);
void cq_priv_sweep(CqKnot *a, CqKnot *b, double *areas);
void cq_priv_flux(CqKnot *a, CqKnot *b, const double *errors, double weight);
double cq_priv_bend(CqKnot *a, CqKnot *b, CqKnot *c, double length,
                    int gradient, int previous, int next);
double cq_priv_elastic(CqKnot *a, CqKnot *b, CqKnot *c, double length,
                       int gradient, int previous, int next);
double cq_priv_laplacian(CqKnot *a, CqKnot *b, CqKnot *c, double weight,
                         int gradient, int previous, int next);
int cq_priv_coverage_init(CqChain *chain, int pixels);
void cq_priv_coverage_uninit(CqChain *chain);
void cq_priv_coverage_start(CqChain *chain, const CqDrawing *d,
                            const CqImage *image, int right, int left);
double cq_priv_mismatch(CqChain *chain, int gradient);
int cq_priv_puncture(const double *turn);
int cq_priv_corner_test(const double *angles, double chord_2, double chord_far,
                        double area);
double cq_priv_potential(CqChain *chain, const CqPhase *phase, int gradient);
void cq_priv_minimize(CqChain *chain, const CqPhase *phase);
void cq_priv_mark_steps(CqChain *chain, int perimeter);
void cq_priv_compact_steps(CqChain *chain);
void cq_priv_smooth(CqChain *chain);
double cq_priv_piece(CqChain *chain, int first, int last, CqCurve *curve);
double cq_priv_piece_max(CqChain *chain, int first, int last, CqCurve *curve,
                         int *worst);
void cq_priv_chain_tangents(CqChain *chain);
int cq_priv_divide(CqChain *chain);
int cq_priv_fit(CqChain *chain, CqCurve *output, int capacity);

#endif
