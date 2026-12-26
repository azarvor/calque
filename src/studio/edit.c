#include "studio.h"

#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

enum { CQ_MAX_RUNS = 1048576 };

void cq_priv_history_uninit(CqHistory *h)
{
    free(h->runs);
    free(h->queue);
    free(h->buffer);
    *h = (CqHistory){0};
}

static int runs_init(CqHistory *h, int n)
{
    assert(n > 0 && n <= CQ_PIXELS);
    if (h->runs)
        return CQ_OK;
    h->capacity = cq_priv_clamp(n * 4, 4096, CQ_MAX_RUNS);
    h->runs = cq_priv_array_alloc(h->capacity, sizeof(*h->runs));
    return h->runs ? CQ_OK : CQ_MEMORY;
}

static int history_init(CqHistory *h, CqDrawing *d)
{
    int n = d->width * d->height;
    assert(d->count > 0 && d->count <= CQ_PIXELS);
    assert(n > 0 && n <= CQ_PIXELS);
    if (runs_init(h, n) < 0)
        return CQ_MEMORY;
    h->allocated = d->count + CQ_MAX_PAINT;
    h->queue = cq_priv_array_alloc(n, sizeof(*h->queue));
    h->buffer = cq_priv_array_alloc(n, sizeof(*h->buffer));
    uint32_t *colors = cq_priv_array_alloc(h->allocated, sizeof(*colors));
    if (!h->queue || !h->buffer || !colors) {
        free(h->queue);
        free(h->buffer);
        h->queue = NULL;
        h->buffer = NULL;
        free(colors);
        return CQ_MEMORY;
    }
    (void)memcpy(colors, d->colors, (size_t)d->count * sizeof(*colors));
    free(d->colors);
    d->colors = colors;
    return CQ_OK;
}

static int prepare(CqStudio *s)
{
    CqDrawing *d = s->drawing;
    CqHistory *h = &s->history;
    if (!d || s->work || h->painting)
        return CQ_INVALID;
    if (!h->buffer) {
        int status = history_init(h, d);
        if (status < 0)
            return status;
    }
    h->paint_count = d->count;
    h->changed = 0;
    return CQ_OK;
}

int cq_priv_begin_paint(CqStudio *s, uint32_t color)
{
    int status = prepare(s);
    if (status < 0)
        return status;
    CqDrawing *d = s->drawing;
    CqHistory *h = &s->history;
    h->paint_id = d->count;
    for (int i = 0; i < d->count; ++i) {
        if (d->colors[i] == color) {
            h->paint_id = i;
            break;
        }
    }
    if (h->paint_id == d->count) {
        if (d->count >= h->allocated)
            return CQ_LIMIT;
        h->added[0] = color;
        ++h->paint_count;
    }
    int n = d->width * d->height;
    (void)memcpy(h->buffer, d->labels, (size_t)n * sizeof(*d->labels));
    h->painting = 1;
    return CQ_OK;
}

static void stamp(CqStudio *s, int x, int y)
{
    CqDrawing *d = s->drawing;
    CqHistory *h = &s->history;
    int r = s->view.radius - 1;
    assert(h->painting && r >= 0 && r <= 127);
    assert(h->paint_id >= 0 && h->paint_id < h->paint_count);
    int top = cq_priv_clamp(y - r, 0, d->height);
    int bottom = cq_priv_clamp(y + r + 1, 0, d->height);
    for (int j = top; j < bottom; ++j) {
        int span = (int)sqrt(r * (r + 1) - (j - y) * (j - y));
        int left = cq_priv_clamp(x - span, 0, d->width);
        int right = cq_priv_clamp(x + span + 1, 0, d->width);
        for (int k = left; k < right; ++k) {
            int i = j * d->width + k;
            if (h->buffer[i] != h->paint_id) {
                h->buffer[i] = h->paint_id;
                h->changed = 1;
            }
        }
    }
}

void cq_priv_stamp(CqStudio *s, double x, double y, double to_x, double to_y)
{
    const CqDrawing *d = s->drawing;
    assert(s->history.painting && d);
    if (!(x >= 0 && x < d->width && y >= 0 && y < d->height && to_x >= 0 &&
          to_x < d->width && to_y >= 0 && to_y < d->height))
        return;
    s->dirty = 1;
    if ((int)x == (int)to_x && (int)y == (int)to_y) {
        stamp(s, (int)x, (int)y);
        return;
    }
    double dx = to_x - x;
    double dy = to_y - y;
    int count = (int)(4 * sqrt(dx * dx + dy * dy));
    assert(count >= 0 && count <= 6 * CQ_SIDE);
    /* At high zoom, motion under half a pixel can cross a boundary between
       samples. */
    if (count < 2) {
        stamp(s, (int)to_x, (int)to_y);
        return;
    }
    int last_x = -1;
    int last_y = -1;
    for (int i = 0; i < count; ++i) {
        double t = (double)i / (count - 1);
        int u = (int)(x + dx * t);
        int v = (int)(y + dy * t);
        if (u != last_x || v != last_y)
            stamp(s, u, v);
        last_x = u;
        last_y = v;
    }
}

static void forget(CqHistory *h, int count)
{
    assert(count > 0 && count <= h->position);
    assert(h->count == h->position && h->count <= CQ_MAX_SAVE);
    CqMark m = h->marks[count - 1];
    int drop = m.first + m.count;
    h->used -= drop;
    h->count -= count;
    h->position = h->count;
    h->dropped = 1;
    h->saved = h->saved < count ? -1 : h->saved - count;
    if (h->used && drop)
        (void)memmove(h->runs, h->runs + drop,
                      (size_t)h->used * sizeof(*h->runs));
    for (int i = 0; i < h->count; ++i) {
        h->marks[i] = h->marks[i + count];
        h->marks[i].first -= drop;
    }
}

static void record(CqHistory *h, CqMark mark)
{
    if (h->position < h->count) {
        h->used = h->marks[h->position].first;
        h->count = h->position;
        if (h->saved > h->position)
            h->saved = -1;
    }
    int remove = h->count == CQ_MAX_SAVE ? 1 : 0;
    for (int i = 0; i < h->count && h->used + mark.count > h->capacity; ++i) {
        remove = i + 1;
        CqMark item = h->marks[i];
        if (h->used - (item.first + item.count) + mark.count <= h->capacity)
            break;
    }
    if (remove)
        forget(h, remove);
    mark.first = h->used;
    h->marks[h->count++] = mark;
    h->used += mark.count;
    h->position = h->count;
    assert(h->used <= h->capacity);
    assert(h->count <= CQ_MAX_SAVE);
}

static int differences(const int *before, const int *after, int n,
                       CqEditRun *runs)
{
    int count = 0;
    for (int i = 0; i < n;) {
        if (before[i] == after[i]) {
            ++i;
            continue;
        }
        int j = i + 1;
        for (; j < n && before[j] == before[i] && after[j] == after[i]; ++j)
            continue;
        if (runs)
            runs[count] = (CqEditRun){i, j - i, before[i], after[i]};
        ++count;
        i = j;
    }
    return count;
}

/* A fragment still fully covered by the same mask stays hidden. Painting or
   merging it with a visible area reveals it. */
static void carry_masks(const CqDrawing *old, CqDrawing *next)
{
    if (!old->paths.pick.hidden)
        return;
    const int *before = old->paths.pick.map;
    const int *after = next->paths.pick.map;
    CqPickFace *faces = next->paths.pick.faces;
    assert(faces && old->paths.pick.faces);
    assert(old->width == next->width && old->height == next->height);
    for (int i = 0; i < next->width * next->height; ++i) {
        int id = before ? before[i] : 0;
        if (old->labels[i] != next->labels[i] ||
            !cq_priv_hidden(&old->paths, id))
            faces[after ? after[i] : 0].visited = 1;
    }
    for (int i = 0; i < next->paths.components; ++i) {
        if (!faces[i].visited)
            cq_priv_face_hide(&next->paths, i, 1);
    }
}

static void restore_masks(CqPaths *paths, const CqHistory *h, const CqMark *m)
{
    int start = m->first + m->count - m->masks;
    assert(start >= m->first && start + m->masks <= h->used);
    assert(!paths->pick.hidden);
    for (int i = start; i < start + m->masks; ++i)
        cq_priv_face_hide(paths, h->runs[i].index, 1);
}

/* Trace a copy of the map so errors leave the old geometry, colors and undo
   stack intact. */
static int rebuild(CqStudio *s, int count, const CqMark *undo)
{
    CqDrawing *d = s->drawing;
    CqHistory *h = &s->history;
    CqDrawing draft = *d;
    draft.count = count;
    draft.labels = h->buffer;
    draft.paths = (CqPaths){0};
    const CqImage *grid = s->filtered ? s->filtered : s->image;
    int status = cq_priv_paths_init(&draft, grid);
    if (status < 0)
        return status;
    if (undo)
        restore_masks(&draft.paths, h, undo);
    else
        carry_masks(d, &draft);
    cq_priv_paths_uninit(&d->paths);
    h->buffer = d->labels;
    *d = draft;
    return CQ_OK;
}

static void changed(CqStudio *s)
{
    s->view.stale = 1;
    s->view.selected = cq_priv_clamp(s->view.selected, 0,
                                     s->drawing->count - 1);
    s->edited = s->history.position != s->history.saved;
    s->dirty = 1;
}

static int save_masks(const CqPaths *p, int *ids)
{
    int count = 0;
    if (p->pick.hidden) {
        for (int i = 0; i < p->components; ++i) {
            if (cq_priv_hidden(p, i))
                ids[count++] = i;
        }
    }
    assert(count == p->pick.hidden);
    return count;
}

int cq_priv_finish_paint(CqStudio *s, int commit)
{
    CqHistory *h = &s->history;
    if (!h->painting)
        return CQ_INVALID;
    h->painting = 0;
    s->dirty = 1;
    if (!commit || !h->changed)
        return CQ_OK;
    CqDrawing *d = s->drawing;
    int n = d->width * d->height;
    int count = differences(d->labels, h->buffer, n, NULL);
    if (!count)
        return CQ_OK;
    if (count > h->capacity - d->paths.pick.hidden)
        return CQ_LIMIT;
    int masks = save_masks(&d->paths, h->queue);
    int before = d->count;
    uint32_t backup[CQ_MAX_PAINT];
    int extra = h->paint_count - before;
    assert(extra >= 0 && extra <= CQ_MAX_PAINT);
    assert(h->paint_count <= h->allocated);
    size_t size = (size_t)extra * sizeof(*backup);
    (void)memcpy(backup, d->colors + before, size);
    (void)memcpy(d->colors + before, h->added, size);
    int status = rebuild(s, h->paint_count, NULL);
    if (status < 0) {
        (void)memcpy(d->colors + before, backup, size);
        return status;
    }
    CqMark m = {.kind = CQ_CHANGE_LABELS,
                .count = count + masks,
                .masks = masks,
                .previous = before,
                .current = d->count};
    record(h, m);
    CqEditRun *runs = h->runs + h->used - m.count;
    int written = differences(h->buffer, d->labels, n, runs);
    for (int i = 0; i < masks; ++i)
        runs[count + i] = (CqEditRun){.index = h->queue[i]};
    assert(written == count);
    changed(s);
    return written == count ? CQ_OK : CQ_GEOMETRY;
}

int cq_priv_recolor(CqStudio *s, int index, uint32_t color)
{
    CqDrawing *d = s->drawing;
    if (!d || index < 0 || index >= d->count)
        return CQ_INVALID;
    if (d->colors[index] == color)
        return CQ_OK;
    if (s->work || s->history.painting)
        return CQ_INVALID;
    CqMark m = {.kind = CQ_CHANGE_COLOR,
                .slot = index,
                .from = d->colors[index],
                .to = color};
    record(&s->history, m);
    d->colors[index] = color;
    changed(s);
    return CQ_OK;
}

int cq_priv_toggle_shape(CqStudio *s, CqPoint at)
{
    CqDrawing *d = s->drawing;
    if (!d || s->work || s->history.painting)
        return CQ_INVALID;
    int id = cq_priv_face_at(d, at);
    if (id < 0)
        return id;
    cq_priv_face_hide(&d->paths, id, !cq_priv_hidden(&d->paths, id));
    record(&s->history, (CqMark){.kind = CQ_CHANGE_VISIBILITY, .slot = id});
    changed(s);
    return CQ_OK;
}

static void show_all(CqPaths *paths)
{
    for (int i = 0; i < paths->components; ++i)
        cq_priv_face_hide(paths, i, 0);
}

int cq_priv_reveal_shapes(CqStudio *s)
{
    CqDrawing *d = s->drawing;
    CqHistory *h = &s->history;
    if (!d || s->work || h->painting)
        return CQ_INVALID;
    CqPaths *p = &d->paths;
    if (!p->pick.hidden)
        return CQ_OK;
    int status = runs_init(h, d->width * d->height);
    if (status < 0)
        return status;
    if (p->pick.hidden > h->capacity)
        return CQ_LIMIT;
    CqMark m = {.kind = CQ_REVEAL_SHAPES,
                .count = p->pick.hidden,
                .masks = p->pick.hidden};
    record(h, m);
    int j = h->used - m.count;
    for (int i = 0; i < p->components; ++i) {
        if (cq_priv_hidden(p, i))
            h->runs[j++] = (CqEditRun){.index = i};
    }
    assert(j == h->used);
    show_all(p);
    changed(s);
    return CQ_OK;
}

int cq_priv_history(CqStudio *s, int delta)
{
    CqHistory *h = &s->history;
    CqDrawing *d = s->drawing;
    int index = delta < 0 ? h->position - 1 : h->position;
    if (!d || s->work || h->painting || index < 0 || index >= h->count)
        return CQ_INVALID;
    CqMark m = h->marks[index];
    if (m.kind == CQ_CHANGE_COLOR) {
        d->colors[m.slot] = delta < 0 ? m.from : m.to;
    } else if (m.kind == CQ_CHANGE_VISIBILITY) {
        cq_priv_face_hide(&d->paths, m.slot,
                          !cq_priv_hidden(&d->paths, m.slot));
    } else if (m.kind == CQ_REVEAL_SHAPES) {
        if (delta < 0)
            restore_masks(&d->paths, h, &m);
        else
            show_all(&d->paths);
    } else {
        int n = d->width * d->height;
        (void)memcpy(h->buffer, d->labels, (size_t)n * sizeof(*d->labels));
        for (int k = 0; k < m.count - m.masks; ++k) {
            CqEditRun r = h->runs[m.first + k];
            int value = delta < 0 ? r.before : r.after;
            for (int i = 0; i < r.length; ++i)
                h->buffer[r.index + i] = value;
        }
        int count = delta < 0 ? m.previous : m.current;
        int status = rebuild(s, count, delta < 0 ? &m : NULL);
        if (status < 0)
            return status;
    }
    h->position += delta < 0 ? -1 : 1;
    changed(s);
    return CQ_OK;
}

/* Keep an unchanged pixel's index even if the palette has duplicate entries. */
static int map_color(CqStudio *s, uint32_t color, int *slots, unsigned mask,
                     int supplied)
{
    CqDrawing *d = s->drawing;
    CqHistory *h = &s->history;
    uint32_t key = (color ^ (color >> 16)) * 0x9e3779b1u;
    key ^= key >> 15;
    for (unsigned j = 0; j <= mask; ++j) {
        unsigned index = (key + j) & mask;
        int id = slots[index] - 1;
        if (id < 0) {
            if (supplied < 0) {
                if (h->paint_count >= h->allocated)
                    return CQ_LIMIT;
                supplied = h->paint_count++;
                h->added[supplied - d->count] = color;
            }
            slots[index] = supplied + 1;
            return supplied;
        }
        uint32_t existing = id < d->count ? d->colors[id] :
                                            h->added[id - d->count];
        if (existing == color)
            return id;
    }
    return CQ_LIMIT;
}

int cq_priv_import_labels(CqStudio *s, const CqImage *image)
{
    CqDrawing *d = s->drawing;
    if (!d || d->width != image->width || d->height != image->height)
        return CQ_INVALID;
    int status = prepare(s);
    if (status < 0)
        return status;
    CqHistory *h = &s->history;
    int capacity = 1024;
    for (int k = 0; k < 16 && capacity < h->allocated * 2; ++k)
        capacity *= 2;
    int *slots = cq_priv_array_alloc(capacity, sizeof(*slots));
    if (!slots)
        return CQ_MEMORY;
    unsigned mask = (unsigned)capacity - 1u;
    for (int i = 0; i < d->count && status >= 0; ++i)
        status = map_color(s, d->colors[i], slots, mask, i);
    for (int i = 0; i < d->width * d->height && status >= 0; ++i) {
        uint32_t color = image->pixels[i];
        if (color == d->colors[d->labels[i]]) {
            h->buffer[i] = d->labels[i];
        } else {
            status = map_color(s, color, slots, mask, -1);
            h->buffer[i] = status;
            h->changed = 1;
        }
    }
    free(slots);
    if (status < 0)
        return status;
    h->painting = 1;
    return cq_priv_finish_paint(s, 1);
}
