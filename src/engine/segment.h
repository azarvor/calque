#ifndef CQ_SEGMENT_H
#define CQ_SEGMENT_H

#include "color.h"
#include "core.h"

/* The center plus at most eight distinct neighbors contribute to a mixture,
   even when the search radius extends to a second ring. */
enum { CQ_NEIGHBORS = 9 };

/**
 * A union-find entry. Before final assignment, count and the four
 * channel sums describe the pixels belonging to the representative.
 */
typedef struct CqRegion {
    int parent;
    int count;
    /* After the final pass the representative can replace the sums. */
    union {
        float total[4];
        CqTint color;
        uint32_t key;
    };
} CqRegion;

/**
 * Borrow an immutable image and a writable label per pixel. The
 * partition owns its region table until cq_priv_partition_uninit().
 */
typedef struct CqPartition {
    const CqImage *image;
    CqRegion *regions;
    int *labels;
    int count;
    int capacity;
    double next;
    double threshold;
    int previous_minimum;
    int iteration;
    int unsettled;
} CqPartition;

typedef struct CqPalette {
    int count;
    int peaks;
    uint32_t colors[CQ_PALETTE];
} CqPalette;

static inline CqTint cq_priv_center(const CqRegion *region)
{
    float inv = 1.0f / (float)region->count;
    return (CqTint){{region->total[0] * inv, region->total[1] * inv,
                     region->total[2] * inv, region->total[3] * inv}};
}

int cq_priv_components(const CqImage *image, int *labels,
                       const CqRegion *colors);
int cq_priv_rebuild(CqPartition *part, int by_color);
int cq_priv_diagonals(const CqImage *image, int *labels);
void cq_priv_recount(CqPartition *p);
int cq_priv_compare(CqPartition *part, int i, int j, float limit, int minimum);
float cq_priv_ward(const CqRegion *a, const CqRegion *b);
float cq_priv_lambda(const CqProfile *profile, int step);
int cq_priv_partition_start(CqPartition *part, const CqImage *image,
                            int *labels, const CqProfile *profile);
/**
 * Advance the merge process. Return positive to continue, CQ_OK when done
 * or a negative status on error.
 */
int cq_priv_partition_step(CqPartition *part, const CqProfile *profile);
int cq_priv_minimum_colors(CqPartition *part, const CqImage *image,
                           CqDrawing *d);
int cq_priv_partition_init(CqPartition *part, const CqImage *image, int *labels,
                           const CqProfile *profile);
void cq_priv_partition_uninit(CqPartition *part);
int cq_priv_classify(CqAnalysis *analysis, const CqImage *image, int *labels);
int cq_priv_nearest(const CqTint *colors, int count, CqTint pixel);
/** Return 1..CQ_NEIGHBORS distinct IDs, with the center always first. */
int cq_priv_neighbors(const CqImage *image, const int *labels, int pixel,
                      int from, int to, int radius, int *ids);
/** Compute one weight per color. Invalid counts leave the output untouched. */
int cq_priv_tint_weights(const CqTint *colors, int count, uint32_t value,
                         double *out);

#endif
