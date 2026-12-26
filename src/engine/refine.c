#include "refine.h"

#include <assert.h>
#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

int cq_priv_interior(const CqPartition *p, int i, int radius)
{
    int w = p->image->width;
    int x = i % w;
    int y = i / w;
    assert(radius == 1 || radius == 2);
    assert(i >= 0 && i < w * p->image->height);
    for (int v = y - radius; v <= y + radius; ++v) {
        if (v < 0 || v >= p->image->height)
            continue;
        for (int u = x - radius; u <= x + radius; ++u) {
            if (u >= 0 && u < w && p->labels[v * w + u] != p->labels[i])
                return 0;
        }
    }
    return 1;
}

static float median(const int *histogram, int half)
{
    for (int i = 0; i < 256; ++i) {
        half -= histogram[i];
        if (half < 0)
            return (float)i * (1.0f / 255.0f);
    }
    assert(0);
    return 1;
}

static CqTint medians(int histogram[4][256], int n)
{
    CqTint result;
    for (int c = 0; c < 4; ++c)
        result.channel[c] = median(histogram[c], n / 2);
    return result;
}

CqTint cq_priv_single_region(const CqPartition *part)
{
    int n = part->image->width * part->image->height;
    assert(part->count == 1 && part->regions[0].count == n);
    if (n < 3)
        return cq_priv_center(part->regions);
    int histogram[4][256] = {{0}};
    for (int i = 0; i < n; ++i) {
        uint32_t pixel = part->image->pixels[i];
        for (int c = 0; c < 4; ++c)
            ++histogram[c][(pixel >> (c * 8)) & 255u];
    }
    return medians(histogram, n);
}

static CqTint representative(const CqRefine *r, int id)
{
    const CqGroup *g = &r->groups[id];
    const CqRegion *reg = &r->part->regions[id];
    assert(reg->count > 0 && g->first >= 0);
    if (g->inside < 3)
        return cq_priv_center(reg);
    int histogram[4][256] = {{0}};
    int i = g->first;
    for (int j = 0; j < reg->count; ++j) {
        assert(i >= 0);
        if (r->seen[i]) {
            uint32_t pixel = r->part->image->pixels[i];
            for (int c = 0; c < 4; ++c)
                ++histogram[c][(pixel >> (c * 8)) & 255u];
        }
        i = r->next[i];
    }
    return medians(histogram, g->inside);
}

void cq_priv_index_regions(CqRefine *r, int radius)
{
    const CqPartition *p = r->part;
    int n = p->image->width * p->image->height;
    assert(p->count > 0 && p->count <= n);
    for (int i = 0; i < p->count; ++i)
        r->groups[i] = (CqGroup){.first = -1, .last = -1};
    for (int i = n - 1; i >= 0; --i) {
        int id = p->labels[i];
        assert(id >= 0 && id < p->count);
        CqGroup *g = &r->groups[id];
        r->next[i] = g->first;
        g->first = i;
        if (g->last < 0)
            g->last = i;
        r->seen[i] = (unsigned char)cq_priv_interior(p, i, radius);
        g->inside += r->seen[i];
    }
    for (int i = 0; i < p->count; ++i) {
        if (p->regions[i].count)
            r->groups[i].color = representative(r, i);
    }
    (void)memset(r->seen, 0, (size_t)n);
}

void cq_priv_refine_uninit(CqRefine *r)
{
    free(r->groups);
    free(r->next);
    free(r->area);
    free(r->candidates);
    free(r->seen);
    *r = (CqRefine){0};
}

static int reserve_groups(CqRefine *r)
{
    int count = r->part->count;
    assert(count > 0 && count <= r->part->capacity);
    if (count <= r->capacity)
        return CQ_OK;
    CqGroup *groups = cq_priv_array_alloc(count, sizeof(*groups));
    int *candidates = cq_priv_array_alloc(count, sizeof(*candidates));
    if (!groups || !candidates) {
        free(groups);
        free(candidates);
        return CQ_MEMORY;
    }
    free(r->groups);
    free(r->candidates);
    r->groups = groups;
    r->candidates = candidates;
    r->capacity = count;
    return CQ_OK;
}

static int rebuild(CqRefine *r, int by_color)
{
    int status = cq_priv_rebuild(r->part, by_color);
    if (status < 0)
        return status;
    status = reserve_groups(r);
    if (status < 0)
        return status;
    cq_priv_recount(r->part);
    cq_priv_index_regions(r, 1);
    return CQ_OK;
}

int cq_priv_refine_init(CqRefine *r, CqPartition *part)
{
    assert(part && part->regions && part->labels);
    assert(part->count > 0 && part->count <= part->capacity);
    int n = part->image->width * part->image->height;
    *r = (CqRefine){.part = part};
    r->next = cq_priv_array_alloc(n, sizeof(*r->next));
    r->area = cq_priv_array_alloc(n, sizeof(*r->area));
    r->seen = cq_priv_array_alloc(n, sizeof(*r->seen));
    if (!r->next || !r->area || !r->seen || reserve_groups(r) < 0) {
        cq_priv_refine_uninit(r);
        return CQ_MEMORY;
    }
    cq_priv_index_regions(r, 1);
    return CQ_OK;
}

double cq_priv_score(const CqRefine *r, int i, int from, int to,
                     CqPatchKind kind)
{
    const CqPartition *p = r->part;
    int ids[CQ_NEIGHBORS];
    int radius = kind == CQ_PATCH_WIDE ? 2 : 1;
    int count = cq_priv_neighbors(p->image, p->labels, i, from, to, radius,
                                  ids);
    assert(count > 0 && count <= CQ_NEIGHBORS);
    CqTint colors[CQ_NEIGHBORS];
    int k = 0;
    do {
        int id = ids[k];
        colors[k] = kind == CQ_PATCH_ORIGINAL ? p->regions[id].color :
                                                r->groups[id].color;
    } while (++k < count);
    return cq_priv_mix_cost(colors, count, p->image->pixels[i]);
}

static void include(CqRefine *r, CqPatch *patch, int pixel)
{
    if (r->seen[pixel])
        return;
    assert(patch->count < r->part->image->width * r->part->image->height);
    r->area[patch->count++] = pixel;
    r->seen[pixel] = 1;
    int id = r->part->labels[pixel];
    if (id == patch->from)
        return;
    CqGroup *g = &r->groups[id];
    if (!g->marked || pixel < g->contact)
        g->contact = pixel;
    if (!g->marked) {
        assert(patch->choices < r->part->count);
        r->candidates[patch->choices++] = id;
        g->marked = 1;
    }
}

static void neighbors(CqRefine *r, CqPatch *patch, int i)
{
    const CqPartition *p = r->part;
    int w = p->image->width;
    int x = i % w;
    int y = i / w;
    for (int v = y - 1; v <= y + 1; ++v) {
        if (v < 0 || v >= p->image->height)
            continue;
        for (int u = x - 1; u <= x + 1; ++u) {
            if (u < 0 || u >= w)
                continue;
            int other = v * w + u;
            if (p->labels[other] != patch->from)
                include(r, patch, other);
        }
    }
}

CqPatch cq_priv_patch_init(CqRefine *r, int id, CqPatchKind kind)
{
    CqPatch patch = {.from = id};
    const CqPartition *p = r->part;
    const CqRegion *reg = &p->regions[id];
    int i = r->groups[id].first;
    for (int step = 0; step < reg->count; ++step) {
        assert(i >= 0 && p->labels[i] == id);
        if (kind != CQ_PATCH_ALL && cq_priv_interior(p, i, 1)) {
            ++patch.inside;
            CqTint ok = cq_priv_oklab_pixel(p->image->pixels[i]);
            for (int c = 0; c < 4; ++c)
                patch.sum.channel[c] += ok.channel[c];
        } else {
            include(r, &patch, i);
            neighbors(r, &patch, i);
        }
        i = r->next[i];
    }
    assert(i < 0 && patch.inside <= reg->count);
    for (int j = 0; j < patch.choices; ++j)
        r->groups[r->candidates[j]].marked = 0;
    for (int j = 0; j < patch.count; ++j) {
        int pixel = r->area[j];
        r->seen[pixel] = 0;
        if (kind != CQ_PATCH_ALL)
            patch.energy += (float)cq_priv_score(r, pixel, -1, -1, kind);
    }
    return patch;
}

static double change(const CqRefine *r, const CqPatch *patch, int to,
                     double limit)
{
    CqTint a = cq_priv_oklab_tint(r->groups[patch->from].color);
    CqTint b = cq_priv_oklab_tint(r->groups[to].color);
    /* Core variance is the same for both representatives. Compare only their
       distances from the core mean in perceptual Oklab space. */
    double bias = 0;
    if (patch->inside) {
        double scale = 1.0 / patch->inside;
        for (int c = 0; c < 4; ++c) {
            double mean = patch->sum.channel[c] * scale;
            double first = a.channel[c] - mean;
            double second = b.channel[c] - mean;
            bias += patch->inside * (second * second - first * first);
        }
    }
    double cost = bias - patch->energy;
    for (int i = 0; i < patch->count && cost <= limit; ++i)
        cost += (float)cq_priv_score(r, r->area[i], patch->from, to,
                                     CQ_PATCH_BORDER);
    return cost;
}

double cq_priv_trial(CqRefine *r, int from, int to)
{
    assert(from != to && from >= 0 && from < r->part->count);
    assert(to >= 0 && to < r->part->count);
    CqPatch patch = cq_priv_patch_init(r, from, CQ_PATCH_BORDER);
    return change(r, &patch, to, DBL_MAX);
}

/* A trial reads neighbors of pixels in its footprint, which already includes a
   ring. Merging can only change costs within two pixels or in the receiving
   group. */
static void invalidate(CqRefine *r, int i)
{
    const CqPartition *p = r->part;
    int w = p->image->width;
    int h = p->image->height;
    int x = i % w;
    int y = i / w;
    int top = y > 1 ? y - 2 : 0;
    int left = x > 1 ? x - 2 : 0;
    for (int v = top; v <= y + 2 && v < h; ++v) {
        for (int u = left; u <= x + 2 && u < w; ++u)
            r->groups[p->labels[v * w + u]].next_size = 0;
    }
}

static void combine(CqRefine *r, int from, int to)
{
    CqPartition *p = r->part;
    CqRegion *src = &p->regions[from];
    CqRegion *dst = &p->regions[to];
    CqGroup *old = &r->groups[from];
    CqGroup *next = &r->groups[to];
    assert(from != to && old->first >= 0 && next->last >= 0);
    int i = old->first;
    for (int j = 0; j < src->count; ++j) {
        assert(i >= 0 && p->labels[i] == from);
        invalidate(r, i);
        p->labels[i] = to;
        i = r->next[i];
    }
    r->next[next->last] = old->first;
    next->last = old->last;
    next->inside += old->inside;
    next->next_size = 0;
    dst->count += src->count;
    *src = (CqRegion){0};
    *old = (CqGroup){.first = -1, .last = -1};
}

static int sweep(CqRefine *r)
{
    CqPartition *p = r->part;
    int small = r->pass + 1;
    int source = r->round < 2 ? small : (r->round == 2 ? CQ_PIXELS : 4);
    int target = r->round == 0 ? small : CQ_PIXELS;
    int merges = 0;
    for (int id = 0; id < p->count; ++id) {
        int n = p->regions[id].count;
        if (!n || n > source || target < r->groups[id].next_size)
            continue;
        CqPatch patch = cq_priv_patch_init(r, id, CQ_PATCH_BORDER);
        int selected = -1;
        int next_size = CQ_PIXELS + 1;
        double limit = 0.1f;
        for (int j = 0; j < patch.choices; ++j) {
            int to = r->candidates[j];
            int size = p->regions[to].count;
            if (size > target) {
                if (size < next_size)
                    next_size = size;
                continue;
            }
            double delta = change(r, &patch, to, limit);
            /* The first contact pixel in raster order breaks ties even after
               concatenating lists. */
            if (delta < limit ||
                (selected >= 0 && delta == limit &&
                 r->groups[to].contact < r->groups[selected].contact)) {
                selected = to;
                limit = delta;
            }
        }
        if (selected >= 0) {
            combine(r, id, selected);
            ++merges;
        } else {
            /* Retained groups only grow during this pass. */
            r->groups[id].next_size = next_size;
        }
    }
    return merges;
}

static void save_colors(CqRefine *r)
{
    CqPartition *p = r->part;
    assert(p->count > 0 && p->count <= r->capacity);
    for (int i = 0; i < p->count; ++i) {
        CqRegion *reg = &p->regions[i];
        assert(reg->count > 0 && reg->parent == i);
        reg->color = r->groups[i].color;
    }
}

int cq_priv_refine_step(CqRefine *r)
{
    assert(r && r->part && r->groups);
    assert(r->round >= 0 && r->round < CQ_REFINE_ROUNDS);
    int merges = sweep(r);
    ++r->pass;
    if (merges && r->pass < CQ_REFINE_PASSES)
        return 1;
    ++r->round;
    r->pass = 0;
    if (r->round == 2)
        return 1;
    if (r->round == 3) {
        /* The thin stroke test retains the central region. Only diagonals
           remain unresolved. */
        (void)cq_priv_diagonals(r->part->image, r->part->labels);
    }
    int status = rebuild(r, 0);
    if (status < 0)
        return status;
    return r->round == CQ_REFINE_ROUNDS ? CQ_OK : 1;
}

enum { CQ_MAX_CENTERS = 100 };

/* Sort by decreasing interior pixel count and break ties with larger indices
   first. */
static int frequent(const CqRefine *r, int *ids)
{
    int count = 0;
    for (int i = r->part->count - 1; i >= 0; --i) {
        int n = r->groups[i].inside;
        if (n < 3)
            continue;
        int j = count;
        for (; j > 0 && n > r->groups[ids[j - 1]].inside; --j) {
            if (j < CQ_MAX_CENTERS)
                ids[j] = ids[j - 1];
        }
        if (j < CQ_MAX_CENTERS)
            ids[j] = i;
        if (count < CQ_MAX_CENTERS)
            ++count;
    }
    assert(count <= CQ_MAX_CENTERS && count <= r->part->count);
    return count;
}

static void cluster(CqRefine *r)
{
    int ids[CQ_MAX_CENTERS];
    int count = frequent(r, ids);
    if (!count)
        return;
    /* Measure the gain threshold on colors before grouping. Only the new trial
       accounts for previous replacements. */
    save_colors(r);
    for (int i = 0; i < r->part->count; ++i) {
        if (r->groups[i].inside >= 3 || !r->part->regions[i].count)
            continue;
        CqPatch patch = cq_priv_patch_init(r, i, CQ_PATCH_ORIGINAL);
        int target = i;
        double limit = -0.1f;
        for (int k = 0; k < count; ++k) {
            int id = ids[k];
            double delta = change(r, &patch, id, limit);
            if (delta < limit) {
                target = id;
                limit = delta;
            }
        }
        r->groups[i].color = r->groups[target].color;
    }
}

/* Region assignment rounds differences in single precision and accumulates
   their squares in double precision. Pixel assignment during palette search
   also rounds the squares and their sum. */
int cq_priv_nearest_region(const CqTint *colors, int count, CqTint v)
{
    assert(count > 0 && count <= CQ_PALETTE);
    CqTint target = cq_priv_oklab_tint(v);
    int index = 0;
    double best = DBL_MAX;
    for (int i = 0; i < count && best > 0; ++i) {
        CqTint c = cq_priv_oklab_tint(colors[i]);
        double error = 0;
        for (int ch = 0; ch < 4; ++ch) {
            double delta = (double)target.channel[ch] - (double)c.channel[ch];
            error += delta * delta;
        }
        if (error < best) {
            best = error;
            index = i;
        }
    }
    assert(index >= 0 && index < count);
    return index;
}

/* Before testing fringes, combine adjacent components assigned the same color
   and remeasure their interiors on the image. Compare fixed palettes by index
   and unlimited palettes by BGRA. */
static int regroup(CqRefine *r, const CqPalette *palette)
{
    CqPartition *p = r->part;
    assert(palette->count >= 0 && palette->count <= CQ_PALETTE);
    assert(p->count > 0 && p->count <= r->capacity);
    CqTint centers[CQ_PALETTE];
    for (int i = 0; i < palette->count; ++i)
        centers[i] = cq_priv_palette_tint(palette->colors[i]);
    if (!palette->count)
        cluster(r);
    for (int j = 0; j < p->count; ++j) {
        CqTint v = r->groups[j].color;
        if (palette->count) {
            int k = cq_priv_nearest_region(centers, palette->count, v);
            p->regions[j].key = (uint32_t)k;
        } else {
            p->regions[j].key = cq_priv_pixel(cq_priv_expand(v));
        }
    }
    return rebuild(r, 1);
}

int cq_priv_adjust(CqRefine *r, const CqProfile *profile,
                   const CqPalette *palette)
{
    assert(r && r->part && r->round == CQ_REFINE_ROUNDS);
    assert(profile->rejection >= 0 && profile->rejection < 2);
    if (r->part->count == 1) {
        save_colors(r);
        return CQ_OK;
    }
    if (!profile->rejection) {
        if (palette->count || profile->cluster) {
            int code = regroup(r, palette);
            if (code < 0)
                return code;
        }
        int status = cq_priv_shadows(r, (8 - profile->code) % 3);
        if (status < 0)
            return status;
        if (status > 0) {
            status = rebuild(r, 0);
            if (status < 0)
                return status;
        }
    }
    if (profile->cluster || palette->count)
        cluster(r);
    save_colors(r);
    return CQ_OK;
}
