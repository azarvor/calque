#include "boundary.h"

#include <assert.h>
#include <float.h>
#include <stdlib.h>
#include <string.h>

/* Positive values encode cubic indices plus one. The two negative states belong
   to preparation passes. */
enum { CQ_FREE_NODE = -2, CQ_PLANNED = -1, CQ_ANCHOR = 0 };

typedef struct CqRing {
    CqKnot *knots;
    const int *ids;
    int count;
} CqRing;

static int node(const CqRing *ring, int position)
{
    assert(position >= 0);
    return ring->ids[position % ring->count] - 1;
}

static CqKnot *vertex(const CqRing *ring, int position)
{
    return &ring->knots[node(ring, position)];
}

static CqPoint walk_mesh_tangent(const CqMesh *mesh, const int *ids, int n,
                                 int j, int step)
{
    int origin = abs(ids[j]) - 1;
    CqPoint prev = mesh->knots[origin].point;
    double dist = 0;
    int pos = j;
    for (int s = 0; s < 4; ++s) {
        pos = (pos + step + n) % n;
        int raw = ids[pos];
        int id = abs(raw) - 1;
        const CqKnot *k = &mesh->knots[id];
        CqPoint cur = k->point;
        dist += cq_priv_norm(cq_priv_minus(cur, prev));
        prev = cur;
        if (raw <= 0 || k->corner || k->fixed || k->degree != 2 || dist >= 3.0)
            break;
    }
    return prev;
}

static void mesh_tangents(CqTrace *trace)
{
    CqMesh *mesh = &trace->mesh;
    const CqPaths *paths = &trace->paths;
    for (int i = 0; i < mesh->count; ++i) {
        mesh->knots[i].smooth = false;
        mesh->knots[i].tangent = (CqPoint){0};
    }
    for (int r = 0; r < mesh->ring_count; ++r) {
        const CqLoop *ring = &paths->loops[r];
        const int *ids = paths->refs + ring->start;
        int n = ring->count - ring->omitted;
        if (n < 4)
            continue;
        for (int j = 0; j < n; ++j) {
            int raw = ids[j];
            if (raw <= 0)
                continue;
            int id = raw - 1;
            CqKnot *k = &mesh->knots[id];
            if (k->smooth || k->corner || k->fixed)
                continue;
            if (k->degree != 2 && k->degree != 3)
                continue;
            int prev_id = abs(ids[(j + n - 1) % n]) - 1;
            int next_id = abs(ids[(j + 1) % n]) - 1;
            CqPoint u = cq_priv_unit(
                cq_priv_minus(k->point, mesh->knots[prev_id].point));
            CqPoint v = cq_priv_unit(
                cq_priv_minus(mesh->knots[next_id].point, k->point));
            if (cq_priv_square(u) < 0.5 || cq_priv_square(v) < 0.5)
                continue;
            double min_cos = k->degree == 3 ? 0.70 : 0.25;
            if (cq_priv_inner(u, v) < min_cos)
                continue;
            CqPoint t = cq_priv_unit(cq_priv_plus(u, v));
            if (cq_priv_square(t) < 0.5)
                continue;
            const CqKnot *kp = &mesh->knots[prev_id];
            const CqKnot *kn = &mesh->knots[next_id];
            if (n >= 6 && ids[(j + n - 1) % n] > 0 && ids[(j + 1) % n] > 0 &&
                !kp->corner && !kn->corner && !kp->fixed && !kn->fixed &&
                kp->degree == 2 && kn->degree == 2) {
                CqPoint p2 = walk_mesh_tangent(mesh, ids, n, j, -1);
                CqPoint n2 = walk_mesh_tangent(mesh, ids, n, j, 1);
                CqPoint chord = cq_priv_unit(cq_priv_minus(n2, p2));
                if (cq_priv_inner(t, chord) > 0.90)
                    t = cq_priv_unit(cq_priv_plus(cq_priv_times(t, 0.55),
                                                  cq_priv_times(chord, 0.45)));
            }
            k->tangent = t;
            k->smooth = true;
        }
    }
}

static void bindings_init(CqTrace *trace)
{
    CqMesh *mesh = &trace->mesh;
    assert(mesh->knots && mesh->count > 0);
    assert(mesh->ring_count > 0);
    mesh_tangents(trace);
    for (int i = 0; i < mesh->count; ++i) {
        CqKnot *k = &mesh->knots[i];
        int pin = k->corner || k->degree != 2 || k->fixed;
        k->binding = (CqBinding){.ref = pin ? CQ_ANCHOR : CQ_FREE_NODE};
    }
    for (int i = 0; i < mesh->used; ++i)
        trace->paths.refs[i] = abs(trace->paths.refs[i]);
    /* Island area includes all descendants. The flood queue becomes available
       after the last smoothing phase. */
    for (int i = 0; i < mesh->ring_count; ++i)
        trace->queue[i] = (int)trace->paths.loops[i].area;
    for (int i = mesh->ring_count - 1; i >= 0; --i) {
        int parent = trace->paths.loops[i].component;
        if (parent >= 0)
            trace->queue[parent] += trace->queue[i];
    }
    trace->stage = CQ_ROUTE_CUT;
}

static int stop(const CqRing *ring, int i, int step, int state)
{
    assert(step == -1 || step == 1);
    assert(i >= 0 && i < ring->count);
    int first = node(ring, i);
    int index = i + ring->count;
    for (int k = 0; k < ring->count; ++k) {
        index += step;
        int id = node(ring, index);
        if (id == first || ring->knots[id].binding.ref != state)
            break;
    }
    return index % ring->count;
}

/* Make two passes in component order. The first boundary fixes its split even
   when a neighbor starts elsewhere. Save any polished G1 tangents back onto the
   shared mesh anchors so adjacent curves read the identical unit vector. */
static void divide(CqChain *chain, const CqRing *ring, int start, int shift)
{
    int count = cq_priv_divide(chain);
    assert(count > 0 && count <= chain->length);
    assert(start >= 0 && start < ring->count);
    for (int i = 0; i < count; ++i) {
        CqInterval span = chain->stack[i];
        CqKnot *anchor = vertex(ring, start + shift + span.first);
        anchor->binding.ref = CQ_ANCHOR;
        if (chain->knots[span.first].smooth && !anchor->corner &&
            !anchor->fixed)
            anchor->tangent = chain->knots[span.first].tangent;
        for (int j = span.first + 1; j < span.last; ++j)
            vertex(ring, start + shift + j)->binding.ref = CQ_PLANNED;
    }
    vertex(ring, start + shift)->binding.ref = CQ_ANCHOR;
    if (!chain->closed)
        vertex(ring, start + chain->length)->binding.ref = CQ_ANCHOR;
}

static int bend(CqTrace *trace, const CqRing *ring, int start)
{
    CqChain *chain = &trace->chain;
    CqPaths *p = &trace->paths;
    int n = chain->length;
    assert(n > 1 && n <= ring->count);
    assert(start >= 0 && start < ring->count);
    if (p->curve_count >= trace->extent.curves)
        return CQ_GEOMETRY;
    CqCurve *c = p->curves + p->curve_count;
    double cost = cq_priv_piece(chain, 0, n, c);
    if (!(cost < DBL_MAX))
        return CQ_GEOMETRY;
    int ref = ++p->curve_count;
    for (int i = 1; i < n; ++i) {
        CqBinding *b = &vertex(ring, start + i)->binding;
        b->ref = ref;
        b->from = node(ring, start);
        b->to = node(ring, start + n);
    }
    return CQ_OK;
}

static void copy_chain_knots(CqChain *chain, const CqRing *ring, int start)
{
    for (int k = 0; k <= chain->length; ++k) {
        const CqKnot *src = vertex(ring, start + k);
        chain->knots[k].point = src->point;
        chain->knots[k].corner = src->corner;
        chain->knots[k].fixed = src->fixed;
        chain->knots[k].tangent = src->tangent;
        chain->knots[k].smooth = src->smooth;
    }
}

static int canonical_shift(const CqChain *chain)
{
    int best = 0;
    for (int k = 1; k < chain->length; ++k) {
        CqPoint p = chain->knots[k].point;
        CqPoint q = chain->knots[best].point;
        if (p.x < q.x || (p.x == q.x && p.y < q.y))
            best = k;
    }
    return best;
}

static int fit(CqTrace *trace, const CqRing *ring)
{
    CqChain *chain = &trace->chain;
    int state = trace->stage == CQ_ROUTE_CUT ? CQ_FREE_NODE : CQ_PLANNED;
    for (int i = 0; i < ring->count; ++i) {
        if (vertex(ring, i)->binding.ref != state)
            continue;
        int first = stop(ring, i, -1, state);
        int last = stop(ring, i, 1, state);
        chain->closed = node(ring, first) == node(ring, last);
        if (last <= first)
            last += ring->count;
        chain->length = last - first;
        assert(chain->length < chain->capacity);
        assert(chain->length >= 2);
        int anchored = vertex(ring, first)->binding.ref == CQ_ANCHOR;
        copy_chain_knots(chain, ring, first);
        if (state == CQ_FREE_NODE && chain->closed && anchored) {
            chain->knots[0].corner = true;
            chain->knots[chain->length].corner = true;
        }
        int shift = 0;
        if (state == CQ_FREE_NODE && chain->closed && !anchored) {
            shift = canonical_shift(chain);
            if (shift > 0)
                copy_chain_knots(chain, ring, first + shift);
        }
        if (state == CQ_FREE_NODE)
            divide(chain, ring, first, shift);
        else if (bend(trace, ring, first) < 0)
            return CQ_GEOMETRY;
    }
    return CQ_OK;
}

/* Index lines at the endpoint to recover the same segment when the neighboring
   component leaves that vertex in reverse. */
static int line(CqTrace *trace, int a, int b, int *ref)
{
    CqKnot *knots = trace->mesh.knots;
    CqBinding *head = &knots[a].binding;
    CqBinding *tail = &knots[b].binding;
    CqPaths *p = &trace->paths;
    assert(head->ref == CQ_ANCHOR && tail->ref == CQ_ANCHOR);
    assert(a != b);
    for (int i = 0; i < 4; ++i) {
        CqIncoming edge = head->lines[i];
        if (edge.ref && edge.from == b) {
            *ref = -edge.ref;
            return CQ_OK;
        }
    }
    if (p->curve_count >= trace->extent.curves)
        return CQ_GEOMETRY;
    CqPoint x = knots[a].point;
    CqPoint y = knots[b].point;
    p->curves[p->curve_count] = (CqCurve){x, x, y, y, 1};
    *ref = ++p->curve_count;
    for (int i = 0; i < 4; ++i) {
        if (!tail->lines[i].ref) {
            tail->lines[i] = (CqIncoming){a, *ref};
            break;
        }
    }
    return CQ_OK;
}

/* The join between children depends on logical vertices a and b. At a junction
   visited twice, the actual endpoints of the shared curve may differ from that
   pair. */
typedef struct CqStep {
    int a;
    int b;
    int from;
    int to;
    int side;
    int ref;
    int next;
} CqStep;

static int advance(CqTrace *trace, const CqRing *ring, int i, CqStep *s)
{
    int j = i + 1;
    const CqBinding *item = &vertex(ring, j)->binding;
    s->a = node(ring, i);
    assert(ring->knots[s->a].binding.ref == CQ_ANCHOR);
    assert(i >= 0 && i < 2 * ring->count);
    if (item->ref == CQ_ANCHOR) {
        s->side = i % ring->count;
        s->next = j;
        s->b = node(ring, j);
        s->from = s->a;
        s->to = s->b;
        return line(trace, s->a, s->b, &s->ref);
    }
    if (item->ref < 1 || item->ref > trace->paths.curve_count)
        return CQ_GEOMETRY;
    s->side = j % ring->count;
    for (; j < i + ring->count; ++j) {
        if (vertex(ring, j)->binding.ref == CQ_ANCHOR)
            break;
    }
    s->next = j;
    s->b = node(ring, j);
    CqPoint a = trace->paths.curves[item->ref - 1].a;
    CqPoint p = ring->knots[s->a].point;
    int back = fabs(a.x - p.x) > 1e-6f || fabs(a.y - p.y) > 1e-6f;
    s->ref = back ? -item->ref : item->ref;
    s->from = back ? item->to : item->from;
    s->to = back ? item->from : item->to;
    return CQ_OK;
}

static int join(CqTrace *trace, int parent, const CqStep *s, int start)
{
    assert(parent >= 0 && parent < trace->current);
    assert(start >= 0 && start < 2 * trace->extent.edges);
    CqLoop *outer = &trace->paths.loops[parent];
    if (trace->stored >= trace->extent.runs)
        return CQ_GEOMETRY;
    CqRun *run = &trace->runs[trace->stored++];
    *run = (CqRun){.first = s->a,
                   .start = start,
                   .next = outer->first_run,
                   .child = trace->current};
    outer->first_run = trace->stored;
    return CQ_OK;
}

static int follow(CqTrace *trace, const CqRing *ring, CqLoop *loop)
{
    CqPaths *p = &trace->paths;
    assert(ring->count > 0 && ring->count <= trace->extent.longest);
    assert(loop->component < trace->current);
    int origin = 0;
    for (int k = 0; k < ring->count; ++k) {
        if (vertex(ring, origin)->binding.ref == CQ_ANCHOR)
            break;
        origin = ring->count - k - 1;
    }
    if (vertex(ring, origin)->binding.ref != CQ_ANCHOR)
        return CQ_GEOMETRY;
    int start = p->ref_count;
    int count = 0;
    int inside = 0;
    int head = -1;
    CqStep s = {0};
    for (int i = origin; i < origin + ring->count; i = s.next) {
        if (advance(trace, ring, i, &s) < 0)
            return CQ_GEOMETRY;
        assert(s.next > i && s.next <= origin + ring->count);
        if (!count)
            head = s.from;
        int parent = loop->component;
        if (parent >= 0 && cq_priv_inner_side(trace, loop->start + s.side)) {
            if (!inside && join(trace, parent, &s, start + count) < 0)
                return CQ_GEOMETRY;
            CqRun *run = &trace->runs[trace->stored - 1];
            run->last = s.b;
            ++run->count;
            inside = 1;
        } else {
            inside = 0;
        }
        trace->edges[count++] = s.ref;
    }
    /* Export closes the path implicitly. Keep the closing line for rendering
       and polygon formats. */
    int closing = s.to != head;
    if (closing) {
        if (count >= ring->count ||
            line(trace, s.to, head, &trace->edges[count]) < 0)
            return CQ_GEOMETRY;
        ++count;
    }
    assert(count > 0 && count <= ring->count);
    assert(start + count <= loop->start + loop->count);
    (void)memcpy(p->refs + start, trace->edges, (size_t)count * sizeof(int));
    p->ref_count += count;
    loop->start = start;
    loop->count = count;
    loop->closing = closing;
    loop->component = trace->current;
    loop->first_run = 0;
    return CQ_OK;
}

/* The last departure encountered at a junction gives the continuation. Collect
   the children backward, then restore their order. */
static int links(CqTrace *trace, int parent)
{
    CqRun *runs = trace->runs;
    CqKnot *knots = trace->mesh.knots;
    int index = trace->paths.loops[parent].first_run;
    int head = 0;
    for (int i = 0; index && i < trace->stored; ++i) {
        CqRun *run = &runs[index - 1];
        CqBinding *k = &knots[run->first].binding;
        if (k->owner != parent + 1) {
            k->owner = parent + 1;
            k->run = index;
        }
        int next = run->next;
        run->next = head;
        head = index;
        index = next;
    }
    assert(!index);
    index = head;
    for (int i = 0; index && i < trace->stored; ++i) {
        CqRun *run = &runs[index - 1];
        const CqBinding *k = &knots[run->last].binding;
        run->successor = k->owner == parent + 1 ? k->run : 0;
        index = run->next;
    }
    assert(!index);
    return head;
}

static int reverse(CqTrace *trace, CqLoop *hole)
{
    CqPaths *p = &trace->paths;
    int *refs = p->refs + hole->start;
    int n = p->ref_count - hole->start;
    assert(hole->area < 0 && hole->start >= 0);
    assert(n > 0 && n <= p->ref_count);
    for (int i = 0; i < (n + 1) / 2; ++i) {
        int value = refs[i];
        refs[i] = -refs[n - i - 1];
        refs[n - i - 1] = -value;
    }
    CqPoint a = cq_priv_curve(p, refs[n - 1]).d;
    CqPoint b = cq_priv_curve(p, refs[0]).a;
    if (a.x != b.x || a.y != b.y) {
        int capacity = 2 * trace->extent.edges + trace->extent.extra;
        if (p->ref_count >= capacity || p->curve_count >= trace->extent.curves)
            return CQ_GEOMETRY;
        p->curves[p->curve_count] = (CqCurve){a, a, b, b, 1};
        p->refs[p->ref_count++] = ++p->curve_count;
        hole->closing = 1;
    }
    hole->count = n + hole->closing;
    return CQ_OK;
}

static int hole_init(CqTrace *trace, CqLoop *hole, int index, int parent)
{
    CqPaths *p = &trace->paths;
    int color = p->loops[parent].color;
    int capacity = 2 * trace->extent.edges + trace->extent.extra;
    *hole =
        (CqLoop){.start = p->ref_count, .component = parent, .color = color};
    for (int i = 0; index && i < trace->stored; ++i) {
        CqRun *run = &trace->runs[index - 1];
        if (!run->successor)
            break;
        if (run->count > capacity - p->ref_count)
            return CQ_GEOMETRY;
        assert(run->start >= 0 && run->count > 0);
        assert(run->start + run->count <= hole->start);
        (void)memcpy(p->refs + p->ref_count, p->refs + run->start,
                     (size_t)run->count * sizeof(int));
        p->ref_count += run->count;
        hole->area -= trace->queue[run->child];
        trace->queue[run->child] = 0;
        index = run->successor;
        run->successor = 0;
    }
    /* A hole split into pieces may have no pixels of its own. The sign still
       distinguishes its subpaths. */
    if (hole->area == 0)
        hole->area = -1;
    return reverse(trace, hole);
}

static int publish(CqTrace *trace)
{
    CqPaths *p = &trace->paths;
    int size = trace->extent.outlines + trace->extent.extra;
    int end = size;
    p->components = trace->mesh.ring_count;
    assert(p->components > 0 && p->components <= size);
    assert(p->loop_count == 0 && p->ref_count > 0);
    /* Write groups from the end to preserve outer contours still awaiting their
       holes. */
    for (int i = p->components - 1; i >= 0; --i) {
        CqLoop parent = p->loops[i];
        int index = links(trace, i);
        int stop_at = end;
        for (int j = 0; index && j < trace->stored; ++j) {
            const CqRun *run = &trace->runs[index - 1];
            if (run->successor) {
                if (end <= i + 1)
                    return CQ_GEOMETRY;
                CqLoop *hole = &p->loops[--end];
                if (hole_init(trace, hole, index, i) < 0)
                    return CQ_GEOMETRY;
                parent.area -= hole->area;
            }
            index = run->next;
        }
        for (int a = end, b = stop_at - 1; a < b; ++a, --b) {
            CqLoop tmp = p->loops[a];
            p->loops[a] = p->loops[b];
            p->loops[b] = tmp;
        }
        p->loops[--end] = parent;
    }
    p->loop_count = size - end;
    if (end)
        (void)memmove(p->loops, p->loops + end,
                      (size_t)p->loop_count * sizeof(*p->loops));
    for (int i = 0; i < p->loop_count; ++i)
        p->first[p->loops[i].color] = i;
    trace->cursor = trace->drawing->width * trace->drawing->height;
    return CQ_OK;
}

int cq_priv_route_step(CqTrace *trace)
{
    assert(trace->stage >= CQ_ROUTE_INIT && trace->stage <= CQ_ROUTE_HOLES);
    if (trace->stage == CQ_ROUTE_INIT)
        bindings_init(trace);
    if (trace->stage == CQ_ROUTE_HOLES)
        return publish(trace);
    int size = trace->mesh.ring_count;
    int budget = 8192;
    CqPaths *p = &trace->paths;
    assert(size > 0 && size <= trace->extent.outlines);
    assert(trace->current >= 0 && trace->current < size);
    for (int i = trace->current; i < size && budget > 0; ++i) {
        CqLoop *loop = &p->loops[i];
        CqRing ring = {trace->mesh.knots, p->refs + loop->start,
                       loop->count - loop->omitted};
        int status = trace->stage == CQ_ROUTE_RINGS ?
                         follow(trace, &ring, loop) :
                         fit(trace, &ring);
        if (status < 0)
            return status;
        budget -= ring.count;
        ++trace->current;
    }
    int n = trace->drawing->width * trace->drawing->height;
    int done = (trace->stage - CQ_ROUTE_CUT) * size + trace->current;
    trace->cursor = (int)((long long)n * done / (3 * size + 1));
    if (trace->current == size) {
        ++trace->stage;
        trace->current = 0;
    }
    return 1;
}
