#include "export.h"

#include <assert.h>

#include "geometry.h"

typedef struct CqDxf {
    CqWriter *out;
    double factor;
    double height;
    unsigned handle;
    uint32_t color;
    int number;
    int digits;
    int by_color;
} CqDxf;

static void point(const CqDxf *dxf, int code, CqPoint p, int depth)
{
    CqWriter *out = dxf->out;
    cq_priv_print(out, "%d\n", code);
    cq_priv_decimal(out, p.x * dxf->factor, 6);
    cq_priv_print(out, "\n%d\n", code + 10);
    cq_priv_decimal(out, dxf->height - p.y * dxf->factor, 6);
    if (depth)
        cq_priv_print(out, "\n%d\n0", code + 20);
    cq_priv_text(out, "\n");
}

static void layer_name(const CqDxf *dxf)
{
    if (dxf->by_color) {
        unsigned rgb = dxf->color & 0xffffffu;
        unsigned alpha = dxf->color >> 24;
        cq_priv_print(dxf->out, "color#%06x%02x", rgb, alpha);
    } else {
        cq_priv_print(dxf->out, "shape%0*d", dxf->digits, dxf->number);
    }
}

static void entity(CqDxf *dxf, const char *name, const char *type)
{
    cq_priv_print(dxf->out, "0\n%s\n5\n%X\n100\nAcDbEntity\n8\n", name,
                  dxf->handle++);
    layer_name(dxf);
    unsigned rgb = dxf->color & 0xffffffu;
    cq_priv_print(dxf->out, "\n420\n%u\n100\n%s\n", rgb, type);
}

static void line(CqDxf *dxf, CqPoint a, CqPoint b)
{
    entity(dxf, "LINE", "AcDbLine");
    point(dxf, 10, a, 1);
    point(dxf, 11, b, 1);
}

static void spline(CqDxf *dxf, CqCurve curve)
{
    entity(dxf, "SPLINE", "AcDbSpline");
    cq_priv_text(dxf->out, "210\n0\n220\n0\n230\n1\n70\n8\n71\n3\n"
                           "72\n8\n73\n4\n74\n0\n");
    for (int i = 0; i < 8; ++i)
        cq_priv_text(dxf->out, i < 4 ? "40\n0\n" : "40\n1\n");
    point(dxf, 10, curve.a, 1);
    point(dxf, 10, curve.b, 1);
    point(dxf, 10, curve.c, 1);
    point(dxf, 10, curve.d, 1);
}

/* Measure direction change on three consecutive cubic samples before converting
   to DXF drawing units. */
static int samples(const CqCurve *curve, int mode, CqPoint *points)
{
    assert(!curve->line && points);
    assert(mode == CQ_DXF_SIMPLE || mode == CQ_DXF_FINE);
    double threshold = mode == CQ_DXF_SIMPLE ? 0.002 : 0.0005;
    double cost = 0;
    int count = 1;
    points[0] = curve->a;
    CqPoint p = cq_priv_evaluate(curve, 1.0 / 29);
    CqPoint last = cq_priv_minus(p, curve->a);
    for (int i = 1; i < 29; ++i) {
        CqPoint q = cq_priv_evaluate(curve, (i + 1) * (1.0 / 29));
        CqPoint step = cq_priv_minus(q, p);
        cost += cq_priv_square(cq_priv_minus(step, last));
        if (cost > threshold) {
            points[count++] = p;
            cost = 0;
        }
        last = step;
        p = q;
    }
    points[count++] = curve->d;
    return count;
}

static void approximation(CqDxf *dxf, const CqCurve *curve, int mode,
                          int reverse)
{
    /* Keep identical points on a shared boundary even when the second
       occurrence runs in reverse. */
    CqPoint p[30];
    int n = samples(curve, mode, p);
    for (int i = 1; i < n && !dxf->out->status; ++i) {
        if (reverse)
            line(dxf, p[n - i], p[n - i - 1]);
        else
            line(dxf, p[i - 1], p[i]);
    }
}

static void polyline(CqDxf *dxf, const CqPaths *paths, const CqLoop *loop)
{
    int count = 0;
    for (int i = 0; i < loop->count; ++i) {
        CqCurve curve = cq_priv_curve(paths, paths->refs[loop->start + i]);
        count += curve.line ? 1 : 29;
    }
    entity(dxf, "LWPOLYLINE", "AcDbPolyline");
    cq_priv_print(dxf->out, "90\n%d\n70\n1\n", count);
    for (int i = 0; i < loop->count && !dxf->out->status; ++i) {
        CqCurve curve = cq_priv_curve(paths, paths->refs[loop->start + i]);
        int steps = curve.line ? 1 : 29;
        for (int j = 0; j < steps; ++j)
            point(dxf, 10, cq_priv_evaluate(&curve, (double)j / steps), 0);
    }
}

static void layer(CqDxf *dxf, int visible)
{
    cq_priv_print(dxf->out,
                  "0\nLAYER\n5\n%X\n100\nAcDbSymbolTableRecord\n"
                  "100\nAcDbLayerTableRecord\n2\n",
                  dxf->handle++);
    layer_name(dxf);
    cq_priv_text(dxf->out, "\n70\n0\n62\n7\n");
    if (visible) {
        unsigned rgb = dxf->color & 0xffffffu;
        cq_priv_print(dxf->out, "420\n%u\n", rgb);
    }
    cq_priv_text(dxf->out, "6\nCONTINUOUS\n");
}

/* Width depends on the total shape count. Only visible shapes advance the
   counter, leaving the final layers empty. */
static void layers(CqDxf *dxf, const CqDocument *doc)
{
    int count = doc->drawing->paths.components;
    assert(count > 0 && count <= doc->drawing->paths.loop_count);
    assert(dxf->number == 0);
    dxf->digits = 1;
    for (int n = count; n >= 10; n /= 10)
        ++dxf->digits;
    if (dxf->by_color) {
        count = 0;
        for (int i = 0; i < doc->groups; ++i)
            count += cq_priv_select_group(doc, i, &dxf->color, NULL);
    }
    cq_priv_print(dxf->out,
                  "0\nSECTION\n2\nTABLES\n0\nTABLE\n2\nLAYER\n"
                  "5\n2\n100\nAcDbSymbolTable\n70\n%d\n",
                  count + 1);
    cq_priv_text(
        dxf->out,
        "0\nLAYER\n5\n10\n100\nAcDbSymbolTableRecord\n"
        "100\nAcDbLayerTableRecord\n2\n0\n70\n0\n62\n7\n6\nCONTINUOUS\n");
    for (int i = 0; i < doc->groups && !dxf->out->status; ++i) {
        if (!cq_priv_select_group(doc, i, &dxf->color, NULL))
            continue;
        layer(dxf, 1);
        ++dxf->number;
    }
    for (; dxf->number < count && !dxf->out->status; ++dxf->number)
        layer(dxf, 0);
    dxf->number = 0;
    cq_priv_text(dxf->out, "0\nENDTAB\n0\nENDSEC\n");
}

static void draw_loop(CqDxf *dxf, const CqDocument *doc, const CqLoop *loop)
{
    const CqPaths *paths = &doc->drawing->paths;
    int mode = doc->options->v[CQ_DXF_MODE];
    if (mode == CQ_DXF_POLYLINE) {
        polyline(dxf, paths, loop);
        return;
    }
    /* The closure added for filling has no corresponding edge to export as an
       independent drawing entity. */
    int count = loop->count - loop->closing;
    assert(count > 0 && count <= loop->count);
    for (int j = 0; j < count && !dxf->out->status; ++j) {
        int ref = paths->refs[loop->start + j];
        CqCurve curve = cq_priv_curve(paths, ref);
        if (curve.line)
            line(dxf, curve.a, curve.d);
        else if (mode == CQ_DXF_SPLINE)
            spline(dxf, curve);
        else
            approximation(dxf, &paths->curves[(ref > 0 ? ref : -ref) - 1], mode,
                          ref < 0);
    }
}

void cq_priv_dxf(const CqDocument *doc)
{
    CqDxf dxf = {.out = doc->out,
                 .factor = doc->factor / 72,
                 .height = doc->height / 72,
                 .handle = 256,
                 .by_color = doc->layers != NULL};
    const CqDrawing *d = doc->drawing;
    const CqPaths *paths = &d->paths;
    assert(dxf.factor > 0 && dxf.height > 0);
    cq_priv_text(dxf.out,
                 "0\nSECTION\n2\nHEADER\n9\n$ACADVER\n1\nAC1018\n"
                 "9\n$INSUNITS\n70\n1\n9\n$EXTMIN\n10\n0\n20\n0\n30\n0\n"
                 "9\n$EXTMAX\n");
    point(&dxf, 10, (CqPoint){d->width, 0}, 1);
    cq_priv_text(dxf.out, "0\nENDSEC\n");
    layers(&dxf, doc);
    cq_priv_text(dxf.out, "0\nSECTION\n2\nENTITIES\n");
    for (int i = 0; i < doc->groups && !dxf.out->status; ++i) {
        int id;
        if (!cq_priv_select_group(doc, i, &dxf.color, &id))
            continue;
        for (int n = 0; n < paths->loop_count && id >= 0 && !dxf.out->status;
             ++n) {
            draw_loop(&dxf, doc, &paths->loops[id]);
            id = cq_priv_next_loop(doc, id);
        }
        ++dxf.number;
    }
    cq_priv_text(dxf.out, "0\nENDSEC\n0\nEOF\n");
}
