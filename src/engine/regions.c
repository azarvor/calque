#include "core.h"

#include <assert.h>
#include <stdlib.h>

/* A new color differs from both its left and upper neighbors. This bound
   reduces the hash table size for large solid areas. */
static int capacity(const CqImage *image)
{
    int w = image->width;
    int total = w + image->height;
    int colors = 0;
    for (int i = 0; i < w * image->height; ++i) {
        uint32_t v = image->pixels[i];
        int left = i % w == 0 || image->pixels[i - 1] != v;
        int top = i < w || image->pixels[i - w] != v;
        total += left + top;
        if (total > CQ_EDGES)
            return CQ_LIMIT;
        colors += left && top;
    }
    int size = 16;
    for (int j = 0; j < 19 && size < colors * 2; ++j)
        size *= 2;
    assert(colors > 0 && size >= 2 * colors);
    return size;
}

static int index_of(CqDrawing *d, const CqImage *image, int i, int *slots,
                    unsigned mask)
{
    uint32_t pixel = image->pixels[i];
    uint32_t key = (pixel ^ (pixel >> 16)) * 0x9e3779b1u;
    key ^= key >> 15;
    for (unsigned j = 0; j <= mask && j < 256; ++j) {
        unsigned k = (key + j) & mask;
        int first = slots[k] - 1;
        if (first < 0) {
            slots[k] = i + 1;
            return d->count++;
        }
        if (image->pixels[first] == pixel)
            return d->labels[first];
    }
    return CQ_LIMIT;
}

static int load(CqDrawing *d, const CqImage *image)
{
    int size = capacity(image);
    if (size < 0)
        return size;
    int *slots = cq_priv_array_alloc(size, sizeof(*slots));
    if (!slots)
        return CQ_MEMORY;
    int n = image->width * image->height;
    for (int i = 0; i < n; ++i) {
        int id = index_of(d, image, i, slots, (unsigned)size - 1u);
        if (id < 0) {
            free(slots);
            return id;
        }
        d->labels[i] = id;
        unsigned alpha = image->pixels[i] >> 24;
        if (d->analysis.alpha_kind < 2 && alpha < 255)
            d->analysis.alpha_kind = alpha == 0 ? 1 : 2;
    }
    free(slots);
    assert(d->count > 0 && d->count <= n);
    d->colors = cq_priv_array_alloc(d->count, sizeof(*d->colors));
    if (!d->colors)
        return CQ_MEMORY;
    for (int i = 0; i < n; ++i)
        d->colors[d->labels[i]] = image->pixels[i];
    d->analysis.colors = d->count;
    return CQ_OK;
}

CqDrawing *cq_trace_alloc(const CqImage *regions, const CqOptions *options,
                          unsigned flags, int *status)
{
    cq_priv_status(status, CQ_INVALID);
    if (flags > CQ_SELECTABLE || !regions || !regions->pixels)
        return NULL;
    int code = cq_priv_dimensions(regions->width, regions->height);
    if (code < 0) {
        cq_priv_status(status, code);
        return NULL;
    }
    CqDrawing *d = cq_priv_drawing_alloc(regions->width, regions->height);
    if (!d) {
        cq_priv_status(status, CQ_MEMORY);
        return NULL;
    }
    CqOptions defaults;
    if (!options) {
        cq_priv_options_init(&defaults);
        options = &defaults;
    }
    int kind = options->v[CQ_CATEGORY];
    int quality = options->v[CQ_QUALITY];
    d->analysis.category = kind == CQ_AUTO ? 2 : kind;
    d->analysis.quality = quality == CQ_AUTO ? 0 : quality;
    if (options->v[CQ_ADVANCED]) {
        d->analysis.category = 1;
        d->analysis.quality = 1;
    }
    int preset = 8 - 3 * d->analysis.category - d->analysis.quality;
    CqOptions opts = *options;
    if (opts.v[CQ_ADVANCED])
        cq_priv_advanced(&opts);
    cq_priv_profile_init(&d->profile, preset, &opts);
    d->selectable = flags == CQ_SELECTABLE;
    code = load(d, regions);
    if (code >= 0)
        code = cq_priv_paths_init(d, NULL);
    if (code >= 0)
        d->analysis.regions = d->paths.components;
    else
        cq_drawing_free(&d);
    cq_priv_status(status, code);
    return d;
}
