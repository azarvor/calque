#ifndef CQ_REFINE_H
#define CQ_REFINE_H

#include "segment.h"

enum { CQ_REFINE_PASSES = 21, CQ_REFINE_ROUNDS = 4 };

typedef enum CqPatchKind {
    CQ_PATCH_BORDER,
    CQ_PATCH_ALL,
    CQ_PATCH_ORIGINAL,
    CQ_PATCH_WIDE
} CqPatchKind;

typedef struct CqPatch {
    CqTint sum;
    int inside;
    int count;
    int choices;
    int from;
    double energy;
} CqPatch;

typedef struct CqGroup {
    CqTint color;
    int first;
    int last;
    int inside;
    int marked;
    int contact;
    int next_size;
} CqGroup;

/**
 * Reusable workspace for moving boundary pixels between neighboring
 * groups. The partition outlives the refinement passes.
 */
typedef struct CqRefine {
    CqPartition *part;
    CqGroup *groups;
    int *next;
    int *area;
    int *candidates;
    unsigned char *seen;
    int round;
    int pass;
    int capacity;
} CqRefine;

CqTint cq_priv_single_region(const CqPartition *part);
int cq_priv_nearest_region(const CqTint *colors, int count, CqTint v);
int cq_priv_refine_init(CqRefine *r, CqPartition *part);
int cq_priv_refine_step(CqRefine *r);
int cq_priv_adjust(CqRefine *r, const CqProfile *profile,
                   const CqPalette *palette);
CqPatch cq_priv_patch_init(CqRefine *r, int id, CqPatchKind kind);
void cq_priv_index_regions(CqRefine *r, int radius);
int cq_priv_interior(const CqPartition *p, int i, int radius);
double cq_priv_score(const CqRefine *r, int i, int from, int to,
                     CqPatchKind kind);
int cq_priv_shadows(CqRefine *r, int quality);
void cq_priv_refine_uninit(CqRefine *r);
double cq_priv_trial(CqRefine *r, int from, int to);
double cq_priv_mix_cost(const CqTint *colors, int count, uint32_t value);

#endif
