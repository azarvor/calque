#include "segment.h"

#include <assert.h>
#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

enum { CQ_TILE_SIZE = 16, CQ_TREE_NODES = 341, CQ_STACK_SIZE = 13 };

typedef struct CqTile {
    int x;
    int y;
    int size;
} CqTile;

typedef struct CqMergePass {
    float threshold;
    int minimum;
    int changed;
} CqMergePass;

static int homogeneous(const CqImage *image, CqTile tile, double limit)
{
    if (tile.size == 1)
        return 1;
    CqColor sum = {0};
    double squares = 0;
    int n = 0;
    int right = tile.x + tile.size;
    int bottom = tile.y + tile.size;
    for (int y = tile.y; y < bottom && y < image->height; ++y) {
        int start = y * image->width;
        for (int x = tile.x; x < right && x < image->width; ++x) {
            CqColor v = cq_priv_color(image->pixels[start + x]);
            sum = cq_priv_add(sum, v);
            squares += cq_priv_dot(v, v);
            ++n;
        }
    }
    assert(n > 0 && n <= CQ_TILE_SIZE * CQ_TILE_SIZE);
    assert(limit >= 0);
    return squares - cq_priv_dot(sum, sum) / n <= limit * 65025 * n;
}

static void mark(const CqImage *image, CqTile tile, int *labels, int id)
{
    int right = tile.x + tile.size;
    int bottom = tile.y + tile.size;
    for (int y = tile.y; y < bottom && y < image->height; ++y) {
        int start = y * image->width;
        for (int x = tile.x; x < right && x < image->width; ++x)
            labels[start + x] = id;
    }
}

static void divide(CqPartition *part, int x, int y, double limit)
{
    /* Allow at most four subdivisions. Each level adds three pending siblings
       for a total of 1 + 4 * 3 slots and 1 + 4 + ... + 256 visits. */
    CqTile stack[CQ_STACK_SIZE] = {{x, y, CQ_TILE_SIZE}};
    int top = 1;
    const CqImage *image = part->image;
    for (int i = 0; i < CQ_TREE_NODES && top > 0; ++i) {
        CqTile tile = stack[--top];
        if (tile.x >= image->width || tile.y >= image->height)
            continue;
        if (homogeneous(image, tile, limit)) {
            mark(image, tile, part->labels, part->count);
            ++part->count;
            continue;
        }
        int half = tile.size / 2;
        assert(half > 0 && top <= CQ_STACK_SIZE - 4);
        for (int j = 3; j >= 0; --j) {
            int left = tile.x + (j % 2) * half;
            int up = tile.y + (j / 2) * half;
            stack[top++] = (CqTile){left, up, half};
        }
    }
    assert(top == 0);
}

static int root(CqPartition *part, int id)
{
    assert(id >= 0 && id < part->count);
    CqRegion *regions = part->regions;
    for (int step = 0; step < part->count; ++step) {
        int parent = regions[id].parent;
        if (parent == id)
            return id;
        assert(parent >= 0 && parent < part->count);
        regions[id].parent = regions[parent].parent;
        id = regions[id].parent;
    }
    assert(0);
    return id;
}

static void resolve(CqPartition *part)
{
    int size = part->image->width * part->image->height;
    for (int i = 0; i < size; ++i)
        part->labels[i] = root(part, part->labels[i]);
}

void cq_priv_recount(CqPartition *part)
{
    assert(part->count <= part->capacity && part->count >= 1);
    for (int i = 0; i < part->count; ++i)
        part->regions[i] = (CqRegion){.parent = i};
    int n = part->image->width * part->image->height;
    for (int i = 0; i < n; ++i) {
        int id = part->labels[i];
        assert(id >= 0 && id < part->count);
        CqRegion *r = part->regions + id;
        uint32_t pixel = part->image->pixels[i];
        for (int c = 0; c < 4; ++c)
            r->total[c] += cq_priv_component(pixel, c);
        ++r->count;
    }
    part->unsettled = 0;
}

float cq_priv_ward(const CqRegion *a, const CqRegion *b)
{
    assert(a->count > 0 && b->count > 0);
    assert(a->count <= CQ_PIXELS - b->count);
    CqTint la = cq_priv_oklab_tint(cq_priv_center(a));
    CqTint lb = cq_priv_oklab_tint(cq_priv_center(b));
    double factor = ((double)a->count * (double)b->count) /
                    (double)(a->count + b->count);
    return (float)(factor * (double)cq_priv_tint_dist(la, lb));
}

float cq_priv_lambda(const CqProfile *profile, int step)
{
    assert(step >= 0 && step <= profile->iterations);
    assert(profile->initial > 0 && profile->final >= profile->initial);
    float value = (float)profile->initial;
    float limit = (float)profile->final;
    double period = (double)profile->iterations * (float)profile->rise;
    float factor = (float)pow((double)limit / value, 1.0 / period);
    for (int i = 0; i < step && value < limit; ++i)
        value *= factor;
    return value < limit ? value : limit;
}

static void join(CqRegion *a, CqRegion *b)
{
    if (a->count < b->count) {
        CqRegion *tmp = a;
        a = b;
        b = tmp;
    }
    assert(a != b && a->count >= b->count);
    assert(b->count > 0);
    for (int c = 0; c < 4; ++c)
        a->total[c] += b->total[c];
    a->count += b->count;
    b->count = 0;
    b->parent = a->parent;
}

static float deviation(uint32_t pixel, const CqRegion *r)
{
    float scale = 255.0f / (float)r->count;
    float distance = 0;
    for (int c = 0; c < 4; ++c) {
        uint32_t value = (pixel >> (8 * c)) & 255u;
        float delta = (float)value - r->total[c] * scale;
        distance += delta * delta;
    }
    return distance;
}

static int transfer(CqPartition *part, int pixel, CqRegion *src, CqRegion *dst)
{
    uint32_t v = part->image->pixels[pixel];
    if (deviation(v, dst) >= deviation(v, src))
        return 0;
    assert(src != dst && src->count > 0);
    assert(dst->count > 0 && dst->count < CQ_PIXELS);
    --src->count;
    ++dst->count;
    for (int c = 0; c < 4; ++c) {
        float x = cq_priv_component(v, c);
        src->total[c] -= x;
        dst->total[c] += x;
    }
    part->labels[pixel] = dst->parent;
    return 1;
}

int cq_priv_compare(CqPartition *part, int i, int j, float limit, int minimum)
{
    int a = root(part, part->labels[i]);
    int b = root(part, part->labels[j]);
    if (a == b)
        return 0;
    CqRegion *first = &part->regions[a];
    CqRegion *second = &part->regions[b];
    float cost = cq_priv_ward(first, second);
    if (cost < limit || first->count < minimum || second->count < minimum) {
        join(first, second);
        return 1;
    }
    if (transfer(part, i, first, second))
        return 2;
    if (transfer(part, j, second, first))
        return 3;
    if (cost < part->next)
        part->next = cost;
    return 0;
}

static void pair(CqPartition *part, CqMergePass *pass, int i, int j)
{
    if (part->labels[i] == part->labels[j])
        return;
    if (cq_priv_compare(part, i, j, pass->threshold, pass->minimum))
        pass->changed = 1;
}

static void scan(CqPartition *part, CqMergePass *pass, int diagonal)
{
    static const int dx[] = {1, 0, -1, 0, -1, 1, -1, 1};
    static const int dy[] = {0, 1, 0, -1, 1, -1, -1, 1};
    int width = part->image->width;
    int height = part->image->height;
    part->next = DBL_MAX;
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            int i = y * width + x;
            if (x + 1 < width)
                pair(part, pass, i, i + 1);
            if (y + 1 < height)
                pair(part, pass, i, i + width);
            if (!diagonal)
                continue;
            for (int j = 2; j < 8; ++j) {
                int u = x + dx[j];
                int v = y + dy[j];
                if (u >= 0 && u < width && v >= 0 && v < height)
                    pair(part, pass, i, v * width + u);
            }
        }
    }
}

static void minimum_scan(CqPartition *part, int i, int j, int minimum)
{
    int a = root(part, part->labels[i]);
    int b = root(part, part->labels[j]);
    if (a == b)
        return;
    CqRegion *first = &part->regions[a];
    CqRegion *second = &part->regions[b];
    if (first->count < minimum || second->count < minimum) {
        /* The first pixel keeps its color even in the smaller region. Recompute
           sums after this scan. */
        first->count += second->count;
        second->count = 0;
        second->parent = a;
    }
}

static void enforce(CqPartition *part, int minimum)
{
    int w = part->image->width;
    int h = part->image->height;
    assert(minimum > 1 && part->count > 0);
    assert(w > 0 && h > 0 && w <= CQ_PIXELS / h);
    for (int i = 0; i < w * h; ++i) {
        if (i % w + 1 < w)
            minimum_scan(part, i, i + 1, minimum);
        if (i < (h - 1) * w)
            minimum_scan(part, i, i + w, minimum);
    }
    resolve(part);
}

/* Apply the size limit separately to each island. Distant occurrences of one
   color never pool their counts. */
int cq_priv_minimum_colors(CqPartition *part, const CqImage *image,
                           CqDrawing *d)
{
    assert(d->width == image->width && d->height == image->height);
    assert(d->count > 1 && d->profile.minimum > 1);
    int n = image->width * image->height;
    int *colors = cq_priv_array_alloc(n, sizeof(*colors));
    if (!colors)
        return CQ_MEMORY;
    (void)memcpy(colors, d->labels, (size_t)n * sizeof(*colors));
    part->labels = d->labels;
    part->image = image;
    int status = cq_priv_rebuild(part, 0);
    if (status < 0) {
        free(colors);
        return status;
    }
    for (int i = 0; i < part->count; ++i)
        part->regions[i] = (CqRegion){.parent = i};
    for (int i = 0; i < n; ++i) {
        CqRegion *r = &part->regions[part->labels[i]];
        ++r->count;
        r->key = (uint32_t)colors[i];
    }
    free(colors);
    enforce(part, d->profile.minimum);
    for (int i = 0; i < n; ++i)
        d->labels[i] = (int)part->regions[part->labels[i]].key;
    return CQ_OK;
}

static int renumber(CqPartition *part)
{
    int status = cq_priv_rebuild(part, 0);
    if (status == CQ_OK)
        cq_priv_recount(part);
    return status;
}

static int finish(CqPartition *part, const CqProfile *p)
{
    if (p->diagonal) {
        CqMergePass pass = {.threshold = (float)p->final};
        scan(part, &pass, 1);
    }
    resolve(part);
    if (p->diagonal)
        (void)cq_priv_diagonals(part->image, part->labels);
    int status = renumber(part);
    if (status < 0)
        return status;
    if (p->minimum > 1 && part->count > 1) {
        enforce(part, p->minimum);
        status = renumber(part);
        if (status < 0)
            return status;
    }
    return CQ_OK;
}

int cq_priv_partition_step(CqPartition *part, const CqProfile *p)
{
    /* Without transfers or merges, an identical scan can unlock a pair only
       after strictly exceeding the smallest rejected cost. */
    assert(part->count >= 1 && part->count <= part->capacity);
    assert(part->iteration >= 0 && part->iteration <= p->iterations);
    for (int step = part->iteration; step < p->iterations; ++step) {
        if (part->count == 1)
            break;
        CqMergePass pass = {.threshold = cq_priv_lambda(p, step)};
        int final = pass.threshold == (float)p->final;
        if (final && !p->diagonal)
            pass.minimum = p->minimum;
        part->iteration = step + 1;
        if (pass.threshold > part->threshold ||
            pass.minimum != part->previous_minimum) {
            scan(part, &pass, 0);
            part->unsettled |= pass.changed;
            part->threshold = pass.changed ? -1 : part->next;
            part->previous_minimum = pass.minimum;
        }
        if ((step + 1) % p->renumber == 0 && part->unsettled) {
            resolve(part);
            int status = renumber(part);
            if (status < 0)
                return status;
            part->threshold = -1;
        }
        if (!part->unsettled && part->threshold >= 0 && final)
            break;
        if (part->iteration < p->iterations && pass.changed)
            return 1;
    }
    return finish(part, p);
}

int cq_priv_partition_start(CqPartition *part, const CqImage *image,
                            int *labels, const CqProfile *profile)
{
    assert(image && labels && profile);
    assert(image->width > 0 && image->height > 0);
    *part = (CqPartition){.image = image, .labels = labels};
    for (int y = 0; y < image->height; y += CQ_TILE_SIZE) {
        for (int x = 0; x < image->width; x += CQ_TILE_SIZE)
            divide(part, x, y, profile->preliminary);
    }
    part->regions = cq_priv_array_alloc(part->count, sizeof(*part->regions));
    if (!part->regions)
        return CQ_MEMORY;
    part->capacity = part->count;
    cq_priv_recount(part);
    part->threshold = -1;
    return CQ_OK;
}

int cq_priv_partition_init(CqPartition *part, const CqImage *image, int *labels,
                           const CqProfile *profile)
{
    int status = cq_priv_partition_start(part, image, labels, profile);
    if (status < 0)
        return status;
    for (int i = 0; i < profile->iterations; ++i) {
        status = cq_priv_partition_step(part, profile);
        if (status < 0) {
            cq_priv_partition_uninit(part);
            return status;
        }
        if (!status)
            break;
    }
    assert(part->count >= 1 && part->count <= part->capacity);
    return CQ_OK;
}

void cq_priv_partition_uninit(CqPartition *part)
{
    free(part->regions);
    *part = (CqPartition){0};
}
