#ifndef CQ_CORE_H
#define CQ_CORE_H

#include <stddef.h>
#include <stdint.h>

#include "calque.h"

enum {
    CQ_SIDE = 32768,
    CQ_PIXELS = 20000000,
    CQ_MAX_DPI = 9600,
    CQ_EDGES = 4194304,
    CQ_PALETTE = 256,
    CQ_AUTO = 3,
    CQ_FLEXIBLE = 257,
    CQ_CLASSIFY = 9,
    CQ_PHASES = 3,
    CQ_TOP_COLORS = 12,
    CQ_KEYS = CQ_DECIMALS + 1,
    CQ_SEED_MODULUS = 9973
};

enum {
    CQ_IMAGE_KNOWN_SUFFIX = 1,
    CQ_IMAGE_AVERAGED = 2,
    CQ_IMAGE_PREPARED = 4,
    CQ_IMAGE_EXAMPLE = 8
};

/**
 * Own width * height contiguous pixels. The public view uses straight
 * alpha. Prepared grids carry CQ_IMAGE_PREPARED and premultiplied colors.
 */
struct CqImage {
    int width;
    int height;
    uint32_t *pixels;
    int attributes;
};

/* A proposal resumes the sequence after eleven trials. RGB colors cannot always
   recover the premultiplied values. */
typedef struct CqSelection {
    unsigned seed;
    uint32_t inks[CQ_TOP_COLORS];
} CqSelection;

/**
 * Configuration copied into a job. Entries in v use CqKey indices and
 * the ranges in core.c. The first count colors form a fixed palette.
 */
struct CqOptions {
    int v[CQ_KEYS];
    int count;
    uint32_t colors[CQ_PALETTE];
    uint32_t background;
    CqSelection proposal;
};

/** Parameters and stopping criteria for one contour smoothing phase. */
typedef struct CqPhase {
    int enabled;
    int corners;
    int elastic;
    int restart;
    int minimum;
    int maximum;
    int patience;
    int search;
    double prior;
    double length;
    double epsilon;
    double relative;
    double absolute;
} CqPhase;

/**
 * Codes 0..8 combine category and quality. CQ_CLASSIFY is reserved for
 * the initial analysis. Advanced options override individual stages.
 */
typedef struct CqProfile {
    int code;
    int noise;
    int iterations;
    int minimum;
    int renumber;
    int rejection;
    int cluster;
    int contour_aa;
    int lines;
    int diagonal;
    int fit_steps;
    int grid;
    double preliminary;
    double initial;
    double final;
    double rise;
    double perturbation;
    double fit_start;
    double fit_end;
    CqPhase phase[CQ_PHASES];
    int keep_islands;
} CqProfile;

/** Subpixel coordinates measured from the top left of an image. */
typedef struct CqPoint {
    double x;
    double y;
} CqPoint;

/**
 * Cubic Bézier from a to d with control points b and c. For a straight
 * segment, line is nonzero and the endpoints suffice.
 */
typedef struct CqCurve {
    CqPoint a;
    CqPoint b;
    CqPoint c;
    CqPoint d;
    int line;
} CqCurve;

/**
 * One oriented contour. In finished paths, start and count select
 * signed curve references. The mesh uses the same storage while fitting.
 */
typedef struct CqLoop {
    int start;
    int count;
    union {
        int leading;
        int closing;
    };
    int color;
    int component;
    /* The mesh reuses these arrays during smoothing. */
    union {
        int edge;
        int omitted;
        int first_run;
    };
    double area;
} CqLoop;

typedef struct CqPickFace {
    int start;
    int count;
    unsigned char hidden;
    unsigned char visited;
} CqPickFace;

/**
 * Optional polygon index owned by a selectable drawing. The hidden
 * count lets export skip the per-face test when all shapes are visible.
 */
typedef struct CqPicking {
    CqPickFace *faces;
    CqPoint *points;
    int *map;
    int hidden;
} CqPicking;

/**
 * Store each shared boundary once. A signed reference of magnitude i + 1
 * selects curve i. Negative references traverse the curve in reverse.
 */
typedef struct CqPaths {
    CqCurve *curves;
    int *refs;
    CqLoop *loops;
    int *first;
    int curve_count;
    int ref_count;
    int loop_count;
    int components;
    CqPicking pick;
} CqPaths;

static inline int cq_priv_hidden(const CqPaths *p, int component)
{
    return p->pick.hidden && p->pick.faces[component].hidden;
}

/**
 * Palette trials indexed by color count. The seed lets edits resume the
 * same deterministic search without sharing mutable state.
 */
typedef struct CqSuggestions {
    uint32_t colors[CQ_TOP_COLORS + 1][CQ_TOP_COLORS];
    uint32_t inks[CQ_TOP_COLORS + 1][CQ_TOP_COLORS];
    double error[CQ_TOP_COLORS + 1];
    int selected;
    int first;
    unsigned seed;
} CqSuggestions;

/** Classification and palette decisions retained for later edits. */
typedef struct CqAnalysis {
    int category;
    int quality;
    int regions;
    int colors;
    int peaks;
    int alpha_kind;
    double sharpness;
    double distant;
    double energy;
    CqSuggestions suggestions;
    int initial_choice;
    unsigned palette_seed;
    unsigned contour_seed;
} CqAnalysis;

typedef struct CqInk {
    uint32_t value;
    uint32_t display;
} CqInk;

/**
 * Own the region map, palette, original inks and fitted paths. Each
 * pixel label indexes colors[0..count). Visibility affects only paths,
 * so editing a mask never changes the region map.
 */
struct CqDrawing {
    int width;
    int height;
    int *labels;
    uint32_t *colors;
    int count;
    uint32_t background;
    CqProfile profile;
    CqAnalysis analysis;
    CqPaths paths;
    CqInk *inks;
    int ink_count;
    int selectable;
};

/* Edits can add slots or change colors. Undo recovers the computed value
   without reversing a rounding operation. */
static inline int cq_priv_original_ink(const CqDrawing *d, int id)
{
    return id >= 0 && id < d->ink_count && d->colors[id] == d->inks[id].display;
}

/** Allocate a zeroed array. Return NULL for invalid sizes or failure. */
void *cq_priv_array_alloc(int count, size_t element_bytes);
/** On success width * height fits in int and is at most CQ_PIXELS. */
int cq_priv_dimensions(int width, int height);
void cq_priv_status(int *status, int code);
void cq_priv_options_init(CqOptions *options);
void cq_priv_profile_init(CqProfile *profile, int code,
                          const CqOptions *options);
/** Resample a borrowed raster into a new w by h image, in pixels. */
CqImage *cq_priv_sample_alloc(const CqImage *src, int w, int h, int aa,
                              int *code);
int cq_priv_alpha_kind(const CqImage *src);
/**
 * Fill a separate destination of equal dimensions. On failure discard
 * its contents. The input and options stay unchanged.
 */
int cq_priv_prepare(CqImage *dst, const CqImage *src, const CqOptions *options,
                    int noise);
CqDrawing *cq_priv_drawing_alloc(int width, int height);
void cq_priv_advanced(CqOptions *options);
int cq_priv_paths_init(CqDrawing *drawing, const CqImage *image);
int cq_priv_face_at(CqDrawing *d, CqPoint at);
void cq_priv_face_hide(CqPaths *paths, int id, int hidden);
void cq_priv_paths_uninit(CqPaths *paths);
CqCurve cq_priv_curve(const CqPaths *paths, int ref);
CqPoint cq_priv_evaluate(const CqCurve *curve, double t);
int cq_priv_steps(const CqCurve *curve, double scale, double tolerance);
/**
 * Paint into a disjoint raster. Scale is output pixels per source pixel,
 * x and y are offsets in output pixels, and samples is in 1..16.
 */
int cq_priv_render(const CqDrawing *drawing, CqImage *dst, double scale,
                   double x, double y, int samples);
int cq_priv_raster_size(const CqDrawing *d, const CqOptions *opts, int *width,
                        int *height);
CqImage *cq_priv_raster_alloc(const CqDrawing *d, const CqOptions *opts,
                              int *status);

#endif
