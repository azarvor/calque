#include "studio.h"

#include <stdlib.h>
#include <string.h>

static int can_import(CqStudio *s)
{
    if (s->work && !s->image && !s->batch.running)
        cq_priv_cancel(s);
    return !s->work && !s->candidate && !s->batch.running &&
           !s->history.painting;
}

int cq_priv_drop(CqStudio *s, const char *path, int multiple)
{
    if (!can_import(s) || !path || !*path)
        return CQ_INVALID;
    if (s->field.id != CQ_ACTION_NONE) {
        cq_priv_input(s, path);
        return CQ_OK;
    }
    if (s->modal == CQ_BATCH_MODAL || multiple) {
        if (s->modal != CQ_BATCH_MODAL)
            cq_priv_batch_prepare(s);
        return cq_priv_batch_add(s, path);
    }
    const char *ext = strrchr(path, '.');
    if (ext && cq_priv_equal(ext, ".lang"))
        return cq_priv_file(s, CQ_LOAD_LANGUAGE, path, 0);
    if (ext && cq_priv_equal(ext, ".cq"))
        return cq_priv_file(s, CQ_LOAD_SETTINGS, path, 0);
    if (ext && cq_priv_equal(ext, ".pal"))
        return cq_priv_file(s, CQ_LOAD_PALETTE, path, 0);
    if (s->edited) {
        int status = cq_priv_copy_string(s->waiting, path);
        if (!status)
            cq_priv_confirm(s, CQ_ACTION_LOAD_RECENT, 0,
                            cq_priv_tr(s, CQ_MSG_CONFIRM_LOSE_EDITS));
        return status;
    }
    return cq_priv_open(s, path);
}

static int nibble(int ch)
{
    if (ch >= '0' && ch <= '9')
        return ch - '0';
    if (ch >= 'A' && ch <= 'F')
        return ch - 'A' + 10;
    if (ch >= 'a' && ch <= 'f')
        return ch - 'a' + 10;
    return CQ_INVALID;
}

static int uri(char *path, CqBytes input)
{
    if (input.len_bytes < 8 || memcmp(input.data, "file://", 7))
        return CQ_INVALID;
    int start = 7;
    if (input.len_bytes >= 17 && !memcmp(input.data + 7, "localhost/", 10))
        start += 9;
    if (input.data[start] != '/')
        return CQ_INVALID;
    int length = 0;
    for (int i = start; i < input.len_bytes; ++i) {
        int ch = input.data[i];
        if (ch == '%') {
            if (!cq_priv_fits(input, i + 1, 2))
                return CQ_INVALID;
            int a = nibble(input.data[i + 1]);
            int b = nibble(input.data[i + 2]);
            if (a < 0 || b < 0)
                return CQ_INVALID;
            ch = a * 16 + b;
            i += 2;
        }
        if (!ch || length >= CQ_PATH - 1)
            return CQ_LIMIT;
        path[length++] = (char)ch;
    }
    path[length] = '\0';
    return CQ_OK;
}

int cq_priv_uris(CqStudio *s, CqBytes input)
{
    if (!input.data || input.len_bytes < 1 ||
        input.len_bytes > CQ_MAX_BATCH * CQ_PATH * 3)
        return CQ_INVALID;
    char first[CQ_PATH];
    char path[CQ_PATH];
    int count = 0;
    int start = 0;
    for (int i = 0; i <= input.len_bytes; ++i) {
        if (i < input.len_bytes && input.data[i] != '\n' &&
            input.data[i] != '\r')
            continue;
        if (i > start && input.data[start] != '#') {
            if (count >= CQ_MAX_BATCH)
                return CQ_LIMIT;
            CqBytes line = {input.data + start, i - start};
            int status = uri(count ? path : first, line);
            if (status < 0)
                return status;
            if (count == 1)
                status = cq_priv_drop(s, first, 1);
            if (count && !status)
                status = cq_priv_drop(s, path, 1);
            if (status < 0)
                return status;
            ++count;
        }
        start = i + 1;
    }
    if (count == 1)
        return cq_priv_drop(s, first, 0);
    return count ? CQ_OK : CQ_INVALID;
}

int cq_priv_paste_image(CqStudio *s, CqBytes bytes)
{
    if (!can_import(s) || bytes.len_bytes > CQ_BYTES)
        return CQ_INVALID;
    int status;
    CqImage *image = cq_priv_decode(bytes, &status);
    if (!image)
        return status;
    status = cq_priv_accept_image(s, image, "", 1);
    if (status == CQ_OK)
        s->pasting = 1;
    return status;
}

unsigned char *cq_priv_png_alloc(const CqImage *image, int dpi, int *len_bytes,
                                 int *status)
{
    *len_bytes = 0;
    *status = CQ_INVALID;
    if (!image || !image->pixels || dpi < 1 || dpi > CQ_MAX_DPI)
        return NULL;
    *status = cq_priv_dimensions(image->width, image->height);
    if (*status < 0)
        return NULL;

    /* One filter byte per row. The encoder emits at most nine bits per
       input byte. Reserve another 512 bytes for chunk headers and checksums. */
    int stride_bytes = 4 * image->width + 1;
    if (image->height > (CQ_BYTES / 2) / stride_bytes) {
        *status = CQ_LIMIT;
        return NULL;
    }
    int raw_bytes = stride_bytes * image->height;
    int capacity_bytes = raw_bytes + raw_bytes / 8 + 512;
    unsigned char *data = malloc((size_t)capacity_bytes);
    if (!data) {
        *status = CQ_MEMORY;
        return NULL;
    }
    CqWriter out = {.buffer = data, .capacity_bytes = capacity_bytes};
    cq_priv_png_write(&out, image, dpi);
    *status = out.status;
    if (out.status < 0) {
        free(data);
        return NULL;
    }
    *len_bytes = out.written_bytes;
    return data;
}

unsigned char *cq_priv_clip_alloc(CqStudio *s, int *len_bytes, int *status)
{
    *len_bytes = 0;
    CqImage *image = cq_drawing_render(s->drawing, 100, 0, status);
    if (!image)
        return NULL;
    unsigned char *data = cq_priv_png_alloc(image, s->opts.v[CQ_DPI], len_bytes,
                                            status);
    cq_image_free(&image);
    return data;
}
