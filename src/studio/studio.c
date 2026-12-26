#include "studio.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

int cq_priv_copy_string(char *dest, const char *src)
{
    size_t length = strlen(src);
    if (length >= CQ_PATH)
        return CQ_LIMIT;
    (void)memmove(dest, src, length + 1);
    return CQ_OK;
}

const char *cq_priv_basename(const char *path)
{
    const char *name = path;
    for (int i = 0; i < CQ_PATH && path[i]; ++i) {
        if (path[i] == '/' || path[i] == '\\')
            name = path + i + 1;
    }
    return name;
}

void cq_priv_studio_free(CqStudio **ptr)
{
    if (!ptr || !*ptr)
        return;
    CqStudio *s = *ptr;
    cq_priv_work_free(&s->work);
    cq_priv_history_uninit(&s->history);
    cq_drawing_free(&s->drawing);
    cq_image_free(&s->image);
    cq_image_free(&s->filtered);
    cq_image_free(&s->candidate);
    cq_image_free(&s->unscaled);
    cq_image_free(&s->original);
    cq_image_free(&s->view.cache);
    cq_priv_batch_clear(&s->batch);
    cq_image_free(&s->batch.image);
    cq_image_free(&s->canvas.image);
    cq_image_free(&s->cover);
    cq_priv_ui_free(&s->ui);
    cq_priv_fonts_free(&s->canvas.fonts);
    free(s);
    *ptr = NULL;
}

CqStudio *cq_priv_studio_alloc(int *status)
{
    cq_priv_status(status, CQ_MEMORY);
    CqStudio *s = calloc(1, sizeof(*s));
    if (!s)
        return NULL;
    s->language_count = cq_priv_language_list(s->languages);
    s->canvas.theme = cq_priv_theme(0);
    s->canvas.fonts = cq_priv_fonts_alloc();
    if (s->canvas.fonts)
        s->ui = cq_priv_ui_alloc(s->canvas.fonts);
    if (!s->ui) {
        cq_priv_studio_free(&s);
        return NULL;
    }
    cq_priv_options_init(&s->opts);
    s->applied = s->opts;
    s->view.fit = 1;
    s->view.radius = 1;
    s->batch.shrink = 1;
    s->view.zoom = 1;
    s->view.split = 0.5;
    s->view.view = CQ_VECTOR_VIEW;
    s->hover = -1;
    s->aspect = 1;
    s->mouse.x = -1;
    s->mouse.y = -1;
    s->dirty = 1;
    cq_priv_status(status, CQ_OK);
    return s;
}

int cq_priv_resize(CqStudio *s, int width, int height)
{
    /* Some window systems report zero while minimized. */
    if (!s || width < 0 || height < 0)
        return CQ_INVALID;
    width = width < CQ_MIN_WIDTH ? CQ_MIN_WIDTH : width;
    height = height < CQ_MIN_HEIGHT ? CQ_MIN_HEIGHT : height;
    if (cq_priv_dimensions(width, height) < 0)
        return CQ_LIMIT;
    if (s->canvas.image && width == s->canvas.image->width &&
        height == s->canvas.image->height)
        return CQ_OK;
    int side = width < 970 ? 304 : 340;
    CqRect area = cq_priv_rect(CQ_TOOL_BAR, CQ_TOP_BAR,
                               width - side - CQ_TOOL_BAR,
                               height - CQ_TOP_BAR - CQ_FOOT_BAR);
    int status;
    CqImage *frame = cq_image_alloc(width, height, 0, &status);
    if (!frame)
        return status;
    CqImage *cache = cq_image_alloc(area.w, area.h, 0, &status);
    if (!cache) {
        cq_image_free(&frame);
        return status;
    }
    cq_image_free(&s->canvas.image);
    cq_image_free(&s->view.cache);
    s->canvas.image = frame;
    s->canvas.clip = cq_priv_rect(0, 0, width, height);
    s->view.cache = cache;
    s->pane = cq_priv_rect(area.x + area.w, area.y, side, area.h);
    s->view.origin.x += 0.5 * (area.w - s->view.bounds.w);
    s->view.origin.y += 0.5 * (area.h - s->view.bounds.h);
    s->view.bounds = area;
    if (s->view.fit)
        cq_priv_fit_view(s);
    s->view.stale = 1;
    s->dirty = 1;
    return CQ_OK;
}

void cq_priv_notice(CqStudio *s, const char *text)
{
    (void)cq_priv_caption(s->notice, sizeof(s->notice), "%s", text);
    s->dirty = 1;
}

void cq_priv_dirty(CqStudio *s)
{
    s->dirty = 1;
    s->modified = !s->drawing ||
                  cq_priv_settings_change(&s->applied, &s->opts) !=
                      CQ_UNCHANGED;
    s->notice[0] = '\0';
}

void cq_priv_alert(CqStudio *s, const char *reason)
{
    s->previous = s->modal == CQ_ERROR_MODAL ? CQ_NO_MODAL : s->modal;
    s->modal = CQ_ERROR_MODAL;
    size_t length = strlen(reason);
    int end = length && strchr(".!?", reason[length - 1]);
    (void)cq_priv_caption(s->message, sizeof(s->message), "%s%s", reason,
                          end ? "" : ".");
    s->dirty = 1;
}

void cq_priv_error(CqStudio *s, int code)
{
    if (code < 0 && code != CQ_CANCELLED && s->modal != CQ_ERROR_MODAL)
        cq_priv_alert(s, cq_priv_status_text(&s->language, code));
}

int cq_priv_studio_language(CqStudio *s, const char *name)
{
    if (!name || !*name || strlen(name) >= CQ_PATH || strchr(name, '\n') ||
        strchr(name, '\r'))
        return CQ_INVALID;
    CqLanguageError error;
    int status = cq_priv_language_load(&s->language, name, &error);
    if (status < 0) {
        const char *reason = cq_priv_tr(s, error.reason);
        char detail[CQ_TRANSLATION_BYTES * 2 + 16];
        if (error.line) {
            int n = cq_priv_caption(detail, sizeof(detail),
                                    cq_priv_tr(s, CQ_MSG_LANGUAGE_LINE),
                                    error.line, reason);
            if (n > 0 && (size_t)n < sizeof(detail))
                reason = detail;
        }
        cq_priv_alert(s, reason);
        return status;
    }
    if (!s->language.count)
        name = cq_priv_english(CQ_MSG_LANGUAGE_CODE);
    status = cq_priv_copy_string(s->language_path, name);
    if (status < 0)
        return status;
    ++s->language_revision;
    s->hit_count = 0;
    s->hover = -1;
    s->last_hover = -1;
    s->notice[0] = '\0';
    s->hint[0] = '\0';
    s->modal = CQ_NO_MODAL;
    s->dirty = 1;
    return CQ_OK;
}

void cq_priv_confirm(CqStudio *s, CqAction action, int value,
                     const char *message)
{
    s->previous = s->modal;
    s->modal = CQ_CONFIRM_MODAL;
    s->confirm = action;
    s->confirm_value = value;
    (void)cq_priv_caption(s->message, sizeof(s->message), "%s", message);
    s->dirty = 1;
}

int cq_priv_geometry_only(const CqStudio *s)
{
    if (!s->drawing || s->candidate)
        return 0;
    CqChange change = cq_priv_settings_change(&s->applied, &s->opts);
    return change == CQ_REDRAW || (change == CQ_UNCHANGED && s->history.count);
}

static int launch(CqStudio *s, const CqImage *image, int revert)
{
    assert(image && image->pixels);
    assert(!s->work);
    int code;
    CqOptions opts = revert ? s->applied : s->opts;
    if (image->attributes & CQ_IMAGE_EXAMPLE)
        cq_priv_demo_options(&opts);
    int reuse = !revert && image == s->image && cq_priv_geometry_only(s);
    if (reuse) {
        const CqImage *grid = s->filtered ? s->filtered : image;
        s->work = cq_priv_retrace_alloc(s->drawing, grid, &opts, &code);
    } else {
        s->work = cq_priv_work_alloc(image, &opts, CQ_SELECTABLE, &code);
    }
    if (s->work) {
        s->reverting = revert;
        s->stage = reuse ? CQ_STAGE_OUTLINING : CQ_STAGE_PREPARING;
        s->progress = cq_priv_work_progress(s->work);
        s->modal = CQ_NO_MODAL;
        s->mouse.drag = CQ_NO_DRAG;
        s->dirty = 1;
    }
    return code;
}

int cq_priv_vectorize(CqStudio *s)
{
    if (s->work || !s->image)
        return CQ_INVALID;
    return launch(s, s->image, 0);
}

int cq_priv_revert(CqStudio *s)
{
    if (!s->drawing || s->work || s->candidate || s->history.painting)
        return CQ_INVALID;
    return launch(s, s->image, 1);
}

/* The application takes ownership even on failure. Keep the previous document
   available until the new trace succeeds. */
int cq_priv_accept_image(CqStudio *s, CqImage *image, const char *path,
                         int prompt)
{
    int code = CQ_INVALID;
    if (!s->work && !s->candidate && image && path) {
        code = cq_priv_copy_string(s->waiting, path);
        if (code == CQ_OK && prompt && cq_priv_shrink_factor(image) > 1) {
            s->modal = CQ_LARGE_MODAL;
            s->dirty = 1;
        } else if (code == CQ_OK) {
            code = launch(s, image, 0);
        }
    }
    if (code < 0) {
        cq_image_free(&image);
        return code;
    }
    s->candidate = image;
    s->pasting = 0;
    s->restore = 0;
    return CQ_OK;
}

int cq_priv_process_size(CqStudio *s, int shrink)
{
    if (s->modal != CQ_LARGE_MODAL || !s->candidate || s->work)
        return CQ_INVALID;
    CqImage *next = s->candidate;
    int code;
    if (shrink) {
        next = cq_priv_shrink_alloc(s->candidate, 0, &code);
        if (!next)
            return code;
    }
    code = launch(s, next, 0);
    if (shrink) {
        if (code < 0) {
            cq_image_free(&next);
        } else {
            s->unscaled = s->candidate;
            s->candidate = next;
        }
    }
    return code;
}

int cq_priv_open(CqStudio *s, const char *path)
{
    if (s->work)
        return CQ_INVALID;
    int code;
    CqImage *image = path ? cq_image_read(path, 0, &code) :
                            cq_priv_demo_alloc(&code);
    if (!image)
        return code;
    return cq_priv_accept_image(s, image, path ? path : "", 1);
}

static void recent(CqStudio *s)
{
    if (!s->name[0])
        return;
    int pos = s->recent_count;
    for (int i = 0; i < s->recent_count; ++i) {
        if (!strcmp(s->name, s->recent[i])) {
            pos = i;
            break;
        }
    }
    if (pos == s->recent_count && pos < CQ_MAX_RECENT)
        ++s->recent_count;
    if (pos >= CQ_MAX_RECENT)
        pos = CQ_MAX_RECENT - 1;
    assert(pos >= 0 && pos < CQ_MAX_RECENT);
    if (pos > 0 && (size_t)pos <= SIZE_MAX / sizeof(s->recent[0]))
        (void)memmove(s->recent + 1, s->recent,
                      (size_t)pos * sizeof(s->recent[0]));
    (void)memcpy(s->recent[0], s->name, CQ_PATH);
}

static void replace_image(CqStudio *s)
{
    if (s->restore == 1 && !s->original) {
        s->original = s->image;
        s->image = NULL;
    } else if (s->restore != 1) {
        cq_image_free(&s->original);
        s->original = s->unscaled;
        s->unscaled = NULL;
    }
    cq_image_free(&s->image);
    cq_image_free(&s->cover);
    s->image = s->candidate;
    s->candidate = NULL;
    s->view.crop = (CqRect){0};
    s->view.tool = CQ_PAN_TOOL;
    s->view.split = 0.5;
    s->target_w = s->image->width;
    s->target_h = s->image->height;
    if (!s->restore) {
        s->pasted = s->pasting;
        (void)memcpy(s->name, s->waiting, CQ_PATH);
        s->last_export[0] = '\0';
        recent(s);
    }
    s->restore = 0;
    cq_priv_fit_view(s);
}

static int same_search(const CqStudio *s)
{
    const CqOptions *old = &s->applied;
    const CqOptions *now = &s->opts;
    return old->background == now->background &&
           old->v[CQ_SENSITIVITY] == now->v[CQ_SENSITIVITY] &&
           old->v[CQ_PALETTE_AA] == now->v[CQ_PALETTE_AA] &&
           old->v[CQ_ADVANCED] == now->v[CQ_ADVANCED] &&
           old->v[CQ_CATEGORY] == now->v[CQ_CATEGORY];
}

void cq_priv_propose(CqStudio *s)
{
    if (!s->drawing || !s->image || s->work || s->batch.running)
        return;
    const CqAnalysis *a = &s->drawing->analysis;
    if (a->suggestions.selected && same_search(s)) {
        s->proposals.list = a->suggestions;
        s->proposals.background = s->drawing->background;
        s->modal = CQ_SUGGEST_MODAL;
    } else {
        int status;
        s->work = cq_priv_proposals_alloc(s->image, &s->opts, a, &s->proposals,
                                          &status);
        if (!s->work) {
            cq_priv_error(s, status);
            return;
        }
        s->modal = CQ_NO_MODAL;
        s->stage = CQ_STAGE_PREPARING;
        s->progress = 0;
        s->proposing = 1;
    }
    s->dirty = 1;
}

static void complete(CqStudio *s)
{
    CqImage *filtered;
    CqDrawing *d = cq_priv_work_take(s->work, &filtered);
    assert(d && d->paths.components > 0);
    assert(d->count > 0 && d->labels);
    cq_priv_work_free(&s->work);
    if (d != s->drawing) {
        if (s->drawing && !s->candidate && !d->analysis.suggestions.selected &&
            same_search(s))
            d->analysis.suggestions = s->drawing->analysis.suggestions;
        cq_priv_history_uninit(&s->history);
        cq_drawing_free(&s->drawing);
        cq_image_free(&s->filtered);
        s->filtered = filtered;
        s->drawing = d;
        if (s->candidate)
            replace_image(s);
        s->view.selected = d->count > 1 ? 1 : 0;
        s->palette_page = 0;
        s->edited = 0;
    }
    if (!s->reverting) {
        s->applied = s->opts;
        s->modified = 0;
        cq_priv_remember(s);
    }
    s->reverting = 0;
    s->view.stale = 1;
    s->dirty = 1;
    s->notice[0] = '\0';
    if (s->open_after) {
        s->modal = CQ_EXPORT_MODAL;
        s->open_after = 0;
    }
}

void cq_priv_cancel(CqStudio *s)
{
    cq_priv_work_free(&s->work);
    cq_image_free(&s->candidate);
    cq_image_free(&s->unscaled);
    cq_image_free(&s->batch.image);
    s->batch.running = 0;
    s->reverting = 0;
    s->proposing = 0;
    s->restore = 0;
    s->open_after = 0;
    s->stage = CQ_STAGE_FINISHED;
    s->dirty = 1;
    cq_priv_notice(s, cq_priv_tr(s, CQ_MSG_NOTICE_CANCELLED));
}

int cq_priv_advance(CqStudio *s)
{
    if (s->batch.running)
        return cq_priv_batch_next(s);
    if (!s->work)
        return CQ_OK;
    int code = cq_priv_work_step(s->work);
    if (code < 0) {
        cq_priv_cancel(s);
        cq_priv_error(s, code);
        return code;
    }
    int progress = cq_priv_work_progress(s->work);
    if (s->stage != (CqStage)code || progress != s->progress)
        s->dirty = 1;
    s->stage = (CqStage)code;
    s->progress = progress;
    if (code == CQ_OK && s->proposing) {
        cq_priv_work_free(&s->work);
        s->proposing = 0;
        if (s->proposals.list.selected)
            s->modal = CQ_SUGGEST_MODAL;
        else
            cq_priv_notice(s, cq_priv_tr(s, CQ_MSG_NOTICE_SINGLE_COLOR));
    } else if (code == CQ_OK) {
        complete(s);
    }
    return code;
}

int cq_priv_startup(CqStudio *s, const char *path)
{
    int status = cq_priv_resize(s, 1280, 820);
    if (status < 0)
        return status;
    CqImage *sample = cq_priv_demo_alloc(NULL);
    if (sample) {
        s->cover = cq_priv_resize_alloc(sample, 300, 310, NULL);
        cq_image_free(&sample);
    }
    return path ? cq_priv_open(s, path) : CQ_OK;
}

int cq_priv_capture(CqStudio *s, const char *path)
{
    int maximum = CQ_PIXELS + 2048;
    for (int step = 0; step < maximum && s->work; ++step) {
        int status = cq_priv_advance(s);
        if (status < 0)
            return status;
    }
    if (s->work)
        return CQ_LIMIT;
    cq_priv_frame(s);
    return cq_image_write(s->canvas.image, path, NULL, 0);
}
