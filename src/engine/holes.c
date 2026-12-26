#include "boundary.h"

#include <assert.h>
#include <string.h>

/* The arc table becomes available after fitting the last boundary. A simple
   start cannot join two holes. */
typedef struct CqStart {
    int ref;
    int other;
    int offset;
} CqStart;

_Static_assert(sizeof(CqStart) <= sizeof(CqArc), "Start must fit in an Arc");
_Static_assert(_Alignof(CqStart) <= _Alignof(CqArc),
               "Start must fit the alignment of Arc");

static int capacity(const CqTrace *trace)
{
    int size = 2 * trace->paths.components + 1;
    return size < trace->extent.arcs ? size : trace->extent.arcs;
}

static CqStart *lookup(CqTrace *trace, int ref)
{
    CqStart *table = (void *)trace->arcs;
    CqPoint a = cq_priv_curve_start(&trace->paths, ref);
    uint32_t x = (uint32_t)fmin(UINT32_MAX, fabs(a.x) * 64);
    uint32_t y = (uint32_t)fmin(UINT32_MAX, fabs(a.y) * 64);
    uint32_t key = x * 0x9e3779b1u + y * 0x85ebca77u;
    unsigned size = (unsigned)capacity(trace);
    assert(size && size <= 2 * CQ_EDGES);
    unsigned first = (key ^ (key >> 16)) % size;
    for (unsigned j = 0; j < size && j < 256; ++j) {
        CqStart *s = &table[(first + j) % size];
        if (!s->ref)
            return s;
        CqPoint b = cq_priv_curve_start(&trace->paths, s->ref);
        if (a.x == b.x && a.y == b.y)
            return s;
    }
    return NULL;
}

static int shared_starts(CqTrace *trace)
{
    CqPaths *p = &trace->paths;
    CqStart *table = (void *)trace->arcs;
    int size = capacity(trace);
    for (int i = 0; i < size; ++i)
        table[i] = (CqStart){0};
    int shared = 0;
    for (int i = 0; i < p->loop_count; ++i) {
        const CqLoop *loop = p->loops + i;
        if (loop->area < 0)
            continue;
        int ref = p->refs[loop->start];
        CqStart *s = lookup(trace, ref);
        if (!s)
            return 0;
        if (s->ref) {
            s->other = 0;
            shared = 1;
        } else {
            *s = (CqStart){ref, -1, 0};
        }
    }
    return shared;
}

static int connect(CqTrace *trace, int first, int end)
{
    CqPaths *p = &trace->paths;
    int matched = 0;
    for (int i = first; i < end; ++i) {
        const CqLoop *loop = p->loops + i;
        for (int j = 0; j < loop->count; ++j) {
            CqStart *s = lookup(trace, p->refs[loop->start + j]);
            if (s && s->ref && s->other >= 0) {
                matched |= s->other >= first && s->other < i;
                s->other = i;
                s->offset = j;
            }
        }
    }
    return matched;
}

/* A component of m pixels shares at least m - 1 internal sides. Its perimeter
   is at most 2m + 2 with at least four exterior edges. The queue and grid index
   suffice for the holes. */
static void stage(CqTrace *trace, const CqLoop *loop, int offset, int used)
{
    int n = trace->drawing->width * trace->drawing->height;
    const int *refs = trace->paths.refs + loop->start;
    assert(offset >= 0 && offset < loop->count);
    assert(used >= 0 && used + loop->count <= 2 * n);
    for (int j = 0; j < loop->count; ++j) {
        int ref = refs[(j + offset) % loop->count];
        if (used < n)
            trace->queue[used] = ref;
        else
            trace->mesh.vertices[used - n] = ref;
        ++used;
    }
}

static int join(CqTrace *trace, int first, int end)
{
    CqPaths *p = &trace->paths;
    int n = trace->drawing->width * trace->drawing->height;
    assert(first > 0 && first + 1 < end && end <= p->loop_count);
    if (!connect(trace, first, end))
        return 0;
    const CqLoop *parent = &p->loops[first - 1];
    int start = parent->start + parent->count;
    int used = 0;
    int joined = 0;
    assert(parent->area > 0);
    for (int i = first; i < end; ++i) {
        CqLoop *a = &p->loops[i];
        if (!a->count)
            continue;
        int base = used;
        CqStart *s = lookup(trace, p->refs[a->start]);
        if (s && s->other > i && s->other < end) {
            CqLoop *b = &p->loops[s->other];
            if (b->count) {
                stage(trace, b, s->offset, used);
                used += b->count;
                a->area += b->area;
                b->count = 0;
                ++joined;
            }
        }
        stage(trace, a, 0, used);
        used += a->count;
        a->start = start + base;
        a->count = used - base;
    }
    assert(start + used <= p->ref_count && used <= 2 * n);
    int count = used < n ? used : n;
    (void)memcpy(p->refs + start, trace->queue, (size_t)count * sizeof(int));
    if (used > n)
        (void)memcpy(p->refs + start + n, trace->mesh.vertices,
                     (size_t)(used - n) * sizeof(int));
    return joined;
}

void cq_priv_join_holes(CqTrace *trace)
{
    if (!shared_starts(trace))
        return;
    CqPaths *p = &trace->paths;
    int joined = 0;
    for (int i = 0; i < p->loop_count;) {
        int j = i + 1;
        while (j < p->loop_count && p->loops[j].area < 0)
            ++j;
        if (j > i + 2)
            joined += join(trace, i + 1, j);
        i = j;
    }
    if (!joined)
        return;
    int kept = 0;
    for (int i = 0; i < p->loop_count; ++i) {
        CqLoop loop = p->loops[i];
        if (loop.count) {
            p->first[loop.color] = kept;
            p->loops[kept++] = loop;
        }
    }
    assert(kept + joined == p->loop_count);
    p->loop_count = kept;
}
