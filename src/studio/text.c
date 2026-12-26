#include "font.h"

#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#endif

#include "language.h"

int cq_priv_utf8(const char *text, int *length)
{
    return cq_priv_decode_utf8(text, 4, length);
}

int cq_priv_encode(char *text, int code)
{
    if (code < 0 || code > 0x10ffff || (code >= 0xd800 && code < 0xe000))
        return 0;
    if (code < 128) {
        text[0] = (char)code;
        return 1;
    }
    int n = code < 2048 ? 2 : (code < 65536 ? 3 : 4);
    for (int i = n - 1; i > 0; --i) {
        text[i] = (char)(128 | (code & 63));
        code >>= 6;
    }
    text[0] = (char)((n == 2 ? 192 : (n == 3 ? 224 : 240)) | code);
    return n;
}

static int load(CqTypography *fonts, const char *name, const char *bold)
{
    if (cq_priv_typeface_open(&fonts->faces[0], name) < 0)
        return 0;
    /* If the bold face is missing, draw headings in the regular face. */
    (void)cq_priv_typeface_open(&fonts->faces[1], bold);
    return 1;
}

#ifdef _WIN32
static void system_faces(CqTypography *fonts)
{
    wchar_t path[CQ_PATH];
    char dir[CQ_PATH];
    UINT n = GetWindowsDirectoryW(path, CQ_PATH);
    if (!n || n >= CQ_PATH)
        return;
    int len = WideCharToMultiByte(CP_UTF8, 0, path, -1, dir, CQ_PATH, NULL,
                                  NULL);
    if (len <= 0 || len > CQ_PATH - 32)
        return;
    char normal[CQ_PATH];
    char bold[CQ_PATH];
    static const char *const families[][2] = {{"segoeui", "seguisb"},
                                              {"tahoma", "tahomabd"},
                                              {"arial", "arialbd"}};
    for (int i = 0; i < 3; ++i) {
        int a = snprintf(normal, CQ_PATH, "%s\\Fonts\\%s.ttf", dir,
                         families[i][0]);
        int b = snprintf(bold, CQ_PATH, "%s\\Fonts\\%s.ttf", dir,
                         families[i][1]);
        if (a > 0 && b > 0 && a < CQ_PATH && b < CQ_PATH &&
            load(fonts, normal, bold))
            return;
    }
}
#else
static void system_faces(CqTypography *fonts)
{
    static const char *const families[][2] = {
        {"/System/Library/Fonts/Supplemental/Arial.ttf",
         "/System/Library/Fonts/Supplemental/Arial Bold.ttf"},
        {"/Library/Fonts/Arial.ttf", "/Library/Fonts/Arial Bold.ttf"},
        {"/usr/share/fonts/truetype/lato/Lato-Medium.ttf",
         "/usr/share/fonts/truetype/lato/Lato-Bold.ttf"},
        {"/usr/local/share/fonts/Lato/Lato-Regular.ttf",
         "/usr/local/share/fonts/Lato/Lato-Bold.ttf"},
        {"/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
         "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"},
        {"/usr/local/share/fonts/dejavu/DejaVuSans.ttf",
         "/usr/local/share/fonts/dejavu/DejaVuSans-Bold.ttf"},
        {"/usr/share/fonts/dejavu/DejaVuSans.ttf",
         "/usr/share/fonts/dejavu/DejaVuSans-Bold.ttf"},
        {"/usr/share/fonts/TTF/DejaVuSans.ttf",
         "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf"},
        {"/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
         "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf"},
        {"/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
         "/usr/share/fonts/truetype/noto/NotoSans-Bold.ttf"}};
    for (size_t i = 0; i < sizeof(families) / sizeof(*families); ++i) {
        if (load(fonts, families[i][0], families[i][1]))
            break;
    }
}
#endif

CqTypography *cq_priv_fonts_alloc(void)
{
    CqTypography *fonts = calloc(1, sizeof(*fonts));
    if (fonts)
        system_faces(fonts);
    return fonts;
}

void cq_priv_fonts_free(CqTypography **ptr)
{
    if (!ptr || !*ptr)
        return;
    cq_priv_typeface_close(&(*ptr)->faces[1]);
    cq_priv_typeface_close(&(*ptr)->faces[0]);
    free(*ptr);
    *ptr = NULL;
}

static const int sizes[] = {12, 12, 14, 14, 15, 16, 19, 23, 26, 32};

static const CqGlyph *lookup(CqTypography *fonts, CqTextSize style, int code)
{
    unsigned hash = (unsigned)code * 37u + (unsigned)style * 83u;
    CqGlyph *glyph = &fonts->cache[hash % CQ_CACHE_SLOTS];
    if (glyph->code == code && glyph->style == style)
        return glyph;
    *glyph = (CqGlyph){.code = code, .style = style};
    int bold = style != CQ_TEXT_TINY && style != CQ_TEXT_BODY &&
               style != CQ_TEXT_PARAGRAPH;
    const CqTypeface *face = &fonts->faces[bold && fonts->faces[1].data];
    int status = cq_priv_font_render(face, &fonts->scratch, glyph,
                                     sizes[style]);
    if (status < 0)
        cq_priv_font_basic(glyph, sizes[style]);
    return glyph;
}

int cq_priv_width_span(CqTypography *fonts, CqTextSize style, const char *text,
                       int bytes)
{
    double width = 0;
    for (int i = 0; i < bytes && text[i];) {
        int length;
        int code = cq_priv_decode_utf8(text + i, bytes - i, &length);
        const CqGlyph *g = lookup(fonts, style, code);
        width += g->advance;
        i += length;
    }
    return (int)(width + 0.5);
}

int cq_priv_width(CqTypography *fonts, CqTextSize style, const char *text)
{
    return cq_priv_width_span(fonts, style, text, CQ_PATH);
}

static void draw(CqCanvas *c, const CqGlyph *g, int x, int y, uint32_t color)
{
    CqRect r = cq_priv_rect(x + g->x, y + g->y, g->width, g->height);
    CqRect area = cq_priv_intersect(c->clip, r);
    if (!area.w || !area.h)
        return;
    assert(area.x >= 0 && area.x + area.w <= c->image->width);
    assert(area.y >= 0 && area.y + area.h <= c->image->height);
    for (int j = area.y; j < area.y + area.h; ++j) {
        uint32_t *p = c->image->pixels + j * c->image->width;
        int row = (j - r.y) * CQ_GLYPH_SIDE;
        for (int i = area.x; i < area.x + area.w; ++i) {
            unsigned v = g->mask[row + (i - r.x)];
            if (v)
                p[i] = cq_priv_blend(p[i], color, v);
        }
    }
}

void cq_priv_label(CqCanvas *c, CqRect r, CqAlign align, CqTextSize style,
                   uint32_t rgb, const char *text)
{
    if (r.w <= 0 || r.h <= 0)
        return;
    int width = cq_priv_width(c->fonts, style, text);
    int room = r.w > width ? r.w - width : 0;
    int left = align == CQ_ALIGN_CENTER ? room / 2 :
                                          (align == CQ_ALIGN_RIGHT ? room : 0);
    int y = r.y + r.h / 2 + (int)(sizes[style] * 0.34 + 0.5);
    int limit = r.x + r.w;
    if (width > r.w)
        limit -= cq_priv_width(c->fonts, style, "…");
    CqRect saved = c->clip;
    c->clip = cq_priv_intersect(saved, r);
    double x = r.x + left;
    for (int i = 0; i < CQ_PATH && text[i];) {
        int length;
        int code = cq_priv_utf8(text + i, &length);
        const CqGlyph *g = lookup(c->fonts, style, code);
        if (width > r.w && x + g->advance > limit) {
            g = lookup(c->fonts, style, 0x2026);
            draw(c, g, (int)floor(x + 0.5), y, rgb);
            break;
        }
        draw(c, g, (int)floor(x + 0.5), y, rgb);
        x += g->advance;
        i += length;
    }
    c->clip = saved;
}
