#include "boundary.h"

#include <assert.h>
#include <string.h>

CqPoint cq_priv_curve_start(const CqPaths *paths, int ref)
{
    assert(ref && ref <= paths->curve_count);
    assert(ref >= -paths->curve_count);
    return ref > 0 ? paths->curves[ref - 1].a : paths->curves[-ref - 1].d;
}

/* The first enclosed shape starts below the topmost hole edge, breaking ties to
   the left. It traverses that edge in reverse. */
static int origin(const CqTrace *trace, const CqOutline *outline, CqLoop *loop)
{
    if (outline->area > 0)
        return 0;
    int start = 0;
    int edge = 4 * CQ_PIXELS;
    for (int i = 0; i < outline->count; ++i) {
        int next = trace->edges[i];
        if (next % 4 == 2 && next < edge) {
            edge = next;
            start = i + 1;
        }
    }
    assert(edge < 4 * CQ_PIXELS);
    loop->edge = edge;
    return start % outline->count;
}

static const CqKnot *vertex(const CqTrace *trace, int i)
{
    const CqMesh *mesh = &trace->mesh;
    CqPoint p = cq_priv_vertex(trace->drawing, trace->edges[i]);
    int id = mesh->vertices[(int)p.y * (mesh->width + 1) + (int)p.x];
    assert(id >= 0 && id <= mesh->count);
    if (!id || mesh->knots[id - 1].removed)
        return NULL;
    return &mesh->knots[id - 1];
}

/* Endpoints are exact copies of mesh positions. Traversal order distinguishes
   separate visits to a junction. */
static int locate(const CqTrace *trace, const CqOutline *o, const CqLoop *loop,
                  int target)
{
    const CqPaths *paths = &trace->paths;
    const int *refs = paths->refs + loop->start;
    int n = o->count;
    int reverse = o->area < 0;
    for (int j = 0; j < n && !vertex(trace, target); ++j)
        target = (target + (reverse ? n - 1 : 1)) % n;
    int next = 0;
    CqPoint goal = cq_priv_curve_start(paths, refs[0]);
    int start = o->start;
    for (int i = 0; i < n; ++i) {
        const CqKnot *knot = vertex(trace, start);
        if (knot && knot->point.x == goal.x && knot->point.y == goal.y)
            break;
        start = (start + 1) % n;
    }
    if (start == target)
        return 0;
    for (int i = 1; i < n; ++i) {
        int k = (start + i) % n;
        const CqKnot *knot = vertex(trace, k);
        if (!knot)
            continue;
        if (next + 1 < loop->count) {
            CqPoint p = cq_priv_curve_start(paths, refs[next + 1]);
            if (knot->point.x == p.x && knot->point.y == p.y) {
                ++next;
                if (k == target)
                    return next;
            }
        }
        if (k == target)
            return (next + reverse) % loop->count;
    }
    return 0;
}

void cq_priv_align_loop(CqTrace *trace, const CqOutline *outline, CqLoop *loop)
{
    int target = origin(trace, outline, loop);
    if (!trace->mesh.vertices || loop->count < 2)
        return;
    if (outline->joints && target == outline->start)
        return;
    assert(loop->count <= outline->count);
    assert(outline->count <= trace->extent.longest);
    int k = locate(trace, outline, loop, target);
    if (!k)
        return;
    /* Half-edges are no longer needed after fitting the last curve. */
    int *refs = trace->paths.refs + loop->start;
    size_t bytes = (size_t)k * sizeof(*refs);
    (void)memcpy(trace->edges, refs, bytes);
    (void)memmove(refs, refs + k, (size_t)(loop->count - k) * sizeof(*refs));
    (void)memcpy(refs + loop->count - k, trace->edges, bytes);
}

static void sink(CqLoop *holes, int root, int count)
{
    assert(root >= 0 && root < count);
    assert(count <= CQ_EDGES);
    CqLoop key = holes[root];
    for (int i = 0; i < count && root < count / 2; ++i) {
        int child = 2 * root + 1;
        if (child + 1 < count && holes[child].edge < holes[child + 1].edge)
            ++child;
        if (holes[child].edge <= key.edge)
            break;
        holes[root] = holes[child];
        root = child;
    }
    holes[root] = key;
}

void cq_priv_order_holes(CqLoop *holes, int count)
{
    assert(holes && count > 1);
    assert(holes[0].area < 0 && holes[count - 1].area < 0);
    for (int i = count / 2 - 1; i >= 0; --i)
        sink(holes, i, count);
    for (int i = count - 1; i > 0; --i) {
        CqLoop top = holes[0];
        holes[0] = holes[i];
        holes[i] = top;
        sink(holes, 0, i);
    }
}
