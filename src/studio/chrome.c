#include "ui.h"

static void document(CqStudio *s, CqRect r)
{
    if (r.w < 48 || (!s->image && !s->candidate))
        return;
    CqCanvas *c = &s->canvas;
    const CqTheme *t = c->theme;
    int loading = s->candidate && !s->restore;
    const char *path = loading ? s->waiting : s->name;
    int pasted = loading ? s->pasting : s->pasted;
    const char *name = path[0] ? cq_priv_basename(path) :
                                 (pasted ? "Clipboard.png" : "Tiger.png");
    int icon = r.w >= 132;
    int pad = icon ? 52 : 8;
    int w = cq_priv_clamp(cq_priv_width(c->fonts, CQ_TEXT_LABEL, name) + pad,
                          48, r.w);
    int middle = (c->image->width - w) / 2;
    r.x = cq_priv_clamp(middle, r.x, r.x + r.w - w);
    r.w = w;
    int hover = cq_priv_item(s, r, CQ_ACTION_IMAGE_SIZE, 0,
                             cq_priv_tr(s, CQ_MSG_IMAGE_RESIZE_HINT));
    if (hover)
        cq_priv_round(c, r, 7, t->surface);
    if (icon)
        cq_priv_icon(c, cq_priv_rect(r.x + 10, r.y, 20, r.h), CQ_ICON_IMAGE,
                     t->muted);
    CqRect label = icon ? cq_priv_rect(r.x + 38, r.y, w - 46, r.h) : r;
    cq_priv_label(c, label, icon ? CQ_ALIGN_LEFT : CQ_ALIGN_CENTER,
                  CQ_TEXT_LABEL, t->text, name);
}

int cq_priv_appearance(CqStudio *s, int right)
{
    const CqTheme *t = s->canvas.theme;
    CqRect r = cq_priv_rect(right - 78, 13, 78, 38);
    cq_priv_round(&s->canvas, r, 9, t->field);
    cq_priv_button(s, cq_priv_rect(r.x + 3, 16, 36, 32), CQ_ACTION_APPEARANCE,
                   0, CQ_ICON_MOON, NULL,
                   t->light ? CQ_BUTTON_PLAIN : CQ_BUTTON_TAB_ACTIVE,
                   cq_priv_tr(s, CQ_MSG_THEME_DARK_HINT));
    cq_priv_button(s, cq_priv_rect(r.x + 39, 16, 36, 32), CQ_ACTION_APPEARANCE,
                   1, CQ_ICON_SUN, NULL,
                   t->light ? CQ_BUTTON_TAB_ACTIVE : CQ_BUTTON_PLAIN,
                   cq_priv_tr(s, CQ_MSG_THEME_LIGHT_HINT));
    const char *code = cq_priv_tr(s, CQ_MSG_LANGUAGE_CODE);
    char label[CQ_LANGUAGE_CODE_BYTES + 1] = {0};
    int n = 0;
    for (; n < CQ_LANGUAGE_CODE_BYTES && code[n]; ++n) {
        char ch = code[n] == '_' ? '-' : code[n];
        label[n] = ch >= 'a' && ch <= 'z' ? (char)(ch - 'a' + 'A') : ch;
    }
    int width = n > 3 ? 110 : 78;
    int compact = r.x - width < 488;
    if (compact)
        width = 36;
    CqRect button = cq_priv_rect(r.x - width - 8, 13, width, 38);
    cq_priv_button(s, button, CQ_ACTION_LANGUAGE_MENU, 0, CQ_ICON_GLOBE,
                   compact ? NULL : label, CQ_BUTTON_PLAIN,
                   cq_priv_tr(s, CQ_MSG_LANGUAGE_TITLE));
    return button.x;
}

static void file_controls(CqStudio *s)
{
    CqCanvas *c = &s->canvas;
    const CqTheme *t = c->theme;
    cq_priv_logo(c, cq_priv_rect(15, 16, 32, 32));
    cq_priv_label(c, cq_priv_rect(57, 0, 92, CQ_TOP_BAR), CQ_ALIGN_LEFT,
                  CQ_TEXT_BRAND, t->ink, "Calque");
    (void)cq_priv_item(s, cq_priv_rect(9, 10, 133, 44), CQ_ACTION_MENU, 0,
                       cq_priv_tr(s, CQ_MSG_FILE_TOOLS));
    cq_priv_fill(c, cq_priv_rect(151, 18, 1, 28), t->border);
    cq_priv_round(c, cq_priv_rect(169, 13, 137, 38), 7, t->surface);
    cq_priv_button(s, cq_priv_rect(169, 13, 101, 38), CQ_ACTION_OPEN, 0,
                   CQ_ICON_OPEN, cq_priv_tr(s, CQ_MSG_FILE_OPEN),
                   CQ_BUTTON_NEUTRAL, cq_priv_tr(s, CQ_MSG_FILE_OPEN_HINT));
    cq_priv_fill(c, cq_priv_rect(270, 22, 1, 20), t->stroke);
    cq_priv_button(s, cq_priv_rect(271, 13, 35, 38), CQ_ACTION_MENU, 0,
                   CQ_ICON_DOWN, NULL, CQ_BUTTON_PLAIN,
                   cq_priv_tr(s, CQ_MSG_FILE_MENU_HINT));
    CqHistory *h = &s->history;
    cq_priv_button(s, cq_priv_rect(322, 14, 36, 36), CQ_ACTION_UNDO, 0,
                   CQ_ICON_UNDO, NULL,
                   h->position ? CQ_BUTTON_PLAIN : CQ_BUTTON_DISABLED,
                   cq_priv_tr(s, CQ_MSG_EDIT_UNDO_HINT));
    cq_priv_button(
        s, cq_priv_rect(360, 14, 36, 36), CQ_ACTION_REDO, 0, CQ_ICON_REDO, NULL,
        h->position < h->count ? CQ_BUTTON_PLAIN : CQ_BUTTON_DISABLED,
        cq_priv_tr(s, CQ_MSG_EDIT_REDO_HINT));
}

static void heading(CqStudio *s)
{
    CqCanvas *c = &s->canvas;
    int width = c->image->width;
    cq_priv_fill(c, cq_priv_rect(0, 0, width, CQ_TOP_BAR), c->theme->face);
    cq_priv_fill(c, cq_priv_rect(0, CQ_TOP_BAR - 1, width, 1),
                 c->theme->border);
    file_controls(s);
    int x = width - 146;
    cq_priv_button(s, cq_priv_rect(x, 12, 126, 40), CQ_ACTION_EXPORT, 0,
                   CQ_ICON_SAVE, cq_priv_tr(s, CQ_MSG_EXPORT_ACTION),
                   s->drawing ? CQ_BUTTON_PRIMARY : CQ_BUTTON_DISABLED,
                   cq_priv_tr(s, CQ_MSG_EXPORT_HINT));
    int wide = width >= 980;
    int batch = wide ? 102 : 36;
    int left = x - batch - 14;
    cq_priv_button(s, cq_priv_rect(left, 14, batch, 36), CQ_ACTION_BATCH_LIST,
                   0, CQ_ICON_BATCH,
                   wide ? cq_priv_tr(s, CQ_MSG_BATCH_SHORT) : NULL,
                   CQ_BUTTON_PLAIN, cq_priv_tr(s, CQ_MSG_BATCH_TITLE));
    if (wide)
        cq_priv_fill(c, cq_priv_rect(left - 18, 19, 1, 26), c->theme->border);
    int end = cq_priv_appearance(s, left - (wide ? 36 : 12));
    document(s, cq_priv_rect(403, 13, end - 416, 38));
}

static void view_controls(CqStudio *s)
{
    const CqTab views[] = {
        {cq_priv_tr(s, CQ_MSG_VIEW_ORIGINAL), CQ_SOURCE_VIEW, CQ_ICON_IMAGE},
        {cq_priv_tr(s, CQ_MSG_VIEW_COMPARE), CQ_SPLIT_VIEW, CQ_ICON_SPLIT},
        {cq_priv_tr(s, CQ_MSG_VIEW_VECTOR), CQ_VECTOR_VIEW, CQ_ICON_VECTOR},
        {cq_priv_tr(s, CQ_MSG_VIEW_REGIONS), CQ_LABEL_VIEW, CQ_ICON_LAYERS},
        {cq_priv_tr(s, CQ_MSG_VIEW_PATHS), CQ_PATH_VIEW, CQ_ICON_PATH}};
    CqRect area = s->view.bounds;
    int compact = area.w < 626;
    int width = cq_priv_clamp(area.w - 24, 0, compact ? 470 : 584);
    CqRect r = cq_priv_rect(area.x + (area.w - width) / 2, area.y + 17, width,
                            44);
    cq_priv_toolbar(&s->canvas, r);
    (void)cq_priv_hit(s, r, CQ_ACTION_VIEW, (int)s->view.view, NULL);
    r = cq_priv_inset(r, 5);
    for (int i = 0; i < 5; ++i) {
        int x = r.x + i * r.w / 5;
        int span = r.x + (i + 1) * r.w / 5 - x;
        CqRect b = cq_priv_rect(x, r.y, span, r.h);
        CqButtonStyle style = (int)s->view.view == i ? CQ_BUTTON_SELECTED :
                                                       CQ_BUTTON_PLAIN;
        CqIcon icon = compact ? CQ_ICON_NONE : views[i].icon;
        cq_priv_button(s, b, CQ_ACTION_VIEW, i, icon, views[i].label, style,
                       views[i].label);
    }
}

static void tools(CqStudio *s)
{
    const CqTab tools_list[] = {
        {cq_priv_tr(s, CQ_MSG_TOOL_PAN), CQ_PAN_TOOL, CQ_ICON_PAN},
        {cq_priv_tr(s, CQ_MSG_TOOL_ZOOM), CQ_LENS_TOOL, CQ_ICON_ZOOM},
        {cq_priv_tr(s, CQ_MSG_TOOL_CROP), CQ_CROP_TOOL, CQ_ICON_CROP},
        {cq_priv_tr(s, CQ_MSG_TOOL_PICK), CQ_PICK_TOOL, CQ_ICON_PICK},
        {cq_priv_tr(s, CQ_MSG_TOOL_PAINT), CQ_BRUSH_TOOL, CQ_ICON_PAINT},
        {cq_priv_tr(s, CQ_MSG_TOOL_FILL), CQ_FILL_TOOL, CQ_ICON_FILL},
        {cq_priv_tr(s, CQ_MSG_TOOL_ERASE), CQ_ERASER_TOOL, CQ_ICON_ERASE},
        {cq_priv_tr(s, CQ_MSG_TOOL_CLEAR), CQ_CLEAR_TOOL, CQ_ICON_CLEAR},
        {cq_priv_tr(s, CQ_MSG_TOOL_REMOVE), CQ_HEAL_TOOL, CQ_ICON_MAGIC},
        {cq_priv_tr(s, CQ_MSG_TOOL_HIDE), CQ_MASK_TOOL, CQ_ICON_HIDE}};
    CqCanvas *c = &s->canvas;
    CqRect v = s->view.bounds;
    cq_priv_fill(c, cq_priv_rect(0, v.y, CQ_TOOL_BAR, v.h), c->theme->face);
    cq_priv_fill(c, cq_priv_rect(CQ_TOOL_BAR - 1, v.y, 1, v.h),
                 c->theme->border);
    int step = cq_priv_clamp((v.h - 94) / CQ_TOOL_COUNT, 32, 45);
    int y = v.y + 14;
    for (int i = 0; i < CQ_TOOL_COUNT; ++i) {
        if (i == CQ_PICK_TOOL || i == CQ_CLEAR_TOOL) {
            cq_priv_fill(c, cq_priv_rect(16, y + 7, 30, 1), c->theme->border);
            y += 15;
        }
        CqButtonStyle style = (int)s->view.tool == i ? CQ_BUTTON_SELECTED :
                                                       CQ_BUTTON_PLAIN;
        const CqTab *t = &tools_list[i];
        CqRect r = cq_priv_rect(11, y + 2, 40, step - 4);
        cq_priv_button(s, r, CQ_ACTION_TOOL, i, t->icon, NULL, style, t->label);
        y += step;
    }
    cq_priv_button(s, cq_priv_rect(11, v.y + v.h - 48, 40, 38), CQ_ACTION_HELP,
                   0, CQ_ICON_HELP, NULL, CQ_BUTTON_PLAIN,
                   cq_priv_tr(s, CQ_MSG_HELP_HINT));
}

static void scale_controls(CqStudio *s, int x, int y)
{
    CqCanvas *c = &s->canvas;
    CqRect r = cq_priv_rect(x, y, 202, 42);
    cq_priv_toolbar(c, r);
    (void)cq_priv_hit(s, r, CQ_ACTION_VIEW, (int)s->view.view, NULL);
    cq_priv_button(s, cq_priv_rect(x + 5, y + 5, 33, 32), CQ_ACTION_ZOOM, -1,
                   CQ_ICON_MINUS, NULL, CQ_BUTTON_PLAIN,
                   cq_priv_tr(s, CQ_MSG_VIEW_ZOOM_OUT));
    char text[32];
    int length = cq_priv_caption(text, sizeof(text),
                                 cq_priv_tr(s, CQ_MSG_VIEW_ZOOM_PERCENT),
                                 s->view.zoom * 100);
    if (length > 0)
        cq_priv_button(s, cq_priv_rect(x + 38, y + 5, 72, 32), CQ_ACTION_ZOOM,
                       0, CQ_ICON_NONE, text, CQ_BUTTON_PLAIN,
                       cq_priv_tr(s, CQ_MSG_VIEW_ACTUAL_SIZE));
    cq_priv_button(s, cq_priv_rect(x + 110, y + 5, 33, 32), CQ_ACTION_ZOOM, 1,
                   CQ_ICON_PLUS, NULL, CQ_BUTTON_PLAIN,
                   cq_priv_tr(s, CQ_MSG_VIEW_ZOOM_IN));
    cq_priv_fill(c, cq_priv_rect(x + 151, y + 11, 1, 20), c->theme->border);
    cq_priv_button(s, cq_priv_rect(x + 160, y + 5, 37, 32), CQ_ACTION_FIT, 0,
                   CQ_ICON_FIT, NULL,
                   s->view.fit ? CQ_BUTTON_SELECTED : CQ_BUTTON_PLAIN,
                   cq_priv_tr(s, CQ_MSG_VIEW_FIT_HINT));
}

static void zoom_controls(CqStudio *s)
{
    CqRect area = s->view.bounds;
    int y = area.y + area.h - 60;
    int x = area.x + (area.w - 202) / 2;
    scale_controls(s, x, y);
    int active = 0;
    for (int i = 0; i < CQ_LAYER_COUNT; ++i)
        active |= s->layers[i];
    int wide = area.w >= 530;
    int span = wide ? 124 : 42;
    CqRect left = cq_priv_rect(area.x + 18, y + 1, span, 40);
    cq_priv_button(s, left, CQ_ACTION_LAYER_MENU, 0, CQ_ICON_SETTINGS,
                   wide ? cq_priv_tr(s, CQ_MSG_VIEW_OPTIONS) : NULL,
                   active ? CQ_BUTTON_SELECTED : CQ_BUTTON_FLOATING,
                   cq_priv_tr(s, CQ_MSG_VIEW_OPTIONS_HINT));
    int right = area.x + area.w - 18;
    if (s->view.tool == CQ_CROP_TOOL && s->view.crop.w) {
        int w = wide ? 110 : 42;
        cq_priv_button(s, cq_priv_rect(right - w, y + 1, w, 40),
                       CQ_ACTION_APPLY_CROP, 0, CQ_ICON_CHECK,
                       wide ? cq_priv_tr(s, CQ_MSG_IMAGE_CROP) : NULL,
                       CQ_BUTTON_PRIMARY,
                       cq_priv_tr(s, CQ_MSG_IMAGE_CROP_HINT));
    } else if (s->view.view == CQ_VECTOR_VIEW || s->view.view == CQ_PATH_VIEW) {
        int w = wide ? 108 : 42;
        CqButtonStyle style = s->layers[CQ_SHOW_NODES] ? CQ_BUTTON_SELECTED :
                                                         CQ_BUTTON_FLOATING;
        cq_priv_button(s, cq_priv_rect(right - w, y + 1, w, 40),
                       CQ_ACTION_LAYER, CQ_SHOW_NODES, CQ_ICON_NODES,
                       wide ? cq_priv_tr(s, CQ_MSG_VIEW_NODES) : NULL, style,
                       cq_priv_tr(s, CQ_MSG_VIEW_NODES_HINT));
    }
}

static const char *tip(const CqStudio *s)
{
    if (s->hover >= 0 && s->hover < s->hit_count && s->hits[s->hover].hint)
        return s->hits[s->hover].hint;
    if (s->notice[0])
        return s->notice;
    if (s->view.tool == CQ_CROP_TOOL)
        return cq_priv_tr(s, CQ_MSG_HINT_CROP);
    if (s->view.tool == CQ_BRUSH_TOOL || s->view.tool == CQ_ERASER_TOOL)
        return cq_priv_tr(s, CQ_MSG_HINT_PAINT);
    if (s->view.tool == CQ_HEAL_TOOL)
        return cq_priv_tr(s, CQ_MSG_HINT_REMOVE);
    if (s->view.tool == CQ_MASK_TOOL)
        return cq_priv_tr(s, CQ_MSG_HINT_HIDE);
    if (s->modified)
        return cq_priv_tr(s, CQ_MSG_HINT_MODIFIED);
    if (s->edited)
        return cq_priv_tr(s, CQ_MSG_HINT_EDITED);
    if (s->pasted)
        return cq_priv_tr(s, CQ_MSG_HINT_PASTED);
    if (!s->name[0])
        return cq_priv_tr(s, CQ_MSG_HINT_EXAMPLE);
    return cq_priv_tr(s, CQ_MSG_HINT_CANVAS);
}

static void footer(CqStudio *s)
{
    CqCanvas *c = &s->canvas;
    CqRect r = cq_priv_rect(0, c->image->height - CQ_FOOT_BAR, c->image->width,
                            CQ_FOOT_BAR);
    const CqTheme *t = c->theme;
    cq_priv_fill(c, r, t->face);
    cq_priv_fill(c, cq_priv_rect(0, r.y, r.w, 1), t->border);
    if (!s->drawing)
        return;
    char data[220];
    const CqDrawing *d = s->drawing;
    int n = cq_priv_caption(data, sizeof(data),
                            cq_priv_tr(s, CQ_MSG_STATUS_DRAWING), d->width,
                            d->height, d->count, d->paths.components,
                            d->paths.curve_count);
    if (n <= 0)
        return;
    int w = cq_priv_width(c->fonts, CQ_TEXT_TINY, data);
    cq_priv_circle(c, (CqPoint){17, r.y + 16}, 3.5,
                   s->modified ? CQ_GOLD : t->accent);
    cq_priv_label(c, cq_priv_rect(31, r.y, w + 4, r.h), CQ_ALIGN_LEFT,
                  CQ_TEXT_TINY, t->muted, data);
    cq_priv_label(c, cq_priv_rect(w + 56, r.y, r.w - w - 76, r.h),
                  CQ_ALIGN_RIGHT, CQ_TEXT_TINY, t->muted, tip(s));
}

void cq_priv_chrome(CqStudio *s)
{
    heading(s);
    tools(s);
    if (s->drawing) {
        view_controls(s);
        zoom_controls(s);
    }
    cq_priv_panel(s);
    footer(s);
}
