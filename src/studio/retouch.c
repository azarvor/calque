#include "studio.h"

#include <assert.h>

#include "color.h"

typedef struct CqArea {
    int count;
    int border;
} CqArea;

/* The wave starts at the head of the queue and the border at the tail. Each
   pixel enters at one end only and recovers its index before tracing. */
static CqArea collect(const CqDrawing *d, CqHistory *h, int pixel, int border)
{
    int w = d->width;
    int n = w * d->height;
    uint32_t color = d->colors[h->buffer[pixel]];
    CqArea a = {1, n};
    h->queue[0] = pixel;
    h->buffer[pixel] = -1;
    for (int j = 0; j < a.count && j < n; ++j) {
        int i = h->queue[j];
        int neighbors[] = {i % w ? i - 1 : -1, i % w + 1 < w ? i + 1 : -1,
                           i - w, i + w};
        for (int k = 0; k < 4; ++k) {
            int p = neighbors[k];
            if (p < 0 || p >= n || h->buffer[p] < 0)
                continue;
            int id = h->buffer[p];
            assert(id < d->count && a.count < a.border);
            if (d->colors[id] == color)
                h->queue[a.count++] = p;
            else if (border)
                h->queue[--a.border] = p;
            else
                continue;
            h->buffer[p] = -1;
        }
    }
    assert(a.count > 0 && a.count <= a.border && a.border <= n);
    for (int i = a.border; i < n; ++i) {
        int p = h->queue[i];
        h->buffer[p] = d->labels[p];
        h->queue[i] = d->labels[p];
    }
    return a;
}

static int greater(const uint32_t *colors, int i, int j)
{
    return colors[i] > colors[j] || (colors[i] == colors[j] && i > j);
}

static void sift(const uint32_t *colors, int *ids, int root, int count)
{
    assert(root >= 0 && root < count);
    assert(count <= CQ_PIXELS);
    int id = ids[root];
    for (int step = 0; root < count / 2 && step < 25; ++step) {
        int child = 2 * root + 1;
        if (child + 1 < count && greater(colors, ids[child + 1], ids[child]))
            ++child;
        if (!greater(colors, ids[child], id))
            break;
        ids[root] = ids[child];
        root = child;
    }
    ids[root] = id;
}

/* Visit adjacent colors in increasing ARGB order. Multiple palette slots can
   share a color. */
static int distinct(const uint32_t *colors, int *ids, int count)
{
    assert(count > 0 && count <= CQ_PIXELS);
    for (int i = count / 2; i > 0; --i)
        sift(colors, ids, i - 1, count);
    for (int i = count - 1; i > 0; --i) {
        int id = ids[0];
        ids[0] = ids[i];
        ids[i] = id;
        sift(colors, ids, 0, i);
    }
    int kept = 1;
    for (int i = 1; i < count; ++i) {
        if (colors[ids[i]] != colors[ids[kept - 1]])
            ids[kept++] = ids[i];
    }
    assert(kept >= 1 && kept <= count);
    return kept;
}

static uint32_t sample(uint32_t pixel, uint32_t background)
{
    if (!background)
        return pixel;
    double alpha = (pixel >> 24) / 255.0;
    uint32_t mixed = 0xff000000u;
    for (int k = 0; k < 24; k += 8) {
        double a = ((pixel >> k) & 255) / 255.0;
        double b = ((background >> k) & 255) / 255.0;
        double v = (a * alpha + (1 - alpha) * b) * 255;
        mixed |= (uint32_t)v << k;
    }
    return mixed;
}

static double distance(CqColor source, uint32_t color)
{
    CqColor v = cq_priv_scale(cq_priv_sub(source, cq_priv_color(color)),
                              1.0 / 255);
    return v.a * v.a + v.b * v.b + v.g * v.g + v.r * v.r;
}

static int closest(const CqDrawing *d, const int *ids, int count,
                   uint32_t pixel)
{
    assert(count > 0 && count <= d->count);
    CqColor source = cq_priv_color(sample(pixel, d->background));
    int best = ids[0];
    float low = (float)distance(source, d->colors[best]);
    for (int i = 1; i < count; ++i) {
        /* Round only the best distance before comparing. */
        double error = distance(source, d->colors[ids[i]]);
        if (error < low) {
            best = ids[i];
            low = (float)error;
        }
    }
    assert(best >= 0 && best < d->count);
    return best;
}

void cq_priv_bucket(CqStudio *s, int pixel)
{
    CqHistory *h = &s->history;
    const CqDrawing *d = s->drawing;
    assert(h->painting && pixel >= 0 && pixel < d->width * d->height);
    assert(h->paint_id >= 0 && h->paint_id < h->paint_count);
    if (h->paint_id < d->count &&
        d->colors[h->buffer[pixel]] == d->colors[h->paint_id])
        return;
    CqArea a = collect(d, h, pixel, 0);
    for (int i = 0; i < a.count; ++i)
        h->buffer[h->queue[i]] = h->paint_id;
    h->changed = 1;
}

void cq_priv_heal(CqStudio *s, int pixel)
{
    CqHistory *h = &s->history;
    const CqDrawing *d = s->drawing;
    int n = d->width * d->height;
    assert(h->painting && pixel >= 0 && pixel < n);
    assert(d->width == s->image->width && d->height == s->image->height);
    CqArea a = collect(d, h, pixel, 1);
    if (a.border == n) {
        for (int i = 0; i < n; ++i)
            h->buffer[i] = d->labels[i];
        return;
    }
    int *ids = h->queue + a.border;
    int count = distinct(d->colors, ids, n - a.border);
    for (int i = 0; i < a.count; ++i) {
        int p = h->queue[i];
        h->buffer[p] = count == 1 ? ids[0] :
                                    closest(d, ids, count, s->image->pixels[p]);
    }
    h->changed = 1;
}
