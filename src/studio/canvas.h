#ifndef CQ_CANVAS_H
#define CQ_CANVAS_H

#include "core.h"
#include "theme.h"

typedef struct CqTypography CqTypography;

/** Half-open pixel rectangle. Nonpositive extents represent empty areas. */
typedef struct CqRect {
    int x;
    int y;
    int w;
    int h;
} CqRect;

typedef struct CqCanvas {
    CqImage *image;
    CqTypography *fonts;
    CqRect clip;
    const CqTheme *theme;
} CqCanvas;

typedef enum CqTextSize {
    CQ_TEXT_TINY,
    CQ_TEXT_CAPTION,
    CQ_TEXT_BODY,
    CQ_TEXT_LABEL,
    CQ_TEXT_PARAGRAPH,
    CQ_TEXT_EMPHASIS,
    CQ_TEXT_TITLE,
    CQ_TEXT_BRAND,
    CQ_TEXT_HEADING,
    CQ_TEXT_HERO
} CqTextSize;

typedef enum CqAlign { CQ_ALIGN_LEFT, CQ_ALIGN_CENTER, CQ_ALIGN_RIGHT } CqAlign;

static inline CqRect cq_priv_rect(int x, int y, int w, int h)
{
    return (CqRect){x, y, w, h};
}

static inline CqRect cq_priv_inset(CqRect r, int d)
{
    return (CqRect){r.x + d, r.y + d, r.w - 2 * d, r.h - 2 * d};
}

static inline int cq_priv_inside(CqRect r, int x, int y)
{
    return x >= r.x && x < (int64_t)r.x + r.w && y >= r.y &&
           y < (int64_t)r.y + r.h;
}

static inline int cq_priv_clamp(int value, int lower, int upper)
{
    if (value < lower)
        return lower;
    return value > upper ? upper : value;
}

CqRect cq_priv_intersect(CqRect a, CqRect b);
uint32_t cq_priv_blend(uint32_t bg, uint32_t fg, uint32_t opacity);
void cq_priv_fill(CqCanvas *c, CqRect r, uint32_t rgb);
void cq_priv_tint(CqCanvas *c, CqRect r, uint32_t rgb, uint32_t alpha);
void cq_priv_shade_rect(CqCanvas *c, CqRect r, double radius, uint32_t top,
                        uint32_t bottom);
void cq_priv_round(CqCanvas *c, CqRect r, double radius, uint32_t rgb);
void cq_priv_box(CqCanvas *c, CqRect r, double radius, uint32_t edge,
                 uint32_t fill);
void cq_priv_line(CqCanvas *c, CqPoint p, CqPoint q, double width,
                  uint32_t rgb);
void cq_priv_circle(CqCanvas *c, CqPoint p, double radius, uint32_t rgb);
void cq_priv_bezier(CqCanvas *c, CqCurve curve, double width, uint32_t rgb);
void cq_priv_shadow(CqCanvas *c, CqRect r, int radius, int blur, int shade);
int cq_priv_utf8(const char *text, int *length);
int cq_priv_encode(char *text, int code);
CqTypography *cq_priv_fonts_alloc(void);
void cq_priv_fonts_free(CqTypography **ptr);
int cq_priv_width_span(CqTypography *fonts, CqTextSize style, const char *text,
                       int bytes);
int cq_priv_width(CqTypography *fonts, CqTextSize style, const char *text);
void cq_priv_label(CqCanvas *c, CqRect r, CqAlign align, CqTextSize style,
                   uint32_t rgb, const char *text);

#endif
