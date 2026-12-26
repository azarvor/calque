#include "ui.h"

#include <assert.h>
#include <math.h>

void cq_priv_board(CqCanvas *c, CqRect r)
{
    const CqTheme *t = c->theme;
    cq_priv_fill(c, r, t->board);
    for (int y = r.y + 10; y < r.y + r.h; y += 20) {
        uint32_t *p = c->image->pixels + y * c->image->width;
        for (int x = r.x + 10; x < r.x + r.w; x += 20)
            p[x] = 0xff000000u | c->theme->dots;
    }
}

static uint32_t region_pixel(const CqStudio *s, int i)
{
    const CqDrawing *d = s->drawing;
    const CqHistory *h = &s->history;
    if (!h->painting)
        return d->colors[d->labels[i]];
    int id = h->buffer[i];
    return id < d->count ? d->colors[id] : h->added[id - d->count];
}

static void raster_row(CqStudio *s, CqRect r, int y, int divider)
{
    const CqViewport *v = &s->view;
    int w = s->image->width;
    int h = s->image->height;
    double factor = 1 / v->zoom;
    int sy = (int)floor((y + 0.5 - v->origin.y) * factor);
    int base = cq_priv_clamp(sy, 0, h - 1) * w;
    uint32_t *row = s->canvas.image->pixels + y * s->canvas.image->width;
    int offset = (y - v->bounds.y) * v->cache->width;
    int original = v->view == CQ_SOURCE_VIEW || v->failed;
    const uint32_t *vector = v->cache->pixels + offset;
    for (int x = r.x; x < r.x + r.w; ++x) {
        int sx = (int)floor((x + 0.5 - v->origin.x) * factor);
        int i = base + cq_priv_clamp(sx, 0, w - 1);
        uint32_t pixel;
        if (v->view == CQ_LABEL_VIEW)
            pixel = region_pixel(s, i);
        else if (original || (v->view == CQ_SPLIT_VIEW && x < divider))
            pixel = s->image->pixels[i];
        else
            pixel = vector[x - v->bounds.x];
        unsigned a = pixel >> 24;
        if (a == 255) {
            row[x] = pixel;
        } else {
            uint32_t bg = ((x / 10 + y / 10) % 2) ? 0xeff1f2 : CQ_WHITE;
            row[x] = cq_priv_blend(bg, pixel, a);
        }
    }
}

static void divider_line(CqStudio *s, CqRect area, int x)
{
    if (x < area.x || x >= area.x + area.w)
        return;
    CqCanvas *c = &s->canvas;
    int y = area.y + area.h / 2;
    CqRect line = cq_priv_rect(x - 9, area.y, 18, area.h);
    (void)cq_priv_hit(s, line, CQ_ACTION_SPLIT, 0,
                      cq_priv_tr(s, CQ_MSG_COMPARE_DRAG_HINT));
    CqRect handle = cq_priv_rect(x - 18, y - 18, 36, 36);
    int hover = cq_priv_hit(s, handle, CQ_ACTION_SPLIT, 0,
                            cq_priv_tr(s, CQ_MSG_COMPARE_DRAG));
    cq_priv_tint(c, cq_priv_rect(x - 2, area.y, 4, area.h), CQ_NAVY, 72);
    cq_priv_fill(c, cq_priv_rect(x - 1, area.y, 2, area.h), CQ_WHITE);
    const CqTheme *t = c->theme;
    cq_priv_shadow(c, handle, 18, 8, 60);
    cq_priv_box(c, handle, 18, t->border, hover ? t->select : t->face);
    cq_priv_icon(c, cq_priv_rect(x - 16, y - 10, 20, 20), CQ_ICON_BACK, t->ink);
    cq_priv_icon(c, cq_priv_rect(x - 4, y - 10, 20, 20), CQ_ICON_NEXT, t->ink);
    if (x - area.x > 108 && area.w + area.x - x > 108) {
        CqRect r = cq_priv_rect(area.x + 12, area.y + 12, 72, 26);
        cq_priv_box(c, r, 6, t->border, t->face);
        cq_priv_label(c, r, CQ_ALIGN_CENTER, CQ_TEXT_CAPTION, t->ink,
                      cq_priv_tr(s, CQ_MSG_VIEW_ORIGINAL));
        r.x = area.x + area.w - 94;
        r.w = 82;
        cq_priv_round(c, r, 6, t->accent);
        cq_priv_label(c, r, CQ_ALIGN_CENTER, CQ_TEXT_CAPTION, t->on_accent,
                      cq_priv_tr(s, CQ_MSG_VIEW_VECTOR));
    }
}

static void crop_overlay(CqStudio *s, CqRect area)
{
    CqViewport *v = &s->view;
    CqCanvas *c = &s->canvas;
    CqRect crop = v->crop;
    int x = (int)round(v->origin.x + crop.x * v->zoom);
    int y = (int)round(v->origin.y + crop.y * v->zoom);
    CqRect r = cq_priv_rect(x, y, (int)ceil(crop.w * v->zoom),
                            (int)ceil(crop.h * v->zoom));
    r = cq_priv_intersect(area, r);
    cq_priv_tint(c, cq_priv_rect(area.x, area.y, area.w, r.y - area.y),
                 0x182b39, 135);
    int bottom = r.y + r.h;
    int right = r.x + r.w;
    int h = area.y + area.h - bottom;
    int w = area.x + area.w - right;
    cq_priv_tint(c, cq_priv_rect(area.x, bottom, area.w, h), 0x182b39, 135);
    cq_priv_tint(c, cq_priv_rect(area.x, r.y, r.x - area.x, r.h), 0x182b39,
                 135);
    cq_priv_tint(c, cq_priv_rect(right, r.y, w, r.h), 0x182b39, 135);
    for (int i = 0; i < 4; ++i) {
        unsigned alpha = i == 0 || i == 3 ? 255u : 128u;
        int a = r.x + (r.w - 1) * i / 3;
        int b = r.y + (r.h - 1) * i / 3;
        cq_priv_tint(c, cq_priv_rect(a, r.y, 1, r.h), CQ_WHITE, alpha);
        cq_priv_tint(c, cq_priv_rect(r.x, b, r.w, 1), CQ_WHITE, alpha);
    }
}

static void cursor(CqStudio *s, CqRect area)
{
    CqTool tool = s->view.tool;
    if (tool != CQ_BRUSH_TOOL && tool != CQ_ERASER_TOOL)
        return;
    if (s->modal || s->work || !cq_priv_inside(area, s->mouse.x, s->mouse.y))
        return;
    double r = fmax(3, (s->view.radius - 0.5) * s->view.zoom);
    CqPoint last = {s->mouse.x + r, s->mouse.y};
    int steps = cq_priv_clamp((int)(r * 1.5), 28, 256);
    for (int i = 1; i <= steps; ++i) {
        double angle = 6.283185307179586 * i / steps;
        CqPoint next = {s->mouse.x + r * cos(angle),
                        s->mouse.y + r * sin(angle)};
        cq_priv_line(&s->canvas, last, next, 2.2, CQ_WHITE);
        cq_priv_line(&s->canvas, last, next, 1, 0x182b39);
        last = next;
    }
}

static void cache(CqStudio *s)
{
    CqViewport *v = &s->view;
    int samples = s->mouse.drag == CQ_DRAG_PAN ? 1 : 6;
    int status = cq_priv_render(s->drawing, v->cache, v->zoom,
                                v->origin.x - v->bounds.x,
                                v->origin.y - v->bounds.y, samples);
    v->failed = status < 0;
    v->stale = 0;
    if (v->failed)
        cq_priv_notice(s, cq_priv_tr(s, CQ_MSG_ERROR_PREVIEW));
}

void cq_priv_workspace(CqStudio *s)
{
    CqViewport *v = &s->view;
    CqCanvas *c = &s->canvas;
    const CqTheme *t = c->theme;
    CqRect clip = c->clip;
    c->clip = v->bounds;
    cq_priv_board(c, v->bounds);
    if (!s->drawing) {
        c->clip = clip;
        return;
    }
    assert(s->image && v->cache && s->drawing->count > 0);
    assert(v->zoom > 0 && v->zoom <= 64);
    (void)cq_priv_hit(s, v->bounds, CQ_ACTION_GRAB, 0, NULL);
    double width = v->zoom * s->image->width;
    double height = v->zoom * s->image->height;
    int x = (int)round(v->origin.x);
    int y = (int)round(v->origin.y);
    int w = cq_priv_clamp((int)round(v->origin.x + width) - x, 1, 2097152);
    int h = cq_priv_clamp((int)round(v->origin.y + height) - y, 1, 2097152);
    CqRect paper = cq_priv_rect(x, y, w, h);
    CqRect area = cq_priv_intersect(v->bounds, paper);
    int divider = (int)round(v->origin.x + v->split * width);
    if (v->stale && v->view != CQ_SOURCE_VIEW && v->view != CQ_LABEL_VIEW)
        cache(s);
    cq_priv_shadow(c, cq_priv_rect(x, y + 3, w, h), 1, 15, t->light ? 35 : 85);
    cq_priv_fill(c, cq_priv_inset(paper, -1), t->border);
    for (int j = area.y; j < area.y + area.h; ++j)
        raster_row(s, area, j, divider);
    if (s->modal != CQ_SAMPLE_MODAL)
        cq_priv_overlays(s, area);
    if (v->view == CQ_SPLIT_VIEW)
        divider_line(s, area, divider);
    if (v->tool == CQ_CROP_TOOL && v->crop.w)
        crop_overlay(s, area);
    cursor(s, area);
    c->clip = clip;
}
