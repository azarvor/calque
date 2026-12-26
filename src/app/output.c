#include "app.h"

#include <assert.h>
#include <string.h>

static int writable(CqFormat type)
{
    return type != CQ_FMT_UNKNOWN && type != CQ_FMT_GIF && type != CQ_FMT_ICO;
}

int cq_priv_formats_parse(CqFormats *types, const char *text)
{
    if (!types || !text || !*text)
        return CQ_INVALID;
    CqFormats list = {0};
    unsigned seen = 0;
    for (int i = 0; i < CQ_APP_MAX_OUTPUTS; ++i) {
        size_t n = strcspn(text, ",");
        if (!n || n >= sizeof(list.ext[i]))
            return CQ_INVALID;
        (void)memcpy(list.ext[i], text, n);
        char name[8] = "x.";
        (void)memcpy(name + 2, text, n);
        CqFormat type = cq_priv_format(name);
        if (!writable(type) || strpbrk(list.ext[i], "./\\:"))
            return CQ_FORMAT;
        unsigned bit = 1u << type;
        if (seen & bit)
            return CQ_INVALID;
        seen |= bit;
        ++list.count;
        if (!text[n]) {
            *types = list;
            return CQ_OK;
        }
        text += n + 1;
    }
    return CQ_LIMIT;
}

int cq_priv_batch_names(CqOutputs *out, char *storage, const CqFormats *types,
                        const char *folder, const char *input)
{
    assert(out && storage && types);
    assert(types->count > 0 && types->count <= CQ_APP_MAX_OUTPUTS);
    *out = (CqOutputs){0};
    for (int i = 0; i < types->count; ++i) {
        char *path = storage + i * CQ_PATH;
        int status = cq_priv_batch_path(path, folder, input, types->ext[i]);
        if (status < 0)
            return status;
        out->path[out->count++] = path;
    }
    return CQ_OK;
}

static int conflict(const CqOutputs *out, int i, int replace)
{
    if (replace && !out->confirmed)
        return 0;
    CqFileId now = cq_priv_file_id(out->path[i]);
    if (!now.valid || !replace)
        return now.valid;
    CqFileId old = out->confirmed[i];
    return !old.valid || old.number != now.number || old.volume != now.volume;
}

int cq_priv_output_check(const CqOutputs *out, const char *input, int replace,
                         int source)
{
    if (!out || out->count < 0 || out->count > CQ_APP_MAX_OUTPUTS)
        return CQ_INVALID;
    int exists = 0;
    for (int i = 0; i < out->count; ++i) {
        const char *path = out->path[i];
        if (!path || !*path || strlen(path) >= CQ_PATH)
            return CQ_INVALID;
        CqFormat type = cq_priv_format(path);
        if (!writable(type) || (source && type >= CQ_FMT_SVG))
            return CQ_FORMAT;
        if (cq_priv_same_path(input, path))
            return CQ_INVALID;
        for (int j = 0; j < i; ++j) {
            if (cq_priv_same_path(path, out->path[j]))
                return CQ_INVALID;
        }
        if (conflict(out, i, replace))
            exists = 1;
    }
    return exists ? CQ_EXISTS : CQ_OK;
}

int cq_priv_output_write(const CqOutputs *out, const CqDrawing *d,
                         const CqImage *source, const CqOptions *opts)
{
    assert(out && opts && out->count >= 0 && out->count <= CQ_APP_MAX_OUTPUTS);
    assert((d != NULL) != (source != NULL));
    if (out->count == 1 && d && !out->confirmed)
        return cq_drawing_write(d, out->path[0], opts, 0);

    /* Prepare the shared raster before writing any vectors. An invalid size
       must leave all outputs untouched. */
    int status = CQ_OK;
    CqImage *raster = NULL;
    for (int i = 0; !source && i < out->count; ++i) {
        if (cq_priv_format(out->path[i]) >= CQ_FMT_SVG)
            continue;
        raster = cq_priv_raster_alloc(d, opts, &status);
        if (!raster)
            return status;
        source = raster;
    }
    /* Create a target exclusively if it was absent at confirmation, even when
       another program writes to it in the meantime. */
    CqOptions create;
    if (out->confirmed) {
        create = *opts;
        create.v[CQ_REPLACE] = 0;
    }
    for (int i = 0; status == CQ_OK && i < out->count; ++i) {
        const char *path = out->path[i];
        const CqOptions *write = out->confirmed && !out->confirmed[i].valid ?
                                     &create :
                                     opts;
        if (cq_priv_format(path) >= CQ_FMT_SVG)
            status = cq_drawing_write(d, path, write, 0);
        else
            status = cq_image_write(source, path, write, 0);
    }
    cq_image_free(&raster);
    return status;
}
