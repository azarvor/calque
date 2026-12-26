#include "segment.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

#include "boundary.h"
#include "palette.h"
#include "refine.h"
#include "work.h"

/* A new trace owns its drawing. A palette trial or retrace uses draft
   instead. A retrace borrows labels and colors from owner and only swaps
   in completed paths when the caller takes the result. */
struct CqWork {
    const CqImage *source;
    CqOptions options;
    CqImage *prepared;
    CqDrawing *drawing;
    CqDrawing *owner;
    CqDrawing draft;
    CqProposals *proposals;
    CqPartition part;
    CqPalette palette;
    CqPaletteSearch search;
    CqRefine refine;
    CqTrace trace;
    CqStage stage;
    int failure; ///< First error. Never resume a partially failed stage.
};

static int code_for(CqDrawing *d, const CqImage *image, const CqOptions *opts)
{
    int category = opts->v[CQ_CATEGORY];
    int quality = opts->v[CQ_QUALITY];
    if (opts->v[CQ_ADVANCED])
        return 4;
    if (category == CQ_AUTO || quality == CQ_AUTO) {
        int status = cq_priv_classify(&d->analysis, image, d->labels);
        if (status < 0)
            return status;
        if (category == CQ_AUTO)
            category = d->analysis.category;
        if (quality == CQ_AUTO)
            quality = d->analysis.quality;
    }
    d->analysis.category = category;
    d->analysis.quality = quality;
    return 8 - 3 * category - quality;
}

static void fill_background(CqWork *w)
{
    uint32_t bg = w->drawing->background;
    if (!bg || w->drawing->analysis.alpha_kind != 1)
        return;
    int n = w->prepared->width * w->prepared->height;
    for (int i = 0; i < n; ++i) {
        if (!w->prepared->pixels[i])
            w->prepared->pixels[i] = bg;
    }
}

static int begin_palette(CqWork *w)
{
    const CqOptions *opts = &w->options;
    CqAnalysis *a = &w->drawing->analysis;
    CqPalettePass pass = w->search.pass;
    int aa = opts->v[CQ_PALETTE_AA];
    if (aa < 0)
        aa = a->category == 1 ||
             (a->category == 0 && pass == CQ_INITIAL_PALETTE);
    int status = cq_priv_search_init(&w->search, &w->palette, w->prepared, opts,
                                     aa, pass);
    a->peaks = w->palette.peaks;
    if (pass == CQ_FINAL_PALETTE) {
        assert(a->palette_seed && a->palette_seed < CQ_SEED_MODULUS);
        assert(!opts->count && !opts->v[CQ_COLORS]);
        w->search.seed = a->palette_seed;
    }
    return status;
}

static int palette_for(CqWork *w)
{
    const CqOptions *opts = &w->options;
    CqAnalysis *a = &w->drawing->analysis;
    int requested = opts->v[CQ_COLORS];
    if (!opts->count && a->colors == 1 &&
        (!requested || requested == CQ_FLEXIBLE)) {
        w->palette.count = 1;
        w->palette.colors[0] = w->prepared->pixels[0];
        if (!requested)
            a->peaks = w->prepared->width * w->prepared->height >= 2;
        return CQ_OK;
    }
    if (!opts->count && requested == CQ_FLEXIBLE) {
        a->contour_seed = opts->proposal.seed;
        return CQ_OK;
    }
    int status = w->search.hist.image ?
                     cq_priv_search_step(&w->search, &w->palette,
                                         &a->suggestions) :
                     begin_palette(w);
    if (status > 0)
        return status;
    CqPalettePass pass = w->search.pass;
    a->contour_seed = w->search.seed;
    cq_priv_search_uninit(&w->search);
    if (status == CQ_OK && pass == CQ_INITIAL_PALETTE) {
        a->initial_choice = a->suggestions.selected;
        a->palette_seed = a->contour_seed;
        fill_background(w);
        /* Classification selects the mode. Only a fixed recommendation triggers
           the second search on the chosen background. */
        if (a->initial_choice && a->initial_choice != CQ_FLEXIBLE) {
            w->search.pass = CQ_FINAL_PALETTE;
            a->suggestions = (CqSuggestions){0};
            return 1;
        }
    }
    return status;
}

static int assign_fixed(CqDrawing *d, const CqImage *image, const CqPalette *p,
                        CqPartition *part)
{
    assert(p->count > 0 && p->count <= CQ_PALETTE);
    assert(d->labels && d->colors);
    CqTint centers[CQ_PALETTE];
    d->count = p->count;
    for (int i = 0; i < p->count; ++i) {
        d->colors[i] = p->colors[i];
        centers[i] = cq_priv_palette_tint(p->colors[i]);
    }
    int n = image->width * image->height;
    if (part->count) {
        for (int i = 0; i < part->count; ++i) {
            CqRegion *r = &part->regions[i];
            r->parent = cq_priv_nearest_region(centers, p->count, r->color);
        }
        for (int i = 0; i < n; ++i)
            d->labels[i] = part->regions[d->labels[i]].parent;
    } else {
        uint32_t previous = 0;
        int last = -1;
        for (int i = 0; i < n; ++i) {
            uint32_t pixel = image->pixels[i];
            if (last < 0 || pixel != previous) {
                last = cq_priv_nearest(centers, p->count,
                                       cq_priv_normalized(pixel));
                previous = pixel;
            }
            d->labels[i] = last;
        }
    }
    if (d->profile.rejection == 2)
        (void)cq_priv_diagonals(image, d->labels);
    return CQ_OK;
}

/* Disjoint regions of identical color remain distinct components. The table
   avoids duplicating their palette entry on export. */
static int intern(CqDrawing *d, int *slots, unsigned mask, uint32_t pixel)
{
    uint32_t key = (pixel ^ (pixel >> 16)) * 0x9e3779b1u;
    key ^= key >> 15;
    for (unsigned j = 0; j <= mask && j < 256; ++j) {
        unsigned slot = (key + j) & mask;
        int id = slots[slot] - 1;
        if (id < 0) {
            slots[slot] = d->count + 1;
            break;
        }
        if (d->colors[id] == pixel)
            return id;
    }
    d->colors[d->count] = pixel;
    return d->count++;
}

static int assign_free(CqDrawing *d, const CqPartition *part)
{
    assert(part->count > 0 && part->count <= CQ_PIXELS);
    assert(d->count == 0 && d->colors);
    int capacity = 16;
    for (int i = 0; i < 21 && capacity < part->count * 2; ++i)
        capacity *= 2;
    int *slots = cq_priv_array_alloc(capacity, sizeof(*slots));
    if (!slots)
        return CQ_MEMORY;
    for (int i = 0; i < part->count; ++i) {
        CqRegion *r = &part->regions[i];
        uint32_t pixel = cq_priv_pixel(cq_priv_expand(r->color));
        r->parent = intern(d, slots, (unsigned)capacity - 1u, pixel);
    }
    free(slots);
    for (int i = 0; i < d->width * d->height; ++i)
        d->labels[i] = part->regions[d->labels[i]].parent;
    return CQ_OK;
}

static int assign_colors(CqDrawing *drawing, const CqImage *image,
                         const CqPalette *palette, CqPartition *part)
{
    int count = palette->count ? palette->count : part->count;
    drawing->colors = cq_priv_array_alloc(count, sizeof(*drawing->colors));
    if (!drawing->colors)
        return CQ_MEMORY;
    if (palette->count)
        return assign_fixed(drawing, image, palette, part);
    return assign_free(drawing, part);
}

void cq_priv_work_free(CqWork **ptr)
{
    if (!ptr || !*ptr)
        return;
    CqWork *w = *ptr;
    cq_priv_search_uninit(&w->search);
    cq_priv_trace_uninit(&w->trace);
    cq_priv_refine_uninit(&w->refine);
    cq_priv_partition_uninit(&w->part);
    if (w->owner || w->proposals)
        cq_priv_paths_uninit(&w->draft.paths);
    else
        cq_drawing_free(&w->drawing);
    cq_image_free(&w->prepared);
    free(w);
    *ptr = NULL;
}

static CqWork *create(const CqImage *source, const CqOptions *options,
                      CqProposals *proposals, int *status)
{
    int code = source && source->pixels ?
                   cq_priv_dimensions(source->width, source->height) :
                   CQ_INVALID;
    if (code < 0) {
        cq_priv_status(status, code);
        return NULL;
    }
    cq_priv_status(status, CQ_MEMORY);
    CqWork *w = calloc(1, sizeof(*w));
    if (!w)
        return NULL;
    w->proposals = proposals;
    w->drawing = proposals ?
                     &w->draft :
                     cq_priv_drawing_alloc(source->width, source->height);
    w->prepared = cq_image_alloc(source->width, source->height, 0, NULL);
    if (!w->drawing || !w->prepared) {
        cq_priv_work_free(&w);
        return NULL;
    }
    w->stage = CQ_STAGE_PREPARING;
    w->source = source;
    if (options)
        w->options = *options;
    else
        cq_priv_options_init(&w->options);
    if (w->options.v[CQ_ADVANCED]) {
        cq_priv_advanced(&w->options);
        w->drawing->analysis.category = 1;
        w->drawing->analysis.quality = 1;
    }
    cq_priv_status(status, CQ_OK);
    return w;
}

CqWork *cq_priv_work_alloc(const CqImage *source, const CqOptions *options,
                           unsigned flags, int *status)
{
    if (flags & ~CQ_SELECTABLE) {
        cq_priv_status(status, CQ_INVALID);
        return NULL;
    }
    CqWork *work = create(source, options, NULL, status);
    if (work)
        work->drawing->selectable = flags == CQ_SELECTABLE;
    return work;
}

CqWork *cq_priv_proposals_alloc(const CqImage *image, const CqOptions *options,
                                const CqAnalysis *current, CqProposals *result,
                                int *status)
{
    if (!options || !current || !result || current->category < 0 ||
        current->category >= CQ_AUTO) {
        cq_priv_status(status, CQ_INVALID);
        return NULL;
    }
    CqOptions opts = *options;
    opts.count = 0;
    opts.proposal = (CqSelection){0};
    opts.v[CQ_COLORS] = 0;
    opts.v[CQ_SUGGESTION] = 0;
    if (opts.v[CQ_CATEGORY] == CQ_AUTO)
        opts.v[CQ_CATEGORY] = current->category;
    if (opts.v[CQ_QUALITY] == CQ_AUTO)
        opts.v[CQ_QUALITY] = current->quality;
    /* A guided search reuses classification and the first partition. This trial
       requires no label map allocation. */
    return create(image, &opts, result, status);
}

CqWork *cq_priv_retrace_alloc(CqDrawing *d, const CqImage *source,
                              const CqOptions *opts, int *status)
{
    if (!source || !source->pixels || !d || !d->labels || !d->colors || !opts ||
        d->width != source->width || d->height != source->height) {
        cq_priv_status(status, CQ_INVALID);
        return NULL;
    }
    cq_priv_status(status, CQ_MEMORY);
    CqWork *w = calloc(1, sizeof(*w));
    if (!w)
        return NULL;
    w->source = source;
    w->owner = d;
    w->draft = *d;
    w->draft.paths = (CqPaths){0};
    w->drawing = &w->draft;
    w->stage = CQ_STAGE_OUTLINING;
    w->options = *opts;
    if (w->options.v[CQ_ADVANCED])
        cq_priv_advanced(&w->options);
    cq_priv_profile_init(&w->draft.profile, d->profile.code, &w->options);
    cq_priv_status(status, CQ_OK);
    return w;
}

static int choose(CqWork *w)
{
    int code = code_for(w->drawing, w->prepared, &w->options);
    if (code < 0)
        return code;
    cq_priv_profile_init(&w->drawing->profile, code, &w->options);
    uint32_t bg = w->options.background;
    CqAnalysis *a = &w->drawing->analysis;
    /* With manual settings or a fixed background, the prepared colors do not
       reveal source opacity. */
    if (!a->colors || (bg && bg != CQ_BACKGROUND_AUTO))
        a->alpha_kind = cq_priv_alpha_kind(w->source);
    if (bg == CQ_BACKGROUND_AUTO) {
        int aa = code >= 3 && code <= 5 && !w->options.v[CQ_ADVANCED];
        bg = aa && a->alpha_kind == 1 ? 0xffffffffu : 0;
        w->options.background = bg;
    }
    w->drawing->background = bg;
    const int *v = w->options.v;
    if (v[CQ_CATEGORY] == CQ_AUTO && v[CQ_QUALITY] == CQ_AUTO &&
        !v[CQ_ADVANCED] && !v[CQ_COLORS] && !w->options.count && a->colors > 1)
        w->search.pass = CQ_INITIAL_PALETTE;
    else
        fill_background(w);
    return CQ_OK;
}

static int tile(CqWork *w)
{
    CqDrawing *d = w->drawing;
    if (d->analysis.colors == 1)
        return CQ_OK;
    if (w->palette.count && d->profile.rejection == 2)
        return CQ_OK;
    return cq_priv_partition_start(&w->part, w->prepared, d->labels,
                                   &d->profile);
}

static int refine(CqWork *w)
{
    if (!w->refine.part) {
        if (w->drawing->profile.rejection == 2 || w->part.count <= 1)
            return CQ_OK;
        int code = cq_priv_refine_init(&w->refine, &w->part);
        if (code < 0)
            return code;
    }
    return cq_priv_refine_step(&w->refine);
}

/* Several sRGB colors become indistinguishable at low opacity. Preserve the
   actual source color on an exact match. */
static void recover(CqDrawing *d, const CqImage *src)
{
    assert(d->width == src->width && d->height == src->height);
    assert(d->colors && d->labels && d->inks && d->ink_count == d->count);
    for (int i = 0; i < src->width * src->height; ++i) {
        uint32_t pixel = src->pixels[i];
        if ((pixel >> 24) == 255 || (pixel >> 24) == 0)
            continue;
        int id = d->labels[i];
        if (d->inks[id].value == cq_priv_project(src, i, 0))
            d->colors[id] = pixel;
    }
}

/* Truncating 63 × (255 / 63) in single precision gives 254. Keep regions with
   fully opaque pixels opaque in the preview. */
static void display_opacity(CqDrawing *d, const CqImage *image)
{
    assert(d->ink_count == d->count && d->inks);
    assert(d->width == image->width && d->height == image->height);
    for (int i = 0; i < d->count; ++i)
        d->colors[i] |= 0xff000000u;
    for (int i = 0; i < d->width * d->height; ++i) {
        if (image->pixels[i] >> 24 != 255) {
            int id = d->labels[i];
            d->colors[id] = d->inks[id].value;
        }
    }
}

static int remember_inks(CqWork *w)
{
    CqDrawing *d = w->drawing;
    assert(d->count > 0 && !d->inks);
    assert(!w->options.count || w->options.proposal.seed);
    int partial = 0;
    for (int i = 0; i < d->count && !partial; ++i) {
        unsigned a = d->colors[i] >> 24;
        partial = d->colors[i] && a < 255;
    }
    if (!partial)
        return CQ_OK;
    d->inks = cq_priv_array_alloc(d->count, sizeof(*d->inks));
    if (!d->inks)
        return CQ_MEMORY;
    d->ink_count = d->count;
    for (int i = 0; i < d->count; ++i)
        d->inks[i].value = d->colors[i];
    if (!w->palette.count && d->profile.rejection == 2)
        display_opacity(d, w->prepared);
    return CQ_OK;
}

static int restore_colors(CqWork *w)
{
    CqDrawing *d = w->drawing;
    assert(d->count > 0 && d->colors);
    assert(w->options.count == 0 || w->options.count == d->count);
    if (!w->options.count || w->options.proposal.seed) {
        int status = remember_inks(w);
        if (status < 0)
            return status;
    }
    if (w->options.count) {
        for (int i = 0; i < d->count; ++i) {
            d->colors[i] = w->options.colors[i];
            if (d->inks)
                d->inks[i].display = d->colors[i];
        }
        return CQ_OK;
    }
    int fractional = 0;
    for (int i = 0; i < d->ink_count; ++i) {
        d->colors[i] = cq_priv_straight(d->colors[i]);
        uint32_t a = d->colors[i] >> 24;
        fractional |= a > 0 && a < 255;
    }
    if (fractional)
        recover(d, w->source);
    for (int i = 0; i < d->ink_count; ++i)
        d->inks[i].display = d->colors[i];
    CqSuggestions *s = &d->analysis.suggestions;
    if (s->selected && w->palette.count >= 2 && d->count <= CQ_TOP_COLORS)
        (void)memcpy(s->colors[d->count], d->colors,
                     (size_t)d->count * sizeof(*d->colors));
    return CQ_OK;
}

static int assign(CqWork *w)
{
    CqDrawing *d = w->drawing;
    if (w->part.count)
        d->analysis.regions = w->part.count;
    int code = assign_colors(d, w->prepared, &w->palette, &w->part);
    if (code == CQ_OK && d->profile.minimum > 1 && d->count > 1 &&
        (w->palette.count || d->profile.rejection != 2))
        code = cq_priv_minimum_colors(&w->part, w->prepared, d);
    if (code == CQ_OK)
        code = restore_colors(w);
    cq_priv_partition_uninit(&w->part);
    /* The smoother measures deviations on the segmentation grid. Without
       filtering, projecting the source recovers that grid. */
    if (!d->profile.noise || d->analysis.colors == 1 || d->width < 5 ||
        d->height < 5)
        cq_image_free(&w->prepared);
    return code;
}

/* The extra pass for sharp artwork scales and truncates each channel separately
   to a byte. */
static CqTint sharp_color(const CqRegion *region)
{
    assert(region->count > 0 && region->count <= CQ_PIXELS);
    float scale = 255.0f / (float)region->count;
    uint32_t pixel = 0;
    for (int c = 0; c < 4; ++c) {
        float value = region->total[c] * scale;
        assert(value >= 0 && value < 256);
        pixel |= (uint32_t)value << (8 * c);
    }
    return cq_priv_normalized(pixel);
}

static int choose_representatives(CqWork *w)
{
    const CqProfile *profile = &w->drawing->profile;
    if (w->refine.part) {
        int status = cq_priv_adjust(&w->refine, profile, &w->palette);
        cq_priv_refine_uninit(&w->refine);
        return status;
    }
    if (!w->part.count)
        return CQ_OK;
    CqRegion *regions = w->part.regions;
    if (profile->rejection != 2) {
        assert(w->part.count == 1);
        regions[0].color = cq_priv_single_region(&w->part);
    } else {
        for (int i = 0; i < w->part.count; ++i) {
            CqRegion *r = &regions[i];
            assert(r->count > 0);
            r->color = profile->diagonal ? sharp_color(r) : cq_priv_center(r);
        }
    }
    return CQ_OK;
}

static int advance(CqWork *w)
{
    CqDrawing *d = w->drawing;
    const CqOptions *opts = &w->options;
    switch (w->stage) {
    case CQ_STAGE_PREPARING:
        return cq_priv_prepare(w->prepared, w->source, opts, 0);
    case CQ_STAGE_CLASSIFYING:
        return choose(w);
    case CQ_STAGE_SEARCHING:
        return palette_for(w);
    case CQ_STAGE_FILTERING:
        if (!d->profile.noise || d->analysis.colors == 1)
            return CQ_OK;
        return cq_priv_prepare(w->prepared, w->source, opts, d->profile.noise);
    case CQ_STAGE_TILING:
        return tile(w);
    case CQ_STAGE_MERGING:
        if (!w->part.count)
            return CQ_OK;
        return cq_priv_partition_step(&w->part, &d->profile);
    case CQ_STAGE_REFINING:
        return refine(w);
    case CQ_STAGE_MIXING:
        return choose_representatives(w);
    case CQ_STAGE_ASSIGNING:
        return assign(w);
    case CQ_STAGE_OUTLINING:
        return cq_priv_trace_init(&w->trace, d,
                                  w->prepared ? w->prepared : w->source);
    case CQ_STAGE_FITTING:
        return cq_priv_trace_step(&w->trace);
    default:
        return CQ_INVALID;
    }
}

static void publish_proposals(CqWork *w)
{
    assert(w->drawing == &w->draft && w->proposals);
    assert(!w->part.count && !w->owner);
    w->proposals->list = w->draft.analysis.suggestions;
    w->proposals->background = w->draft.background;
}

int cq_priv_work_step(CqWork *w)
{
    if (!w || !w->drawing)
        return CQ_INVALID;
    if (w->failure)
        return w->failure;
    if (w->stage == CQ_STAGE_FINISHED)
        return CQ_OK;
    assert(w->source && w->stage >= CQ_STAGE_PREPARING &&
           w->stage <= CQ_STAGE_FITTING);
    int status = advance(w);
    if (status < 0) {
        w->failure = status;
        return status;
    }
    if (status > 0)
        return (int)w->stage;
    if (w->proposals && w->stage == CQ_STAGE_SEARCHING) {
        publish_proposals(w);
        w->stage = CQ_STAGE_FINISHED;
    } else if (w->stage == CQ_STAGE_FITTING) {
        w->drawing->paths = w->trace.paths;
        w->trace.paths = (CqPaths){0};
        w->stage = CQ_STAGE_FINISHED;
    } else {
        w->stage = (CqStage)(w->stage + 1);
    }
    return (int)w->stage;
}

int cq_priv_work_progress(const CqWork *w)
{
    static const int base[] = {100, 0, 3, 15, 25, 30, 34, 53, 65, 67, 72, 76};
    _Static_assert(sizeof base / sizeof *base == CQ_STAGE_FITTING + 1,
                   "Each processing stage needs a progress estimate");
    if (!w)
        return CQ_INVALID;
    if (w->failure)
        return w->failure;
    int value = base[w->stage];
    if (w->stage == CQ_STAGE_SEARCHING) {
        int share = w->search.pass == CQ_SINGLE_PALETTE ? 10 : 5;
        if (w->proposals)
            share = 85;
        if (w->search.pass == CQ_FINAL_PALETTE)
            value += 5;
        if (w->search.hist.image)
            value += share * (w->search.index - 1) / CQ_TOP_COLORS;
    }
    if (w->stage == CQ_STAGE_MERGING && w->part.count)
        value += 19 * w->part.iteration / w->drawing->profile.iterations;
    if (w->stage == CQ_STAGE_REFINING && w->refine.part)
        value += 3 * w->refine.round + 3 * w->refine.pass / CQ_REFINE_PASSES;
    if (w->stage == CQ_STAGE_FITTING) {
        int n = w->drawing->width * w->drawing->height;
        const CqMesh *mesh = &w->trace.mesh;
        int done = mesh->completed + mesh->search.iteration;
        int share = mesh->maximum ? 19 : 0;
        if (share)
            value += share * done / mesh->maximum;
        value += (24 - share) * w->trace.cursor / n;
    }
    assert(value >= 0 && value <= 100);
    return value;
}

CqDrawing *cq_priv_work_take(CqWork *w, CqImage **filtered)
{
    if (filtered)
        *filtered = NULL;
    if (!w || w->stage != CQ_STAGE_FINISHED || w->proposals)
        return NULL;
    CqDrawing *d = w->drawing;
    if (d && w->owner) {
        const CqPaths *old = &w->owner->paths;
        assert(d->paths.components == old->components);
        if (old->pick.hidden) {
            for (int i = 0; i < old->components; ++i)
                cq_priv_face_hide(&d->paths, i, cq_priv_hidden(old, i));
        }
        cq_priv_paths_uninit(&w->owner->paths);
        w->owner->paths = d->paths;
        w->owner->profile = d->profile;
        d->paths = (CqPaths){0};
        d = w->owner;
    } else if (d && filtered) {
        *filtered = w->prepared;
        w->prepared = NULL;
    }
    w->drawing = NULL;
    return d;
}
