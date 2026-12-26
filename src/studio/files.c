#include "studio.h"

#include <assert.h>
#include <string.h>

static const char extensions[CQ_STUDIO_FORMATS][6] = {
    "svg", "pdf", "eps",  "ai",  "emf", "dxf", "png",
    "jpg", "bmp", "tiff", "pam", "tga", "ppm"};

CqFormats cq_priv_formats(const CqStudio *s)
{
    assert(s->format >= 0 && s->format < CQ_STUDIO_FORMATS);
    assert(!s->formats || (s->formats & (1u << s->format)));
    CqFormats list = {.count = 1};
    (void)memcpy(list.ext[0], extensions[s->format], sizeof(list.ext[0]));
    for (int i = 0; i < CQ_STUDIO_FORMATS; ++i) {
        if (i == s->format || !(s->formats & (1u << i)))
            continue;
        assert(list.count < CQ_APP_MAX_OUTPUTS);
        (void)memcpy(list.ext[list.count], extensions[i], sizeof(list.ext[0]));
        ++list.count;
    }
    return list;
}

static int saving(CqIntent intent)
{
    return intent == CQ_SAVE_DRAWING || intent == CQ_SAVE_SOURCE ||
           intent == CQ_SAVE_LABELS || intent == CQ_SAVE_PALETTE ||
           intent == CQ_SAVE_SETTINGS || intent == CQ_SAVE_FAVORITES;
}

static const char *suffix(const CqStudio *s, CqIntent intent)
{
    switch (intent) {
    case CQ_SAVE_SOURCE:
        return "-source.png";
    case CQ_SAVE_LABELS:
        return "-regions.png";
    case CQ_SAVE_PALETTE:
        return ".pal";
    case CQ_SAVE_SETTINGS:
        return ".cq";
    default:
        return s->format >= 6 || (s->formats >> 6) ? "-render" : "";
    }
}

static int suggest(const CqStudio *s, CqIntent intent, char *out)
{
    if (intent == CQ_SAVE_FAVORITES)
        return cq_priv_copy_string(out, "Favorites.cqs");
    const char *path = s->name[0] ? s->name :
                                    (s->pasted ? "Clipboard.png" : "Tiger.png");
    const char *base = cq_priv_basename(path);
#ifdef __EMSCRIPTEN__
    path = base;
#endif
    const char *dot = strrchr(base, '.');
    int length = dot && dot != base ? (int)(dot - path) : (int)strlen(path);
    const char *ext = intent == CQ_SAVE_DRAWING ? extensions[s->format] : "";
    int n = snprintf(out, CQ_PATH, "%.*s%s%s%s", length, path,
                     suffix(s, intent), *ext ? "." : "", ext);
    return n >= 0 && n < CQ_PATH ? CQ_OK : CQ_LIMIT;
}

void cq_priv_export_name(CqStudio *s)
{
    if (suggest(s, CQ_SAVE_DRAWING, s->target) < 0)
        s->target[0] = '\0';
}

static void select_format(CqStudio *s, CqAction action, int value)
{
    assert(s->format >= 0 && s->format < CQ_STUDIO_FORMATS);
    if (action == CQ_ACTION_MULTIPLE_FORMATS) {
        s->formats = s->formats ? 0 : 1u << s->format;
        return;
    }
    if (value < 0 || value >= CQ_STUDIO_FORMATS)
        return;
    if (!s->formats) {
        s->format = value;
        return;
    }
    unsigned bit = 1u << value;
    if (s->formats == bit)
        return;
    s->formats ^= bit;
    if (s->formats & bit) {
        s->format = value;
    } else if (value == s->format) {
        for (int i = 0; i < CQ_STUDIO_FORMATS; ++i) {
            if (s->formats & (1u << i)) {
                s->format = i;
                break;
            }
        }
    }
}

static int set_extension(CqStudio *s, size_t n)
{
    assert(s->format >= 0 && s->format < CQ_STUDIO_FORMATS);
    assert(n < CQ_PATH);
    const char *ext = extensions[s->format];
    size_t count = strlen(ext) + 1;
    if (n + 1 + count > CQ_PATH)
        return CQ_LIMIT;
    s->target[n] = '.';
    (void)memcpy(s->target + n + 1, ext, count);
    return CQ_OK;
}

void cq_priv_select_format(CqStudio *s, CqAction action, int value)
{
    char before[CQ_PATH];
    int custom = s->modal == CQ_EXPORT_MODAL && s->target[0] &&
                 suggest(s, CQ_SAVE_DRAWING, before) == CQ_OK &&
                 strcmp(before, s->target);
    select_format(s, action, value);
    if (s->modal != CQ_EXPORT_MODAL)
        return;
    if (!custom) {
        cq_priv_export_name(s);
        return;
    }
    /* Keep the directory and typed name when changing formats. */
    const char *base = cq_priv_basename(s->target);
    const char *dot = strrchr(base, '.');
    size_t n = dot && dot != base && cq_priv_format(base) != CQ_FMT_UNKNOWN ?
                   (size_t)(dot - s->target) :
                   strlen(s->target);
    cq_priv_error(s, set_extension(s, n));
}

static int defaults(CqStudio *s, CqIntent intent)
{
    CqBrowser *b = &s->browser;
    b->intent = intent;
    b->origin = s->modal;
    b->suggested[0] = '\0';
    if (!b->folder[0]) {
        int status = cq_priv_current_dir(b->folder);
        if (status < 0)
            return status;
    }
    if (!saving(intent))
        return CQ_OK;
    if (intent != CQ_SAVE_DRAWING || !s->target[0]) {
        int code = suggest(s, intent, s->target);
        if (code < 0)
            return code;
    }
    const char *base = cq_priv_basename(s->target);
    if (base != s->target) {
        char dir[CQ_PATH];
        int code = cq_priv_copy_string(dir, s->target);
        if (code < 0)
            return code;
        cq_priv_parent(dir);
        if (cq_priv_directory(dir)) {
            code = cq_priv_copy_string(b->folder, dir);
            if (code < 0)
                return code;
        }
    }
    return cq_priv_copy_string(b->suggested, base);
}

static int change_folder(CqStudio *s, const char *path)
{
    CqBrowser *b = &s->browser;
    int code = cq_priv_read_dir(b, path);
    if (code < 0)
        return code;
    if (saving(b->intent))
        return cq_priv_join(s->target, b->folder, b->suggested);
    return cq_priv_copy_string(s->target, b->folder);
}

static int browse(CqStudio *s, CqIntent intent)
{
    int status = defaults(s, intent);
    if (status < 0)
        return status;
    cq_priv_blur(s);
#ifdef __EMSCRIPTEN__
    if (saving(intent))
        return cq_priv_submit(s, 0);
    s->native_open = 1;
    return CQ_OK;
#elif defined(_WIN32)
    if (intent != CQ_BATCH_FOLDER) {
        s->native_open = 1;
        return CQ_OK;
    }
#endif
    CqBrowser *b = &s->browser;
    status = change_folder(s, b->folder);
    if (status < 0) {
        char path[CQ_PATH];
        status = cq_priv_current_dir(path);
        if (status == CQ_OK)
            status = change_folder(s, path);
    }
    if (status == CQ_OK)
        s->modal = CQ_FILE_MODAL;
    return status;
}

static int labels(CqStudio *s, const char *path, int save,
                  const CqOptions *opts)
{
    int status;
    CqImage *image = save ? cq_drawing_render(s->drawing, 0, 0, &status) :
                            cq_image_read(path, 0, &status);
    if (!image)
        return status;
    if (save)
        status = cq_image_write(image, path, opts, 0);
    else
        status = cq_priv_import_labels(s, image);
    cq_image_free(&image);
    return status;
}

static int save_drawing(CqStudio *s, const char *path, const CqOptions *opts)
{
    CqFormats list = cq_priv_formats(s);
    if (list.count == 1)
        return cq_drawing_write(s->drawing, path, opts, 0);
    const char *base = cq_priv_basename(path);
    const char *dot = strrchr(base, '.');
    char name[8] = "x.";
    (void)memcpy(name + 2, list.ext[0], sizeof(list.ext[0]));
    if (!dot || dot == base || cq_priv_format(base) != cq_priv_format(name))
        return CQ_FORMAT;
    int length = (int)(dot - path);
    CqOutputs *out = &s->pending_files;
    out->confirmed = opts->v[CQ_REPLACE] ? s->confirmed : NULL;
    out->count = list.count;
    out->path[0] = path;
    assert(length > 0 && length < CQ_PATH);
    assert(list.count <= CQ_STUDIO_FORMATS);
    for (int i = 1; i < list.count; ++i) {
        char *target = s->outputs + i * CQ_PATH;
        int n = snprintf(target, CQ_PATH, "%.*s.%s", length, path, list.ext[i]);
        if (n < 0 || n >= CQ_PATH)
            return CQ_LIMIT;
        out->path[i] = target;
    }
    int code = cq_priv_output_check(out, s->name, opts->v[CQ_REPLACE], 0);
    if (code < 0)
        return code;
    return cq_priv_output_write(out, s->drawing, NULL, opts);
}

static int write_file(CqStudio *s, CqIntent intent, const char *path,
                      int replace)
{
    if (cq_priv_same_path(path, s->name))
        return CQ_INVALID;
    if (intent == CQ_SAVE_FAVORITES)
        return cq_priv_favorites_write(&s->favorites, path, replace);
    if (!s->drawing)
        return CQ_INVALID;
    CqOptions out = s->opts;
    out.v[CQ_REPLACE] = replace;
    switch (intent) {
    case CQ_SAVE_DRAWING:
        return save_drawing(s, path, &out);
    case CQ_SAVE_SOURCE:
        return cq_image_write(s->image, path, &out, 0);
    case CQ_SAVE_LABELS:
        return labels(s, path, 1, &out);
    case CQ_SAVE_SETTINGS:
        if (s->image->attributes & CQ_IMAGE_EXAMPLE)
            cq_priv_demo_options(&out);
        return cq_priv_settings_write(path, &out);
    case CQ_SAVE_PALETTE:
        if (s->modified && s->opts.count) {
            CqDrawing palette = {.colors = s->opts.colors,
                                 .count = s->opts.count};
            return cq_priv_palette_write(path, &palette, replace);
        }
        return cq_priv_palette_write(path, s->drawing, replace);
    default:
        return CQ_INVALID;
    }
}

static int read_file(CqStudio *s, CqIntent intent, const char *path)
{
    if (intent == CQ_LOAD_LANGUAGE)
        return cq_priv_studio_language(s, path);
    if (intent == CQ_LOAD_IMAGE)
        return cq_priv_open(s, path);
    if (intent == CQ_IMPORT_LABELS)
        return labels(s, path, 0, &s->opts);
    if (intent == CQ_BATCH_FOLDER)
        return cq_priv_copy_string(s->batch.destination, path);
    if (intent == CQ_BATCH_INPUT)
        return cq_priv_batch_add(s, path);
    if (intent == CQ_LOAD_FAVORITES)
        return cq_priv_favorites_read(&s->favorites, path);
    int status;
    if (intent == CQ_LOAD_SETTINGS)
        status = cq_priv_settings_read(path, &s->opts);
    else if (intent == CQ_LOAD_PALETTE)
        status = cq_priv_palette_read(&s->opts, path);
    else
        return CQ_INVALID;
    if (status == CQ_OK)
        cq_priv_sync_mode(s);
    return status;
}

int cq_priv_file(CqStudio *s, CqIntent intent, const char *path, int replace)
{
    if (!path || !*path || strlen(path) >= CQ_PATH || s->work)
        return CQ_INVALID;
    int output = saving(intent);
#ifdef __EMSCRIPTEN__
    if (output && cq_priv_basename(path) != path)
        return CQ_INVALID;
#endif
    int status = output ? write_file(s, intent, path, replace) :
                          read_file(s, intent, path);
    if (status != CQ_OK)
        return status;
    if (intent == CQ_SAVE_DRAWING) {
        status = cq_priv_copy_string(s->last_export, path);
        if (status < 0)
            return status;
        s->last_format = s->format;
        s->last_formats = s->formats;
    }
    if (intent == CQ_SAVE_DRAWING ||
        (intent == CQ_SAVE_LABELS && !s->drawing->paths.pick.hidden)) {
        s->history.saved = s->history.position;
        s->edited = 0;
    }
    if (output) {
        char text[256];
        int count = intent == CQ_SAVE_DRAWING ? cq_priv_formats(s).count : 1;
        int n = count == 1 ?
                    cq_priv_caption(text, sizeof(text),
                                    cq_priv_tr(s, CQ_MSG_NOTICE_SAVED_FILE),
                                    cq_priv_basename(path)) :
                    cq_priv_caption(text, sizeof(text),
                                    cq_priv_tr(s, CQ_MSG_NOTICE_SAVED_COUNT),
                                    count);
        cq_priv_notice(s, n > 0 ? text : cq_priv_tr(s, CQ_MSG_NOTICE_SAVED));
    }
    cq_priv_blur(s);
    if (intent == CQ_SAVE_FAVORITES || intent == CQ_LOAD_FAVORITES) {
        s->modal = CQ_HISTORY_MODAL;
        s->preset_tab = CQ_FAVORITES;
    } else if (s->modal != CQ_LARGE_MODAL) {
        s->modal = intent == CQ_BATCH_INPUT || intent == CQ_BATCH_FOLDER ?
                       CQ_BATCH_MODAL :
                       CQ_NO_MODAL;
    }
    s->dirty = 1;
    return CQ_OK;
}

static int confirm_replace(CqStudio *s, CqIntent intent)
{
    CqOutputs *out = &s->pending_files;
    if (intent != CQ_SAVE_DRAWING || cq_priv_formats(s).count == 1) {
        out->count = 1;
        out->path[0] = s->target;
    }
    assert(out->count >= 1 && out->count <= CQ_STUDIO_FORMATS);
    assert(out->path[0] == s->target);
    /* Freeze the file list when requested to avoid rereading the directory on
       each dialog redraw. */
    int present = 0;
    for (int i = 0; i < out->count; ++i) {
        s->confirmed[i] = cq_priv_file_id(out->path[i]);
        if (s->confirmed[i].valid)
            out->path[present++] = out->path[i];
    }
    out->count = present;
    if (!present)
        return CQ_EXISTS;
    cq_priv_confirm(s, CQ_ACTION_ACCEPT, 1,
                    present > 1 ? cq_priv_tr(s, CQ_MSG_CONFIRM_OVERWRITE_MANY) :
                                  cq_priv_tr(s, CQ_MSG_CONFIRM_OVERWRITE));
    return CQ_OK;
}

int cq_priv_submit(CqStudio *s, int replace)
{
    CqIntent intent = s->modal == CQ_EXPORT_MODAL ? CQ_SAVE_DRAWING :
                                                    s->browser.intent;
    if (!s->target[0])
        return CQ_INVALID;
    if (intent != CQ_BATCH_FOLDER && cq_priv_directory(s->target)) {
        if (s->modal != CQ_FILE_MODAL)
            return CQ_INVALID;
        char path[CQ_PATH];
        int code = cq_priv_copy_string(path, s->target);
        if (code < 0)
            return code;
        return change_folder(s, path);
    }
    if (intent == CQ_BATCH_FOLDER && !cq_priv_directory(s->target))
        return CQ_IO;
    if (intent == CQ_SAVE_DRAWING &&
        !strchr(cq_priv_basename(s->target), '.')) {
        int code = set_extension(s, strlen(s->target));
        if (code < 0)
            return code;
    }
    int status = cq_priv_file(s, intent, s->target, replace);
    if (status == CQ_EXISTS && (!replace || (intent == CQ_SAVE_DRAWING &&
                                             cq_priv_formats(s).count > 1)))
        return confirm_replace(s, intent);
    return status;
}

static int file_entry(CqStudio *s, int index)
{
    CqBrowser *b = &s->browser;
    if (index < 0 || index >= b->count)
        return CQ_INVALID;
    CqEntry entry = b->entries[index];
    char path[CQ_PATH];
    int status = cq_priv_join(path, b->folder, b->names + entry.name);
    if (status < 0)
        return status;
    if (entry.directory)
        return change_folder(s, path);
    status = cq_priv_copy_string(s->target, path);
    if (status < 0)
        return status;
    if (b->active == index) {
        if (s->edited && b->intent == CQ_LOAD_IMAGE) {
            cq_priv_confirm(s, CQ_ACTION_ACCEPT, 0,
                            cq_priv_tr(s, CQ_MSG_CONFIRM_LOSE_EDITS));
            return CQ_OK;
        }
        return cq_priv_submit(s, 0);
    }
    b->active = index;
    return CQ_OK;
}

void cq_priv_file_action(CqStudio *s, CqAction action, int value)
{
    int status = CQ_OK;
    switch (action) {
    case CQ_ACTION_BROWSE:
        status = browse(s, (CqIntent)value);
        break;
    case CQ_ACTION_OPEN:
        status = browse(s, CQ_LOAD_IMAGE);
        break;
    case CQ_ACTION_DEMO:
        status = cq_priv_open(s, NULL);
        break;
    case CQ_ACTION_RECENT:
        if (value >= 0 && value < s->recent_count)
            status = cq_priv_open(s, s->recent[value]);
        break;
    case CQ_ACTION_LOAD_RECENT:
        status = cq_priv_open(s, s->waiting);
        break;
    case CQ_ACTION_UP_DIR: {
        char parent[CQ_PATH];
        status = cq_priv_copy_string(parent, s->browser.folder);
        if (status == CQ_OK) {
            cq_priv_parent(parent);
            status = change_folder(s, parent);
        }
        break;
    }
    case CQ_ACTION_FILE_ENTRY:
        status = file_entry(s, value);
        break;
    case CQ_ACTION_FILE_NAME:
    case CQ_ACTION_PATH_TEXT:
        cq_priv_field(s, action, s->target);
        break;
    case CQ_ACTION_LOCATE:
        status = browse(s, CQ_SAVE_DRAWING);
        break;
    case CQ_ACTION_ACCEPT:
        status = cq_priv_submit(s, 0);
        break;
    default:
        break;
    }
    cq_priv_error(s, status);
}
