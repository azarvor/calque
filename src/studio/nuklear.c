#include "ui.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NK_PRIVATE
#define NK_INCLUDE_FIXED_TYPES
#define NK_BUTTON_TRIGGER_ON_RELEASE
#define NK_MEMCPY memcpy
#define NK_MEMSET memset
#define NK_IMPLEMENTATION
#include <nuklear.h>

enum {
    CQ_UI_BYTES = 256 * 1024,
    CQ_BOX_EMPTY = -1,
    CQ_BOX_HOVER = -2,
    CQ_BOX_CHECKED = -3
};

struct CqInterface {
    struct nk_context ctx;
    struct nk_user_font normal;
    struct nk_user_font bold;
    CqRect clip;
    CqHit target;
    int interactive;
    int accepted;
    int visible;
    void *memory;
};

static struct nk_color color(uint32_t rgb)
{
    return nk_rgb((int)((rgb >> 16) & 255), (int)((rgb >> 8) & 255),
                  (int)(rgb & 255));
}

static uint32_t rgb(struct nk_color col)
{
    return (uint32_t)col.r << 16 | (uint32_t)col.g << 8 | col.b;
}

static struct nk_rect bounds(CqRect r)
{
    return nk_rect((float)r.x, (float)r.y, (float)r.w, (float)r.h);
}

/* Nuklear calls these two functions on slices of UTF-8 labels. */
static float normal_width(nk_handle data, float h, const char *text, int len)
{
    (void)h;
    return (float)cq_priv_width_span(data.ptr, CQ_TEXT_BODY, text, len);
}

static float bold_width(nk_handle data, float h, const char *text, int len)
{
    (void)h;
    return (float)cq_priv_width_span(data.ptr, CQ_TEXT_LABEL, text, len);
}

CqInterface *cq_priv_ui_alloc(CqTypography *fonts)
{
    assert(fonts);
    CqInterface *ui = calloc(1, sizeof(*ui));
    if (!ui)
        return NULL;
    ui->normal = (struct nk_user_font){nk_handle_ptr(fonts), 16, normal_width};
    ui->bold = (struct nk_user_font){nk_handle_ptr(fonts), 16, bold_width};
    ui->memory = calloc(1, CQ_UI_BYTES);
    if (!ui->memory ||
        !nk_init_fixed(&ui->ctx, ui->memory, CQ_UI_BYTES, &ui->bold)) {
        free(ui->memory);
        free(ui);
        return NULL;
    }
    struct nk_style_window *win = &ui->ctx.style.window;
    win->fixed_background = nk_style_item_hide();
    win->padding = nk_vec2(0, 0);
    win->spacing = nk_vec2(0, 0);
    win->border = 0;
    return ui;
}

void cq_priv_ui_free(CqInterface **ptr)
{
    if (!ptr || !*ptr)
        return;
    nk_free(&(*ptr)->ctx);
    free((*ptr)->memory);
    free(*ptr);
    *ptr = NULL;
}

static void pointer(CqInterface *ui, const CqPointer *mouse)
{
    struct nk_context *ctx = &ui->ctx;
    int x = ui->interactive ? mouse->x : -1;
    int y = ui->interactive ? mouse->y : -1;
    nk_input_begin(ctx);
    nk_input_motion(ctx, x, y);
    /* An entire click can occur between native redraws. A previous press
       canceled outside the button can persist. */
    if (ui->target.widget)
        nk_input_button(ctx, NK_BUTTON_LEFT, x, y, nk_false);
    if (ui->interactive && (mouse->button == 1 || ui->target.widget))
        nk_input_button(ctx, NK_BUTTON_LEFT, mouse->start_x, mouse->start_y,
                        nk_true);
    if (!ui->interactive || mouse->button != 1)
        nk_input_button(ctx, NK_BUTTON_LEFT, x, y, nk_false);
    nk_input_end(ctx);
}

void cq_priv_ui_begin(CqStudio *s, int interactive)
{
    CqInterface *ui = s->ui;
    struct nk_context *ctx = &ui->ctx;
    CqRect area = s->canvas.clip;
    ui->interactive = interactive;
    ui->clip = area;
    pointer(ui, &s->mouse);
    ui->visible = nk_begin(ctx, "Calque", bounds(area), NK_WINDOW_NO_SCROLLBAR);
    if (ui->visible)
        nk_layout_space_begin(ctx, NK_STATIC, (float)area.h, CQ_MAX_HITS * 2);
}

static void paint_image(CqCanvas *c, const struct nk_command_image *img)
{
    CqRect r = cq_priv_rect(img->x, img->y, img->w, img->h);
    int id = img->img.handle.id;
    if (id < 0)
        cq_priv_check(c, r, id == CQ_BOX_HOVER, id == CQ_BOX_CHECKED);
    else
        cq_priv_icon(c, r, (CqIcon)id, rgb(img->col));
}

static void paint(CqStudio *s, const struct nk_command *cmd, CqRect screen)
{
    CqCanvas *c = &s->canvas;
    switch (cmd->type) {
    case NK_COMMAND_NOP:
        break;
    case NK_COMMAND_SCISSOR: {
        const struct nk_command_scissor *p = (const void *)cmd;
        CqRect r = cq_priv_rect(p->x, p->y, p->w, p->h);
        c->clip = cq_priv_intersect(screen, r);
        break;
    }
    case NK_COMMAND_RECT_FILLED: {
        const struct nk_command_rect_filled *p = (const void *)cmd;
        CqRect r = cq_priv_rect(p->x, p->y, p->w, p->h);
        cq_priv_round(c, r, p->rounding, rgb(p->color));
        break;
    }
    case NK_COMMAND_CIRCLE_FILLED: {
        const struct nk_command_circle_filled *p = (const void *)cmd;
        CqPoint mid = {p->x + 0.5 * p->w, p->y + 0.5 * p->h};
        cq_priv_circle(c, mid, 0.5 * p->w, rgb(p->color));
        break;
    }
    case NK_COMMAND_IMAGE:
        paint_image(c, (const void *)cmd);
        break;
    case NK_COMMAND_TEXT: {
        const struct nk_command_text *p = (const void *)cmd;
        CqTextSize style = p->font == &s->ui->bold ? CQ_TEXT_LABEL :
                                                     CQ_TEXT_BODY;
        CqRect r = cq_priv_rect(p->x, p->y, p->w, (int)p->height);
        cq_priv_label(c, r, CQ_ALIGN_LEFT, style, rgb(p->foreground),
                      p->string);
        break;
    }
    default:
#ifndef NDEBUG
        (void)fprintf(stderr, "Calque — %s (%d)\n",
                      cq_priv_tr(s, CQ_MSG_ERROR_NUKLEAR), (int)cmd->type);
        assert(0);
#endif
        break;
    }
}

static void tool_hint(CqStudio *s)
{
    CqInterface *ui = s->ui;
    if (!ui->interactive || s->mouse.button || s->hover < 0 ||
        s->hover >= s->hit_count || s->modal)
        return;
    const CqHit *hit = &s->hits[s->hover];
    if (!hit->hint ||
        (hit->action != CQ_ACTION_TOOL && hit->action != CQ_ACTION_HELP))
        return;
    const CqTheme *t = s->canvas.theme;
    struct nk_command_buffer *out = nk_window_get_canvas(&ui->ctx);
    nk_push_scissor(out, bounds(s->canvas.clip));
    int w = cq_priv_width(s->canvas.fonts, CQ_TEXT_BODY, hit->hint);
    int mid = hit->area.y + hit->area.h / 2;
    CqRect box = cq_priv_rect(CQ_TOOL_BAR + 8, mid - 17, w + 24, 34);
    nk_fill_rect(out, bounds(box), 8, color(t->stroke));
    nk_fill_rect(out, bounds(cq_priv_inset(box, 1)), 7, color(t->face));
    CqRect label = cq_priv_rect(box.x + 12, mid - 8, w + 1, 16);
    nk_draw_text(out, bounds(label), hit->hint, (int)strlen(hit->hint),
                 &ui->normal, color(t->face), color(t->ink));
}

void cq_priv_ui_end(CqStudio *s)
{
    CqInterface *ui = s->ui;
    struct nk_context *ctx = &ui->ctx;
    if (ui->visible) {
        tool_hint(s);
        nk_layout_space_end(ctx);
    }
    nk_end(ctx);
    CqRect screen = s->canvas.clip;
    const struct nk_command *cmd = nk__begin(ctx);
    size_t limit = CQ_UI_BYTES / sizeof(*cmd);
    for (size_t i = 0; cmd && i < limit; ++i) {
        paint(s, cmd, screen);
        cmd = nk__next(ctx, cmd);
    }
    assert(!cmd && ctx->memory.needed <= CQ_UI_BYTES);
    s->canvas.clip = screen;
    nk_clear(ctx);
}

int cq_priv_ui_click(CqStudio *s, CqHit target)
{
    CqInterface *ui = s->ui;
    assert(target.widget && !ui->target.widget);
    ui->target = target;
    ui->accepted = 0;
    cq_priv_frame(s);
    ui->target = (CqHit){0};
    s->dirty = 1;
    return ui->accepted && ui->accepted == s->hover + 1;
}

/* Clipping the scrollable panel also limits its clickable area. */
static int place(CqStudio *s, CqRect r)
{
    CqInterface *ui = s->ui;
    CqRect clip = s->canvas.clip;
    CqRect area = cq_priv_intersect(clip, r);
    if (!ui->visible || !area.w || !area.h)
        return 0;
    if (ui->clip.x != clip.x || ui->clip.y != clip.y || ui->clip.w != clip.w ||
        ui->clip.h != clip.h) {
        nk_push_scissor(nk_window_get_canvas(&ui->ctx), bounds(clip));
        ui->clip = clip;
    }
    nk_layout_space_push(&ui->ctx, bounds(r));
    return 1;
}

static int register_widget(CqStudio *s, CqRect r, CqAction action, int value,
                           const char *hint, nk_bool pressed)
{
    CqInterface *ui = s->ui;
    if (!ui->interactive)
        return 0;
    int before = s->hit_count;
    int hover = cq_priv_hit(s, r, action, value, hint);
    if (before == s->hit_count)
        return 0;
    s->hits[before].widget = 1;
    if (pressed && hover && ui->target.widget && ui->target.action == action &&
        ui->target.value == value)
        ui->accepted = before + 1;
    return hover;
}

/* Custom content includes swatches and lists. */
int cq_priv_item(CqStudio *s, CqRect r, CqAction action, int value,
                 const char *hint)
{
    if (!place(s, r))
        return 0;
    struct nk_context *ctx = &s->ui->ctx;
    struct nk_style_button b = ctx->style.button;
    b.border = 0;
    b.normal = b.hover = b.active = nk_style_item_hide();
    b.touch_padding = nk_vec2(0, 0);
    nk_bool pressed = nk_button_label_styled(ctx, &b, "");
    return register_widget(s, r, action, value, hint, pressed);
}

static struct nk_style_item solid(uint32_t rgb_value)
{
    return nk_style_item_color(color(rgb_value));
}

static struct nk_style_button button_style(const CqStudio *s,
                                           CqButtonStyle type)
{
    const CqTheme *t = s->canvas.theme;
    struct nk_style_button b = s->ui->ctx.style.button;
    b.border = 0;
    b.rounding = 6;
    /* Nuklear includes the radius in label margins. */
    b.padding = nk_vec2(1 - b.rounding, -b.rounding);
    b.touch_padding = nk_vec2(0, 0);
    b.normal = nk_style_item_hide();
    b.hover = solid(t->hover);
    b.active = solid(t->highlight);
    b.text_normal = color(t->muted);
    b.text_hover = color(t->ink);
    b.text_active = color(t->link);
    if (type == CQ_BUTTON_DISABLED) {
        b.hover = b.active = b.normal;
        b.text_hover = b.text_active = b.text_normal = color(t->faint);
    } else if (type == CQ_BUTTON_PRIMARY) {
        b.normal = solid(t->accent);
        b.hover = solid(CQ_BRAND_HOVER);
        b.active = solid(CQ_BRAND_PRESSED);
        b.text_hover = b.text_active = b.text_normal = color(t->on_accent);
    } else if (type == CQ_BUTTON_CAUTION || type == CQ_BUTTON_CLOSE_BUTTON) {
        if (type == CQ_BUTTON_CAUTION) {
            b.normal = solid(t->warm);
            b.text_normal = color(t->warning);
        }
        b.hover = b.active = solid(type == CQ_BUTTON_CAUTION ? 0xa34400 :
                                                               t->accent);
        b.text_hover = b.text_active = color(CQ_WHITE);
    } else if (type == CQ_BUTTON_TAB_ACTIVE) {
        b.normal = b.hover = b.active = solid(t->raised);
        b.text_hover = b.text_active = b.text_normal = color(t->ink);
    } else if (type == CQ_BUTTON_LINK) {
        b.hover = solid(t->select);
        b.text_hover = b.text_normal = color(t->link);
    } else if (type == CQ_BUTTON_SELECTED) {
        b.normal = solid(t->select);
        b.hover = b.active = solid(t->highlight);
        b.text_hover = b.text_active = b.text_normal = color(t->link);
    } else if (type == CQ_BUTTON_FLOATING) {
        b.normal = solid(t->light ? t->face : t->surface);
        b.text_normal = color(t->text);
    } else if (type == CQ_BUTTON_NEUTRAL || type == CQ_BUTTON_SECONDARY) {
        b.normal = solid(t->surface);
        b.text_normal = color(t->text);
    }
    return b;
}

static void caption(CqStudio *s, CqRect r, CqIcon icon, const char *text,
                    const struct nk_style_button *style)
{
    struct nk_context *ctx = &s->ui->ctx;
    struct nk_command_buffer *out = nk_window_get_canvas(ctx);
    struct nk_color ink = style->text_normal;
    if (ctx->last_widget_state & NK_WIDGET_STATE_HOVER)
        ink = style->text_hover;
    if (ctx->last_widget_state & NK_WIDGET_STATE_ACTIVED)
        ink = style->text_active;
    int width = text ? cq_priv_width(s->canvas.fonts, CQ_TEXT_LABEL, text) : 0;
    int span = width ? 26 : 20;
    int x = r.x + cq_priv_clamp((r.w - width - span) / 2, 0, r.w);
    CqRect mark = cq_priv_rect(x, r.y, r.w < 20 ? r.w : 20, r.h);
    struct nk_image image = nk_image_id((int)icon);
    nk_draw_image(out, bounds(mark), &image, ink);
    if (width && x + span < r.x + r.w) {
        CqRect label = cq_priv_rect(x + span, r.y + r.h / 2 - 8,
                                    r.x + r.w - x - span, 16);
        nk_draw_text(out, bounds(label), text, (int)strlen(text),
                     ctx->style.font, nk_rgba(0, 0, 0, 0), ink);
    }
}

void cq_priv_button(CqStudio *s, CqRect r, CqAction action, int value,
                    CqIcon icon, const char *text, CqButtonStyle style,
                    const char *hint)
{
    if (!place(s, r))
        return;
    struct nk_context *ctx = &s->ui->ctx;
    struct nk_style_button b = button_style(s, style);
    const char *label = icon == CQ_ICON_NONE && text ? text : "";
    nk_bool pressed = nk_button_label_styled(ctx, &b, label);
    if (icon != CQ_ICON_NONE)
        caption(s, r, icon, text, &b);
    if (style != CQ_BUTTON_DISABLED)
        (void)register_widget(s, r, action, value, hint, pressed);
}

void cq_priv_toggle(CqStudio *s, CqRect r, CqAction action, int value,
                    int current, const char *text)
{
    if (!place(s, r))
        return;
    struct nk_context *ctx = &s->ui->ctx;
    struct nk_style_toggle *box = &ctx->style.checkbox;
    const CqTheme *t = s->canvas.theme;
    box->normal = nk_style_item_image(nk_image_id(CQ_BOX_EMPTY));
    box->hover = nk_style_item_image(nk_image_id(CQ_BOX_HOVER));
    box->cursor_normal = nk_style_item_image(nk_image_id(CQ_BOX_CHECKED));
    box->cursor_hover = box->cursor_normal;
    box->text_normal = color(t->text);
    box->text_hover = box->text_active = color(t->link);
    box->spacing = 10;
    box->padding = nk_vec2(0, 0);
    box->border = 0;
    nk_style_set_font(ctx, &s->ui->normal);
    nk_bool on = current ? nk_true : nk_false;
    nk_bool pressed = nk_checkbox_label(ctx, text, &on);
    nk_style_set_font(ctx, &s->ui->bold);
    (void)register_widget(s, r, action, value, text, pressed);
}

void cq_priv_slider(CqStudio *s, CqRect r, CqAction action, int value,
                    int current, int low, int high)
{
    assert(low < high && r.w > 16);
    assert(current >= low && current <= high);
    if (!place(s, r))
        return;
    const CqTheme *t = s->canvas.theme;
    struct nk_context *ctx = &s->ui->ctx;
    struct nk_style_slider *bar = &ctx->style.slider;
    bar->normal = bar->hover = bar->active = nk_style_item_hide();
    bar->cursor_size = nk_vec2(14, 14);
    bar->padding = nk_vec2(7, 0);
    bar->bar_height = 4;
    bar->border = 0;
    bar->rounding = 2;
    bar->bar_normal = color(t->border);
    bar->bar_hover = bar->bar_active = color(t->stroke);
    bar->bar_filled = color(t->accent);
    bar->cursor_normal = solid(t->accent);
    bar->cursor_hover = bar->cursor_active = solid(t->link);
    /* The event handler in events.c handles dragging and track clicks. */
    (void)nk_slider_int(ctx, low, &current, high, 1);
    int before = s->hit_count;
    (void)cq_priv_hit(s, r, action, value, cq_priv_tr(s, CQ_MSG_HINT_DRAG));
    if (before != s->hit_count) {
        s->hits[before].low = low;
        s->hits[before].high = high;
    }
}
