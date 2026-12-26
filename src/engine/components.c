#include "segment.h"

#include <assert.h>
#include <stdlib.h>

static int matches(const CqRegion *colors, int a, int b)
{
    return a == b || (colors && b >= 0 && colors[a].key == colors[b].key);
}

/* A negative label marks a visited pixel. It holds the parent index during
   descent and the final component index on return, avoiding an auxiliary stack.
   */
static void fill(int *labels, int w, int n, int first, int id,
                 const CqRegion *colors)
{
    int match = labels[first];
    int i = first;
    assert(match >= 0 && id >= 0 && id < n);
    labels[i] = -1;
    /* Traverse every discovery tree edge twice. The first raster pixel of the
       component is the root. */
    for (int step = 0; step < 2 * (n - first); ++step) {
        int next = -1;
        if (i % w < w - 1 && matches(colors, match, labels[i + 1]))
            next = i + 1;
        else if (i < n - w && matches(colors, match, labels[i + w]))
            next = i + w;
        else if (i % w && matches(colors, match, labels[i - 1]))
            next = i - 1;
        else if (i >= w && matches(colors, match, labels[i - w]))
            next = i - w;
        if (next >= 0) {
            labels[next] = -1 - i;
            i = next;
            continue;
        }
        int parent = -1 - labels[i];
        labels[i] = -1 - id;
        if (i == first)
            return;
        assert(parent >= first && parent < n);
        i = parent;
    }
    assert(0);
}

int cq_priv_components(const CqImage *image, int *labels,
                       const CqRegion *colors)
{
    assert(image && labels && image->width > 0);
    assert(image->height > 0 && image->width <= CQ_PIXELS / image->height);
    int n = image->width * image->height;
    int count = 0;
    for (int i = 0; i < n; ++i) {
        if (labels[i] >= 0)
            fill(labels, image->width, n, i, count++, colors);
    }
    for (int i = 0; i < n; ++i) {
        labels[i] = -1 - labels[i];
        assert(labels[i] >= 0 && labels[i] < count);
    }
    return count;
}

/* A transfer can split a region into islands. Allocate a new table only if the
   old one is too small. Recompute sums in row order. */
int cq_priv_rebuild(CqPartition *part, int by_color)
{
    const CqRegion *colors = by_color ? part->regions : NULL;
    int count = cq_priv_components(part->image, part->labels, colors);
    assert(count > 0 && count <= CQ_PIXELS);
    if (count > part->capacity) {
        CqRegion *regions = cq_priv_array_alloc(count, sizeof(*regions));
        if (!regions)
            return CQ_MEMORY;
        free(part->regions);
        part->regions = regions;
        part->capacity = count;
    }
    assert(part->regions && part->capacity >= count);
    part->count = count;
    return CQ_OK;
}
