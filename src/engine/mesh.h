#ifndef CQ_MESH_H
#define CQ_MESH_H

#include "color.h"
#include "fragments.h"
#include "geometry.h"

/**
 * One smoothing phase. Mesh or chain supplies the borrowed knots.
 * Iteration and restart counters belong to this operation.
 */
typedef struct CqSearch {
    CqMesh *mesh;
    CqChain *chain;
    CqKnot *knots;
    const CqPhase *phase;
    int count;
    int iteration;
    int stable;
    int cycle;
    int restart;
    double energy;
    double step;
    double largest;
    double magnitude;
    double estimate;
    double best;
} CqSearch;

typedef struct CqSeam {
    int a;
    int b;
    CqStrip strip;
    int next[4];
} CqSeam;

typedef struct CqResidual {
    CqColor error;
    uint32_t base;
    uint32_t target;
} CqResidual;

enum { CQ_NEAREST = 50 };

/* Head and last ring use vertex indices. Links and contours use occurrence
   indices with zero terminating each list. */
typedef struct CqIncident {
    int head;
    int next;
    int ring;
    int last;
    uint32_t included;
} CqIncident;

typedef struct CqNeighborhood {
    unsigned char count;
    unsigned char offsets[CQ_NEAREST - 1];
} CqNeighborhood;

/**
 * Shared boundary vertices and their incident rings. The heads array
 * borrows the trace queue. Local processing can take over if allocating
 * the full mesh fails.
 */
struct CqMesh {
    int *vertices;
    int *heads;
    CqKnot *knots;
    CqLoop *rings;
    int *ids;
    int ring_count;
    int used;
    CqSeam *seams;
    CqResidual *cells;
    int count;
    int edges;
    int active;
    double constant;
    int capacity;
    int phase;
    int maximum;
    int completed;
    int width;
    int height;
    CqSearch search;
    CqFragments fragments;
    CqIncident *incidents;
    CqNeighborhood *neighbors;
    int offset[81];
};

void cq_priv_search_begin(CqSearch *s, CqMesh *mesh, CqChain *chain,
                          const CqPhase *phase);
int cq_priv_descent_step(CqSearch *s);
double cq_priv_mesh_energy(CqMesh *mesh, const CqPhase *phase, int gradient);
int cq_priv_reweight(CqMesh *mesh);
int cq_priv_guard(CqMesh *mesh);
int cq_priv_contacts_init(CqMesh *mesh, void *storage);
int cq_priv_contact_list(const CqMesh *mesh, int start, int *entries);
int cq_priv_feedback(CqMesh *mesh, int complete);
int cq_priv_mark_junctions(CqMesh *mesh);
void cq_priv_mark_corners(CqMesh *mesh);

#endif
