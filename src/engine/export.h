#ifndef CQ_EXPORT_H
#define CQ_EXPORT_H

#include "stream.h"

typedef struct CqColorGroup {
    int first;
    int last;
} CqColorGroup;

/**
 * State for one export. Borrow the writer, options and drawing.
 * The layer index belongs to the document until cq_priv_layers_uninit().
 * Factor converts source pixels into document units.
 */
typedef struct CqDocument {
    CqWriter *out;
    const CqDrawing *drawing;
    const CqOptions *options;
    CqFormat format;
    int groups;
    double factor;
    double width;
    double height;
    CqColorGroup *layers;
    int *links;
    int stacked;
} CqDocument;

static inline int cq_priv_full_eps(const CqDocument *doc)
{
    return doc->format == CQ_FMT_EPS && doc->options->v[CQ_EPS_FULL];
}

static inline uint32_t cq_priv_output_color(const CqDocument *doc, int id)
{
    const CqDrawing *d = doc->drawing;
    if (!doc->options->v[CQ_ALPHA] && cq_priv_original_ink(d, id))
        return d->inks[id].value;
    return d->colors[id];
}

int cq_priv_can_stack(const CqDrawing *d);
int cq_priv_layers_init(CqDocument *doc);
void cq_priv_layers_uninit(CqDocument *doc);
int cq_priv_select_group(const CqDocument *doc, int group, uint32_t *color,
                         int *first);
int cq_priv_next_loop(const CqDocument *doc, int id);
int cq_priv_visible(const CqDocument *doc, uint32_t color);
void cq_priv_opacity(const CqDocument *doc, uint32_t alpha);
void cq_priv_rgb(const CqDocument *doc, uint32_t color);
void cq_priv_paint(const CqDocument *doc);
void cq_priv_pdf(const CqDocument *doc);
void cq_priv_emf(const CqDocument *doc);
void cq_priv_dxf(const CqDocument *doc);

#endif
