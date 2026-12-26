#include "studio.h"

#include <assert.h>
#include <string.h>

enum { CQ_NOT_STARTED = 1, CQ_PREVIEW_SIDE = 26 };

void cq_priv_batch_prepare(CqStudio *s)
{
    CqBatch *b = &s->batch;
    if (!b->destination[0]) {
        int status = cq_priv_current_dir(b->destination);
        if (status < 0) {
            cq_priv_error(s, status);
            return;
        }
    }
    s->modal = CQ_BATCH_MODAL;
    s->dirty = 1;
}

int cq_priv_batch_add(CqStudio *s, const char *path)
{
    CqBatch *b = &s->batch;
    if (b->running || !path || !path[0])
        return CQ_INVALID;
    for (int i = 0; i < b->count; ++i) {
        if (!strcmp(path, b->items[i].path))
            return CQ_OK;
    }
    if (b->count >= CQ_MAX_BATCH)
        return CQ_LIMIT;
    CqBatchItem *item = &b->items[b->count];
    int status = cq_priv_copy_string(item->path, path);
    if (status == CQ_OK) {
        item->result = CQ_NOT_STARTED;
        item->preview_status = CQ_NOT_STARTED;
        b->scroll = b->count++;
        s->dirty = 1;
    }
    return status;
}

static int directory(CqStudio *s)
{
    CqBrowser *b = &s->browser;
    int before = s->batch.count;
    for (int i = 0; i < b->count; ++i) {
        if (b->entries[i].directory)
            continue;
        char path[CQ_PATH];
        int status = cq_priv_join(path, b->folder,
                                  b->names + b->entries[i].name);
        if (status == CQ_OK)
            status = cq_priv_batch_add(s, path);
        if (status < 0)
            return status;
    }
    return s->batch.count > before ? CQ_OK : CQ_INVALID;
}

static void preview(CqBatchItem *item, const CqImage *image)
{
    int w = image->width;
    int h = image->height;
    int side = w > h ? w : h;
    assert(w > 0 && h > 0 && w <= CQ_SIDE && h <= CQ_SIDE);
    assert(!item->preview && side > 0);
    item->width = w;
    item->height = h;
    int dw = (CQ_PREVIEW_SIDE * w + side / 2) / side;
    int dh = (CQ_PREVIEW_SIDE * h + side / 2) / side;
    item->preview = cq_priv_resize_alloc(image, dw ? dw : 1, dh ? dh : 1,
                                         &item->preview_status);
}

void cq_priv_batch_preview(CqStudio *s, int lines)
{
    CqBatch *b = &s->batch;
    int loaded = 0;
    assert(b->scroll >= 0 && b->scroll <= b->count);
    assert(lines > 0 && lines <= CQ_MAX_BATCH);
    /* Read at most one file between window event updates. */
    for (int i = b->scroll; i < b->count && i < b->scroll + lines; ++i) {
        CqBatchItem *item = &b->items[i];
        if (item->preview_status != CQ_NOT_STARTED)
            continue;
        if (loaded) {
            s->dirty = 1;
            return;
        }
        CqImage *image = cq_image_read(item->path, 0, &item->preview_status);
        if (image)
            preview(item, image);
        cq_image_free(&image);
        loaded = 1;
    }
}

static void remove_items(CqBatch *b, CqAction action, int index)
{
    int kept = 0;
    assert(b->count >= 0 && b->count <= CQ_MAX_BATCH);
    for (int i = 0; i < b->count; ++i) {
        CqBatchItem *item = &b->items[i];
        if (action == CQ_ACTION_CLEAR_LIST ||
            (action == CQ_ACTION_REMOVE_FILE && i == index) ||
            (action == CQ_ACTION_REMOVE_MARKED && item->marked)) {
            cq_image_free(&item->preview);
            b->completed -= item->result == CQ_OK;
            b->errors -= item->result < 0;
            b->marked -= item->marked;
            continue;
        }
        if (i != kept)
            b->items[kept] = *item;
        ++kept;
    }
    for (int i = kept; i < b->count; ++i)
        b->items[i] = (CqBatchItem){0};
    b->count = kept;
    b->scroll = cq_priv_clamp(b->scroll, 0, kept);
    assert(b->completed + b->errors <= kept && b->marked <= kept);
}

void cq_priv_batch_clear(CqBatch *b)
{
    remove_items(b, CQ_ACTION_CLEAR_LIST, 0);
}

void cq_priv_batch_action(CqStudio *s, CqAction action, int value)
{
    CqBatch *b = &s->batch;
    if (b->running || s->work)
        return;
    if (action == CQ_ACTION_ADD_DIRECTORY) {
        int status = directory(s);
        s->modal = CQ_BATCH_MODAL;
        cq_priv_error(s, status);
    } else if (action == CQ_ACTION_CLEAR_LIST ||
               action == CQ_ACTION_REMOVE_FILE ||
               action == CQ_ACTION_REMOVE_MARKED) {
        remove_items(b, action, value);
    } else if (action == CQ_ACTION_MARK_FILE && value >= 0 &&
               value < b->count) {
        CqBatchItem *item = &b->items[value];
        item->marked = !item->marked;
        b->marked += item->marked ? 1 : -1;
    } else if (action == CQ_ACTION_MARK_ALL) {
        int marked = b->marked != b->count;
        for (int i = 0; i < b->count; ++i)
            b->items[i].marked = marked;
        b->marked = marked ? b->count : 0;
    } else if (action == CQ_ACTION_START_BATCH && b->count > 0) {
        b->running = 1;
        b->index = 0;
        b->errors = 0;
        b->completed = 0;
        s->progress = 0;
        s->stage = CQ_STAGE_PREPARING;
        for (int i = 0; i < b->count; ++i)
            b->items[i].result = CQ_NOT_STARTED;
    }
    s->dirty = 1;
}

static int begin(CqStudio *s)
{
    CqBatch *b = &s->batch;
    CqBatchItem *item = &b->items[b->index];
    CqFormats types = cq_priv_formats(s);
    int status = cq_priv_batch_names(&s->pending_files, s->outputs, &types,
                                     b->destination, item->path);
    if (status == CQ_OK)
        status = cq_priv_output_check(&s->pending_files, item->path, 0, 0);
    if (status < 0)
        return status;
    b->image = cq_image_read(item->path, 0, &status);
    if (!b->image)
        return status;
    if (!item->preview)
        preview(item, b->image);
    if (b->shrink && cq_priv_shrink_factor(b->image) > 1) {
        CqImage *small = cq_priv_shrink_alloc(b->image, 0, &status);
        cq_image_free(&b->image);
        if (!small)
            return status;
        b->image = small;
    }
    s->work = cq_priv_work_alloc(b->image, &s->opts, 0, &status);
    return status;
}

static int save(CqStudio *s)
{
    CqDrawing *drawing = cq_priv_work_take(s->work, NULL);
    CqOptions opts = s->opts;
    opts.v[CQ_REPLACE] = 0;
    int code = cq_priv_output_write(&s->pending_files, drawing, NULL, &opts);
    cq_drawing_free(&drawing);
    return code;
}

static void finish(CqStudio *s, int status)
{
    CqBatch *b = &s->batch;
    cq_priv_work_free(&s->work);
    cq_image_free(&b->image);
    b->items[b->index++].result = status;
    b->completed += status == CQ_OK;
    b->errors += status < 0;
    s->dirty = 1;
    s->progress = 0;
    if (b->index >= b->count) {
        b->running = 0;
        b->scroll = 0;
        s->stage = CQ_STAGE_FINISHED;
        cq_priv_notice(s, cq_priv_tr(s, CQ_MSG_BATCH_FINISHED));
    } else {
        s->stage = CQ_STAGE_PREPARING;
    }
}

int cq_priv_batch_next(CqStudio *s)
{
    CqBatch *b = &s->batch;
    assert(b->index >= 0 && b->index < b->count);
    assert(b->running && b->count <= CQ_MAX_BATCH);
    if (!s->work) {
        int status = begin(s);
        if (status < 0)
            finish(s, status);
        return b->running;
    }
    int code = cq_priv_work_step(s->work);
    if (code <= 0) {
        finish(s, code < 0 ? code : save(s));
    } else {
        int progress = cq_priv_work_progress(s->work);
        if (s->stage != (CqStage)code || progress != s->progress)
            s->dirty = 1;
        s->progress = progress;
        s->stage = (CqStage)code;
    }
    return b->running;
}
