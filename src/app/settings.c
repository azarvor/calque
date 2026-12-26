#include "app.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

#include "color.h"

static const char *setting_name(CqKey key)
{
    static const char *const names[CQ_KEYS] = {
        "category", "quality",  "colors",       "sensitivity", "palette-aa",
        "detail",   "min-area", "rejection",    "cluster",     "smooth",
        "corners",  "curves",   "contour-aa",   "noise",       "lines",
        "stroke",   "group",    "alpha",        "scale",       "dpi",
        "advanced", "dxf-mode", "replace",      "eps-full",    "width",
        "height",   "grid",     "keep-islands", "suggestion",  "decimals"};
    return (unsigned)key < CQ_KEYS ? names[key] : "";
}

int cq_priv_setting_key(const char *name)
{
    for (int i = 0; i < CQ_KEYS; ++i) {
        if (cq_priv_equal(name, setting_name((CqKey)i)))
            return i;
    }
    return CQ_INVALID;
}

int cq_priv_number_parse(const char *text, int maximum)
{
    if (!text || !*text || maximum < 0)
        return CQ_INVALID;
    int value = 0;
    for (int i = 0; text[i]; ++i) {
        if (i == 10)
            return CQ_INVALID;
        int n = text[i] - '0';
        if (n < 0 || n > 9 || n > maximum || value > (maximum - n) / 10)
            return CQ_INVALID;
        value = value * 10 + n;
    }
    return value;
}

int cq_priv_color_parse(const char *text, size_t len_bytes, uint32_t *color)
{
    if (!text || !color || len_bytes < 6 || len_bytes > 9)
        return CQ_INVALID;
    if (*text == '#') {
        ++text;
        --len_bytes;
    }
    if (len_bytes != 6 && len_bytes != 8)
        return CQ_INVALID;
    uint32_t rgb = 0;
    for (size_t i = 0; i < len_bytes; ++i) {
        int c = (unsigned char)text[i];
        if (c >= '0' && c <= '9')
            c -= '0';
        else if (c >= 'a' && c <= 'f')
            c -= 'a' - 10;
        else if (c >= 'A' && c <= 'F')
            c -= 'A' - 10;
        else
            return CQ_INVALID;
        rgb = (rgb << 4) | (unsigned)c;
    }
    *color = len_bytes == 6 ? rgb | 0xff000000 : (rgb >> 8) | (rgb << 24);
    return CQ_OK;
}

static int separator(char c)
{
    return c == ',' || c == ' ' || c == '\r' || c == '\n' || c == '\t';
}

int cq_priv_palette_parse(CqOptions *opts, const char *list)
{
    if (!opts || !list)
        return CQ_INVALID;
    if (cq_priv_equal(list, "auto"))
        return cq_options_palette(opts, NULL, 0);
    uint32_t colors[CQ_PALETTE];
    int count = 0;
    int begin = 0;
    for (int i = 0; i < CQ_PATH; ++i) {
        if (list[i] && !separator(list[i]))
            continue;
        if (i > begin) {
            if (count >= CQ_PALETTE)
                return CQ_LIMIT;
            size_t len_bytes = (size_t)(i - begin);
            int code = cq_priv_color_parse(list + begin, len_bytes,
                                           &colors[count]);
            if (code < 0)
                return code;
            ++count;
        }
        begin = i + 1;
        if (!list[i])
            return count ? cq_options_palette(opts, colors, count) : CQ_INVALID;
    }
    return CQ_LIMIT;
}

int cq_priv_palette_read(CqOptions *opts, const char *path)
{
    char data[CQ_PATH];
    int len_bytes = cq_priv_read_text(path, data, sizeof data);
    if (len_bytes < 0)
        return len_bytes;
    if (memchr(data, '\0', (size_t)len_bytes))
        return CQ_INVALID;
    return cq_priv_palette_parse(opts, data);
}

static void hex(CqWriter *out, uint32_t pixel)
{
    cq_priv_print(out, "#%06X", (unsigned)(pixel & 0xffffff));
    if ((pixel >> 24) != 255)
        cq_priv_print(out, "%02X", (unsigned)(pixel >> 24));
}

int cq_priv_palette_write(const char *path, const CqDrawing *d, int replace)
{
    if (d->count > CQ_PALETTE)
        return CQ_LIMIT;
    CqWriter out;
    int status = cq_priv_writer_open(&out, path, replace);
    if (status < 0)
        return status;
    for (int i = 0; i < d->count; ++i) {
        hex(&out, d->colors[i]);
        cq_priv_text(&out, "\n");
    }
    return cq_priv_writer_close(&out);
}

void cq_priv_settings_store(CqWriter *out, const CqOptions *opts)
{
    cq_priv_text(out, "calque=1\n");
    for (int i = 0; i < CQ_KEYS; ++i) {
        if (i != CQ_REPLACE)
            cq_priv_print(out, "%s=%d\n", setting_name((CqKey)i), opts->v[i]);
    }
    cq_priv_text(out, "background=");
    if (opts->background == CQ_BACKGROUND_AUTO)
        cq_priv_text(out, "auto");
    else
        hex(out, opts->background);
    cq_priv_text(out, "\npalette=");
    if (!opts->count)
        cq_priv_text(out, "auto");
    for (int i = 0; i < opts->count; ++i) {
        if (i)
            cq_priv_text(out, ",");
        hex(out, opts->colors[i]);
    }
    cq_priv_text(out, "\n");
    if (opts->proposal.seed) {
        assert(opts->count <= CQ_TOP_COLORS);
        assert(opts->proposal.seed < CQ_SEED_MODULUS);
        cq_priv_print(out, "palette-state=%u", opts->proposal.seed);
        for (int i = 0; i < opts->count; ++i) {
            cq_priv_text(out, ",");
            hex(out, opts->proposal.inks[i]);
        }
        cq_priv_text(out, "\n");
    }
}

int cq_priv_settings_write(const char *path, const CqOptions *opts)
{
    CqWriter out;
    int status = cq_priv_writer_open(&out, path, opts->v[CQ_REPLACE]);
    if (status < 0)
        return status;
    cq_priv_settings_store(&out, opts);
    return cq_priv_writer_close(&out);
}

/* A proposal belongs to the palette on the preceding line. Restored colors can
   come from the source or its downsampled copy. */
static int parse_proposal(CqOptions *opts, char *text)
{
    int n = opts->count;
    if (n == 1 || n > CQ_TOP_COLORS ||
        (!n && opts->v[CQ_COLORS] != CQ_FLEXIBLE))
        return CQ_INVALID;
    char *next = strchr(text, ',');
    if (next)
        *next++ = '\0';
    int seed = cq_priv_number_parse(text, CQ_SEED_MODULUS - 1);
    if (seed < 1)
        return CQ_INVALID;
    CqSelection proposal = {.seed = (unsigned)seed};
    for (int i = 0; i < n; ++i) {
        if (!next)
            return CQ_INVALID;
        text = next;
        next = strchr(text, ',');
        if (next)
            *next++ = '\0';
        uint32_t ink;
        if (cq_priv_color_parse(text, strlen(text), &ink) < 0)
            return CQ_INVALID;
        uint32_t color = opts->colors[i];
        if (ink != cq_priv_associate(color) && ink != cq_priv_averaged(color))
            return CQ_INVALID;
        proposal.inks[i] = ink;
    }
    if (next)
        return CQ_INVALID;
    opts->proposal = proposal;
    return CQ_OK;
}

static int parse(CqOptions *opts, char *line, int section)
{
    if (!*line || *line == '#')
        return CQ_OK;
    char *value = strchr(line, '=');
    if (!value)
        return CQ_INVALID;
    *value++ = '\0';
    if (cq_priv_equal(line, "calque"))
        return !section && cq_priv_equal(value, "1") ? CQ_OK : CQ_FORMAT;
    if (cq_priv_equal(line, "palette"))
        return cq_priv_palette_parse(opts, value);
    if (cq_priv_equal(line, "palette-state"))
        return parse_proposal(opts, value);
    if (cq_priv_equal(line, "background")) {
        if (cq_priv_equal(value, "auto"))
            return cq_options_background(opts, CQ_BACKGROUND_AUTO);
        uint32_t color;
        if (cq_priv_color_parse(value, strlen(value), &color) < 0)
            return CQ_INVALID;
        return cq_options_background(opts, color);
    }
    int key = cq_priv_setting_key(line);
    if (key < 0 || key == CQ_REPLACE)
        return CQ_INVALID;
    if (cq_priv_equal(value, "-1"))
        return cq_options_set(opts, (CqKey)key, -1);
    int number = cq_priv_number_parse(value, 1000000);
    if (number < 0)
        return CQ_INVALID;
    return cq_options_set(opts, (CqKey)key, number);
}

int cq_priv_settings_line(FILE *file, char *line)
{
    /* An embedded NUL must never hide the rest of a settings line. */
    for (int i = 0; i < CQ_PATH; ++i) {
        int c = fgetc(file);
        if (c == EOF && ferror(file))
            return CQ_IO;
        if (c == EOF || c == '\n') {
            int n = i > 0 && line[i - 1] == '\r' ? i - 1 : i;
            line[n] = '\0';
            if (memchr(line, '\r', (size_t)n))
                return CQ_CORRUPT;
            return i || c != EOF;
        }
        if (c == 0)
            return CQ_CORRUPT;
        line[i] = (char)c;
    }
    return CQ_LIMIT;
}

int cq_priv_settings_scan(FILE *file, CqOptions *opts, int section)
{
    char line[CQ_PATH];
    int configured = 0;
    for (int i = 0; i < 128; ++i) {
        int code = cq_priv_settings_line(file, line);
        if (code <= 0)
            return !code && section ? CQ_CORRUPT : code;
        if (section && !i) {
            if (strcmp(line, "calque=1"))
                return CQ_FORMAT;
            continue;
        }
        if (section && !strcmp(line, "end"))
            return configured ? CQ_OK : CQ_CORRUPT;
        code = parse(opts, line, section);
        if (code < 0)
            return code;
        if (*line && *line != '#')
            configured = 1;
    }
    return CQ_LIMIT;
}

int cq_priv_settings_read(const char *path, CqOptions *opts)
{
    FILE *f = cq_priv_input_open(path);
    if (!f)
        return CQ_IO;
    CqOptions tmp = *opts;
    int status = cq_priv_settings_scan(f, &tmp, 0);
    status = cq_priv_input_close(f, status);
    if (status == CQ_OK)
        *opts = tmp;
    return status;
}
