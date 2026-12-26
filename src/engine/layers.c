#include "export.h"

#include <assert.h>
#include <stdlib.h>

/* An uncut background would show through shapes whose opacity changed after
   segmentation. Ignore unused palette slots. */
int cq_priv_can_stack(const CqDrawing *d)
{
    if (d->analysis.alpha_kind || d->paths.pick.hidden)
        return 0;
    for (int i = 0; i < d->count; ++i) {
        if (d->paths.first[i] >= 0 && (d->colors[i] >> 24) < 255)
            return 0;
    }
    return 1;
}

/* Two palette indices can yield identical output RGBA values. Use the first
   shape of each color to determine order. */
static int find_layer(CqDocument *doc, int *slots, unsigned size, int id)
{
    const CqLoop *loops = doc->drawing->paths.loops;
    uint32_t color = cq_priv_output_color(doc, loops[id].color);
    uint32_t key = (color ^ (color >> 16)) * 0x9e3779b1u;
    unsigned start = (key ^ (key >> 15)) % size;
    assert(id >= 0 && id < doc->drawing->paths.loop_count);
    assert(size >= 3 && size <= 2 * CQ_EDGES + 1);
    for (unsigned j = 0; j < size && j < 256; ++j) {
        unsigned k = (start + j) % size;
        int index = slots[k] - 1;
        if (index < 0) {
            assert((unsigned)doc->groups < size / 2);
            index = doc->groups++;
            doc->layers[index] = (CqColorGroup){id, id};
            slots[k] = index + 1;
            return index;
        }
        CqColorGroup *layer = &doc->layers[index];
        if (cq_priv_output_color(doc, loops[layer->first].color) == color) {
            doc->links[layer->last] = id;
            layer->last = id;
            return index;
        }
    }
    return CQ_LIMIT;
}

int cq_priv_layers_init(CqDocument *doc)
{
    const CqDrawing *d = doc->drawing;
    const CqPaths *p = &d->paths;
    assert(!doc->layers && !doc->links && p->loop_count > 0);
    assert(p->components > 0 && p->components <= p->loop_count);
    int mode = doc->options->v[CQ_GROUP];
    if (mode != CQ_BY_COLOR) {
        doc->groups = p->loop_count;
        doc->stacked = mode == CQ_STACKED && cq_priv_can_stack(d);
        return CQ_OK;
    }
    int limit = d->count < p->components ? d->count : p->components;
    int size = 2 * limit + 1;
    doc->layers = cq_priv_array_alloc(limit, sizeof(*doc->layers));
    doc->links = cq_priv_array_alloc(p->loop_count, sizeof(*doc->links));
    int *slots = cq_priv_array_alloc(size, sizeof(*slots));
    if (!doc->layers || !doc->links || !slots) {
        free(slots);
        return CQ_MEMORY;
    }
    int status = CQ_OK;
    for (int i = 0; i < p->loop_count; ++i) {
        doc->links[i] = -1;
        int group = find_layer(doc, slots, (unsigned)size, i);
        if (group < 0) {
            status = group;
            break;
        }
    }
    free(slots);
    return status;
}

void cq_priv_layers_uninit(CqDocument *doc)
{
    free(doc->layers);
    free(doc->links);
    doc->layers = NULL;
    doc->links = NULL;
    doc->groups = 0;
    doc->stacked = 0;
}

static int skip_hidden(const CqDocument *doc, int id)
{
    const CqPaths *p = &doc->drawing->paths;
    assert(doc->links && id >= -1);
    assert(id < p->loop_count);
    if (!p->pick.hidden)
        return id;
    for (int i = 0; id >= 0 && i < p->loop_count; ++i) {
        if (!cq_priv_hidden(p, p->loops[id].component))
            return id;
        assert(doc->links[id] == -1 || doc->links[id] > id);
        id = doc->links[id];
    }
    return -1;
}

/* The first occurrence determines color order even when hidden. A group can
   therefore contain no visible path. */
int cq_priv_select_group(const CqDocument *doc, int group, uint32_t *color,
                         int *first)
{
    const CqPaths *p = &doc->drawing->paths;
    assert(color && group >= 0 && group < doc->groups);
    int id = doc->layers ? doc->layers[group].first : group;
    assert(id >= 0 && id < p->loop_count);
    const CqLoop *loop = &p->loops[id];
    if (!doc->layers && (loop->area <= 0 || cq_priv_hidden(p, loop->component)))
        return 0;
    *color = cq_priv_output_color(doc, loop->color);
    if (!cq_priv_visible(doc, *color))
        return 0;
    if (first)
        *first = doc->layers ? skip_hidden(doc, id) : id;
    return 1;
}

int cq_priv_next_loop(const CqDocument *doc, int id)
{
    const CqPaths *p = &doc->drawing->paths;
    assert(id >= 0 && id < p->loop_count);
    if (doc->links)
        return skip_hidden(doc, doc->links[id]);
    if (doc->stacked || id + 1 == p->loop_count)
        return -1;
    return p->loops[id + 1].component == p->loops[id].component ? id + 1 : -1;
}
