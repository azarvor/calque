#ifndef CQ_BOUNDARY_H
#define CQ_BOUNDARY_H

#include "mesh.h"

enum {
    CQ_LOCAL_ARCS,
    CQ_ROUTE_INIT,
    CQ_ROUTE_CUT,
    CQ_ROUTE_CURVES,
    CQ_ROUTE_RINGS,
    CQ_ROUTE_HOLES
};

typedef struct CqOutline {
    int count;
    int start;
    int joints;
    double area;
} CqOutline;

/** Storage requirements counted before tracing individual contours. */
typedef struct CqExtent {
    int edges;
    int curves;
    int outlines;
    int longest;
    int arcs;
    int runs;
    int extra;
} CqExtent;

typedef struct CqArc {
    int key;
    int first;
    int count;
    int next;
} CqArc;

typedef struct CqRun {
    int start;
    int count;
    union {
        int first;
        int successor;
    };
    int last;
    int next;
    int child;
} CqRun;

/**
 * Incremental contour construction. Borrow the drawing and source grid
 * and own scratch storage until uninit. Transfer paths only on success.
 */
typedef struct CqTrace {
    const CqDrawing *drawing;
    const CqImage *image;
    CqPaths paths;
    CqExtent extent;
    CqChain chain;
    CqMesh mesh;
    unsigned char *seen;
    int *queue;
    int *edges;
    CqArc *arcs;
    int *buckets;
    CqRun *runs;
    int stage;
    int current;
    int stored;
    int cursor;
} CqTrace;

/* During mesh scanning, low bits mark visited pixel sides. The four high bits
   index vertex occurrences and indicate whether the opposite side belongs to
   the parent. */
static inline int cq_priv_inner_side(const CqTrace *trace, int entry)
{
    unsigned mask = 16u << (entry % 4);
    return (trace->seen[entry / 4] & mask) != 0;
}

int cq_priv_picking_init(CqTrace *trace);
void cq_priv_save_polygons(CqTrace *trace);
int cq_priv_index_faces(CqTrace *trace);
int cq_priv_route_step(CqTrace *trace);
int cq_priv_mesh_init(CqTrace *trace);
CqPoint cq_priv_curve_start(const CqPaths *paths, int ref);
int cq_priv_mesh_step(CqTrace *trace);
void cq_priv_mesh_uninit(CqMesh *mesh);
int cq_priv_field_init(CqTrace *trace, int fragments);
void cq_priv_field_uninit(CqMesh *mesh);
CqPoint cq_priv_initial(CqTrace *trace, CqPoint grid);
int cq_priv_opposite(const CqDrawing *drawing, int edge);
int cq_priv_next_edge(const CqTrace *trace, int edge, int inner, int *joint);
CqPoint cq_priv_vertex(const CqDrawing *drawing, int edge);
int cq_priv_outline(CqTrace *trace, int edge, int inner, CqOutline *outline);
int cq_priv_trace_init(CqTrace *trace, const CqDrawing *d,
                       const CqImage *image);
/**
 * Return a positive value while more work remains, zero on completion
 * or a negative status. Release partial storage with cq_priv_trace_uninit().
 */
int cq_priv_trace_step(CqTrace *trace);
void cq_priv_trace_uninit(CqTrace *trace);
int cq_priv_append_loop(CqTrace *trace, CqOutline *outline, int color);
void cq_priv_align_loop(CqTrace *trace, const CqOutline *outline, CqLoop *loop);
void cq_priv_order_holes(CqLoop *holes, int count);
void cq_priv_join_holes(CqTrace *trace);

#endif
