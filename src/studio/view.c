#include "studio.h"

#include <assert.h>
#include <math.h>
#include <stdlib.h>

static void restrict_origin(CqStudio *s)
{
    CqViewport *v = &s->view;
    CqRect r = v->bounds;
    double w = v->zoom * s->image->width;
    double h = v->zoom * s->image->height;
    double mx = fmin(40, w);
    double my = fmin(40, h);
    v->origin.x = fmin(r.x + r.w - mx, fmax(r.x - w + mx, v->origin.x));
    v->origin.y = fmin(r.y + r.h - my, fmax(r.y - h + my, v->origin.y));
    v->stale = 1;
    s->dirty = 1;
}

void cq_priv_fit_view(CqStudio *s)
{
    CqViewport *v = &s->view;
    v->fit = 1;
    CqRect r = v->bounds;
    if (!s->image || !r.w || !r.h)
        return;
    double x = (double)(r.w - 64) / s->image->width;
    double y = (double)(r.h - 166) / s->image->height;
    v->zoom = fmin(64, fmin(x, y));
    assert(v->zoom > 0 && v->zoom <= 64);
    assert(r.w > 64 && r.h > 166);
    double w = v->zoom * s->image->width;
    double h = v->zoom * s->image->height;
    v->origin.x = round(r.x + 0.5 * (r.w - w));
    v->origin.y = round(r.y + 0.5 * (r.h + 4 - h));
    restrict_origin(s);
}

void cq_priv_zoom(CqStudio *s, int x, int y, double zoom)
{
    if (!s->image)
        return;
    CqViewport *v = &s->view;
    double next = fmax(1.0 / 256, fmin(64, zoom));
    v->fit = 0;
    v->origin.x = x + (v->origin.x - x) * next / v->zoom;
    v->origin.y = y + (v->origin.y - y) * next / v->zoom;
    v->zoom = next;
    restrict_origin(s);
}

int cq_priv_position(const CqStudio *s, int x, int y)
{
    if (!s->image)
        return -1;
    const CqViewport *v = &s->view;
    double u = (x + 0.5 - v->origin.x) / v->zoom;
    double t = (y + 0.5 - v->origin.y) / v->zoom;
    if (!(u >= 0 && u < s->image->width && t >= 0 && t < s->image->height))
        return -1;
    return (int)t * s->image->width + (int)u;
}

void cq_priv_tool(CqStudio *s, CqTool tool)
{
    CqViewport *v = &s->view;
    if (tool == CQ_CROP_TOOL)
        v->view = CQ_SOURCE_VIEW;
    if (tool >= CQ_BRUSH_TOOL)
        v->view = tool == CQ_MASK_TOOL ? CQ_VECTOR_VIEW : CQ_LABEL_VIEW;
    v->crop = (CqRect){0};
    v->tool = tool;
    s->dirty = 1;
    s->notice[0] = '\0';
}

static void pick(CqStudio *s, int i)
{
    int id = s->drawing->labels[i];
    s->view.selected = id;
    char text[96];
    uint32_t color = s->drawing->colors[id];
    int n = cq_priv_caption(text, sizeof(text),
                            cq_priv_tr(s, CQ_MSG_NOTICE_SELECTED),
                            (unsigned)color & 0xffffffu,
                            ((color >> 24) * 100 + 127) / 255);
    if (n > 0)
        cq_priv_notice(s, text);
    s->dirty = 1;
}

static CqPoint brush_point(const CqViewport *v, int x, int y)
{
    return (CqPoint){(x + 0.5 - v->origin.x) / v->zoom,
                     (y + 0.5 - v->origin.y) / v->zoom};
}

static void paint(CqStudio *s, int i, int x, int y)
{
    CqViewport *v = &s->view;
    int selected = v->tool == CQ_HEAL_TOOL ? s->drawing->labels[i] :
                                             v->selected;
    uint32_t color = v->tool == CQ_ERASER_TOOL || v->tool == CQ_CLEAR_TOOL ?
                         0 :
                         s->drawing->colors[selected];
    int code = cq_priv_begin_paint(s, color);
    if (code < 0) {
        cq_priv_error(s, code);
        return;
    }
    if (v->tool == CQ_FILL_TOOL || v->tool == CQ_CLEAR_TOOL ||
        v->tool == CQ_HEAL_TOOL) {
        if (v->tool == CQ_HEAL_TOOL)
            cq_priv_heal(s, i);
        else
            cq_priv_bucket(s, i);
        cq_priv_error(s, cq_priv_finish_paint(s, 1));
        return;
    }
    s->mouse.drag = CQ_DRAG_BRUSH;
    v->stroke = brush_point(v, x, y);
    cq_priv_stamp(s, v->stroke.x, v->stroke.y, v->stroke.x, v->stroke.y);
}

void cq_priv_view_press(CqStudio *s, int x, int y)
{
    if (!s->drawing)
        return;
    CqViewport *v = &s->view;
    CqPointer *mouse = &s->mouse;
    int i = cq_priv_position(s, x, y);
    if (mouse->button == 2) {
        mouse->drag = CQ_DRAG_PAN;
    } else if (mouse->button == 3 && i >= 0) {
        pick(s, i);
    } else if (v->tool == CQ_LENS_TOOL) {
        cq_priv_zoom(s, x, y, v->zoom * (mouse->alt ? 0.5 : 2));
    } else if (v->tool == CQ_PAN_TOOL || i < 0) {
        mouse->drag = CQ_DRAG_PAN;
    } else if (v->tool == CQ_MASK_TOOL) {
        int status = cq_priv_toggle_shape(s, brush_point(v, x, y));
        if (status == CQ_GEOMETRY)
            cq_priv_notice(s, cq_priv_tr(s, CQ_MSG_NOTICE_NO_SHAPE));
        else
            cq_priv_error(s, status);
    } else if (v->tool == CQ_PICK_TOOL) {
        pick(s, i);
    } else if (v->tool == CQ_CROP_TOOL) {
        v->anchor_x = i % s->image->width;
        v->anchor_y = i / s->image->width;
        v->crop = cq_priv_rect(v->anchor_x, v->anchor_y, 1, 1);
        mouse->drag = CQ_DRAG_CROP;
    } else {
        paint(s, i, x, y);
    }
    s->dirty = 1;
}

void cq_priv_view_drag(CqStudio *s, int x, int y)
{
    CqViewport *v = &s->view;
    CqPointer *mouse = &s->mouse;
    if (!s->image)
        return;
    if (mouse->drag == CQ_DRAG_PAN) {
        v->origin.x += (double)x - mouse->last_x;
        v->origin.y += (double)y - mouse->last_y;
        v->fit = 0;
        restrict_origin(s);
    } else if (mouse->drag == CQ_DRAG_SPLIT) {
        double fraction = (x - v->origin.x) / (s->image->width * v->zoom);
        v->split = fmin(0.99, fmax(0.01, fraction));
    } else if (mouse->drag == CQ_DRAG_BRUSH) {
        CqPoint p = brush_point(v, x, y);
        cq_priv_stamp(s, v->stroke.x, v->stroke.y, p.x, p.y);
        v->stroke = p;
    } else if (mouse->drag == CQ_DRAG_CROP) {
        /* At low zoom a captured pointer can project far past INT_MAX. */
        CqPoint p = brush_point(v, x, y);
        int u = (int)fmin(s->image->width - 1, fmax(0, p.x));
        int t = (int)fmin(s->image->height - 1, fmax(0, p.y));
        v->crop.x = u < v->anchor_x ? u : v->anchor_x;
        v->crop.y = t < v->anchor_y ? t : v->anchor_y;
        v->crop.w = abs(u - v->anchor_x) + 1;
        v->crop.h = abs(t - v->anchor_y) + 1;
    }
    s->dirty = 1;
}

void cq_priv_view_release(CqStudio *s)
{
    if (s->mouse.drag == CQ_DRAG_BRUSH)
        cq_priv_error(s, cq_priv_finish_paint(s, 1));
    if (s->mouse.drag == CQ_DRAG_PAN && s->image) {
        s->view.stale = 1;
        s->dirty = 1;
    }
}

int cq_priv_transform(CqStudio *s, CqAction action)
{
    if (!s->image || s->work)
        return CQ_INVALID;
    CqImage *src = action == CQ_ACTION_RESTORE ? s->original : s->image;
    if (!src)
        return CQ_INVALID;
    CqImage *dst;
    int code;
    if (action == CQ_ACTION_APPLY_SIZE) {
        dst = cq_priv_resize_alloc(src, s->target_w, s->target_h, &code);
    } else {
        CqRect r = cq_priv_rect(0, 0, src->width, src->height);
        if (action == CQ_ACTION_APPLY_CROP)
            r = s->view.crop;
        int turns = action == CQ_ACTION_ROTATE ? s->rotation : 0;
        dst = cq_priv_crop_alloc(src, r.x, r.y, r.w, r.h, turns, &code);
    }
    if (!dst)
        return code;
    code = cq_priv_accept_image(s, dst, s->name, 0);
    if (code == CQ_OK)
        s->restore = action == CQ_ACTION_RESTORE ? 2 : 1;
    return code;
}
