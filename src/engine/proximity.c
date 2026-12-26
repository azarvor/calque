#include "mesh.h"

#include <assert.h>
#include <stdlib.h>

enum { CQ_DEPTH = 64, CQ_SHELLS = 12, CQ_TIES = 32 };

typedef struct CqNode {
    double plane;
    int axis;
    int middle;
    int entry;
    int rank;
} CqNode;

typedef struct CqBox {
    double low[2];
    double high[2];
    int first;
    int end;
    int node;
} CqBox;

/* Curve storage is available during initialization. Each edge can belong to two
   contours. */
_Static_assert(2 * sizeof(CqNode) <= sizeof(CqCurve),
               "two partition nodes must fit in one Curve");
_Static_assert(_Alignof(CqNode) <= _Alignof(CqCurve),
               "Curve must meet the alignment of Node");

static CqPoint location(const CqMesh *mesh, const CqNode *slot)
{
    int k = abs(mesh->ids[slot->entry]) - 1;
    return mesh->knots[k].grid;
}

static double coordinate(CqPoint p, int axis)
{
    return axis ? p.y : p.x;
}

static int separate(const CqMesh *mesh, CqNode *tree, int lo, int hi, int axis,
                    double bound)
{
    int last = hi - 1;
    assert(lo >= 0 && lo <= hi && hi <= mesh->used);
    assert(axis == 0 || axis == 1);
    for (int i = lo; i <= last; ++i) {
        if (coordinate(location(mesh, tree + i), axis) < bound)
            continue;
        for (; last > i; --last) {
            if (coordinate(location(mesh, tree + last), axis) < bound)
                break;
        }
        if (last == i)
            return i;
        int swap = tree[i].entry;
        tree[i].entry = tree[last].entry;
        tree[last].entry = swap;
        --last;
    }
    return last + 1;
}

/* Split the long side in half. For near ties choose the axis with greater point
   dispersion. */
static void divide(const CqMesh *mesh, CqNode *tree, const CqBox *b)
{
    CqPoint low = location(mesh, tree + b->first);
    CqPoint high = low;
    assert(b->end - b->first >= 2 && b->end <= mesh->used);
    assert(b->node >= 0 && b->node < mesh->used - 1);
    for (int i = b->first + 1; i < b->end; ++i) {
        CqPoint p = location(mesh, tree + i);
        low.x = fmin(low.x, p.x);
        low.y = fmin(low.y, p.y);
        high.x = fmax(high.x, p.x);
        high.y = fmax(high.y, p.y);
    }
    double w = b->high[0] - b->low[0];
    double h = b->high[1] - b->low[1];
    double limit = 0.999 * fmax(w, h);
    int axis = w < limit || (h >= limit && high.y - low.y > high.x - low.x);
    double middle = (b->low[axis] + b->high[axis]) * 0.5;
    double min = coordinate(low, axis);
    double max = coordinate(high, axis);
    double cut = fmin(max, fmax(min, middle));
    int first = separate(mesh, tree, b->first, b->end, axis, cut);
    int end = separate(mesh, tree, first, b->end, axis, floor(cut) + 1);
    int split = b->first + (b->end - b->first) / 2;
    if (middle < min)
        split = b->first + 1;
    else if (middle > max)
        split = b->end - 1;
    else if (split < first)
        split = first;
    else if (split > end)
        split = end;
    assert(split > b->first && split < b->end);
    tree[b->node].axis = axis;
    tree[b->node].plane = cut;
    tree[b->node].middle = split;
}

static int build(const CqMesh *mesh, CqNode *tree)
{
    int n = mesh->used;
    for (int i = 0; i < n; ++i)
        tree[i].entry = i;
    CqBox stack[CQ_DEPTH];
    stack[0] = (CqBox){.high = {mesh->width, mesh->height}, .end = n};
    int used = 1;
    /* A subtree of m leaves occupies m - 1 slots. Stack only boxes with at
       least two occurrences. */
    for (int i = 0; used && i < n - 1; ++i) {
        CqBox b = stack[--used];
        divide(mesh, tree, &b);
        const CqNode *node = tree + b.node;
        if (used > CQ_DEPTH - 2)
            return CQ_LIMIT;
        if (node->middle + 1 < b.end) {
            CqBox right = b;
            right.low[node->axis] = node->plane;
            right.first = node->middle;
            right.node += node->middle - b.first;
            stack[used++] = right;
        }
        if (b.first + 1 < node->middle) {
            b.high[node->axis] = node->plane;
            b.end = node->middle;
            ++b.node;
            stack[used++] = b;
        }
    }
    assert(!used && n >= 4);
    for (int i = 0; i < n; ++i)
        tree[tree[i].entry].rank = i;
    return CQ_OK;
}

/* For equal distances keep the first leaves encountered on the query side. Only
   their relative rank matters. */
static int priority(const CqNode *tree, int n, int entry, CqPoint p)
{
    int position = tree[entry].rank;
    int order = 0;
    int lo = 0;
    int hi = n;
    int index = 0;
    for (int i = 0; hi - lo > 1 && i < CQ_DEPTH; ++i) {
        const CqNode *node = tree + index;
        int mid = node->middle;
        int right = coordinate(p, node->axis) >= node->plane;
        assert(lo < mid && mid < hi);
        assert(position >= lo && position < hi);
        if (position < mid) {
            if (right)
                order += hi - mid;
            ++index;
            hi = mid;
        } else {
            if (!right)
                order += mid - lo;
            index += mid - lo;
            lo = mid;
        }
    }
    assert(hi == lo + 1 && order < n);
    return order;
}

static uint32_t select_ties(const CqNode *tree, int total, CqPoint p,
                            const int *entries, int n, int need)
{
    int rank[CQ_TIES];
    assert(n > 0 && n <= CQ_TIES);
    assert(need > 0 && need < n);
    for (int i = 0; i < n; ++i)
        rank[i] = priority(tree, total, entries[i], p);
    uint32_t mask = 0;
    for (int i = 0; i < n; ++i) {
        int earlier = 0;
        for (int j = 0; j < n; ++j)
            earlier += rank[j] < rank[i];
        if (earlier < need)
            mask |= UINT32_C(1) << i;
    }
    return mask;
}

/* The grid has twelve distinct nonzero distances under five. Each distance has
   at most eight positions with four starts each. */
static int shell(const CqMesh *mesh, CqPoint p, int index, int *out)
{
    static const int offsets[CQ_SHELLS][2] = {{1, 0}, {1, 1}, {2, 0}, {2, 1},
                                              {2, 2}, {3, 0}, {3, 1}, {3, 2},
                                              {4, 0}, {4, 1}, {3, 3}, {4, 2}};
    int dx = offsets[index][0];
    int dy = offsets[index][1];
    int size = !dy || dx == dy ? 4 : 8;
    int count = 0;
    for (int j = 0; j < size; ++j) {
        int x = (int)p.x + dx;
        int y = (int)p.y + dy;
        int save = dx;
        dx = j == 3 ? dy : -dy;
        dy = save;
        if (x < 0 || x > mesh->width || y < 0 || y > mesh->height)
            continue;
        int k = mesh->vertices[y * (mesh->width + 1) + x] - 1;
        if (k < 0)
            continue;
        int head = mesh->incidents[k].head;
        for (int i = 0; head && i < 4; ++i) {
            assert(count < CQ_TIES && head <= mesh->used);
            out[count++] = head - 1;
            head = mesh->incidents[head - 1].next;
        }
    }
    return count;
}

static int cutoff(CqMesh *mesh, int start, CqNode *tree, int *built)
{
    CqIncident *info = &mesh->incidents[start];
    CqPoint p = mesh->knots[start].grid;
    int left = mesh->count < CQ_NEAREST ? mesh->count : CQ_NEAREST;
    int head = info->head;
    assert(head > 0 && head <= mesh->used);
    assert(p.x >= 0 && p.x <= mesh->width && p.y >= 0 && p.y <= mesh->height);
    for (int i = 0; head && i < 4; ++i) {
        head = mesh->incidents[head - 1].next;
        --left;
    }
    int entries[CQ_TIES];
    for (int i = 0; i < CQ_SHELLS && left > 0; ++i) {
        int n = shell(mesh, p, i, entries);
        if (n <= left) {
            info->last = i + 1;
            left -= n;
            continue;
        }
        if (!*built) {
            int status = build(mesh, tree);
            if (status < 0)
                return status;
            *built = 1;
        }
        info->included = select_ties(tree, mesh->used, p, entries, n, left);
        break;
    }
    return CQ_OK;
}

/* Vertices move while neighborhoods use the original grid. Keep useful offsets
   in the curve buffer after releasing the partition tree. */
static void remember(CqMesh *mesh, CqNeighborhood *all)
{
    assert(mesh->count > 0 && mesh->incidents);
    assert(mesh->width > 0 && mesh->height > 0);
    for (int i = 0; i < 81; ++i)
        mesh->offset[i] = (i / 9 - 4) * (mesh->width + 1) + i % 9 - 4;
    for (int k = 0; k < mesh->count; ++k) {
        CqNeighborhood *group = all + k;
        CqPoint p = mesh->knots[k].grid;
        int entries[CQ_NEAREST];
        int n = 0;
        for (int j = 0; j < mesh->incidents[k].last; ++j)
            n += shell(mesh, p, j, entries + n);
        int previous = -1;
        group->count = 0;
        for (int i = 0; i < n; ++i) {
            int id = abs(mesh->ids[entries[i]]) - 1;
            if (id == previous)
                continue;
            CqPoint d = cq_priv_minus(mesh->knots[id].grid, p);
            int index = 9 * ((int)d.y + 4) + (int)d.x + 4;
            assert(index >= 0 && index < 81 && group->count < CQ_NEAREST - 1);
            group->offsets[group->count++] = (unsigned char)index;
            previous = id;
        }
    }
    mesh->neighbors = all;
}

int cq_priv_contacts_init(CqMesh *mesh, void *storage)
{
    assert(mesh->used >= mesh->count && mesh->used <= 2 * CQ_EDGES);
    assert(mesh->vertices && storage && mesh->ring_count > 0 &&
           !mesh->incidents);
    CqIncident *table = cq_priv_array_alloc(mesh->used, sizeof(*table));
    if (!table)
        return CQ_MEMORY;
    for (int i = mesh->ring_count - 1; i >= 0; --i) {
        const CqLoop *loop = &mesh->rings[i];
        for (int j = loop->count - 1; j >= 0; --j) {
            int entry = loop->start + j;
            int k = abs(mesh->ids[entry]) - 1;
            table[entry].ring = i;
            table[entry].next = table[k].head;
            table[k].head = entry + 1;
        }
    }
    mesh->incidents = table;
    int built = 0;
    for (int i = 0; i < mesh->count; ++i) {
        int status = cutoff(mesh, i, storage, &built);
        if (status < 0)
            return status;
    }
    _Static_assert(sizeof(CqNeighborhood) <= sizeof(CqCurve),
                   "a neighborhood must fit in one Curve");
    if (mesh->count <= mesh->edges + 2 * (mesh->width + mesh->height))
        remember(mesh, storage);
    return CQ_OK;
}

static int cached(const CqMesh *mesh, CqPoint p, int start, int *out)
{
    const CqNeighborhood *group = &mesh->neighbors[start];
    int row = mesh->width + 1;
    int center = (int)p.y * row + (int)p.x;
    int count = 0;
    assert(group->count < CQ_NEAREST);
    assert(center >= 0 && center < row * (mesh->height + 1));
    for (int i = 0; i < group->count; ++i) {
        int spot = center + mesh->offset[group->offsets[i]];
        int k = mesh->vertices[spot] - 1;
        int head = mesh->incidents[k].head;
        for (int j = 0; head && j < 4; ++j) {
            assert(count < CQ_NEAREST - 1);
            out[count++] = head - 1;
            head = mesh->incidents[head - 1].next;
        }
    }
    return count;
}

int cq_priv_contact_list(const CqMesh *mesh, int start, int *entries)
{
    const CqIncident *info = &mesh->incidents[start];
    CqPoint p = mesh->knots[start].grid;
    int count = 0;
    assert(info->last >= 0 && info->last <= CQ_SHELLS);
    assert(info->last < CQ_SHELLS || !info->included);
    if (mesh->neighbors) {
        count = cached(mesh, p, start, entries);
    } else {
        for (int i = 0; i < info->last; ++i)
            count += shell(mesh, p, i, entries + count);
    }
    if (info->included) {
        int ties[CQ_TIES];
        int n = shell(mesh, p, info->last, ties);
        for (int i = 0; i < n; ++i) {
            if (info->included & (UINT32_C(1) << i))
                entries[count++] = ties[i];
        }
    }
    assert(count < CQ_NEAREST);
    return count;
}
