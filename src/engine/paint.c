#include "export.h"

#include <assert.h>
#include <math.h>

static void point(const CqDocument *doc, CqPoint p)
{
    CqWriter *out = doc->out;
    int digits = doc->options->v[CQ_DECIMALS];
    assert(digits >= 1 && digits <= 6);
    assert(doc->drawing->height > 0 && doc->factor > 0);
    if (doc->format != CQ_FMT_SVG)
        p.y = doc->drawing->height - p.y;
    /* Round in drawing coordinates. Scaling down to a few physical points must
       preserve the same details as SVG. */
    if ((doc->format == CQ_FMT_AI || doc->format == CQ_FMT_EPS) &&
        doc->factor != 1) {
        static const int powers[] = {1, 10, 100, 1000, 10000, 100000, 1000000};
        double unit = powers[digits];
        p.x = round(p.x * unit) / unit * doc->factor;
        p.y = round(p.y * unit) / unit * doc->factor;
        digits = 6;
    }
    cq_priv_decimal(out, p.x, digits);
    cq_priv_text(out, " ");
    cq_priv_decimal(out, p.y, digits);
}

static void segment(const CqDocument *doc, CqCurve curve, int start)
{
    CqWriter *out = doc->out;
    int svg = doc->format == CQ_FMT_SVG;
    if (start) {
        if (svg)
            cq_priv_text(out, "M");
        point(doc, curve.a);
        if (doc->format == CQ_FMT_EPS)
            cq_priv_text(out, cq_priv_full_eps(doc) ? " moveto\n" : " mt\n");
        else if (!svg)
            cq_priv_text(out, " m\n");
    }
    if (svg)
        cq_priv_text(out, curve.line ? "L" : "C");
    if (!curve.line) {
        point(doc, curve.b);
        cq_priv_text(out, " ");
        point(doc, curve.c);
        cq_priv_text(out, " ");
    }
    point(doc, curve.d);
    if (doc->format == CQ_FMT_PDF)
        cq_priv_text(out, curve.line ? " l\n" : " c\n");
    else if (cq_priv_full_eps(doc))
        cq_priv_text(out, curve.line ? " lineto\n" : " curveto\n");
    else if (doc->format == CQ_FMT_EPS)
        cq_priv_text(out, curve.line ? " lt\n" : " ct\n");
    else if (!svg)
        cq_priv_text(out, curve.line ? " L\n" : " C\n");
}

static void begin(const CqDocument *doc, uint32_t color)
{
    CqWriter *out = doc->out;
    unsigned rgb = color & 0xffffffu;
    int stroke = doc->options->v[CQ_STROKE];
    if (doc->format == CQ_FMT_SVG) {
        if (doc->layers)
            cq_priv_text(out, "  ");
        cq_priv_print(out, "  <path fill=\"#%06x\"", rgb);
        if (stroke)
            cq_priv_print(out, " stroke=\"#%06x\" stroke-width=\"0.09375\"",
                          rgb);
        cq_priv_text(out, " opacity=\"");
        cq_priv_opacity(doc, color >> 24);
        cq_priv_text(out, "\" d=\"");
    } else if (doc->format == CQ_FMT_EPS) {
        cq_priv_text(out, cq_priv_full_eps(doc) ? "newpath\n" : "np\n");
    } else if (doc->format == CQ_FMT_PDF) {
        if (stroke) {
            cq_priv_rgb(doc, color);
            cq_priv_text(out, "RG\n");
        }
        cq_priv_rgb(doc, color);
        cq_priv_text(out, "rg\n");
        cq_priv_print(out, "/A%u gs\n", (unsigned)(color >> 24));
    } else {
        cq_priv_rgb(doc, color);
        cq_priv_text(out, "Xa\n");
        if (stroke) {
            cq_priv_rgb(doc, color);
            cq_priv_text(out, "XA\n");
        }
    }
}

static void finish(const CqDocument *doc, uint32_t color)
{
    CqWriter *out = doc->out;
    int stroke = doc->options->v[CQ_STROKE];
    /* Use one Z per shape. Adding Z before the M of a hole would change the
       stroke join at the start of the preceding subpath. */
    if (doc->format == CQ_FMT_SVG) {
        cq_priv_text(out, "Z\"/>\n");
    } else if (doc->format == CQ_FMT_PDF) {
        cq_priv_text(out, stroke ? "b\n" : "f\n");
    } else {
        assert(doc->format == CQ_FMT_EPS);
        int full = cq_priv_full_eps(doc);
        cq_priv_text(out, full ? "closepath\n" : "cp\n");
        cq_priv_rgb(doc, color);
        cq_priv_text(out, full ? "setrgbcolor\n" : "sc\n");
        if (stroke)
            cq_priv_text(out, full ? "gsave fill grestore stroke\n" : "er\n");
        else
            cq_priv_text(out, "fill\n");
    }
}

static void outline(const CqDocument *doc, const CqLoop *loop)
{
    const CqPaths *paths = &doc->drawing->paths;
    assert(loop->count > 0 && loop->start >= 0);
    assert(loop->start + loop->count <= paths->ref_count);
    int count = loop->count - loop->closing;
    for (int i = 0; i < count && !doc->out->status; ++i) {
        int ref = paths->refs[loop->start + i];
        segment(doc, cq_priv_curve(paths, ref), i == 0);
    }
}

/* An editor can select a single component of an SVG or AI group. PDF and EPS
   fill the entire group at once. */
static void paint_group(const CqDocument *doc, int id, uint32_t color)
{
    const CqPaths *paths = &doc->drawing->paths;
    CqWriter *out = doc->out;
    assert(id >= 0 || (id == -1 && doc->layers));
    assert(id < paths->loop_count);
    int svg = doc->layers && doc->format == CQ_FMT_SVG;
    int ai = doc->layers && doc->format == CQ_FMT_AI;
    if (svg) {
        unsigned rgb = color & 0xffffffu;
        unsigned a = color >> 24;
        cq_priv_print(out, "  <g id=\"c%06x%02x\">\n", rgb, a);
    } else if (ai) {
        cq_priv_text(out, "u\n");
    }
    int split = doc->format == CQ_FMT_SVG || doc->format == CQ_FMT_AI;
    int first = 1;
    int compound = 0;
    for (int k = 0; id >= 0 && k < paths->loop_count && !out->status; ++k) {
        const CqLoop *loop = &paths->loops[id];
        int next = cq_priv_next_loop(doc, id);
        int last = next < 0 ||
                   (split && paths->loops[next].component != loop->component);
        if (first) {
            begin(doc, color);
            compound = doc->format == CQ_FMT_AI && !last;
            if (compound)
                cq_priv_text(out, "u\n*u\n");
        }
        outline(doc, loop);
        if (doc->format == CQ_FMT_AI) {
            cq_priv_text(out, doc->options->v[CQ_STROKE] ? "b\n" : "f\n");
            if (last && compound)
                cq_priv_text(out, "*U\nU\n");
        } else if (last) {
            finish(doc, color);
        }
        id = next;
        first = last;
    }
    if (svg)
        cq_priv_text(out, "  </g>\n");
    else if (ai)
        cq_priv_text(out, "U\n");
}

void cq_priv_paint(const CqDocument *doc)
{
    for (int group = 0; group < doc->groups && !doc->out->status; ++group) {
        int id;
        uint32_t color;
        if (cq_priv_select_group(doc, group, &color, &id))
            paint_group(doc, id, color);
    }
}
