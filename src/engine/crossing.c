#include "mesh.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

static double side(CqPoint a, CqPoint b, CqPoint p)
{
    return (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x);
}

static int separated(double a, double b, double c, double d)
{
    return (a < c && a < d && b < c && b < d) ||
           (a > c && a > d && b > c && b > d);
}

static int collision(const CqMesh *mesh, const CqSeam *e, const CqSeam *f)
{
    if (e->a == f->a || e->b == f->b || e->a == f->b || e->b == f->a)
        return 0;
    CqPoint a = mesh->knots[e->a].point;
    CqPoint b = mesh->knots[e->b].point;
    CqPoint c = mesh->knots[f->a].point;
    CqPoint d = mesh->knots[f->b].point;
    if (separated(a.x, b.x, c.x, d.x) || separated(a.y, b.y, c.y, d.y))
        return 0;
    return side(a, b, c) * side(a, b, d) <= 0 &&
           side(c, d, a) * side(c, d, b) <= 0;
}

/* A segment box spans at most two rows and columns. Cell width follows current
   positions so cumulative displacement can exceed one pixel without extending
   per-edge lists. */
static int spacing(const CqMesh *mesh)
{
    int size = 1;
    for (int i = 0; i < mesh->edges; ++i) {
        const CqSeam *edge = &mesh->seams[i];
        CqPoint a = mesh->knots[edge->a].point;
        CqPoint b = mesh->knots[edge->b].point;
        int dx = abs((int)a.x - (int)b.x);
        int dy = abs((int)a.y - (int)b.y);
        if (dx > size)
            size = dx;
        if (dy > size)
            size = dy;
    }
    return size;
}

static int insert(CqMesh *mesh, int i, int j, int cell)
{
    CqSeam *edge = &mesh->seams[i];
    assert(cell >= 0 && cell < mesh->width * mesh->height);
    assert(j >= 0 && j < 4);
    int link = mesh->heads[cell];
    edge->next[j] = link;
    mesh->heads[cell] = 4 * i + j + 1;
    int hit = 0;
    for (int k = 0; link && k < i; ++k) {
        int index = link - 1;
        const CqSeam *other = &mesh->seams[index / 4];
        if (collision(mesh, edge, other)) {
            mesh->knots[other->a].blocked = 1;
            mesh->knots[other->b].blocked = 1;
            hit = 1;
        }
        link = other->next[index % 4];
    }
    assert(link == 0);
    return hit;
}

static int bucket(double value, int limit, int size)
{
    assert(limit >= 1 && size > 0);
    if (value <= 0)
        return 0;
    return (value < limit ? (int)value : limit - 1) / size;
}

static int check_edge(CqMesh *mesh, int i, int size, int width)
{
    const CqSeam *edge = &mesh->seams[i];
    CqPoint a = mesh->knots[edge->a].point;
    CqPoint b = mesh->knots[edge->b].point;
    int x0 = bucket(fmin(a.x, b.x), mesh->width, size);
    int x1 = bucket(fmax(a.x, b.x), mesh->width, size);
    int y0 = bucket(fmin(a.y, b.y), mesh->height, size);
    int y1 = bucket(fmax(a.y, b.y), mesh->height, size);
    assert(x0 <= x1 && x1 <= x0 + 1);
    assert(y0 <= y1 && y1 <= y0 + 1);
    int hit = cq_priv_square(cq_priv_minus(a, b)) < 1e-10;
    int index = 0;
    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            hit |= insert(mesh, i, index, y * width + x);
            ++index;
        }
    }
    if (hit) {
        mesh->knots[edge->a].blocked = 1;
        mesh->knots[edge->b].blocked = 1;
    }
    return hit;
}

static void restrict_step(CqMesh *mesh, int all)
{
    for (int i = 0; i < mesh->count; ++i) {
        CqKnot *k = &mesh->knots[i];
        if (!all && !k->blocked)
            continue;
        k->blocked = false;
        /* Moving only one support back could reverse two supports on the
           already ordered frame. */
        if (!all && k->fixed)
            continue;
        CqPoint p = cq_priv_minus(k->point, k->grid);
        p.x = fmax(-0.49, fmin(0.49, p.x));
        p.y = fmax(-0.49, fmin(0.49, p.y));
        k->point = cq_priv_plus(k->grid, p);
    }
}

static int detect(CqMesh *mesh)
{
    assert(mesh->edges > 0 && mesh->edges <= CQ_EDGES);
    assert(mesh->width > 0 && mesh->height > 0 && mesh->heads && mesh->knots);
    int conflicts = 0;
    int size = spacing(mesh);
    int width = (mesh->width + size - 1) / size;
    int height = (mesh->height + size - 1) / size;
    size_t cells = (size_t)width * (size_t)height;
    (void)memset(mesh->heads, 0, cells * sizeof(*mesh->heads));
    for (int i = 0; i < mesh->edges; ++i)
        conflicts += check_edge(mesh, i, size, width);
    return conflicts;
}

/* Relax the constraint in stages 3, 2, 1. An edge that has crossed stays
   lightly attached to the grid after correction. */
int cq_priv_reweight(CqMesh *mesh)
{
    int conflicts = detect(mesh);
    int changed = 0;
    for (int i = 0; i < mesh->count; ++i) {
        CqKnot *k = &mesh->knots[i];
        if (k->blocked) {
            k->pressure = 3;
            k->blocked = false;
        } else if (k->pressure > 0) {
            --k->pressure;
            changed = 1;
        }
    }
    return changed || conflicts;
}

/* A local correction can shift the conflict. Strips narrower than half a pixel
   are disjoint for edges with no shared vertex. They also bound the final
   fallback. */
int cq_priv_guard(CqMesh *mesh)
{
    int total = 0;
    for (int pass = 0; pass < 3; ++pass) {
        int conflicts = detect(mesh);
        if (!conflicts)
            break;
        total += conflicts;
        restrict_step(mesh, pass == 2);
    }
    return total;
}
