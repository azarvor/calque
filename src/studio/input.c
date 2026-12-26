#include "studio.h"

#include <assert.h>
#include <math.h>
#include <string.h>

void cq_priv_field(CqStudio *s, CqAction id, const char *text)
{
    if (cq_priv_copy_string(s->field.text, text) < 0) {
        cq_priv_error(s, CQ_LIMIT);
        return;
    }
    s->field.id = id;
    s->field.changed = 0;
    s->field.cursor_bytes = (int)strlen(s->field.text);
    s->field.selected = 1;
    s->dirty = 1;
}

void cq_priv_blur(CqStudio *s)
{
    s->field.id = CQ_ACTION_NONE;
    s->field.text[0] = '\0';
    s->field.cursor_bytes = 0;
    s->field.selected = 0;
    s->dirty = 1;
}

void cq_priv_scalar(CqStudio *s, CqAction action)
{
    int value;
    switch (action) {
    case CQ_ACTION_WIDTH:
        value = s->target_w;
        break;
    case CQ_ACTION_HEIGHT:
        value = s->target_h;
        break;
    case CQ_ACTION_NAME_SCALE:
        value = s->opts.v[CQ_SCALE];
        break;
    case CQ_ACTION_NAME_DPI:
        value = s->opts.v[CQ_DPI];
        break;
    case CQ_ACTION_RENDER_WIDTH:
    case CQ_ACTION_RENDER_HEIGHT: {
        int width;
        int height;
        int valid = cq_priv_raster_size(s->drawing, &s->opts, &width, &height);
        value = action == CQ_ACTION_RENDER_WIDTH ? width : height;
        if (valid < 0 && value > CQ_SIDE)
            value = CQ_SIDE;
        break;
    }
    default:
        value = s->opts.count ? s->opts.count : s->opts.v[CQ_COLORS];
        if (s->opts.v[CQ_SUGGESTION])
            value = s->opts.v[CQ_SUGGESTION];
        break;
    }
    char text[24];
    int n = snprintf(text, sizeof(text), "%d", value);
    if (n > 0 && n < (int)sizeof(text))
        cq_priv_field(s, action, text);
}

void cq_priv_output_size(CqStudio *s, CqAction action)
{
    if (!s->drawing)
        return;
    if (action == CQ_ACTION_VIEW_SCALE) {
        int percent = (int)round(100 * s->view.zoom);
        cq_priv_update_option(s, CQ_SCALE, cq_priv_clamp(percent, 1, 6400));
        return;
    }
    int *v = s->opts.v;
    if (v[CQ_RASTER_WIDTH] && v[CQ_RASTER_HEIGHT]) {
        v[CQ_RASTER_HEIGHT] = 0;
        return;
    }
    int width;
    int height;
    int status = cq_priv_raster_size(s->drawing, &s->opts, &width, &height);
    if (status < 0) {
        cq_priv_error(s, status);
        return;
    }
    v[CQ_RASTER_WIDTH] = width;
    v[CQ_RASTER_HEIGHT] = height;
}

static int scalar_value(CqStudio *s, CqAction id, int value)
{
    if (value <= 0)
        return CQ_INVALID;
    switch (id) {
    case CQ_ACTION_WIDTH:
        s->target_w = value;
        if (s->aspect && s->image) {
            int w = s->image->width;
            int h = (s->image->height * value + w / 2) / w;
            s->target_h = cq_priv_clamp(h, 1, CQ_SIDE);
        }
        break;
    case CQ_ACTION_HEIGHT:
        s->target_h = value;
        if (s->aspect && s->image) {
            int h = s->image->height;
            int w = (s->image->width * value + h / 2) / h;
            s->target_w = cq_priv_clamp(w, 1, CQ_SIDE);
        }
        break;
    case CQ_ACTION_NAME_DPI:
        return cq_options_set(&s->opts, CQ_DPI, value);
    case CQ_ACTION_NAME_SCALE:
        return cq_options_set(&s->opts, CQ_SCALE, value);
    case CQ_ACTION_RENDER_WIDTH:
    case CQ_ACTION_RENDER_HEIGHT: {
        int *v = s->opts.v;
        int width = id == CQ_ACTION_RENDER_WIDTH;
        if (!v[CQ_RASTER_WIDTH] || !v[CQ_RASTER_HEIGHT])
            v[width ? CQ_RASTER_HEIGHT : CQ_RASTER_WIDTH] = 0;
        CqKey key = width ? CQ_RASTER_WIDTH : CQ_RASTER_HEIGHT;
        return cq_options_set(&s->opts, key, value);
    }
    case CQ_ACTION_CUSTOM_COUNT:
        if (value > CQ_PALETTE)
            return CQ_INVALID;
        cq_priv_update_option(s, CQ_COLORS, value);
        break;
    default:
        return CQ_INVALID;
    }
    return CQ_OK;
}

int cq_priv_apply_field(CqStudio *s)
{
    CqField *f = &s->field;
    if (!f->changed &&
        (f->id == CQ_ACTION_NAME_SCALE || f->id == CQ_ACTION_RENDER_WIDTH ||
         f->id == CQ_ACTION_RENDER_HEIGHT)) {
        cq_priv_blur(s);
        return CQ_OK;
    }
    int code = CQ_OK;
    switch (f->id) {
    case CQ_ACTION_NONE:
        return CQ_OK;
    case CQ_ACTION_FILE_NAME:
    case CQ_ACTION_PATH_TEXT:
        code = cq_priv_copy_string(s->target, f->text);
        break;
    case CQ_ACTION_NAME_PRESET: {
        int saved = s->preset_tab == CQ_FAVORITES;
        int count = saved ? s->favorites.count : s->preset_count;
        if (s->renaming < 0 || s->renaming >= count)
            return CQ_INVALID;
        CqPreset *p = (saved ? s->favorites.items : s->presets) + s->renaming;
        size_t n = strlen(f->text);
        if (n >= sizeof(p->name))
            return CQ_LIMIT;
        (void)memcpy(p->name, f->text, n + 1);
        break;
    }
    case CQ_ACTION_RGB_FIELD: {
        uint32_t color;
        code = cq_priv_color_parse(f->text, strlen(f->text), &color);
        if (!code)
            cq_priv_color_action(s, CQ_ACTION_RGB_FIELD, 1);
        break;
    }
    default:
        code = scalar_value(s, f->id, cq_priv_number_parse(f->text, CQ_SIDE));
        break;
    }
    if (!code)
        cq_priv_blur(s);
    return code;
}

static int backward(const char *text, int i)
{
    for (int j = 0; i > 0 && j < 4; ++j) {
        --i;
        if (((unsigned char)text[i] & 192u) != 128u)
            break;
    }
    return i;
}

static int forward(const char *text, int i)
{
    if (!text[i])
        return i;
    int length;
    (void)cq_priv_utf8(text + i, &length);
    return i + length;
}

static void remove_text(CqField *f, int first, int end)
{
    size_t n = strlen(f->text);
    assert(first <= end && first >= 0);
    assert((size_t)end <= n);
    (void)memmove(f->text + first, f->text + end, n - (size_t)end + 1);
    f->cursor_bytes = first;
    if (first < end)
        f->changed = 1;
    f->selected = 0;
}

void cq_priv_edit_key(CqStudio *s, int key, int control)
{
    CqField *f = &s->field;
    int n = (int)strlen(f->text);
    if (control && key == 'a') {
        f->selected = 1;
        f->cursor_bytes = n;
    } else if (control && key == 'v') {
        s->paste = 2;
    } else if (control && key == 'c') {
        s->copy = 2;
    } else if (key == CQ_KEY_BACK || key == CQ_KEY_DELETE) {
        if (f->selected)
            remove_text(f, 0, n);
        else if (key == CQ_KEY_BACK)
            remove_text(f, backward(f->text, f->cursor_bytes), f->cursor_bytes);
        else
            remove_text(f, f->cursor_bytes, forward(f->text, f->cursor_bytes));
    } else if (key == CQ_KEY_HOME || key == CQ_KEY_LEFT) {
        f->cursor_bytes = key == CQ_KEY_HOME || f->selected ?
                              0 :
                              backward(f->text, f->cursor_bytes);
        f->selected = 0;
    } else if (key == CQ_KEY_END || key == CQ_KEY_RIGHT) {
        f->cursor_bytes = key == CQ_KEY_END || f->selected ?
                              n :
                              forward(f->text, f->cursor_bytes);
        f->selected = 0;
    }
    s->dirty = 1;
}

static int allowed(CqAction id, int code)
{
    if (id == CQ_ACTION_PATH_TEXT || id == CQ_ACTION_FILE_NAME ||
        id == CQ_ACTION_NAME_PRESET)
        return code >= 32 && code != 127 && code != 0xfffd;
    if (id == CQ_ACTION_RGB_FIELD &&
        (code == '#' || (code >= 'A' && code <= 'F') ||
         (code >= 'a' && code <= 'f')))
        return 1;
    return code >= '0' && code <= '9';
}

void cq_priv_input(CqStudio *s, const char *text)
{
    CqField *f = &s->field;
    if (!text || f->id == CQ_ACTION_NONE || s->modal == CQ_CONFIRM_MODAL ||
        s->modal == CQ_ERROR_MODAL)
        return;

    int capacity_bytes = f->id == CQ_ACTION_NAME_PRESET ?
                             (int)sizeof s->presets[0].name :
                             CQ_PATH;
    int len_bytes = f->selected ? 0 : (int)strlen(f->text);
    int available = capacity_bytes - len_bytes - 1;
    char input[CQ_PATH];
    int used_bytes = 0;

    /* Stage whole characters before touching the selection. This also
       allows a paste from a substring of the field itself. */
    for (int i = 0; i < CQ_PATH && text[i];) {
        int n;
        int code = cq_priv_utf8(text + i, &n);
        if (allowed(f->id, code)) {
            if (n > available - used_bytes)
                break;
            memcpy(input + used_bytes, text + i, (size_t)n);
            used_bytes += n;
        }
        i += n;
    }
    if (!used_bytes)
        return;
    if (f->selected) {
        f->cursor_bytes = 0;
        f->text[0] = '\0';
        f->selected = 0;
    }
    assert(f->cursor_bytes >= 0 && f->cursor_bytes <= len_bytes);
    char *start = f->text + f->cursor_bytes;
    memmove(start + used_bytes, start,
            (size_t)(len_bytes - f->cursor_bytes) + 1);
    memcpy(start, input, (size_t)used_bytes);
    f->cursor_bytes += used_bytes;
    f->changed = 1;
    s->dirty = 1;
}
