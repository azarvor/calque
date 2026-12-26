#include "core.h"

#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "color.h"
#include "geometry.h"

enum { CQ_MAX_LINES = 8388608, CQ_MAX_STEPS = 2048 };

typedef struct CqSides {
    int left;
    int right;
} CqSides;

typedef struct CqCrossing {
    double x;
    double step;
    int end;
    int from;
    int color;
    int next;
} CqCrossing;

typedef struct CqRenderLayer {
    int above;
    int below;
} CqRenderLayer;

typedef struct CqScan {
    const CqDrawing *drawing;
    CqImage *dst;
    CqPoint origin;
    CqPoint stretch;
    double scale;
    int samples;
    int rows;
    CqSides *sides;
    CqRenderLayer *layers;
    int top;
    int *starts;
    CqCrossing *crossings;
    int *active;
    int *scratch;
    CqColor *row;
    int capacity;
    int used;
    int count;
} CqScan;

int cq_priv_steps(const CqCurve *curve, double scale, double tolerance)
{
    if (curve->line)
        return 1;
    CqPoint u = cq_priv_plus(
        cq_priv_minus(curve->a, cq_priv_times(curve->b, 2)), curve->c);
    CqPoint v = cq_priv_plus(
        cq_priv_minus(curve->b, cq_priv_times(curve->c, 2)), curve->d);
    double curvature = fmax(cq_priv_norm(u), cq_priv_norm(v));
    double n = sqrt(0.75 * scale * curvature / tolerance);
    if (n < 3 && curve->a.x == curve->d.x && curve->a.y == curve->d.y)
        return 3;
    if (n > (double)CQ_MAX_STEPS)
        return CQ_MAX_STEPS;
    return n > 1 ? (int)ceil(n) : 1;
}

static int clipped(double value, int maximum)
{
    if (!(value > 0))
        return 0;
    if (value >= maximum)
        return maximum;
    return (int)ceil(value);
}

static void insert(CqScan *scan, CqSides sides, CqPoint a, CqPoint b)
{
    double y0 = (a.y * scan->stretch.y + scan->origin.y) * scan->samples;
    double y1 = (b.y * scan->stretch.y + scan->origin.y) * scan->samples;
    int start = clipped(fmin(y0, y1) - 0.5, scan->rows);
    int end = clipped(fmax(y0, y1) - 0.5, scan->rows);
    if (start >= end)
        return;
    assert(scan->used < scan->capacity && y0 != y1);
    assert(start >= 0 && end <= scan->rows);
    /* At a shared vertex both x coordinates must match bit for bit. Slope order
       then breaks edge ties. */
    double top = y0 < y1 ? a.x : b.x;
    double x0 = top * scan->stretch.x + scan->origin.x;
    double step = (b.x - a.x) * scan->stretch.x / (y1 - y0);
    CqCrossing *c = &scan->crossings[scan->used];
    c->x = x0 + (start + 0.5 - fmin(y0, y1)) * step;
    c->step = step;
    c->end = end;
    c->from = y0 < y1 ? sides.right : sides.left;
    c->color = y0 < y1 ? sides.left : sides.right;
    c->next = scan->starts[start];
    scan->starts[start] = ++scan->used;
}

static void split(CqScan *scan)
{
    const CqPaths *paths = &scan->drawing->paths;
    for (int i = 0; i < paths->curve_count; ++i) {
        const CqCurve *c = &paths->curves[i];
        int steps = cq_priv_steps(c, scan->scale, 0.05);
        CqPoint previous = c->a;
        for (int j = 1; j <= steps; ++j) {
            CqPoint next = cq_priv_evaluate(c, (double)j / steps);
            insert(scan, scan->sides[i], previous, next);
            previous = next;
        }
    }
}

static void sides_init(CqScan *scan)
{
    const CqPaths *paths = &scan->drawing->paths;
    for (int i = 0; i < paths->curve_count; ++i)
        scan->sides[i] = (CqSides){-1, -1};
    for (int i = 0; i < paths->loop_count; ++i) {
        const CqLoop *loop = &paths->loops[i];
        if (cq_priv_hidden(paths, loop->component))
            continue;
        for (int j = 0; j < loop->count; ++j) {
            int ref = paths->refs[loop->start + j];
            /* Both loops may traverse a shared cubic in the same direction.
               Keep both sides. */
            CqSides *s = &scan->sides[abs(ref) - 1];
            if (ref > 0 ? s->right < 0 : s->left >= 0)
                s->right = loop->color;
            else
                s->left = loop->color;
        }
    }
}

static int scan_init(CqScan *scan)
{
    const CqPaths *paths = &scan->drawing->paths;
    int count = 0;
    for (int i = 0; i < paths->curve_count; ++i) {
        int n = cq_priv_steps(&paths->curves[i], scan->scale, 0.05);
        if (count > CQ_MAX_LINES - n)
            return CQ_LIMIT;
        count += n;
    }
    scan->capacity = count;
    scan->layers = cq_priv_array_alloc(scan->drawing->count + 1,
                                       sizeof(*scan->layers));
    scan->sides = cq_priv_array_alloc(paths->curve_count, sizeof(*scan->sides));
    scan->starts = cq_priv_array_alloc(scan->rows, sizeof(*scan->starts));
    scan->crossings = cq_priv_array_alloc(count, sizeof(*scan->crossings));
    scan->active = cq_priv_array_alloc(count, sizeof(*scan->active));
    scan->scratch = cq_priv_array_alloc(count, sizeof(*scan->scratch));
    scan->row = cq_priv_array_alloc(scan->dst->width, sizeof(*scan->row));
    if (!scan->sides || !scan->starts || !scan->crossings || !scan->active ||
        !scan->scratch || !scan->row || !scan->layers)
        return CQ_MEMORY;
    sides_init(scan);
    split(scan);
    return CQ_OK;
}

static void scan_uninit(CqScan *scan)
{
    free(scan->row);
    free(scan->scratch);
    free(scan->active);
    free(scan->crossings);
    free(scan->starts);
    free(scan->sides);
    free(scan->layers);
    *scan = (CqScan){0};
}

static int before(const CqScan *scan, int i, int j)
{
    const CqCrossing *a = &scan->crossings[i];
    const CqCrossing *b = &scan->crossings[j];
    if (a->x == b->x)
        return a->step <= b->step;
    return a->x < b->x;
}

static void merge(CqScan *scan, int start, int middle, int end)
{
    int left = start;
    int right = middle;
    for (int i = start; i < end; ++i) {
        if (right == end || (left < middle && before(scan, scan->active[left],
                                                     scan->active[right])))
            scan->scratch[i] = scan->active[left++];
        else
            scan->scratch[i] = scan->active[right++];
    }
}

static void sort(CqScan *scan)
{
    assert(scan->count >= 0 && scan->count <= CQ_MAX_LINES);
    int n = scan->count;
    int ordered = 1;
    for (int i = 1; i < n && ordered; ++i)
        ordered = before(scan, scan->active[i - 1], scan->active[i]);
    if (ordered)
        return;
    for (int size = 1; size < n; size *= 2) {
        for (int i = 0; i < n; i += 2 * size) {
            int end = i + 2 * size < n ? i + 2 * size : n;
            int mid = i + size < n ? i + size : n;
            merge(scan, i, mid, end);
        }
        int *tmp = scan->active;
        scan->active = scan->scratch;
        scan->scratch = tmp;
    }
}

static void activate(CqScan *scan, int row)
{
    int n = 0;
    for (int j = 0; j < scan->count; ++j) {
        int i = scan->active[j];
        if (scan->crossings[i].end > row)
            scan->active[n++] = i;
    }
    int link = scan->starts[row];
    for (int k = 0; k < scan->used && link; ++k) {
        assert(n < scan->capacity);
        scan->active[n++] = link - 1;
        link = scan->crossings[link - 1].next;
    }
    assert(link == 0);
    scan->count = n;
    sort(scan);
}

static void span(CqScan *scan, int id, double start, double end)
{
    if (id < 0 || !(start < end) || end <= 0 || start >= scan->dst->width)
        return;
    assert(id < scan->drawing->count);
    assert(scan->samples > 0);
    CqColor color = cq_priv_color(scan->drawing->colors[id]);
    if (color.a == 0)
        return;
    double alpha = color.a / scan->samples;
    CqColor value = cq_priv_scale(color, alpha);
    value.a = alpha;
    start = fmax(start, 0);
    end = fmin(end, scan->dst->width);
    int limit = (int)ceil(end);
    for (int i = (int)start; i < limit; ++i) {
        double cover = fmin(i + 1, end) - fmax(i, start);
        scan->row[i] = cq_priv_add(scan->row[i], cq_priv_scale(value, cover));
    }
}

/* Use even-odd fill even when two tips cross or overlapping edges run in
   opposite directions. */
static void toggle(CqScan *scan, int color)
{
    if (color < 0)
        return;
    assert(color < scan->drawing->count);
    int id = color + 1;
    CqRenderLayer *layers = scan->layers;
    CqRenderLayer *layer = &layers[id];
    if (scan->top == id || layer->above) {
        if (layer->above)
            layers[layer->above].below = layer->below;
        else
            scan->top = layer->below;
        if (layer->below)
            layers[layer->below].above = layer->above;
        *layer = (CqRenderLayer){0};
    } else {
        layer->below = scan->top;
        if (scan->top)
            layers[scan->top].above = id;
        scan->top = id;
    }
}

static void paint(CqScan *scan, int y)
{
    int width = scan->dst->width;
    (void)memset(scan->row, 0, (size_t)width * sizeof(*scan->row));
    for (int k = 0; k < scan->samples; ++k) {
        activate(scan, y * scan->samples + k);
        double x = 0;
        assert(scan->top == 0);
        for (int i = 0; i < scan->count; ++i) {
            CqCrossing *edge = &scan->crossings[scan->active[i]];
            span(scan, scan->top - 1, x, edge->x);
            toggle(scan, edge->from);
            toggle(scan, edge->color);
            x = edge->x;
            edge->x += edge->step;
        }
        assert(scan->top == 0);
    }
    for (int i = 0; i < width; ++i) {
        CqColor v = scan->row[i];
        if (v.a > 0.000001) {
            double alpha = v.a;
            v = cq_priv_scale(v, 1 / alpha);
            v.a = alpha;
        }
        scan->dst->pixels[y * width + i] = cq_priv_pixel(v);
    }
}

/* The largest output stretches one source pixel to a full side. A
   translated image can be displaced by at most its scaled span. Positive
   range checks also exclude NaN and infinity before scan conversion. */
static int valid_axis(double stretch, double origin)
{
    const double limit = CQ_SIDE;
    return stretch > 0 && stretch <= limit && fabs(origin) <= limit * limit;
}

static int render(const CqDrawing *d, CqImage *dst, CqPoint stretch,
                  CqPoint origin, int samples)
{
    if (!d || !dst || !dst->pixels || d->paths.curve_count < 4 || samples < 1 ||
        samples > 16 || !valid_axis(stretch.x, origin.x) ||
        !valid_axis(stretch.y, origin.y))
        return CQ_INVALID;
    int status = cq_priv_dimensions(dst->width, dst->height);
    if (status < 0)
        return status;
    CqScan scan = {.drawing = d,
                   .dst = dst,
                   .origin = origin,
                   .stretch = stretch,
                   .scale = fmax(stretch.x, stretch.y),
                   .samples = samples,
                   .rows = samples * dst->height};
    status = scan_init(&scan);
    if (status == CQ_OK) {
        for (int i = 0; i < dst->height; ++i)
            paint(&scan, i);
    }
    scan_uninit(&scan);
    return status;
}

int cq_priv_render(const CqDrawing *d, CqImage *dst, double scale, double x,
                   double y, int samples)
{
    return render(d, dst, (CqPoint){scale, scale}, (CqPoint){x, y}, samples);
}

int cq_priv_raster_size(const CqDrawing *d, const CqOptions *opts, int *width,
                        int *height)
{
    int w = opts->v[CQ_RASTER_WIDTH];
    int h = opts->v[CQ_RASTER_HEIGHT];
    assert(d->width > 0 && d->width <= CQ_SIDE && w >= 0 && w <= CQ_SIDE);
    assert(d->height > 0 && d->height <= CQ_SIDE && h >= 0 && h <= CQ_SIDE);
    if (!w && !h) {
        int scale = opts->v[CQ_SCALE];
        w = (d->width * scale + 99) / 100;
        h = (d->height * scale + 99) / 100;
    } else if (!h) {
        h = (d->height * w + d->width / 2) / d->width;
    } else if (!w) {
        w = (d->width * h + d->height / 2) / d->height;
    }
    *width = w ? w : 1;
    *height = h ? h : 1;
    return cq_priv_dimensions(*width, *height);
}

CqImage *cq_priv_raster_alloc(const CqDrawing *d, const CqOptions *opts,
                              int *status)
{
    if (!opts->v[CQ_RASTER_WIDTH] && !opts->v[CQ_RASTER_HEIGHT])
        return cq_drawing_render(d, opts->v[CQ_SCALE], 0, status);
    int width;
    int height;
    *status = cq_priv_raster_size(d, opts, &width, &height);
    if (*status < 0)
        return NULL;
    CqImage *image = cq_image_alloc(width, height, 0, status);
    if (!image)
        return NULL;
    /* Round a derived dimension to the nearest pixel. The exact frame avoids a
       partially transparent final row. */
    CqPoint stretch = {(double)width / d->width, (double)height / d->height};
    *status = render(d, image, stretch, (CqPoint){0}, 8);
    if (*status < 0)
        cq_image_free(&image);
    return image;
}

CqImage *cq_drawing_render(const CqDrawing *d, int scale, unsigned flags,
                           int *status)
{
    cq_priv_status(status, CQ_INVALID);
    if (!d || scale < 0 || scale > 6400 || flags)
        return NULL;
    int factor = scale ? scale : 100;
    int w = (d->width * factor + 99) / 100;
    int h = (d->height * factor + 99) / 100;
    CqImage *image = cq_image_alloc(w, h, 0, status);
    if (!image)
        return NULL;
    if (!scale) {
        for (int i = 0; i < w * h; ++i)
            image->pixels[i] = d->colors[d->labels[i]];
        return image;
    }
    int code = cq_priv_render(d, image, scale / 100.0, 0, 0, 8);
    if (code < 0)
        cq_image_free(&image);
    cq_priv_status(status, code);
    return image;
}
