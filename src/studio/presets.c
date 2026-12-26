#include "ui.h"

#include <assert.h>
#include <string.h>

CqChange cq_priv_settings_change(const CqOptions *old, const CqOptions *next)
{
    if (old->background != next->background || old->count != next->count ||
        old->proposal.seed != next->proposal.seed ||
        old->v[CQ_SUGGESTION] != next->v[CQ_SUGGESTION] ||
        old->v[CQ_ADVANCED] != next->v[CQ_ADVANCED])
        return CQ_SEGMENT_AGAIN;
    for (int i = 0; i < old->count; ++i) {
        if (old->colors[i] != next->colors[i])
            return CQ_SEGMENT_AGAIN;
        if (old->proposal.seed &&
            old->proposal.inks[i] != next->proposal.inks[i])
            return CQ_SEGMENT_AGAIN;
    }
    CqChange change = CQ_UNCHANGED;
    if (old->v[CQ_GRID] != next->v[CQ_GRID] ||
        old->v[CQ_KEEP_ISLANDS] != next->v[CQ_KEEP_ISLANDS])
        change = CQ_REDRAW;
    for (int i = CQ_CATEGORY; i <= CQ_LINES; ++i) {
        if (old->v[i] == next->v[i])
            continue;
        if (i != CQ_CORNERS && i != CQ_CONTOUR_AA && i != CQ_SMOOTH &&
            i != CQ_CURVES && i != CQ_LINES)
            return CQ_SEGMENT_AGAIN;
        change = CQ_REDRAW;
    }
    return change;
}

static int mode_for(const CqOptions *opts)
{
    if (opts->v[CQ_ADVANCED])
        return 2;
    return opts->v[CQ_CATEGORY] != CQ_AUTO || opts->v[CQ_QUALITY] != CQ_AUTO;
}

void cq_priv_sync_mode(CqStudio *s)
{
    s->mode = mode_for(&s->opts);
    s->pane_scroll = 0;
    s->palette_page = 0;
    cq_priv_dirty(s);
}

void cq_priv_remember(CqStudio *s)
{
    assert(s->drawing && s->drawing->count > 0);
    assert(s->preset_count >= 0 && s->preset_count <= CQ_MAX_RECENT);
    int position = s->preset_count;
    CqPreset item = {.opts = s->applied,
                     .colors = s->drawing->count,
                     .profile = s->drawing->profile.code};
    for (int i = 0; i < s->preset_count; ++i) {
        const CqPreset *p = s->presets + i;
        if (cq_priv_settings_change(&p->opts, &item.opts) == CQ_UNCHANGED) {
            (void)memcpy(item.name, p->name, sizeof(item.name));
            position = i;
            break;
        }
    }
    if (position == s->preset_count && position < CQ_MAX_RECENT)
        ++s->preset_count;
    int last = cq_priv_clamp(position, 0, CQ_MAX_RECENT - 1);
    for (int i = last; i > 0; --i)
        s->presets[i] = s->presets[i - 1];
    s->presets[0] = item;
}

static void use_preset(CqStudio *s, const CqOptions *opts)
{
    /* Scale, format and other export options are independent. */
    for (int i = CQ_CATEGORY; i <= CQ_LINES; ++i)
        s->opts.v[i] = opts->v[i];
    s->opts.v[CQ_ADVANCED] = opts->v[CQ_ADVANCED];
    s->opts.v[CQ_GRID] = opts->v[CQ_GRID];
    s->opts.v[CQ_KEEP_ISLANDS] = opts->v[CQ_KEEP_ISLANDS];
    s->opts.v[CQ_SUGGESTION] = opts->v[CQ_SUGGESTION];
    s->opts.background = opts->background;
    s->opts.count = opts->count;
    s->opts.proposal = opts->proposal;
    (void)memcpy(s->opts.colors, opts->colors, sizeof(opts->colors));
    cq_priv_sync_mode(s);
    cq_priv_dismiss(s);
}

static int current_count(const CqStudio *s)
{
    if (s->preset_tab == CQ_FAVORITES)
        return s->favorites.count;
    return s->preset_tab == CQ_LAST_PRESETS ? s->preset_count : s->recent_count;
}

static void favorite(CqStudio *s, int index)
{
    CqFavorites *f = &s->favorites;
    const CqPreset *p = s->presets + index;
    assert(index >= 0 && index < s->preset_count);
    assert(f->count >= 0 && f->count <= CQ_MAX_RECENT);
    int item = 0;
    for (; item < f->count; ++item) {
        if (cq_priv_settings_change(&p->opts, &f->items[item].opts) ==
            CQ_UNCHANGED)
            break;
    }
    if (item == CQ_MAX_RECENT) {
        cq_priv_alert(s, cq_priv_tr(s, CQ_MSG_HISTORY_FULL));
        return;
    }
    if (item == f->count)
        f->items[f->count++] = *p;
    s->preset_tab = CQ_FAVORITES;
    s->renaming = item;
    cq_priv_field(s, CQ_ACTION_NAME_PRESET, f->items[item].name);
}

static void remove_recent(CqStudio *s, int index)
{
    if (s->preset_tab != CQ_LAST_FILES) {
        int saved = s->preset_tab == CQ_FAVORITES;
        CqPreset *list = saved ? s->favorites.items : s->presets;
        int *count = saved ? &s->favorites.count : &s->preset_count;
        for (int i = index; i + 1 < *count; ++i)
            list[i] = list[i + 1];
        --*count;
        list[*count] = (CqPreset){0};
    } else {
        for (int i = index; i + 1 < s->recent_count; ++i)
            (void)memmove(s->recent[i], s->recent[i + 1], CQ_PATH);
        s->recent[--s->recent_count][0] = '\0';
    }
}

void cq_priv_recent_action(CqStudio *s, CqAction action, int value)
{
    int count = current_count(s);
    if (action == CQ_ACTION_HISTORY_MENU) {
        s->preset_tab = cq_priv_clamp(value, CQ_LAST_FILES, CQ_FAVORITES);
        s->modal = CQ_HISTORY_MODAL;
    } else if (action == CQ_ACTION_CLEAR_HISTORY) {
        for (int i = count - 1; i >= 0; --i)
            remove_recent(s, i);
    } else if (value >= 0 && value < count) {
        int saved = s->preset_tab == CQ_FAVORITES;
        const CqPreset *list = saved ? s->favorites.items : s->presets;
        if (action == CQ_ACTION_DELETE_RECENT) {
            remove_recent(s, value);
        } else if (s->preset_tab == CQ_LAST_PRESETS &&
                   action == CQ_ACTION_ADD_FAVORITE) {
            favorite(s, value);
        } else if (s->preset_tab != CQ_LAST_FILES &&
                   action == CQ_ACTION_RENAME_PRESET) {
            s->renaming = value;
            cq_priv_field(s, CQ_ACTION_NAME_PRESET, list[value].name);
        } else if ((s->preset_tab != CQ_LAST_FILES &&
                    action == CQ_ACTION_USE_PRESET) ||
                   (saved && action == CQ_ACTION_RUN_FAVORITE)) {
            use_preset(s, &list[value].opts);
            if (action == CQ_ACTION_RUN_FAVORITE && s->modified)
                cq_priv_error(s, cq_priv_vectorize(s));
        }
    }
}

static int preset_info(const CqStudio *s, const CqPreset *p, char *out,
                       size_t length)
{
    const int *v = p->opts.v;
    char number[3][12];
    const char *values[3];
    static const CqKey keys[] = {CQ_DETAIL, CQ_SMOOTH, CQ_CURVES};
    for (int i = 0; i < 3; ++i) {
        int value = v[keys[i]];
        int n = snprintf(number[i], sizeof(number[i]), "%d", value);
        if (n <= 0 || (size_t)n >= sizeof(number[i]))
            return CQ_LIMIT;
        values[i] = value < 0 ? cq_priv_tr(s, CQ_MSG_MODE_AUTO) : number[i];
    }
    return cq_priv_caption(out, length, cq_priv_tr(s, CQ_MSG_HISTORY_DETAILS),
                           p->profile, p->colors,
                           p->colors == 1 ? cq_priv_tr(s, CQ_MSG_COLOR_ONE) :
                                            cq_priv_tr(s, CQ_MSG_COLOR_MANY),
                           values[0], values[1], values[2]);
}

static void preset_row(CqStudio *s, CqRect r, int index)
{
    const char *const names[] = {cq_priv_tr(s, CQ_MSG_MODE_AUTOMATIC),
                                 cq_priv_tr(s, CQ_MSG_MODE_GUIDED),
                                 cq_priv_tr(s, CQ_MSG_MODE_ADVANCED)};
    int saved = s->preset_tab == CQ_FAVORITES;
    const CqPreset *p = (saved ? s->favorites.items : s->presets) + index;
    CqRect main = cq_priv_rect(r.x, r.y, r.w - 128, r.h);
    int x = main.x + main.w + 5;
    if (s->field.id == CQ_ACTION_NAME_PRESET && index == s->renaming) {
        cq_priv_entry(s, main, CQ_ACTION_NAME_PRESET, p->name);
        cq_priv_button(s, cq_priv_rect(x, r.y, 36, r.h), CQ_ACTION_APPLY_INPUT,
                       0, CQ_ICON_CHECK, NULL, CQ_BUTTON_SELECTED,
                       cq_priv_tr(s, CQ_MSG_HISTORY_CONFIRM));
        return;
    }
    char info[192];
    const char *name = *p->name ? p->name : names[mode_for(&p->opts)];
    int n = preset_info(s, p, info, sizeof(info));
    int current = cq_priv_settings_change(&s->opts, &p->opts) == CQ_UNCHANGED;
    CqCanvas *c = &s->canvas;
    const CqTheme *t = c->theme;
    int hover = cq_priv_item(s, main, CQ_ACTION_USE_PRESET, index,
                             cq_priv_tr(s, CQ_MSG_HISTORY_SELECT));
    if (current || hover)
        cq_priv_round(c, main, 7, current ? t->select : t->surface);
    cq_priv_icon(c, cq_priv_rect(main.x + 5, r.y, 26, r.h),
                 current ? CQ_ICON_CHECK : CQ_ICON_SETTINGS, t->link);
    CqRect title = cq_priv_rect(main.x + 38, r.y - 1, main.w - 42, 21);
    cq_priv_label(c, title, CQ_ALIGN_LEFT, CQ_TEXT_LABEL, t->ink, name);
    CqRect subtitle = cq_priv_rect(title.x, r.y + 18, title.w, 18);
    if (n > 0)
        cq_priv_label(c, subtitle, CQ_ALIGN_LEFT, CQ_TEXT_TINY, t->muted, info);
    cq_priv_button(s, cq_priv_rect(x, r.y, 36, r.h),
                   saved ? CQ_ACTION_RUN_FAVORITE : CQ_ACTION_ADD_FAVORITE,
                   index, saved ? CQ_ICON_RUN : CQ_ICON_STAR, NULL,
                   CQ_BUTTON_PLAIN,
                   saved ? cq_priv_tr(s, CQ_MSG_HISTORY_APPLY) :
                           cq_priv_tr(s, CQ_MSG_HISTORY_FAVORITE));
    cq_priv_button(s, cq_priv_rect(x + 42, r.y, 36, r.h),
                   CQ_ACTION_RENAME_PRESET, index, CQ_ICON_EDIT, NULL,
                   CQ_BUTTON_PLAIN, cq_priv_tr(s, CQ_MSG_ACTION_RENAME));
}

static void file_row(CqStudio *s, CqRect r, int index)
{
    CqCanvas *c = &s->canvas;
    const CqTheme *t = c->theme;
    int hover = cq_priv_item(s, r, CQ_ACTION_RECENT, index, s->recent[index]);
    if (hover)
        cq_priv_round(c, r, 7, t->select);
    cq_priv_icon(c, cq_priv_rect(r.x + 5, r.y, 25, r.h), CQ_ICON_IMAGE,
                 t->link);
    CqRect name = cq_priv_rect(r.x + 37, r.y - 1, r.w - 44, 21);
    cq_priv_label(c, name, CQ_ALIGN_LEFT, CQ_TEXT_LABEL, t->ink,
                  cq_priv_basename(s->recent[index]));
    CqRect path = cq_priv_rect(name.x, name.y + 19, name.w, 18);
    cq_priv_label(c, path, CQ_ALIGN_LEFT, CQ_TEXT_TINY, t->muted,
                  s->recent[index]);
}

void cq_priv_recent_modal(CqStudio *s, CqRect r)
{
    const CqTheme *t = s->canvas.theme;
    const CqTab tabs[] = {
        {cq_priv_tr(s, CQ_MSG_HISTORY_FILES), CQ_LAST_FILES, CQ_ICON_NONE},
        {cq_priv_tr(s, CQ_MSG_PRESET_RECENT), CQ_LAST_PRESETS, CQ_ICON_NONE},
        {cq_priv_tr(s, CQ_MSG_PRESET_FAVORITES), CQ_FAVORITES, CQ_ICON_NONE}};
    int x = r.x + 23;
    int y = r.y + 61;
    int w = r.w - 46;
    cq_priv_tabs(s, cq_priv_rect(x, y, w, 36), CQ_ACTION_HISTORY_MENU,
                 s->preset_tab, tabs, 3);
    int count = current_count(s);
    for (int i = 0; i < count; ++i) {
        CqRect row = cq_priv_rect(x, y + 49 + 42 * i, w, 37);
        if (s->preset_tab != CQ_LAST_FILES)
            preset_row(s, row, i);
        else
            file_row(s, cq_priv_rect(row.x, row.y, w - 42, row.h), i);
        cq_priv_button(s, cq_priv_rect(x + w - 38, row.y, 38, row.h),
                       CQ_ACTION_DELETE_RECENT, i, CQ_ICON_TRASH, NULL,
                       CQ_BUTTON_PLAIN, cq_priv_tr(s, CQ_MSG_BATCH_REMOVE));
    }
    y = r.y + r.h - 50;
    if (s->preset_tab == CQ_FAVORITES) {
        if (!count) {
            CqRect hint = cq_priv_rect(x, r.y + r.h / 2, w, 34);
            cq_priv_label(&s->canvas, hint, CQ_ALIGN_CENTER, CQ_TEXT_BODY,
                          t->muted, cq_priv_tr(s, CQ_MSG_HISTORY_ADD_HINT));
        }
        cq_priv_button(s, cq_priv_rect(x, y, 128, 34), CQ_ACTION_BROWSE,
                       CQ_LOAD_FAVORITES, CQ_ICON_OPEN,
                       cq_priv_tr(s, CQ_MSG_ACTION_LOAD), CQ_BUTTON_NEUTRAL,
                       cq_priv_tr(s, CQ_MSG_HISTORY_OPEN));
        cq_priv_button(s, cq_priv_rect(x + 140, y, 150, 34), CQ_ACTION_BROWSE,
                       CQ_SAVE_FAVORITES, CQ_ICON_SAVE,
                       cq_priv_tr(s, CQ_MSG_ACTION_SAVE),
                       count ? CQ_BUTTON_NEUTRAL : CQ_BUTTON_DISABLED,
                       cq_priv_tr(s, CQ_MSG_HISTORY_SAVE));
    } else {
        cq_priv_label(&s->canvas, cq_priv_rect(x, y, w - 162, 34),
                      CQ_ALIGN_LEFT, CQ_TEXT_BODY, t->muted,
                      count ? cq_priv_tr(s, CQ_MSG_HISTORY_SESSION) :
                              cq_priv_tr(s, CQ_MSG_HISTORY_EMPTY));
    }
    cq_priv_button(s, cq_priv_rect(x + w - 148, y, 148, 34),
                   CQ_ACTION_CLEAR_HISTORY, 0, CQ_ICON_TRASH,
                   cq_priv_tr(s, CQ_MSG_HISTORY_CLEAR),
                   count ? CQ_BUTTON_SECONDARY : CQ_BUTTON_DISABLED, NULL);
}
