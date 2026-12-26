#ifndef CQ_SHADOW_H
#define CQ_SHADOW_H

#include "refine.h"

/* Store only measurements used by the two trees. */
typedef struct CqFringe {
    double energy;
    double laplace;
    double variance;
    double distance;
    double light;
    double residual;
    double ratio;
    int count;
    int neighbors;
    int broad;
    int deep;
    int brighter;
    int darker;
} CqFringe;

typedef struct CqRemoval {
    double energy;
    double laplace;
    double distance;
    double before;
    double after;
    int count;
    int area;
    int flagged;
} CqRemoval;

typedef struct CqEdge {
    int pixel;
    int target;
    float cost;
} CqEdge;

int cq_priv_fringe(const CqFringe *f);
int cq_priv_accept(const CqRemoval *m, int quality);
int cq_priv_flood(const CqRefine *r, const CqRemoval *cases, CqEdge *queue,
                  int id);
void cq_priv_restore(const CqRefine *r, int id);
void cq_priv_review(CqRefine *r, CqRemoval *cases, CqEdge *queue, int quality);

#endif
