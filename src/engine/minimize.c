#include "mesh.h"

#include <assert.h>
#include <float.h>

static double potential(CqSearch *s, int gradient)
{
    if (s->mesh)
        return cq_priv_mesh_energy(s->mesh, s->phase, gradient);
    return cq_priv_potential(s->chain, s->phase, gradient);
}

static double squared_gradient(const CqSearch *search)
{
    double sum = 0;
    int n = search->count;
    for (int i = 0; i < n; ++i) {
        const CqKnot *k = &search->knots[i];
        if (k->fixed == CQ_FIX_POINT)
            continue;
        sum += k->gradient.x * k->gradient.x;
        sum += k->gradient.y * k->gradient.y;
    }
    return sum;
}

/* Measure the maximum displacement of 0.3 per coordinate. Fall back to the
   local slope if a conjugate direction points uphill. */
static double direction(CqSearch *search, double beta)
{
    int n = search->count;
    double slope = 0;
    double largest = 0;
    for (int i = 0; i < n; ++i) {
        CqKnot *k = &search->knots[i];
        if (k->fixed == CQ_FIX_POINT)
            continue;
        CqPoint old = search->restart ? k->steepest : k->direction;
        CqPoint v = cq_priv_minus(cq_priv_times(old, beta), k->gradient);
        if (search->mesh)
            k->steepest = cq_priv_times(k->gradient, -1);
        k->direction = v;
        k->trial = k->point;
        slope += k->gradient.x * v.x;
        slope += k->gradient.y * v.y;
        largest = fmax(largest, fmax(fabs(v.x), fabs(v.y)));
    }
    search->largest = largest;
    return slope;
}

static double constrain(double value, double original, double radius)
{
    return fmax(original - radius, fmin(original + radius, value));
}

static void move(CqSearch *search, double step, int relative)
{
    int n = search->count;
    const CqMesh *mesh = search->mesh;
    double radius = mesh && mesh->seams ? 0.99 : 0.49;
    for (int i = 0; i < n; ++i) {
        CqKnot *k = &search->knots[i];
        if (k->fixed == CQ_FIX_POINT)
            continue;
        CqPoint start = relative ? k->point : k->trial;
        CqPoint p = cq_priv_plus(start, cq_priv_times(k->direction, step));
        if (mesh) {
            /* The gradient has zero normal component at the frame. Tangential
               motion remains free during trials even near corners. */
            if (k->fixed == CQ_FIX_NONE) {
                p.x = fmax(0.01, fmin(mesh->width - 0.01, p.x));
                p.y = fmax(0.01, fmin(mesh->height - 0.01, p.y));
            }
            if (!mesh->seams || mesh->fragments.cuts) {
                k->point = p;
                continue;
            }
        }
        k->point.x = constrain(p.x, k->grid.x, radius);
        k->point.y = constrain(p.y, k->grid.y, radius);
    }
}

/* Fit the parabola through E(0), E(h) and E(2h). Limit its vertex relative to
   2h. Successive projections onto the frame can make two steps of h differ from
   one step of 2h. */
static double quadratic(CqSearch *search, double *measured)
{
    double h = search->step;
    if (h * search->largest > 0.3)
        h = 0.3 / search->largest;
    assert(h > 0);
    assert(search->phase->epsilon <= 0.01);
    double start = search->energy;
    move(search, h, 0);
    double mid = potential(search, 0);
    move(search, h, 1);
    double end = potential(search, 0);
    double best = fmin(start, fmin(mid, end));
    double step = best == start ? 0 : (best == mid ? h : 2 * h);
    double second = 0;
    if (mid < DBL_MAX / 4 && end < DBL_MAX / 4)
        second = ((end - 2 * mid) + start) / (2 * h * h);
    if (second > 0) {
        double slope = 2 * second * h + (end - start) / (2 * h);
        double offset = (-1 / (2 * second)) * slope;
        /* Operation order affects the next parabola when a trial backtracks by
           almost a full step. */
        if (offset * search->largest > 0.3)
            offset = 0.3 / search->largest;
        if (offset * search->largest < -0.3)
            offset = (-1 / search->largest) * 0.3;
        move(search, offset, 1);
        double value = offset != 0 ? potential(search, 1) : best;
        if (value < best) {
            step = 2 * h + offset;
            *measured = value;
        }
    }
    if (*measured < 0)
        move(search, step, 0);
    search->step = fmin(0.01, fmax(search->phase->epsilon, 0.1 * fabs(step)));
    return step;
}

/* Mode 5 uses two estimates before up to fifty extrapolated steps. An energy
   increase restarts measurement at the same point. */
static void advance(CqSearch *search, double *measured)
{
    const CqPhase *phase = search->phase;
    if (phase->search == 5 && search->cycle >= 2) {
        double limit = 0.3 / search->largest;
        double next = 0.8 * fmin(limit, fmax(-limit, search->estimate));
        /* Extrapolated steps often succeed on the first attempt. Saving the
           gradient avoids scanning the pixels again. */
        move(search, next, 0);
        double value = potential(search, 1);
        if (value <= search->energy) {
            *measured = value;
            search->cycle = (search->cycle + 1) % 52;
            return;
        }
        search->cycle = 0;
    }
    double step = quadratic(search, measured);
    if (phase->search == 5) {
        search->estimate = search->iteration ? 0.5 * (search->estimate + step) :
                                               step;
        ++search->cycle;
    }
}

void cq_priv_search_begin(CqSearch *s, CqMesh *mesh, CqChain *chain,
                          const CqPhase *phase)
{
    assert((mesh != NULL) != (chain != NULL));
    assert(phase->restart > 0 && phase->minimum <= phase->maximum);
    assert(phase->maximum <= 500 && phase->epsilon > 0);
    *s = (CqSearch){.step = 0.01, .mesh = mesh, .chain = chain, .phase = phase};
    s->knots = mesh ? mesh->knots : chain->knots;
    s->count = mesh ? mesh->count : chain->length + !chain->closed;
    s->energy = potential(s, 1);
    if (mesh && mesh->fragments.cuts)
        cq_priv_fragments_commit(&mesh->fragments);
    s->best = s->energy;
}

int cq_priv_descent_step(CqSearch *s)
{
    const CqPhase *phase = s->phase;
    int i = s->iteration;
    assert(i >= 0 && i < phase->maximum);
    assert(s->knots && s->count > 0);
    double square = squared_gradient(s);
    if (square < 1e-30)
        return 0;
    /* Fletcher-Reeves tests the restart counter at the end of the preceding
       step. The first step has index 0. */
    double beta = 0;
    if (i && (i - 1) % phase->restart)
        beta = square / s->magnitude;
    s->magnitude = square;
    if (direction(s, beta) >= 0)
        (void)direction(s, 0);
    double next = -1;
    advance(s, &next);
    if (next < 0)
        next = potential(s, 1);
    if (s->mesh && s->mesh->fragments.cuts)
        cq_priv_fragments_commit(&s->mesh->fragments);
    /* Changing weights resets the best cost to zero gain. The next step starts
       opposite to the previous gradient. */
    s->restart = s->mesh && s->mesh->seams &&
                 cq_priv_feedback(s->mesh, i % 10 == 9);
    if (s->restart) {
        next = potential(s, 1);
        if (s->mesh->fragments.cuts)
            cq_priv_fragments_commit(&s->mesh->fragments);
        s->best = next;
    }
    double gain = s->best - next;
    double relative = s->best > 0 ? gain / s->best : 0;
    if (relative < phase->relative || (gain >= 0 && gain < phase->absolute))
        ++s->stable;
    else
        s->stable = 0;
    s->energy = next;
    s->best = fmin(s->best, next);
    ++s->iteration;
    if (i > phase->minimum && s->stable > phase->patience)
        return 0;
    return s->iteration < phase->maximum;
}

void cq_priv_minimize(CqChain *chain, const CqPhase *phase)
{
    CqSearch search;
    cq_priv_search_begin(&search, NULL, chain, phase);
    for (int i = 0; i < phase->maximum; ++i) {
        if (!cq_priv_descent_step(&search))
            break;
    }
}
