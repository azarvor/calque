#include "export.h"

#include <assert.h>
#include <math.h>
#include <stdlib.h>

int cq_priv_visible(const CqDocument *doc, uint32_t color)
{
    uint32_t alpha = color >> 24;
    if (doc->options->v[CQ_ALPHA])
        return alpha != 0;
    if (doc->format == CQ_FMT_SVG || doc->format == CQ_FMT_PDF)
        return alpha > 10;
    return alpha > 50;
}

void cq_priv_opacity(const CqDocument *doc, uint32_t alpha)
{
    int precise = doc->options->v[CQ_ALPHA];
    if (precise || doc->format == CQ_FMT_PDF) {
        cq_priv_decimal(doc->out, alpha / 255.0, precise ? 6 : 3);
        return;
    }
    unsigned percent = alpha > 250 ? 100 : (alpha * 100 + 127) / 255;
    cq_priv_print(doc->out, "%u.%02u", percent / 100, percent % 100);
}

void cq_priv_rgb(const CqDocument *doc, uint32_t color)
{
    int digits = doc->options->v[CQ_ALPHA] ? 6 : 3;
    for (int i = 16; i >= 0; i -= 8) {
        cq_priv_decimal(doc->out, ((color >> i) & 255) / 255.0, digits);
        cq_priv_text(doc->out, " ");
    }
}

static void svg(const CqDocument *doc)
{
    CqWriter *out = doc->out;
    cq_priv_text(out,
                 "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                 "<svg xmlns=\"http://www.w3.org/2000/svg\" version=\"1.1\""
                 " width=\"");
    cq_priv_decimal(out, doc->width, 5);
    cq_priv_text(out, "pt\" height=\"");
    cq_priv_decimal(out, doc->height, 5);
    /* Holes run in reverse. Keep the SVG defaults for nonzero fill and miter
       joins. */
    cq_priv_print(out, "pt\" viewBox=\"0 0 %d %d\">\n", doc->drawing->width,
                  doc->drawing->height);
    cq_priv_paint(doc);
    cq_priv_text(out, "</svg>\n");
}

/* Standard PostScript readers must wait for *U to paint the subpaths of an AI
   shape. Stroke the entire shape. */
static void ai_prolog(const CqDocument *doc)
{
    CqWriter *out = doc->out;
    cq_priv_text(out,
                 "%%BeginProlog\n24 dict begin\n"
                 "/m {moveto} bind def /L {lineto} bind def\n"
                 "/C {curveto} bind def /w {setlinewidth} bind def\n"
                 "/Xa {setrgbcolor} bind def /XA {setrgbcolor} bind def\n"
                 "/u {gsave} bind def /U {grestore} bind def\n"
                 "/compound false def\n"
                 "/*u {/compound true def newpath} bind def\n"
                 "/f {compound not {fill} if} bind def\n"
                 "/b {closepath compound not {gsave fill grestore stroke} if}"
                 " bind def\n"
                 "/*U {/compound false def ");
    cq_priv_text(out, doc->options->v[CQ_STROKE] ? "b" : "f");
    cq_priv_text(out, "} bind def\n%%EndProlog\n");
}

static void eps_prolog(CqWriter *out)
{
    cq_priv_text(out, "%%BeginProlog\n12 dict begin\n"
                      "/mt {moveto} bind def /lt {lineto} bind def\n"
                      "/ct {curveto} bind def /np {newpath} bind def\n"
                      "/cp {closepath} bind def /sc {setrgbcolor} bind def\n"
                      "/er {gsave fill grestore stroke} bind def\n"
                      "/lw {setlinewidth} bind def\n%%EndProlog\n");
}

static void postscript(const CqDocument *doc)
{
    CqWriter *out = doc->out;
    int ai = doc->format == CQ_FMT_AI;
    cq_priv_text(out, "%!PS-Adobe-3.0 EPSF-3.0\n%%Creator: Calque\n");
    cq_priv_print(out, "%%%%BoundingBox: 0 0 %d %d\n", (int)ceil(doc->width),
                  (int)ceil(doc->height));
    cq_priv_text(out, "%%HiResBoundingBox: 0 0 ");
    cq_priv_decimal(out, doc->width, 6);
    cq_priv_text(out, " ");
    cq_priv_decimal(out, doc->height, 6);
    cq_priv_text(out, "\n%%LanguageLevel: 2\n");
    if (ai)
        cq_priv_text(out, "%%AI3_ColorUsage: Color\n%AI5_FileFormat 3\n");
    cq_priv_text(out, "%%EndComments\n");
    int full = cq_priv_full_eps(doc);
    if (ai)
        ai_prolog(doc);
    else if (!full)
        eps_prolog(out);
    cq_priv_text(out, "gsave\n");
    if (ai)
        cq_priv_text(out, "%AI5_BeginLayer\nnewpath\n");
    cq_priv_decimal(out, 0.09375 * doc->factor, 6);
    if (full)
        cq_priv_text(out, " setlinewidth\n");
    else
        cq_priv_text(out, ai ? " w\n" : " lw\n");
    cq_priv_paint(doc);
    if (ai)
        cq_priv_text(out, "%AI5_EndLayer\n");
    cq_priv_text(out, "grestore\n");
    if (!full)
        cq_priv_text(out, "end\n");
    cq_priv_text(out, "showpage\n%%Trailer\n%%EOF\n");
}

static void vector_data(CqWriter *out, const CqDrawing *d,
                        const CqOptions *opts, CqFormat format)
{
    double factor = 0.72 * opts->v[CQ_SCALE] / opts->v[CQ_DPI];
    CqDocument doc = {.out = out,
                      .drawing = d,
                      .options = opts,
                      .format = format,
                      .factor = factor,
                      .width = factor * d->width,
                      .height = factor * d->height};
    assert(factor > 0 && factor <= 4608);
    assert(d->paths.loop_count > 0);
    out->status = cq_priv_layers_init(&doc);
    if (out->status < 0) {
        cq_priv_layers_uninit(&doc);
        return;
    }
    switch (format) {
    case CQ_FMT_SVG:
        svg(&doc);
        break;
    case CQ_FMT_PDF:
        cq_priv_pdf(&doc);
        break;
    case CQ_FMT_EPS:
    case CQ_FMT_AI:
        postscript(&doc);
        break;
    case CQ_FMT_EMF:
        cq_priv_emf(&doc);
        break;
    case CQ_FMT_DXF:
        cq_priv_dxf(&doc);
        break;
    default:
        out->status = CQ_FORMAT;
    }
    cq_priv_layers_uninit(&doc);
}

unsigned char *cq_priv_vector_alloc(const CqDrawing *d, const CqOptions *opts,
                                    CqFormat format, int *len_bytes,
                                    int *status)
{
    *len_bytes = 0;
    *status = CQ_INVALID;
    if (!d || !opts || !d->paths.loop_count)
        return NULL;
    CqWriter out = {.measure = 1};
    vector_data(&out, d, opts, format);
    if (out.status < 0 || out.written_bytes >= CQ_BYTES) {
        *status = out.status < 0 ? out.status : CQ_LIMIT;
        return NULL;
    }
    int size_bytes = out.written_bytes;
    unsigned char *data = cq_priv_array_alloc(size_bytes + 1, 1);
    if (!data) {
        *status = CQ_MEMORY;
        return NULL;
    }
    out = (CqWriter){.buffer = data, .capacity_bytes = size_bytes};
    vector_data(&out, d, opts, format);
    assert(out.written_bytes <= size_bytes);
    assert(out.status <= 0);
    if (out.status < 0 || out.written_bytes != size_bytes) {
        free(data);
        *status = out.status < 0 ? out.status : CQ_CORRUPT;
        return NULL;
    }
    data[size_bytes] = 0;
    *len_bytes = size_bytes;
    *status = CQ_OK;
    return data;
}

static int vector_write(const CqDrawing *d, const char *path,
                        const CqOptions *opts, CqFormat format)
{
    CqWriter out;
    int status = cq_priv_writer_open(&out, path, opts->v[CQ_REPLACE]);
    if (status < 0)
        return status;
    vector_data(&out, d, opts, format);
    return cq_priv_writer_close(&out);
}

int cq_drawing_write(const CqDrawing *d, const char *path,
                     const CqOptions *options, unsigned flags)
{
    if (!d || !path || !*path || flags || !d->paths.loop_count)
        return CQ_INVALID;
    CqFormat format = cq_priv_format(path);
    if (format == CQ_FMT_UNKNOWN || format == CQ_FMT_GIF ||
        format == CQ_FMT_ICO)
        return CQ_FORMAT;
    CqOptions local;
    if (!options) {
        cq_priv_options_init(&local);
        options = &local;
    }
    if (format >= CQ_FMT_SVG)
        return vector_write(d, path, options, format);
    int status;
    CqImage *image = cq_priv_raster_alloc(d, options, &status);
    if (image)
        status = cq_image_write(image, path, options, 0);
    cq_image_free(&image);
    return status;
}
