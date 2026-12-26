#include "ui.h"

#include <assert.h>
#include <math.h>

#include "segment.h"

static void proposal(CqStudio *s, CqRect r, int id)
{
    CqCanvas *c = &s->canvas;
    const CqTheme *t = c->theme;
    const CqSuggestions *list = &s->proposals.list;
    int recommended = list->selected == id;
    int hover = cq_priv_item(s, r, CQ_ACTION_USE_PALETTE, id,
                             cq_priv_tr(s, CQ_MSG_PALETTE_SELECT));
    uint32_t rim = hover || recommended ? t->accent : t->border;
    uint32_t fill = recommended ? t->select : hover ? t->surface : t->face;
    cq_priv_box(c, r, 3, rim, fill);
    if (recommended)
        cq_priv_icon(c, cq_priv_rect(r.x + r.w - 34, r.y, 26, r.h),
                     CQ_ICON_MAGIC, t->link);
    if (id == CQ_FLEXIBLE) {
        cq_priv_icon(c, cq_priv_rect(r.x + 8, r.y, 26, r.h), CQ_ICON_LAYERS,
                     t->link);
        cq_priv_label(c, cq_priv_rect(r.x + 43, r.y, r.w - 80, r.h),
                      CQ_ALIGN_LEFT, CQ_TEXT_LABEL, t->ink,
                      r.w > 282 ? cq_priv_tr(s, CQ_MSG_PALETTE_ONE_PER_REGION) :
                                  cq_priv_tr(s, CQ_MSG_PALETTE_FREE));
        return;
    }
    int count = id;
    char text[24];
    int n = snprintf(text, sizeof(text), "%d", count);
    if (n > 0)
        cq_priv_label(c, cq_priv_rect(r.x + 4, r.y, 33, r.h), CQ_ALIGN_CENTER,
                      CQ_TEXT_LABEL, t->ink, text);
    int width = (r.w - 79) / count;
    if (width > 39)
        width = 39;
    for (int j = 0; j < count; ++j) {
        CqRect patch = cq_priv_rect(r.x + 43 + width * j, r.y + 10, width - 3,
                                    29);
        cq_priv_swatch(c, patch, list->colors[id][j], 0);
    }
}

static void thumbnail(CqStudio *s, CqRect r, int id)
{
    const CqImage *image = s->image;
    const CqSuggestions *list = &s->proposals.list;
    double zoom = fmin((double)r.w / image->width, (double)r.h / image->height);
    int w = cq_priv_clamp((int)round(zoom * image->width), 1, r.w);
    int h = cq_priv_clamp((int)round(zoom * image->height), 1, r.h);
    int left = r.x + (r.w - w) / 2;
    int top = r.y + (r.h - h) / 2;
    assert(id == 0 || id == CQ_FLEXIBLE || (id >= 2 && id <= CQ_TOP_COLORS));
    int count = id == CQ_FLEXIBLE ? 0 : id;
    CqTint colors[CQ_TOP_COLORS];
    assert(count <= CQ_TOP_COLORS && w <= 256 && h <= 192);
    for (int i = 0; i < count; ++i)
        colors[i] = cq_priv_palette_tint(list->inks[id][i]);
    CqImage *out = s->canvas.image;
    for (int y = 0; y < h; ++y) {
        int base = (2 * y + 1) * image->height / (2 * h) * image->width;
        uint32_t *row = out->pixels + (top + y) * out->width + left;
        for (int x = 0; x < w; ++x) {
            int index = base + (2 * x + 1) * image->width / (2 * w);
            uint32_t color = image->pixels[index];
            if (count) {
                uint32_t pixel = cq_priv_project(image, index,
                                                 s->proposals.background);
                CqTint tint = cq_priv_normalized(pixel);
                int nearest = cq_priv_nearest(colors, count, tint);
                color = list->colors[id][nearest];
            } else if (id == CQ_FLEXIBLE) {
                color = s->drawing->colors[s->drawing->labels[index]];
            }
            uint32_t bg = (x / 8 + y / 8) % 2 ? 0xecf0f2 : CQ_WHITE;
            row[x] = cq_priv_blend(bg, color, color >> 24);
        }
    }
}

static void preview(CqStudio *s, CqRect r, int id)
{
    CqCanvas *c = &s->canvas;
    const CqTheme *t = c->theme;
    const CqSuggestions *list = &s->drawing->analysis.suggestions;
    int free_colors = id == CQ_FLEXIBLE;
    char label[80];
    int n = snprintf(label, sizeof(label),
                     cq_priv_tr(s, CQ_MSG_PALETTE_PREVIEW),
                     free_colors ? 0 : id);
    if (n <= 0 || (size_t)n >= sizeof label)
        return;
    CqRect title = cq_priv_rect(r.x, r.y - 5, r.w, 24);
    cq_priv_label(c, title, CQ_ALIGN_LEFT, CQ_TEXT_LABEL, t->ink,
                  cq_priv_tr(s, CQ_MSG_VIEW_ORIGINAL));
    CqRect frame = cq_priv_rect(r.x, r.y + 22, r.w, 140);
    cq_priv_box(c, frame, 8, t->border, t->surface);
    thumbnail(s, cq_priv_inset(frame, 5), 0);
    frame.y += 181;
    title.y += 181;
    cq_priv_label(c, title, CQ_ALIGN_LEFT, CQ_TEXT_LABEL, t->link,
                  free_colors ? cq_priv_tr(s, CQ_MSG_PALETTE_FREE) : label);
    cq_priv_box(c, frame, 3, t->highlight, t->select);
    int choice = s->applied.v[CQ_SUGGESTION];
    int colors = choice ? choice : s->applied.v[CQ_COLORS];
    int free_result = colors == CQ_FLEXIBLE ||
                      (!colors && list->selected == id);
    if (!free_colors || (!s->modified && !s->applied.count && free_result)) {
        thumbnail(s, cq_priv_inset(frame, 5), id);
        return;
    }
    int x = frame.x;
    int y = frame.y + 26;
    cq_priv_icon(c, cq_priv_rect(x, y, r.w, 30), CQ_ICON_LAYERS, t->link);
    cq_priv_label(c, cq_priv_rect(x, y + 37, r.w, 22), CQ_ALIGN_CENTER,
                  CQ_TEXT_BODY, t->ink,
                  cq_priv_tr(s, CQ_MSG_PALETTE_CALCULATED));
    cq_priv_label(c, cq_priv_rect(x, y + 58, r.w, 22), CQ_ALIGN_CENTER,
                  CQ_TEXT_BODY, t->ink,
                  cq_priv_tr(s, CQ_MSG_PALETTE_SEGMENTED));
}

void cq_priv_suggest_modal(CqStudio *s, CqRect box)
{
    assert(s && s->drawing && s->proposals.list.selected);
    const CqTheme *t = s->canvas.theme;
    int x = box.x + 24;
    int y = box.y + 56;
    int extra = box.w / 4;
    int w = (box.w - 80 - extra) / 2;
    assert(w >= 240 && extra <= 260);
    cq_priv_icon(&s->canvas, cq_priv_rect(x - 4, y, 26, 22), CQ_ICON_MAGIC,
                 t->link);
    cq_priv_label(&s->canvas, cq_priv_rect(x + 27, y, box.w - 74, 22),
                  CQ_ALIGN_LEFT, CQ_TEXT_BODY, t->muted,
                  cq_priv_tr(s, CQ_MSG_PALETTE_RECOMMENDED));
    y += 37;
    int active = s->proposals.list.selected;
    for (int i = 0; i < CQ_TOP_COLORS; ++i) {
        int id = i == CQ_TOP_COLORS - 1 ? CQ_FLEXIBLE : i + 2;
        CqRect r = cq_priv_rect(x + i / 6 * (w + 14), y + i % 6 * 59, w, 49);
        proposal(s, r, id);
        if (cq_priv_inside(r, s->mouse.x, s->mouse.y))
            active = id;
    }
    preview(s, cq_priv_rect(x + w * 2 + 32, y, extra, 344), active);
}
