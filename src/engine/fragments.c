#include "fragments.h"

#include <assert.h>
#include <math.h>
#include <stdlib.h>

#include "mesh.h"

typedef struct CqSplit {
    CqPoint a;
    CqPoint step;
    int ring;
    int edge;
    float rotation;
} CqSplit;

static int differs(const CqFragments *f, int pixel)
{
    const CqDrawing *d = f->drawing;
    uint32_t base = cq_priv_ink(d, d->labels[pixel]);
    return base != cq_priv_project(f->image, pixel, d->background);
}

/* The initial ring covers vertex neighbors and long frame sides. A vertex may
   later move outside that ring. */
static int mark(CqFragments *f, const CqMesh *mesh)
{
    int w = f->drawing->width;
    int h = f->drawing->height;
    int n = w * h;
    f->map = cq_priv_array_alloc(n, sizeof(*f->map));
    if (!f->map)
        return CQ_MEMORY;
    for (int i = 0; i < mesh->count; ++i) {
        int x = (int)mesh->knots[i].grid.x;
        int y = (int)mesh->knots[i].grid.y;
        for (int j = 0; j < 4; ++j) {
            int u = x - j % 2;
            int v = y - j / 2;
            if (u >= 0 && u < w && v >= 0 && v < h)
                f->map[v * w + u] = 1;
        }
    }
    for (int i = 0; i < n; ++i) {
        if (f->map[i] || i < w || i >= n - w || i % w == 0 || i % w == w - 1)
            f->map[i] = ++f->count;
        else
            f->fixed_count += differs(f, i);
    }
    if (f->fixed_count) {
        f->fixed = cq_priv_array_alloc(f->fixed_count, sizeof(*f->fixed));
        if (!f->fixed)
            return CQ_MEMORY;
    }
    return CQ_OK;
}

static double measure(const CqFragments *f, int i, CqSite *site)
{
    const CqDrawing *d = f->drawing;
    uint32_t base = cq_priv_ink(d, d->labels[i]);
    uint32_t dest = cq_priv_project(f->image, i, d->background);
    if (!site && base == dest)
        return 0;
    CqTint target = cq_priv_normalized(dest);
    double loss = 0;
    for (int j = 0; j < 4; ++j) {
        double v = cq_priv_component(base, j) - target.channel[j];
        loss += v * v;
    }
    if (site) {
        int w = d->width;
        *site = (CqSite){i, i % w, i / w, -1, target, loss, loss, 0, 0};
    }
    return loss;
}

/* Partial sums of fixed errors would change rounding and the descent step. Keep
   nonzero terms in scan order. */
static void samples(CqFragments *f)
{
    int begin = 0;
    int end = 0;
    int n = f->drawing->width * f->drawing->height;
    assert(f->count > 0 && f->count <= n);
    assert(f->map && f->sites);
    for (int i = 0; i < n; ++i) {
        if (f->map[i]) {
            CqSite *site = &f->sites[f->map[i] - 1];
            (void)measure(f, i, site);
            site->begin = begin;
            site->end = end;
            begin = end;
        } else {
            double loss = measure(f, i, NULL);
            if (loss > 0) {
                assert(end < f->fixed_count);
                f->fixed[end++] = loss;
            }
        }
    }
    assert(begin == end && end == f->fixed_count);
}

int cq_priv_fragments_init(CqFragments *f, const CqMesh *mesh,
                           const CqDrawing *d, const CqImage *image)
{
    assert(d->width == image->width && d->height == image->height);
    assert(mesh->used >= 4 && mesh->used <= 2 * CQ_EDGES);
    int frame = 2 * (d->width + d->height);
    int limit = 7 * mesh->used + 2 * frame + 64;
    if (limit > 8388608)
        return CQ_LIMIT;
    *f = (CqFragments){.drawing = d, .image = image, .capacity = limit};
    int status = mark(f, mesh);
    if (status < 0)
        return status;
    int n = d->width * d->height;
    f->slots = f->count + mesh->count + 256;
    if (f->slots > n)
        f->slots = n;
    f->cuts = cq_priv_array_alloc(limit, sizeof(*f->cuts));
    f->sites = cq_priv_array_alloc(f->slots, sizeof(*f->sites));
    f->paint = cq_priv_array_alloc(mesh->ring_count, sizeof(*f->paint));
    if (!f->cuts || !f->sites || !f->paint)
        return CQ_MEMORY;
    for (int i = 0; i < mesh->ring_count; ++i) {
        int label = mesh->rings[i].color;
        assert(label >= 0 && label < d->count);
        uint32_t color = cq_priv_ink(d, label);
        f->paint[i].color = cq_priv_normalized(color);
    }
    samples(f);
    return CQ_OK;
}

void cq_priv_fragments_uninit(CqFragments *f)
{
    free(f->cuts);
    free(f->sites);
    free(f->map);
    free(f->fixed);
    free(f->paint);
    *f = (CqFragments){0};
}

/* Compute the perimeter position before rounding the point. Two cuts near a
   corner can have identical single precision coordinates while enclosing
   distinct arcs. */
static float position(CqPoint p, int flags, int x, int y)
{
    if (flags & CQ_ON_X)
        return (float)(p.x == x ? 4 - (p.y - y) : 1 + (p.y - y));
    if (flags & CQ_ON_Y)
        return (float)(p.y == y ? p.x - x : 3 - (p.x - x));
    return -1;
}

/* One circular list per pixel preserves contour order. A negative index encodes
   the tail of a site absent from the table. */
static void emit(CqFragments *f, const CqSplit *s, CqPoint p, int flags, int x,
                 int y)
{
    if (x < 0 || y < 0 || x >= f->drawing->width || y >= f->drawing->height)
        return;
    int pixel = y * f->drawing->width + x;
    int id = f->map[pixel];
    assert(id <= f->count && id >= -f->used);
    int tail = id > 0 ? f->sites[id - 1].tail : -id - 1;
    int i = f->used++;
    assert(i >= 0 && i < f->capacity);
    assert(tail >= -1 && tail < i);
    int head = i;
    if (tail >= 0) {
        head = f->cuts[tail].next;
        f->cuts[tail].next = i;
    }
    int event = s->edge * CQ_CUT_CODES + flags;
    f->cuts[i] = (CqCut){.x = (float)p.x,
                         .y = (float)p.y,
                         .position = position(p, flags, x, y),
                         .rotation = s->rotation,
                         .event = event,
                         .ring = s->ring,
                         .next = head};
    if (id > 0) {
        f->sites[id - 1].tail = i;
    } else {
        f->map[pixel] = -1 - i;
        if (!id)
            ++f->added;
    }
}

static void endpoint(CqFragments *f, const CqSplit *s, CqPoint p, int end)
{
    int x = (int)floor(p.x);
    int y = (int)floor(p.y);
    int flags = (x == p.x ? CQ_ON_X : 0) | (y == p.y ? CQ_ON_Y : 0);
    if (end && !flags)
        return;
    if ((flags & CQ_ON_X) && (end ? s->step.x > 0 : s->step.x < 0))
        --x;
    if ((flags & CQ_ON_Y) && (end ? s->step.y > 0 : s->step.y < 0))
        --y;
    emit(f, s, p, flags | (end ? CQ_AT_END : 0), x, y);
}

static void crossing(CqFragments *f, const CqSplit *s, CqPoint p)
{
    int x = (int)floor(p.x);
    int y = (int)floor(p.y);
    int flags = (x == p.x ? CQ_ON_X : 0) | (y == p.y ? CQ_ON_Y : 0);
    assert(flags != 0);
    assert(f->used <= f->capacity - 4);
    emit(f, s, p, flags, x, y);
    if (flags & CQ_ON_X)
        emit(f, s, p, flags, x - 1, y);
    if (flags & CQ_ON_Y)
        emit(f, s, p, flags, x, y - 1);
    if (flags == CQ_ON_BOTH)
        emit(f, s, p, flags, x - 1, y - 1);
}

static int beyond(double x, double step)
{
    if (step < 0)
        return (int)ceil(x) - 1;
    return (int)floor(x) + 1;
}

/* Use two increasing parameter sequences, one for each family of lines. A grid
   corner crossing belongs to all four pixels. */
static int segment(CqFragments *f, const CqSplit *s, CqPoint b)
{
    CqPoint a = s->a;
    CqPoint v = s->step;
    int x = beyond(a.x, v.x);
    int y = beyond(a.y, v.y);
    if (f->used > f->capacity - 2)
        return CQ_LIMIT;
    endpoint(f, s, a, 0);
    /* The endpoint function handles endpoints exactly on the grid. A segment
       inside one pixel needs no division. */
    int across = v.x < 0 ? x > b.x : x < b.x;
    int down = v.y < 0 ? y > b.y : y < b.y;
    if (!across && !down) {
        endpoint(f, s, b, 1);
        return CQ_OK;
    }
    int steps = abs((int)b.x - (int)a.x) + abs((int)b.y - (int)a.y) + 2;
    for (int i = 0; i < steps; ++i) {
        double tx = across ? (x - a.x) / v.x : 2;
        double ty = down ? (y - a.y) / v.y : 2;
        if (tx >= 1 && ty >= 1)
            break;
        if (f->used > f->capacity - 5)
            return CQ_LIMIT;
        CqPoint p = ty <= tx ? (CqPoint){a.x + ty * v.x, y} :
                               (CqPoint){x, a.y + tx * v.y};
        crossing(f, s, p);
        if (p.x == x) {
            x += v.x < 0 ? -1 : 1;
            across = v.x < 0 ? x > b.x : x < b.x;
        }
        if (p.y == y) {
            y += v.y < 0 ? -1 : 1;
            down = v.y < 0 ? y > b.y : y < b.y;
        }
        if (!across && !down)
            break;
    }
    endpoint(f, s, b, 1);
    return CQ_OK;
}

static CqPoint vertex(const CqMesh *mesh, int id)
{
    int index = id > 0 ? id - 1 : -id - 1;
    return mesh->knots[index].point;
}

static double angle_change(double angle, double previous)
{
    const double pi = 3.141592653589793;
    double change = angle - previous;
    if (change > pi)
        change -= 2 * pi;
    if (change < -pi)
        change += 2 * pi;
    return change;
}

static int contour(CqFragments *f, const CqMesh *mesh, int index)
{
    const CqLoop *ring = &mesh->rings[index];
    const int *ids = mesh->ids + ring->start;
    double first = 0;
    double previous = 0;
    double rotation = 0;
    CqPoint a = vertex(mesh, ids[0]);
    assert(ring->count >= 4);
    assert(ring->start + ring->count <= mesh->used);
    /* Gather positions before splitting edges to avoid rereading the scattered
       mesh between pixel accesses. */
    enum { CQ_BLOCK = 32 };
    CqPoint points[CQ_BLOCK];
    for (int i = 0; i < ring->count; i += CQ_BLOCK) {
        int count = ring->count - i;
        if (count > CQ_BLOCK)
            count = CQ_BLOCK;
        for (int j = 0; j < count; ++j) {
            int k = i + j + 1;
            points[j] = vertex(mesh, ids[k == ring->count ? 0 : k]);
        }
        for (int j = 0; j < count; ++j) {
            CqPoint b = points[j];
            CqPoint v = cq_priv_minus(b, a);
            double angle = atan2(v.y, v.x);
            if (i + j)
                rotation += angle_change(angle, previous);
            else
                first = angle;
            CqSplit cut = {a, v, index, i + j, (float)rotation};
            int status = segment(f, &cut, b);
            if (status < 0)
                return status;
            previous = angle;
            a = b;
        }
    }
    rotation += angle_change(first, previous);
    f->paint[index].suspect = fabs(rotation - 6.283185307179586) > 0.001;
    return CQ_OK;
}

/* The next site is already integrated. Split its fixed error interval by
   removing the error of the newly active pixel. Active row edges keep the scan
   within one row. */
static void divide(const CqFragments *f, CqSite *site, CqSite *next)
{
    assert(site->pixel < next->pixel);
    assert(next->pixel - site->pixel < f->drawing->width);
    int start = next->end;
    for (int i = site->pixel + 1; i < next->pixel; ++i)
        start -= differs(f, i);
    site->begin = next->begin;
    site->end = start - (site->loss > 0);
    next->begin = start;
    assert(site->begin <= site->end);
}

/* Insert new pixels in reverse to preserve cached measurements. Only split
   intervals change their sums. */
static int extend(CqFragments *f, int status)
{
    int n = f->drawing->width * f->drawing->height;
    int out = f->count + f->added;
    assert(out <= n && f->added > 0);
    assert(f->count <= f->slots && f->slots <= n);
    if (out > f->slots)
        status = CQ_LIMIT;
    if (status == CQ_OK)
        f->count = out;
    for (int i = n - 1; i >= 0 && f->added; --i) {
        int id = f->map[i];
        if (!id)
            continue;
        if (status < 0) {
            if (id < 0) {
                f->map[i] = 0;
                --f->added;
            }
            continue;
        }
        f->map[i] = out;
        CqSite *site = &f->sites[--out];
        if (id > 0) {
            *site = f->sites[id - 1];
            continue;
        }
        assert(out + 1 < f->count);
        (void)measure(f, i, site);
        site->tail = -id - 1;
        divide(f, site, site + 1);
        --f->added;
    }
    assert(!f->added);
    return status;
}

int cq_priv_split(CqFragments *f, const CqMesh *mesh)
{
    assert(f->map && f->sites && f->cuts);
    assert(mesh->knots && mesh->ring_count > 0);
    for (int i = 0; i < f->count; ++i)
        f->sites[i].tail = -1;
    f->used = 0;
    int status = CQ_OK;
    for (int i = 0; i < mesh->ring_count; ++i) {
        status = contour(f, mesh, i);
        if (status < 0)
            break;
    }
    return f->added ? extend(f, status) : status;
}
