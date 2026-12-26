#include "export.h"

#include <assert.h>
#include <math.h>

typedef struct CqMetafile {
    const CqDocument *doc;
    uint64_t bytes;
    uint32_t records;
    uint32_t width;
    uint32_t height;
    uint32_t device_w;
    uint32_t device_h;
    double factor;
    int stroke;
} CqMetafile;

static void measure(CqMetafile *meta)
{
    const CqDocument *doc = meta->doc;
    const CqPaths *paths = &doc->drawing->paths;
    meta->bytes = 108 + 12 + 16 + 16 + 12 + 12 + 20;
    meta->records = 7;
    for (int group = 0; group < doc->groups; ++group) {
        int id;
        uint32_t color;
        if (!cq_priv_select_group(doc, group, &color, &id))
            continue;
        if (doc->layers) {
            meta->bytes += 60;
            meta->records += 2;
        }
        for (int n = 0; n < paths->loop_count && id >= 0; ++n) {
            const CqLoop *loop = &paths->loops[id];
            if (loop->area > 0) {
                meta->bytes += meta->stroke ? 164u : 100u;
                meta->records += meta->stroke ? 11u : 7u;
            }
            meta->bytes += 24;
            meta->records += 2;
            for (int j = 0; j < loop->count - loop->closing; ++j) {
                int ref = paths->refs[loop->start + j];
                CqCurve curve = cq_priv_curve(paths, ref);
                meta->bytes += curve.line ? 16u : 52u;
                ++meta->records;
            }
            id = cq_priv_next_loop(doc, id);
        }
    }
}

static void record(CqWriter *out, uint32_t type, uint32_t size)
{
    cq_priv_u32(out, type);
    cq_priv_u32(out, size);
}

static void command(CqWriter *out, uint32_t type, uint32_t parameter)
{
    record(out, type, 12);
    cq_priv_u32(out, parameter);
}

/* The drawing extends above the device origin, so the top coordinate of each
   screen bounding box is negative. */
static void bounds(CqWriter *out, uint32_t width, uint32_t height)
{
    assert(width > 0 && height > 0);
    assert(width <= INT32_MAX && height <= INT32_MAX);
    cq_priv_u32(out, 0);
    cq_priv_u32(out, 0u - height);
    cq_priv_u32(out, width);
    cq_priv_u32(out, 0);
}

static void group_marker(const CqMetafile *meta, int opening)
{
    CqWriter *out = meta->doc->out;
    /* Public GDIC comment with a logical rectangle and an empty name. */
    record(out, 70, opening ? 40 : 20);
    cq_priv_u32(out, opening ? 28 : 8);
    cq_priv_u32(out, 0x43494447);
    cq_priv_u32(out, opening ? 2 : 3);
    if (opening) {
        cq_priv_u32(out, 0);
        cq_priv_u32(out, 0);
        cq_priv_u32(out, meta->width);
        cq_priv_u32(out, meta->height);
        cq_priv_u32(out, 0);
    }
}

static void header(const CqMetafile *meta)
{
    CqWriter *out = meta->doc->out;
    record(out, 1, 108);
    bounds(out, meta->device_w, meta->device_h);
    bounds(out, meta->width, meta->height);
    cq_priv_u32(out, 0x464d4520);
    cq_priv_u32(out, 0x10000);
    cq_priv_u32(out, (uint32_t)meta->bytes);
    cq_priv_u32(out, meta->records);
    cq_priv_u16(out, 3);
    cq_priv_u16(out, 0);
    for (int i = 0; i < 3; ++i)
        cq_priv_u32(out, 0);
    /* Use a 72 dpi reference device independently of the display. */
    cq_priv_u32(out, 720);
    cq_priv_u32(out, 720);
    cq_priv_u32(out, 254);
    cq_priv_u32(out, 254);
    for (int i = 0; i < 3; ++i)
        cq_priv_u32(out, 0);
    cq_priv_u32(out, 254000);
    cq_priv_u32(out, 254000);
    command(out, 17, 3); /* MM_HIMETRIC measures upward in hundredths of a
                            millimeter. */
    for (uint32_t tag = 9; tag <= 11; tag += 2) {
        record(out, tag, 16);
        cq_priv_u32(out, meta->width);
        cq_priv_u32(out, meta->height);
    }
    command(out, 19, 1);
    command(out, 37, 0x80000008);
}

static void begin(const CqMetafile *meta, uint32_t color)
{
    CqWriter *out = meta->doc->out;
    uint32_t rgb = ((color & 255) << 16) | (color & 0xff00) |
                   ((color >> 16) & 255);
    record(out, 39, 24);
    cq_priv_u32(out, 1);
    cq_priv_u32(out, 0);
    cq_priv_u32(out, rgb);
    cq_priv_u32(out, 0);
    command(out, 37, 1);
    if (meta->stroke) {
        record(out, 38, 28);
        cq_priv_u32(out, 2);
        cq_priv_u32(out, 0);
        cq_priv_u32(out, (uint32_t)fmax(1, round(0.09375 * meta->factor)));
        cq_priv_u32(out, 0);
        cq_priv_u32(out, rgb);
        command(out, 37, 2);
    }
    record(out, 59, 8);
}

static void finish(const CqMetafile *meta)
{
    CqWriter *out = meta->doc->out;
    record(out, 60, 8);
    record(out, meta->stroke ? 63 : 62, 24);
    bounds(out, meta->device_w, meta->device_h);
    command(out, 37, 0x80000000);
    command(out, 40, 1);
    if (meta->stroke) {
        command(out, 37, 0x80000008);
        command(out, 40, 2);
    }
}

static void point(const CqMetafile *meta, CqPoint p)
{
    /* The order of inversion and truncation changes control points when an edge
       falls between integer units. */
    assert(meta->height > 0 && meta->factor > 0);
    double h = meta->doc->drawing->height;
    double x = trunc(p.x * meta->factor);
    double y = trunc((h - p.y) * meta->factor);
    CqWriter *out = meta->doc->out;
    if (!(x >= INT32_MIN && x <= INT32_MAX && y >= INT32_MIN &&
          y <= INT32_MAX)) {
        out->status = CQ_LIMIT;
        return;
    }
    cq_priv_u32(out, (uint32_t)(int32_t)x);
    cq_priv_u32(out, (uint32_t)(int32_t)y);
}

static void loop_write(const CqMetafile *meta, const CqLoop *loop)
{
    CqWriter *out = meta->doc->out;
    const CqPaths *paths = &meta->doc->drawing->paths;
    for (int i = 0; i < loop->count - loop->closing; ++i) {
        CqCurve c = cq_priv_curve(paths, paths->refs[loop->start + i]);
        if (!i) {
            record(out, 27, 16);
            point(meta, c.a);
        }
        if (c.line) {
            record(out, 54, 16);
        } else {
            record(out, 5, 52);
            bounds(out, meta->device_w, meta->device_h);
            cq_priv_u32(out, 3);
            point(meta, c.b);
            point(meta, c.c);
        }
        point(meta, c.d);
    }
    record(out, 61, 8);
}

void cq_priv_emf(const CqDocument *doc)
{
    const CqDrawing *d = doc->drawing;
    const CqPaths *paths = &d->paths;
    /* Hundredths of a millimeter per point, using the x86 metric export
       multiplier precision before integer conversion. */
    CqMetafile meta = {.doc = doc,
                       .factor = doc->factor * 35.27777778,
                       .stroke = doc->options->v[CQ_STROKE]};
    measure(&meta);
    double width = fmax(1, trunc(d->width * meta.factor));
    double height = fmax(1, trunc(d->height * meta.factor));
    if (meta.bytes > CQ_BYTES || width > INT32_MAX || height > INT32_MAX) {
        doc->out->status = CQ_LIMIT;
        return;
    }
    assert(width >= 1 && height >= 1);
    meta.width = (uint32_t)width;
    meta.height = (uint32_t)height;
    meta.device_w = (uint32_t)fmax(1, round(width * (72.0 / 2540)));
    meta.device_h = (uint32_t)fmax(1, round(height * (72.0 / 2540)));
    header(&meta);
    for (int i = 0; i < doc->groups && !doc->out->status; ++i) {
        int id;
        uint32_t color;
        if (!cq_priv_select_group(doc, i, &color, &id))
            continue;
        if (doc->layers)
            group_marker(&meta, 1);
        for (int n = 0; n < paths->loop_count && id >= 0; ++n) {
            const CqLoop *loop = &paths->loops[id];
            if (loop->area > 0)
                begin(&meta, color);
            loop_write(&meta, loop);
            id = cq_priv_next_loop(doc, id);
            if (id < 0 || paths->loops[id].area > 0)
                finish(&meta);
        }
        if (doc->layers)
            group_marker(&meta, 0);
    }
    record(doc->out, 14, 20);
    cq_priv_u32(doc->out, 0);
    cq_priv_u32(doc->out, 16);
    cq_priv_u32(doc->out, 20);
    assert(doc->out->status || (uint64_t)doc->out->written_bytes == meta.bytes);
}
