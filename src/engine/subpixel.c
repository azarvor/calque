#include "refine.h"

#include <assert.h>
#include <math.h>

#include "choice.h"

typedef struct CqMatrix {
    double l[CQ_NEIGHBORS][CQ_NEIGHBORS];
} CqMatrix;

/* Process one Cholesky row at a time. Constraints arrive individually and the
   factored part of the Schur complement remains valid. */
static int factor(CqMatrix *m, int i)
{
    assert(m && i >= 0 && i < CQ_NEIGHBORS);
    double *row = m->l[i];
    for (int j = 0; j < i; ++j) {
        double entry = row[j];
        for (int k = 0; k < j; ++k)
            entry -= row[k] * m->l[j][k];
        assert(m->l[j][j] > 0);
        row[j] = entry / m->l[j][j];
    }
    double pivot = row[i];
    for (int j = 0; j < i; ++j)
        pivot -= row[j] * row[j];
    if (!(pivot > 0))
        return CQ_GEOMETRY;
    row[i] = sqrt(pivot);
    return CQ_OK;
}

static void solve(const CqMatrix *m, int n, double *x)
{
    assert(n > 0 && n <= CQ_NEIGHBORS);
    assert(m && x);
    /* The direction of the first sum can affect the final bit. These weights
       also place vertices before descent. */
    for (int i = 0; i < n; ++i) {
        double v = x[i];
        for (int j = i - 1; j >= 0; --j)
            v -= m->l[i][j] * x[j];
        x[i] = v / m->l[i][i];
    }
    for (int i = n - 1; i >= 0; --i) {
        double v = x[i];
        for (int j = i + 1; j < n; ++j)
            v -= m->l[j][i] * x[j];
        x[i] = v / m->l[i][i];
    }
}

static double product(CqColor a, CqColor b)
{
    return a.b * b.b + a.g * b.g + a.r * b.r;
}

/* Minimize ||C x - p||² + 0.01 ||x||². The first multiplier enforces unit sum.
   Each subsequent multiplier sets the most negative free coefficient to zero.
   Auxiliary rows are A⁻¹ b, where A = Cᵀ C + 0.01 I and b is the current
   constraint. */
static int constrained(const CqMatrix *a, int n, const double *rhs, double *out)
{
    CqMatrix schur;
    CqMatrix basis;
    int fixed[CQ_NEIGHBORS] = {0};
    int index[CQ_NEIGHBORS] = {0};
    double dual[CQ_NEIGHBORS];
    double target[CQ_NEIGHBORS];
    assert(n > 2 && n <= CQ_NEIGHBORS);
    for (int i = 0; i < n; ++i) {
        double *v = basis.l[i];
        for (int j = 0; j < n; ++j)
            v[j] = i == 0 || j == index[i];
        solve(a, n, v);
        double value = 0;
        for (int j = 0; j < n; ++j)
            value += v[j] * rhs[j];
        target[i] = value - (i == 0);
        if (!i) {
            double sum = 0;
            for (int j = 0; j < n; ++j)
                sum += v[j];
            schur.l[0][0] = sum;
        } else {
            for (int j = 0; j <= i; ++j)
                schur.l[i][j] = basis.l[j][index[i]];
        }
        if (factor(&schur, i) < 0)
            return CQ_GEOMETRY;
        for (int j = 0; j <= i; ++j)
            dual[j] = target[j];
        solve(&schur, i + 1, dual);
        for (int j = 0; j < n; ++j)
            out[j] = rhs[j] - dual[0];
        for (int j = 1; j <= i; ++j)
            out[index[j]] -= dual[j];
        solve(a, n, out);
        int worst = -1;
        double lowest = -0.0001;
        for (int j = 0; j < n; ++j) {
            if (!fixed[j] && out[j] < lowest) {
                worst = j;
                lowest = out[j];
            }
        }
        if (worst < 0)
            return CQ_OK;
        assert(i + 1 < n);
        if (i + 1 < n) {
            index[i + 1] = worst;
            fixed[worst] = 1;
        }
    }
    return CQ_GEOMETRY;
}

/* The first column belongs to the center. Visit side neighbors before
   diagonals, applying virtual replacements as needed. */
int cq_priv_neighbors(const CqImage *image, const int *labels, int pixel,
                      int from, int to, int radius, int *ids)
{
    static const int dx[] = {1,  0, -1, 0, -1, 1, -1, 1, -2, -2, -2, -2,
                             -2, 2, 2,  2, 2,  2, -1, 0, 1,  -1, 0,  1};
    static const int dy[] = {0, 1,  0,  -1, 1, -1, -1, 1,  -2, -1, 0, 1,
                             2, -2, -1, 0,  1, 2,  -2, -2, -2, 2,  2, 2};
    int w = image->width;
    int x = pixel % w;
    int y = pixel / w;
    int count = 1;
    int limit = radius == 1 ? 8 : 24;
    assert(radius == 1 || radius == 2);
    assert(pixel >= 0 && pixel < w * image->height);
    ids[0] = labels[pixel] == from ? to : labels[pixel];
    for (int k = 0; k < limit && count < CQ_NEIGHBORS; ++k) {
        int u = x + dx[k];
        int v = y + dy[k];
        if (u < 0 || u >= w || v < 0 || v >= image->height)
            continue;
        int id = labels[v * w + u];
        if (id == from)
            id = to;
        int j = 0;
        for (; j < count && ids[j] != id; ++j)
            continue;
        if (j == count)
            ids[count++] = id;
    }
    assert(count <= CQ_NEIGHBORS && ids[0] >= 0);
    return count;
}

/* Projection onto the segment always starts at the center of the neighborhood.
   Reversing endpoints would change rounding of the predicted pixel. */
static double projection(CqTint a, CqTint b, CqTint pixel)
{
    float dot = 0;
    float length = 0;
    for (int c = 0; c < 4; ++c) {
        float d = b.channel[c] - a.channel[c];
        length += d * d;
        dot += d * (pixel.channel[c] - a.channel[c]);
    }
    if (length == 0)
        return 0.5;
    double base = (double)dot / length;
    double bias = 0.01 / (length + 0.02);
    return fmax(0, fmin(1, base + (1 - 2 * base) * bias));
}

int cq_priv_tint_weights(const CqTint *colors, int count, uint32_t value,
                         double *out)
{
    if (!colors || !out || count < 1 || count > CQ_NEIGHBORS)
        return CQ_INVALID;
    if (count == 1) {
        out[0] = 1;
        return CQ_OK;
    }
    CqTint pixel = cq_priv_normalized(value);
    if (count == 2) {
        out[1] = projection(colors[0], colors[1], pixel);
        out[0] = 1 - out[1];
        return CQ_OK;
    }
    CqMatrix a;
    CqColor local[CQ_NEIGHBORS];
    double rhs[CQ_NEIGHBORS];
    /* Blue and green retain their precision until the solve. Red has already
       been rounded to single precision. Only the two-color projection uses
       alpha. */
    double scale = 1.0f / 255.0f;
    CqColor target = {(value & 255u) * scale, ((value >> 8) & 255u) * scale,
                      pixel.channel[2], 0};
    /* At least three colors remain. Each iteration initializes one full
       lower-triangular row before the solve can consume it. */
    int i = 0;
    do {
        const float *v = colors[i].channel;
        local[i] = (CqColor){v[0], v[1], v[2], 0};
        rhs[i] = product(local[i], target);
        for (int j = 0; j <= i; ++j)
            a.l[i][j] = product(local[i], local[j]);
        a.l[i][i] += 0.01;
        if (factor(&a, i) < 0)
            return CQ_GEOMETRY;
        ++i;
    } while (i < count);
    return constrained(&a, count, rhs, out);
}

static float prediction_ok(const CqTint *colors, int n, uint32_t value,
                           CqTint pixel_ok, double *self)
{
    assert(n > 0 && n <= CQ_NEIGHBORS);
    assert(colors && self);
    double weights[CQ_NEIGHBORS];
    *self = 1;
    if (n == 1 || cq_priv_tint_weights(colors, n, value, weights) < 0)
        return cq_priv_tint_dist(pixel_ok, cq_priv_oklab_tint(colors[0]));
    *self = weights[0];
    CqTint result = colors[0];
    if (n == 2) {
        for (int c = 0; c < 4; ++c) {
            float d = colors[1].channel[c] - result.channel[c];
            result.channel[c] += (float)weights[1] * d;
        }
    } else {
        for (int c = 0; c < 3; ++c) {
            double sum = 0;
            for (int k = 0; k < n; ++k)
                sum += colors[k].channel[c] * weights[k];
            result.channel[c] = (float)sum;
        }
        result.channel[3] = cq_priv_component(value, 3);
    }
    return cq_priv_tint_dist(pixel_ok, cq_priv_oklab_tint(result));
}

/* Palette trials use reconstruction error alone. Merging adds a penalty for the
   weight lost by the central region. */
double cq_priv_mix_cost(const CqTint *colors, int count, uint32_t value)
{
    double self;
    float error = prediction_ok(colors, count, value,
                                cq_priv_oklab_pixel(value), &self);
    double penalty = 0.01f * fmax(0, 1 - self) + fmax(0, 0.1f - self);
    return error + penalty;
}

/* The mask extends two pixels. Outside the first neighborhood the mixture has
   only one column and direct error is identical. */
static unsigned support(const CqImage *image, const unsigned char *map, int i)
{
    int w = image->width;
    int x = i % w;
    int y = i / w;
    unsigned bits = 1u << map[i];
    if (w == 1 || image->height == 1)
        return bits;
    for (int v = y - 1; v <= y + 1; ++v) {
        if (v < 0 || v >= image->height)
            continue;
        for (int u = x - 1; u <= x + 1; ++u) {
            if (u >= 0 && u < w)
                bits |= 1u << map[v * w + u];
        }
    }
    return bits;
}

float cq_priv_palette_error_ok(const CqImage *image, const CqTint *colors,
                               const unsigned char *map, int i, CqTint pixel_ok,
                               float direct)
{
    assert(image && colors && map);
    assert(i >= 0 && i < image->width * image->height);
    assert(map[i] < CQ_TOP_COLORS);
    unsigned bits = support(image, map, i) & ~(1u << map[i]);
    if (!bits)
        return direct;
    CqTint local[CQ_NEIGHBORS] = {colors[map[i]]};
    int count = 1;
    for (int k = 0; k < CQ_TOP_COLORS; ++k) {
        if (bits & (1u << k)) {
            assert(count < CQ_NEIGHBORS);
            local[count++] = colors[k];
        }
    }
    double self;
    return prediction_ok(local, count, image->pixels[i], pixel_ok, &self);
}

float cq_priv_palette_error(const CqImage *image, const CqTint *colors,
                            const unsigned char *map, int i)
{
    assert(image && colors && map);
    assert(i >= 0 && i < image->width * image->height);
    CqTint ok = cq_priv_oklab_pixel(image->pixels[i]);
    float direct = cq_priv_tint_dist(ok, cq_priv_oklab_tint(colors[map[i]]));
    return cq_priv_palette_error_ok(image, colors, map, i, ok, direct);
}
