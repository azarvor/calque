#include "ui.h"

#include <assert.h>

typedef struct CqLineItem {
    CqAction action;
    int value;
    CqIcon icon;
    const char *name;
    const char *key;
} CqLineItem;

static CqRect dialog(CqStudio *s, int width, int height, const char *title)
{
    CqCanvas *c = &s->canvas;
    int x = (c->image->width - width) / 2;
    int y = (c->image->height - height) / 2;
    CqRect box = cq_priv_rect(x, y, width, height);
    cq_priv_shadow(c, box, 7, 22, 107);
    cq_priv_window(c, box, title);
    if (!s->work && !s->batch.running)
        cq_priv_button(s, cq_priv_rect(x + width - 37, y + 7, 29, 29),
                       CQ_ACTION_CLOSE, 0, CQ_ICON_CLOSE, NULL,
                       CQ_BUTTON_CLOSE_BUTTON,
                       cq_priv_tr(s, CQ_MSG_ACTION_CLOSE_HINT));
    return box;
}

static void item(CqStudio *s, CqRect r, CqLineItem action)
{
    CqCanvas *c = &s->canvas;
    const CqTheme *t = c->theme;
    int hover = cq_priv_item(s, r, action.action, action.value, NULL);
    if (hover)
        cq_priv_box(c, r, 2, t->stroke, t->select);
    cq_priv_icon(c, cq_priv_rect(r.x + 7, r.y, 26, r.h), action.icon, t->link);
    int w = r.w - (action.key ? 137 : 55);
    cq_priv_label(c, cq_priv_rect(r.x + 43, r.y, w, r.h), CQ_ALIGN_LEFT,
                  CQ_TEXT_BODY, t->ink, action.name);
    if (action.key)
        cq_priv_label(c, cq_priv_rect(r.x + r.w - 92, r.y, 80, r.h),
                      CQ_ALIGN_RIGHT, CQ_TEXT_TINY, t->muted, action.key);
}

static void menu(CqStudio *s)
{
    const CqTheme *t = s->canvas.theme;
    const CqLineItem actions[] = {
        {CQ_ACTION_OPEN, 0, CQ_ICON_OPEN, cq_priv_tr(s, CQ_MSG_FILE_OPEN_IMAGE),
         "Ctrl+O"},
        {CQ_ACTION_PASTE, 0, CQ_ICON_PASTE, cq_priv_tr(s, CQ_MSG_FILE_PASTE),
         "Ctrl+V"},
        {CQ_ACTION_DEMO, 0, CQ_ICON_MAGIC, cq_priv_tr(s, CQ_MSG_FILE_EXAMPLE),
         "Ctrl+D"},
        {CQ_ACTION_IMAGE_SIZE, 0, CQ_ICON_SIZE,
         cq_priv_tr(s, CQ_MSG_IMAGE_TRANSFORM), NULL},
        {CQ_ACTION_BROWSE, CQ_SAVE_SOURCE, CQ_ICON_IMAGE,
         cq_priv_tr(s, CQ_MSG_FILE_SAVE_SOURCE), NULL},
        {CQ_ACTION_BROWSE, CQ_SAVE_LABELS, CQ_ICON_LAYERS,
         cq_priv_tr(s, CQ_MSG_FILE_SAVE_REGIONS), NULL},
        {CQ_ACTION_BROWSE, CQ_IMPORT_LABELS, CQ_ICON_EDIT,
         cq_priv_tr(s, CQ_MSG_FILE_IMPORT_REGIONS), NULL},
        {CQ_ACTION_REVERT_EDITS, 0, CQ_ICON_UNDO,
         cq_priv_tr(s, CQ_MSG_FILE_RESTORE_REGIONS), NULL},
        {CQ_ACTION_COPY, 0, CQ_ICON_COPY, cq_priv_tr(s, CQ_MSG_FILE_COPY),
         "Ctrl+C"},
        {CQ_ACTION_BATCH_LIST, 0, CQ_ICON_BATCH,
         cq_priv_tr(s, CQ_MSG_BATCH_TITLE), "Ctrl+B"}};
    int can_revert = s->history.position || s->history.dropped;
    int count = cq_priv_clamp(s->recent_count, 0, can_revert ? 1 : 2);
    int height = 423 + 34 * can_revert + 31 * count;
    CqRect r = dialog(s, 428, height, cq_priv_tr(s, CQ_MSG_FILE_TITLE));
    int y = r.y + 58;
    for (size_t i = 0; i < sizeof(actions) / sizeof(*actions); ++i) {
        if (!can_revert && actions[i].action == CQ_ACTION_REVERT_EDITS)
            continue;
        item(s, cq_priv_rect(r.x + 15, y, r.w - 30, 34), actions[i]);
        y += 34;
    }
    cq_priv_fill(&s->canvas, cq_priv_rect(r.x + 24, y + 3, r.w - 48, 1),
                 t->border);
    cq_priv_button(s, cq_priv_rect(r.x + 15, y + 8, r.w - 30, 30),
                   CQ_ACTION_HISTORY_MENU, CQ_LAST_FILES, CQ_ICON_CLOCK,
                   cq_priv_tr(s, CQ_MSG_FILE_RECENT), CQ_BUTTON_SECONDARY,
                   NULL);
    y += 41;
    for (int i = 0; i < count; ++i) {
        CqLineItem line = {CQ_ACTION_RECENT, i, CQ_ICON_CLOCK,
                           cq_priv_basename(s->recent[i]), NULL};
        item(s, cq_priv_rect(r.x + 15, y + i * 31, r.w - 30, 31), line);
    }
}

static void settings(CqStudio *s)
{
    const CqLineItem actions[] = {
        {CQ_ACTION_BROWSE, CQ_LOAD_SETTINGS, CQ_ICON_OPEN,
         cq_priv_tr(s, CQ_MSG_PRESET_LOAD), NULL},
        {CQ_ACTION_BROWSE, CQ_SAVE_SETTINGS, CQ_ICON_SAVE,
         cq_priv_tr(s, CQ_MSG_PRESET_SAVE), NULL},
        {CQ_ACTION_BROWSE, CQ_LOAD_PALETTE, CQ_ICON_PALETTE,
         cq_priv_tr(s, CQ_MSG_PALETTE_LOAD), NULL},
        {CQ_ACTION_BROWSE, CQ_SAVE_PALETTE, CQ_ICON_COLOR,
         cq_priv_tr(s, CQ_MSG_PALETTE_SAVE), NULL},
        {CQ_ACTION_HISTORY_MENU, CQ_LAST_PRESETS, CQ_ICON_CLOCK,
         cq_priv_tr(s, CQ_MSG_PRESET_RECENT), NULL},
        {CQ_ACTION_HISTORY_MENU, CQ_FAVORITES, CQ_ICON_STAR,
         cq_priv_tr(s, CQ_MSG_PRESET_FAVORITES), NULL}};
    CqRect r = dialog(s, 390, 318, cq_priv_tr(s, CQ_MSG_PRESET_TITLE));
    int y = r.y + 60;
    for (size_t i = 0; i < sizeof(actions) / sizeof(*actions); ++i) {
        item(s, cq_priv_rect(r.x + 15, y, r.w - 30, 39), actions[i]);
        y += 39;
    }
}

static void help(CqStudio *s)
{
    const struct {
        const char *keys;
        const char *label;
    } shortcuts[] = {
        {"Ctrl+O   /   Ctrl+V", cq_priv_tr(s, CQ_MSG_HELP_OPEN)},
        {"Ctrl+E   /   Ctrl+S", cq_priv_tr(s, CQ_MSG_HELP_EXPORT)},
        {"2   3   4   5   6", cq_priv_tr(s, CQ_MSG_HELP_VIEWS)},
        {cq_priv_tr(s, CQ_MSG_HELP_ZOOM_KEYS), cq_priv_tr(s, CQ_MSG_HELP_ZOOM)},
        {cq_priv_tr(s, CQ_MSG_HELP_PAN_KEYS), cq_priv_tr(s, CQ_MSG_HELP_PAN)},
        {cq_priv_tr(s, CQ_MSG_HELP_CROP_KEYS), cq_priv_tr(s, CQ_MSG_HELP_CROP)},
        {cq_priv_tr(s, CQ_MSG_HELP_PICK_KEYS), cq_priv_tr(s, CQ_MSG_HELP_PICK)},
        {"B   G   E   W   D", cq_priv_tr(s, CQ_MSG_HELP_TOOLS)},
        {"M", cq_priv_tr(s, CQ_MSG_HELP_HIDE)},
        {cq_priv_tr(s, CQ_MSG_HELP_BRUSH_KEYS),
         cq_priv_tr(s, CQ_MSG_HELP_BRUSH)},
        {"Ctrl+Z   /   Ctrl+Y", cq_priv_tr(s, CQ_MSG_HELP_UNDO)},
        {"P   N   K   R", cq_priv_tr(s, CQ_MSG_HELP_OVERLAYS)},
        {"Ctrl+T", cq_priv_tr(s, CQ_MSG_HELP_THEME)},
        {cq_priv_tr(s, CQ_MSG_HELP_RUN_KEYS), cq_priv_tr(s, CQ_MSG_HELP_RUN)}};
    CqRect r = dialog(s, 620, 509, cq_priv_tr(s, CQ_MSG_HELP_TITLE));
    int x = r.x + 25;
    int y = r.y + 62;
    CqCanvas *c = &s->canvas;
    const CqTheme *t = c->theme;
    for (size_t i = 0; i < sizeof(shortcuts) / sizeof(*shortcuts); ++i) {
        cq_priv_label(c, cq_priv_rect(x, y, 168, 29), CQ_ALIGN_LEFT,
                      CQ_TEXT_LABEL, t->link, shortcuts[i].keys);
        cq_priv_label(c, cq_priv_rect(x + 176, y, 398, 29), CQ_ALIGN_LEFT,
                      CQ_TEXT_BODY, t->text, shortcuts[i].label);
        y += 27;
    }
    cq_priv_fill(c, cq_priv_rect(x, y + 8, r.w - 50, 1), t->border);
    cq_priv_label(c, cq_priv_rect(x, y + 19, 334, 28), CQ_ALIGN_LEFT,
                  CQ_TEXT_BODY, t->muted, cq_priv_tr(s, CQ_MSG_HELP_EXAMPLE));
    cq_priv_button(s, cq_priv_rect(x + 352, y + 15, 218, 36), CQ_ACTION_HELP, 1,
                   CQ_ICON_MAGIC, cq_priv_tr(s, CQ_MSG_ADVICE_TITLE),
                   s->drawing ? CQ_BUTTON_SECONDARY : CQ_BUTTON_DISABLED,
                   cq_priv_tr(s, CQ_MSG_ADVICE_HINT));
}

static void advice(CqStudio *s)
{
    const struct {
        const char *issue;
        const char *label;
        CqIcon icon;
        int choice;
    } rows[] = {
        {cq_priv_tr(s, CQ_MSG_ADVICE_FRINGES),
         cq_priv_tr(s, CQ_MSG_ADVICE_SMOOTH), CQ_ICON_MAGIC, CQ_LOGO_PALETTE},
        {cq_priv_tr(s, CQ_MSG_ADVICE_QUALITY), NULL, CQ_ICON_NONE,
         CQ_HIGH_QUALITY},
        {cq_priv_tr(s, CQ_MSG_ADVICE_TOO_MANY),
         cq_priv_tr(s, CQ_MSG_PALETTE_COMPARE), CQ_ICON_PALETTE,
         CQ_LIMIT_COLORS},
        {cq_priv_tr(s, CQ_MSG_ADVICE_MISSING),
         cq_priv_tr(s, CQ_MSG_PALETTE_FREE), CQ_ICON_COLOR, CQ_FREE_COLORS},
        {cq_priv_tr(s, CQ_MSG_ADVICE_BLEED), cq_priv_tr(s, CQ_MSG_ADVICE_PAINT),
         CQ_ICON_PAINT, CQ_FIX_REGIONS},
        {cq_priv_tr(s, CQ_MSG_ADVICE_TYPE),
         cq_priv_tr(s, CQ_MSG_ADVICE_CHOOSE_TYPE), CQ_ICON_IMAGE,
         CQ_REVIEW_SOURCE},
        {cq_priv_tr(s, CQ_MSG_ADVICE_BACKGROUND),
         cq_priv_tr(s, CQ_MSG_ADVICE_PICK_BACKGROUND), CQ_ICON_CLEAR,
         CQ_CLEAR_BACKGROUND}};
    const CqTab quality[] = {
        {cq_priv_tr(s, CQ_MSG_QUALITY_HIGH), CQ_HIGH_QUALITY, CQ_ICON_NONE},
        {cq_priv_tr(s, CQ_MSG_QUALITY_MEDIUM), CQ_MEDIUM_QUALITY, CQ_ICON_NONE},
        {cq_priv_tr(s, CQ_MSG_QUALITY_LOW), CQ_LOW_QUALITY, CQ_ICON_NONE}};
    CqRect r = dialog(s, 680, 480, cq_priv_tr(s, CQ_MSG_ADVICE_TITLE));
    int x = r.x + 24;
    int y = r.y + 61;
    CqCanvas *c = &s->canvas;
    const CqTheme *t = c->theme;
    for (size_t i = 0; i < sizeof(rows) / sizeof(rows[0]); ++i) {
        CqRect button = cq_priv_rect(x + 385, y + 5, 247, 36);
        cq_priv_label(c, cq_priv_rect(x, y, 375, 46), CQ_ALIGN_LEFT,
                      CQ_TEXT_BODY, t->ink, rows[i].issue);
        if (rows[i].label) {
            cq_priv_button(s, button, CQ_ACTION_ADVISE, rows[i].choice,
                           rows[i].icon, rows[i].label, CQ_BUTTON_SECONDARY,
                           NULL);
        } else {
            int current = s->opts.v[CQ_QUALITY];
            if (current == CQ_AUTO || s->opts.v[CQ_ADVANCED])
                current = s->drawing->analysis.quality;
            cq_priv_tabs(s, button, CQ_ACTION_ADVISE, CQ_HIGH_QUALITY + current,
                         quality, 3);
        }
        y += 50;
    }
    cq_priv_fill(c, cq_priv_rect(x, y + 5, r.w - 48, 1), t->border);
    cq_priv_button(s, cq_priv_rect(x - 8, y + 15, 135, 36), CQ_ACTION_HELP, 0,
                   CQ_ICON_BACK, cq_priv_tr(s, CQ_MSG_HELP_SHORTCUTS),
                   CQ_BUTTON_PLAIN, cq_priv_tr(s, CQ_MSG_HELP_BACK));
    cq_priv_label(c, cq_priv_rect(x + 132, y + 15, 500, 36), CQ_ALIGN_RIGHT,
                  CQ_TEXT_BODY, t->muted, cq_priv_tr(s, CQ_MSG_ADVICE_APPLY));
}

static void dimensions(CqStudio *s)
{
    CqRect r = dialog(s, 460, 360, cq_priv_tr(s, CQ_MSG_IMAGE_SIZE));
    int x = r.x + 25;
    int y = r.y + 67;
    CqCanvas *c = &s->canvas;
    const CqTheme *t = c->theme;
    char w[16];
    char h[16];
    int a = snprintf(w, sizeof(w), "%d", s->target_w);
    int b = snprintf(h, sizeof(h), "%d", s->target_h);
    if (a <= 0 || (size_t)a >= sizeof w || b <= 0 || (size_t)b >= sizeof h)
        return;
    cq_priv_label(c, cq_priv_rect(x, y, 165, 25), CQ_ALIGN_LEFT, CQ_TEXT_LABEL,
                  t->text, cq_priv_tr(s, CQ_MSG_SIZE_WIDTH));
    cq_priv_label(c, cq_priv_rect(x + 238, y, 165, 25), CQ_ALIGN_LEFT,
                  CQ_TEXT_LABEL, t->text, cq_priv_tr(s, CQ_MSG_SIZE_HEIGHT));
    cq_priv_entry(s, cq_priv_rect(x, y + 31, 172, 38), CQ_ACTION_WIDTH, w);
    cq_priv_button(s, cq_priv_rect(x + 184, y + 31, 42, 38), CQ_ACTION_RATIO, 0,
                   s->aspect ? CQ_ICON_LOCK : CQ_ICON_UNLOCK, NULL,
                   s->aspect ? CQ_BUTTON_SELECTED : CQ_BUTTON_SECONDARY,
                   cq_priv_tr(s, CQ_MSG_SIZE_ASPECT));
    cq_priv_entry(s, cq_priv_rect(x + 238, y + 31, 172, 38), CQ_ACTION_HEIGHT,
                  h);
    y += 92;
    cq_priv_button(s, cq_priv_rect(x, y, 199, 38), CQ_ACTION_ROTATE, 3,
                   CQ_ICON_UNDO, cq_priv_tr(s, CQ_MSG_IMAGE_LEFT),
                   CQ_BUTTON_NEUTRAL, NULL);
    cq_priv_button(s, cq_priv_rect(x + 211, y, 199, 38), CQ_ACTION_ROTATE, 1,
                   CQ_ICON_REDO, cq_priv_tr(s, CQ_MSG_IMAGE_RIGHT),
                   CQ_BUTTON_NEUTRAL, NULL);
    cq_priv_button(s, cq_priv_rect(x, y + 56, 410, 38), CQ_ACTION_RESTORE, 0,
                   CQ_ICON_RESET, cq_priv_tr(s, CQ_MSG_IMAGE_RESTORE),
                   s->original ? CQ_BUTTON_SECONDARY : CQ_BUTTON_DISABLED,
                   NULL);
    cq_priv_button(s, cq_priv_rect(x, y + 139, 110, 38), CQ_ACTION_CLOSE, 0,
                   CQ_ICON_NONE, cq_priv_tr(s, CQ_MSG_ACTION_CANCEL),
                   CQ_BUTTON_NEUTRAL, NULL);
    cq_priv_button(s, cq_priv_rect(x + 245, y + 139, 165, 38),
                   CQ_ACTION_APPLY_SIZE, 0, CQ_ICON_SIZE,
                   cq_priv_tr(s, CQ_MSG_IMAGE_RESIZE), CQ_BUTTON_PRIMARY, NULL);
}

static void large_image(CqStudio *s)
{
    const CqTheme *t = s->canvas.theme;
    const CqImage *src = s->candidate;
    assert(src && src->width > 0 && src->height > 0);
    int step = cq_priv_shrink_factor(src);
    assert(step >= 2 && step <= 4);
    int w = (src->width + step - 1) / step;
    int h = (src->height + step - 1) / step;
    CqRect box = dialog(s, 542, 230, cq_priv_tr(s, CQ_MSG_IMAGE_WORKING_SIZE));
    int x = box.x + 25;
    int y = box.y + 61;
    char line[120];
    int n = snprintf(line, sizeof(line), "%d × %d px    →    %d × %d px",
                     src->width, src->height, w, h);
    if (n > 0)
        cq_priv_label(&s->canvas, cq_priv_rect(x, y, 489, 29), CQ_ALIGN_LEFT,
                      CQ_TEXT_LABEL, t->ink, line);
    cq_priv_label(&s->canvas, cq_priv_rect(x, y + 34, 489, 23), CQ_ALIGN_LEFT,
                  CQ_TEXT_BODY, t->text,
                  cq_priv_tr(s, CQ_MSG_IMAGE_SHRINK_NOTICE));
    cq_priv_label(&s->canvas, cq_priv_rect(x, y + 59, 489, 23), CQ_ALIGN_LEFT,
                  CQ_TEXT_BODY, t->muted,
                  cq_priv_tr(s, CQ_MSG_IMAGE_SHRINK_RESTORE));
    y = box.y + box.h - 62;
    cq_priv_button(s, cq_priv_rect(x, y, 102, 38), CQ_ACTION_CLOSE, 0,
                   CQ_ICON_NONE, cq_priv_tr(s, CQ_MSG_ACTION_CANCEL),
                   CQ_BUTTON_NEUTRAL, NULL);
    cq_priv_button(s, cq_priv_rect(x + 156, y, 178, 38), CQ_ACTION_PROCESS_SIZE,
                   0, CQ_ICON_NONE, cq_priv_tr(s, CQ_MSG_IMAGE_KEEP_SIZE),
                   CQ_BUTTON_SECONDARY, NULL);
    cq_priv_button(s, cq_priv_rect(x + 347, y, 144, 38), CQ_ACTION_PROCESS_SIZE,
                   1, CQ_ICON_SIZE, cq_priv_tr(s, CQ_MSG_IMAGE_SHRINK),
                   CQ_BUTTON_PRIMARY, NULL);
}

static void notification(CqStudio *s)
{
    const CqTheme *t = s->canvas.theme;
    int confirm = s->modal == CQ_CONFIRM_MODAL;
    int replace = confirm && s->confirm == CQ_ACTION_ACCEPT &&
                  s->confirm_value == 1;
    int count = replace ? s->pending_files.count : 0;
    CqRect r = dialog(s, 488, 190 + count * 24,
                      confirm ? cq_priv_tr(s, CQ_MSG_CONFIRM_TITLE) :
                                cq_priv_tr(s, CQ_MSG_ERROR_TITLE));
    cq_priv_label(&s->canvas, cq_priv_rect(r.x + 25, r.y + 64, r.w - 50, 35),
                  CQ_ALIGN_LEFT, CQ_TEXT_PARAGRAPH, t->text, s->message);
    for (int i = 0; i < count; ++i) {
        CqRect row = cq_priv_rect(r.x + 25, r.y + 102 + i * 24, r.w - 50, 24);
        cq_priv_label(&s->canvas, row, CQ_ALIGN_LEFT, CQ_TEXT_LABEL, t->ink,
                      cq_priv_basename(s->pending_files.path[i]));
    }
    int y = r.y + r.h - 63;
    if (confirm)
        cq_priv_button(s, cq_priv_rect(r.x + 25, y, 103, 39), CQ_ACTION_CLOSE,
                       0, CQ_ICON_NONE, cq_priv_tr(s, CQ_MSG_ACTION_CANCEL),
                       CQ_BUTTON_NEUTRAL, NULL);
    cq_priv_button(
        s, cq_priv_rect(r.x + r.w - 158, y, 133, 39),
        confirm ? CQ_ACTION_PROCEED : CQ_ACTION_CLOSE, 0, CQ_ICON_NONE,
        cq_priv_tr(s, confirm ? CQ_MSG_ACTION_CONTINUE : CQ_MSG_ACTION_CLOSE),
        confirm ? CQ_BUTTON_CAUTION : CQ_BUTTON_PRIMARY, NULL);
}

static void progress(CqStudio *s)
{
    static const CqMessage steps[] = {
        CQ_MSG_STATUS_DONE,   CQ_MSG_STAGE_PREPARE,    CQ_MSG_STAGE_ANALYZE,
        CQ_MSG_STAGE_PALETTE, CQ_MSG_STAGE_DENOISE,    CQ_MSG_STAGE_SPLIT,
        CQ_MSG_STAGE_MERGE,   CQ_MSG_STAGE_CONTOURS,   CQ_MSG_STAGE_FRINGES,
        CQ_MSG_STAGE_COLORS,  CQ_MSG_STAGE_BOUNDARIES, CQ_MSG_STAGE_CURVES};
    CqCanvas *c = &s->canvas;
    const CqTheme *t = c->theme;
    CqRect r = dialog(s, 438, 202, cq_priv_tr(s, CQ_MSG_STAGE_TITLE));
    int x = r.x + 25;
    int y = r.y + 63;
    int w = r.w - 50;
    int value = s->progress;
    if (s->batch.running)
        value = (100 * s->batch.index + value) / s->batch.count;
    assert(value >= 0 && value <= 100);
    assert((unsigned)s->stage <= CQ_STAGE_FITTING);
    cq_priv_label(c, cq_priv_rect(x, y, w - 66, 26), CQ_ALIGN_LEFT,
                  CQ_TEXT_BODY, t->text, cq_priv_tr(s, steps[s->stage]));
    char text[64];
    int n = cq_priv_caption(text, sizeof(text),
                            cq_priv_tr(s, CQ_MSG_STAGE_PERCENT), value);
    if (n > 0)
        cq_priv_label(c, cq_priv_rect(x + w - 64, y, 64, 26), CQ_ALIGN_RIGHT,
                      CQ_TEXT_LABEL, t->link, text);
    cq_priv_round(c, cq_priv_rect(x, y + 39, w, 8), 4, t->field);
    cq_priv_round(c, cq_priv_rect(x, y + 39, w * value / 100, 8), 4, t->accent);
    cq_priv_button(s, cq_priv_rect(x + w - 124, y + 72, 124, 39),
                   CQ_ACTION_CANCEL, 0, CQ_ICON_CLOSE,
                   cq_priv_tr(s, CQ_MSG_ACTION_CANCEL), CQ_BUTTON_NEUTRAL,
                   NULL);
    if (s->batch.running) {
        n = cq_priv_caption(text, sizeof(text),
                            cq_priv_tr(s, CQ_MSG_STAGE_FILE),
                            s->batch.index + 1, s->batch.count);
        if (n > 0)
            cq_priv_label(c, cq_priv_rect(x, y + 72, 210, 39), CQ_ALIGN_LEFT,
                          CQ_TEXT_BODY, t->text, text);
    }
}

static const char *file_title(const CqStudio *s, CqIntent intent)
{
    static const CqMessage titles[] = {
        CQ_MSG_FILE_OPEN_IMAGE,       CQ_MSG_EXPORT_TITLE,
        CQ_MSG_FILE_SAVE_ORIGINAL,    CQ_MSG_FILE_SAVE_REGIONS,
        CQ_MSG_PALETTE_SAVE,          CQ_MSG_PALETTE_LOAD,
        CQ_MSG_PRESET_SAVE_AS,        CQ_MSG_PRESET_LOAD,
        CQ_MSG_BATCH_ADD_TO,          CQ_MSG_BROWSER_CHOOSE_FOLDER,
        CQ_MSG_FILE_IMPORT_MAP,       CQ_MSG_PRESET_SAVE_FAVORITES,
        CQ_MSG_PRESET_LOAD_FAVORITES, CQ_MSG_LANGUAGE_LOAD};
    return cq_priv_tr(s, titles[intent]);
}

static void language_dialog(CqStudio *s)
{
    CqCanvas *c = &s->canvas;
    const CqTheme *t = c->theme;
    int rows = cq_priv_clamp(s->language_count, 0, CQ_LANGUAGES_PER_PAGE);
    int base = s->language_page * CQ_LANGUAGES_PER_PAGE;
    CqRect r = dialog(s, 450, 292 + 44 * rows,
                      cq_priv_tr(s, CQ_MSG_LANGUAGE_TITLE));
    int x = r.x + 24;
    int w = r.w - 48;
    int en = !s->language.count;
    cq_priv_label(c, cq_priv_rect(x, r.y + 55, w, 24), CQ_ALIGN_LEFT,
                  CQ_TEXT_BODY, t->text, cq_priv_tr(s, CQ_MSG_LANGUAGE_HINT));
    cq_priv_button(s, cq_priv_rect(x, r.y + 94, w, 40),
                   CQ_ACTION_RESET_LANGUAGE, 0,
                   en ? CQ_ICON_CHECK : CQ_ICON_NONE,
                   cq_priv_tr(s, CQ_MSG_LANGUAGE_ENGLISH),
                   en ? CQ_BUTTON_SELECTED : CQ_BUTTON_SECONDARY, NULL);
    for (int i = 0; i < rows && base + i < s->language_count; ++i) {
        const CqLanguageItem *item = &s->languages[base + i];
        int active = cq_priv_equal(s->language_path, item->code);
        cq_priv_button(s, cq_priv_rect(x, r.y + 138 + 44 * i, w, 40),
                       CQ_ACTION_CHOOSE_LANGUAGE, base + i,
                       active ? CQ_ICON_CHECK : CQ_ICON_NONE, item->name,
                       active ? CQ_BUTTON_SELECTED : CQ_BUTTON_SECONDARY,
                       item->code);
    }
    int y = r.y + 148 + rows * 44;
    cq_priv_button(s, cq_priv_rect(x, y, w, 40), CQ_ACTION_BROWSE,
                   CQ_LOAD_LANGUAGE, CQ_ICON_OPEN,
                   cq_priv_tr(s, CQ_MSG_LANGUAGE_LOAD), CQ_BUTTON_NEUTRAL,
                   NULL);
    cq_priv_fill(c, cq_priv_rect(x, y + 60, w, 1), t->border);
    if (s->language_count > rows) {
        cq_priv_button(s, cq_priv_rect(x + w - 72, y + 72, 34, 34),
                       CQ_ACTION_LANGUAGE_PAGE, -1, CQ_ICON_BACK, NULL,
                       base ? CQ_BUTTON_SECONDARY : CQ_BUTTON_DISABLED, NULL);
        int next = base + rows < s->language_count;
        cq_priv_button(s, cq_priv_rect(x + w - 34, y + 72, 34, 34),
                       CQ_ACTION_LANGUAGE_PAGE, 1, CQ_ICON_NEXT, NULL,
                       next ? CQ_BUTTON_SECONDARY : CQ_BUTTON_DISABLED, NULL);
        w -= 80;
    }
    cq_priv_icon(c, cq_priv_rect(x, y + 69, 20, 28), CQ_ICON_GLOBE, t->muted);
    const char *name = cq_priv_tr(s, CQ_MSG_LANGUAGE_NAME);
    if (!en && name == cq_priv_english(CQ_MSG_LANGUAGE_NAME))
        name = cq_priv_basename(s->language_path);
    cq_priv_label(c, cq_priv_rect(x + 28, y + 69, w - 28, 28), CQ_ALIGN_LEFT,
                  CQ_TEXT_LABEL, t->ink, name);
    cq_priv_label(c, cq_priv_rect(x, y + 98, w, 22), CQ_ALIGN_LEFT,
                  CQ_TEXT_CAPTION, t->muted,
                  cq_priv_tr(s, CQ_MSG_LANGUAGE_FALLBACK));
}

static void modal_contents(CqStudio *s)
{
    int h = cq_priv_clamp(s->canvas.image->height - 36, 490, 616);
    switch (s->modal) {
    case CQ_EXPORT_MODAL:
        cq_priv_export_modal(s, dialog(s, 590, 490,
                                       cq_priv_tr(s, CQ_MSG_EXPORT_TITLE)));
        break;
    case CQ_MENU_MODAL:
        menu(s);
        break;
    case CQ_SETTINGS_MODAL:
        settings(s);
        break;
    case CQ_HISTORY_MODAL:
        cq_priv_recent_modal(s, dialog(s, 694, 500,
                                       cq_priv_tr(s, CQ_MSG_HISTORY_TITLE)));
        break;
    case CQ_SUGGEST_MODAL:
        cq_priv_suggest_modal(
            s, dialog(s, cq_priv_clamp(s->canvas.image->width - 40, 760, 992),
                      460, cq_priv_tr(s, CQ_MSG_PALETTE_SUGGESTIONS)));
        break;
    case CQ_PALETTE_MODAL:
        cq_priv_palette_modal(s, dialog(s, 496, cq_priv_palette_height(s),
                                        cq_priv_tr(s, CQ_MSG_PALETTE_TITLE)));
        break;
    case CQ_COLOR_MODAL:
        cq_priv_color_modal(s, dialog(s, 407, 466,
                                      cq_priv_tr(s, CQ_MSG_COLOR_CHOOSE)));
        break;
    case CQ_FILE_MODAL:
        cq_priv_browser_modal(s, dialog(s, 635, h,
                                        file_title(s, s->browser.intent)));
        break;
    case CQ_BATCH_MODAL:
        cq_priv_batch_modal(s, dialog(s, 656, h,
                                      cq_priv_tr(s, CQ_MSG_BATCH_TITLE)));
        break;
    case CQ_LANGUAGE_MODAL:
        language_dialog(s);
        break;
    case CQ_HELP_MODAL:
        help(s);
        break;
    case CQ_ADVICE_MODAL:
        advice(s);
        break;
    case CQ_LARGE_MODAL:
        large_image(s);
        break;
    case CQ_IMAGE_MODAL:
        dimensions(s);
        break;
    default:
        notification(s);
        break;
    }
}

static void modal(CqStudio *s)
{
    s->hit_count = 0;
    s->hover = -1;
    if (s->modal == CQ_LAYERS_MODAL && !s->work) {
        cq_priv_layer_menu(s);
        return;
    }
    cq_priv_tint(&s->canvas, s->canvas.clip, 0x06080c, 134);
    if (s->work || s->batch.running)
        progress(s);
    else
        modal_contents(s);
}

void cq_priv_frame(CqStudio *s)
{
    assert(s && s->canvas.image && s->canvas.fonts && s->canvas.theme);
    assert(s->canvas.image->width >= CQ_MIN_WIDTH);
    s->hit_count = 0;
    s->hover = -1;
    s->dirty = 0;
    if (s->modal == CQ_SAMPLE_MODAL && !s->work) {
        cq_priv_ui_begin(s, 1);
        cq_priv_sample_view(s);
        cq_priv_ui_end(s);
        return;
    }
    int overlay = s->modal || s->work || s->batch.running;
    if (s->drawing)
        cq_priv_workspace(s);
    cq_priv_ui_begin(s, !overlay);
    if (s->drawing)
        cq_priv_chrome(s);
    else
        cq_priv_welcome(s);
    cq_priv_ui_end(s);
    if (overlay) {
        cq_priv_ui_begin(s, 1);
        modal(s);
        cq_priv_ui_end(s);
    }
}
