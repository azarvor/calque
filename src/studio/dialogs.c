#include "ui.h"

#include <string.h>

#include "export.h"

static void formats(CqStudio *s, int x, int y, int w)
{
    static const CqTab list[] = {
        {"SVG", 0, CQ_ICON_NONE},  {"PDF", 1, CQ_ICON_NONE},
        {"EPS", 2, CQ_ICON_NONE},  {"AI", 3, CQ_ICON_NONE},
        {"EMF", 4, CQ_ICON_NONE},  {"DXF", 5, CQ_ICON_NONE},
        {"PNG", 6, CQ_ICON_NONE},  {"JPEG", 7, CQ_ICON_NONE},
        {"BMP", 8, CQ_ICON_NONE},  {"TIFF", 9, CQ_ICON_NONE},
        {"PAM", 10, CQ_ICON_NONE}, {"TGA", 11, CQ_ICON_NONE},
        {"PPM", 12, CQ_ICON_NONE}};
    if (s->formats) {
        for (int i = 0; i < CQ_STUDIO_FORMATS; ++i) {
            int raster = i >= 6;
            int columns = raster ? CQ_STUDIO_FORMATS - 6 : 6;
            int j = raster ? i - 6 : i;
            int left = w * j / columns;
            int width = w * (j + 1) / columns - left;
            CqRect box = cq_priv_rect(x + left, y + 41 * raster, width - 3, 36);
            int on = (s->formats & (1u << i)) != 0;
            CqButtonStyle style = i == s->format ? CQ_BUTTON_PRIMARY :
                                                   CQ_BUTTON_SELECTED;
            cq_priv_button(
                s, box, CQ_ACTION_FORMAT, i, on ? CQ_ICON_CHECK : CQ_ICON_NONE,
                list[i].label, on ? style : CQ_BUTTON_SECONDARY,
                cq_priv_tr(s, on ? CQ_MSG_ACTION_REMOVE : CQ_MSG_ACTION_ADD));
        }
        return;
    }
    cq_priv_tabs(s, cq_priv_rect(x, y, w, 36), CQ_ACTION_FORMAT, s->format,
                 list, 6);
    cq_priv_tabs(s, cq_priv_rect(x, y + 41, w, 36), CQ_ACTION_FORMAT, s->format,
                 list + 6, CQ_STUDIO_FORMATS - 6);
}

static void raster_options(CqStudio *s, int x, int y, int w)
{
    int width;
    int height;
    int valid = cq_priv_raster_size(s->drawing, &s->opts, &width, &height);
    char dw[24];
    char dh[24];
    int a = snprintf(dw, sizeof(dw), "%d", width);
    int b = snprintf(dh, sizeof(dh), "%d", height);
    if (a < 0 || (size_t)a >= sizeof dw || b < 0 || (size_t)b >= sizeof dh)
        return;
    CqCanvas *c = &s->canvas;
    const CqTheme *t = c->theme;
    int half = w / 2;
    uint32_t color = valid < 0 ? t->warning : t->text;
    cq_priv_label(c, cq_priv_rect(x, y, 106, 36), CQ_ALIGN_LEFT, CQ_TEXT_BODY,
                  color, cq_priv_tr(s, CQ_MSG_SIZE_WIDTH));
    cq_priv_entry(s, cq_priv_rect(x + half - 130, y, 96, 36),
                  CQ_ACTION_RENDER_WIDTH, dw);
    const int *v = s->opts.v;
    int lock = !v[CQ_RASTER_WIDTH] || !v[CQ_RASTER_HEIGHT];
    cq_priv_button(s, cq_priv_rect(x + half - 21, y, 42, 36),
                   CQ_ACTION_PIXEL_RATIO, 0,
                   lock ? CQ_ICON_LOCK : CQ_ICON_UNLOCK, NULL,
                   lock ? CQ_BUTTON_SELECTED : CQ_BUTTON_SECONDARY,
                   cq_priv_tr(s, CQ_MSG_SIZE_ASPECT));
    cq_priv_label(c, cq_priv_rect(x + half + 32, y, 110, 36), CQ_ALIGN_LEFT,
                  CQ_TEXT_BODY, color, cq_priv_tr(s, CQ_MSG_SIZE_HEIGHT));
    cq_priv_entry(s, cq_priv_rect(x + w - 80, y, 80, 36),
                  CQ_ACTION_RENDER_HEIGHT, dh);
    y += 52;
    if (valid < 0) {
        cq_priv_label(c, cq_priv_rect(x, y, w - 152, 34), CQ_ALIGN_LEFT,
                      CQ_TEXT_LABEL, t->warning,
                      cq_priv_tr(s, CQ_MSG_SIZE_TOO_LARGE));
    } else {
        int scale = (100 * width + s->drawing->width / 2) / s->drawing->width;
        if (!v[CQ_RASTER_WIDTH] && !v[CQ_RASTER_HEIGHT])
            scale = v[CQ_SCALE];
        cq_priv_slider(s, cq_priv_rect(x, y + 5, w - 166, 24), CQ_ACTION_SCALE,
                       0, cq_priv_clamp(scale, 1, 800), 1, 800);
    }
    cq_priv_button(s, cq_priv_rect(x + w - 144, y, 144, 34),
                   CQ_ACTION_VIEW_SCALE, 0, CQ_ICON_ZOOM,
                   cq_priv_tr(s, CQ_MSG_SIZE_ZOOM), CQ_BUTTON_SECONDARY,
                   cq_priv_tr(s, CQ_MSG_SIZE_ZOOM_HINT));
}

static void vector_options(CqStudio *s, int x, int y, int w)
{
    const CqTheme *t = s->canvas.theme;
    const CqTab order[] = {
        {cq_priv_tr(s, CQ_MSG_EXPORT_STACK), CQ_STACKED, CQ_ICON_NONE},
        {cq_priv_tr(s, CQ_MSG_EXPORT_CUTOUTS), CQ_CUTOUT, CQ_ICON_NONE},
        {cq_priv_tr(s, CQ_MSG_EXPORT_BY_COLOR), CQ_BY_COLOR, CQ_ICON_NONE}};
    const int *v = s->opts.v;
    cq_priv_tabs(s, cq_priv_rect(x, y, w, 34), CQ_ACTION_SHAPE_ORDER,
                 v[CQ_GROUP], order, 3);
    if (s->format == 5) {
        const CqTab types[] = {
            {cq_priv_tr(s, CQ_MSG_DXF_SPLINES), CQ_DXF_SPLINE, CQ_ICON_NONE},
            {cq_priv_tr(s, CQ_MSG_DXF_LINES), CQ_DXF_SIMPLE, CQ_ICON_NONE},
            {cq_priv_tr(s, CQ_MSG_DXF_FINE), CQ_DXF_FINE, CQ_ICON_NONE},
            {cq_priv_tr(s, CQ_MSG_DXF_POLYLINES), CQ_DXF_POLYLINE,
             CQ_ICON_NONE}};
        cq_priv_tabs(s, cq_priv_rect(x, y + 46, w, 34), CQ_ACTION_DXF_KIND,
                     v[CQ_DXF_MODE], types, 4);
        return;
    }
    if (s->format < 4) {
        static const CqTab digits[] = {
            {"1", 1, CQ_ICON_NONE}, {"2", 2, CQ_ICON_NONE},
            {"3", 3, CQ_ICON_NONE}, {"4", 4, CQ_ICON_NONE},
            {"5", 5, CQ_ICON_NONE}, {"6", 6, CQ_ICON_NONE}};
        int left = w / 2 + 10;
        cq_priv_label(&s->canvas, cq_priv_rect(x + left, y + 38, w - left, 24),
                      CQ_ALIGN_LEFT, CQ_TEXT_LABEL, t->ink,
                      cq_priv_tr(s, CQ_MSG_EXPORT_DECIMALS));
        cq_priv_tabs(s, cq_priv_rect(x + left, y + 64, w - left, 34),
                     CQ_ACTION_DECIMALS, v[CQ_DECIMALS], digits, 6);
        w = w / 2 - 12;
    }
    cq_priv_toggle(s, cq_priv_rect(x, y + 38, w, 30), CQ_ACTION_SETTING,
                   CQ_STROKE, v[CQ_STROKE],
                   cq_priv_tr(s, CQ_MSG_EXPORT_STROKE));
    if (s->format < 2) {
        cq_priv_toggle(s, cq_priv_rect(x, y + 68, w, 30), CQ_ACTION_SETTING,
                       CQ_ALPHA, v[CQ_ALPHA],
                       cq_priv_tr(s, CQ_MSG_EXPORT_ALPHA));
    } else if (s->format == 2) {
        cq_priv_toggle(s, cq_priv_rect(x, y + 68, w, 30), CQ_ACTION_SETTING,
                       CQ_EPS_FULL, v[CQ_EPS_FULL],
                       cq_priv_tr(s, CQ_MSG_EXPORT_EPS));
    }
}

static void scale_options(CqStudio *s, int x, int y, int w)
{
    char scale[24];
    char dpi[24];
    CqOptions *opts = &s->opts;
    int a = snprintf(scale, sizeof(scale), "%d", opts->v[CQ_SCALE]);
    int b = snprintf(dpi, sizeof(dpi), "%d", opts->v[CQ_DPI]);
    if (a < 0 || (size_t)a >= sizeof scale || b < 0 || (size_t)b >= sizeof dpi)
        return;
    CqCanvas *c = &s->canvas;
    const CqTheme *t = c->theme;
    int half = w / 2;
    cq_priv_label(c, cq_priv_rect(x, y, half - 92, 36), CQ_ALIGN_LEFT,
                  CQ_TEXT_BODY, t->text, cq_priv_tr(s, CQ_MSG_EXPORT_SCALE));
    int custom = s->format >= 6 &&
                 (opts->v[CQ_RASTER_WIDTH] || opts->v[CQ_RASTER_HEIGHT]);
    cq_priv_entry(s, cq_priv_rect(x + half - 102, y, 85, 36),
                  CQ_ACTION_NAME_SCALE,
                  custom ? cq_priv_tr(s, CQ_MSG_EXPORT_PIXELS) : scale);
    cq_priv_label(c, cq_priv_rect(x + half + 10, y, half - 98, 36),
                  CQ_ALIGN_LEFT, CQ_TEXT_BODY, t->text,
                  cq_priv_tr(s, CQ_MSG_EXPORT_RESOLUTION));
    cq_priv_entry(s, cq_priv_rect(x + w - 80, y, 80, 36), CQ_ACTION_NAME_DPI,
                  dpi);
    if (s->format >= 6)
        raster_options(s, x, y + 49, w);
    else
        vector_options(s, x, y + 44, w);
}

void cq_priv_export_modal(CqStudio *s, CqRect r)
{
    static const CqMessage descriptions[] = {
        CQ_MSG_FORMAT_SVG,  CQ_MSG_FORMAT_PDF,  CQ_MSG_FORMAT_EPS,
        CQ_MSG_FORMAT_AI,   CQ_MSG_FORMAT_EMF,  CQ_MSG_FORMAT_DXF,
        CQ_MSG_FORMAT_PNG,  CQ_MSG_FORMAT_JPEG, CQ_MSG_FORMAT_BMP,
        CQ_MSG_FORMAT_TIFF, CQ_MSG_FORMAT_PAM,  CQ_MSG_FORMAT_TGA,
        CQ_MSG_FORMAT_PPM};
    int x = r.x + 25;
    int y = r.y + 68;
    int w = r.w - 50;
    CqCanvas *c = &s->canvas;
    const CqTheme *t = c->theme;
    formats(s, x, y, w);
    int cut = s->format < 6 && s->opts.v[CQ_GROUP] == CQ_STACKED &&
              !cq_priv_can_stack(s->drawing);
    cq_priv_label(c, cq_priv_rect(x, y + 83, w, 25), CQ_ALIGN_LEFT,
                  CQ_TEXT_BODY, cut ? t->warning : t->muted,
                  cut ? cq_priv_tr(s, CQ_MSG_EXPORT_CUTOUT_NOTICE) :
                        cq_priv_tr(s, descriptions[s->format]));
    y += 118;
    int count = cq_priv_formats(s).count;
    cq_priv_label(c, cq_priv_rect(x, y, w, 24), CQ_ALIGN_LEFT, CQ_TEXT_LABEL,
                  t->ink,
                  count > 1 ? cq_priv_tr(s, CQ_MSG_EXPORT_SAME_NAME) :
                              cq_priv_tr(s, CQ_MSG_EXPORT_FILE));
#ifdef __EMSCRIPTEN__
    cq_priv_entry(s, cq_priv_rect(x, y + 29, w, 39), CQ_ACTION_FILE_NAME,
                  s->target);
#else
    cq_priv_entry(s, cq_priv_rect(x, y + 29, w - 49, 39), CQ_ACTION_FILE_NAME,
                  s->target);
    cq_priv_button(s, cq_priv_rect(x + w - 40, y + 29, 40, 39),
                   CQ_ACTION_LOCATE, 0, CQ_ICON_OPEN, NULL, CQ_BUTTON_NEUTRAL,
                   cq_priv_tr(s, CQ_MSG_EXPORT_BROWSE));
#endif
    scale_options(s, x, y + 84, w);
    y = r.y + r.h - 61;
    cq_priv_button(s, cq_priv_rect(x, y, 106, 38), CQ_ACTION_CLOSE, 0,
                   CQ_ICON_NONE, cq_priv_tr(s, CQ_MSG_ACTION_CANCEL),
                   CQ_BUTTON_NEUTRAL, NULL);
    cq_priv_toggle(s, cq_priv_rect(x + 126, y, w - 286, 38),
                   CQ_ACTION_MULTIPLE_FORMATS, 0, s->formats != 0,
                   cq_priv_tr(s, CQ_MSG_EXPORT_MULTIPLE));
    const char *label = cq_priv_tr(s, CQ_MSG_EXPORT_ACTION);
    char button[CQ_TRANSLATION_BYTES + 16];
    if (count > 1) {
        int n = cq_priv_caption(button, sizeof(button),
                                cq_priv_tr(s, CQ_MSG_EXPORT_COUNT), count);
        if (n > 0 && (size_t)n < sizeof(button))
            label = button;
    }
    cq_priv_button(s, cq_priv_rect(x + w - 136, y, 136, 38), CQ_ACTION_ACCEPT,
                   0, CQ_ICON_SAVE, label, CQ_BUTTON_PRIMARY, NULL);
}

static void list_row(CqStudio *s, int i, CqRect r)
{
    const CqTheme *t = s->canvas.theme;
    CqBrowser *b = &s->browser;
    CqEntry item = b->entries[i];
    int hover = cq_priv_item(s, r, CQ_ACTION_FILE_ENTRY, i, NULL);
    uint32_t color = b->active == i ? t->link : t->text;
    if (b->active == i || hover)
        cq_priv_round(&s->canvas, r, 5,
                      b->active == i ? t->select : t->surface);
    cq_priv_icon(&s->canvas, cq_priv_rect(r.x + 6, r.y, 26, r.h),
                 item.directory ? CQ_ICON_FOLDER : CQ_ICON_FILE,
                 item.directory ? t->link : t->muted);
    cq_priv_label(&s->canvas, cq_priv_rect(r.x + 40, r.y, r.w - 67, r.h),
                  CQ_ALIGN_LEFT, CQ_TEXT_BODY, color, b->names + item.name);
    if (item.directory)
        cq_priv_icon(&s->canvas, cq_priv_rect(r.x + r.w - 25, r.y, 20, r.h),
                     CQ_ICON_NEXT, t->muted);
}

static void list_bar(CqCanvas *c, CqRect r, int count, int lines, int offset)
{
    const CqTheme *t = c->theme;
    if (count <= lines)
        return;
    int h = cq_priv_clamp(r.h * lines / count, 10, r.h);
    int y = r.y + offset * (r.h - h) / (count - lines);
    CqRect thumb = cq_priv_rect(r.x + r.w - 7, y, 5, h);
    cq_priv_round(c, thumb, 3, t->stroke);
}

void cq_priv_browser_modal(CqStudio *s, CqRect box)
{
    CqBrowser *b = &s->browser;
    CqCanvas *c = &s->canvas;
    const CqTheme *t = c->theme;
    int x = box.x + 24;
    int y = box.y + 65;
    int w = box.w - 48;
    cq_priv_button(s, cq_priv_rect(x, y, 39, 38), CQ_ACTION_UP_DIR, 0,
                   CQ_ICON_UP, NULL, CQ_BUTTON_NEUTRAL,
                   cq_priv_tr(s, CQ_MSG_BROWSER_PARENT));
    cq_priv_entry(s, cq_priv_rect(x + 49, y, w - 49, 38), CQ_ACTION_PATH_TEXT,
                  s->target);
    y += 49;
    int lines = (box.h - 190) / 33;
    int max = b->count > lines ? b->count - lines : 0;
    b->scroll = cq_priv_clamp(b->scroll, 0, max);
    for (int j = 0; j < lines && j + b->scroll < b->count; ++j)
        list_row(s, j + b->scroll, cq_priv_rect(x, y + j * 33, w - 10, 32));
    if (!b->count)
        cq_priv_label(c, cq_priv_rect(x, y + 40, w, 32), CQ_ALIGN_CENTER,
                      CQ_TEXT_BODY, t->muted,
                      cq_priv_tr(s, CQ_MSG_BROWSER_EMPTY));
    list_bar(c, cq_priv_rect(x, y, w, lines * 33), b->count, lines, b->scroll);
    y = box.y + box.h - 62;
    cq_priv_button(s, cq_priv_rect(x, y, 98, 38), CQ_ACTION_CLOSE, 0,
                   CQ_ICON_NONE, cq_priv_tr(s, CQ_MSG_ACTION_CANCEL),
                   CQ_BUTTON_NEUTRAL, NULL);
    if (b->intent == CQ_BATCH_INPUT) {
        cq_priv_button(s, cq_priv_rect(x + 109, y, 184, 38),
                       CQ_ACTION_ADD_DIRECTORY, 0, CQ_ICON_FOLDER,
                       cq_priv_tr(s, CQ_MSG_BROWSER_ALL), CQ_BUTTON_SECONDARY,
                       NULL);
    } else {
        char text[64];
        int n = cq_priv_caption(
            text, sizeof(text), cq_priv_tr(s, CQ_MSG_BROWSER_COUNT), b->count,
            b->truncated ? cq_priv_tr(s, CQ_MSG_BROWSER_LIMITED) : "");
        if (n > 0)
            cq_priv_label(c, cq_priv_rect(x + 113, y, w - 273, 38),
                          CQ_ALIGN_LEFT, CQ_TEXT_TINY, t->muted, text);
    }
    CqMessage key = b->suggested[0] ? CQ_MSG_ACTION_SAVE : CQ_MSG_FILE_OPEN;
    if (b->intent == CQ_BATCH_FOLDER)
        key = CQ_MSG_ACTION_CHOOSE;
    cq_priv_button(s, cq_priv_rect(x + w - 144, y, 144, 38), CQ_ACTION_ACCEPT,
                   0, CQ_ICON_CHECK, cq_priv_tr(s, key), CQ_BUTTON_PRIMARY,
                   NULL);
}

static void thumbnail(CqCanvas *c, CqRect r, const CqImage *image)
{
    const CqTheme *t = c->theme;
    if (!image) {
        cq_priv_icon(c, r, CQ_ICON_IMAGE, t->faint);
        return;
    }
    int x = r.x + (r.w - image->width) / 2;
    int y = r.y + (r.h - image->height) / 2;
    CqRect box = cq_priv_rect(x, y, image->width, image->height);
    CqRect area = cq_priv_intersect(c->clip, box);
    cq_priv_box(c, cq_priv_inset(box, -1), 2, t->stroke, t->face);
    for (int j = area.y; j < area.y + area.h; ++j) {
        uint32_t *row = c->image->pixels + j * c->image->width;
        for (int i = area.x; i < area.x + area.w; ++i) {
            uint32_t color = image->pixels[(j - y) * image->width + i - x];
            uint32_t bg = ((i - x) / 4 + (j - y) / 4) % 2 ? CQ_CHECKER :
                                                            CQ_WHITE;
            row[i] = cq_priv_blend(bg, color, color >> 24);
        }
    }
}

static const char *batch_status(const CqStudio *s, int result)
{
    switch (result) {
    case CQ_IO:
        return cq_priv_tr(s, CQ_MSG_BATCH_IO);
    case CQ_LIMIT:
        return cq_priv_tr(s, CQ_MSG_BATCH_LIMIT);
    case CQ_FORMAT:
        return cq_priv_tr(s, CQ_MSG_BATCH_FORMAT);
    case CQ_CORRUPT:
        return cq_priv_tr(s, CQ_MSG_BATCH_CORRUPT);
    case CQ_EXISTS:
        return cq_priv_tr(s, CQ_MSG_BATCH_EXISTS);
    default:
        return result > 0 ? cq_priv_tr(s, CQ_MSG_BATCH_PENDING) :
                            cq_priv_status_text(&s->language, result);
    }
}

static void batch_row(CqStudio *s, CqRect r, int index)
{
    const CqBatchItem *item = &s->batch.items[index];
    int result = item->result;
    CqCanvas *c = &s->canvas;
    const CqTheme *t = c->theme;
    CqRect row = cq_priv_rect(r.x, r.y, r.w - 33, r.h);
    int hover = cq_priv_item(s, row, CQ_ACTION_MARK_FILE, index,
                             cq_priv_tr(s, CQ_MSG_BATCH_MARK));
    if (item->marked || hover)
        cq_priv_round(c, row, 6, item->marked ? t->select : t->surface);
    CqRect check = cq_priv_rect(r.x + 5, r.y + (r.h - 18) / 2, 18, 18);
    cq_priv_check(c, check, hover, item->marked);
    thumbnail(c, cq_priv_rect(r.x + 30, r.y, 30, r.h), item->preview);
    cq_priv_label(c, cq_priv_rect(r.x + 68, r.y, r.w / 2 - 68, r.h),
                  CQ_ALIGN_LEFT, CQ_TEXT_BODY, t->text,
                  cq_priv_basename(item->path));
    if (item->width) {
        char size[32];
        int n = snprintf(size, sizeof(size), "%d × %d", item->width,
                         item->height);
        if (n > 0) {
            CqRect dimensions = cq_priv_rect(r.x + r.w / 2, r.y, 94, r.h);
            cq_priv_label(c, dimensions, CQ_ALIGN_RIGHT, CQ_TEXT_TINY, t->muted,
                          size);
        }
    }
    if (result > 0 && item->preview_status < 0)
        result = item->preview_status;
    uint32_t color = result > 0 ? t->muted : (result ? t->warning : t->ink);
    CqRect label = cq_priv_rect(r.x + r.w / 2 + 98, r.y, r.w / 2 - 141, r.h);
    cq_priv_label(c, label, CQ_ALIGN_RIGHT, CQ_TEXT_TINY, color,
                  batch_status(s, result));
    cq_priv_button(s, cq_priv_rect(r.x + r.w - 31, r.y, 29, r.h),
                   CQ_ACTION_REMOVE_FILE, index, CQ_ICON_CLOSE, NULL,
                   CQ_BUTTON_PLAIN, cq_priv_tr(s, CQ_MSG_BATCH_REMOVE));
}

static void batch_toolbar(CqStudio *s, int x, int y, int w)
{
    CqBatch *b = &s->batch;
    cq_priv_button(s, cq_priv_rect(x, y, 194, 36), CQ_ACTION_BROWSE,
                   CQ_BATCH_INPUT, CQ_ICON_PLUS,
                   cq_priv_tr(s, CQ_MSG_BATCH_ADD), CQ_BUTTON_NEUTRAL, NULL);
    CqMessage title = b->marked && b->marked == b->count ?
                          CQ_MSG_BATCH_CLEAR_SELECTION :
                          CQ_MSG_BATCH_SELECT_ALL;
    cq_priv_button(s, cq_priv_rect(x + 204, y, 135, 36), CQ_ACTION_MARK_ALL, 0,
                   CQ_ICON_NONE, cq_priv_tr(s, title),
                   b->count ? CQ_BUTTON_PLAIN : CQ_BUTTON_DISABLED, "Ctrl+A");
    char text[32];
    int n = cq_priv_caption(text, sizeof(text),
                            cq_priv_tr(s, CQ_MSG_BATCH_REMOVE_COUNT),
                            b->marked);
    if (n > 0)
        cq_priv_button(s, cq_priv_rect(x + 350, y, 133, 36),
                       CQ_ACTION_REMOVE_MARKED, 0, CQ_ICON_NONE, text,
                       b->marked ? CQ_BUTTON_SELECTED : CQ_BUTTON_DISABLED,
                       cq_priv_tr(s, CQ_MSG_KEY_DELETE));
    cq_priv_button(s, cq_priv_rect(x + w - 108, y, 108, 36),
                   CQ_ACTION_CLEAR_LIST, 0, CQ_ICON_TRASH,
                   cq_priv_tr(s, CQ_MSG_ACTION_CLEAR),
                   b->count ? CQ_BUTTON_PLAIN : CQ_BUTTON_DISABLED, NULL);
}

void cq_priv_batch_modal(CqStudio *s, CqRect box)
{
    CqBatch *b = &s->batch;
    CqCanvas *c = &s->canvas;
    const CqTheme *t = c->theme;
    int x = box.x + 24;
    int y = box.y + 62;
    int w = box.w - 48;
    batch_toolbar(s, x, y, w);
    y += 48;
    int lines = (box.h - 356) / 32;
    int max = b->count > lines ? b->count - lines : 0;
    b->scroll = cq_priv_clamp(b->scroll, 0, max);
    cq_priv_batch_preview(s, lines);
    for (int j = 0; j < lines && j + b->scroll < b->count; ++j)
        batch_row(s, cq_priv_rect(x, y + j * 32, w - 9, 31), j + b->scroll);
    if (!b->count)
        cq_priv_label(c, cq_priv_rect(x, y + 26, w, 32), CQ_ALIGN_CENTER,
                      CQ_TEXT_PARAGRAPH, t->muted,
                      cq_priv_tr(s, CQ_MSG_BATCH_DROP));
    list_bar(c, cq_priv_rect(x, y, w, lines * 32), b->count, lines, b->scroll);
    y = box.y + box.h - 237;
    cq_priv_fill(c, cq_priv_rect(x, y, w, 1), t->border);
    char summary[160];
    int n = cq_priv_caption(summary, sizeof(summary),
                            cq_priv_tr(s, CQ_MSG_BATCH_SUMMARY), b->count,
                            b->completed, b->errors);
    if (n > 0) {
        const char *label = summary;
        if (s->hover >= 0 && s->hits[s->hover].action == CQ_ACTION_MARK_FILE)
            label = b->items[s->hits[s->hover].value].path;
        cq_priv_label(c, cq_priv_rect(x, y + 4, w - 200, 26), CQ_ALIGN_LEFT,
                      CQ_TEXT_TINY, t->muted, label);
    }
    cq_priv_toggle(s, cq_priv_rect(x + w - 182, y + 3, 182, 28),
                   CQ_ACTION_MULTIPLE_FORMATS, 0, s->formats != 0,
                   cq_priv_tr(s, CQ_MSG_EXPORT_MULTIPLE));
    formats(s, x, y + 34, w);
#ifdef __EMSCRIPTEN__
    cq_priv_label(c, cq_priv_rect(x, y + 123, w, 37), CQ_ALIGN_LEFT,
                  CQ_TEXT_BODY, t->muted, cq_priv_tr(s, CQ_MSG_BATCH_DOWNLOAD));
#else
    CqRect folder = cq_priv_rect(x, y + 123, w - 51, 37);
    cq_priv_recess(c, folder, 0);
    cq_priv_label(c, cq_priv_inset(folder, 8), CQ_ALIGN_LEFT, CQ_TEXT_BODY,
                  t->text, b->destination);
    cq_priv_button(s, cq_priv_rect(x + w - 42, folder.y, 42, 37),
                   CQ_ACTION_BROWSE, CQ_BATCH_FOLDER, CQ_ICON_OPEN, NULL,
                   CQ_BUTTON_SECONDARY, cq_priv_tr(s, CQ_MSG_BATCH_FOLDER));
#endif
    y = box.y + box.h - 60;
    cq_priv_button(s, cq_priv_rect(x, y, 98, 38), CQ_ACTION_CLOSE, 0,
                   CQ_ICON_NONE, cq_priv_tr(s, CQ_MSG_ACTION_CLOSE),
                   CQ_BUTTON_NEUTRAL, NULL);
    cq_priv_toggle(s, cq_priv_rect(x + 122, y, w - 326, 38),
                   CQ_ACTION_SHRINK_BATCH, 0, b->shrink,
                   cq_priv_tr(s, CQ_MSG_BATCH_SHRINK));
    cq_priv_button(s, cq_priv_rect(x + w - 177, y, 177, 38),
                   CQ_ACTION_START_BATCH, 0, CQ_ICON_RUN,
                   cq_priv_tr(s, CQ_MSG_BATCH_RUN),
                   b->count ? CQ_BUTTON_PRIMARY : CQ_BUTTON_DISABLED, NULL);
}
