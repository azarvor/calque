#include "studio.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

/* Keep small Windows icons as masked DIBs for XP. */
static void bitmap(CqWriter *out, const CqImage *image)
{
    int n = image->width;
    assert(n == image->height && n > 0 && n <= 64);
    int stride_bytes = (n + 31) / 32 * 4;
    cq_priv_u32(out, 40);
    cq_priv_u32(out, (uint32_t)n);
    cq_priv_u32(out, 2u * (uint32_t)n);
    cq_priv_u16(out, 1);
    cq_priv_u16(out, 32);
    for (int i = 0; i < 6; ++i)
        cq_priv_u32(out, 0);
    for (int y = n - 1; y >= 0; --y) {
        for (int x = 0; x < n; ++x)
            cq_priv_u32(out, image->pixels[y * n + x]);
    }
    for (int y = n - 1; y >= 0; --y) {
        unsigned char mask[8] = {0};
        for (int x = 0; x < n; ++x) {
            if (!(image->pixels[y * n + x] >> 24))
                mask[x / 8] |= (unsigned char)(128u >> (x % 8));
        }
        cq_priv_write(out, mask, stride_bytes);
    }
}

static int windows_icon(void)
{
    static const int sizes[] = {16, 24, 32, 48, 64};
    int count = (int)(sizeof(sizes) / sizeof(*sizes));
    CqWriter out;
    int code = cq_priv_writer_open(&out, "calque.ico", 1);
    if (code < 0)
        return code;
    cq_priv_u16(&out, 0);
    cq_priv_u16(&out, 1);
    cq_priv_u16(&out, (uint32_t)count);
    int offset = 6 + 16 * count;
    for (int i = 0; i < count; ++i) {
        int n = sizes[i];
        int length = 40 + n * (4 * n + (n + 31) / 32 * 4);
        cq_priv_u8(&out, (uint32_t)n);
        cq_priv_u8(&out, (uint32_t)n);
        cq_priv_u16(&out, 0);
        cq_priv_u16(&out, 1);
        cq_priv_u16(&out, 32);
        cq_priv_u32(&out, (uint32_t)length);
        cq_priv_u32(&out, (uint32_t)offset);
        offset += length;
    }
    for (int i = 0; i < count && !out.status; ++i) {
        CqImage *icon = cq_priv_badge_alloc(sizes[i], &code);
        if (!icon) {
            out.status = code;
            break;
        }
        bitmap(&out, icon);
        cq_image_free(&icon);
    }
    assert(out.status || out.written_bytes == offset);
    return cq_priv_writer_close(&out);
}

static void set_length(CqWriter *out, int start)
{
    int end = out->written_bytes;
    assert(out->buffer && start >= 0);
    assert(start + 8 <= end && end <= out->capacity_bytes);
    out->written_bytes = start + 4;
    cq_priv_be(out, (uint32_t)(end - start));
    out->written_bytes = end;
}

static int bundle(CqWriter *out)
{
    static const char tags[][5] = {"icp4", "icp5", "icp6", "ic07",
                                   "ic08", "ic09", "ic10"};
    cq_priv_text(out, "icns");
    cq_priv_be(out, 0);
    for (int i = 0; i < 7; ++i) {
        int code;
        CqImage *icon = cq_priv_badge_alloc((int)(16u << i), &code);
        if (!icon)
            return code;
        int start = out->written_bytes;
        cq_priv_text(out, tags[i]);
        cq_priv_be(out, 0);
        cq_priv_png_write(out, icon, 72);
        cq_image_free(&icon);
        if (out->status < 0)
            return out->status;
        set_length(out, start);
    }
    set_length(out, 0);
    return CQ_OK;
}

static int apple_icon(void)
{
    CqWriter data = {.capacity_bytes = 8 * 1024 * 1024};
    data.buffer = cq_priv_array_alloc(data.capacity_bytes,
                                      sizeof(*data.buffer));
    if (!data.buffer)
        return CQ_MEMORY;
    int code = bundle(&data);
    CqWriter file;
    if (!code)
        code = cq_priv_writer_open(&file, "calque.icns", 1);
    if (!code) {
        cq_priv_write(&file, data.buffer, data.written_bytes);
        code = cq_priv_writer_close(&file);
    }
    free(data.buffer);
    return code;
}

int main(void)
{
    int code = windows_icon();
    if (!code)
        code = apple_icon();
    if (code < 0) {
        (void)fprintf(stderr, "%s\n", cq_message(code));
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
