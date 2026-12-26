#include "ui.h"

#include <assert.h>

static int summary(CqStudio *s, int x, int y, int w)
{
    const char *const types[] = {cq_priv_tr(s, CQ_MSG_TYPE_PHOTO),
                                 cq_priv_tr(s, CQ_MSG_TYPE_SMOOTH),
                                 cq_priv_tr(s, CQ_MSG_TYPE_SHARP)};
    const char *const qualities[] = {cq_priv_tr(s, CQ_MSG_QUALITY_HIGH_LABEL),
                                     cq_priv_tr(s, CQ_MSG_QUALITY_MEDIUM_LABEL),
                                     cq_priv_tr(s, CQ_MSG_QUALITY_LOW_LABEL)};
    if (!s->drawing)
        return y;
    const CqAnalysis *a = &s->drawing->analysis;
    CqCanvas *c = &s->canvas;
    const CqTheme *t = c->theme;
    CqRect r = cq_priv_rect(x - 6, y, w + 12, 56);
    int hover = cq_priv_item(s, r, CQ_ACTION_MODE, 1,
                             cq_priv_tr(s, CQ_MSG_TYPE_EDIT));
    if (hover)
        cq_priv_round(c, r, 7, t->surface);
    CqRect icon = cq_priv_rect(x, y + 8, 40, 40);
    cq_priv_round(c, icon, 9, t->select);
    cq_priv_icon(c, icon, a->category ? CQ_ICON_VECTOR : CQ_ICON_IMAGE,
                 t->link);
    cq_priv_label(c, cq_priv_rect(x + 54, y + 5, w - 76, 24), CQ_ALIGN_LEFT,
                  CQ_TEXT_LABEL, t->ink, types[a->category]);
    char text[96];
    int n = cq_priv_caption(text, sizeof(text),
                            cq_priv_tr(s, CQ_MSG_TYPE_SUMMARY),
                            qualities[a->quality], s->drawing->profile.code);
    if (n > 0)
        cq_priv_label(c, cq_priv_rect(x + 54, y + 30, w - 76, 21),
                      CQ_ALIGN_LEFT, CQ_TEXT_TINY, t->muted, text);
    cq_priv_icon(c, cq_priv_rect(x + w - 22, y + 16, 22, 24), CQ_ICON_NEXT,
                 t->muted);
    cq_priv_fill(c, cq_priv_rect(x, y + 67, w, 1), t->border);
    return y + 80;
}

static int guided(CqStudio *s, int x, int y, int w)
{
    const CqTab types[] = {
        {cq_priv_tr(s, CQ_MSG_TYPE_PHOTO_SHORT), 0, CQ_ICON_NONE},
        {cq_priv_tr(s, CQ_MSG_TYPE_SMOOTH_SHORT), 1, CQ_ICON_NONE},
        {cq_priv_tr(s, CQ_MSG_TYPE_SHARP_SHORT), 2, CQ_ICON_NONE},
        {cq_priv_tr(s, CQ_MSG_MODE_AUTO), 3, CQ_ICON_NONE}};
    const CqTab qualities[] = {
        {cq_priv_tr(s, CQ_MSG_QUALITY_HIGH), 0, CQ_ICON_NONE},
        {cq_priv_tr(s, CQ_MSG_QUALITY_MEDIUM_SHORT), 1, CQ_ICON_NONE},
        {cq_priv_tr(s, CQ_MSG_QUALITY_LOW), 2, CQ_ICON_NONE},
        {cq_priv_tr(s, CQ_MSG_MODE_AUTO), 3, CQ_ICON_NONE}};
    CqCanvas *c = &s->canvas;
    const CqTheme *t = c->theme;
    cq_priv_label(c, cq_priv_rect(x, y, w, 22), CQ_ALIGN_LEFT, CQ_TEXT_LABEL,
                  t->ink, cq_priv_tr(s, CQ_MSG_TYPE_TITLE));
    cq_priv_tabs(s, cq_priv_rect(x, y + 28, w, 37), CQ_ACTION_CHOICE,
                 s->opts.v[CQ_CATEGORY], types, 4);
    cq_priv_label(c, cq_priv_rect(x, y + 78, w, 22), CQ_ALIGN_LEFT,
                  CQ_TEXT_LABEL, t->ink, cq_priv_tr(s, CQ_MSG_QUALITY_TITLE));
    cq_priv_tabs(s, cq_priv_rect(x, y + 106, w, 37), CQ_ACTION_GROUP,
                 s->opts.v[CQ_QUALITY], qualities, 4);
    return y + 162;
}

static int setting(CqStudio *s, int x, int y, int w, CqKey key,
                   const char *name, int min, int max)
{
    const CqTheme *t = s->canvas.theme;
    char text[32];
    int value = s->opts.v[key];
    if (value < 0 && key == CQ_DETAIL)
        value = 5;
    if (value < 0 && (key == CQ_SMOOTH || key == CQ_CURVES))
        value = 6;
    if (value < 0 && key == CQ_NOISE && s->drawing)
        value = s->drawing->profile.noise;
    value = cq_priv_clamp(value, min, max);
    cq_priv_label(&s->canvas, cq_priv_rect(x, y, w - 43, 21), CQ_ALIGN_LEFT,
                  CQ_TEXT_BODY, t->text, name);
    int n = snprintf(text, sizeof(text), "%d", value);
    if (n > 0) {
        CqRect r = cq_priv_rect(x + w - 37, y, 37, 21);
        cq_priv_round(&s->canvas, r, 5, t->select);
        cq_priv_label(&s->canvas, r, CQ_ALIGN_CENTER, CQ_TEXT_CAPTION, t->link,
                      text);
    }
    cq_priv_slider(s, cq_priv_rect(x, y + 23, w, 23), CQ_ACTION_RANGE, (int)key,
                   value, min, max);
    return y + 54;
}

static int swatches(CqStudio *s, int x, int y, int w)
{
    CqDrawing *d = s->drawing;
    if (!d)
        return y;
    int fixed = s->opts.count && s->modified;
    int n = fixed ? s->opts.count : d->count;
    const uint32_t *colors = fixed ? s->opts.colors : d->colors;
    int columns = cq_priv_clamp(n + 1, 6, 8);
    int side = (w - (columns - 1) * 8) / columns;
    int limit = n > 16 ? 15 : n;
    int select = s->view.tool >= CQ_PICK_TOOL && !fixed;
    int index = 0;
    if (select && n > 16)
        index = cq_priv_clamp(s->view.selected / 15 * 15, 0, n - 15);
    for (int i = 0; i < limit; ++i) {
        int id = index + i;
        CqRect r = cq_priv_rect(x + (i % 8) * (w - side) / (columns - 1),
                                y + i / 8 * (side + 9), side, side);
        int hover = cq_priv_item(
            s, r, select ? CQ_ACTION_SELECT_COLOR : CQ_ACTION_COLOR, id,
            select ? cq_priv_tr(s, CQ_MSG_COLOR_SELECT) :
                     cq_priv_tr(s, CQ_MSG_COLOR_EDIT));
        cq_priv_swatch(&s->canvas, r, colors[id],
                       hover || (select && s->view.selected == id));
    }
    if (n > 16 || (n < 16 && n % 8)) {
        int k = n > 16 ? 15 : n;
        CqRect b = cq_priv_rect(x + (k % 8) * (w - side) / (columns - 1),
                                y + k / 8 * (side + 9), side, side);
        cq_priv_button(s, b, n > 16 ? CQ_ACTION_PALETTE : CQ_ACTION_NEW_COLOR,
                       0, n > 16 ? CQ_ICON_MORE : CQ_ICON_PLUS, NULL,
                       CQ_BUTTON_SECONDARY,
                       n > 16 ? cq_priv_tr(s, CQ_MSG_PALETTE_ALL) :
                                cq_priv_tr(s, CQ_MSG_PALETTE_ADD));
    }
    return y + side + 17 + (n > 8 ? side + 9 : 0);
}

static int palette_panel(CqStudio *s, int x, int y, int w)
{
    const CqTab modes[] = {
        {cq_priv_tr(s, CQ_MSG_MODE_AUTO), 0, CQ_ICON_NONE},
        {cq_priv_tr(s, CQ_MSG_PALETTE_LIMITED), 1, CQ_ICON_NONE},
        {cq_priv_tr(s, CQ_MSG_PALETTE_UNLIMITED), 2, CQ_ICON_NONE}};
    CqOptions *opts = &s->opts;
    int choice = opts->v[CQ_SUGGESTION];
    int colors = choice ? choice : opts->v[CQ_COLORS];
    int current = opts->count ? 1 : (colors == CQ_FLEXIBLE ? 2 : colors > 0);
    int n = opts->count ? opts->count : (s->drawing ? s->drawing->count : 0);
    CqCanvas *c = &s->canvas;
    const CqTheme *t = c->theme;
    cq_priv_label(c, cq_priv_rect(x, y, 65, 26), CQ_ALIGN_LEFT,
                  CQ_TEXT_EMPHASIS, t->ink,
                  cq_priv_tr(s, CQ_MSG_PALETTE_LABEL));
    char text[48];
    CqMessage count_text = choice ? CQ_MSG_PALETTE_TRIAL : CQ_MSG_PALETTE_COUNT;
    int size = cq_priv_caption(text, sizeof(text), cq_priv_tr(s, count_text),
                               n);
    if (size > 0) {
        int left = cq_priv_width(c->fonts, CQ_TEXT_EMPHASIS,
                                 cq_priv_tr(s, CQ_MSG_PALETTE_LABEL)) +
                   12;
        CqRect label = cq_priv_rect(x + left, y + 1, w - left - 80, 25);
        cq_priv_label(c, label, CQ_ALIGN_LEFT, CQ_TEXT_TINY, t->muted, text);
    }
    cq_priv_button(s, cq_priv_rect(x + w - 75, y - 2, 82, 30),
                   CQ_ACTION_PALETTE, 0, CQ_ICON_EDIT,
                   cq_priv_tr(s, CQ_MSG_ACTION_EDIT), CQ_BUTTON_LINK,
                   cq_priv_tr(s, CQ_MSG_PALETTE_EDIT));
    cq_priv_tabs(s, cq_priv_rect(x, y + 36, w, 36), CQ_ACTION_COLOR_COUNT,
                 current, modes, 3);
    y += 84;
    if (current == 1) {
        int count = opts->count ? opts->count : colors;
        int max = count > 32 ? 256 : 32;
        cq_priv_slider(s, cq_priv_rect(x, y, w - 65, 26), CQ_ACTION_RANGE,
                       CQ_COLORS, cq_priv_clamp(count, 1, max), 1, max);
        int k = snprintf(text, sizeof(text), "%d", count);
        if (k > 0)
            cq_priv_entry(s, cq_priv_rect(x + w - 52, y - 2, 52, 30),
                          CQ_ACTION_CUSTOM_COUNT, text);
        y += 39;
    }
    y = swatches(s, x, y, w);
    if (s->drawing) {
        cq_priv_button(s, cq_priv_rect(x, y - 4, w, 35), CQ_ACTION_SUGGEST, 0,
                       CQ_ICON_PALETTE, cq_priv_tr(s, CQ_MSG_PALETTE_COMPARE),
                       CQ_BUTTON_SECONDARY,
                       cq_priv_tr(s, CQ_MSG_PALETTE_COMPARE_HINT));
        y += 36;
    }
    return y;
}

static int toggle(CqStudio *s, int x, int y, int w, CqKey key, const char *name)
{
    int current = s->opts.v[key];
    if (current < 0 && s->drawing && s->mode != 2) {
        CqProfile *p = &s->drawing->profile;
        if (key == CQ_CORNERS)
            current = p->phase[1].corners;
        else if (key == CQ_CONTOUR_AA)
            current = p->contour_aa;
    }
    cq_priv_toggle(s, cq_priv_rect(x, y, w, 30), CQ_ACTION_SETTING, (int)key,
                   current != 0, name);
    return y + 30;
}

static int advanced_panel(CqStudio *s, int x, int y, int w)
{
    const CqTab parts[] = {{cq_priv_tr(s, CQ_MSG_TAB_REGIONS), 0, CQ_ICON_NONE},
                           {cq_priv_tr(s, CQ_MSG_TAB_EDGES), 1, CQ_ICON_NONE},
                           {cq_priv_tr(s, CQ_MSG_TAB_PATHS), 2, CQ_ICON_NONE}};
    cq_priv_tabs(s, cq_priv_rect(x, y, w, 37), CQ_ACTION_PAGE, s->detail, parts,
                 3);
    y += 51;
    if (s->detail == 0) {
        y = setting(s, x, y, w, CQ_DETAIL, cq_priv_tr(s, CQ_MSG_SETTING_DETAIL),
                    1, 12);
        y = setting(s, x, y, w, CQ_MIN_AREA,
                    cq_priv_tr(s, CQ_MSG_SETTING_MINIMUM), 0, 100);
        y = setting(s, x, y, w, CQ_NOISE, cq_priv_tr(s, CQ_MSG_STAGE_DENOISE),
                    0, 3);
        y = toggle(s, x, y, w, CQ_CLUSTER,
                   cq_priv_tr(s, CQ_MSG_SETTING_CLUSTER));
    } else if (s->detail == 1) {
        y = setting(s, x, y, w, CQ_SENSITIVITY,
                    cq_priv_tr(s, CQ_MSG_SETTING_SENSITIVITY), 0, 2);
        y = setting(s, x, y, w, CQ_REJECTION,
                    cq_priv_tr(s, CQ_MSG_SETTING_REJECTION), 0, 2);
        y = toggle(s, x, y, w, CQ_PALETTE_AA,
                   cq_priv_tr(s, CQ_MSG_SETTING_BLENDS));
        y = toggle(s, x, y, w, CQ_CONTOUR_AA,
                   cq_priv_tr(s, CQ_MSG_SETTING_SUBPIXEL));
    } else {
        y = toggle(s, x, y, w, CQ_GRID, cq_priv_tr(s, CQ_MSG_SETTING_GRID));
        if (s->opts.v[CQ_GRID])
            return y + 8;
        y = setting(s, x, y, w, CQ_SMOOTH, cq_priv_tr(s, CQ_MSG_SETTING_SMOOTH),
                    1, 12);
        y = setting(s, x, y, w, CQ_CURVES, cq_priv_tr(s, CQ_MSG_SETTING_CURVES),
                    1, 12);
        y = toggle(s, x, y, w, CQ_CORNERS,
                   cq_priv_tr(s, CQ_MSG_SETTING_CORNERS));
        y = toggle(s, x, y, w, CQ_LINES, cq_priv_tr(s, CQ_MSG_SETTING_LINES));
        if (!s->opts.v[CQ_LINES])
            y = toggle(s, x, y, w, CQ_KEEP_ISLANDS,
                       cq_priv_tr(s, CQ_MSG_SETTING_ISLANDS));
    }
    return y + 8;
}

static int background(CqStudio *s, int x, int y, int w)
{
    const CqTheme *t = s->canvas.theme;
    const CqTab tabs[] = {
        {cq_priv_tr(s, CQ_MSG_MODE_AUTO), 3, CQ_ICON_NONE},
        {cq_priv_tr(s, CQ_MSG_BACKGROUND_ALPHA), 0, CQ_ICON_NONE},
        {cq_priv_tr(s, CQ_MSG_BACKGROUND_WHITE), 1, CQ_ICON_NONE},
        {cq_priv_tr(s, CQ_MSG_BACKGROUND_COLOR), 2, CQ_ICON_NONE}};
    uint32_t bg = s->opts.background;
    int which = bg ? (bg == 0xffffffffu ? 1 : 2) : 0;
    const char *label = NULL;
    if (bg == CQ_BACKGROUND_AUTO) {
        which = 3;
        bg = 0;
        if (s->drawing && !s->modified) {
            bg = s->drawing->background;
            label = bg ? cq_priv_tr(s, CQ_MSG_BACKGROUND_WHITE) :
                         cq_priv_tr(s, CQ_MSG_BACKGROUND_TRANSPARENT);
        }
    }
    CqRect row = cq_priv_rect(x, y, w - 38, 26);
    cq_priv_label(&s->canvas, row, CQ_ALIGN_LEFT, CQ_TEXT_EMPHASIS, t->ink,
                  cq_priv_tr(s, CQ_MSG_BACKGROUND_TITLE));
    if (label)
        cq_priv_label(&s->canvas, row, CQ_ALIGN_RIGHT, CQ_TEXT_TINY, t->muted,
                      label);
    CqRect r = cq_priv_rect(x + w - 23, y + 2, 21, 21);
    cq_priv_swatch(&s->canvas, r, bg, 0);
    (void)cq_priv_item(s, r, CQ_ACTION_BACKGROUND, 2,
                       cq_priv_tr(s, CQ_MSG_BACKGROUND_CHOOSE));
    cq_priv_tabs(s, cq_priv_rect(x, y + 33, w, 37), CQ_ACTION_BACKGROUND, which,
                 tabs, 4);
    return y + 74;
}

static int visibility(CqStudio *s, int x, int y, int w)
{
    const CqTheme *t = s->canvas.theme;
    int count = s->drawing ? s->drawing->paths.pick.hidden : 0;
    if (!count && s->view.tool != CQ_MASK_TOOL)
        return y;
    char text[64];
    int n = cq_priv_caption(text, sizeof(text),
                            count == 1 ? cq_priv_tr(s, CQ_MSG_MASK_ONE) :
                                         cq_priv_tr(s, CQ_MSG_MASK_MANY),
                            count);
    if (n > 0)
        cq_priv_label(&s->canvas, cq_priv_rect(x, y, w - 119, 32),
                      CQ_ALIGN_LEFT, CQ_TEXT_LABEL, t->ink, text);
    cq_priv_button(s, cq_priv_rect(x + w - 114, y, 114, 32),
                   CQ_ACTION_REVEAL_ALL, 0, CQ_ICON_NONE,
                   cq_priv_tr(s, CQ_MSG_MASK_SHOW),
                   count ? CQ_BUTTON_SECONDARY : CQ_BUTTON_DISABLED,
                   cq_priv_tr(s, CQ_MSG_MASK_SHOW_HINT));
    return y + 46;
}

static int contents(CqStudio *s, int x, int y, int w)
{
    CqCanvas *c = &s->canvas;
    const CqTheme *t = c->theme;
    y = visibility(s, x, y, w);
    if (s->view.tool == CQ_BRUSH_TOOL || s->view.tool == CQ_ERASER_TOOL) {
        cq_priv_label(c, cq_priv_rect(x, y, w, 22), CQ_ALIGN_LEFT,
                      CQ_TEXT_LABEL, t->ink,
                      s->view.tool == CQ_BRUSH_TOOL ?
                          cq_priv_tr(s, CQ_MSG_BRUSH_RADIUS) :
                          cq_priv_tr(s, CQ_MSG_BRUSH_ERASER));
        cq_priv_slider(s, cq_priv_rect(x, y + 23, w - 38, 24),
                       CQ_ACTION_BRUSH_SIZE, 0, s->view.radius, 1, 64);
        char value[24];
        int n = snprintf(value, sizeof(value), "%d px", s->view.radius);
        if (n > 0)
            cq_priv_label(c, cq_priv_rect(x + w - 40, y + 23, 40, 24),
                          CQ_ALIGN_RIGHT, CQ_TEXT_TINY, t->muted, value);
        y += 58;
    }
    if (s->mode == 0)
        y = summary(s, x, y, w);
    if (s->mode == 1)
        y = guided(s, x, y, w);
    y = palette_panel(s, x, y, w);
    cq_priv_fill(c, cq_priv_rect(x, y + 11, w, 1), t->border);
    y += 25;
    if (s->mode == 2) {
        y = advanced_panel(s, x, y, w);
    } else {
        cq_priv_label(c, cq_priv_rect(x, y, w, 26), CQ_ALIGN_LEFT,
                      CQ_TEXT_EMPHASIS, t->ink,
                      cq_priv_tr(s, CQ_MSG_SETTING_EDGES));
        y = toggle(s, x, y + 32, w, CQ_GRID,
                   cq_priv_tr(s, CQ_MSG_SETTING_GRID));
        if (!s->opts.v[CQ_GRID]) {
            y = toggle(s, x, y, w, CQ_CORNERS,
                       cq_priv_tr(s, CQ_MSG_SETTING_CORNERS));
            y = toggle(s, x, y, w, CQ_CONTOUR_AA,
                       cq_priv_tr(s, CQ_MSG_SETTING_PRECISION));
            y = toggle(s, x, y, w, CQ_KEEP_ISLANDS,
                       cq_priv_tr(s, CQ_MSG_SETTING_ISLANDS));
        }
        y += 8;
    }
    cq_priv_fill(c, cq_priv_rect(x, y, w, 1), t->border);
    return background(s, x, y + 12, w);
}

static void scroll_panel(CqStudio *s, CqRect r)
{
    const CqTheme *t = s->canvas.theme;
    int h = r.h * r.h / (s->pane_max + r.h);
    int y = r.y + s->pane_scroll * (r.h - h) / s->pane_max;
    CqCanvas *c = &s->canvas;
    CqRect thumb = cq_priv_rect(r.x + r.w - 14, y, 13, h);
    int hover = cq_priv_hit(s, thumb, CQ_ACTION_SCROLL, 0,
                            cq_priv_tr(s, CQ_MSG_SETTING_SCROLL));
    CqRect bar = cq_priv_rect(thumb.x + 4, y, 5, h);
    cq_priv_round(c, bar, 3, hover ? t->accent : t->stroke);
}

void cq_priv_panel(CqStudio *s)
{
    const CqTab modes[] = {{cq_priv_tr(s, CQ_MSG_MODE_AUTO), 0, CQ_ICON_NONE},
                           {cq_priv_tr(s, CQ_MSG_MODE_GUIDED), 1, CQ_ICON_NONE},
                           {cq_priv_tr(s, CQ_MSG_MODE_ADVANCED), 2,
                            CQ_ICON_NONE}};
    CqCanvas *c = &s->canvas;
    const CqTheme *t = c->theme;
    CqRect r = s->pane;
    int x = r.x + 22;
    int y = r.y + 10;
    int w = r.w - 44;
    cq_priv_fill(c, r, t->face);
    cq_priv_fill(c, cq_priv_rect(r.x, r.y, 1, r.h), t->border);
    cq_priv_label(c, cq_priv_rect(x, y, w - 78, 35), CQ_ALIGN_LEFT,
                  CQ_TEXT_TITLE, t->ink, cq_priv_tr(s, CQ_MSG_TRACE_TITLE));
    cq_priv_button(s, cq_priv_rect(x + w - 68, y, 32, 34), CQ_ACTION_RESET, 0,
                   CQ_ICON_RESET, NULL, CQ_BUTTON_PLAIN,
                   cq_priv_tr(s, CQ_MSG_TRACE_RESET));
    cq_priv_button(s, cq_priv_rect(x + w - 30, y, 32, 34), CQ_ACTION_FREEZE, 0,
                   CQ_ICON_MORE, NULL, CQ_BUTTON_PLAIN,
                   cq_priv_tr(s, CQ_MSG_TRACE_PRESETS));
    cq_priv_tabs(s, cq_priv_rect(x, y + 43, w, 37), CQ_ACTION_MODE, s->mode,
                 modes, 3);
    int bottom = r.y + r.h - CQ_PANE_BOTTOM;
    CqRect list = cq_priv_rect(r.x + 2, r.y + CQ_PANE_TOP, r.w - 2,
                               r.h - CQ_PANE_TOP - CQ_PANE_BOTTOM);
    assert(list.h > 0);
    CqRect clip = c->clip;
    c->clip = cq_priv_intersect(clip, list);
    int first = list.y + 7 - s->pane_scroll;
    int end = contents(s, x, first, w);
    s->pane_max = cq_priv_clamp(end - first + 12 - list.h, 0, 2048);
    if (s->pane_scroll > s->pane_max) {
        s->pane_scroll = s->pane_max;
        s->dirty = 1;
    }
    if (s->pane_max)
        scroll_panel(s, list);
    c->clip = clip;
    cq_priv_fill(c, cq_priv_rect(r.x, bottom, r.w, 1), t->border);
    CqRect button = cq_priv_rect(x, bottom + 15, w, 44);
    const char *title = cq_priv_tr(s, s->modified ? CQ_MSG_TRACE_ACTION :
                                                    CQ_MSG_TRACE_RECALCULATE);
    CqButtonStyle style = s->modified ? CQ_BUTTON_PRIMARY : CQ_BUTTON_SECONDARY;
    cq_priv_button(s, button, CQ_ACTION_RUN, 0, CQ_ICON_MAGIC, title,
                   s->drawing ? style : CQ_BUTTON_DISABLED,
                   cq_priv_tr(s, CQ_MSG_TRACE_HINT));
}
