#include "fragments.h"

#include <assert.h>
#include <float.h>
#include <math.h>

#include "mesh.h"

enum { CQ_MAX_FACES = 64 };

typedef struct CqFace {
    int first;
    int last;
    int ring;
    double area;
} CqFace;

typedef struct CqPixel {
    int x;
    int y;
    int count;
    CqFace faces[CQ_MAX_FACES];
    CqTint error;
} CqPixel;

typedef struct CqBridge {
    int start;
    int step;
    int count;
} CqBridge;

static CqPoint corner(const CqPixel *pixel, int i)
{
    int which = (i + 4) % 4;
    return (CqPoint){pixel->x + (which == 1 || which == 2),
                     pixel->y + (which == 2 || which == 3)};
}

/* Between visits, close the polygon along the pixel perimeter. Accumulated
   rotation determines the direction around corners. */
static CqBridge bridge(const CqCut *a, const CqCut *b, int n, int closing)
{
    if (!(a->event & CQ_ON_BOTH) || !(b->event & CQ_ON_BOTH))
        return (CqBridge){0};
    int i = a->event / CQ_CUT_CODES;
    int j = b->event / CQ_CUT_CODES;
    float s = a->position;
    float t = b->position;
    if ((i + 1 == n ? 0 : i + 1) == j && s == t)
        return (CqBridge){0};
    int aligned = (a->event & b->event & CQ_ON_BOTH) == CQ_ON_BOTH &&
                  (a->x == b->x || a->y == b->y);
    if (!closing && (i == j || aligned))
        return (CqBridge){0};
    double turn = (double)b->rotation - a->rotation;
    if (j < i)
        turn += 6.283185307179586;
    if (turn < 0) {
        int start = (int)ceilf(s) - 1;
        int stop = (int)floorf(t) - (s < t ? 4 : 0);
        return (CqBridge){start, -1, start - stop};
    }
    int start = (int)floorf(s) + 1;
    int stop = (int)ceilf(t) + (t < s ? 4 : 0);
    return (CqBridge){start, 1, stop - start};
}

static CqKnot *node(CqMesh *mesh, const CqLoop *ring, int offset)
{
    assert(offset >= 0 && offset < ring->count);
    int id = mesh->ids[ring->start + offset];
    int index = id > 0 ? id - 1 : -id - 1;
    assert(index >= 0 && index < mesh->count);
    return &mesh->knots[index];
}

static void add_pair(CqKnot *knot, CqPoint first, CqPoint last, double weight)
{
    CqPoint v = cq_priv_plus(knot->gradient, cq_priv_times(first, weight));
    knot->gradient = cq_priv_plus(v, cq_priv_times(last, weight));
}

/* A cut point stays on its grid line. If an endpoint already lies on that line,
   the outgoing edge determines the intersection derivative. */
static void distribute(CqMesh *mesh, const CqCut *cut, CqPoint in, CqPoint out,
                       double weight)
{
    const CqLoop *ring = &mesh->rings[cut->ring];
    int i = cut->event / CQ_CUT_CODES;
    if (cut->event & CQ_AT_END)
        i = i + 1 == ring->count ? 0 : i + 1;
    CqKnot *a = node(mesh, ring, i);
    if (!(cut->event & CQ_ON_BOTH)) {
        add_pair(a, in, out, weight);
        return;
    }
    CqKnot *b = node(mesh, ring, i + 1 == ring->count ? 0 : i + 1);
    CqPoint v = cq_priv_minus(a->point, b->point);
    int vertical = (!(cut->event & CQ_ON_Y) && v.x != 0) || v.y == 0;
    double divisor = vertical ? v.x : v.y;
    if (divisor == 0)
        return;
    double along = vertical ? cut->x - b->point.x : cut->y - b->point.y;
    double t = along / divisor;
    double slope = (vertical ? v.y : v.x) / divisor;
    CqPoint direction = vertical ? (CqPoint){-slope, 1} : (CqPoint){1, -slope};
    double before = vertical ? in.y : in.x;
    double after = vertical ? out.y : out.x;
    CqPoint da = cq_priv_times(direction, t);
    CqPoint db = cq_priv_times(direction, 1 - t);
    add_pair(a, cq_priv_times(da, before), cq_priv_times(da, after), weight);
    add_pair(b, cq_priv_times(db, before), cq_priv_times(db, after), weight);
}

static double determinant(CqPoint a, CqPoint b)
{
    return a.x * b.y - a.y * b.x;
}

/* Inserted corners contribute area without derivatives of their own. Only the
   first and last affect endpoint normals. */
static int polygon(const CqFragments *f, const CqMesh *mesh,
                   const CqPixel *pixel, CqFace *face, int tail)
{
    int count = 0;
    int n = mesh->rings[face->ring].count;
    double area = 0;
    assert(face->first >= 0 && tail < f->used);
    assert(face->first <= tail && n > 0);
    CqCut first = f->cuts[face->first];
    /* All cuts of one contour arrive together. Compute area on the first pass
       and return the last index for the next face. */
    for (int i = face->first; i <= tail; i = f->cuts[i].next) {
        CqCut *a = &f->cuts[i];
        int closing = i == tail || f->cuts[a->next].ring != face->ring;
        if (closing && i == face->first)
            return 0;
        const CqCut *b = closing ? &first : &f->cuts[a->next];
        CqPoint p = {a->x, a->y};
        CqPoint q = {b->x, b->y};
        CqBridge gap = bridge(a, b, n, closing);
        assert(gap.count <= 4);
        a->via.first = -1;
        if (gap.count > 0) {
            int last = gap.start + (gap.count - 1) * gap.step;
            a->via.first = (signed char)((gap.start + 4) % 4);
            a->via.last = (signed char)((last + 4) % 4);
        }
        for (int j = 0; j < gap.count; ++j) {
            CqPoint r = corner(pixel, gap.start + j * gap.step);
            area += determinant(p, r);
            p = r;
            ++count;
        }
        area += determinant(p, q);
        ++count;
        if (closing) {
            face->last = i;
            break;
        }
        assert(a->next > i && a->next <= tail);
    }
    /* A temporarily flat face retains a nonzero derivative. */
    face->area = 0.5 * area;
    return count >= 3;
}

static void normals(const CqFragments *f, CqMesh *mesh, const CqPixel *pixel,
                    const CqFace *face, double weight)
{
    assert(face->first >= 0 && face->last < f->used);
    assert(face->first < face->last && weight != 0);
    CqPoint in = {0};
    for (int i = face->first; i <= face->last; i = f->cuts[i].next) {
        const CqCut *a = &f->cuts[i];
        int closing = i == face->last;
        const CqCut *b = &f->cuts[closing ? face->first : a->next];
        CqPoint p = {a->x, a->y};
        CqPoint q = {b->x, b->y};
        if (a->via.first >= 0) {
            p = corner(pixel, a->via.last);
            q = corner(pixel, a->via.first);
        }
        distribute(mesh, a, in, (CqPoint){q.y, -q.x}, weight);
        in = (CqPoint){-p.y, p.x};
        if (closing)
            break;
        assert(a->next > i && a->next <= face->last);
    }
    /* Accumulate the last term of the first point after the other vertices to
       preserve rounding order. */
    distribute(mesh, &f->cuts[face->first], in, (CqPoint){0}, weight);
}

static int collect(const CqFragments *f, CqMesh *mesh, CqPixel *pixel, int tail)
{
    const CqCut *cuts = f->cuts;
    assert(tail >= 0 && tail < f->used);
    int first = cuts[tail].next;
    assert(first <= tail);
    for (int i = first; i <= tail;) {
        CqFace face = {i, i, cuts[i].ring, 0};
        int valid = polygon(f, mesh, pixel, &face, tail);
        if (valid && pixel->count == CQ_MAX_FACES)
            return CQ_LIMIT;
        if (valid)
            pixel->faces[pixel->count++] = face;
        if (face.last == tail)
            break;
        assert(cuts[face.last].next > i && cuts[face.last].next <= tail);
        i = cuts[face.last].next;
    }
    return CQ_OK;
}

static CqTint mix(CqTint base, CqTint ink, double portion)
{
    for (int i = 0; i < 4; ++i)
        base.channel[i] += ink.channel[i] * (float)portion;
    return base;
}

static int face_index(const CqPixel *pixel, int ring)
{
    for (int i = 0; i < pixel->count; ++i) {
        if (pixel->faces[i].ring == ring)
            return i;
    }
    return -1;
}

/* An inner ring subtracts its area from the surrounding color. That color can
   cover the entire pixel without leaving a point inside it. */
static int cover(const CqFragments *f, const CqMesh *mesh, CqPixel *pixel)
{
    double total = 0;
    for (int i = 0; i < pixel->count; ++i) {
        const CqFace *face = &pixel->faces[i];
        if (face->area < 0 && mesh->rings[face->ring].count > 4)
            return -2;
        CqTint ink = f->paint[face->ring].color;
        pixel->error = mix(pixel->error, ink, face->area);
        total += face->area;
    }
    if (fabs(total - 1) <= 0.001)
        return -1;
    int outer = -1;
    for (int i = 0; i < pixel->count; ++i) {
        int parent = mesh->rings[pixel->faces[i].ring].component;
        if (parent >= 0 && face_index(pixel, parent) < 0) {
            outer = parent;
            pixel->error = mix(pixel->error, f->paint[outer].color, 1);
            total += 1;
            break;
        }
    }
    double background = 1;
    for (int i = 0; i < pixel->count; ++i) {
        const CqFace *face = &pixel->faces[i];
        int parent = mesh->rings[face->ring].component;
        if (parent < 0) {
            parent = outer;
        } else if (parent == outer) {
            background -= face->area;
        } else {
            int j = face_index(pixel, parent);
            if (j < 0)
                continue;
            pixel->faces[j].area -= face->area;
        }
        if (parent < 0)
            continue;
        CqTint ink = f->paint[parent].color;
        pixel->error = mix(pixel->error, ink, -face->area);
        total -= face->area;
    }
    /* A sum of one can hide negative background area, particularly when a small
       island folds back on itself. */
    int invalid = background < 0 || fabs(total - 1) > 0.001;
    for (int i = 0; i < pixel->count; ++i)
        invalid |= pixel->faces[i].area < 0;
    if (invalid && outer >= 0)
        f->paint[outer].suspect = 1;
    return invalid ? -2 : outer;
}

static double product(CqTint a, CqTint b)
{
    double value = 0;
    for (int i = 0; i < 4; ++i)
        value += (double)a.channel[i] * b.channel[i];
    return value;
}

static void gradient(const CqFragments *f, CqMesh *mesh, const CqPixel *pixel,
                     int outer)
{
    for (int i = 0; i < pixel->count; ++i) {
        const CqFace *face = &pixel->faces[i];
        int parent = mesh->rings[face->ring].component;
        CqTint t = f->paint[face->ring].color;
        if (outer >= 0 && parent >= 0)
            t = mix(t, f->paint[parent].color, -1);
        double factor = 0.5 * product(t, pixel->error);
        if (factor != 0)
            normals(f, mesh, pixel, face, factor);
    }
}

static double residual(const CqFragments *f, CqMesh *mesh, const CqSite *site,
                       int derive, int *valid)
{
    CqPixel p;
    p.x = site->x;
    p.y = site->y;
    p.count = 0;
    p.error = (CqTint){0};
    *valid = 1;
    int status = collect(f, mesh, &p, site->tail);
    if (status < 0)
        return DBL_MAX / 4;
    if (!p.count)
        return site->saved;
    int outer = cover(f, mesh, &p);
    if (outer == -2) {
        for (int i = 0; i < p.count; ++i)
            f->paint[p.faces[i].ring].suspect = 1;
        *valid = 0;
        return site->saved + 4.0;
    }
    p.error = mix(p.error, site->target, -1);
    if (derive)
        gradient(f, mesh, &p, outer);
    return product(p.error, p.error);
}

void cq_priv_fragments_commit(CqFragments *f)
{
    for (int i = 0; i < f->count; ++i)
        f->sites[i].saved = f->sites[i].loss;
}

double cq_priv_fragment_energy(CqFragments *f, CqMesh *mesh, int derive)
{
    assert(f->image && f->drawing && mesh->knots);
    assert(f->capacity > 0 && mesh->ring_count > 0);
    if (cq_priv_split(f, mesh) < 0)
        return DBL_MAX / 4;
    double sum = 0;
    for (int i = 0; i < f->count; ++i) {
        CqSite *site = &f->sites[i];
        /* Evaluate against the committed pixel loss so speculative line-search
           trials never corrupt vacated pixels. */
        double loss = site->saved;
        int valid = 1;
        if (site->tail >= 0) {
            loss = residual(f, mesh, site, derive, &valid);
            if (loss >= DBL_MAX / 4)
                return loss;
        }
        site->loss = valid ? loss : site->saved;
        for (int j = site->begin; j < site->end; ++j)
            sum += f->fixed[j];
        sum += loss;
    }
    return 0.5 * sum;
}
