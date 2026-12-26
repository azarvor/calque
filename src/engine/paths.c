#include "boundary.h"

#include <assert.h>

#include "segment.h"

static int index_of(const CqTrace *trace, const CqOutline *o, int k)
{
    assert(k >= 0 && k <= o->count);
    assert(o->start >= 0 && o->start < o->count);
    return trace->edges[(o->start + k) % o->count];
}

static int arc_length(const CqTrace *trace, const CqOutline *outline, int first)
{
    if (!outline->joints)
        return outline->count;
    for (int i = first; i < outline->count; ++i) {
        int joint = 0;
        int edge = index_of(trace, outline, i);
        (void)cq_priv_next_edge(trace, edge, outline->area < 0, &joint);
        if (joint)
            return i - first + 1;
    }
    return 0;
}

static int bucket(const CqTrace *trace, int key)
{
    uint32_t hash = (uint32_t)key * 0x9e3779b1u;
    hash ^= hash >> 16;
    return (int)(hash % (uint32_t)trace->extent.arcs);
}

static const CqArc *find(const CqTrace *trace, int key)
{
    int link = trace->buckets[bucket(trace, key)];
    for (int i = 0; i < trace->stored && link; ++i) {
        const CqArc *arc = &trace->arcs[link - 1];
        if (arc->key == key)
            return arc;
        link = arc->next;
    }
    return NULL;
}

static void remember(CqTrace *trace, int key, int first, int count)
{
    assert(key >= 0 && count > 0);
    assert(trace->stored < trace->extent.arcs);
    int id = bucket(trace, key);
    CqArc *arc = &trace->arcs[trace->stored++];
    *arc = (CqArc){key, first, count, trace->buckets[id]};
    trace->buckets[id] = trace->stored;
}

static double extra_weight(const CqTrace *trace, int pixel, const int *labels)
{
    const CqDrawing *d = trace->drawing;
    int ids[CQ_NEIGHBORS];
    int count = cq_priv_neighbors(trace->image, d->labels, pixel, -1, -1, 1,
                                  ids);
    if (count < 2)
        return 0;
    CqTint colors[CQ_NEIGHBORS];
    double weights[CQ_NEIGHBORS];
    for (int i = 0; i < count; ++i)
        colors[i] = cq_priv_normalized(cq_priv_ink(d, ids[i]));
    uint32_t source = cq_priv_project(trace->image, pixel, d->background);
    if (cq_priv_tint_weights(colors, count, source, weights) < 0)
        return 0;
    double sum = 0;
    for (int j = 0; j < 4; ++j) {
        for (int i = 1; i < count; ++i) {
            if (labels[j] == ids[i])
                sum += weights[i];
        }
    }
    return sum;
}

static double perturb(CqChain *chain)
{
    double radius = chain->profile->perturbation;
    return 2 * radius * cq_priv_sequence(&chain->seed) - radius;
}

CqPoint cq_priv_initial(CqTrace *trace, CqPoint grid)
{
    const CqDrawing *d = trace->drawing;
    CqChain *chain = &trace->chain;
    if (!chain->profile->contour_aa || !trace->image)
        return grid;
    int w = d->width;
    int i = (int)grid.y * w + (int)grid.x;
    int pixels[4] = {i - w - 1, i - w, i - 1, i};
    int labels[4];
    double mass[4];
    for (int k = 0; k < 4; ++k)
        labels[k] = d->labels[pixels[k]];
    for (int k = 0; k < 4; ++k)
        mass[k] = extra_weight(trace, pixels[k], labels);
    double scale = 1 / sqrt(8.0);
    double a = (mass[0] - mass[3]) * scale;
    double b = (mass[2] - mass[1]) * scale;
    double x = grid.x + fmax(-0.333, fmin(0.333, -a - b));
    double y = grid.y + fmax(-0.333, fmin(0.333, b - a));
    x += perturb(chain);
    y += perturb(chain);
    return (CqPoint){x, y};
}

static void positions(CqTrace *trace, const CqOutline *o, int start, int count)
{
    const CqDrawing *d = trace->drawing;
    CqChain *chain = &trace->chain;
    chain->length = count;
    chain->closed = !o->joints;
    chain->area = chain->closed ? o->area : 0;
    assert(count > 0 && count < chain->capacity);
    assert(start + count <= o->count);
    for (int k = 0; k <= count; ++k) {
        int edge = index_of(trace, o, start + k);
        CqPoint grid = cq_priv_vertex(d, edge);
        int endpoint = !chain->closed && (k == 0 || k == count);
        int border = grid.x == 0 || grid.y == 0 || grid.x == d->width ||
                     grid.y == d->height;
        bool fixed = endpoint || border;
        CqPoint point = grid;
        int corner = endpoint;
        bool removed = false;
        if (trace->mesh.vertices && (!chain->exterior || endpoint)) {
            int p = (int)grid.y * (d->width + 1) + (int)grid.x;
            int id = trace->mesh.vertices[p] - 1;
            assert(id >= 0 && id < trace->mesh.count);
            point = trace->mesh.knots[id].point;
            corner |= trace->mesh.knots[id].corner;
            removed = trace->mesh.knots[id].removed;
        } else if (!fixed && !chain->profile->grid) {
            point = cq_priv_initial(trace, grid);
        }
        chain->knots[k] = (CqKnot){.grid = grid,
                                   .target = grid,
                                   .point = point,
                                   .fixed = fixed,
                                   .corner = corner,
                                   .removed = removed};
    }
    CqPoint a = chain->knots[0].grid;
    CqPoint b = chain->knots[count].grid;
    if (!chain->closed && a.x == b.x && a.y == b.y) {
        chain->closed = 1;
        for (int i = 0; i < count; ++i) {
            CqPoint p = cq_priv_minus(chain->knots[i].grid, a);
            CqPoint q = cq_priv_minus(chain->knots[i + 1].grid, a);
            chain->area += 0.5 * (p.x * q.y - p.y * q.x);
        }
    }
    if (chain->closed)
        chain->knots[count] = chain->knots[0];
}

static void chain_init(CqTrace *trace, const CqOutline *o, int start, int count)
{
    const CqDrawing *d = trace->drawing;
    CqChain *chain = &trace->chain;
    int first = index_of(trace, o, start);
    int opposite = cq_priv_opposite(d, first);
    chain->exterior = opposite < 0;
    positions(trace, o, start, count);
    /* A hole precedes the shapes inside it. Fit each arc in the direction of
       the shape's exterior contour. */
    int right = d->labels[first / 4];
    int left = opposite < 0 ? -1 : d->labels[opposite / 4];
    if (o->area < 0) {
        cq_priv_reverse(chain->knots, count + 1);
        chain->area = -chain->area;
        int swap = right;
        right = left;
        left = swap;
    }
    if (chain->profile->grid)
        return;
    if (!chain->profile->contour_aa && !chain->exterior) {
        if (!trace->mesh.vertices)
            cq_priv_mark_steps(chain, o->count);
        cq_priv_compact_steps(chain);
    }
    cq_priv_coverage_start(chain, d, trace->image, right, left);
}

static int append_arc(CqTrace *trace, const CqOutline *o, int start, int n)
{
    CqPaths *paths = &trace->paths;
    int edge = index_of(trace, o, start);
    const CqArc *existing = find(trace, edge);
    if (existing) {
        if (paths->ref_count > trace->extent.edges * 2 - existing->count)
            return CQ_GEOMETRY;
        for (int i = 0; i < existing->count; ++i)
            paths->refs[paths->ref_count++] = existing->first + i;
        return CQ_OK;
    }
    chain_init(trace, o, start, n);
    if (!trace->mesh.vertices && !trace->chain.profile->grid)
        cq_priv_smooth(&trace->chain);
    int first = paths->curve_count;
    int available = trace->extent.curves - first;
    int count = cq_priv_fit(&trace->chain, &paths->curves[first], available);
    if (count < 1 || count > n || count > available)
        return CQ_GEOMETRY;
    assert(paths->ref_count <= trace->extent.edges * 2 - count);
    assert(paths->curve_count <= trace->extent.curves - count);
    int last = index_of(trace, o, start + n - 1);
    int key = cq_priv_opposite(trace->drawing, last);
    int forward = first + 1;
    int reverse = -(first + count);
    int ref = o->area < 0 ? reverse : forward;
    if (key >= 0) {
        /* For a single cubic returning to the junction, its first point also
           starts the adjacent arc. Both shapes then read the controls in the
           same order. */
        int closed = count == 1 && trace->chain.closed;
        remember(trace, key, o->area < 0 || closed ? forward : reverse, count);
    }
    for (int i = 0; i < count; ++i)
        paths->refs[paths->ref_count++] = ref + i;
    paths->curve_count += count;
    return CQ_OK;
}

int cq_priv_append_loop(CqTrace *trace, CqOutline *outline, int color)
{
    CqPaths *paths = &trace->paths;
    int first = paths->ref_count;
    int offset = 0;
    int arcs = outline->joints ? outline->joints : 1;
    for (int i = 0; i < arcs; ++i) {
        int n = arc_length(trace, outline, offset);
        if (n <= 0 || n > outline->count - offset)
            return CQ_GEOMETRY;
        int status = append_arc(trace, outline, offset, n);
        if (status < 0)
            return status;
        offset += n;
    }
    if (offset != outline->count || paths->loop_count >= trace->extent.outlines)
        return CQ_GEOMETRY;
    assert(color >= 0 && color < trace->drawing->count);
    assert(paths->ref_count > first);
    CqLoop *loop = &paths->loops[paths->loop_count];
    loop->start = first;
    loop->closing = 0;
    loop->count = paths->ref_count - first;
    loop->color = color;
    loop->component = paths->components;
    loop->edge = trace->edges[0];
    loop->area = outline->area;
    cq_priv_align_loop(trace, outline, loop);
    paths->first[color] = paths->loop_count++;
    return CQ_OK;
}

CqCurve cq_priv_curve(const CqPaths *paths, int ref)
{
    assert(ref && ref <= paths->curve_count);
    assert(ref >= -paths->curve_count);
    if (ref > 0)
        return paths->curves[ref - 1];
    CqCurve c = paths->curves[-ref - 1];
    return (CqCurve){c.d, c.c, c.b, c.a, c.line};
}

CqPoint cq_priv_evaluate(const CqCurve *curve, double t)
{
    if (t == 1)
        return curve->d;
    if (curve->line)
        return cq_priv_lerp(curve->a, curve->d, t);
    double u = 1 - t;
    CqPoint a = cq_priv_times(curve->a, u * u * u);
    CqPoint b = cq_priv_times(curve->b, u * u * t * 3);
    CqPoint c = cq_priv_times(curve->c, t * t * u * 3);
    CqPoint d = cq_priv_times(curve->d, t * t * t);
    return cq_priv_plus(cq_priv_plus(cq_priv_plus(a, b), c), d);
}
