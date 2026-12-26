#include "theme.h"

#include <assert.h>

#include "ui.h"

const CqTheme *cq_priv_theme(int light)
{
    static const CqTheme dark = {.light = 0,
                                 .face = 0x202225,
                                 .field = 0x16181b,
                                 .surface = 0x2e3135,
                                 .ink = 0xf6f7f8,
                                 .text = 0xe0e2e5,
                                 .muted = 0xb4b9bf,
                                 .faint = 0x696e75,
                                 .border = 0x36393e,
                                 .stroke = 0x565c64,
                                 .accent = CQ_BRAND_COLOR,
                                 .on_accent = CQ_WHITE,
                                 .hover = 0x3a3e43,
                                 .link = 0xff8a93,
                                 .select = 0x461f26,
                                 .highlight = 0x602931,
                                 .raised = 0x383c41,
                                 .warning = 0xffcd79,
                                 .warm = 0x4b351d,
                                 .board = 0x151619,
                                 .dots = 0x34363a};
    static const CqTheme day = {.light = 1,
                                .face = 0xffffff,
                                .field = 0xeff1f3,
                                .surface = 0xeff1f3,
                                .ink = 0x1b2128,
                                .text = 0x282f36,
                                .muted = 0x53606c,
                                .faint = 0xa2aab3,
                                .border = 0xdcdfe3,
                                .stroke = 0x9ca6af,
                                .accent = CQ_BRAND_COLOR,
                                .on_accent = CQ_WHITE,
                                .hover = 0xe2e6ea,
                                .link = 0xb2071a,
                                .select = 0xffe6e8,
                                .highlight = 0xffd3d7,
                                .raised = 0xffffff,
                                .warning = 0x8b4400,
                                .warm = 0xfff0d6,
                                .board = 0xe8ebee,
                                .dots = 0xc3c8ce};
    return light ? &day : &dark;
}

void cq_priv_toolbar(CqCanvas *c, CqRect r)
{
    const CqTheme *t = c->theme;
    cq_priv_shadow(c, r, 10, 9, t->light ? 35 : 80);
    cq_priv_box(c, r, 10, t->border, t->face);
}

void cq_priv_recess(CqCanvas *c, CqRect r, int focus)
{
    const CqTheme *t = c->theme;
    cq_priv_box(c, r, 6, focus ? t->accent : t->border, t->field);
}

void cq_priv_window(CqCanvas *c, CqRect r, const char *title)
{
    assert(c && c->theme && title);
    assert(r.h >= 43 && r.w > 64);
    const CqTheme *t = c->theme;
    cq_priv_box(c, r, 12, t->border, t->face);
    CqRect label = cq_priv_rect(r.x + 20, r.y + 1, r.w - 68, 42);
    cq_priv_label(c, label, CQ_ALIGN_LEFT, CQ_TEXT_EMPHASIS, t->ink, title);
    cq_priv_fill(c, cq_priv_rect(r.x + 1, r.y + 43, r.w - 2, 1), t->border);
}
