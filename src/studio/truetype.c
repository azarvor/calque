#include "font.h"

#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static int word(const unsigned char *p)
{
    return (int)cq_priv_be16(p);
}

static int signed_word(const unsigned char *p)
{
    int n = word(p);
    return n >= 32768 ? n - 65536 : n;
}

static CqBytes table(CqBytes file, const char *tag)
{
    int count = word(file.data + 4);
    if (count > 256 || !cq_priv_fits(file, 12, 16 * count))
        return (CqBytes){0};
    for (int i = 0; i < count; ++i) {
        const unsigned char *p = file.data + 12 + 16 * i;
        if (memcmp(p, tag, 4))
            continue;
        uint32_t offset = cq_priv_be32(p + 8);
        uint32_t size = cq_priv_be32(p + 12);
        if (offset > (unsigned)file.len_bytes ||
            size > (unsigned)file.len_bytes - offset)
            return (CqBytes){0};
        return (CqBytes){file.data + offset, (int)size};
    }
    return (CqBytes){0};
}

static CqBytes character_map(CqBytes multi)
{
    if (multi.len_bytes < 4)
        return (CqBytes){0};
    int count = word(multi.data + 2);
    if (count > 128 || !cq_priv_fits(multi, 4, 8 * count))
        return (CqBytes){0};
    CqBytes best = {0};
    for (int i = 0; i < count; ++i) {
        const unsigned char *p = multi.data + 4 + 8 * i;
        uint32_t offset = cq_priv_be32(p + 4);
        if (word(p) != 0 && word(p) != 3)
            continue;
        if (multi.len_bytes < 16 || offset > (unsigned)multi.len_bytes - 16u)
            continue;
        const unsigned char *s = multi.data + offset;
        uint32_t available = (unsigned)multi.len_bytes - offset;
        if (word(s) == 12) {
            uint32_t size = cq_priv_be32(s + 4);
            uint32_t groups = cq_priv_be32(s + 12);
            if (size >= 16 && size <= available && groups <= (size - 16) / 12)
                return (CqBytes){s, (int)size};
        } else if (word(s) == 4) {
            int size = word(s + 2);
            int pairs = word(s + 6) / 2;
            if (pairs && 16 + pairs * 8 <= size && size <= (int)available)
                best = (CqBytes){s, size};
        }
    }
    return best;
}

static int face_init(CqTypeface *face, CqBytes file)
{
    if (file.len_bytes < 12)
        return CQ_FORMAT;
    CqBytes head = table(file, "head");
    CqBytes maxp = table(file, "maxp");
    CqBytes hhea = table(file, "hhea");
    if (head.len_bytes < 54 || maxp.len_bytes < 6 || hhea.len_bytes < 36)
        return CQ_FORMAT;
    face->units = word(head.data + 18);
    face->indices = word(head.data + 50);
    face->metrics = word(hhea.data + 34);
    face->glyphs = word(maxp.data + 4);
    face->cmap = character_map(table(file, "cmap"));
    face->loca = table(file, "loca");
    face->glyf = table(file, "glyf");
    face->hmtx = table(file, "hmtx");
    if (!face->cmap.len_bytes || !face->glyf.len_bytes || face->units < 16 ||
        face->indices > 1 || face->metrics < 1 || face->metrics > face->glyphs)
        return CQ_FORMAT;
    if (face->hmtx.len_bytes < face->metrics * 4 ||
        face->loca.len_bytes < (face->glyphs + 1) * (face->indices ? 4 : 2))
        return CQ_CORRUPT;
    return CQ_OK;
}

void cq_priv_typeface_close(CqTypeface *face)
{
    free(face->data);
    *face = (CqTypeface){0};
}

int cq_priv_typeface_open(CqTypeface *face, const char *path)
{
    int size;
    int status;
    face->data = cq_priv_read(path, &size, &status);
    if (!face->data)
        return status;
    status = face_init(face, (CqBytes){face->data, size});
    if (status < 0)
        cq_priv_typeface_close(face);
    return status;
}

static int unicode12(CqBytes map, uint32_t code)
{
    int left = 0;
    int right = (int)cq_priv_be32(map.data + 12);
    for (int k = 0; k < 32 && left < right; ++k) {
        int mid = (left + right) / 2;
        const unsigned char *p = map.data + 16 + mid * 12;
        uint32_t first = cq_priv_be32(p);
        if (code < first) {
            right = mid;
        } else if (code > cq_priv_be32(p + 4)) {
            left = mid + 1;
        } else {
            uint32_t base = cq_priv_be32(p + 8);
            if (base > 65535 || code - first > 65535 - base)
                return 0;
            return (int)(base + (code - first));
        }
    }
    return 0;
}

static int unicode4(CqBytes map, int code)
{
    int n = word(map.data + 6) / 2;
    int left = 0;
    int right = n;
    for (int k = 0; k < 16 && left < right; ++k) {
        int mid = (left + right) / 2;
        if (word(map.data + 14 + 2 * mid) < code)
            left = mid + 1;
        else
            right = mid;
    }
    if (left >= n)
        return 0;
    int offset = 16 + 2 * left + 2 * n;
    int first = word(map.data + offset);
    if (code < first)
        return 0;
    int delta = word(map.data + offset + 2 * n);
    offset += 4 * n;
    int range = word(map.data + offset);
    if (!range)
        return (code + delta) & 65535;
    offset += range + 2 * (code - first);
    if (!cq_priv_fits(map, offset, 2))
        return 0;
    int id = word(map.data + offset);
    return id ? (id + delta) & 65535 : 0;
}

static CqBytes glyph_data(const CqTypeface *face, int id)
{
    if (id < 0 || id >= face->glyphs)
        return (CqBytes){0};
    const unsigned char *p = face->loca.data;
    uint32_t a;
    uint32_t b;
    if (face->indices) {
        a = cq_priv_be32(p + 4 * id);
        b = cq_priv_be32(p + 4 * id + 4);
    } else {
        a = cq_priv_be16(p + 2 * id) * 2;
        b = cq_priv_be16(p + 2 * id + 2) * 2;
    }
    if (a > b || b > (unsigned)face->glyf.len_bytes)
        return (CqBytes){0};
    return (CqBytes){face->glyf.data + a, (int)(b - a)};
}

static int coordinates(CqBytes b, int offset, int n, CqFontNode *nodes,
                       int axis)
{
    int value = 0;
    for (int i = 0; i < n; ++i) {
        unsigned flags = nodes[i].flags >> axis;
        if (flags & 2u) {
            if (!cq_priv_fits(b, offset, 1))
                return CQ_CORRUPT;
            int delta = b.data[offset++];
            value += flags & 16u ? delta : -delta;
        } else if (!(flags & 16u)) {
            if (!cq_priv_fits(b, offset, 2))
                return CQ_CORRUPT;
            value += signed_word(b.data + offset);
            offset += 2;
        }
        if (value < -32768 || value > 32767)
            return CQ_LIMIT;
        if (axis)
            nodes[i].y = value;
        else
            nodes[i].x = value;
    }
    return offset;
}

static int unpack(CqBytes b, int loops, CqFontNode *nodes)
{
    if (loops < 1 || loops > CQ_MAX_LOOPS ||
        !cq_priv_fits(b, 10, 2 * loops + 2))
        return CQ_FORMAT;
    int n = word(b.data + 8 + 2 * loops) + 1;
    if (n > CQ_MAX_NODES)
        return CQ_LIMIT;
    int offset = 12 + 2 * loops + word(b.data + 10 + 2 * loops);
    for (int i = 0; i < n;) {
        if (!cq_priv_fits(b, offset, 1))
            return CQ_CORRUPT;
        unsigned flags = b.data[offset++];
        int repeat = 1;
        if (flags & 8u) {
            if (!cq_priv_fits(b, offset, 1))
                return CQ_CORRUPT;
            repeat += b.data[offset++];
        }
        if (repeat > n - i)
            return CQ_CORRUPT;
        for (int j = 0; j < repeat; ++j)
            nodes[i++].flags = flags;
    }
    for (int i = 0; i < 2; ++i) {
        offset = coordinates(b, offset, n, nodes, i);
        if (offset < 0)
            return offset;
    }
    return n;
}

static CqPoint apply(const CqFontPart *part, CqFontNode node)
{
    return (CqPoint){part->a * node.x + part->c * node.y + part->x,
                     part->b * node.x + part->d * node.y + part->y};
}

static CqPoint half(CqPoint p, CqPoint q)
{
    return (CqPoint){0.5 * (p.x + q.x), 0.5 * (p.y + q.y)};
}

/* Consecutive off-curve TrueType points imply a midpoint. Subdivision remains
   bounded in pixels. */
static int arc(CqGlyphOutline *s, CqPoint p, CqPoint control, CqPoint q,
               int quad)
{
    double x = p.x + q.x - 2 * control.x;
    double y = p.y + q.y - 2 * control.y;
    double estimate = ceil(sqrt(4 * (fabs(x) + fabs(y))));
    int steps = quad ? cq_priv_clamp((int)fmin(estimate, 16), 1, 16) : 1;
    if (s->count + steps > CQ_MAX_SPANS)
        return CQ_LIMIT;
    CqPoint last = p;
    for (int i = 1; i <= steps; ++i) {
        double u = (double)i / steps;
        double v = 1 - u;
        CqPoint next = {v * v * p.x + 2 * u * v * control.x + u * u * q.x,
                        v * v * p.y + 2 * u * v * control.y + u * u * q.y};
        if (last.y != next.y)
            s->edges[s->count++] = (CqFontEdge){last, next};
        last = next;
    }
    return CQ_OK;
}

static int contour(CqGlyphOutline *s, const CqFontPart *part, int start,
                   int end)
{
    CqFontNode first = s->nodes[start];
    CqFontNode last = s->nodes[end];
    CqPoint from = apply(part, first);
    int index = start + 1;
    if (!(first.flags & 1u)) {
        CqPoint previous = apply(part, last);
        from = last.flags & 1u ? previous : half(previous, from);
        index = start;
    }
    CqPoint origin = from;
    CqPoint control = from;
    int quad = 0;
    for (int i = index; i <= end; ++i) {
        CqFontNode node = s->nodes[i];
        CqPoint point = apply(part, node);
        if ((node.flags & 1u) || quad) {
            CqPoint next = node.flags & 1u ? point : half(control, point);
            int status = arc(s, from, control, next, quad);
            if (status < 0)
                return status;
            from = next;
        }
        quad = !(node.flags & 1u);
        control = point;
    }
    return arc(s, from, control, origin, quad);
}

static int simple(CqGlyphOutline *s, CqBytes b, const CqFontPart *part,
                  int loops)
{
    if (!loops)
        return CQ_OK;
    int n = unpack(b, loops, s->nodes);
    if (n < 0)
        return n;
    int start = 0;
    for (int i = 0; i < loops; ++i) {
        int end = word(b.data + 10 + 2 * i);
        if (end < start || end >= n)
            return CQ_CORRUPT;
        int code = contour(s, part, start, end);
        if (code < 0)
            return code;
        start = end + 1;
    }
    return CQ_OK;
}

static int signed_byte(int value)
{
    return value < 128 ? value : value - 256;
}

static int composite(CqGlyphOutline *s, CqBytes b, const CqFontPart *parent)
{
    int offset = 10;
    for (int i = 0; i < CQ_MAX_PARTS && s->pending < CQ_MAX_PARTS; ++i) {
        if (!cq_priv_fits(b, offset, 6))
            return CQ_CORRUPT;
        const unsigned char *p = b.data + offset;
        int flags = word(p);
        int size = flags & 1 ? 4 : 2;
        int matrix = flags & 128 ? 8 : (flags & 64 ? 4 : (flags & 8 ? 2 : 0));
        if (!(flags & 2) || !cq_priv_fits(b, offset + 4, size + matrix))
            return CQ_FORMAT;
        int x = size == 4 ? signed_word(p + 4) : signed_byte(p[4]);
        int y = size == 4 ? signed_word(p + 6) : signed_byte(p[5]);
        const unsigned char *m = p + 4 + size;
        double xx = matrix ? signed_word(m) / 16384.0 : 1;
        double yy = matrix > 2 ? signed_word(m + matrix - 2) / 16384.0 : xx;
        double xy = matrix == 8 ? signed_word(m + 2) / 16384.0 : 0;
        double yx = matrix == 8 ? signed_word(m + 4) / 16384.0 : 0;
        CqFontPart *part = &s->parts[s->pending++];
        part->glyph = word(p + 2);
        part->a = parent->a * xx + parent->c * xy;
        part->b = parent->b * xx + parent->d * xy;
        part->c = parent->a * yx + parent->c * yy;
        part->d = parent->b * yx + parent->d * yy;
        part->x = parent->x + parent->a * x + parent->c * y;
        part->y = parent->y + parent->b * x + parent->d * y;
        offset += 4 + size + matrix;
        if (!(flags & 32))
            return CQ_OK;
    }
    return CQ_LIMIT;
}

static int bounds(const CqGlyphOutline *s, CqGlyph *glyph)
{
    CqPoint lo = s->edges[0].a;
    CqPoint hi = lo;
    for (int i = 0; i < s->count; ++i) {
        CqFontEdge e = s->edges[i];
        lo.x = fmin(lo.x, fmin(e.a.x, e.b.x));
        lo.y = fmin(lo.y, fmin(e.a.y, e.b.y));
        hi.x = fmax(hi.x, fmax(e.a.x, e.b.x));
        hi.y = fmax(hi.y, fmax(e.a.y, e.b.y));
    }
    const double limit = CQ_GLYPH_SIDE;
    if (!(lo.x >= -limit && lo.y >= -limit && hi.x <= limit && hi.y <= limit))
        return CQ_LIMIT;
    glyph->x = (int)floor(lo.x);
    glyph->y = (int)floor(lo.y);
    glyph->width = (int)ceil(hi.x) - glyph->x;
    glyph->height = (int)ceil(hi.y) - glyph->y;
    if (glyph->width > CQ_GLYPH_SIDE || glyph->height > CQ_GLYPH_SIDE)
        return CQ_LIMIT;
    return CQ_OK;
}

static int crossings(CqGlyphOutline *s, double y)
{
    int n = 0;
    for (int i = 0; i < s->count; ++i) {
        CqFontEdge edge = s->edges[i];
        if ((edge.a.y > y) == (edge.b.y > y))
            continue;
        double t = (y - edge.a.y) / (edge.b.y - edge.a.y);
        double x = edge.a.x + t * (edge.b.x - edge.a.x);
        int j = n;
        for (; j > 0 && x < s->intersections[j - 1]; --j)
            s->intersections[j] = s->intersections[j - 1];
        s->intersections[j] = x;
        ++n;
    }
    return n;
}

static void rasterize(CqGlyphOutline *s, CqGlyph *glyph)
{
    enum { CQ_SAMPLES = 8 };
    assert(s->count > 0 && s->count <= CQ_MAX_SPANS);
    assert(glyph->height <= CQ_GLYPH_SIDE && glyph->width <= CQ_GLYPH_SIDE);
    for (int y = 0; y < glyph->height; ++y) {
        double cover[CQ_GLYPH_SIDE] = {0};
        for (int k = 0; k < CQ_SAMPLES; ++k) {
            double pos = y + glyph->y + (k + 0.5) / (double)CQ_SAMPLES;
            int n = crossings(s, pos);
            for (int i = 1; i < n; i += 2) {
                double a = fmax(0, s->intersections[i - 1] - glyph->x);
                double b = fmin(glyph->width, s->intersections[i] - glyph->x);
                for (int x = (int)a; x < b; ++x)
                    cover[x] += fmin(x + 1, b) - fmax(x, a);
            }
        }
        for (int x = 0; x < glyph->width; ++x) {
            double value = 255 * fmin(1, cover[x] / (double)CQ_SAMPLES);
            glyph->mask[y * CQ_GLYPH_SIDE + x] = (unsigned char)(value + 0.5);
        }
    }
}

int cq_priv_font_render(const CqTypeface *face, CqGlyphOutline *s,
                        CqGlyph *glyph, int size)
{
    CqBytes cmap = face->cmap;
    if (!cmap.len_bytes || glyph->code < 0 || glyph->code > 0x10ffff ||
        size < 1 || size > CQ_GLYPH_SIDE)
        return CQ_INVALID;
    int id = word(cmap.data) == 12 ? unicode12(cmap, (unsigned)glyph->code) :
                                     unicode4(cmap, glyph->code);
    if (!id || id >= face->glyphs)
        return CQ_FORMAT;
    assert(face->metrics >= 1 && face->units >= 16);
    int metric = id < face->metrics ? id : face->metrics - 1;
    double zoom = (double)size / face->units;
    glyph->advance = word(face->hmtx.data + metric * 4) * zoom;
    if (glyph->advance > 2 * CQ_GLYPH_SIDE)
        return CQ_LIMIT;
    s->count = 0;
    s->pending = 1;
    s->parts[0] = (CqFontPart){.glyph = id, .a = zoom, .d = -zoom};
    for (int i = 0; i < s->pending && i < CQ_MAX_PARTS; ++i) {
        const CqFontPart *part = &s->parts[i];
        CqBytes b = glyph_data(face, part->glyph);
        if (!b.data)
            return CQ_CORRUPT;
        if (!b.len_bytes)
            continue;
        if (b.len_bytes < 10)
            return CQ_CORRUPT;
        int loops = signed_word(b.data);
        int status = loops < 0 ? composite(s, b, part) :
                                 simple(s, b, part, loops);
        if (status < 0)
            return status;
    }
    if (!s->count)
        return CQ_OK;
    int status = bounds(s, glyph);
    if (status == CQ_OK)
        rasterize(s, glyph);
    return status;
}
