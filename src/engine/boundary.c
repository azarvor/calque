#include "boundary.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

enum { CQ_FLOODED = 16, CQ_CURRENT = 32 };

/* A half-edge is 4 * pixel + side. Keep the pixel on the right, even around
   holes. Sides run top, right, bottom, left. */
static int adjacent(const CqDrawing *d, int i, int side)
{
    int w = d->width;
    switch (side) {
    case 0:
        return i >= w ? i - w : -1;
    case 1:
        return i % w + 1 < w ? i + 1 : -1;
    case 2:
        return i < w * (d->height - 1) ? i + w : -1;
    default:
        return i % w ? i - 1 : -1;
    }
}

int cq_priv_opposite(const CqDrawing *d, int edge)
{
    int other = adjacent(d, edge / 4, edge % 4);
    if (other < 0)
        return -1;
    return other * 4 + ((edge % 4) ^ 2);
}

CqPoint cq_priv_vertex(const CqDrawing *d, int edge)
{
    int i = edge / 4;
    int side = edge % 4;
    int x = i % d->width + (side == 1 || side == 2);
    int y = i / d->width + (side >= 2);
    return (CqPoint){x, y};
}

static int label(const CqDrawing *d, int i)
{
    return i < 0 ? -1 : d->labels[i];
}

int cq_priv_next_edge(const CqTrace *trace, int edge, int inner, int *joint)
{
    const CqDrawing *d = trace->drawing;
    int i = edge / 4;
    int side = edge % 4;
    int turn = (side + 1) % 4;
    int outside = adjacent(d, i, side);
    int front = adjacent(d, i, turn);
    int diagonal = front < 0 ? -1 : adjacent(d, front, side);
    int a = d->labels[i];
    int b = label(d, outside);
    int c = label(d, front);
    int e = label(d, diagonal);
    assert(a != b);
    assert(edge >= 0 && i < d->width * d->height);
    *joint = (a != c) + (c != e) + (e != b) >= 2;
    /* Two holes meeting at a vertex each have a loop. Switch supporting pixels
       only if the diagonal belongs to the same component. Matching colors alone
       are insufficient. */
    if (inner && a != c && a == e && (trace->seen[diagonal] & CQ_CURRENT))
        return diagonal * 4 + (side + 3) % 4;
    if (a != c)
        return i * 4 + turn;
    if (a != e)
        return front * 4 + side;
    return diagonal * 4 + (side + 3) % 4;
}

static int vertex_order(const CqDrawing *d, int edge)
{
    CqPoint p = cq_priv_vertex(d, edge);
    return (int)p.y * (d->width + 1) + (int)p.x;
}

static double area_term(const CqDrawing *d, int edge)
{
    CqPoint p = cq_priv_vertex(d, edge);
    switch (edge % 4) {
    case 0:
        return -p.y;
    case 1:
        return p.x;
    case 2:
        return p.y;
    default:
        return -p.x;
    }
}

int cq_priv_outline(CqTrace *trace, int edge, int inner, CqOutline *outline)
{
    const CqDrawing *d = trace->drawing;
    int first = edge;
    int smallest = vertex_order(d, edge);
    *outline = (CqOutline){0};
    for (int k = 0; k < CQ_EDGES; ++k) {
        int i = edge / 4;
        unsigned char flag = (unsigned char)(1u << (edge % 4));
        if (trace->seen[i] & flag)
            return CQ_GEOMETRY;
        trace->seen[i] |= flag;
        if (trace->edges) {
            if (k >= trace->extent.longest)
                return CQ_GEOMETRY;
            trace->edges[k] = edge;
        }
        ++outline->count;
        outline->area += area_term(d, edge) * 0.5;
        int joint = 0;
        edge = cq_priv_next_edge(trace, edge, inner, &joint);
        int order = vertex_order(d, edge);
        /* Canonical start shared by both directions of an isolated loop. */
        if ((joint && !outline->joints) ||
            ((joint || !outline->joints) && order < smallest)) {
            outline->start = k + 1;
            smallest = order;
        }
        outline->joints += joint;
        if (edge == first) {
            outline->start %= outline->count;
            return outline->count >= 4 ? CQ_OK : CQ_GEOMETRY;
        }
    }
    return CQ_LIMIT;
}

static int count_edges(CqTrace *trace)
{
    const CqDrawing *d = trace->drawing;
    CqExtent *extent = &trace->extent;
    int n = d->width * d->height;
    extent->edges = d->width + d->height;
    for (int i = 0; i < n; ++i) {
        int c = d->labels[i];
        if (c < 0 || c >= d->count)
            return CQ_GEOMETRY;
        if (i < d->width || d->labels[i - d->width] != c)
            ++extent->edges;
        if (i % d->width == 0 || d->labels[i - 1] != c)
            ++extent->edges;
        if (extent->edges > CQ_EDGES)
            return CQ_LIMIT;
    }
    extent->curves = extent->edges;
    return CQ_OK;
}

static int collect(CqTrace *trace, int i)
{
    const CqDrawing *d = trace->drawing;
    int color = d->labels[i];
    for (int side = 0; side < 4; ++side) {
        if (trace->seen[i] & (1u << side))
            continue;
        int other = adjacent(d, i, side);
        if (label(d, other) == color)
            continue;
        CqOutline outline;
        int inner = i != trace->queue[0] || side != 0;
        int status = cq_priv_outline(trace, i * 4 + side, inner, &outline);
        if (status < 0)
            return status;
        if (trace->edges) {
            status = cq_priv_append_loop(trace, &outline, color);
            if (status < 0)
                return status;
        } else {
            CqExtent *extent = &trace->extent;
            ++extent->outlines;
            /* A hole arc can split where the child begins. If joins cross,
               reserve one closure per piece up to the number of half-edges. */
            if (inner) {
                int cuts = 2 * outline.joints;
                extent->extra += cuts < outline.count ? cuts : outline.count;
            }
            extent->arcs += outline.joints ? outline.joints : 1;
            if (outline.count > extent->longest)
                extent->longest = outline.count;
        }
    }
    return CQ_OK;
}

static int mark(CqTrace *trace, int first)
{
    const CqDrawing *d = trace->drawing;
    int tail = 1;
    int n = d->width * d->height;
    trace->queue[0] = first;
    trace->seen[first] |= CQ_FLOODED | CQ_CURRENT;
    for (int j = 0; j < tail && j < n; ++j) {
        int i = trace->queue[j];
        for (int side = 0; side < 4; ++side) {
            int k = adjacent(d, i, side);
            if (k < 0 || (trace->seen[k] & CQ_FLOODED))
                continue;
            if (d->labels[k] == d->labels[i]) {
                assert(tail < n);
                trace->queue[tail++] = k;
                trace->seen[k] |= CQ_FLOODED | CQ_CURRENT;
            }
        }
    }
    assert(tail > 0 && tail <= n);
    return tail;
}

static int component(CqTrace *trace, int first)
{
    int start = trace->paths.loop_count;
    int tail = mark(trace, first);
    int w = trace->drawing->width;
    int n = w * trace->drawing->height;
    /* Below the first pixel, diagonal contact with the same component can
       require two distinct starting lines. */
    if (!trace->edges && trace->image && first % w && first + w < n &&
        (trace->seen[first + w - 1] & CQ_CURRENT) &&
        !(trace->seen[first + w] & CQ_CURRENT))
        ++trace->extent.curves;
    for (int j = 0; j < tail; ++j) {
        int status = collect(trace, trace->queue[j]);
        if (status < 0)
            return status;
    }
    for (int j = 0; j < tail; ++j)
        trace->seen[trace->queue[j]] &= (unsigned char)~CQ_CURRENT;
    if (!trace->edges)
        return CQ_OK;
    int holes = trace->paths.loop_count - start - 1;
    if (holes > 1)
        cq_priv_order_holes(trace->paths.loops + start + 1, holes);
    ++trace->paths.components;
    return CQ_OK;
}

static int reserve_paths(CqPaths *p, const CqExtent *e, int colors)
{
    assert(e->edges >= 4 && e->edges <= CQ_EDGES);
    assert(e->curves >= e->edges && e->curves <= 3 * e->edges);
    assert(e->outlines > 0 && colors > 0);
    int refs = 2 * e->edges + e->extra;
    p->curves = cq_priv_array_alloc(e->curves, sizeof(*p->curves));
    p->refs = cq_priv_array_alloc(refs, sizeof(*p->refs));
    p->loops = cq_priv_array_alloc(e->outlines + e->extra, sizeof(*p->loops));
    p->first = cq_priv_array_alloc(colors, sizeof(*p->first));
    if (!p->curves || !p->refs || !p->loops || !p->first)
        return CQ_MEMORY;
    for (int i = 0; i < colors; ++i)
        p->first[i] = -1;
    return CQ_OK;
}

/* If all edges lie on the frame, a single component fills the image even with
   unused palette entries. */
static int frame(CqTrace *trace)
{
    const CqDrawing *d = trace->drawing;
    CqPaths *p = &trace->paths;
    CqExtent e = {.edges = 4, .curves = 4, .outlines = 1};
    int status = reserve_paths(p, &e, d->count);
    if (status < 0)
        return status;
    int w = d->width;
    int h = d->height;
    int color = d->labels[0];
    CqPoint corners[] = {{0, 0}, {w, 0}, {w, h}, {0, h}, {0, 0}};
    for (int i = 0; i < 4; ++i) {
        CqPoint a = corners[i];
        CqPoint b = corners[i + 1];
        p->curves[i] = (CqCurve){a, a, b, b, 1};
        p->refs[i] = i + 1;
    }
    p->first[color] = 0;
    p->loops[0] = (CqLoop){.count = 4, .color = color, .area = w * h};
    p->loop_count = 1;
    p->components = 1;
    p->curve_count = 4;
    p->ref_count = 4;
    trace->extent.outlines = 1;
    trace->cursor = w * h;
    return CQ_OK;
}

static int reserve_local(CqTrace *trace)
{
    int arcs = trace->extent.arcs;
    trace->arcs = cq_priv_array_alloc(arcs, sizeof(*trace->arcs));
    trace->buckets = cq_priv_array_alloc(arcs, sizeof(*trace->buckets));
    if (!trace->arcs || !trace->buckets)
        return CQ_MEMORY;
    if (!trace->image || trace->mesh.vertices || trace->drawing->profile.grid)
        return CQ_OK;
    int n = trace->drawing->width * trace->drawing->height;
    if (trace->drawing->profile.contour_aa)
        return cq_priv_coverage_init(&trace->chain, n);
    return CQ_OK;
}

static int reserve(CqTrace *trace)
{
    const CqDrawing *d = trace->drawing;
    const CqProfile *profile = &d->profile;
    int internal = trace->extent.edges - 2 * (d->width + d->height);
    /* Smooth one boundary at a time on highly fragmented maps. */
    int mesh = trace->image && !profile->grid && internal <= 1048576;
    int shared = mesh && !profile->keep_islands && !profile->lines;
    if (!shared) {
        trace->extent.extra = 0;
        trace->extent.curves = trace->extent.edges;
    }
    trace->extent.curves += trace->extent.extra;
    CqExtent e = trace->extent;
    int longest = e.longest;
    assert(e.edges >= 4 && e.edges <= CQ_EDGES);
    assert(longest >= 4 && longest <= e.edges);
    int status = reserve_paths(&trace->paths, &e, d->count);
    if (status < 0)
        return status;
    trace->edges = cq_priv_array_alloc(longest, sizeof(*trace->edges));
    CqChain *chain = &trace->chain;
    chain->capacity = longest + 1;
    /* Zero-weight centers consume random draws before smoothing. The drawing
       retains the restart point for edits. */
    unsigned seed = trace->drawing->analysis.contour_seed;
    chain->seed = seed ? seed : 1;
    chain->profile = &trace->drawing->profile;
    chain->knots = cq_priv_array_alloc(longest + 1, sizeof(*chain->knots));
    chain->time = cq_priv_array_alloc(longest + 1, sizeof(*chain->time));
    chain->stack = cq_priv_array_alloc(longest + 1, sizeof(*chain->stack));
    if (!trace->edges || !chain->knots || !chain->time || !chain->stack)
        return CQ_MEMORY;
    if (!mesh)
        return reserve_local(trace);
    status = cq_priv_mesh_init(trace);
    if (status == CQ_OK && !shared)
        return reserve_local(trace);
    int runs = trace->extent.runs;
    if (status == CQ_OK && runs > 0) {
        trace->runs = cq_priv_array_alloc(runs, sizeof(*trace->runs));
        if (!trace->runs)
            status = CQ_MEMORY;
    }
    if (status < 0) {
        /* The global mesh is optional. Release its partial state before
           falling back to smoothing one contour at a time. */
        cq_priv_mesh_uninit(&trace->mesh);
        return reserve_local(trace);
    }
    trace->stage = CQ_ROUTE_INIT;
    return CQ_OK;
}

int cq_priv_trace_init(CqTrace *trace, const CqDrawing *d, const CqImage *image)
{
    *trace = (CqTrace){.drawing = d, .image = image};
    int status = count_edges(trace);
    if (status < 0)
        return status;
    if (trace->extent.edges == 2 * (d->width + d->height)) {
        status = frame(trace);
        return status < 0 || !d->selectable ? status :
                                              cq_priv_picking_init(trace);
    }
    int n = trace->drawing->width * trace->drawing->height;
    trace->seen = cq_priv_array_alloc(n, sizeof(*trace->seen));
    trace->queue = cq_priv_array_alloc(n, sizeof(*trace->queue));
    if (!trace->seen || !trace->queue)
        return CQ_MEMORY;
    for (int i = 0; i < n; ++i) {
        if (trace->seen[i] & CQ_FLOODED)
            continue;
        status = component(trace, i);
        if (status < 0)
            return status;
    }
    status = reserve(trace);
    if (status < 0)
        return status;
    if (trace->stage == CQ_LOCAL_ARCS)
        (void)memset(trace->seen, 0, (size_t)n);
    return d->selectable ? cq_priv_picking_init(trace) : CQ_OK;
}

static int trace_step(CqTrace *trace)
{
    if (trace->mesh.rings && cq_priv_mesh_step(trace))
        return 1;
    int n = trace->drawing->width * trace->drawing->height;
    if (trace->stage != CQ_LOCAL_ARCS)
        return trace->cursor == n ? CQ_OK : cq_priv_route_step(trace);
    int stop = trace->cursor + 65536;
    int components = trace->paths.components + 128;
    int curves = trace->paths.curve_count + 2048;
    for (int i = trace->cursor; i < n && i < stop; ++i) {
        trace->cursor = i + 1;
        if (trace->seen[i] & CQ_FLOODED)
            continue;
        int status = component(trace, i);
        if (status < 0)
            return status;
        if (trace->paths.components >= components ||
            trace->paths.curve_count >= curves)
            break;
    }
    if (trace->cursor < n)
        return 1;
    assert(trace->extent.outlines == trace->paths.loop_count);
    assert(trace->paths.curve_count <= trace->extent.curves);
    if (trace->mesh.vertices &&
        trace->paths.loop_count > trace->paths.components + 1)
        cq_priv_join_holes(trace);
    return CQ_OK;
}

int cq_priv_trace_step(CqTrace *trace)
{
    int status = trace_step(trace);
    if (status || !trace->paths.pick.faces)
        return status;
    return cq_priv_index_faces(trace);
}

void cq_priv_paths_uninit(CqPaths *paths)
{
    free(paths->pick.map);
    free(paths->pick.points);
    free(paths->pick.faces);
    free(paths->loops);
    free(paths->curves);
    free(paths->refs);
    free(paths->first);
    *paths = (CqPaths){0};
}

void cq_priv_trace_uninit(CqTrace *trace)
{
    cq_priv_paths_uninit(&trace->paths);
    free(trace->seen);
    free(trace->edges);
    free(trace->queue);
    free(trace->arcs);
    free(trace->runs);
    free(trace->buckets);
    cq_priv_mesh_uninit(&trace->mesh);
    cq_priv_coverage_uninit(&trace->chain);
    free(trace->chain.knots);
    free(trace->chain.time);
    free(trace->chain.stack);
    *trace = (CqTrace){0};
}

int cq_priv_paths_init(CqDrawing *d, const CqImage *image)
{
    CqTrace trace;
    int status = cq_priv_trace_init(&trace, d, image);
    if (status == CQ_OK) {
        for (int k = 0; k < d->width * d->height + 2048; ++k) {
            status = cq_priv_trace_step(&trace);
            if (status <= 0)
                break;
        }
    }
    if (status == CQ_OK) {
        cq_priv_paths_uninit(&d->paths);
        d->paths = trace.paths;
        trace.paths = (CqPaths){0};
    }
    cq_priv_trace_uninit(&trace);
    return status > 0 ? CQ_GEOMETRY : status;
}
