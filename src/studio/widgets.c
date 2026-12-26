#include "ui.h"

#include <assert.h>
#include <string.h>

int cq_priv_hit(CqStudio *s, CqRect r, CqAction action, int value,
                const char *hint)
{
    CqRect area = cq_priv_intersect(s->canvas.clip, r);
    if (!area.w || !area.h || action == CQ_ACTION_NONE ||
        s->hit_count >= CQ_MAX_HITS)
        return 0;
    CqHit hit = {.area = area, .action = action, .value = value, .hint = hint};
    int index = s->hit_count++;
    s->hits[index] = hit;
    int hover = cq_priv_inside(area, s->mouse.x, s->mouse.y);
    if (hover)
        s->hover = index;
    return hover;
}

void cq_priv_swatch(CqCanvas *c, CqRect r, uint32_t color, int active)
{
    const CqTheme *t = c->theme;
    uint32_t alpha = color >> 24;
    if (active) {
        cq_priv_round(c, cq_priv_inset(r, -3), 9, t->accent);
        cq_priv_round(c, cq_priv_inset(r, -1), 7, t->face);
    }
    if (alpha == 255) {
        cq_priv_box(c, r, 6, cq_priv_blend(color, t->ink, 28), color);
        return;
    }
    cq_priv_round(c, r, 5, t->stroke);
    r = cq_priv_inset(r, 1);
    int step = 5;
    for (int j = 0; j < r.h; j += step) {
        for (int i = 0; i < r.w; i += step) {
            CqRect block = cq_priv_rect(r.x + i, r.y + j, step, step);
            uint32_t bg = ((i + j) / step) % 2 ? CQ_CHECKER : CQ_WHITE;
            cq_priv_fill(c, cq_priv_intersect(r, block),
                         cq_priv_blend(bg, color, alpha));
        }
    }
}

void cq_priv_tabs(CqStudio *s, CqRect r, CqAction action, int active,
                  const CqTab *tabs, int count)
{
    CqCanvas *c = &s->canvas;
    assert(count > 0 && tabs);
    assert(r.h > 8 && r.w >= 8 * count);
    cq_priv_round(c, r, 8, c->theme->field);
    r = cq_priv_inset(r, 3);
    for (int i = 0; i < count; ++i) {
        int x = r.x + i * r.w / count;
        int w = r.x + (i + 1) * r.w / count - x;
        CqRect slot = cq_priv_rect(x, r.y, w, r.h);
        CqButtonStyle style = active == tabs[i].value ? CQ_BUTTON_TAB_ACTIVE :
                                                        CQ_BUTTON_PLAIN;
        const char *label = tabs[i].icon ? NULL : tabs[i].label;
        cq_priv_button(s, slot, action, tabs[i].value, tabs[i].icon, label,
                       style, tabs[i].label);
    }
}

void cq_priv_check(CqCanvas *c, CqRect box, int hover, int checked)
{
    const CqTheme *t = c->theme;
    if (!checked) {
        cq_priv_box(c, box, 4, hover ? t->accent : t->stroke, t->field);
        return;
    }
    cq_priv_round(c, box, 4, t->accent);
    cq_priv_icon(c, cq_priv_inset(box, 1), CQ_ICON_CHECK, t->on_accent);
}

void cq_priv_entry(CqStudio *s, CqRect r, CqAction action, const char *text)
{
    CqCanvas *c = &s->canvas;
    int hover = cq_priv_item(s, r, action, 0, cq_priv_tr(s, CQ_MSG_FIELD_HINT));
    int focus = s->field.id == action;
    const CqTheme *t = c->theme;
    cq_priv_recess(c, r, focus || hover);
    CqRect content = cq_priv_rect(r.x + 10, r.y, r.w - 20, r.h);
    if (!focus) {
        cq_priv_label(c, content, CQ_ALIGN_LEFT, CQ_TEXT_BODY, t->text, text);
        return;
    }
    CqField *field = &s->field;
    int length = (int)strlen(field->text);
    int index = cq_priv_clamp(field->cursor_bytes, 0, length);
    char saved = field->text[index];
    field->text[index] = '\0';
    int width = cq_priv_width(c->fonts, CQ_TEXT_BODY, field->text);
    field->text[index] = saved;
    CqRect clip = c->clip;
    c->clip = cq_priv_intersect(clip, content);
    int shift = width > content.w - 2 ? width - content.w + 2 : 0;
    int total = cq_priv_width(c->fonts, CQ_TEXT_BODY, field->text);
    int left = content.x - shift;
    if (field->selected)
        cq_priv_fill(c, cq_priv_rect(left, r.y + 5, total, r.h - 10),
                     t->highlight);
    cq_priv_label(c, cq_priv_rect(left, r.y, total + 2, r.h), CQ_ALIGN_LEFT,
                  CQ_TEXT_BODY, t->text, field->text);
    cq_priv_fill(c, cq_priv_rect(left + width + 1, r.y + 8, 1, r.h - 16),
                 t->accent);
    c->clip = clip;
}
