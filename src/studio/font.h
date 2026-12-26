#ifndef CQ_FONT_H
#define CQ_FONT_H

#include "canvas.h"
#include "stream.h"

enum {
    CQ_GLYPH_SIDE = 36,
    CQ_MAX_NODES = 1024,
    CQ_MAX_SPANS = 4096,
    CQ_MAX_PARTS = 24,
    CQ_MAX_LOOPS = 96,
    CQ_CACHE_SLOTS = 768
};

typedef struct CqGlyph {
    int code;
    int height;
    int width;
    int x;
    int y;
    double advance;
    CqTextSize style;
    unsigned char mask[CQ_GLYPH_SIDE * CQ_GLYPH_SIDE];
} CqGlyph;

/** Own the font file until close. All table views borrow from data. */
typedef struct CqTypeface {
    unsigned char *data;
    CqBytes cmap;
    CqBytes loca;
    CqBytes glyf;
    CqBytes hmtx;
    int units;
    int indices;
    int metrics;
    int glyphs;
} CqTypeface;

typedef struct CqFontNode {
    int x;
    int y;
    unsigned flags;
} CqFontNode;

typedef struct CqFontEdge {
    CqPoint a;
    CqPoint b;
} CqFontEdge;

typedef struct CqFontPart {
    int glyph;
    double a;
    double b;
    double c;
    double d;
    double x;
    double y;
} CqFontPart;

/**
 * Per-studio scratch storage. A bounded list replaces recursion when a
 * composite glyph references other glyphs, even for cyclic font data.
 */
typedef struct CqGlyphOutline {
    CqFontNode nodes[CQ_MAX_NODES];
    CqFontEdge edges[CQ_MAX_SPANS];
    CqFontPart parts[CQ_MAX_PARTS];
    double intersections[CQ_MAX_SPANS];
    int count;
    int pending;
} CqGlyphOutline;

struct CqTypography {
    CqTypeface faces[2];
    CqGlyph cache[CQ_CACHE_SLOTS];
    CqGlyphOutline scratch;
};

int cq_priv_typeface_open(CqTypeface *face, const char *path);
void cq_priv_typeface_close(CqTypeface *face);
int cq_priv_font_render(const CqTypeface *face, CqGlyphOutline *shape,
                        CqGlyph *glyph, int size);
void cq_priv_font_basic(CqGlyph *glyph, int size);

#endif
