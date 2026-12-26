#include "classify.h"

#include <assert.h>
#include <math.h>
#include <stdlib.h>

enum { CQ_COLOR_CAP = 80544, CQ_HASH_MAX = 262144 };

typedef struct CqTransition {
    float sum[5];
    int count;
} CqTransition;

typedef struct CqStatistics {
    float centroids[CQ_TOP_COLORS][4];
    float weights[CQ_TOP_COLORS];
    float sum;
} CqStatistics;

static double light(uint32_t pixel)
{
    return 0.30 * cq_priv_component(pixel, 2) +
           0.59 * cq_priv_component(pixel, 1) +
           0.11 * cq_priv_component(pixel, 0);
}

/* Align transitions from dark to light. A slope reversal ends the contribution
   from that side. */
static void transition(CqTransition *t, const uint32_t *p, int step)
{
    double mid = light(*p);
    float jump = (float)(light(p[step]) - mid);
    if (fabsf(jump) <= 0.1f)
        return;
    float d[5];
    double sign = jump < 0 ? -1 : 1;
    double previous = light(p[-2 * step]);
    for (int j = 0; j < 5; ++j) {
        double next = light(p[(j - 1) * step]);
        d[j] = (float)(sign * (next - previous));
        previous = next;
    }
    if (d[1] < 0)
        d[0] = 0;
    if (d[3] < 0)
        d[4] = 0;
    float sum = 0;
    for (int j = 0; j < 5; ++j) {
        if (d[j] > d[2])
            return;
        d[j] = fmaxf(0, d[j]);
        sum += d[j];
    }
    assert(sum >= d[2] && d[2] > 0.1f);
    assert(step > 0);
    float scale = 1.0f / sum;
    for (int j = 0; j < 5; ++j)
        t->sum[j] += d[j] * scale;
    ++t->count;
}

static void sharpness(CqFeatures *f, const CqImage *image)
{
    CqTransition t = {0};
    for (int y = 2; y < image->height - 3; ++y) {
        for (int x = 2; x < image->width - 3; ++x) {
            const uint32_t *p = image->pixels + y * image->width + x;
            transition(&t, p, 1);
            transition(&t, p, image->width);
        }
    }
    if (!t.count)
        return;
    float scale = 1.0f / (float)t.count;
    f->outer = (t.sum[0] * scale + t.sum[4] * scale) * 0.5f;
    f->inner = (t.sum[1] * scale + t.sum[3] * scale) * 0.5f;
    f->center = t.sum[2] * scale;
}

int cq_priv_distinct(const CqImage *image, int *alpha_kind)
{
    int n = image->width * image->height;
    int capacity = 64;
    for (int j = 0; j < 12 && capacity < n * 2; ++j)
        capacity *= 2;
    assert(capacity >= 64 && capacity <= CQ_HASH_MAX);
    assert(n > 0 && n <= CQ_PIXELS);
    uint32_t *slots = cq_priv_array_alloc(capacity, sizeof(*slots));
    if (!slots)
        return CQ_MEMORY;
    int count = 0;
    int zero = 0;
    int alpha = 0;
    unsigned mask = (unsigned)capacity - 1u;
    for (int i = 0; i < n; ++i) {
        uint32_t color = image->pixels[i];
        if (alpha < 2 && (color >> 24) < 255)
            alpha = (color >> 24) == 0 ? 1 : 2;
        if (count >= CQ_COLOR_CAP) {
            if (!alpha_kind || alpha == 2)
                break;
            continue;
        }
        if (!color) {
            zero = 1;
            continue;
        }
        uint32_t key = (color ^ (color >> 16)) * 0x9e3779b1u;
        key ^= key >> 15;
        for (unsigned j = 0; j <= mask; ++j) {
            unsigned k = (key + j) & mask;
            if (slots[k] == color)
                break;
            if (!slots[k]) {
                slots[k] = color;
                ++count;
                break;
            }
        }
    }
    free(slots);
    if (alpha_kind)
        *alpha_kind = alpha;
    return count + zero;
}

static void mark_edges(const CqPartition *part, unsigned char *mask)
{
    int w = part->image->width;
    int h = part->image->height;
    const int *label = part->labels;
    for (int y = 0; y + 1 < h; ++y) {
        for (int x = 0; x + 1 < w; ++x) {
            int i = y * w + x;
            if (label[i] != label[i + 1] || label[i] != label[i + w] ||
                label[i] != label[i + w + 1]) {
                mask[i] = mask[i + 1] = 2;
                mask[i + w] = mask[i + w + 1] = 2;
            }
        }
    }
    for (int y = 0; y + 1 < h; ++y) {
        for (int x = 0; x + 1 < w; ++x) {
            int i = y * w + x;
            if ((mask[i] | mask[i + 1] | mask[i + w] | mask[i + w + 1]) < 2)
                continue;
            mask[i] |= 1;
            mask[i + 1] |= 1;
            mask[i + w] |= 1;
            mask[i + w + 1] |= 1;
        }
    }
}

static int errors(CqFeatures *f, const CqPartition *part)
{
    unsigned char *mask = cq_priv_array_alloc(f->pixels, sizeof(*mask));
    if (!mask)
        return CQ_MEMORY;
    mark_edges(part, mask);
    int edges = 0;
    float flat = 0;
    float edge = 0;
    float total = 0;
    for (int i = 0; i < f->pixels; ++i) {
        const CqRegion *r = &part->regions[part->labels[i]];
        uint32_t pixel = part->image->pixels[i];
        float scale = 1.0f / (float)r->count;
        float e = 0;
        for (int c = 0; c < 4; ++c) {
            float d = cq_priv_component(pixel, c) - r->total[c] * scale;
            e += d * d;
        }
        total += e;
        if (mask[i]) {
            ++edges;
            edge += e;
        } else {
            flat += e;
        }
    }
    free(mask);
    if (edges)
        edge /= (float)edges;
    if (edges < f->pixels)
        flat /= (float)(f->pixels - edges);
    f->total_error = total / (float)f->pixels;
    f->edge_error = edge;
    f->flat_error = flat;
    if (flat + edge > 0)
        f->ratio = edge / (flat + edge);
    return CQ_OK;
}

/* Compare byte-valued peaks with normalized pixels. Only the second-pass
   centroids return to the same scale. */
static int closest(const CqPeaks *peaks, uint32_t pixel)
{
    int best = 0;
    double limit = 4.0 * 65025 + 1;
    for (int i = 0; i < peaks->count; ++i) {
        uint32_t v = peaks->values[i];
        double d = 0;
        for (int c = 0; c < 4; ++c) {
            float value = (float)((v >> (8 * c)) & 255u);
            double diff = cq_priv_component(pixel, c) - value;
            d += diff * diff;
        }
        if (d < limit) {
            limit = d;
            best = i;
        }
    }
    return best;
}

static void moments(CqFeatures *f, const CqImage *image, const CqPeaks *peaks,
                    unsigned char *levels)
{
    CqStatistics s = {0};
    unsigned char *ids = levels + f->pixels;
    double weights[8];
    assert(peaks->count >= 1 && peaks->count <= CQ_TOP_COLORS);
    for (int i = 0; i < 8; ++i)
        weights[i] = cq_priv_edge_weight(12 * i * i);
    for (int i = 0; i < f->pixels; ++i) {
        uint32_t pixel = image->pixels[i];
        int j = closest(peaks, pixel);
        ids[i] = (unsigned char)j;
        double weight = weights[levels[i]];
        for (int c = 0; c < 4; ++c)
            s.centroids[j][c] += (float)(weight * cq_priv_component(pixel, c));
        s.weights[j] = (float)(s.weights[j] + weight);
        s.sum = (float)(s.sum + weight);
    }
    assert(s.sum > 0);
    for (int j = 0; j < peaks->count; ++j) {
        if (s.weights[j] == 0)
            continue;
        float scale = 1.0f / s.weights[j];
        for (int c = 0; c < 4; ++c)
            s.centroids[j][c] *= scale;
    }
    float v = 0.000001f;
    float m = 0;
    for (int i = 0; i < f->pixels; ++i) {
        uint32_t pixel = image->pixels[i];
        float z = 0;
        for (int c = 0; c < 4; ++c)
            z += cq_priv_component(pixel, c) - s.centroids[ids[i]][c];
        float weight = (float)weights[levels[i]];
        float square = z * z;
        v += weight * square;
        m += weight * (square * square);
    }
    float scale = 1.0f / s.sum;
    f->variance = v * scale;
    f->moment = m * scale;
}

static int clamp(int x, int length)
{
    if (x < 0)
        return 0;
    return x < length ? x : length - 1;
}

typedef struct CqGaussian {
    double weights[25];
    float scale;
} CqGaussian;

/* Coefficient precision before normalization can shift the rounded result by
   one level on a high-contrast edge. */
static CqGaussian kernel(void)
{
    CqGaussian g;
    const double sigma = 0.75;
    const double tau = 6.283185307179586;
    double total = 0;
    for (int i = 0; i < 25; ++i) {
        int x = i % 5 - 2;
        int y = i / 5 - 2;
        double d = (x * x + y * y) / (2 * sigma * sigma);
        g.weights[i] = (float)exp(-d) / (sigma * sigma * tau);
        total += g.weights[i];
    }
    g.scale = (float)(1 / total);
    return g;
}

static uint32_t blur(const CqImage *image, int x, int y, const CqGaussian *g)
{
    uint32_t alpha = image->pixels[y * image->width + x] & 0xff000000u;
    float blue = 0;
    float green = 0;
    float red = 0;
    int k = 0;
    for (int v = -2; v <= 2; ++v) {
        int row = clamp(y + v, image->height) * image->width;
        for (int u = -2; u <= 2; ++u) {
            int index = row + clamp(x + u, image->width);
            double weight = g->weights[k++];
            uint32_t p = image->pixels[index];
            blue = (float)(blue + weight * (p & 255u));
            green = (float)(green + weight * ((p >> 8) & 255u));
            red = (float)(red + weight * ((p >> 16) & 255u));
        }
    }
    assert(k == 25 && g->scale > 0);
    return alpha | cq_priv_byte(blue * g->scale) |
           (cq_priv_byte(green * g->scale) << 8) |
           (cq_priv_byte(red * g->scale) << 16);
}

static float laplace(uint32_t center, uint32_t left, uint32_t right,
                     uint32_t up, uint32_t down)
{
    float square = 0;
    for (int c = 0; c < 4; ++c) {
        float total = cq_priv_component(left, c) + cq_priv_component(right, c);
        total += cq_priv_component(down, c);
        total += cq_priv_component(up, c);
        float d = cq_priv_component(center, c) - total * 0.25f;
        square += d * d;
    }
    return square;
}

int cq_priv_laplace(const CqImage *image, const int *labels, double *sums,
                    double *rms)
{
    assert(image && image->width > 0 && image->height > 0);
    assert(rms || (sums && labels));
    int w = image->width;
    int h = image->height;
    CqGaussian g = kernel();
    uint32_t *rows = cq_priv_array_alloc(3 * w, sizeof(*rows));
    if (!rows)
        return CQ_MEMORY;
    float squares = 0;
    for (int k = 0; k <= h; ++k) {
        uint32_t *line = rows + k % 3 * w;
        if (k < h) {
            for (int x = 0; x < w; ++x)
                line[x] = blur(image, x, k, &g);
        }
        if (!k)
            continue;
        int y = k - 1;
        const uint32_t *row = rows + y % 3 * w;
        const uint32_t *up = rows + (y ? y - 1 : h > 1) % 3 * w;
        const uint32_t *down = k < h ? line : up;
        for (int x = 0; x < w; ++x) {
            int left = x ? x - 1 : w > 1;
            int right = x + 1 < w ? x + 1 : x - (w > 1);
            float d = laplace(row[x], row[left], row[right], up[x], down[x]);
            if (sums)
                sums[labels[y * w + x]] += d;
            if (rms)
                squares += d * d;
        }
    }
    free(rows);
    if (rms)
        *rms = sqrtf(squares / (float)(w * h));
    return CQ_OK;
}

static int measures(CqFeatures *f, const CqImage *image, int *labels)
{
    if (f->distinct == 1) {
        f->regions = 1;
        f->density = 1.0f / (float)f->pixels;
        f->complexity = (float)(1 / sqrt(f->pixels));
        f->variance = 0.000001 / f->pixels;
        f->distant = f->pixels < 2;
        return CQ_OK;
    }
    CqProfile profile;
    CqPartition part;
    cq_priv_profile_init(&profile, CQ_CLASSIFY, NULL);
    int status = cq_priv_partition_init(&part, image, labels, &profile);
    if (status < 0)
        return status;
    f->regions = part.count;
    f->density = (float)part.count / (float)f->pixels;
    f->complexity = (float)(part.count / sqrt(f->pixels));
    status = errors(f, &part);
    cq_priv_partition_uninit(&part);
    if (status < 0)
        return status;
    /* Each old label leaves at least two bytes for the edge level and nearest
       peak index. */
    unsigned char *levels = (unsigned char *)labels;
    CqPeaks peaks;
    sharpness(f, image);
    status = cq_priv_histogram_stats(f, &peaks, image, levels);
    if (status < 0)
        return status;
    moments(f, image, &peaks, levels);
    if (f->distant >= 0.0649332 && f->energy < 0.20806)
        return cq_priv_laplace(image, NULL, NULL, &f->laplace);
    return CQ_OK;
}

int cq_priv_classify(CqAnalysis *analysis, const CqImage *image, int *labels)
{
    assert(image && image->pixels && analysis && labels);
    assert(image->width > 0 && image->height > 0);
    CqFeatures f = {.pixels = image->width * image->height,
                    .known_suffix = image->attributes & CQ_IMAGE_KNOWN_SUFFIX};
    *analysis = (CqAnalysis){0};
    f.distinct = cq_priv_distinct(image, &analysis->alpha_kind);
    if (f.distinct < 0)
        return f.distinct;
    int status = measures(&f, image, labels);
    if (status < 0)
        return status;
    int profile = cq_priv_decide(&f);
    analysis->category = (8 - profile) / 3;
    analysis->quality = (8 - profile) % 3;
    analysis->regions = f.regions;
    analysis->colors = f.distinct;
    analysis->sharpness = f.center;
    analysis->distant = f.distant;
    analysis->energy = f.energy;
    return CQ_OK;
}
