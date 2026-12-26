#include "web.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* The page owns this studio. Session files live in the WebAssembly
   in-memory file system. */
enum {
    CQ_WEB_IDLE,
    CQ_WEB_CHOOSE_IMAGE,
    CQ_WEB_CHOOSE_BATCH,
    CQ_WEB_CHOOSE_PALETTE,
    CQ_WEB_CHOOSE_SETTINGS,
    CQ_WEB_CHOOSE_FAVORITES,
    CQ_WEB_CHOOSE_LABELS,
    CQ_WEB_PASTE_IMAGE,
    CQ_WEB_PASTE_TEXT,
    CQ_WEB_COPY_IMAGE,
    CQ_WEB_COPY_TEXT,
    CQ_WEB_CHOOSE_LANGUAGE
};

enum {
    CQ_WEB_DIRTY = 1,
    CQ_WEB_BUSY = 2,
    CQ_WEB_LIGHT = 4,
    CQ_WEB_EDITING = 8,
    CQ_WEB_CLICKABLE = 16,
    CQ_WEB_EDITED = 32,
    CQ_WEB_OVER_IMAGE = 64,
    CQ_WEB_DOCUMENT = 128,
    CQ_WEB_MODAL = 256,
    CQ_WEB_PREVIEW = 512,
    CQ_WEB_ORIGINAL = 1024
};

CqStudio *cq_priv_web_open(int32_t light)
{
    CqStudio *s = cq_priv_studio_alloc(NULL);
    if (!s)
        return NULL;
    s->canvas.theme = cq_priv_theme(light != 0);
    if (cq_priv_startup(s, NULL) < 0)
        cq_priv_studio_free(&s);
    return s;
}

void cq_priv_web_close(CqStudio *s)
{
    cq_priv_studio_free(&s);
}

const char *cq_priv_web_translate(const CqStudio *s, const char *key)
{
    return cq_priv_tr(s, cq_priv_message_id(key));
}

uint32_t cq_priv_web_revision(const CqStudio *s)
{
    return s->language_revision;
}

const char *cq_priv_web_language(const CqStudio *s)
{
    if (*s->language_path)
        return s->language_path;
    return cq_priv_english(CQ_MSG_LANGUAGE_CODE);
}

static int preview(const CqStudio *s)
{
    const CqViewport *view = &s->view;
    return s->drawing && !s->work && !s->batch.running && !s->modal &&
           !s->modified && !s->formats && !s->edited && !view->failed &&
           view->fit && view->tool == CQ_PAN_TOOL &&
           (view->view == CQ_SOURCE_VIEW || view->view == CQ_VECTOR_VIEW);
}

int32_t cq_priv_web_state(const CqStudio *s)
{
    int flags = s->dirty ? CQ_WEB_DIRTY : 0;
    if (s->work || s->batch.running)
        flags |= CQ_WEB_BUSY;
    if (s->canvas.theme->light)
        flags |= CQ_WEB_LIGHT;
    if (s->field.id != CQ_ACTION_NONE)
        flags |= CQ_WEB_EDITING;
    if (s->hover >= 0 && s->hover < s->hit_count) {
        const CqHit *hit = &s->hits[s->hover];
        flags |= hit->action == CQ_ACTION_GRAB ? CQ_WEB_OVER_IMAGE :
                                                 CQ_WEB_CLICKABLE;
    }
    if (s->edited)
        flags |= CQ_WEB_EDITED;
    if (s->drawing)
        flags |= CQ_WEB_DOCUMENT;
    if (s->modal)
        flags |= CQ_WEB_MODAL;
    if (preview(s))
        flags |= CQ_WEB_PREVIEW;
    if (s->view.view == CQ_SOURCE_VIEW)
        flags |= CQ_WEB_ORIGINAL;
    return flags;
}

const uint32_t *cq_priv_web_frame(CqStudio *s)
{
    cq_priv_frame(s);
    return s->canvas.image->pixels;
}

/* On narrow screens the browser crops the rendered page out of the
   studio frame. Fit mode keeps the controls outside this rectangle. */
int32_t cq_priv_web_paper(const CqStudio *s, int32_t axis)
{
    if (!preview(s) || axis < 0 || axis > 3)
        return 0;
    const CqViewport *view = &s->view;
    int x = (int)round(view->origin.x);
    int y = (int)round(view->origin.y);
    int w = (int)round(view->origin.x + view->zoom * s->image->width) - x;
    int h = (int)round(view->origin.y + view->zoom * s->image->height) - y;
    const int paper[] = {x, y, w > 0 ? w : 1, h > 0 ? h : 1};
    return paper[axis];
}

void cq_priv_web_export(CqStudio *s, int32_t format)
{
    if (!preview(s) || format < 0 || format >= CQ_STUDIO_FORMATS)
        return;
    cq_priv_action(s, CQ_ACTION_FORMAT, format);
    cq_priv_action(s, CQ_ACTION_EXPORT, 0);
    if (s->modal == CQ_EXPORT_MODAL)
        cq_priv_action(s, CQ_ACTION_ACCEPT, 0);
}

int32_t cq_priv_web_request(CqStudio *s)
{
    if (s->native_open) {
        s->native_open = 0;
        switch (s->browser.intent) {
        case CQ_BATCH_INPUT:
            return CQ_WEB_CHOOSE_BATCH;
        case CQ_LOAD_PALETTE:
            return CQ_WEB_CHOOSE_PALETTE;
        case CQ_LOAD_SETTINGS:
            return CQ_WEB_CHOOSE_SETTINGS;
        case CQ_LOAD_FAVORITES:
            return CQ_WEB_CHOOSE_FAVORITES;
        case CQ_LOAD_LANGUAGE:
            return CQ_WEB_CHOOSE_LANGUAGE;
        case CQ_IMPORT_LABELS:
            return CQ_WEB_CHOOSE_LABELS;
        default:
            return CQ_WEB_CHOOSE_IMAGE;
        }
    }
    if (s->paste) {
        int action = s->paste == 2 ? CQ_WEB_PASTE_TEXT : CQ_WEB_PASTE_IMAGE;
        s->paste = 0;
        return action;
    }
    if (s->copy) {
        int action = s->copy == 2 ? CQ_WEB_COPY_TEXT : CQ_WEB_COPY_IMAGE;
        s->copy = 0;
        return action;
    }
    return CQ_WEB_IDLE;
}

void cq_priv_web_load(CqStudio *s, const char *path, int32_t kind)
{
    int code;
    switch (kind) {
    case CQ_WEB_CHOOSE_LANGUAGE:
        code = cq_priv_file(s, CQ_LOAD_LANGUAGE, path, 0);
        break;
    case CQ_WEB_CHOOSE_SETTINGS:
        code = cq_priv_file(s, CQ_LOAD_SETTINGS, path, 0);
        break;
    case CQ_WEB_CHOOSE_FAVORITES:
        code = cq_priv_file(s, CQ_LOAD_FAVORITES, path, 0);
        break;
    case CQ_WEB_CHOOSE_PALETTE:
        code = cq_priv_file(s, CQ_LOAD_PALETTE, path, 0);
        break;
    case CQ_WEB_CHOOSE_LABELS:
        code = cq_priv_file(s, CQ_IMPORT_LABELS, path, 0);
        break;
    case CQ_WEB_PASTE_IMAGE: {
        int length = 0;
        unsigned char *data = cq_priv_read(path, &length, &code);
        if (data)
            code = cq_priv_paste_image(s, (CqBytes){data, length});
        free(data);
        break;
    }
    default:
        code = cq_priv_drop(s, path, kind == CQ_WEB_CHOOSE_BATCH);
        break;
    }
    cq_priv_error(s, code);
}

int32_t cq_priv_web_kept(const CqStudio *s, const char *path)
{
    if (!strcmp(path, s->name) || !strcmp(path, s->waiting))
        return 1;
    for (int i = 0; i < s->recent_count; ++i) {
        if (!strcmp(path, s->recent[i]))
            return 1;
    }
    for (int i = 0; i < s->batch.count; ++i) {
        if (!strcmp(path, s->batch.items[i].path))
            return 1;
    }
    return 0;
}

const char *cq_priv_web_text(const CqStudio *s)
{
    return s->field.text;
}

int32_t cq_priv_web_copy(CqStudio *s)
{
    if (!s->drawing)
        return CQ_INVALID;
    int status;
    CqImage *image = cq_drawing_render(s->drawing, 100, 0, &status);
    if (image) {
        CqOptions opts = s->opts;
        opts.v[CQ_REPLACE] = 1;
        status = cq_image_write(image, "/copy.png", &opts, 0);
        cq_image_free(&image);
    }
    cq_priv_error(s, status);
    return status;
}
