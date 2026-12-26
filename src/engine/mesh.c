#include "mesh.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

#include "boundary.h"
#include "segment.h"

/* Numbering determines the order of perturbations and solver sums. Keep only
   junctions on the frame. */
static void number(CqMesh *mesh, const CqDrawing *d)
{
    int w = d->width;
    int h = d->height;
    int row = w + 1;
    const int *labels = d->labels;
    for (int side = 0; side < 2; ++side) {
        int x = side * w;
        for (int y = 0; y <= h; ++y) {
            int p = y * w + x - side;
            if (y == 0 || y == h || labels[p] != labels[p - w])
                mesh->vertices[y * row + x] = ++mesh->count;
        }
    }
    for (int side = 0; side < 2; ++side) {
        int y = side * h;
        for (int x = 1; x < w; ++x) {
            int p = (y - side) * w + x;
            if (labels[p] != labels[p - 1])
                mesh->vertices[y * row + x] = ++mesh->count;
        }
    }
    for (int y = 1; y < h; ++y) {
        for (int x = 1; x < w; ++x) {
            int p = y * w + x;
            int c = labels[p];
            if (labels[p - 1] != c || labels[p - w] != c ||
                labels[p - w - 1] != c)
                mesh->vertices[y * row + x] = ++mesh->count;
        }
    }
}

static int node(CqTrace *trace, int p)
{
    CqMesh *mesh = &trace->mesh;
    const CqDrawing *d = trace->drawing;
    int id = mesh->vertices[p] - 1;
    assert(id >= 0 && id < mesh->count);
    CqKnot *k = &mesh->knots[id];
    if (!k->degree) {
        int row = d->width + 1;
        CqPoint grid = {p % row, p / row};
        int side = grid.x == 0 || grid.x == d->width;
        int end = grid.y == 0 || grid.y == d->height;
        unsigned char fixed = side ? (end ? CQ_FIX_POINT : CQ_FIX_X) :
                                     (end ? CQ_FIX_Y : CQ_FIX_NONE);
        *k = (CqKnot){.grid = grid,
                      .fixed = fixed,
                      .point = grid,
                      .target = grid};
    }
    assert(k->degree < 4);
    ++k->degree;
    return id;
}

static int sample(CqTrace *trace, int pixel)
{
    CqMesh *mesh = &trace->mesh;
    if (trace->queue[pixel])
        return trace->queue[pixel] - 1;
    const CqDrawing *d = trace->drawing;
    int id = mesh->active;
    assert(id >= 0 && id < mesh->capacity);
    assert(pixel >= 0 && pixel < d->width * d->height);
    CqResidual *cell = &mesh->cells[id];
    cell->base = cq_priv_ink(d, d->labels[pixel]);
    cell->target = cq_priv_project(trace->image, pixel, d->background);
    trace->queue[pixel] = ++mesh->active;
    return id;
}

static void connect(CqTrace *trace, int p, int q)
{
    CqMesh *mesh = &trace->mesh;
    assert(mesh->edges <
           trace->extent.edges - 2 * (mesh->width + mesh->height));
    assert(p >= 0 && q > p);
    int first = node(trace, p);
    int last = node(trace, q);
    int index = mesh->edges++;
    if (!mesh->seams)
        return;
    CqSeam *edge = &mesh->seams[index];
    edge->a = first;
    edge->b = last;
}

static void connections(CqTrace *trace)
{
    const CqDrawing *d = trace->drawing;
    int w = d->width;
    for (int i = 0; i < w * d->height; ++i) {
        int p = i + i / w;
        if (i >= w && d->labels[i] != d->labels[i - w])
            connect(trace, p, p + 1);
        if (i % w && d->labels[i] != d->labels[i - 1])
            connect(trace, p, p + w + 1);
    }
}

/* On a shared step, the first shape to visit it selects the points. Its
   neighbor uses the same ones in reverse. */
static void simplify(CqTrace *trace, const CqLoop *loop, int perimeter)
{
    CqMesh *mesh = &trace->mesh;
    CqChain *chain = &trace->chain;
    const int *ids = mesh->ids + loop->start;
    chain->closed = 1;
    chain->length = loop->count;
    assert(loop->count < chain->capacity);
    assert(perimeter >= loop->count);
    for (int i = 0; i < loop->count; ++i) {
        CqKnot *k = &mesh->knots[ids[i] - 1];
        chain->knots[i] = *k;
        chain->knots[i].fixed = k->fixed || k->degree != 2 || k->visited;
    }
    cq_priv_mark_steps(chain, perimeter);
    for (int i = 0; i < loop->count; ++i) {
        CqKnot *k = &mesh->knots[ids[i] - 1];
        k->visited = true;
        if (chain->knots[i].removed) {
            k->removed = true;
            k->fixed = CQ_FIX_POINT;
        }
    }
}

static void inner_side(CqTrace *trace, int entry, int value)
{
    unsigned mask = 16u << (entry % 4);
    unsigned char *bits = &trace->seen[entry / 4];
    if (value)
        *bits |= (unsigned char)mask;
    else
        *bits &= (unsigned char)~mask;
}

static int shorten(CqTrace *trace)
{
    CqMesh *mesh = &trace->mesh;
    for (int i = 0; i < mesh->ring_count; ++i) {
        CqLoop *ring = &mesh->rings[i];
        int *ids = mesh->ids + ring->start;
        int n = 0;
        for (int j = 0; j < ring->count; ++j) {
            if (!mesh->knots[ids[j] - 1].removed) {
                int side = cq_priv_inner_side(trace, ring->start + j);
                inner_side(trace, ring->start + n, side);
                ids[n++] = ids[j];
            } else if (!n) {
                ++ring->leading;
            }
        }
        if (n < 4)
            return CQ_GEOMETRY;
        ring->count = n;
    }
    return CQ_OK;
}

/* The point just before the start may already have been visited on the other
   branch of a four-way junction. Stop at the first return to a visited vertex.
   */
static int repeated(const CqMesh *mesh, int first)
{
    int last = mesh->ids[mesh->used - 1];
    if (mesh->knots[last - 1].degree != 4)
        return 0;
    for (int i = first; i < mesh->used - 1; ++i) {
        if (mesh->ids[i] == last)
            return 1;
    }
    return 0;
}

/* Evaluate curvature cost once per solid shape. A hole reuses the enclosed
   shape's contour. Both sides of an edge between neighbors have their own
   junction angle. */
static int ring(CqTrace *trace, const CqOutline *outline)
{
    CqMesh *mesh = &trace->mesh;
    const CqDrawing *d = trace->drawing;
    assert(mesh->ring_count < trace->extent.outlines);
    assert(outline->area > 0);
    int first = mesh->used;
    int parent = -1;
    int previous = 0;
    int partial = 0;
    for (int i = 0; i < outline->count; ++i) {
        int edge = trace->edges[i];
        /* A previously processed neighbor without this edge on its exterior
           surrounds us with a hole. */
        int other = cq_priv_opposite(d, edge);
        int inner = 0;
        if (other >= 0 && !(trace->seen[other / 4] & (1u << (other % 4)))) {
            int face = trace->queue[other / 4];
            inner = face < mesh->ring_count;
            if (inner && (parent < 0 || face < parent))
                parent = face;
        }
        CqPoint v = cq_priv_vertex(d, edge);
        int p = (int)v.y * (d->width + 1) + (int)v.x;
        int id = mesh->vertices[p];
        if (!id)
            continue;
        assert(mesh->used < trace->extent.edges * 2);
        inner_side(trace, mesh->used, inner);
        trace->extent.runs += inner && !previous;
        previous = inner;
        partial |= !inner;
        mesh->ids[mesh->used++] = id;
    }
    /* Rotating a contour can move the origin into an already counted piece. A
       full loop stays in one piece. */
    if (parent >= 0 && partial)
        ++trace->extent.runs;
    int omitted = repeated(mesh, first);
    int length = mesh->used - first - omitted;
    if (length < 4)
        return CQ_GEOMETRY;
    CqLoop *shape = &mesh->rings[mesh->ring_count++];
    int color = d->labels[trace->edges[0] / 4];
    *shape = (CqLoop){.start = first,
                      .count = length,
                      .omitted = omitted,
                      .color = color,
                      .component = parent};
    if (!mesh->seams && outline->count - omitted >= 20)
        simplify(trace, shape, outline->count - omitted);
    /* Coverage and crossing tests require both visits. Only shape computation
       stops at the first return. */
    shape->count += omitted;
    return CQ_OK;
}

/* Island counts exclude all holes. Component indices follow first occurrence in
   the raster. */
static int scan(CqTrace *trace)
{
    const CqDrawing *d = trace->drawing;
    CqMesh *mesh = &trace->mesh;
    int n = d->width * d->height;
    (void)memcpy(trace->queue, d->labels, (size_t)n * sizeof(*trace->queue));
    int count = cq_priv_components(trace->image, trace->queue, NULL);
    assert(count > 0 && count <= trace->extent.outlines);
    for (int i = 0; i < n; ++i) {
        int id = trace->queue[i];
        assert(id >= 0 && id <= mesh->ring_count);
        if (id == mesh->ring_count) {
            CqOutline outline;
            int status = cq_priv_outline(trace, 4 * i, 0, &outline);
            if (status < 0)
                return status;
            status = ring(trace, &outline);
            if (status < 0)
                return status;
        }
        ++mesh->rings[id].area;
    }
    return count == mesh->ring_count ? CQ_OK : CQ_GEOMETRY;
}

static int rings(CqTrace *trace)
{
    CqMesh *mesh = &trace->mesh;
    const CqDrawing *d = trace->drawing;
    int w = d->width;
    int bottom = d->height * (w + 1);
    (void)node(trace, 0);
    (void)node(trace, w);
    (void)node(trace, bottom);
    (void)node(trace, bottom + w);
    if (mesh->seams) {
        for (int i = 0; i < mesh->count; ++i) {
            CqKnot *knot = &mesh->knots[i];
            if (knot->fixed == CQ_FIX_NONE)
                knot->point = cq_priv_initial(trace, knot->grid);
        }
    }
    /* These arrays are available until curve fitting. */
    mesh->rings = trace->paths.loops;
    mesh->ids = trace->paths.refs;
    (void)memset(trace->seen, 0, (size_t)w * (size_t)d->height);
    int code = scan(trace);
    if (code < 0)
        return code;
    assert(mesh->ring_count > 0);
    assert(mesh->used >= mesh->ring_count * 4);
    if (!mesh->seams) {
        int err = shorten(trace);
        if (err < 0)
            return err;
        return cq_priv_mark_junctions(mesh);
    }
    int err = cq_priv_field_init(trace, 1);
    if (err == CQ_OK)
        err = cq_priv_mark_junctions(mesh);
    return err;
}

void cq_priv_field_uninit(CqMesh *mesh)
{
    cq_priv_fragments_uninit(&mesh->fragments);
    free(mesh->incidents);
    mesh->incidents = NULL;
    mesh->neighbors = NULL;
    free(mesh->cells);
    mesh->cells = NULL;
    mesh->constant = 0;
    mesh->active = 0;
    mesh->capacity = 0;
    mesh->heads = NULL;
}

static void release_solver(CqMesh *mesh)
{
    cq_priv_field_uninit(mesh);
    free(mesh->seams);
    mesh->rings = NULL;
    mesh->ids = NULL;
    mesh->seams = NULL;
    mesh->search = (CqSearch){0};
}

void cq_priv_mesh_uninit(CqMesh *mesh)
{
    release_solver(mesh);
    free(mesh->vertices);
    free(mesh->knots);
    *mesh = (CqMesh){0};
}

/* Interior error contributes to the solver's relative stopping criterion. */
static void interior(CqTrace *trace)
{
    const CqDrawing *d = trace->drawing;
    CqMesh *mesh = &trace->mesh;
    assert(trace->image && mesh->cells);
    assert(mesh->active > 0 && mesh->active <= mesh->capacity);
    for (int i = 0; i < d->width * d->height; ++i) {
        if (trace->queue[i])
            continue;
        uint32_t base = cq_priv_ink(d, d->labels[i]);
        uint32_t target = cq_priv_project(trace->image, i, d->background);
        if (base != target)
            mesh->constant += cq_priv_dist(cq_priv_color(base),
                                           cq_priv_color(target));
    }
}

/* Use one of two models. If the cut point buffer is too large, local integrals
   need only neighboring residuals. */
int cq_priv_field_init(CqTrace *trace, int fragments)
{
    const CqDrawing *d = trace->drawing;
    CqMesh *mesh = &trace->mesh;
    CqFragments *f = &mesh->fragments;
    int n = d->width * d->height;
    assert(mesh->edges > 0 && mesh->seams && trace->queue);
    assert(!mesh->cells && !f->cuts && !mesh->active);
    /* Without fragment storage, evaluate color residuals in nearby cells. */
    if (fragments && cq_priv_fragments_init(f, mesh, d, trace->image) < 0)
        cq_priv_fragments_uninit(f);
    mesh->heads = trace->queue;
    if (f->cuts)
        return cq_priv_contacts_init(mesh, trace->paths.curves);
    mesh->capacity = 4 * mesh->count;
    if (mesh->capacity > n)
        mesh->capacity = n;
    mesh->cells = cq_priv_array_alloc(mesh->capacity, sizeof(*mesh->cells));
    if (!mesh->cells)
        return CQ_MEMORY;
    (void)memset(trace->queue, 0, (size_t)n * sizeof(*trace->queue));
    for (int i = 0; i < mesh->edges; ++i) {
        CqSeam *edge = &mesh->seams[i];
        cq_priv_strip(&edge->strip, d, mesh->knots[edge->a].grid,
                      mesh->knots[edge->b].grid);
        for (int j = 0; j < 6; ++j) {
            int pixel = edge->strip.cells[j];
            if (pixel >= 0)
                edge->strip.cells[j] = sample(trace, pixel);
        }
    }
    interior(trace);
    return CQ_OK;
}

int cq_priv_mesh_init(CqTrace *trace)
{
    const CqDrawing *d = trace->drawing;
    CqMesh *mesh = &trace->mesh;
    int edges = trace->extent.edges - 2 * (d->width + d->height);
    assert(d->width > 0 && d->height > 0);
    assert(edges > 0 && edges <= CQ_EDGES);
    int size = (d->width + 1) * (d->height + 1);
    mesh->width = d->width;
    mesh->height = d->height;
    mesh->vertices = cq_priv_array_alloc(size, sizeof(*mesh->vertices));
    if (!mesh->vertices)
        return CQ_MEMORY;
    number(mesh, d);
    assert(mesh->count > 0 && mesh->count <= 4 + edges * 2);
    mesh->knots = cq_priv_array_alloc(mesh->count, sizeof(*mesh->knots));
    if (!mesh->knots)
        return CQ_MEMORY;
    if (d->profile.contour_aa) {
        mesh->seams = cq_priv_array_alloc(edges, sizeof(*mesh->seams));
        if (!mesh->seams)
            return CQ_MEMORY;
    }
    connections(trace);
    assert(mesh->edges == edges);
    for (int i = 0; i < CQ_PHASES; ++i) {
        if (d->profile.phase[i].enabled)
            mesh->maximum += d->profile.phase[i].maximum;
    }
    return rings(trace);
}

/* Number junctions in order on each side. After searching along the frame
   tangents, leave room for subsequent junctions before building curves. */
static void order_frame(CqMesh *mesh)
{
    const double gap = 1e-8;
    assert(mesh->knots && mesh->count >= 4);
    assert(mesh->width >= 1 && mesh->height >= 1);
    for (int i = 0; i < mesh->count; ++i) {
        CqKnot *k = &mesh->knots[i];
        if (k->fixed != CQ_FIX_X && k->fixed != CQ_FIX_Y)
            continue;
        int vertical = k->fixed == CQ_FIX_X;
        double length = vertical ? mesh->height : mesh->width;
        double origin = vertical ? k->grid.y : k->grid.x;
        double value = vertical ? k->point.y : k->point.x;
        double lo = gap;
        double hi = length - gap * (length - origin);
        if (i && k[-1].fixed == k->fixed) {
            CqPoint a = k[-1].point;
            if (vertical ? a.x == k->grid.x : a.y == k->grid.y)
                lo = (vertical ? a.y : a.x) + gap;
        }
        double t = fmin(hi, fmax(value, lo));
        k->point = vertical ? (CqPoint){k->grid.x, t} : (CqPoint){t, k->grid.y};
    }
}

int cq_priv_mesh_step(CqTrace *trace)
{
    CqMesh *mesh = &trace->mesh;
    const CqProfile *profile = trace->chain.profile;
    assert(mesh->rings && mesh->phase >= 0 && mesh->phase < CQ_PHASES);
    assert(mesh->maximum > 0 && mesh->completed <= mesh->maximum);
    const CqPhase *phase = &profile->phase[mesh->phase];
    if (phase->enabled) {
        CqSearch *s = &mesh->search;
        if (!s->phase)
            cq_priv_search_begin(s, mesh, NULL, phase);
        int steps = 1 + 8192 / mesh->edges;
        for (int i = 0; i < steps; ++i) {
            if (!cq_priv_descent_step(s))
                break;
            if (i == steps - 1)
                return 1;
        }
        if (phase->corners)
            cq_priv_mark_corners(mesh);
        mesh->completed += phase->maximum;
        mesh->search = (CqSearch){0};
    }
    ++mesh->phase;
    if (mesh->phase < CQ_PHASES)
        return 1;
    if (profile->keep_islands || (mesh->seams && !mesh->fragments.cuts)) {
        order_frame(mesh);
        if (mesh->seams)
            (void)cq_priv_guard(mesh);
    }
    if (trace->paths.pick.points)
        cq_priv_save_polygons(trace);
    release_solver(mesh);
    return CQ_OK;
}
