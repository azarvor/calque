#include "mesh.h"

#include <assert.h>

typedef struct CqVisit {
    int start;
    int end;
    int entry;
    int ring;
    int balance;
    int hit;
} CqVisit;

static int vertex(const CqMesh *mesh, int entry)
{
    int id = mesh->ids[entry];
    return id > 0 ? id - 1 : -id - 1;
}

static int following(const CqLoop *loop, int entry)
{
    ++entry;
    return entry == loop->start + loop->count ? loop->start : entry;
}

static double product(CqPoint a, CqPoint b)
{
    return a.x * b.y - a.y * b.x;
}

/* The interior bisector may vanish on a straight edge. Its normal gives the
   same direction with better conditioning. */
static CqPoint bisector(CqPoint left, CqPoint right)
{
    CqPoint a = cq_priv_unit(left);
    CqPoint b = cq_priv_unit(right);
    CqPoint sum = cq_priv_plus(a, b);
    CqPoint normal = {a.y - b.y, b.x - a.x};
    if (cq_priv_square(normal) >= cq_priv_square(sum))
        return cq_priv_unit(normal);
    return cq_priv_unit(product(a, b) > 0 ? cq_priv_times(sum, -1) : sum);
}

/* Count crossings in half units. Two segments that touch a ray at a vertex
   contribute half their sign each. */
static int ray(CqPoint p, CqPoint direction, CqPoint a, CqPoint b)
{
    CqPoint side = cq_priv_minus(b, a);
    double det = product(direction, side);
    if (det == 0)
        return 0;
    int sign = det > 0 ? 1 : -1;
    CqPoint v = cq_priv_minus(p, a);
    double along = product(direction, v);
    if (fabs(along) < 0.0001 ||
        fabs(product(direction, cq_priv_minus(b, p))) < 0.0001)
        return sign;
    if (sign * product(side, v) < 0 || sign * along <= 0 ||
        sign * along >= fabs(det))
        return 0;
    return sign * 2;
}

static int winding(const CqMesh *mesh, const CqLoop *loop, int entry)
{
    int first = loop->start;
    int prev = (entry == first ? first + loop->count : entry) - 1;
    const CqKnot *knots = mesh->knots;
    int j = following(loop, entry);
    CqPoint before = knots[vertex(mesh, prev)].point;
    CqPoint p = knots[vertex(mesh, entry)].point;
    CqPoint a = knots[vertex(mesh, j)].point;
    CqPoint direction = bisector(cq_priv_minus(before, p), cq_priv_minus(a, p));
    int sum = 0;
    assert(loop->count >= 4 && loop->count <= mesh->used);
    assert(entry >= first && entry < first + loop->count);
    for (int i = 2; i < loop->count; ++i) {
        j = following(loop, j);
        CqPoint b = knots[vertex(mesh, j)].point;
        sum += ray(p, direction, a, b);
        a = b;
    }
    return sum % 2 ? 2 : 2 - sum;
}

static int touches(CqPoint p, CqPoint a, CqPoint b, CqPoint unit, double length)
{
    CqPoint v = cq_priv_minus(p, a);
    if (fabs(product(unit, v)) >= 0.0001)
        return 0;
    double along = cq_priv_inner(unit, v);
    return (along >= 0 && along <= length) || cq_priv_square(v) < 1e-8 ||
           cq_priv_square(cq_priv_minus(p, b)) < 1e-8;
}

static int separated(double a, double b, double c, double d)
{
    return (a > b ? a : b) + 0.0001 < (c < d ? c : d) ||
           (a < b ? a : b) - 0.0001 > (c > d ? c : d);
}

static int intersection(CqPoint a, CqPoint b, CqPoint c, CqPoint d)
{
    if (separated(a.x, b.x, c.x, d.x) || separated(a.y, b.y, c.y, d.y))
        return 0;
    CqPoint u = cq_priv_minus(b, a);
    CqPoint v = cq_priv_minus(d, c);
    double det = product(u, v);
    if (det == 0)
        return 0;
    int sign = det > 0 ? 1 : -1;
    double length = cq_priv_norm(v);
    if (length == 0)
        return 0;
    CqPoint unit = cq_priv_times(v, 1 / length);
    if (touches(a, c, d, unit, length) || touches(b, c, d, unit, length))
        return sign;
    length = cq_priv_norm(u);
    if (length == 0)
        return 0;
    unit = cq_priv_times(u, 1 / length);
    if (touches(c, a, b, unit, length) || touches(d, a, b, unit, length))
        return sign;
    CqPoint offset = cq_priv_minus(a, c);
    double t = sign * product(v, offset);
    double s = sign * product(u, offset);
    if (t <= 0 || t >= fabs(det) || s <= 0 || s >= fabs(det))
        return 0;
    return 2 * sign;
}

/* At a vertex visited twice, chords of the unit circle cross exactly when the
   two visits interleave. */
static int chord(const CqMesh *mesh, const CqVisit *visit, int entry, int other)
{
    const CqLoop *loop = &mesh->rings[visit->ring];
    const CqKnot *knots = mesh->knots;
    int first = following(loop, following(loop, visit->entry));
    int second = following(loop, following(loop, entry));
    CqPoint p = knots[visit->end].point;
    CqPoint a = cq_priv_minus(knots[visit->start].point, p);
    CqPoint b = cq_priv_minus(knots[vertex(mesh, first)].point, p);
    CqPoint c = cq_priv_minus(knots[other].point, p);
    CqPoint d = cq_priv_minus(knots[vertex(mesh, second)].point, p);
    return intersection(cq_priv_unit(a), cq_priv_unit(b), cq_priv_unit(c),
                        cq_priv_unit(d));
}

static void compare(const CqMesh *mesh, CqVisit *visit, int entry, int other)
{
    int ring = mesh->incidents[entry].ring;
    int last = vertex(mesh, following(&mesh->rings[ring], entry));
    int own = visit->ring == ring;
    int value;
    if (visit->end == last && own) {
        value = chord(mesh, visit, entry, other);
    } else {
        if (visit->start == last || visit->end == other || visit->end == last)
            return;
        const CqKnot *knots = mesh->knots;
        value = intersection(knots[visit->start].point, knots[visit->end].point,
                             knots[other].point, knots[last].point);
    }
    if (own)
        visit->balance += value;
    if (value)
        visit->hit = 1;
}

static void nearby(const CqMesh *mesh, CqVisit *visit)
{
    int entries[CQ_NEAREST];
    int count = cq_priv_contact_list(mesh, visit->start, entries);
    for (int i = 0; i < count; ++i)
        compare(mesh, visit, entries[i], vertex(mesh, entries[i]));
}

static int inspect(CqMesh *mesh, int ring)
{
    const CqLoop *loop = &mesh->rings[ring];
    int balance = winding(mesh, loop, loop->start);
    int changed = 0;
    int run = 0;
    int repeated = 0;
    for (int i = 0; i < loop->count; ++i) {
        int entry = loop->start + i;
        int a = vertex(mesh, entry);
        int b = vertex(mesh, following(loop, entry));
        CqVisit visit = {a, b, entry, ring, 0, 0};
        nearby(mesh, &visit);
        balance += visit.balance;
        if (visit.hit) {
            mesh->knots[a].pressure = 3;
        } else if (!balance) {
            run = 0;
            repeated = 0;
            continue;
        } else if (!repeated && run == 20) {
            /* Use one additional ray per run of imbalances. */
            balance = winding(mesh, loop, entry);
            repeated = 1;
        } else {
            ++run;
        }
        mesh->knots[b].pressure = 3;
        changed = 1;
    }
    return changed;
}

int cq_priv_feedback(CqMesh *mesh, int complete)
{
    if (!mesh->incidents)
        return complete && cq_priv_reweight(mesh);
    assert(mesh->fragments.paint && mesh->ring_count > 0);
    assert(mesh->count > 0 && mesh->count <= mesh->used);
    int changed = 0;
    if (complete) {
        for (int i = 0; i < mesh->count; ++i) {
            if (mesh->knots[i].pressure > 0) {
                --mesh->knots[i].pressure;
                changed = 1;
            }
        }
    }
    for (int i = 0; i < mesh->ring_count; ++i) {
        if (complete || mesh->fragments.paint[i].suspect)
            changed |= inspect(mesh, i);
    }
    return changed;
}
