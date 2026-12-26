#include "studio.h"

#include <assert.h>
#include <math.h>

static int hit_at(const CqStudio *s, int x, int y)
{
    for (int i = s->hit_count - 1; i >= 0; --i) {
        if (cq_priv_inside(s->hits[i].area, x, y))
            return i;
    }
    return -1;
}

static void slider(CqStudio *s, int x)
{
    const CqHit *hit = &s->mouse.held;
    int width = hit->area.w - 14;
    if (width <= 0)
        return;
    int pos = cq_priv_clamp(x - hit->area.x - 7, 0, width);
    double fraction = (double)pos / width;
    int value = hit->low + (int)round(fraction * (hit->high - hit->low));
    assert(value >= hit->low && value <= hit->high);
    if (hit->action == CQ_ACTION_BRUSH_SIZE)
        s->view.radius = value;
    else if (hit->action == CQ_ACTION_SCALE)
        cq_priv_update_option(s, CQ_SCALE, value);
    else if (hit->action == CQ_ACTION_DPI)
        s->opts.v[CQ_DPI] = value;
    else
        cq_priv_update_option(s, (CqKey)hit->value, value);
    s->dirty = 1;
}

static void begin_drag(CqStudio *s, CqHit hit, int x, int y)
{
    CqPointer *mouse = &s->mouse;
    switch (hit.action) {
    case CQ_ACTION_GRAB:
        cq_priv_view_press(s, x, y);
        break;
    case CQ_ACTION_SPLIT:
        mouse->drag = CQ_DRAG_SPLIT;
        break;
    case CQ_ACTION_RANGE:
    case CQ_ACTION_SCALE:
    case CQ_ACTION_DPI:
    case CQ_ACTION_BRUSH_SIZE:
        mouse->drag = CQ_DRAG_RANGE;
        slider(s, x);
        break;
    case CQ_ACTION_SV:
    case CQ_ACTION_HUE:
    case CQ_ACTION_OPACITY:
        mouse->drag = hit.action == CQ_ACTION_SV ?
                          CQ_DRAG_SV :
                          (hit.action == CQ_ACTION_HUE ? CQ_DRAG_HUE :
                                                         CQ_DRAG_OPACITY);
        cq_priv_pick_drag(s, x, y);
        break;
    case CQ_ACTION_SCROLL:
        mouse->drag = CQ_DRAG_SCROLL;
        mouse->held.value = s->pane_scroll;
        break;
    default:
        break;
    }
}

void cq_priv_press(CqStudio *s, int x, int y, int button, int alt)
{
    if (s->mouse.button || button < 1 || button > 3)
        return;
    /* Pointer capture can deliver coordinates outside the window. Keep
       the press and all subsequent motion in the same bounded range. */
    x = cq_priv_clamp(x, -CQ_SIDE, CQ_SIDE);
    y = cq_priv_clamp(y, -CQ_SIDE, CQ_SIDE);
    int index = hit_at(s, x, y);
    CqHit hit = index >= 0 ? s->hits[index] : (CqHit){0};
    if (s->field.id != CQ_ACTION_NONE && hit.action != s->field.id &&
        hit.action != CQ_ACTION_CANCEL && hit.action != CQ_ACTION_CLOSE &&
        hit.action != CQ_ACTION_APPEARANCE && s->modal != CQ_ERROR_MODAL &&
        s->modal != CQ_CONFIRM_MODAL) {
        int status = cq_priv_apply_field(s);
        if (status < 0) {
            cq_priv_error(s, status);
            return;
        }
    }
    s->mouse = (CqPointer){.x = x,
                           .y = y,
                           .last_x = x,
                           .last_y = y,
                           .start_x = x,
                           .start_y = y,
                           .held = hit,
                           .button = button,
                           .alt = alt};
    s->hover = index;
    if ((!s->modal || s->modal == CQ_SAMPLE_MODAL) && !s->work && button == 2 &&
        cq_priv_inside(s->view.bounds, x, y)) {
        s->mouse.drag = CQ_DRAG_PAN;
    } else {
        begin_drag(s, hit, x, y);
    }
    s->dirty = 1;
}

static void scroll_drag(CqStudio *s, int y)
{
    int height = s->pane.h - CQ_PANE_TOP - CQ_PANE_BOTTOM;
    int distance = height - s->mouse.held.area.h;
    if (distance < 1)
        return;
    double dy = (double)y - s->mouse.start_y;
    double pos = s->mouse.held.value + round(dy * s->pane_max / distance);
    s->pane_scroll = (int)fmin(s->pane_max, fmax(0, pos));
    s->dirty = 1;
}

void cq_priv_move(CqStudio *s, int x, int y)
{
    CqPointer *mouse = &s->mouse;
    x = cq_priv_clamp(x, -CQ_SIDE, CQ_SIDE);
    y = cq_priv_clamp(y, -CQ_SIDE, CQ_SIDE);
    if (mouse->x == x && mouse->y == y)
        return;
    mouse->x = x;
    mouse->y = y;
    int index = hit_at(s, x, y);
    if (index != s->hover || s->modal == CQ_SAMPLE_MODAL)
        s->dirty = 1;
    s->hover = index;
    switch (mouse->drag) {
    case CQ_DRAG_PAN:
    case CQ_DRAG_SPLIT:
    case CQ_DRAG_CROP:
    case CQ_DRAG_BRUSH:
        cq_priv_view_drag(s, x, y);
        break;
    case CQ_DRAG_RANGE:
        slider(s, x);
        break;
    case CQ_DRAG_HUE:
    case CQ_DRAG_SV:
    case CQ_DRAG_OPACITY:
        cq_priv_pick_drag(s, x, y);
        break;
    case CQ_DRAG_SCROLL:
        scroll_drag(s, y);
        break;
    default:
        if (!s->modal && !s->work &&
            (s->view.tool == CQ_BRUSH_TOOL || s->view.tool == CQ_ERASER_TOOL))
            s->dirty = 1;
        break;
    }
    mouse->last_x = x;
    mouse->last_y = y;
}

void cq_priv_release(CqStudio *s, int x, int y, int button)
{
    if (!button || s->mouse.button != button)
        return;
    cq_priv_move(s, x, y);
    CqHit hit = s->mouse.held;
    CqDrag drag = s->mouse.drag;
    cq_priv_view_release(s);
    s->mouse.button = 0;
    s->mouse.drag = CQ_NO_DRAG;
    s->mouse.held = (CqHit){0};
    s->dirty = 1;
    if (drag != CQ_NO_DRAG || button != 1 || hit.action == CQ_ACTION_GRAB)
        return;
    if (cq_priv_inside(hit.area, x, y) &&
        (!hit.widget || cq_priv_ui_click(s, hit)))
        cq_priv_action(s, hit.action, hit.value);
}

void cq_priv_scroll(CqStudio *s, int x, int y, int steps, int shift)
{
    if (s->work || s->mouse.drag != CQ_NO_DRAG || !steps)
        return;
    steps = cq_priv_clamp(steps, -12, 12);
    if (s->modal == CQ_FILE_MODAL) {
        CqBrowser *b = &s->browser;
        b->scroll = cq_priv_clamp(b->scroll - steps * 3, 0, b->count);
    } else if (s->modal == CQ_BATCH_MODAL) {
        CqBatch *b = &s->batch;
        b->scroll = cq_priv_clamp(b->scroll - steps * 3, 0, b->count);
    } else if (s->modal == CQ_LANGUAGE_MODAL) {
        cq_priv_action(s, CQ_ACTION_LANGUAGE_PAGE, -steps);
    } else if (s->modal == CQ_PALETTE_MODAL) {
        cq_priv_color_action(s, CQ_ACTION_PALETTE_PAGE, -steps);
    } else if (s->modal == CQ_SAMPLE_MODAL) {
        if (cq_priv_inside(s->view.bounds, x, y))
            cq_priv_zoom(s, x, y, s->view.zoom * pow(1.2, steps));
    } else if (s->modal) {
        return;
    } else if (cq_priv_inside(s->pane, x, y)) {
        s->pane_scroll = cq_priv_clamp(s->pane_scroll - 47 * steps, 0,
                                       s->pane_max);
    } else if (shift && (s->view.tool == CQ_BRUSH_TOOL ||
                         s->view.tool == CQ_ERASER_TOOL)) {
        s->view.radius = cq_priv_clamp(s->view.radius + steps, 1, 64);
    } else if (cq_priv_inside(s->view.bounds, x, y)) {
        cq_priv_zoom(s, x, y, s->view.zoom * pow(1.2, steps));
    }
    s->dirty = 1;
}

static void shortcut(CqStudio *s, int key, int control, int shift)
{
    static const struct {
        int key;
        int control;
        CqAction action;
        int value;
    } keys[] = {{'o', 1, CQ_ACTION_OPEN, 0},
                {'e', 1, CQ_ACTION_EXPORT, 0},
                {'s', 1, CQ_ACTION_SAVE_QUICK, 0},
                {'v', 1, CQ_ACTION_PASTE, 0},
                {'c', 1, CQ_ACTION_COPY, 0},
                {'b', 1, CQ_ACTION_BATCH_LIST, 0},
                {'d', 1, CQ_ACTION_DEMO, 0},
                {'z', 1, CQ_ACTION_UNDO, 0},
                {'y', 1, CQ_ACTION_REDO, 0},
                {'q', 1, CQ_ACTION_QUIT, 0},
                {'0', 0, CQ_ACTION_FIT, 0},
                {'1', 0, CQ_ACTION_ZOOM, 0},
                {'+', 0, CQ_ACTION_ZOOM, 1},
                {'=', 0, CQ_ACTION_ZOOM, 1},
                {'-', 0, CQ_ACTION_ZOOM, -1},
                {'n', 0, CQ_ACTION_LAYER, CQ_SHOW_NODES},
                {'p', 0, CQ_ACTION_LAYER, CQ_SHOW_EDGES},
                {'k', 0, CQ_ACTION_LAYER, CQ_SHOW_HANDLES},
                {'r', 0, CQ_ACTION_LAYER, CQ_SHOW_GRID},
                {'h', 0, CQ_ACTION_TOOL, CQ_PAN_TOOL},
                {'z', 0, CQ_ACTION_TOOL, CQ_LENS_TOOL},
                {'c', 0, CQ_ACTION_TOOL, CQ_CROP_TOOL},
                {'i', 0, CQ_ACTION_TOOL, CQ_PICK_TOOL},
                {'b', 0, CQ_ACTION_TOOL, CQ_BRUSH_TOOL},
                {'g', 0, CQ_ACTION_TOOL, CQ_FILL_TOOL},
                {'e', 0, CQ_ACTION_TOOL, CQ_ERASER_TOOL},
                {'w', 0, CQ_ACTION_TOOL, CQ_CLEAR_TOOL},
                {'d', 0, CQ_ACTION_TOOL, CQ_HEAL_TOOL},
                {'m', 0, CQ_ACTION_TOOL, CQ_MASK_TOOL},
                {'2', 0, CQ_ACTION_VIEW, CQ_SOURCE_VIEW},
                {'3', 0, CQ_ACTION_VIEW, CQ_SPLIT_VIEW},
                {'4', 0, CQ_ACTION_VIEW, CQ_VECTOR_VIEW},
                {'5', 0, CQ_ACTION_VIEW, CQ_LABEL_VIEW},
                {'6', 0, CQ_ACTION_VIEW, CQ_PATH_VIEW},
                {CQ_KEY_F1, 0, CQ_ACTION_HELP, 0},
                {'+', 1, CQ_ACTION_ZOOM, 1},
                {'-', 1, CQ_ACTION_ZOOM, -1},
                {'0', 1, CQ_ACTION_FIT, 0}};
    if (control && shift && key == 'z')
        key = 'y';
    for (size_t i = 0; i < sizeof(keys) / sizeof(*keys); ++i) {
        if (key == keys[i].key && control == keys[i].control) {
            cq_priv_action(s, keys[i].action, keys[i].value);
            return;
        }
    }
    if (key == '[' || key == ']') {
        int next = s->view.radius + (key == '[' ? -1 : 1);
        s->view.radius = cq_priv_clamp(next, 1, 64);
        s->dirty = 1;
    }
}

static void enter(CqStudio *s)
{
    CqAction id = s->field.id;
    if (!s->drawing && !s->modal) {
        cq_priv_action(s, CQ_ACTION_OPEN, 0);
        return;
    }
    if (s->modal == CQ_LARGE_MODAL) {
        cq_priv_action(s, CQ_ACTION_PROCESS_SIZE, 1);
        return;
    }
    if (s->modal == CQ_CONFIRM_MODAL) {
        cq_priv_action(s, CQ_ACTION_PROCEED, 0);
        return;
    }
    if (s->modal == CQ_ERROR_MODAL || s->modal == CQ_HELP_MODAL ||
        s->modal == CQ_ADVICE_MODAL) {
        cq_priv_dismiss(s);
        return;
    }
    int status = cq_priv_apply_field(s);
    if (status < 0) {
        cq_priv_error(s, status);
        return;
    }
    if (id == CQ_ACTION_CUSTOM_COUNT || id == CQ_ACTION_NAME_SCALE ||
        id == CQ_ACTION_NAME_DPI || id == CQ_ACTION_RENDER_WIDTH ||
        id == CQ_ACTION_RENDER_HEIGHT)
        return;
    if (s->modal == CQ_FILE_MODAL || s->modal == CQ_EXPORT_MODAL)
        cq_priv_action(s, CQ_ACTION_ACCEPT, 0);
    else if (s->modal == CQ_COLOR_MODAL)
        cq_priv_action(s, CQ_ACTION_REPLACE_COLOR, 0);
    else if (s->modal == CQ_IMAGE_MODAL)
        cq_priv_action(s, CQ_ACTION_APPLY_SIZE, 0);
    else if (!s->modal && s->view.tool == CQ_CROP_TOOL && s->view.crop.w)
        cq_priv_action(s, CQ_ACTION_APPLY_CROP, 0);
    else if (!s->modal)
        cq_priv_action(s, CQ_ACTION_RUN, 0);
}

static void escape(CqStudio *s)
{
    if (s->work || s->batch.running) {
        cq_priv_cancel(s);
    } else if (s->mouse.drag != CQ_NO_DRAG) {
        if (s->history.painting)
            (void)cq_priv_finish_paint(s, 0);
        s->mouse.drag = CQ_NO_DRAG;
        s->mouse.button = 0;
        s->view.stale = 1;
        s->dirty = 1;
    } else if (s->modal) {
        cq_priv_dismiss(s);
    } else if (s->field.id != CQ_ACTION_NONE) {
        cq_priv_blur(s);
    } else {
        cq_priv_tool(s, CQ_PAN_TOOL);
    }
}

static void next_field(CqStudio *s, int shift)
{
    static const CqAction entries[] = {CQ_ACTION_FILE_NAME,
                                       CQ_ACTION_NAME_SCALE, CQ_ACTION_NAME_DPI,
                                       CQ_ACTION_RENDER_WIDTH,
                                       CQ_ACTION_RENDER_HEIGHT};
    CqAction id = s->field.id;
    int code = cq_priv_apply_field(s);
    if (code < 0) {
        cq_priv_error(s, code);
        return;
    }
    if (s->modal == CQ_IMAGE_MODAL) {
        cq_priv_scalar(s, id == CQ_ACTION_WIDTH ? CQ_ACTION_HEIGHT :
                                                  CQ_ACTION_WIDTH);
        return;
    }
    int count = s->format >= 6 ? 5 : 3;
    CqAction next = shift ? entries[count - 1] : CQ_ACTION_FILE_NAME;
    for (int i = 0; i < count; ++i) {
        if (id == entries[i]) {
            next = entries[(i + count + (shift ? -1 : 1)) % count];
            break;
        }
    }
    cq_priv_action(s, next, 0);
}

void cq_priv_key(CqStudio *s, int key, int control, int shift)
{
    if (key >= 'A' && key <= 'Z')
        key += 'a' - 'A';
    if (key == CQ_KEY_ESC) {
        escape(s);
        return;
    }
    if (s->work || s->batch.running || s->mouse.drag != CQ_NO_DRAG)
        return;
    if (control && key == 't') {
        cq_priv_action(s, CQ_ACTION_APPEARANCE, !s->canvas.theme->light);
        return;
    }
    if (key == CQ_KEY_ENTER) {
        enter(s);
        return;
    }
    if (key == CQ_KEY_TAB &&
        (s->modal == CQ_IMAGE_MODAL || s->modal == CQ_EXPORT_MODAL)) {
        next_field(s, shift);
        return;
    }
    if (s->field.id != CQ_ACTION_NONE && s->modal != CQ_ERROR_MODAL &&
        s->modal != CQ_CONFIRM_MODAL) {
        cq_priv_edit_key(s, key, control);
        return;
    }
    if (s->modal == CQ_COLOR_MODAL && key == 'i' && !control) {
        cq_priv_action(s, CQ_ACTION_PICK_SOURCE, 0);
        return;
    }
    if (s->modal == CQ_BATCH_MODAL &&
        ((key == 'a' && control) || key == CQ_KEY_DELETE)) {
        cq_priv_action(s,
                       key == CQ_KEY_DELETE ? CQ_ACTION_REMOVE_MARKED :
                                              CQ_ACTION_MARK_ALL,
                       0);
        return;
    }
    if (s->modal && (key == CQ_KEY_UP || key == CQ_KEY_DOWN)) {
        cq_priv_scroll(s, 0, 0, key == CQ_KEY_UP ? 1 : -1, 0);
        return;
    }
    if (s->modal)
        return;
    if (key == CQ_KEY_TAB) {
        int next = ((int)s->view.view + (shift ? 4 : 1)) % 5;
        cq_priv_action(s, CQ_ACTION_VIEW, next);
    } else {
        shortcut(s, key, control != 0, shift);
    }
}
