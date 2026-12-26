#include "ui.h"

#include <assert.h>

static void heading(CqStudio *s)
{
    CqCanvas *c = &s->canvas;
    const CqTheme *t = c->theme;
    int w = c->image->width;
    cq_priv_fill(c, cq_priv_rect(0, 0, w, CQ_TOP_BAR), t->face);
    cq_priv_fill(c, cq_priv_rect(0, CQ_TOP_BAR - 1, w, 1), t->border);
    cq_priv_logo(c, cq_priv_rect(20, 16, 32, 32));
    cq_priv_label(c, cq_priv_rect(62, 0, 122, CQ_TOP_BAR), CQ_ALIGN_LEFT,
                  CQ_TEXT_BRAND, t->ink, "Calque");
    int x = cq_priv_appearance(s, w - 20);
    cq_priv_fill(c, cq_priv_rect(x - 20, 19, 1, 26), t->border);
    cq_priv_button(s, cq_priv_rect(x - 122, 13, 86, 38), CQ_ACTION_HELP, 0,
                   CQ_ICON_HELP, cq_priv_tr(s, CQ_MSG_HELP_LABEL),
                   CQ_BUTTON_PLAIN, NULL);
    cq_priv_button(s, cq_priv_rect(x - 233, 13, 104, 38), CQ_ACTION_BATCH_LIST,
                   0, CQ_ICON_BATCH, cq_priv_tr(s, CQ_MSG_BATCH_SHORT),
                   CQ_BUTTON_PLAIN, cq_priv_tr(s, CQ_MSG_BATCH_HINT));
}

static void choice(CqStudio *s, CqRect r, CqAction id, CqIcon icon,
                   const char *label, const char *key)
{
    CqCanvas *c = &s->canvas;
    const CqTheme *t = c->theme;
    int hover = cq_priv_item(s, r, id, 0, label);
    int down = hover && s->mouse.button == 1 && s->mouse.held.action == id;
    uint32_t bg = hover ? t->hover : t->face;
    uint32_t ink = t->text;
    uint32_t note = t->muted;
    if (id == CQ_ACTION_OPEN) {
        bg = hover ? CQ_BRAND_HOVER : t->accent;
        if (down)
            bg = CQ_BRAND_PRESSED;
        ink = t->on_accent;
        note = ink;
        cq_priv_round(c, r, 9, bg);
    } else {
        cq_priv_box(c, r, 9, hover ? t->stroke : t->border,
                    down ? t->select : bg);
    }
    cq_priv_icon(c, cq_priv_rect(r.x + 17, r.y, 22, r.h), icon, ink);
    cq_priv_label(c, cq_priv_rect(r.x + 51, r.y, r.w - 126, r.h), CQ_ALIGN_LEFT,
                  CQ_TEXT_EMPHASIS, ink, label);
    cq_priv_label(c, cq_priv_rect(r.x + r.w - 77, r.y, 59, r.h), CQ_ALIGN_RIGHT,
                  CQ_TEXT_CAPTION, note, key);
}

static void start(CqStudio *s, int x, int center, int width)
{
    CqCanvas *c = &s->canvas;
    const CqTheme *t = c->theme;
    const char *title = cq_priv_tr(s, CQ_MSG_HOME_TITLE);
    int size = cq_priv_width(c->fonts, CQ_TEXT_HERO, title);
    int y = center - 133;
    cq_priv_label(c, cq_priv_rect(x, y, width, 46), CQ_ALIGN_LEFT,
                  size <= width ? CQ_TEXT_HERO : CQ_TEXT_HEADING, t->ink,
                  title);
    cq_priv_label(c, cq_priv_rect(x, y + 50, width, 25), CQ_ALIGN_LEFT,
                  CQ_TEXT_PARAGRAPH, t->muted, cq_priv_tr(s, CQ_MSG_HOME_DROP));
    choice(s, cq_priv_rect(x, y + 109, width, 52), CQ_ACTION_OPEN, CQ_ICON_OPEN,
           cq_priv_tr(s, CQ_MSG_FILE_OPEN_IMAGE), "Ctrl+O");
    choice(s, cq_priv_rect(x, y + 173, width, 52), CQ_ACTION_PASTE,
           CQ_ICON_PASTE, cq_priv_tr(s, CQ_MSG_FILE_PASTE), "Ctrl+V");
    cq_priv_label(c, cq_priv_rect(x, y + 244, width, 24), CQ_ALIGN_LEFT,
                  CQ_TEXT_TINY, t->muted, cq_priv_tr(s, CQ_MSG_HOME_FORMATS));
}

static void picture(CqCanvas *c, CqRect r, const CqImage *image)
{
    assert(image->width == 300 && image->height == 310);
    assert(r.x >= 0 && r.y >= 0);
    assert(r.x + r.w <= c->image->width && r.y + r.h <= c->image->height);
    int x = r.x + (r.w - image->width) / 2;
    int y = r.y + 12;
    uint32_t paper = image->pixels[0];
    cq_priv_round(c, cq_priv_inset(r, 2), 13, paper);
    for (int j = 0; j < image->height; ++j) {
        uint32_t *dst = c->image->pixels + (y + j) * c->image->width + x;
        const uint32_t *src = image->pixels + j * image->width;
        for (int i = 0; i < image->width; ++i)
            dst[i] = cq_priv_blend(paper, src[i], src[i] >> 24);
    }
}

static void example(CqStudio *s, CqRect card)
{
    CqCanvas *c = &s->canvas;
    const CqTheme *t = c->theme;
    int hover = cq_priv_item(s, card, CQ_ACTION_DEMO, 0,
                             cq_priv_tr(s, CQ_MSG_FILE_EXAMPLE));
    uint32_t edge = hover ? t->accent : t->border;
    uint32_t bg = hover ? t->select : t->face;
    cq_priv_shadow(c, card, 15, 22, t->light ? 42 : 115);
    cq_priv_round(c, card, 15, edge);
    cq_priv_round(c, cq_priv_inset(card, 2), 13, bg);
    int x = card.x + 20;
    int y = card.y + 332;
    if (s->cover) {
        picture(c, card, s->cover);
        cq_priv_round(c, cq_priv_rect(card.x + 2, y, card.w - 4, 66), 13, bg);
        cq_priv_fill(c, cq_priv_rect(card.x + 2, y, card.w - 4, 28), bg);
    } else {
        cq_priv_icon(c, cq_priv_rect(card.x + 106, card.y + 108, 120, 120),
                     CQ_ICON_IMAGE, t->muted);
    }
    cq_priv_label(c, cq_priv_rect(x, y + 10, 187, 23), CQ_ALIGN_LEFT,
                  CQ_TEXT_EMPHASIS, t->ink, cq_priv_tr(s, CQ_MSG_FILE_EXAMPLE));
    cq_priv_label(c, cq_priv_rect(x + 187, y + 10, 54, 23), CQ_ALIGN_RIGHT,
                  CQ_TEXT_TINY, t->muted, "Ctrl+D");
    cq_priv_label(c, cq_priv_rect(x, y + 33, 248, 20), CQ_ALIGN_LEFT,
                  CQ_TEXT_TINY, t->muted,
                  s->cover ? cq_priv_tr(s, CQ_MSG_HOME_EXAMPLE) :
                             cq_priv_tr(s, CQ_MSG_HOME_MISSING));
    CqRect arrow = cq_priv_rect(card.x + card.w - 53, y + 16, 34, 34);
    cq_priv_round(c, arrow, 17, hover ? t->accent : t->surface);
    cq_priv_icon(c, arrow, CQ_ICON_ARROW, hover ? t->on_accent : t->link);
}

void cq_priv_welcome(CqStudio *s)
{
    CqCanvas *c = &s->canvas;
    int w = c->image->width;
    int h = c->image->height;
    cq_priv_board(c, cq_priv_rect(0, CQ_TOP_BAR, w, h - CQ_TOP_BAR));
    heading(s);
    int gap = cq_priv_clamp((w - 710) / 3, 40, 120);
    int left = cq_priv_clamp(w - 460, 340, 368);
    int x = (w - left - 332 - gap) / 2;
    int middle = (h + CQ_TOP_BAR) / 2;
    start(s, x, middle, left);
    example(s, cq_priv_rect(x + left + gap, middle - 200, 332, 400));
    if (s->notice[0] && !s->work)
        cq_priv_label(c, cq_priv_rect(16, h - 31, w - 32, 26), CQ_ALIGN_CENTER,
                      CQ_TEXT_BODY, c->theme->muted, s->notice);
}
