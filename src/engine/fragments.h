#ifndef CQ_FRAGMENTS_H
#define CQ_FRAGMENTS_H

#include "color.h"
#include "core.h"

typedef struct CqMesh CqMesh;

enum {
    CQ_ON_X = 1,
    CQ_ON_Y = 2,
    CQ_ON_BOTH = 3,
    CQ_AT_END = 4,
    CQ_CUT_CODES = 8
};

/* Compute lengths in double precision. Round coordinates to single precision
   for area measurements. */
typedef struct CqCut {
    float x;
    float y;
    float position;
    /* Once area is known, the derivative needs both join endpoints and no
       longer uses rotation. */
    union {
        float rotation;
        struct {
            signed char first;
            signed char last;
        } via;
    };
    int event;
    int ring;
    int next;
} CqCut;

/** Coverage and error at a source pixel crossed by a fitted contour. */
typedef struct CqSite {
    int pixel;
    int x;
    int y;
    int tail;
    CqTint target;
    double loss;
    double saved;
    int begin;
    int end;
} CqSite;

typedef struct CqPaint {
    CqTint color;
    int suspect;
} CqPaint;

/**
 * Temporary coverage model. Borrow the image and drawing and own the
 * cut, site, color and lookup arrays. Release with cq_priv_fragments_uninit().
 */
typedef struct CqFragments {
    const CqDrawing *drawing;
    const CqImage *image;
    CqCut *cuts;
    int *map;
    CqSite *sites;
    int capacity;
    int used;
    int count;
    double *fixed;
    int fixed_count;
    CqPaint *paint;
    int slots;
    int added;
} CqFragments;

int cq_priv_fragments_init(CqFragments *f, const CqMesh *mesh,
                           const CqDrawing *d, const CqImage *image);
void cq_priv_fragments_uninit(CqFragments *f);
int cq_priv_split(CqFragments *f, const CqMesh *mesh);
double cq_priv_fragment_energy(CqFragments *f, CqMesh *mesh, int gradient);
void cq_priv_fragments_commit(CqFragments *f);

#endif
