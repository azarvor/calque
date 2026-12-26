#include "palette.h"

#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

enum { CQ_TRIALS = 10 };

typedef struct CqPaletteCenters {
    CqTint tint[CQ_PALETTE];
    float weight[CQ_PALETTE];
    int count;
} CqPaletteCenters;

int cq_priv_nearest(const CqTint *colors, int count, CqTint pixel)
{
    assert(count >= 1 && count <= CQ_PALETTE);
    CqTint target = cq_priv_oklab_tint(pixel);
    int index = 0;
    float best = cq_priv_tint_dist(cq_priv_oklab_tint(colors[0]), target);
    for (int i = 1; i < count && best > 0; ++i) {
        float error = cq_priv_tint_dist(cq_priv_oklab_tint(colors[i]), target);
        if (error < best) {
            best = error;
            index = i;
        }
    }
    assert(index < CQ_PALETTE);
    return index;
}

/* Round the difference before accumulating squares. The double precision norm
   determines the edge level. Single precision energy feeds image
   classification. */
static CqGradient contrast(uint32_t a, uint32_t b)
{
    CqGradient g = {0};
    if (a == b)
        return g;
    for (int c = 0; c < 4; ++c) {
        float d = cq_priv_component(a, c) - cq_priv_component(b, c);
        g.norm += (double)d * d;
        g.energy += d * d;
    }
    return g;
}

CqGradient cq_priv_gradient(const CqImage *image, int i)
{
    int w = image->width;
    int x = i % w;
    int y = i / w;
    int dx = w > 1 ? 1 : 0;
    int dy = image->height > 1 ? w : 0;
    const uint32_t *p = image->pixels + i;
    CqGradient a = contrast(*p, p[x + 1 < w ? dx : -dx]);
    CqGradient b = contrast(*p, p[x ? -dx : dx]);
    CqGradient c = contrast(*p, p[y + 1 < image->height ? dy : -dy]);
    CqGradient d = contrast(*p, p[y ? -dy : dy]);
    return (CqGradient){a.energy + b.energy + c.energy + d.energy,
                        a.norm + b.norm + c.norm + d.norm};
}

double cq_priv_edge_energy(const CqImage *image, int i)
{
    return 65025 * cq_priv_gradient(image, i).norm;
}

double cq_priv_edge_weight(double energy)
{
    assert(energy >= 0);
    assert(energy <= 16 * 65025);
    double edge = floor(fmin(255, sqrt(energy / 12)));
    return fmax(0.0032, 1 - edge * 42 / 255);
}

static unsigned char edge_level(const CqImage *image, int i)
{
    double energy = cq_priv_edge_energy(image, i);
    return (unsigned char)fmin(255, sqrt(energy / 12));
}

static int index_of(const CqHistogram *hist, uint32_t pixel)
{
    int shift = hist->shift;
    int size = (int)(1u << (8 - shift));
    int index = 0;
    for (int bit = 24; bit >= 0; bit -= 8) {
        uint32_t component = (pixel >> bit) & 255u;
        index = index * size + (int)(component >> shift);
    }
    assert(index >= 0 && index < hist->size);
    return index;
}

static uint32_t midpoint(const CqHistogram *hist, int index)
{
    int shift = hist->shift;
    int size = (int)(1u << (8 - shift));
    uint32_t half = 1u << (shift - 1);
    uint32_t pixel = 0;
    for (int bit = 0; bit < 32; bit += 8) {
        uint32_t component = ((uint32_t)(index % size) << shift) + half;
        pixel |= component << bit;
        index /= size;
    }
    return pixel;
}

static void histogram_uninit(CqHistogram *hist)
{
    free(hist->ids);
    free(hist->bins);
    free(hist->edges);
    *hist = (CqHistogram){0};
}

static double edge_factor(const CqHistogram *hist, int i)
{
    if (!hist->aa)
        return 1;
    int level = hist->edges[i];
    return hist->weights[level < 7 ? level : 7];
}

static int histogram_init(CqHistogram *hist, const CqImage *image, int aa,
                          int sensitivity, const CqImage *edges)
{
    int n = image->width * image->height;
    int size = sensitivity == 2 ? 4096 : 65536;
    int distinct = cq_priv_distinct(image, NULL);
    if (distinct < 0)
        return distinct;
    assert(n > 0 && n <= CQ_PIXELS);
    assert(distinct > 0 && distinct <= n);
    assert(image->width <= edges->width && image->height <= edges->height);
    *hist = (CqHistogram){.image = image,
                          .size = size,
                          .distinct = distinct,
                          .shift = sensitivity == 2 ? 5 : 4,
                          .aa = aa};
    hist->bins = cq_priv_array_alloc(size, sizeof(*hist->bins));
    hist->ids = cq_priv_array_alloc(size, sizeof(*hist->ids));
    if (aa) {
        /* The first histogram reads n consecutive levels. Recentering uses the
           same coordinates with the original grid spacing. */
        hist->row_offset = image->width == edges->width ? 0 : n;
        hist->edges = cq_priv_array_alloc(n + hist->row_offset,
                                          sizeof(*hist->edges));
    }
    if (!hist->bins || !hist->ids || (aa && !hist->edges)) {
        histogram_uninit(hist);
        return CQ_MEMORY;
    }
    for (int k = 0; k <= 7; ++k)
        hist->weights[k] = cq_priv_edge_weight(12 * k * k);
    for (int i = 0; i < n; ++i) {
        int bin = index_of(hist, image->pixels[i]);
        if (aa)
            hist->edges[i] = edge_level(edges, i);
        if (hist->row_offset) {
            int j = i / image->width * edges->width + i % image->width;
            hist->edges[i + hist->row_offset] = edge_level(edges, j);
        }
        hist->bins[bin] += edge_factor(hist, i);
    }
    return CQ_OK;
}

static int peak(const CqHistogram *hist, int id, int diagonal)
{
    int side = (int)(1u << (8 - hist->shift));
    if (hist->bins[id] < 2)
        return 0;
    for (int code = 0; code < 81; ++code) {
        int neighbor = id;
        int offset = 1;
        int digits = code;
        int distance = 0;
        for (int j = 0; j < 4; ++j) {
            int delta = digits % 3 - 1;
            int k = (id / offset) % side + delta;
            if (k < 0 || k >= side) {
                neighbor = -1;
                break;
            }
            distance += abs(delta);
            neighbor += offset * delta;
            offset *= side;
            digits /= 3;
        }
        if (neighbor < 0 || (!diagonal && distance != 1))
            continue;
        if (hist->bins[neighbor] > hist->bins[id])
            return 0;
    }
    return 1;
}

/* Larger bin indices win ties in mass. The heap retains all peaks needed for
   the three residuals. */
static int smaller(const CqHistogram *hist, int a, int b)
{
    double x = hist->bins[a];
    double y = hist->bins[b];
    return x < y || (x == y && a < b);
}

static void sink(CqHistogram *hist, int pos, int count)
{
    int *ids = hist->ids;
    int key = ids[pos];
    assert(pos >= 0 && pos < count);
    assert(count <= 65536);
    for (int depth = 0; depth < 16 && pos < count / 2; ++depth) {
        int child = 2 * pos + 1;
        if (child + 1 < count && smaller(hist, ids[child + 1], ids[child]))
            ++child;
        if (!smaller(hist, ids[child], key))
            break;
        ids[pos] = ids[child];
        pos = child;
    }
    ids[pos] = key;
}

static void peaks(CqHistogram *hist, int diagonal)
{
    int *ids = hist->ids;
    for (int i = 0; i < hist->size; ++i) {
        if (peak(hist, i, diagonal))
            ids[hist->peaks++] = i;
    }
    for (int i = hist->peaks / 2 - 1; i >= 0; --i)
        sink(hist, i, hist->peaks);
    for (int i = hist->peaks - 1; i > 0; --i) {
        int key = ids[0];
        ids[0] = ids[i];
        ids[i] = key;
        sink(hist, 0, i);
    }
}

static CqTint draw_color(unsigned *seed)
{
    CqTint color;
    for (int c = 2; c >= 0; --c)
        color.channel[c] = (float)cq_priv_sequence(seed);
    color.channel[3] = 1;
    return color;
}

static unsigned char nearest_center(const CqTint *centers, int count,
                                    CqTint target)
{
    int best_id = 0;
    float best = cq_priv_tint_dist(centers[0], target);
    for (int k = 1; k < count && best > 0; ++k) {
        float d = cq_priv_tint_dist(centers[k], target);
        if (d < best) {
            best = d;
            best_id = k;
        }
    }
    return (unsigned char)best_id;
}

/* Summing by color would change accumulated rounding. Only the neighbor lookup
   can be reused for identical pixels. */
static void partition(const CqImage *image, const CqTint *oklab,
                      const CqPaletteCenters *c, unsigned char *map)
{
    CqTint ok_centers[CQ_PALETTE];
    for (int i = 0; i < c->count; ++i)
        ok_centers[i] = cq_priv_oklab_tint(c->tint[i]);
    const uint32_t *p = image->pixels;
    unsigned char id = 0;
    for (int i = 0; i < image->width * image->height; ++i) {
        if (!i || p[i] != p[i - 1])
            id = nearest_center(ok_centers, c->count, oklab[i]);
        map[i] = id;
    }
}

static float recenter(const CqHistogram *hist, CqPaletteCenters *centers,
                      const unsigned char *map, unsigned *seed)
{
    CqTint sums[CQ_PALETTE] = {{{0}}};
    const CqImage *image = hist->image;
    for (int j = 0; j < centers->count; ++j)
        centers->weight[j] = 0;
    for (int i = 0; i < image->width * image->height; ++i) {
        int j = map[i];
        float weight = (float)edge_factor(hist, i + hist->row_offset);
        uint32_t pixel = image->pixels[i];
        for (int c = 0; c < 4; ++c)
            sums[j].channel[c] += cq_priv_component(pixel, c) * weight;
        centers->weight[j] += weight;
    }
    float move = 0;
    for (int i = 0; i < centers->count; ++i) {
        float weight = centers->weight[i];
        CqTint mean;
        if (weight > 0) {
            float scale = 1.0f / weight;
            for (int c = 0; c < 4; ++c)
                mean.channel[c] = scale * sums[i].channel[c];
        } else {
            mean = draw_color(seed);
        }
        for (int c = 0; c < 4; ++c) {
            float delta = mean.channel[c] - centers->tint[i].channel[c];
            if (fabsf(delta) > move)
                move = fabsf(delta);
        }
        centers->tint[i] = mean;
    }
    return move;
}

static void optimize(CqPaletteSearch *search, CqPaletteCenters *c, int target)
{
    const CqHistogram *hist = &search->hist;
    assert(target >= 1 && target <= CQ_PALETTE);
    assert(search->map && hist->image);
    c->count = target;
    for (int i = 0; i < target; ++i) {
        if (i < hist->peaks)
            c->tint[i] = cq_priv_normalized(midpoint(hist, hist->ids[i]));
        else
            c->tint[i] = draw_color(&search->seed);
    }
    /* On pass ten the map precedes final recentering. On early convergence
       refresh it once. */
    for (int k = 0; k < CQ_TRIALS; ++k) {
        partition(hist->image, search->oklab, c, search->map);
        float move = recenter(hist, c, search->map, &search->seed);
        if (move < 0.01f) {
            if (k + 1 < CQ_TRIALS)
                partition(hist->image, search->oklab, c, search->map);
            break;
        }
    }
    /* A zero-weight bin stays eligible for transparent regions during final
       assignment even if Lloyd's algorithm never filled it. */
    for (int i = 0; i < target; ++i) {
        if (c->weight[i] == 0)
            c->tint[i] = (CqTint){{0}};
    }
}

static float score(CqPaletteSearch *search, const CqPaletteCenters *c,
                   CqScores *s)
{
    const CqHistogram *hist = &search->hist;
    const CqImage *image = hist->image;
    const unsigned char *map = search->map;
    double sums[CQ_TOP_COLORS] = {0};
    CqTint ok_centers[CQ_TOP_COLORS];
    assert(c->count >= 2 && c->count <= CQ_TOP_COLORS);
    assert(image && map);
    for (int k = 0; k < c->count; ++k)
        ok_centers[k] = cq_priv_oklab_tint(c->tint[k]);
    float total = 0;
    double interior_sse = 0;
    int bad = 0;
    const CqTint *oklab = search->oklab;
    for (int i = 0; i < image->width * image->height; ++i) {
        int id = map[i];
        CqTint ok = oklab[i];
        if (c->count == 2)
            sums[id] += hist->aa ? hist->edges[i] * (1.0 / 255.0) : 1;
        float ok_d2 = cq_priv_tint_dist(ok, ok_centers[id]);
        double w = edge_factor(hist, i + hist->row_offset);
        interior_sse += w * (double)ok_d2;
        if (w >= 0.5 && ok_d2 > 0.006f)
            ++bad;
        if (hist->aa)
            total += cq_priv_palette_error_ok(image, c->tint, map, i, ok,
                                              ok_d2);
        else
            total += ok_d2;
    }
    search->interior[c->count] = interior_sse;
    search->unexplained[c->count] = bad;
    if (c->count == 2)
        s->minority = fmin(sums[0], sums[1]);
    return (float)log10(1.0 + total);
}

static void save(uint32_t *colors, const CqPaletteCenters *c)
{
    assert(c->count > 0 && c->count <= CQ_PALETTE);
    assert(colors);
    for (int i = 0; i < c->count; ++i)
        colors[i] = cq_priv_pixel(cq_priv_expand(c->tint[i]));
}

void cq_priv_search_uninit(CqPaletteSearch *search)
{
    histogram_uninit(&search->hist);
    free(search->map);
    free(search->oklab);
    cq_image_free(&search->preview);
    *search = (CqPaletteSearch){0};
}

/* Only palette search uses the thumbnail. Classification and labels use the
   working resolution grid. */
static int start_histogram(CqPaletteSearch *search, const CqImage *image,
                           int aa, int sensitivity)
{
    const CqImage *source = image;
    int pixels = image->width * image->height;
    if (pixels > 200000) {
        double scale = sqrt(150000.0 / pixels);
        int w = (int)(image->width * scale + 0.5);
        int h = (int)(image->height * scale + 0.5);
        assert(w > 0 && w <= image->width);
        assert(h > 0 && h <= image->height);
        int code;
        search->preview = cq_priv_sample_alloc(image, w, h, aa, &code);
        if (!search->preview)
            return code;
        image = search->preview;
    }
    /* Classification measured edges before downsampling. Only the subsequent
       search recomputes them on the thumbnail. */
    const CqImage *edges = search->pass == CQ_INITIAL_PALETTE ? source : image;
    return histogram_init(&search->hist, image, aa, sensitivity, edges);
}

int cq_priv_search_init(CqPaletteSearch *search, CqPalette *p,
                        const CqImage *image, const CqOptions *opts, int aa,
                        CqPalettePass pass)
{
    assert(image && image->pixels && opts);
    assert(opts->count || opts->v[CQ_COLORS] != CQ_FLEXIBLE);
    *search = (CqPaletteSearch){.seed = 1, .index = 2, .pass = pass};
    *p = (CqPalette){0};
    if (opts->count) {
        p->count = opts->count;
        const CqSelection *chosen = &opts->proposal;
        assert(!chosen->seed || p->count <= CQ_TOP_COLORS);
        assert(chosen->seed < CQ_SEED_MODULUS);
        if (chosen->seed)
            search->seed = chosen->seed;
        for (int i = 0; i < opts->count; ++i)
            p->colors[i] = chosen->seed ? chosen->inks[i] :
                                          cq_priv_associate(opts->colors[i]);
        return CQ_OK;
    }
    search->suggestion = opts->v[CQ_SUGGESTION];
    CqHistogram *hist = &search->hist;
    int sensitivity = opts->v[CQ_SENSITIVITY];
    int status = start_histogram(search, image, aa, sensitivity);
    if (status < 0)
        return status;
    peaks(hist, sensitivity != 0);
    p->peaks = hist->peaks;
    int requested = opts->v[CQ_COLORS];
    if (hist->distinct == 1 && !requested) {
        p->colors[0] = hist->image->pixels[0];
        p->count = 1;
        return CQ_OK;
    }
    int n = hist->image->width * hist->image->height;
    search->map = cq_priv_array_alloc(n, sizeof(*search->map));
    search->oklab = cq_priv_array_alloc(n, sizeof(*search->oklab));
    if (!search->map || !search->oklab)
        return CQ_MEMORY;
    const uint32_t *pix = hist->image->pixels;
    CqTint cur_ok = {{0}};
    for (int i = 0; i < n; ++i) {
        if (!i || pix[i] != pix[i - 1])
            cur_ok = cq_priv_oklab_pixel(pix[i]);
        search->oklab[i] = cur_ok;
    }
    if (requested) {
        /* Even an unused bin advances the sequence that seeds tracing. */
        CqPaletteCenters centers;
        optimize(search, &centers, requested);
        p->count = requested;
        save(p->colors, &centers);
        return CQ_OK;
    }
    CqScores *s = &search->scores;
    s->peaks = hist->peaks;
    s->distinct = hist->distinct;
    if (s->peaks)
        s->weakest = hist->bins[hist->ids[s->peaks - 1]];
    return 1;
}

/* When the decision tree stops below detected solid peaks while solid interior
   pixels remain perceptually unexplained in Oklab, advance k to preserve
   genuine small colors (e.g. beak shading) without adding edge halos. */
static void recover_peaks(const CqPaletteSearch *search, CqSuggestions *list)
{
    if (list->selected < 2 || list->selected >= CQ_TOP_COLORS)
        return;
    int cap = search->hist.peaks < CQ_TOP_COLORS ? search->hist.peaks :
                                                   CQ_TOP_COLORS;
    int n_pix = search->hist.image->width * search->hist.image->height;
    int min_drop = n_pix / 500;
    int floor_drop = n_pix / 16;
    if (floor_drop > 32)
        floor_drop = 32;
    if (floor_drop < 4)
        floor_drop = 4;
    if (min_drop < floor_drop)
        min_drop = floor_drop;
    for (int iter = 0; iter < CQ_TOP_COLORS && list->selected < cap; ++iter) {
        int cur = list->selected;
        int advance = 0;
        for (int next = cur + 1; next <= cap; ++next) {
            int step = next - cur;
            double drop = search->interior[cur] - search->interior[next];
            int fixed = search->unexplained[cur] - search->unexplained[next];
            if (fixed >= min_drop && drop >= (double)fixed * 0.015 &&
                drop > 0.03 * step * search->interior[cur]) {
                advance = next;
                break;
            }
        }
        if (!advance)
            break;
        list->selected = advance;
    }
}

int cq_priv_search_step(CqPaletteSearch *search, CqPalette *palette,
                        CqSuggestions *list)
{
    int k = search->index;
    CqScores *s = &search->scores;
    CqPaletteCenters c;
    assert(k >= 2 && k <= CQ_TOP_COLORS);
    assert(search->hist.image && list && palette);
    optimize(search, &c, k);
    s->raw[k] = score(search, &c, s);
    save(list->inks[k], &c);
    for (int i = 0; i < k; ++i)
        list->colors[k][i] = cq_priv_straight(list->inks[k][i]);
    list->error[k] = s->raw[k];
    ++search->index;
    if (k < CQ_TOP_COLORS)
        return 1;
    cq_priv_rank(s);
    list->selected = cq_priv_recommend(s);
    recover_peaks(search, list);
    list->first = s->order[0];
    list->seed = search->seed;
    /* The first search already selected fixed mode. If the second recommends
       unlimited mode, use the penalized minimum to choose the size. */
    if (search->pass == CQ_FINAL_PALETTE && list->selected == CQ_FLEXIBLE)
        list->selected = list->first;
    /* The first classification still determines whether to search again. A
       guided choice overrides only the palette used later. */
    int target = search->suggestion ? search->suggestion : list->selected;
    if (target != CQ_FLEXIBLE) {
        assert(target >= 2 && target <= CQ_TOP_COLORS);
        palette->count = target;
        for (int j = 0; j < palette->count; ++j)
            palette->colors[j] = list->inks[target][j];
    }
    return CQ_OK;
}

static double mass(const CqHistogram *hist)
{
    double sum = 0;
    for (int i = 0; i < hist->size; ++i)
        sum += hist->bins[i];
    return sum;
}

/* Four channels and 16 bins per axis. The Chebyshev neighborhood includes the
   peak. Never carry an offset across channels. */
static void remove_neighbors(CqHistogram *hist, int id)
{
    assert(hist->size == 65536 && hist->shift == 4);
    assert(id >= 0 && id < hist->size);
    for (int code = 0; code < 81; ++code) {
        int digits = code;
        int offset = 1;
        int neighbor = id;
        for (int j = 0; j < 4; ++j) {
            int delta = digits % 3 - 1;
            int k = (id / offset) % 16 + delta;
            if (k < 0 || k > 15) {
                neighbor = -1;
                break;
            }
            neighbor += offset * delta;
            offset *= 16;
            digits /= 3;
        }
        if (neighbor >= 0)
            hist->bins[neighbor] = 0;
    }
}

static void remove_pair(CqHistogram *hist, CqTint a, CqTint b)
{
    CqTint delta;
    double squared = 0;
    for (int c = 0; c < 4; ++c) {
        float d = b.channel[c] - a.channel[c];
        delta.channel[c] = d;
        squared += (double)d * d;
    }
    int steps = 2 + (int)(16 * sqrt(squared));
    assert(steps >= 2 && steps <= 34);
    assert(hist->size == 65536 && hist->shift == 4);
    for (int k = 1; k < steps; ++k) {
        float t = (float)k / (float)steps;
        CqTint v;
        for (int c = 0; c < 4; ++c)
            v.channel[c] = a.channel[c] + t * delta.channel[c];
        hist->bins[index_of(hist, cq_priv_pixel(cq_priv_expand(v)))] = 0;
    }
}

static void remove_mixtures(CqHistogram *hist)
{
    for (int i = 0; i < hist->peaks; ++i) {
        CqTint a = cq_priv_normalized(midpoint(hist, hist->ids[i]));
        for (int j = i + 1; j < hist->peaks; ++j) {
            CqTint b = cq_priv_normalized(midpoint(hist, hist->ids[j]));
            remove_pair(hist, a, b);
        }
    }
}

static void collect(CqHistogram *hist, CqFeatures *f, unsigned char *levels)
{
    float squares = 0;
    for (int i = 0; i < f->pixels; ++i) {
        CqGradient g = cq_priv_gradient(hist->image, i);
        squares += g.energy * g.energy;
        levels[i] = (unsigned char)fmin(7, sqrt(g.norm / 12) * 255);
        int bin = index_of(hist, hist->image->pixels[i]);
        hist->bins[bin] += cq_priv_edge_weight(g.norm * 65025);
    }
    f->energy = sqrtf(squares / (float)f->pixels);
    peaks(hist, 1);
}

int cq_priv_histogram_stats(CqFeatures *f, CqPeaks *result,
                            const CqImage *image, unsigned char *levels)
{
    CqHistogram hist = {.image = image, .size = 65536, .shift = 4, .aa = 1};
    hist.bins = cq_priv_array_alloc(hist.size, sizeof(*hist.bins));
    hist.ids = cq_priv_array_alloc(hist.size, sizeof(*hist.ids));
    double *copy = cq_priv_array_alloc(hist.size, sizeof(*copy));
    if (!hist.bins || !hist.ids || !copy) {
        free(copy);
        histogram_uninit(&hist);
        return CQ_MEMORY;
    }
    assert(image->width > 0 && image->height > 0);
    collect(&hist, f, levels);
    result->count = hist.peaks < CQ_TOP_COLORS ? hist.peaks : CQ_TOP_COLORS;
    for (int i = 0; i < result->count; ++i)
        result->values[i] = midpoint(&hist, hist.ids[i]);
    if (!result->count) {
        result->count = 1;
        result->values[0] = 0;
    }
    double sum = mass(&hist);
    assert(sum > 0);
    for (int i = 0; i < hist.peaks; ++i)
        hist.bins[hist.ids[i]] = 0;
    f->residual = (float)(mass(&hist) / sum);
    (void)memcpy(copy, hist.bins, (size_t)hist.size * sizeof(*copy));
    for (int i = 0; i < hist.peaks; ++i)
        remove_neighbors(&hist, hist.ids[i]);
    f->distant = (float)(mass(&hist) / sum);
    free(hist.bins);
    hist.bins = copy;
    /* Only one branch uses the mixture measurement. For large lists first check
       whether it could change the decision. */
    f->unmixed = f->residual;
    if (hist.peaks <= CQ_TOP_COLORS || cq_priv_mixtures_needed(f)) {
        remove_mixtures(&hist);
        f->unmixed = (float)(mass(&hist) / sum);
    }
    histogram_uninit(&hist);
    return CQ_OK;
}
