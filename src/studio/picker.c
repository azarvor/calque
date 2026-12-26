#include "ui.h"

#include <assert.h>
#include <math.h>
#include <string.h>

#include "color.h"

enum { CQ_CUSTOM_BACKGROUND = -2, CQ_ADD_COLOR = -1 };

static void from_color(CqPicker *p, uint32_t color)
{
    CqColor v = cq_priv_color(color);
    double high = fmax(v.r, fmax(v.g, v.b));
    double low = fmin(v.r, fmin(v.g, v.b));
    double d = high - low;
    p->value = high / 255;
    p->saturation = high > 0 ? d / high : 0;
    p->opacity = p->slot == CQ_CUSTOM_BACKGROUND ? 255 : (int)(color >> 24);
    if (d == 0) {
        p->hue = 0;
    } else {
        if (high == v.r)
            p->hue = (v.g - v.b) / d;
        else if (high == v.g)
            p->hue = (v.b - v.r) / d + 2;
        else
            p->hue = (v.r - v.g) / d + 4;
        if (p->hue < 0)
            p->hue += 6;
    }
}

uint32_t cq_priv_picker_color(const CqPicker *p)
{
    double h = p->hue;
    double v = p->value * 255;
    double c = p->saturation * v;
    double m = v - c;
    double x = m + c * (1 - fabs(fmod(h, 2) - 1));
    assert(h >= 0 && h <= 6);
    assert(p->opacity >= 0 && p->opacity <= 255);
    CqColor pixel;
    switch ((int)h % 6) {
    case 0:
        pixel = (CqColor){m, x, v, p->opacity};
        break;
    case 1:
        pixel = (CqColor){m, v, x, p->opacity};
        break;
    case 2:
        pixel = (CqColor){x, v, m, p->opacity};
        break;
    case 3:
        pixel = (CqColor){v, x, m, p->opacity};
        break;
    case 4:
        pixel = (CqColor){v, m, x, p->opacity};
        break;
    default:
        pixel = (CqColor){x, m, v, p->opacity};
        break;
    }
    return cq_priv_pixel(pixel);
}

void cq_priv_pick_drag(CqStudio *s, int x, int y)
{
    CqRect r = s->mouse.held.area;
    if (r.w <= 1 || r.h <= 1)
        return;
    CqPicker *p = &s->picker;
    double u = (double)cq_priv_clamp(x - r.x, 0, r.w - 1) / (r.w - 1);
    double v = (double)cq_priv_clamp(y - r.y, 0, r.h - 1) / (r.h - 1);
    if (s->mouse.drag == CQ_DRAG_HUE)
        p->hue = 6 * u;
    else if (s->mouse.drag == CQ_DRAG_OPACITY)
        p->opacity = (int)round(255 * u);
    else {
        p->saturation = u;
        p->value = 1 - v;
    }
    s->dirty = 1;
}

static int pending(const CqStudio *s)
{
    return s->opts.count && s->modified;
}

static int color_count(const CqStudio *s)
{
    return pending(s) ? s->opts.count : s->drawing->count;
}

static uint32_t current_color(const CqStudio *s, int slot)
{
    if (slot == CQ_CUSTOM_BACKGROUND)
        return s->opts.background | 0xff000000u;
    if (slot == CQ_ADD_COLOR)
        return 0xff000000u | CQ_BRAND_COLOR;
    int custom = pending(s);
    assert(slot >= 0);
    assert(slot < (custom ? s->opts.count : s->drawing->count));
    return custom ? s->opts.colors[slot] : s->drawing->colors[slot];
}

static void open_picker(CqStudio *s, int id)
{
    if (id >= color_count(s))
        return;
    if (id == CQ_ADD_COLOR && color_count(s) >= CQ_PALETTE) {
        cq_priv_error(s, CQ_LIMIT);
        return;
    }
    s->picker.slot = id;
    s->picker.original = current_color(s, id);
    from_color(&s->picker, s->picker.original);
    s->picker.return_to = s->modal;
    s->modal = CQ_COLOR_MODAL;
}

static int change_count(CqStudio *s, int slot, uint32_t pixel, int drop)
{
    int n = color_count(s);
    if (n > CQ_PALETTE || (!drop && n == CQ_PALETTE))
        return CQ_LIMIT;
    if (drop && (n <= 1 || slot < 0 || slot >= n))
        return CQ_INVALID;
    if (!pending(s)) {
        int status = cq_options_palette(&s->opts, s->drawing->colors, n);
        if (status < 0)
            return status;
    }
    uint32_t *colors = s->opts.colors;
    if (drop) {
        for (int i = slot; i + 1 < n; ++i)
            colors[i] = colors[i + 1];
        --n;
    } else {
        colors[n++] = pixel;
    }
    s->opts.count = n;
    s->opts.v[CQ_COLORS] = n;
    s->opts.proposal = (CqSelection){0};
    cq_priv_dirty(s);
    return CQ_OK;
}

static void accept_color(CqStudio *s, int drop)
{
    CqPicker *p = &s->picker;
    uint32_t pixel = cq_priv_picker_color(p);
    int status = CQ_OK;
    if (p->slot == CQ_CUSTOM_BACKGROUND) {
        status = cq_options_background(&s->opts, pixel | 0xff000000u);
        if (!status)
            cq_priv_dirty(s);
    } else if (drop || p->slot == CQ_ADD_COLOR) {
        status = change_count(s, p->slot, pixel, drop);
    } else if (pending(s)) {
        s->opts.colors[p->slot] = pixel;
        s->opts.proposal = (CqSelection){0};
        cq_priv_dirty(s);
    } else {
        status = cq_priv_recolor(s, p->slot, pixel);
    }
    if (status < 0)
        cq_priv_error(s, status);
    else
        cq_priv_dismiss(s);
}

static void hex_field(CqStudio *s, int apply)
{
    if (apply) {
        uint32_t color;
        const char *text = s->field.text;
        if (cq_priv_color_parse(text, strlen(text), &color) == CQ_OK)
            from_color(&s->picker, color);
        return;
    }
    char text[24];
    uint32_t c = cq_priv_picker_color(&s->picker);
    int size = snprintf(text, sizeof(text), "#%06X%02X",
                        (unsigned)c & 0xffffffu, (unsigned)c >> 24);
    if (size > 0)
        cq_priv_field(s, CQ_ACTION_RGB_FIELD, text);
}

static void use_suggestion(CqStudio *s, int value)
{
    const CqSuggestions *list = &s->proposals.list;
    int count = value == CQ_FLEXIBLE ? 0 : value;
    if (!list->selected || !list->seed || value < 2 || count > CQ_TOP_COLORS)
        return;
    int status = cq_options_palette(&s->opts, list->colors[count], count);
    if (status < 0) {
        cq_priv_error(s, status);
        return;
    }
    s->opts.v[CQ_COLORS] = value;
    s->opts.v[CQ_SUGGESTION] = 0;
    s->opts.proposal.seed = list->seed;
    for (int i = 0; i < count; ++i)
        s->opts.proposal.inks[i] = list->inks[count][i];
    cq_priv_dirty(s);
    s->palette_page = 0;
    cq_priv_dismiss(s);
}

static void choose_background(CqStudio *s, int value)
{
    if (value == 2) {
        open_picker(s, CQ_CUSTOM_BACKGROUND);
        return;
    }
    uint32_t bg = value == 3 ? CQ_BACKGROUND_AUTO : 0;
    if (value == 1)
        bg = 0xffffffffu;
    int code = cq_options_background(&s->opts, bg);
    if (code < 0)
        cq_priv_error(s, code);
    else
        cq_priv_dirty(s);
}

static void sample(CqStudio *s)
{
    int i = cq_priv_position(s, s->mouse.x, s->mouse.y);
    if (s->modal != CQ_SAMPLE_MODAL || i < 0)
        return;
    from_color(&s->picker, s->image->pixels[i]);
    cq_priv_dismiss(s);
}

void cq_priv_color_action(CqStudio *s, CqAction action, int value)
{
    if (!s->drawing)
        return;
    switch (action) {
    case CQ_ACTION_SUGGEST:
        cq_priv_propose(s);
        break;
    case CQ_ACTION_USE_PALETTE:
        use_suggestion(s, value);
        break;
    case CQ_ACTION_COLOR:
        open_picker(s, value);
        break;
    case CQ_ACTION_PALETTE:
        s->palette_page = s->view.selected / 32;
        s->modal = CQ_PALETTE_MODAL;
        break;
    case CQ_ACTION_PALETTE_PAGE:
        s->palette_page = cq_priv_clamp(s->palette_page + value, 0,
                                        (color_count(s) - 1) / 32);
        break;
    case CQ_ACTION_SELECT_COLOR:
        if (value >= 0 && value < s->drawing->count)
            s->view.selected = value;
        break;
    case CQ_ACTION_BACKGROUND:
        choose_background(s, value);
        break;
    case CQ_ACTION_PICK_SOURCE:
        if (s->modal == CQ_COLOR_MODAL)
            s->modal = CQ_SAMPLE_MODAL;
        break;
    case CQ_ACTION_SAMPLE_AT:
        sample(s);
        break;
    case CQ_ACTION_RGB_FIELD:
        hex_field(s, value);
        break;
    case CQ_ACTION_NEW_COLOR:
        open_picker(s, CQ_ADD_COLOR);
        break;
    case CQ_ACTION_SET_TRANSPARENT:
        s->picker.opacity = 0;
        break;
    case CQ_ACTION_RESTORE_COLOR:
        from_color(&s->picker, s->picker.original);
        break;
    case CQ_ACTION_REPLACE_COLOR:
    case CQ_ACTION_DROP_COLOR:
        accept_color(s, action == CQ_ACTION_DROP_COLOR);
        break;
    default:
        break;
    }
    s->dirty = 1;
}

static void gradients(CqStudio *s, CqRect r)
{
    CqCanvas *c = &s->canvas;
    CqPicker base = s->picker;
    uint32_t current = cq_priv_picker_color(&s->picker);
    base.saturation = 1;
    base.value = 1;
    base.opacity = 255;
    uint32_t pure = cq_priv_picker_color(&base);
    CqRect hue = cq_priv_rect(r.x, r.y + r.h + 16, r.w, 16);
    CqRect alpha = cq_priv_rect(r.x, hue.y + 32, r.w, 16);
    (void)cq_priv_hit(s, r, CQ_ACTION_SV, 0, cq_priv_tr(s, CQ_MSG_COLOR_SV));
    (void)cq_priv_hit(s, hue, CQ_ACTION_HUE, 0,
                      cq_priv_tr(s, CQ_MSG_COLOR_HUE));
    int opacity = base.slot != CQ_CUSTOM_BACKGROUND;
    if (opacity)
        (void)cq_priv_hit(s, alpha, CQ_ACTION_OPACITY, 0,
                          cq_priv_tr(s, CQ_MSG_COLOR_OPACITY));
    for (int i = 0; i < r.w; ++i) {
        double u = (double)i / (r.w - 1);
        uint32_t weight = (uint32_t)round(255 * u);
        uint32_t top = cq_priv_blend(CQ_WHITE, pure, weight);
        base.hue = u * 6;
        uint32_t color = cq_priv_picker_color(&base);
        cq_priv_fill(c, cq_priv_rect(hue.x + i, hue.y, 1, hue.h), color);
        for (int j = 0; j < r.h; ++j) {
            uint32_t v = (uint32_t)(255 * j / (r.h - 1));
            uint32_t shade = cq_priv_blend(top, 0, v);
            cq_priv_fill(c, cq_priv_rect(r.x + i, r.y + j, 1, 1), shade);
        }
        if (!opacity)
            continue;
        for (int j = 0; j < 2; ++j) {
            uint32_t bg = ((i / 8 + j) % 2) ? CQ_CHECKER : CQ_WHITE;
            uint32_t pixel = cq_priv_blend(bg, current, weight);
            cq_priv_fill(c, cq_priv_rect(alpha.x + i, alpha.y + 8 * j, 1, 8),
                         pixel);
        }
    }
    CqPoint point = {r.x + (r.w - 1) * s->picker.saturation,
                     r.y + (r.h - 1) * (1 - s->picker.value)};
    cq_priv_circle(c, point, 7.5, 0x182b39);
    cq_priv_circle(c, point, 6.5, CQ_WHITE);
    cq_priv_circle(c, point, 4.5, current);
    int x = hue.x + (int)round((hue.w - 1) * s->picker.hue / 6);
    cq_priv_box(c, cq_priv_rect(x - 4, hue.y - 4, 8, 24), 3, 0x182b39,
                CQ_WHITE);
    if (opacity) {
        x = alpha.x + (alpha.w - 1) * s->picker.opacity / 255;
        cq_priv_box(c, cq_priv_rect(x - 4, alpha.y - 4, 8, 24), 3, 0x182b39,
                    CQ_WHITE);
    }
}

void cq_priv_color_modal(CqStudio *s, CqRect box)
{
    int x = box.x + 26;
    int y = box.y + 67;
    int w = box.w - 52;
    CqCanvas *c = &s->canvas;
    const CqTheme *t = c->theme;
    CqPicker *p = &s->picker;
    gradients(s, cq_priv_rect(x, y, w, 155));
    y += 228;
    uint32_t pixel = cq_priv_picker_color(p);
    cq_priv_swatch(c, cq_priv_rect(x, y, 42, 42), p->original, 0);
    cq_priv_icon(c, cq_priv_rect(x + 45, y + 6, 24, 30), CQ_ICON_ARROW,
                 t->muted);
    cq_priv_swatch(c, cq_priv_rect(x + 73, y, 42, 42), pixel, 0);
    char text[48];
    int n = snprintf(text, sizeof(text), "#%06X%02X",
                     (unsigned)pixel & 0xffffffu, (unsigned)pixel >> 24);
    if (n > 0)
        cq_priv_entry(s, cq_priv_rect(x + 136, y + 1, 128, 40),
                      CQ_ACTION_RGB_FIELD, text);
    cq_priv_button(s, cq_priv_rect(x + w - 79, y + 3, 37, 36),
                   CQ_ACTION_PICK_SOURCE, 0, CQ_ICON_PICK, NULL,
                   CQ_BUTTON_SECONDARY, cq_priv_tr(s, CQ_MSG_COLOR_SAMPLE));
    cq_priv_button(s, cq_priv_rect(x + w - 37, y + 3, 37, 36),
                   CQ_ACTION_RESTORE_COLOR, 0, CQ_ICON_RESET, NULL,
                   CQ_BUTTON_SECONDARY, cq_priv_tr(s, CQ_MSG_COLOR_RESTORE));
    if (p->slot != CQ_CUSTOM_BACKGROUND)
        cq_priv_button(s, cq_priv_rect(x, y + 54, 142, 32),
                       CQ_ACTION_SET_TRANSPARENT, 0, CQ_ICON_ERASE,
                       cq_priv_tr(s, CQ_MSG_BACKGROUND_TRANSPARENT),
                       CQ_BUTTON_SECONDARY, cq_priv_tr(s, CQ_MSG_COLOR_CLEAR));
    if (p->slot >= 0 && color_count(s) > 1 && color_count(s) <= CQ_PALETTE)
        cq_priv_button(s, cq_priv_rect(x + w - 124, y + 54, 124, 32),
                       CQ_ACTION_DROP_COLOR, 0, CQ_ICON_TRASH,
                       cq_priv_tr(s, CQ_MSG_ACTION_DELETE), CQ_BUTTON_PLAIN,
                       cq_priv_tr(s, CQ_MSG_COLOR_REMOVE));
    y = box.y + box.h - 62;
    cq_priv_button(s, cq_priv_rect(x, y, 112, 38), CQ_ACTION_CLOSE, 0,
                   CQ_ICON_NONE, cq_priv_tr(s, CQ_MSG_ACTION_CANCEL),
                   CQ_BUTTON_NEUTRAL, NULL);
    cq_priv_button(s, cq_priv_rect(x + w - 144, y, 144, 38),
                   CQ_ACTION_REPLACE_COLOR, 0, CQ_ICON_CHECK,
                   p->slot == CQ_ADD_COLOR ? cq_priv_tr(s, CQ_MSG_ACTION_ADD) :
                                             cq_priv_tr(s, CQ_MSG_ACTION_APPLY),
                   CQ_BUTTON_PRIMARY, NULL);
}

int cq_priv_palette_height(const CqStudio *s)
{
    int rows = cq_priv_clamp((color_count(s) + 7) / 8, 1, 4);
    return 241 + rows * 56;
}

void cq_priv_palette_modal(CqStudio *s, CqRect box)
{
    CqCanvas *c = &s->canvas;
    const CqTheme *t = c->theme;
    int n = color_count(s);
    int pages = (n + 31) / 32;
    int x = box.x + 24;
    int y = box.y + 69;
    int w = box.w - 48;
    s->palette_page = cq_priv_clamp(s->palette_page, 0, pages - 1);
    int base = s->palette_page * 32;
    int select = s->view.tool >= CQ_PICK_TOOL && !pending(s);
    const char *help = select ? cq_priv_tr(s, CQ_MSG_COLOR_DRAW) :
                                cq_priv_tr(s, CQ_MSG_COLOR_SELECT_EDIT);
    cq_priv_label(c, cq_priv_rect(x, y, w, 22), CQ_ALIGN_LEFT, CQ_TEXT_BODY,
                  t->muted, help);
    y += 38;
    for (int i = 0; i < 32 && base + i < n; ++i) {
        int id = base + i;
        CqRect r = cq_priv_rect(x + (w - 47) * (i % 8) / 7, y + i / 8 * 56, 47,
                                47);
        int hover = cq_priv_item(
            s, r, select ? CQ_ACTION_SELECT_COLOR : CQ_ACTION_COLOR, id, NULL);
        cq_priv_swatch(c, r, current_color(s, id),
                       hover || (select && s->view.selected == id));
    }
    y = box.y + box.h - 125;
    cq_priv_button(s, cq_priv_rect(x, y, 101, 34), CQ_ACTION_NEW_COLOR, 0,
                   CQ_ICON_PLUS, cq_priv_tr(s, CQ_MSG_ACTION_ADD),
                   n < CQ_PALETTE ? CQ_BUTTON_NEUTRAL : CQ_BUTTON_DISABLED,
                   NULL);
    if (pages > 1) {
        char text[64];
        int len = snprintf(text, sizeof(text), "%d / %d", s->palette_page + 1,
                           pages);
        if (len > 0)
            cq_priv_label(c, cq_priv_rect(x + 125, y, w - 250, 34),
                          CQ_ALIGN_CENTER, CQ_TEXT_BODY, t->text, text);
        cq_priv_button(s, cq_priv_rect(x + w - 72, y, 34, 34),
                       CQ_ACTION_PALETTE_PAGE, -1, CQ_ICON_BACK, NULL,
                       base ? CQ_BUTTON_SECONDARY : CQ_BUTTON_DISABLED, NULL);
        cq_priv_button(s, cq_priv_rect(x + w - 34, y, 34, 34),
                       CQ_ACTION_PALETTE_PAGE, 1, CQ_ICON_NEXT, NULL,
                       base + 32 < n ? CQ_BUTTON_SECONDARY : CQ_BUTTON_DISABLED,
                       NULL);
    }
    cq_priv_fill(c, cq_priv_rect(x, y + 48, w, 1), t->border);
    y = box.y + box.h - 62;
    cq_priv_button(s, cq_priv_rect(x, y, 110, 38), CQ_ACTION_BROWSE,
                   CQ_LOAD_PALETTE, CQ_ICON_OPEN,
                   cq_priv_tr(s, CQ_MSG_ACTION_IMPORT), CQ_BUTTON_NEUTRAL,
                   NULL);
    cq_priv_button(s, cq_priv_rect(x + 120, y, 115, 38), CQ_ACTION_BROWSE,
                   CQ_SAVE_PALETTE, CQ_ICON_SAVE,
                   cq_priv_tr(s, CQ_MSG_EXPORT_ACTION),
                   n <= CQ_PALETTE ? CQ_BUTTON_NEUTRAL : CQ_BUTTON_DISABLED,
                   NULL);
    cq_priv_button(s, cq_priv_rect(x + w - 112, y, 112, 38), CQ_ACTION_CLOSE, 0,
                   CQ_ICON_CHECK, cq_priv_tr(s, CQ_MSG_ACTION_CLOSE),
                   CQ_BUTTON_PRIMARY, NULL);
}
