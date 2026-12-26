#include "shadow.h"

#include <assert.h>
#include <float.h>

#include "color.h"

enum { CQ_LEVELS = 25 };

typedef struct CqHeap {
    const CqPartition *part;
    const CqRemoval *cases;
    CqEdge *items;
    int count;
} CqHeap;

static void neighbors(const CqImage *image, int i, int *out)
{
    int w = image->width;
    int n = w * image->height;
    out[0] = i % w ? i - 1 : -1;
    out[1] = i % w < w - 1 ? i + 1 : -1;
    out[2] = i >= w ? i - w : -1;
    out[3] = i + w < n ? i + w : -1;
}

static CqEdge best(const CqHeap *h, int pixel)
{
    const CqImage *image = h->part->image;
    CqEdge result = {pixel, -1, FLT_MAX};
    int around[4];
    neighbors(image, pixel, around);
    CqTint color = cq_priv_oklab_pixel(image->pixels[pixel]);
    for (int j = 0; j < 4; ++j) {
        if (around[j] < 0)
            continue;
        int other = h->part->labels[around[j]];
        if (other < 0 || h->cases[other].flagged)
            continue;
        CqTint v = cq_priv_oklab_pixel(image->pixels[around[j]]);
        float cost = cq_priv_tint_dist(color, v);
        assert(cost >= 0 && cost <= 8);
        if (cost < result.cost)
            result = (CqEdge){pixel, other, cost};
    }
    return result;
}

static int before(CqEdge a, CqEdge b)
{
    return a.cost < b.cost || (a.cost == b.cost && a.pixel < b.pixel);
}

/* Negative indices form an inverse table during a trial. Each pixel has at most
   one entry even where four regions meet. */
static void place(CqHeap *h, int index, CqEdge e)
{
    assert(index >= 0 && index < h->count);
    assert(e.pixel >= 0 && e.pixel < CQ_PIXELS);
    h->items[index] = e;
    h->part->labels[e.pixel] = -index - 1;
}

static void down(CqHeap *h, int index, CqEdge e)
{
    for (int step = 0; step < CQ_LEVELS; ++step) {
        int child = 2 * index + 1;
        if (child >= h->count)
            break;
        if (child + 1 < h->count &&
            before(h->items[child + 1], h->items[child]))
            ++child;
        if (!before(h->items[child], e))
            break;
        place(h, index, h->items[child]);
        index = child;
    }
    place(h, index, e);
}

static void relax(CqHeap *h, int pixel)
{
    if (pixel < 0 || h->part->labels[pixel] >= 0)
        return;
    int pos = -h->part->labels[pixel] - 1;
    assert(pos < h->count && h->items[pos].pixel == pixel);
    CqEdge e = best(h, pixel);
    assert(e.cost <= h->items[pos].cost);
    for (int step = 0; pos && step < CQ_LEVELS; ++step) {
        int parent = (pos - 1) / 2;
        if (!before(e, h->items[parent]))
            break;
        place(h, pos, h->items[parent]);
        pos = parent;
    }
    place(h, pos, e);
}

void cq_priv_restore(const CqRefine *r, int id)
{
    int pixel = r->groups[id].first;
    int count = r->part->regions[id].count;
    for (int j = 0; j < count; ++j) {
        assert(pixel >= 0);
        r->part->labels[pixel] = id;
        pixel = r->next[pixel];
    }
    assert(pixel < 0);
}

int cq_priv_flood(const CqRefine *r, const CqRemoval *cases, CqEdge *queue,
                  int id)
{
    assert(r && r->part && cases && queue);
    assert(id >= 0 && id < r->part->count && cases[id].flagged);
    int count = r->part->regions[id].count;
    CqHeap h = {r->part, cases, queue, count};
    int pixel = r->groups[id].first;
    for (int j = 0; j < count; ++j) {
        assert(pixel >= 0 && r->part->labels[pixel] == id);
        place(&h, j, best(&h, pixel));
        pixel = r->next[pixel];
    }
    for (int j = count / 2 - 1; j >= 0; --j)
        down(&h, j, queue[j]);
    for (int j = 0; j < count; ++j) {
        CqEdge e = queue[0];
        if (e.target < 0) {
            cq_priv_restore(r, id);
            return 0;
        }
        r->part->labels[e.pixel] = e.target;
        --h.count;
        if (h.count) {
            down(&h, 0, queue[h.count]);
            int around[4];
            neighbors(r->part->image, e.pixel, around);
            for (int k = 0; k < 4; ++k)
                relax(&h, around[k]);
        }
    }
    assert(h.count == 0);
    return 1;
}
