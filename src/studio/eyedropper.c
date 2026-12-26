#include "ui.h"

#include <assert.h>

static void focus(CqCanvas *canvas, CqRect r)
{
    for (int i = 0; i < 2; ++i) {
        r = cq_priv_inset(r, -1);
        uint32_t color = i ? CQ_NAVY : CQ_WHITE;
        cq_priv_fill(canvas, cq_priv_rect(r.x, r.y, r.w, 1), color);
        cq_priv_fill(canvas, cq_priv_rect(r.x, r.y + r.h - 1, r.w, 1), color);
        cq_priv_fill(canvas, cq_priv_rect(r.x, r.y, 1, r.h), color);
        cq_priv_fill(canvas, cq_priv_rect(r.x + r.w - 1, r.y, 1, r.h), color);
    }
}

static void lens(CqStudio *s, int index, int x, int y, int step)
{
    const CqImage *src = s->image;
    CqCanvas *c = &s->canvas;
    const CqTheme *t = c->theme;
    int side = 11 * step;
    CqRect box = cq_priv_rect(x - 6, y - 6, side + 12, side + 12);
    cq_priv_box(c, box, 3, t->border, t->face);
    for (int j = 0; j < 11; ++j) {
        int row = index / src->width + j - 5;
        for (int i = 0; i < 11; ++i) {
            int col = index % src->width + i - 5;
            uint32_t bg = (i + j) % 2 ? CQ_CHECKER : 0xf2f5f6;
            int inside = col >= 0 && col < src->width && row >= 0 &&
                         row < src->height;
            uint32_t p = inside ? src->pixels[row * src->width + col] : 0;
            uint32_t rgb = cq_priv_blend(bg, p, p >> 24);
            cq_priv_fill(
                c, cq_priv_rect(x + i * step, y + j * step, step, step), rgb);
        }
    }
    focus(c, cq_priv_rect(x + step * 5, y + step * 5, step, step));
}

static void readout(CqStudio *s, int index)
{
    const CqTheme *t = s->canvas.theme;
    const CqImage *src = s->image;
    CqRect r = s->pane;
    int step = cq_priv_clamp((r.h - 235) / 11, 12, 21);
    int left = r.x + (r.w - step * 11) / 2;
    int top = r.y + 79;
    int valid = index >= 0;
    int pixel = valid ? index : src->width / 2 + src->height / 2 * src->width;
    lens(s, pixel, left, top, step);
    char text[64];
    int n = snprintf(text, sizeof(text), "x %d     y %d", pixel % src->width,
                     pixel / src->width);
    int y = top + step * 11 + 12;
    if (n > 0)
        cq_priv_label(&s->canvas, cq_priv_rect(r.x, y, r.w, 26),
                      CQ_ALIGN_CENTER, CQ_TEXT_BODY, t->muted,
                      valid ? text : cq_priv_tr(s, CQ_MSG_SAMPLE_POINT));
    if (!valid)
        return;
    uint32_t color = src->pixels[pixel];
    n = snprintf(text, sizeof(text), "#%06X%02X", (unsigned)color & 0xffffffu,
                 (unsigned)color >> 24);
    cq_priv_swatch(&s->canvas, cq_priv_rect(r.x + r.w / 2 - 83, y + 36, 38, 38),
                   color, 0);
    if (n > 0)
        cq_priv_label(&s->canvas,
                      cq_priv_rect(r.x + r.w / 2 - 30, y + 36, 128, 38),
                      CQ_ALIGN_LEFT, CQ_TEXT_EMPHASIS, t->ink, text);
    CqRect clip = s->canvas.clip;
    s->canvas.clip = s->view.bounds;
    focus(&s->canvas, cq_priv_rect(s->mouse.x - 4, s->mouse.y - 4, 9, 9));
    s->canvas.clip = clip;
}

/* Temporarily hide edits and curves. Sample the source bytes independently of
   zoom and the checkerboard. */
void cq_priv_sample_view(CqStudio *s)
{
    assert(s->drawing && s->image);
    assert(s->modal == CQ_SAMPLE_MODAL);
    CqCanvas *c = &s->canvas;
    const CqTheme *t = c->theme;
    CqRect r = s->pane;
    int w = c->image->width;
    int h = c->image->height;
    CqView view = s->view.view;
    CqTool tool = s->view.tool;
    s->view.view = CQ_SOURCE_VIEW;
    s->view.tool = CQ_PAN_TOOL;
    cq_priv_workspace(s);
    s->view.view = view;
    s->view.tool = tool;
    s->hit_count = 0;
    s->hover = -1;
    cq_priv_fill(c, cq_priv_rect(0, 0, w, CQ_TOP_BAR), t->face);
    cq_priv_fill(c, cq_priv_rect(0, CQ_TOP_BAR, CQ_TOOL_BAR, r.h), t->board);
    cq_priv_fill(c, cq_priv_rect(0, h - CQ_FOOT_BAR, w, CQ_FOOT_BAR), t->face);
    cq_priv_icon(c, cq_priv_rect(20, 12, 32, 42), CQ_ICON_PICK, t->link);
    cq_priv_label(c, cq_priv_rect(64, 0, w - 235, CQ_TOP_BAR), CQ_ALIGN_LEFT,
                  CQ_TEXT_TITLE, t->ink, cq_priv_tr(s, CQ_MSG_SAMPLE_TITLE));
    cq_priv_button(s, cq_priv_rect(w - 148, 14, 128, 38), CQ_ACTION_CLOSE, 0,
                   CQ_ICON_CLOSE, cq_priv_tr(s, CQ_MSG_ACTION_CANCEL),
                   CQ_BUTTON_NEUTRAL, NULL);
    cq_priv_label(c, cq_priv_rect(20, h - CQ_FOOT_BAR, w - 40, CQ_FOOT_BAR),
                  CQ_ALIGN_LEFT, CQ_TEXT_TINY, t->muted,
                  cq_priv_tr(s, CQ_MSG_SAMPLE_HINT));
    cq_priv_fill(c, r, t->face);
    cq_priv_label(c, cq_priv_rect(r.x, r.y + 16, r.w, 38), CQ_ALIGN_CENTER,
                  CQ_TEXT_LABEL, t->ink, cq_priv_tr(s, CQ_MSG_SAMPLE_CHOOSE));
    int over = cq_priv_hit(s, s->view.bounds, CQ_ACTION_SAMPLE_AT, 0, NULL);
    int pixel = over ? cq_priv_position(s, s->mouse.x, s->mouse.y) : -1;
    readout(s, pixel);
    cq_priv_button(s, cq_priv_rect(r.x + 23, r.y + r.h - 56, r.w - 46, 38),
                   CQ_ACTION_FIT, 0, CQ_ICON_FIT,
                   cq_priv_tr(s, CQ_MSG_VIEW_FIT), CQ_BUTTON_SECONDARY, NULL);
}
