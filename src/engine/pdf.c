#include "export.h"

#include <assert.h>

typedef struct CqPdf {
    int ids[256];
    int offsets[262];
    int count;
} CqPdf;

static void object(CqPdf *pdf, CqWriter *out, int id)
{
    assert(id > 0 && id <= pdf->count);
    assert(id < 262);
    pdf->offsets[id] = out->written_bytes;
    cq_priv_print(out, "%d 0 obj\n", id);
}

static void states(CqPdf *pdf, const CqDocument *doc)
{
    const CqDrawing *d = doc->drawing;
    pdf->count = 5;
    for (int i = 0; i < d->count; ++i) {
        uint32_t color = cq_priv_output_color(doc, i);
        unsigned a = color >> 24;
        if (!pdf->ids[a] && cq_priv_visible(doc, color))
            pdf->ids[a] = ++pdf->count;
    }
}

static void catalog(CqPdf *pdf, const CqDocument *doc)
{
    CqWriter *out = doc->out;
    cq_priv_text(out, "%PDF-1.4\n%\xe2\xe3\xcf\xd3\n");
    object(pdf, out, 1);
    cq_priv_text(out, "<< /Type /Catalog /Pages 2 0 R >>\nendobj\n");
    object(pdf, out, 2);
    cq_priv_text(out, "<< /Type /Pages /Count 1 /Kids [3 0 R] >>\nendobj\n");
    object(pdf, out, 3);
    cq_priv_text(out, "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 ");
    cq_priv_decimal(out, doc->width, 6);
    cq_priv_text(out, " ");
    cq_priv_decimal(out, doc->height, 6);
    cq_priv_text(out, "] /Resources << /ExtGState <<\n");
    for (int i = 0; i < 256; ++i) {
        if (pdf->ids[i])
            cq_priv_print(out, "/A%d %d 0 R\n", i, pdf->ids[i]);
    }
    cq_priv_text(out, ">> >> /Contents 4 0 R >>\nendobj\n");
}

static void content(CqPdf *pdf, const CqDocument *doc)
{
    CqWriter *out = doc->out;
    object(pdf, out, 4);
    cq_priv_text(out, "<< /Length 5 0 R >>\nstream\n");
    int start = out->written_bytes;
    cq_priv_text(out, "q\n");
    cq_priv_decimal(out, doc->factor, 6);
    cq_priv_text(out, " 0 0 ");
    cq_priv_decimal(out, doc->factor, 6);
    cq_priv_text(out, " 0 0 cm\n0.09375 w\n");
    cq_priv_paint(doc);
    cq_priv_text(out, "Q\n");
    int length = out->written_bytes - start;
    cq_priv_text(out, "endstream\nendobj\n");
    object(pdf, out, 5);
    cq_priv_print(out, "%d\nendobj\n", length);
    for (unsigned i = 0; i < 256; ++i) {
        if (!pdf->ids[i])
            continue;
        object(pdf, out, pdf->ids[i]);
        cq_priv_text(out, "<< /Type /ExtGState /ca ");
        cq_priv_opacity(doc, i);
        cq_priv_text(out, " /CA ");
        cq_priv_opacity(doc, i);
        cq_priv_text(out, " >>\nendobj\n");
    }
}

static void trailer(const CqPdf *pdf, CqWriter *out)
{
    int start = out->written_bytes;
    cq_priv_print(out, "xref\n0 %d\n0000000000 65535 f \n", pdf->count + 1);
    for (int i = 1; i <= pdf->count; ++i)
        cq_priv_print(out, "%010d 00000 n \n", pdf->offsets[i]);
    cq_priv_print(out,
                  "trailer\n<< /Size %d /Root 1 0 R >>\n"
                  "startxref\n%d\n%%%%EOF\n",
                  pdf->count + 1, start);
}

void cq_priv_pdf(const CqDocument *doc)
{
    CqPdf pdf = {0};
    states(&pdf, doc);
    catalog(&pdf, doc);
    content(&pdf, doc);
    trailer(&pdf, doc->out);
}
