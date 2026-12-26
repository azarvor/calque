#include "ui.h"

#include <math.h>

static void grid(CqStudio *s, CqRect area)
{
    const CqViewport *v = &s->view;
    int x0 = (int)floor((area.x - v->origin.x) / v->zoom);
    int y0 = (int)floor((area.y - v->origin.y) / v->zoom);
    for (int i = x0; i <= s->image->width; ++i) {
        int x = (int)round(v->origin.x + i * v->zoom);
        if (x >= area.x + area.w)
            break;
        cq_priv_tint(&s->canvas, cq_priv_rect(x, area.y, 1, area.h), CQ_NAVY,
                     72);
    }
    for (int i = y0; i <= s->image->height; ++i) {
        int y = (int)round(v->origin.y + i * v->zoom);
        if (y >= area.y + area.h)
            break;
        cq_priv_tint(&s->canvas, cq_priv_rect(area.x, y, area.w, 1), CQ_NAVY,
                     72);
    }
}

static CqPoint screen_point(const CqViewport *v, CqPoint p)
{
    return (CqPoint){v->origin.x + p.x * v->zoom, v->origin.y + p.y * v->zoom};
}

static void anchor(CqCanvas *c, CqPoint p)
{
    cq_priv_circle(c, p, 3.2, CQ_BRAND_COLOR);
    cq_priv_circle(c, p, 1.8, CQ_WHITE);
}

static void handle(CqCanvas *c, CqPoint knot, CqPoint arm)
{
    double dx = arm.x - knot.x;
    double dy = arm.y - knot.y;
    if (dx * dx + dy * dy < 36)
        return;
    cq_priv_line(c, knot, arm, 1.0, 0x88591a);
    cq_priv_circle(c, arm, 2.8, CQ_WHITE);
    cq_priv_circle(c, arm, 2.0, CQ_GOLD);
}

static void edges(CqStudio *s, const CqPaths *paths, int lines)
{
    CqCanvas *c = &s->canvas;
    CqViewport *v = &s->view;
    uint32_t color = v->view == CQ_PATH_VIEW ? CQ_NAVY : 0x3965ed;
    for (int i = 0; i < paths->curve_count; ++i) {
        CqCurve curve = paths->curves[i];
        curve.a = screen_point(v, curve.a);
        curve.b = screen_point(v, curve.b);
        curve.c = screen_point(v, curve.c);
        curve.d = screen_point(v, curve.d);
        if (s->layers[CQ_SHOW_HANDLES] && !curve.line) {
            handle(c, curve.a, curve.b);
            handle(c, curve.d, curve.c);
        }
        if (lines)
            cq_priv_bezier(c, curve, 1.15, color);
    }
}

void cq_priv_overlays(CqStudio *s, CqRect area)
{
    if (!area.w || !area.h)
        return;
    CqCanvas *c = &s->canvas;
    CqRect old = c->clip;
    c->clip = area;
    const CqPaths *paths = &s->drawing->paths;
    if (s->view.view == CQ_PATH_VIEW)
        cq_priv_tint(c, area, CQ_WHITE, 209);
    if (s->layers[CQ_SHOW_GRID] && s->view.zoom >= 6)
        grid(s, area);
    int lines = s->layers[CQ_SHOW_EDGES] || s->view.view == CQ_PATH_VIEW;
    if (lines || s->layers[CQ_SHOW_HANDLES])
        edges(s, paths, lines);
    if (s->layers[CQ_SHOW_NODES] || s->layers[CQ_SHOW_HANDLES]) {
        for (int i = 0; i < paths->curve_count; ++i) {
            anchor(c, screen_point(&s->view, paths->curves[i].a));
            anchor(c, screen_point(&s->view, paths->curves[i].d));
        }
    }
    c->clip = old;
}

void cq_priv_layer_menu(CqStudio *s)
{
    const char *const labels[] = {cq_priv_tr(s, CQ_MSG_OVERLAY_CURVES),
                                  cq_priv_tr(s, CQ_MSG_OVERLAY_NODES),
                                  cq_priv_tr(s, CQ_MSG_OVERLAY_HANDLES),
                                  cq_priv_tr(s, CQ_MSG_OVERLAY_GRID)};
    static const char *const keys[] = {"P", "N", "K", "R"};
    CqCanvas *c = &s->canvas;
    const CqTheme *t = c->theme;
    CqRect v = s->view.bounds;
    CqRect r = cq_priv_rect(v.x + 17, v.y + v.h - 302, 274, 233);
    (void)cq_priv_hit(s, c->clip, CQ_ACTION_CLOSE, 0, NULL);
    cq_priv_shadow(c, r, 6, 12, 80);
    cq_priv_window(c, r, cq_priv_tr(s, CQ_MSG_OVERLAY_TITLE));
    cq_priv_button(s, cq_priv_rect(r.x + r.w - 37, r.y + 7, 29, 29),
                   CQ_ACTION_CLOSE, 0, CQ_ICON_CLOSE, NULL,
                   CQ_BUTTON_CLOSE_BUTTON, cq_priv_tr(s, CQ_MSG_ACTION_CLOSE));
    for (int i = 0; i < CQ_LAYER_COUNT; ++i) {
        CqRect row = cq_priv_rect(r.x + 18, r.y + 50 + 42 * i, r.w - 36, 42);
        cq_priv_toggle(s, row, CQ_ACTION_LAYER, i, s->layers[i], labels[i]);
        CqRect key = cq_priv_rect(row.x + row.w - 22, row.y + 10, 22, 22);
        cq_priv_box(c, key, 3, t->border, t->surface);
        cq_priv_label(c, key, CQ_ALIGN_CENTER, CQ_TEXT_CAPTION, t->muted,
                      keys[i]);
    }
}
