#include "studio.h"

#include <assert.h>

void cq_priv_dismiss(CqStudio *s)
{
    if (s->modal == CQ_ERROR_MODAL || s->modal == CQ_CONFIRM_MODAL) {
        s->modal = s->previous;
        s->previous = CQ_NO_MODAL;
        s->confirm = CQ_ACTION_NONE;
    } else {
        cq_priv_blur(s);
        if (s->modal == CQ_LARGE_MODAL)
            cq_image_free(&s->candidate);
        if (s->modal == CQ_FILE_MODAL) {
            s->modal = s->browser.origin;
            if (s->modal == CQ_EXPORT_MODAL)
                cq_priv_export_name(s);
        } else if (s->modal == CQ_SAMPLE_MODAL) {
            s->modal = CQ_COLOR_MODAL;
        } else if (s->modal == CQ_COLOR_MODAL) {
            s->modal = s->picker.return_to;
        } else {
            s->modal = CQ_NO_MODAL;
        }
    }
    s->dirty = 1;
}

void cq_priv_update_option(CqStudio *s, CqKey key, int value)
{
    int status = cq_options_set(&s->opts, key, value);
    if (status < 0) {
        cq_priv_error(s, status);
        return;
    }
    if (key == CQ_COLORS) {
        s->opts.count = 0;
        s->opts.proposal = (CqSelection){0};
        s->palette_page = 0;
    }
    if (key <= CQ_LINES || key == CQ_ADVANCED || key == CQ_GRID ||
        key == CQ_KEEP_ISLANDS)
        cq_priv_dirty(s);
    s->dirty = 1;
}

static void mode(CqStudio *s, int next)
{
    if (s->mode == next)
        return;
    if (next != 2) {
        for (int i = CQ_SENSITIVITY; i <= CQ_LINES; ++i)
            cq_priv_update_option(s, (CqKey)i, -1);
        if (!next) {
            cq_priv_update_option(s, CQ_CATEGORY, CQ_AUTO);
            cq_priv_update_option(s, CQ_QUALITY, CQ_AUTO);
        } else if (s->drawing) {
            cq_priv_update_option(s, CQ_CATEGORY,
                                  s->drawing->analysis.category);
            cq_priv_update_option(s, CQ_QUALITY, s->drawing->analysis.quality);
        }
    }
    cq_priv_update_option(s, CQ_ADVANCED, next == 2);
    s->mode = next;
    s->pane_scroll = 0;
}

static void advise(CqStudio *s, int choice)
{
    if (!s->drawing || choice < CQ_LOGO_PALETTE || choice > CQ_CLEAR_BACKGROUND)
        return;
    s->modal = CQ_NO_MODAL;
    s->pane_scroll = 0;
    if (choice == CQ_FIX_REGIONS || choice == CQ_CLEAR_BACKGROUND) {
        cq_priv_tool(s,
                     choice == CQ_FIX_REGIONS ? CQ_BRUSH_TOOL : CQ_CLEAR_TOOL);
        return;
    }
    if (choice == CQ_LIMIT_COLORS) {
        cq_priv_propose(s);
        return;
    }
    if (choice == CQ_FREE_COLORS) {
        cq_priv_update_option(s, CQ_COLORS, CQ_FLEXIBLE);
    } else {
        mode(s, 1);
        if (choice == CQ_REVIEW_SOURCE)
            return;
        if (choice == CQ_LOGO_PALETTE) {
            cq_priv_update_option(s, CQ_CATEGORY, 1);
            cq_priv_propose(s);
            return;
        }
        cq_priv_update_option(s, CQ_QUALITY, choice - CQ_HIGH_QUALITY);
    }
    if (s->modified)
        cq_priv_notice(s, cq_priv_tr(s, CQ_MSG_NOTICE_APPLY));
}

static void setting(CqStudio *s, CqAction action, int value)
{
    CqDrawing *d = s->drawing;
    if (action == CQ_ACTION_RESET) {
        cq_priv_options_init(&s->opts);
        s->mode = 0;
        s->detail = 0;
        s->pane_scroll = 0;
        cq_priv_dirty(s);
    } else if (action == CQ_ACTION_CHOICE) {
        cq_priv_update_option(s, CQ_CATEGORY, value);
    } else if (action == CQ_ACTION_GROUP) {
        cq_priv_update_option(s, CQ_QUALITY, value);
    } else if (action == CQ_ACTION_SHAPE_ORDER) {
        cq_priv_update_option(s, CQ_GROUP, value);
    } else if (action == CQ_ACTION_DXF_KIND) {
        cq_priv_update_option(s, CQ_DXF_MODE, value);
    } else if (action == CQ_ACTION_DECIMALS) {
        cq_priv_update_option(s, CQ_DECIMALS, value);
    } else if (action == CQ_ACTION_MODE) {
        mode(s, value);
    } else if (action == CQ_ACTION_ADVISE) {
        advise(s, value);
    } else if (action == CQ_ACTION_PAGE) {
        s->detail = value;
    } else if (action == CQ_ACTION_COLOR_COUNT) {
        int count = 0;
        if (value == 1)
            count = d ? cq_priv_clamp(d->count, 2, 32) : 2;
        if (value == 2)
            count = CQ_FLEXIBLE;
        cq_priv_update_option(s, CQ_COLORS, count);
    } else if (action == CQ_ACTION_SETTING && (unsigned)value < CQ_KEYS) {
        int current = s->opts.v[value];
        if (current < 0 && s->mode != 2 && d) {
            if (value == CQ_CORNERS)
                current = d->profile.phase[1].corners;
            else if (value == CQ_CONTOUR_AA)
                current = d->profile.contour_aa;
        }
        cq_priv_update_option(s, (CqKey)value, !current);
    }
}

static void view_action(CqStudio *s, CqAction action, int value)
{
    CqViewport *v = &s->view;
    if (!s->drawing)
        return;
    if (action == CQ_ACTION_FIT) {
        cq_priv_fit_view(s);
    } else if (action == CQ_ACTION_ZOOM) {
        CqRect r = v->bounds;
        double zoom = value ? v->zoom * (value < 0 ? 0.8 : 1.25) : 1;
        cq_priv_zoom(s, r.x + r.w / 2, r.y + r.h / 2, zoom);
    } else if (action == CQ_ACTION_VIEW) {
        if (v->tool >= CQ_BRUSH_TOOL || v->tool == CQ_CROP_TOOL)
            cq_priv_tool(s, CQ_PAN_TOOL);
        v->view = (CqView)value;
        v->failed = 0;
        if (v->view == CQ_SPLIT_VIEW) {
            CqRect r = v->bounds;
            double width = v->zoom * s->image->width;
            double t = (r.x + 0.5 * r.w - v->origin.x) / width;
            v->split = t > 0 && t < 1 ? t : 0.5;
        }
    } else if (action == CQ_ACTION_TOOL) {
        cq_priv_tool(s, (CqTool)value);
        s->pane_scroll = 0;
    } else if (action == CQ_ACTION_LAYER && value >= 0 &&
               value < CQ_LAYER_COUNT) {
        s->layers[value] = !s->layers[value];
    } else if (action == CQ_ACTION_LAYER_MENU) {
        s->modal = CQ_LAYERS_MODAL;
    } else if (action == CQ_ACTION_REVEAL_ALL) {
        cq_priv_error(s, cq_priv_reveal_shapes(s));
    } else if (action == CQ_ACTION_UNDO && s->history.position > 0) {
        cq_priv_error(s, cq_priv_history(s, -1));
    } else if (action == CQ_ACTION_REDO &&
               s->history.position < s->history.count) {
        cq_priv_error(s, cq_priv_history(s, 1));
    }
}

static void transform_action(CqStudio *s, CqAction action, int value)
{
    if (!s->image)
        return;
    if (action == CQ_ACTION_IMAGE_SIZE) {
        s->target_w = s->image->width;
        s->target_h = s->image->height;
        s->modal = CQ_IMAGE_MODAL;
    } else if (action == CQ_ACTION_RATIO) {
        s->aspect = !s->aspect;
    } else {
        if (action == CQ_ACTION_ROTATE)
            s->rotation = value;
        cq_priv_error(s, cq_priv_transform(s, action));
    }
}

static void output(CqStudio *s, CqAction action, int value)
{
    if (action == CQ_ACTION_BATCH_LIST) {
        cq_priv_batch_prepare(s);
        return;
    }
    if (action == CQ_ACTION_FORMAT || action == CQ_ACTION_MULTIPLE_FORMATS) {
        cq_priv_select_format(s, action, value);
        return;
    }
    if (!s->drawing)
        return;
    if (action == CQ_ACTION_COPY) {
        s->copy = 1;
        s->modal = CQ_NO_MODAL;
        return;
    }
    cq_priv_export_name(s);
    if (s->modified) {
        int status = cq_priv_vectorize(s);
        if (!status)
            s->open_after = 1;
        cq_priv_error(s, status);
        return;
    }
    s->modal = CQ_EXPORT_MODAL;
    if (action == CQ_ACTION_SAVE_QUICK && s->last_export[0]) {
        s->format = s->last_format;
        s->formats = s->last_formats;
        int code = cq_priv_copy_string(s->target, s->last_export);
        if (!code)
            code = cq_priv_submit(s, 0);
        cq_priv_error(s, code);
    }
}

static int discards(const CqStudio *s, CqAction action, int value)
{
    if (action == CQ_ACTION_REVERT_EDITS)
        return s->history.position || s->history.dropped;
    if (!s->edited)
        return 0;
    switch (action) {
    case CQ_ACTION_QUIT:
    case CQ_ACTION_DEMO:
    case CQ_ACTION_RECENT:
    case CQ_ACTION_PASTE:
    case CQ_ACTION_APPLY_SIZE:
    case CQ_ACTION_APPLY_CROP:
    case CQ_ACTION_ROTATE:
    case CQ_ACTION_RESTORE:
    case CQ_ACTION_LOAD_RECENT:
        return 1;
    case CQ_ACTION_RUN:
        return !cq_priv_geometry_only(s);
    case CQ_ACTION_RUN_FAVORITE:
        return value >= 0 && value < s->favorites.count &&
               cq_priv_settings_change(&s->applied,
                                       &s->favorites.items[value].opts) ==
                   CQ_SEGMENT_AGAIN;
    case CQ_ACTION_EXPORT:
    case CQ_ACTION_SAVE_QUICK:
        return s->modified && !cq_priv_geometry_only(s);
    case CQ_ACTION_ACCEPT:
        return s->modal == CQ_FILE_MODAL && s->browser.intent == CQ_LOAD_IMAGE;
    case CQ_ACTION_BROWSE:
        return value == CQ_LOAD_IMAGE;
    default:
        return 0;
    }
}

static void common_action(CqStudio *s, CqAction action, int value)
{
    switch (action) {
    case CQ_ACTION_APPEARANCE:
        s->canvas.theme = cq_priv_theme(value);
        break;
    case CQ_ACTION_MENU:
        s->modal = CQ_MENU_MODAL;
        break;
    case CQ_ACTION_HELP:
        s->modal = value && s->drawing ? CQ_ADVICE_MODAL : CQ_HELP_MODAL;
        break;
    case CQ_ACTION_FREEZE:
        s->modal = CQ_SETTINGS_MODAL;
        break;
    case CQ_ACTION_CLOSE:
        cq_priv_dismiss(s);
        break;
    case CQ_ACTION_PROCESS_SIZE:
        cq_priv_error(s, cq_priv_process_size(s, value));
        break;
    case CQ_ACTION_SHRINK_BATCH:
        s->batch.shrink = !s->batch.shrink;
        break;
    case CQ_ACTION_CANCEL:
        cq_priv_cancel(s);
        break;
    case CQ_ACTION_QUIT:
        s->quit = 1;
        break;
    case CQ_ACTION_PASTE:
        s->paste = 1;
        s->modal = CQ_NO_MODAL;
        break;
    case CQ_ACTION_RUN:
        cq_priv_error(s, cq_priv_vectorize(s));
        break;
    case CQ_ACTION_REVERT_EDITS:
        cq_priv_error(s, cq_priv_revert(s));
        break;
    case CQ_ACTION_OPEN:
    case CQ_ACTION_DEMO:
    case CQ_ACTION_RECENT:
    case CQ_ACTION_LOAD_RECENT:
    case CQ_ACTION_FILE_NAME:
    case CQ_ACTION_PATH_TEXT:
    case CQ_ACTION_LOCATE:
    case CQ_ACTION_ACCEPT:
    case CQ_ACTION_OPEN_DIR:
    case CQ_ACTION_UP_DIR:
    case CQ_ACTION_FILE_ENTRY:
    case CQ_ACTION_BROWSE:
    case CQ_ACTION_SELECT_DIR:
        cq_priv_file_action(s, action, value);
        break;
    default:
        break;
    }
}

static int needs_confirmation(CqStudio *s, CqAction action, int value)
{
    if (action == CQ_ACTION_BROWSE && value == CQ_LOAD_FAVORITES &&
        s->favorites.count)
        cq_priv_confirm(s, action, value,
                        cq_priv_tr(s, CQ_MSG_CONFIRM_REPLACE_FAVORITES));
    else if (discards(s, action, value))
        cq_priv_confirm(s, action, value,
                        cq_priv_tr(s, CQ_MSG_CONFIRM_LOSE_EDITS));
    else
        return 0;
    return 1;
}

static int color_control(CqAction action)
{
    return action == CQ_ACTION_SUGGEST || action == CQ_ACTION_USE_PALETTE ||
           action == CQ_ACTION_PALETTE || action == CQ_ACTION_COLOR ||
           action == CQ_ACTION_BACKGROUND || action == CQ_ACTION_NEW_COLOR ||
           action == CQ_ACTION_REPLACE_COLOR ||
           action == CQ_ACTION_DROP_COLOR || action == CQ_ACTION_PALETTE_PAGE ||
           action == CQ_ACTION_SELECT_COLOR ||
           action == CQ_ACTION_RESTORE_COLOR ||
           action == CQ_ACTION_SET_TRANSPARENT ||
           action == CQ_ACTION_RGB_FIELD || action == CQ_ACTION_PICK_SOURCE ||
           action == CQ_ACTION_SAMPLE_AT;
}

void cq_priv_action(CqStudio *s, CqAction action, int value)
{
    if (action == CQ_ACTION_NONE)
        return;
    s->dirty = 1;
    if (action == CQ_ACTION_PROCEED) {
        action = s->confirm;
        value = s->confirm_value;
        cq_priv_dismiss(s);
        if (action == CQ_ACTION_ACCEPT && value == 1) {
            cq_priv_error(s, cq_priv_submit(s, 1));
            return;
        }
    } else if (needs_confirmation(s, action, value)) {
        return;
    }
    if (action == CQ_ACTION_LANGUAGE_MENU) {
        s->language_page = 0;
        for (int i = 0; i < s->language_count; ++i) {
            if (cq_priv_equal(s->language_path, s->languages[i].code)) {
                s->language_page = i / CQ_LANGUAGES_PER_PAGE;
                break;
            }
        }
        s->modal = CQ_LANGUAGE_MODAL;
    } else if (action == CQ_ACTION_LANGUAGE_PAGE) {
        int last = (s->language_count - 1) / CQ_LANGUAGES_PER_PAGE;
        int step = cq_priv_clamp(value, -1, 1);
        s->language_page = cq_priv_clamp(s->language_page + step, 0, last);
    } else if (action == CQ_ACTION_CHOOSE_LANGUAGE) {
        if (value >= 0 && value < s->language_count) {
            const char *code = s->languages[value].code;
            cq_priv_error(s, cq_priv_studio_language(s, code));
        }
    } else if (action == CQ_ACTION_RESET_LANGUAGE) {
        const char *code = cq_priv_english(CQ_MSG_LANGUAGE_CODE);
        cq_priv_error(s, cq_priv_studio_language(s, code));
    } else if (action == CQ_ACTION_MODE || action == CQ_ACTION_ADVISE ||
               action == CQ_ACTION_PAGE || action == CQ_ACTION_CHOICE ||
               action == CQ_ACTION_SETTING || action == CQ_ACTION_RESET ||
               action == CQ_ACTION_COLOR_COUNT || action == CQ_ACTION_GROUP ||
               action == CQ_ACTION_SHAPE_ORDER ||
               action == CQ_ACTION_DXF_KIND || action == CQ_ACTION_DECIMALS) {
        setting(s, action, value);
    } else if (action == CQ_ACTION_VIEW || action == CQ_ACTION_TOOL ||
               action == CQ_ACTION_ZOOM || action == CQ_ACTION_FIT ||
               action == CQ_ACTION_LAYER || action == CQ_ACTION_LAYER_MENU ||
               action == CQ_ACTION_UNDO || action == CQ_ACTION_REDO ||
               action == CQ_ACTION_REVEAL_ALL) {
        view_action(s, action, value);
    } else if (action == CQ_ACTION_IMAGE_SIZE || action == CQ_ACTION_RATIO ||
               action == CQ_ACTION_APPLY_CROP ||
               action == CQ_ACTION_APPLY_SIZE || action == CQ_ACTION_ROTATE ||
               action == CQ_ACTION_RESTORE) {
        transform_action(s, action, value);
    } else if (action == CQ_ACTION_EXPORT || action == CQ_ACTION_FORMAT ||
               action == CQ_ACTION_SAVE_QUICK ||
               action == CQ_ACTION_MULTIPLE_FORMATS ||
               action == CQ_ACTION_BATCH_LIST || action == CQ_ACTION_COPY) {
        output(s, action, value);
    } else if (action == CQ_ACTION_START_BATCH ||
               action == CQ_ACTION_CLEAR_LIST ||
               action == CQ_ACTION_REMOVE_FILE ||
               action == CQ_ACTION_ADD_DIRECTORY ||
               action == CQ_ACTION_MARK_FILE || action == CQ_ACTION_MARK_ALL ||
               action == CQ_ACTION_REMOVE_MARKED) {
        cq_priv_batch_action(s, action, value);
    } else if (color_control(action)) {
        cq_priv_color_action(s, action, value);
    } else if (action == CQ_ACTION_WIDTH || action == CQ_ACTION_HEIGHT ||
               action == CQ_ACTION_NAME_SCALE || action == CQ_ACTION_NAME_DPI ||
               action == CQ_ACTION_CUSTOM_COUNT ||
               action == CQ_ACTION_RENDER_WIDTH ||
               action == CQ_ACTION_RENDER_HEIGHT) {
        cq_priv_scalar(s, action);
    } else if (action == CQ_ACTION_PIXEL_RATIO ||
               action == CQ_ACTION_VIEW_SCALE) {
        cq_priv_output_size(s, action);
    } else if (action == CQ_ACTION_HISTORY_MENU ||
               action == CQ_ACTION_USE_PRESET ||
               action == CQ_ACTION_RENAME_PRESET ||
               action == CQ_ACTION_DELETE_RECENT ||
               action == CQ_ACTION_CLEAR_HISTORY ||
               action == CQ_ACTION_ADD_FAVORITE ||
               action == CQ_ACTION_RUN_FAVORITE) {
        cq_priv_recent_action(s, action, value);
    } else {
        common_action(s, action, value);
    }
}
