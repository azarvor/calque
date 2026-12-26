#include "jpeg.h"

#include <assert.h>
#include <limits.h>

static int bits(CqJpegScan *s, unsigned width)
{
    CqJpeg *image = s->image;
    if (image->failed)
        return 0;
    assert(width <= 16 && s->bits < 8);
    assert(image->offset_bytes >= 0 &&
           image->offset_bytes <= image->file.len_bytes);
    for (int i = 0; i < 2 && s->bits < width; ++i) {
        if (image->offset_bytes >= image->file.len_bytes) {
            image->failed = 1;
            return 0;
        }
        unsigned byte = image->file.data[image->offset_bytes++];
        if (byte == 255) {
            if (image->offset_bytes >= image->file.len_bytes ||
                image->file.data[image->offset_bytes]) {
                image->failed = 1;
                return 0;
            }
            ++image->offset_bytes;
        }
        s->word = (s->word << 8) | byte;
        s->bits += 8;
    }
    s->bits -= width;
    return (int)((s->word >> s->bits) & ((1u << width) - 1u));
}

static int symbol(CqJpegScan *s, int table, int ac)
{
    const CqHuffman *h = &s->image->tables[ac][table];
    int code = 0;
    for (int i = 1; i <= 16; ++i) {
        code = code * 2 + bits(s, 1);
        if (code < h->end[i]) {
            int index = code - h->first[i] + h->index[i];
            if (index < 0 || index >= h->count || s->image->failed)
                return CQ_CORRUPT;
            return h->codes[index];
        }
    }
    return CQ_CORRUPT;
}

/* Coefficient widths are at most 11, successive approximation at most
   13, and the end-of-band run exponent at most 14. */
static int weight(int exponent)
{
    assert(exponent >= 0 && exponent <= 14);
    return (int)(UINT32_C(1) << exponent);
}

static int signed_value(CqJpegScan *s, int n)
{
    if (!n)
        return 0;
    assert(n >= 1 && n <= 11);
    int v = bits(s, (unsigned)n);
    return v < weight(n - 1) ? v + 1 - weight(n) : v;
}

static int dc(CqJpegScan *s, CqPlane *p, int16_t *block)
{
    int scale = weight(s->low);
    if (s->high) {
        int bit = bits(s, 1);
        if (bit && !((uint32_t)block[0] & (uint32_t)scale))
            block[0] = (int16_t)(block[0] + scale);
        return CQ_OK;
    }
    int length = symbol(s, p->dc, 0);
    if (length < 0 || length > 11)
        return CQ_CORRUPT;
    int prediction = p->predictor + signed_value(s, length);
    int value = prediction * scale;
    if (value < INT16_MIN || value > INT16_MAX)
        return CQ_CORRUPT;
    p->predictor = prediction;
    block[0] = (int16_t)value;
    return CQ_OK;
}

static int ac_first(CqJpegScan *s, const CqPlane *p, int16_t *block)
{
    if (s->eob) {
        --s->eob;
        return CQ_OK;
    }
    int k = s->first > 0 ? s->first : 1;
    for (int j = 0; j < 63 && k <= s->last; ++j) {
        int code = symbol(s, p->ac, 1);
        if (code < 0 || (code & 15) > 10)
            return CQ_CORRUPT;
        int n = code & 15;
        int run = code >> 4;
        if (n) {
            k += run;
            if (k > s->last)
                return CQ_CORRUPT;
            int value = signed_value(s, n) * weight(s->low);
            if (value < INT16_MIN || value > INT16_MAX)
                return CQ_CORRUPT;
            block[cq_priv_zigzag(k++)] = (int16_t)value;
        } else if (run == 15) {
            k += 16;
            if (k > s->last + 1)
                return CQ_CORRUPT;
        } else {
            if (!s->image->progressive && run)
                return CQ_CORRUPT;
            s->eob = weight(run) + bits(s, (unsigned)run) - 1;
            break;
        }
    }
    return CQ_OK;
}

static int refine(CqJpegScan *s, int16_t *coefficient)
{
    int bit = weight(s->low);
    int v = *coefficient;
    if (bits(s, 1) && !((uint32_t)v & (uint32_t)bit)) {
        int updated = v > 0 ? v + bit : v - bit;
        if (updated > INT16_MAX || updated < INT16_MIN)
            return CQ_CORRUPT;
        *coefficient = (int16_t)updated;
    }
    return CQ_OK;
}

static int insert(CqJpegScan *s, int16_t *block, int *k, int run, int value)
{
    for (int i = *k; i <= s->last; ++i) {
        int16_t *coefficient = &block[cq_priv_zigzag(i)];
        if (*coefficient) {
            if (refine(s, coefficient) < 0)
                return CQ_CORRUPT;
        } else if (run) {
            --run;
        } else {
            *coefficient = (int16_t)value;
            *k = i + 1;
            return CQ_OK;
        }
    }
    return CQ_CORRUPT;
}

static int ac_refine(CqJpegScan *s, const CqPlane *p, int16_t *block)
{
    int k = s->first;
    for (int j = 0; j < 63 && k <= s->last && !s->eob; ++j) {
        int code = symbol(s, p->ac, 1);
        if (code < 0 || (code & 15) > 1)
            return CQ_CORRUPT;
        int run = code >> 4;
        int value = 0;
        if (code & 15) {
            int bit = weight(s->low);
            value = bits(s, 1) ? bit : -bit;
        } else if (run != 15) {
            s->eob = weight(run) + bits(s, (unsigned)run);
            break;
        }
        if (insert(s, block, &k, run, value) < 0)
            return CQ_CORRUPT;
    }
    if (s->eob) {
        for (int i = k; i <= s->last; ++i) {
            int16_t *value = &block[cq_priv_zigzag(i)];
            if (*value && refine(s, value) < 0)
                return CQ_CORRUPT;
        }
        --s->eob;
    }
    return CQ_OK;
}

static int block_read(CqJpegScan *s, CqPlane *p, int x, int y)
{
    if (x < 0 || x >= p->columns || y < 0 || y >= p->rows)
        return CQ_CORRUPT;
    int16_t *data = p->coeffs + 64 * (y * p->columns + x);
    int status = CQ_OK;
    if (!s->first)
        status = dc(s, p, data);
    if (status == CQ_OK && s->last)
        status = s->high ? ac_refine(s, p, data) : ac_first(s, p, data);
    return s->image->failed ? CQ_CORRUPT : status;
}

static int component(CqJpegScan *s, int index, int id, int tables)
{
    CqJpeg *image = s->image;
    int pos = -1;
    for (int j = 0; j < image->count; ++j) {
        if (image->plane[j].id == id)
            pos = j;
    }
    if (pos < 0 || (tables >> 4) >= CQ_JPEG_TABLES ||
        (tables & 15) >= CQ_JPEG_TABLES)
        return CQ_CORRUPT;
    CqPlane *p = &image->plane[pos];
    if (!image->quant[p->quant][0])
        return CQ_CORRUPT;
    for (int i = s->first; i <= s->last; ++i) {
        if (p->progression[i] != (s->high ? s->high : -1))
            return CQ_CORRUPT;
        p->progression[i] = s->low;
    }
    p->dc = tables >> 4;
    p->ac = tables & 15;
    if (!s->first && !s->high && !image->tables[0][p->dc].count)
        return CQ_CORRUPT;
    if (s->last && !image->tables[1][p->ac].count)
        return CQ_CORRUPT;
    p->predictor = 0;
    s->planes[index] = pos;
    return CQ_OK;
}

static int scan_init(CqJpegScan *s, CqBytes h)
{
    if (h.len_bytes < 6)
        return CQ_CORRUPT;
    int n = h.data[0];
    if (n < 1 || n > s->image->count || h.len_bytes != 4 + n * 2)
        return CQ_CORRUPT;
    s->count = n;
    s->first = h.data[h.len_bytes - 3];
    s->last = h.data[h.len_bytes - 2];
    s->high = h.data[h.len_bytes - 1] >> 4;
    s->low = h.data[h.len_bytes - 1] & 15;
    if (s->image->progressive) {
        if (s->last > 63 || s->first > s->last || (!s->first && s->last))
            return CQ_CORRUPT;
        if (s->low > 13 || (s->high && s->high != s->low + 1))
            return CQ_CORRUPT;
        if (s->first && n > 1)
            return CQ_CORRUPT;
    } else if (s->first || s->last != 63 || s->high || s->low) {
        return CQ_FORMAT;
    }
    for (int i = 0; i < n; ++i) {
        int status = component(s, i, h.data[1 + 2 * i], h.data[2 + 2 * i]);
        if (status < 0)
            return status;
    }
    return CQ_OK;
}

static int unit(CqJpegScan *s, int x, int y)
{
    for (int i = 0; i < s->count; ++i) {
        CqPlane *p = &s->image->plane[s->planes[i]];
        int h = s->count == 1 ? 1 : p->h;
        int v = s->count == 1 ? 1 : p->v;
        for (int j = 0; j < h * v; ++j) {
            int status = block_read(s, p, x * h + j % h, y * v + j / h);
            if (status < 0)
                return status;
        }
    }
    return CQ_OK;
}

static int restart(CqJpegScan *s, int index)
{
    if (cq_priv_marker(s->image) != 0xd0 + index % 8)
        return CQ_CORRUPT;
    s->bits = 0;
    s->word = 0;
    s->eob = 0;
    for (int i = 0; i < s->count; ++i)
        s->image->plane[s->planes[i]].predictor = 0;
    return CQ_OK;
}

int cq_priv_scan_jpeg(CqJpeg *image, CqBytes header)
{
    CqJpegScan scan = {.image = image};
    int status = scan_init(&scan, header);
    if (status < 0)
        return status;
    /* A scan needs entropy data and at least a two-byte ending marker.
       A frame header alone must never allocate full-size plane storage. */
    if (!cq_priv_fits(image->file, image->offset_bytes, 3))
        return CQ_CORRUPT;
    for (int i = 0; i < scan.count; ++i) {
        CqPlane *p = &image->plane[scan.planes[i]];
        if (p->coeffs)
            continue;
        int blocks = p->columns * p->rows;
        p->coeffs = cq_priv_array_alloc(blocks,
                                        CQ_JPEG_BLOCK * sizeof(*p->coeffs));
        if (!p->coeffs)
            return CQ_MEMORY;
    }
    CqPlane *first = &image->plane[scan.planes[0]];
    int w = scan.count > 1 ? image->columns : (first->width + 7) / 8;
    int h = scan.count > 1 ? image->rows : (first->height + 7) / 8;
    assert(w > 0 && w <= first->columns);
    assert(h > 0 && h <= first->rows);
    int index = 0;
    for (int i = 0; i < w * h; ++i) {
        if (image->interval && i && i % image->interval == 0) {
            status = restart(&scan, index++);
            if (status < 0)
                return status;
        }
        status = unit(&scan, i % w, i / w);
        if (status < 0)
            return status;
    }
    return CQ_OK;
}
