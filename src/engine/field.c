#include "mesh.h"

#include <assert.h>
#include <float.h>
#include <stdint.h>
#include <stdlib.h>

static CqColor contrast(const CqMesh *mesh, const CqSeam *edge)
{
    int right = edge->strip.cells[1];
    int left = edge->strip.cells[4];
    assert(right >= 0 && right < mesh->active);
    assert(left >= 0 && left < mesh->active);
    CqColor a = cq_priv_color(mesh->cells[right].base);
    CqColor b = cq_priv_color(mesh->cells[left].base);
    return cq_priv_sub(a, b);
}

static void contribution(CqMesh *mesh, const CqSeam *edge)
{
    double areas[6] = {0};
    cq_priv_sweep(&mesh->knots[edge->a], &mesh->knots[edge->b], areas);
    CqColor difference = contrast(mesh, edge);
    for (int j = 0; j < 6; ++j) {
        int id = edge->strip.cells[j];
        if (id < 0 || areas[j] == 0)
            continue;
        CqColor delta = cq_priv_scale(difference, areas[j]);
        mesh->cells[id].error = cq_priv_add(mesh->cells[id].error, delta);
    }
}

static void derivative(CqMesh *mesh, const CqSeam *edge)
{
    double errors[6] = {0};
    CqColor difference = contrast(mesh, edge);
    for (int j = 0; j < 6; ++j) {
        int id = edge->strip.cells[j];
        if (id >= 0)
            errors[j] = cq_priv_dot(mesh->cells[id].error, difference);
    }
    cq_priv_flux(&mesh->knots[edge->a], &mesh->knots[edge->b], errors,
                 1.0 / 65025);
}

/* Combine area variations before squaring the error. A junction then couples
   every color in the affected pixel. Cells without boundaries contribute a
   precomputed error. */
static double mismatch(CqMesh *mesh, int gradient)
{
    assert(mesh->active > 0 && mesh->active <= mesh->capacity);
    assert(mesh->edges > 0 && mesh->edges <= CQ_EDGES);
    for (int i = 0; i < mesh->active; ++i) {
        CqResidual *cell = &mesh->cells[i];
        cell->error = cq_priv_sub(cq_priv_color(cell->base),
                                  cq_priv_color(cell->target));
    }
    for (int i = 0; i < mesh->edges; ++i)
        contribution(mesh, &mesh->seams[i]);
    double energy = mesh->constant;
    for (int i = 0; i < mesh->active; ++i) {
        CqColor v = mesh->cells[i].error;
        energy += cq_priv_dot(v, v);
    }
    if (gradient) {
        for (int i = 0; i < mesh->edges; ++i)
            derivative(mesh, &mesh->seams[i]);
    }
    return 0.5 * energy / 65025;
}

/* The sign belongs to a visit on a shape and the position to the shared vertex.
   A corner may interrupt smoothing on just one side. */
static int index_of(int id)
{
    return id > 0 ? id - 1 : -id - 1;
}

/* The area change of an island depends on all its sides. A side on the frame
   can span several pixels. */
static double island(CqMesh *mesh, const CqLoop *ring, double weight,
                     int gradient)
{
    const int *ids = mesh->ids + ring->start;
    int n = ring->count - ring->omitted;
    assert(n >= 4 && n <= 16);
    assert(ring->area > 0 && ring->area < 8);
    double twice = 0;
    for (int i = 0; i < n; ++i) {
        CqPoint p = mesh->knots[index_of(ids[i])].point;
        CqPoint q = mesh->knots[index_of(ids[i + 1 == n ? 0 : i + 1])].point;
        twice += p.x * q.y - p.y * q.x;
    }
    double excess = 0.5 * twice - ring->area;
    if (gradient) {
        double rate = excess * weight;
        for (int i = 0; i < n; ++i) {
            CqKnot *a = &mesh->knots[index_of(ids[i])];
            CqKnot *b = &mesh->knots[index_of(ids[i + 1 == n ? 0 : i + 1])];
            CqPoint p = {b->point.y, -b->point.x};
            CqPoint q = {-a->point.y, a->point.x};
            a->gradient = cq_priv_plus(a->gradient, cq_priv_times(p, rate));
            b->gradient = cq_priv_plus(b->gradient, cq_priv_times(q, rate));
        }
    }
    return weight * (excess * excess);
}

static int span(const CqKnot *a, const CqKnot *b)
{
    CqPoint v = cq_priv_minus(b->grid, a->grid);
    return (int)(fabs(v.x) + fabs(v.y));
}

/* The restoring weight of a crossed edge must remain 1.5 after multiplication
   by the global phase weight. */
static double curvature(CqMesh *mesh, const CqLoop *ring, const CqPhase *phase,
                        int gradient, double sum)
{
    const int *ids = mesh->ids + ring->start;
    int n = ring->count - ring->omitted;
    CqKnot *a = &mesh->knots[index_of(ids[n - 1])];
    CqKnot *b = &mesh->knots[index_of(ids[0])];
    /* The first length ends at the original contour start even if staircase
       reduction removed its first vertex. */
    int closure = span(a, b) - ring->omitted - ring->leading;
    assert(closure > 0);
    int previous = closure;
    double scale = 1.5 / phase->prior;
    for (int i = 0; i < n; ++i) {
        CqKnot *c = &mesh->knots[index_of(ids[i + 1 == n ? 0 : i + 1])];
        int next = i + 1 == n ? closure : span(b, c);
        if (b->pressure)
            sum += cq_priv_laplacian(a, b, c, scale, gradient, previous, next);
        if (ring->area < 8)
            sum += cq_priv_laplacian(a, b, c, 1, gradient, previous, next);
        else if (ids[i] > 0) {
            if (phase->elastic)
                sum += cq_priv_elastic(a, b, c, phase->length, gradient,
                                       previous, next);
            else
                sum += cq_priv_bend(a, b, c, phase->length, gradient, previous,
                                    next);
        }
        a = b;
        b = c;
        previous = next;
    }
    return sum;
}

static double displacement(CqMesh *mesh, int gradient, double sum, int pressure)
{
    for (int i = 0; i < mesh->count; ++i) {
        CqKnot *k = &mesh->knots[i];
        double weight = pressure ? 1.5 * k->pressure : 1;
        if (weight == 0)
            continue;
        CqPoint v = cq_priv_minus(k->point, k->grid);
        if (gradient)
            k->gradient = cq_priv_plus(k->gradient,
                                       cq_priv_times(v, 2 * weight));
        sum += weight * cq_priv_square(v);
    }
    return sum;
}

double cq_priv_mesh_energy(CqMesh *mesh, const CqPhase *phase, int gradient)
{
    assert(mesh && mesh->rings && mesh->knots);
    assert(phase->length >= 0 && phase->prior > 0);
    if (gradient) {
        for (int i = 0; i < mesh->count; ++i)
            mesh->knots[i].gradient = (CqPoint){0};
    }
    double energy = 0;
    for (int i = 0; i < mesh->ring_count; ++i)
        energy = curvature(mesh, &mesh->rings[i], phase, gradient, energy);
    energy *= phase->prior;
    if (gradient) {
        for (int i = 0; i < mesh->count; ++i) {
            CqKnot *k = &mesh->knots[i];
            k->gradient = cq_priv_times(k->gradient, phase->prior);
        }
    }
    for (int i = 0; i < mesh->ring_count; ++i) {
        const CqLoop *ring = &mesh->rings[i];
        if (ring->area < 8)
            energy += island(mesh, ring, 5 * phase->prior, gradient);
    }
    if (mesh->fragments.cuts) {
        double value = cq_priv_fragment_energy(&mesh->fragments, mesh,
                                               gradient);
        if (value >= DBL_MAX / 4)
            return value;
        energy += value;
    } else if (mesh->seams) {
        energy += mismatch(mesh, gradient);
    } else {
        energy = displacement(mesh, gradient, energy, 0);
    }
    energy = displacement(mesh, gradient, energy, 1);
    /* Only tangential motion is free on the frame. Corners cannot slide along
       either side. */
    if (gradient) {
        for (int i = 0; i < mesh->count; ++i) {
            CqKnot *k = &mesh->knots[i];
            if (k->fixed == CQ_FIX_POINT || k->fixed == CQ_FIX_X)
                k->gradient.x = 0;
            if (k->fixed == CQ_FIX_POINT || k->fixed == CQ_FIX_Y)
                k->gradient.y = 0;
        }
    }
    return energy;
}

static double angle_between(CqPoint a, CqPoint b, CqPoint c)
{
    CqPoint left = cq_priv_unit(cq_priv_minus(b, a));
    CqPoint right = cq_priv_unit(cq_priv_minus(c, b));
    if (cq_priv_square(left) == 0 || cq_priv_square(right) == 0)
        return 0;
    double cos_v = fmax(-1.0, fmin(1.0, cq_priv_inner(left, right)));
    return cq_priv_acos(cos_v);
}

static double turn_angle(const CqMesh *mesh, const int *ids, int n, int i)
{
    CqPoint p = mesh->knots[index_of(ids[(i + n - 1) % n])].point;
    CqPoint q = mesh->knots[index_of(ids[i])].point;
    CqPoint r = mesh->knots[index_of(ids[(i + 1) % n])].point;
    return angle_between(p, q, r);
}

static CqPoint walk_ring(const CqMesh *mesh, const int *ids, int n, int i,
                         int step, double target, int limit, int use_grid)
{
    int origin_id = index_of(ids[i]);
    CqPoint prev = use_grid ? mesh->knots[origin_id].grid :
                              mesh->knots[origin_id].point;
    double dist = 0;
    int pos = i;
    for (int s = 0; s < limit; ++s) {
        pos = (pos + step + n) % n;
        int id = index_of(ids[pos]);
        const CqKnot *k = &mesh->knots[id];
        CqPoint cur = use_grid ? k->grid : k->point;
        dist += cq_priv_norm(cq_priv_minus(cur, prev));
        prev = cur;
        if (k->fixed || k->degree != 2 || (!use_grid && ids[pos] < 0))
            break;
        if (s >= 1 && dist >= target)
            break;
    }
    return prev;
}

typedef struct CqJunctionVisit {
    int ring;
    int pos;
    double align;
} CqJunctionVisit;

typedef struct {
    CqJunctionVisit items[3];
    unsigned char count;
} CqJunctionSlot;

static void collect_junctions(const CqMesh *mesh, CqJunctionSlot *slots)
{
    for (int r = 0; r < mesh->ring_count; ++r) {
        const CqLoop *ring = &mesh->rings[r];
        const int *ids = mesh->ids + ring->start;
        int n = ring->count - ring->omitted;
        if (n < 4)
            continue;
        int limit = n / 2 < 4 ? n / 2 : 4;
        if (limit < 1)
            limit = 1;
        for (int j = 0; j < n; ++j) {
            int id = index_of(ids[j]);
            const CqKnot *k = &mesh->knots[id];
            if (k->degree != 3 || k->fixed || slots[id].count >= 3)
                continue;
            CqPoint a = walk_ring(mesh, ids, n, j, -1, 3.0, limit, 1);
            CqPoint b = k->grid;
            CqPoint c = walk_ring(mesh, ids, n, j, 1, 3.0, limit, 1);
            double align = cq_priv_inner(cq_priv_unit(cq_priv_minus(b, a)),
                                         cq_priv_unit(cq_priv_minus(c, b)));
            slots[id].items[slots[id].count++] = (CqJunctionVisit){r, j, align};
        }
    }
}

static void exempt_junction_stems(CqMesh *mesh, const CqJunctionSlot *slots)
{
    for (int id = 0; id < mesh->count; ++id) {
        if (slots[id].count != 3)
            continue;
        const CqJunctionVisit *v = slots[id].items;
        int best = 0;
        for (int m = 1; m < 3; ++m) {
            if (v[m].align > v[best].align)
                best = m;
        }
        double second = -2.0;
        for (int m = 0; m < 3; ++m) {
            if (m != best && v[m].align > second)
                second = v[m].align;
        }
        if (v[best].align <= 0.70 || second >= 0.35)
            continue;
        for (int m = 0; m < 3; ++m) {
            if (m == best)
                continue;
            const CqLoop *ring = &mesh->rings[v[m].ring];
            if (ring->area < 8)
                continue;
            int *ids = mesh->ids + ring->start;
            if (ids[v[m].pos] > 0)
                ids[v[m].pos] = -1 - id;
        }
    }
}

/* At degree-3 T-junctions, identify the straightest through-contour pair using
   multi-step grid chords and exempt the two ~90 degree stem visits from
   curvature smoothing so the stem does not pull a notch into the outer edge. */
int cq_priv_mark_junctions(CqMesh *mesh)
{
    assert(mesh && mesh->knots && mesh->ids && mesh->rings);
    assert(mesh->count > 0 && mesh->count <= 2 * CQ_EDGES);
    CqJunctionSlot *slots = cq_priv_array_alloc(mesh->count, sizeof(*slots));
    if (!slots)
        return CQ_MEMORY;
    collect_junctions(mesh, slots);
    exempt_junction_stems(mesh, slots);
    free(slots);
    return CQ_OK;
}

static void check_corner(CqMesh *mesh, int *ids, int n, int j, int limit,
                         double area, const double angles[5])
{
    if (ids[j] <= 0)
        return;
    CqPoint b = mesh->knots[index_of(ids[j])].point;
    CqPoint a2 = walk_ring(mesh, ids, n, j, -1, 0.0, 2, 0);
    CqPoint c2 = walk_ring(mesh, ids, n, j, 1, 0.0, 2, 0);
    CqPoint af = walk_ring(mesh, ids, n, j, -1, 2.5, limit, 0);
    CqPoint cf = walk_ring(mesh, ids, n, j, 1, 2.5, limit, 0);
    if (!cq_priv_corner_test(angles, angle_between(a2, b, c2),
                             angle_between(af, b, cf), area))
        return;
    int prev_neg = ids[(j + n - 1) % n] < 0;
    if (prev_neg && angles[2] <= angles[1])
        return;
    int id = index_of(ids[j]);
    mesh->knots[id].corner = true;
    ids[j] = -1 - id;
}

static void mark_ring_corners(CqMesh *mesh, const CqLoop *ring)
{
    int *ids = mesh->ids + ring->start;
    int n = ring->count - ring->omitted;
    if (n < 7)
        return;
    int limit = n / 4;
    if (limit > 5)
        limit = 5;
    if (limit < 2)
        limit = 2;
    double angles[5];
    for (int j = 0; j < 4; ++j)
        angles[j] = turn_angle(mesh, ids, n, (j + n - 2) % n);
    for (int j = 0; j < n; ++j) {
        angles[4] = turn_angle(mesh, ids, n, (j + 2) % n);
        check_corner(mesh, ids, n, j, limit, ring->area, angles);
        for (int k = 0; k < 4; ++k)
            angles[k] = angles[k + 1];
    }
}

void cq_priv_mark_corners(CqMesh *mesh)
{
    assert(mesh->count > 0 && mesh->count <= 2 * CQ_EDGES);
    assert(mesh->knots && mesh->ids && mesh->rings);
    for (int i = 0; i < mesh->ring_count; ++i)
        mark_ring_corners(mesh, &mesh->rings[i]);
}
