#include "app.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#endif

#include "choice.h"

enum { CQ_MAX_HIDDEN = 256 };

typedef struct CqRequest {
    CqOptions opts;
    CqLanguage language;
    const char *check_language;
    const char *args[CQ_APP_MAX_INPUTS];
    int count;
    const char *batch;
    const char *format;
    const char *palette;
    const char *regions;
    const char *settings;
    const char *pending;
    int hide[CQ_MAX_HIDDEN][2];
    int hidden;
    int crop[4];
    int size_pixels[2];
    int turns;
    int shrink;
    int trace;
    int positional;
    int demo;
    int info;
    int palettes;
    int source;
    int help;
    int version;
} CqRequest;

static const struct {
    const char *flags;
    CqMessage text;
} help[] = {
    {NULL, CQ_MSG_CLI_INTRO},
    {NULL, CQ_MSG_CLI_FILE},
    {NULL, CQ_MSG_CLI_DEMO},
    {NULL, CQ_MSG_CLI_BATCH},
    {NULL, CQ_MSG_CLI_INFO_EXAMPLE},
    {NULL, CQ_MSG_COUNT},
    {NULL, CQ_MSG_CLI_LANGUAGE},
    {"--lang CODE|FILE", CQ_MSG_CLI_LANG},
    {"--check-lang FILE", CQ_MSG_CLI_CHECK},
    {NULL, CQ_MSG_COUNT},
    {NULL, CQ_MSG_CLI_PREPARE},
    {"--crop x,y,w,h", CQ_MSG_CLI_CROP},
    {"--rotate 0|90|180|270", CQ_MSG_CLI_ROTATE},
    {"--size WxH", CQ_MSG_CLI_SIZE},
    {"--shrink", CQ_MSG_CLI_SHRINK},
    {NULL, CQ_MSG_COUNT},
    {NULL, CQ_MSG_CLI_TRACING},
    {"--from-segments", CQ_MSG_CLI_FROM_SEGMENTS},
    {"--type auto|photo|logo-aa|logo", CQ_MSG_CLI_TYPE},
    {"--quality auto|high|medium|low", CQ_MSG_CLI_QUALITY},
    {"--profile 0..8", CQ_MSG_CLI_PROFILE},
    {"--colors auto|1..256|free", CQ_MSG_CLI_COLORS},
    {"--palettes", CQ_MSG_CLI_PALETTES},
    {"--suggestion 2..12|free", CQ_MSG_CLI_SUGGESTION},
    {"--palette RRGGBB,RRGGBBAA,...", CQ_MSG_CLI_PALETTE},
    {"--palette-file FILE", CQ_MSG_CLI_PALETTE_FILE},
    {"--background auto|keep|white|RRGGBB", CQ_MSG_CLI_BACKGROUND},
    {NULL, CQ_MSG_COUNT},
    {NULL, CQ_MSG_CLI_ADVANCED_HEADING},
    {"--advanced", CQ_MSG_CLI_ADVANCED},
    {"--detail 1..12", CQ_MSG_CLI_DETAIL},
    {"--smooth 1..12", CQ_MSG_CLI_SMOOTH},
    {"--curves 1..12", CQ_MSG_CLI_CURVES},
    {"--min-area 0..1000000", CQ_MSG_CLI_MIN_AREA},
    {"--noise 0..3", CQ_MSG_CLI_NOISE},
    {"--rejection 0..2", CQ_MSG_CLI_REJECTION},
    {"--sensitivity 0..2", CQ_MSG_CLI_SENSITIVITY},
    {"--corners 0|1  --no-corners", CQ_MSG_CLI_CORNERS},
    {"--cluster 0|1", CQ_MSG_CLI_CLUSTER},
    {"--palette-aa 0|1", CQ_MSG_CLI_PALETTE_AA},
    {"--contour-aa 0|1", CQ_MSG_CLI_CONTOUR_AA},
    {NULL, CQ_MSG_COUNT},
    {NULL, CQ_MSG_CLI_OUTPUT},
    {"--hide x,y", CQ_MSG_CLI_HIDE},
    {"--lines", CQ_MSG_CLI_LINES},
    {"--stroke 0|1  --no-stroke", CQ_MSG_CLI_STROKE},
    {"--grid", CQ_MSG_CLI_GRID},
    {"--keep-islands", CQ_MSG_CLI_KEEP_ISLANDS},
    {"--group 0|1|2", CQ_MSG_CLI_GROUP},
    {"--alpha 0|1", CQ_MSG_CLI_ALPHA},
    {"--decimals 1..6", CQ_MSG_CLI_DECIMALS},
    {"--eps-full  --eps-short", CQ_MSG_CLI_EPS},
    {"--dxf-mode 0|1|2|3", CQ_MSG_CLI_DXF},
    {"--dxf-poly", CQ_MSG_CLI_DXF_POLY},
    {"--scale 1..6400  --dpi 1..9600", CQ_MSG_CLI_SCALE},
    {"--width W  --height H", CQ_MSG_CLI_DIMENSIONS},
    {"--segments FILE.png", CQ_MSG_CLI_SEGMENTS},
    {"--source", CQ_MSG_CLI_SOURCE},
    {"--settings FILE", CQ_MSG_CLI_SETTINGS},
    {"--save-settings FILE", CQ_MSG_CLI_SAVE_SETTINGS},
    {"--save-palette FILE", CQ_MSG_CLI_SAVE_PALETTE},
    {"--info", CQ_MSG_CLI_INFO},
    {"--replace", CQ_MSG_CLI_REPLACE},
    {"--", CQ_MSG_CLI_END},
    {NULL, CQ_MSG_COUNT},
    {NULL, CQ_MSG_CLI_VECTORS},
    {NULL, CQ_MSG_CLI_RASTERS},
    {NULL, CQ_MSG_CLI_READ_ONLY},
};

static void usage(const CqLanguage *lang)
{
    for (size_t i = 0; i < sizeof(help) / sizeof(*help); ++i) {
        const char *text = cq_priv_translate(lang, help[i].text);
        if (help[i].flags)
            (void)printf("  %-36s %s\n", help[i].flags, text);
        else
            (void)puts(text);
    }
}

static void line(const CqLanguage *lang, CqMessage id, ...)
{
    va_list args;
    va_start(args, id);
    (void)vprintf(cq_priv_translate(lang, id), args);
    va_end(args);
    (void)putchar('\n');
}

static void language_error(const CqLanguage *lang, const char *path,
                           CqLanguageError issue)
{
    const char *reason = cq_priv_translate(lang, issue.reason);
    (void)fprintf(stderr, "%s — ", path);
    if (issue.line)
        (void)fprintf(stderr, cq_priv_translate(lang, CQ_MSG_LANGUAGE_LINE),
                      issue.line, reason);
    else
        (void)fputs(reason, stderr);
    (void)fputc('\n', stderr);
}

static int check_language(const CqRequest *req)
{
    CqLanguage checked = {0};
    CqLanguageError issue;
    const CqLanguage *lang = &req->language;
    int status = cq_priv_language_file(&checked, req->check_language, &issue);
    if (status < 0) {
        language_error(lang, req->check_language, issue);
        return status;
    }
    for (int i = 0; i < CQ_MSG_COUNT; ++i) {
        CqMessage id = (CqMessage)i;
        if (!checked.offset_bytes[i] ||
            !checked.storage[checked.offset_bytes[i]])
            (void)printf("%s   %s\n",
                         cq_priv_translate(lang, CQ_MSG_LANGUAGE_MISSING),
                         cq_priv_message_key(id));
    }
    line(lang, CQ_MSG_LANGUAGE_CHECK, checked.count, CQ_MSG_COUNT,
         CQ_MSG_COUNT - checked.count);
    return CQ_OK;
}

static int category(const char *v)
{
    if (cq_priv_equal(v, "auto"))
        return CQ_AUTO;
    if (cq_priv_equal(v, "photo"))
        return 0;
    if (cq_priv_equal(v, "logo-aa") || cq_priv_equal(v, "logo_aa"))
        return 1;
    if (cq_priv_equal(v, "logo"))
        return 2;
    return cq_priv_number_parse(v, 3);
}

static int quality(const char *v)
{
    if (cq_priv_equal(v, "auto"))
        return CQ_AUTO;
    if (cq_priv_equal(v, "high"))
        return 0;
    if (cq_priv_equal(v, "medium"))
        return 1;
    if (cq_priv_equal(v, "low"))
        return 2;
    return cq_priv_number_parse(v, 3);
}

static int set_key(CqOptions *opts, int key, const char *v)
{
    if (key < 0 || key >= CQ_KEYS)
        return CQ_INVALID;
    int value;
    if (key == CQ_CATEGORY)
        value = category(v);
    else if (key == CQ_QUALITY)
        value = quality(v);
    else if ((key == CQ_COLORS || key == CQ_SUGGESTION) &&
             cq_priv_equal(v, "free"))
        value = CQ_FLEXIBLE;
    else if (key == CQ_COLORS && cq_priv_equal(v, "auto"))
        value = 0;
    else
        value = cq_priv_number_parse(v, 1000000);
    if (value < 0)
        return CQ_INVALID;
    if (key == CQ_COLORS)
        opts->count = 0;
    return cq_options_set(opts, (CqKey)key, value);
}

static int configure(CqOptions *opts, const char *name, const char *v)
{
    if (cq_priv_equal(name, "settings"))
        return cq_priv_settings_read(v, opts);
    if (cq_priv_equal(name, "palette"))
        return cq_priv_palette_parse(opts, v);
    if (cq_priv_equal(name, "palette-file"))
        return cq_priv_palette_read(opts, v);
    if (cq_priv_equal(name, "background")) {
        uint32_t color = 0;
        if (cq_priv_equal(v, "auto"))
            return cq_options_background(opts, CQ_BACKGROUND_AUTO);
        if (cq_priv_equal(v, "keep"))
            return cq_options_background(opts, 0);
        if (cq_priv_equal(v, "white"))
            return cq_options_background(opts, 0xffffffff);
        if (cq_priv_color_parse(v, strlen(v), &color) < 0)
            return CQ_INVALID;
        return cq_options_background(opts, color);
    }
    if (cq_priv_equal(name, "profile")) {
        int n = cq_priv_number_parse(v, 8);
        if (n < 0)
            return CQ_INVALID;
        opts->v[CQ_CATEGORY] = 2 - n / 3;
        opts->v[CQ_QUALITY] = 2 - n % 3;
        opts->v[CQ_ADVANCED] = 0;
        return CQ_OK;
    }
    int key = cq_priv_equal(name, "type") ? CQ_CATEGORY :
                                            cq_priv_setting_key(name);
    return set_key(opts, key, v);
}

static int dimensions(const char *v, char sep, int *out, int length)
{
    size_t pos = 0;
    for (int i = 0; i < length; ++i) {
        char number[10] = {0};
        size_t n = 0;
        for (; n < 9 && v[pos] >= '0' && v[pos] <= '9'; ++n)
            number[n] = v[pos++];
        out[i] = cq_priv_number_parse(number, CQ_SIDE);
        char expected = i + 1 == length ? 0 : sep;
        if (out[i] < 0 || v[pos] != expected)
            return CQ_INVALID;
        ++pos;
    }
    if (length == 4)
        return out[2] && out[3] ? CQ_OK : CQ_INVALID;
    return sep == ',' || out[0] || out[1] ? CQ_OK : CQ_INVALID;
}

static int assign(CqRequest *req, const char *name, const char *value)
{
    if (cq_priv_equal(name, "lang")) {
        CqLanguageError issue;
        int code = cq_priv_language_load(&req->language, value, &issue);
        if (code < 0)
            language_error(&req->language, value, issue);
        return code;
    }
    if (cq_priv_equal(name, "check-lang")) {
        req->check_language = value;
        return CQ_OK;
    }
    if (cq_priv_equal(name, "hide")) {
        if (req->hidden >= CQ_MAX_HIDDEN)
            return CQ_LIMIT;
        int status = dimensions(value, ',', req->hide[req->hidden], 2);
        if (!status)
            ++req->hidden;
        return status;
    }
    if (cq_priv_equal(name, "crop"))
        return dimensions(value, ',', req->crop, 4);
    if (cq_priv_equal(name, "size"))
        return dimensions(value, 'x', req->size_pixels, 2);
    if (cq_priv_equal(name, "rotate")) {
        int angle = cq_priv_number_parse(value, 270);
        if (angle < 0 || angle % 90)
            return CQ_INVALID;
        req->turns = angle / 90;
        return CQ_OK;
    }
    if (cq_priv_equal(name, "batch"))
        req->batch = value;
    else if (cq_priv_equal(name, "format"))
        req->format = value;
    else if (cq_priv_equal(name, "segments"))
        req->regions = value;
    else if (cq_priv_equal(name, "save-palette"))
        req->palette = value;
    else if (cq_priv_equal(name, "save-settings"))
        req->settings = value;
    else
        return configure(&req->opts, name, value);
    return CQ_OK;
}

static int option(CqRequest *req, const char *arg)
{
    if (!arg || !*arg || strlen(arg) >= CQ_PATH)
        return CQ_INVALID;
    if (req->pending) {
        const char *key = req->pending;
        req->pending = NULL;
        return assign(req, key, arg);
    }
    if (!req->positional && cq_priv_equal(arg, "-h"))
        req->help = 1;
    else if (req->positional || arg[0] != '-' || arg[1] != '-') {
        if (req->count == CQ_APP_MAX_INPUTS)
            return CQ_LIMIT;
        req->args[req->count++] = arg;
    } else if (cq_priv_equal(arg, "--")) {
        req->positional = 1;
    } else if (cq_priv_equal(arg, "--help")) {
        req->help = 1;
    } else if (cq_priv_equal(arg, "--version")) {
        req->version = 1;
    } else if (cq_priv_equal(arg, "--demo")) {
        req->demo = 1;
    } else if (cq_priv_equal(arg, "--info")) {
        req->info = 1;
    } else if (cq_priv_equal(arg, "--palettes")) {
        req->info = 1;
        req->palettes = 1;
    } else if (cq_priv_equal(arg, "--from-segments")) {
        req->trace = 1;
    } else if (cq_priv_equal(arg, "--shrink")) {
        req->shrink = 1;
    } else if (cq_priv_equal(arg, "--source")) {
        req->source = 1;
    } else if (cq_priv_equal(arg, "--no-stroke")) {
        req->opts.v[CQ_STROKE] = 0;
    } else if (cq_priv_equal(arg, "--eps-short")) {
        req->opts.v[CQ_EPS_FULL] = 0;
    } else if (cq_priv_equal(arg, "--dxf-poly")) {
        req->opts.v[CQ_DXF_MODE] = CQ_DXF_POLYLINE;
    } else if (cq_priv_equal(arg, "--no-corners")) {
        req->opts.v[CQ_CORNERS] = 0;
    } else if (cq_priv_equal(arg, "--eps-full") ||
               cq_priv_equal(arg, "--replace") ||
               cq_priv_equal(arg, "--lines") || cq_priv_equal(arg, "--grid") ||
               cq_priv_equal(arg, "--keep-islands") ||
               cq_priv_equal(arg, "--advanced")) {
        return set_key(&req->opts, cq_priv_setting_key(arg + 2), "1");
    } else {
        req->pending = arg + 2;
    }
    return CQ_OK;
}

static void report(const CqLanguage *lang, const CqDrawing *d, int trace)
{
    static const char *const types[] = {"photo", "logo-aa", "logo"};
    static const char *const levels[] = {"high", "medium", "low"};
    const CqAnalysis *a = &d->analysis;
    const CqProfile *p = &d->profile;
    int lines = 0;
    for (int i = 0; i < d->paths.curve_count; ++i)
        lines += d->paths.curves[i].line;
    line(lang, CQ_MSG_REPORT_PROFILE, d->width, d->height, types[a->category],
         levels[a->quality], p->code);
    if (trace) {
        (void)puts(cq_priv_translate(lang, CQ_MSG_REPORT_REGIONS));
    } else {
        if (d->background)
            line(lang, CQ_MSG_REPORT_OPAQUE,
                 (unsigned)d->background & 0xffffffu);
        else
            (void)puts(cq_priv_translate(lang, CQ_MSG_REPORT_ALPHA));
        if (a->colors)
            line(lang, CQ_MSG_REPORT_METRICS, a->energy, a->sharpness,
                 a->distant);
        line(lang, CQ_MSG_REPORT_PASSES, p->initial, p->final, p->iterations,
             p->minimum);
    }
    if (a->initial_choice && a->initial_choice != CQ_FLEXIBLE)
        line(lang, CQ_MSG_REPORT_RETRY, a->initial_choice);
    if (a->suggestions.selected == CQ_FLEXIBLE)
        line(lang, CQ_MSG_REPORT_UNLIMITED, a->suggestions.first);
    else if (a->suggestions.selected)
        line(lang, CQ_MSG_REPORT_RECOMMEND, a->suggestions.selected,
             a->suggestions.first);
    line(lang, CQ_MSG_REPORT_COUNTS, a->peaks, d->count, d->paths.components,
         d->paths.loop_count);
    line(lang, CQ_MSG_REPORT_CURVES, lines, d->paths.curve_count - lines,
         d->paths.ref_count);
}

static void show_palettes(const CqLanguage *lang, const CqSuggestions *s)
{
    if (!s->selected) {
        (void)puts(cq_priv_translate(lang, CQ_MSG_REPORT_NONE));
        return;
    }
    (void)puts(cq_priv_translate(lang, CQ_MSG_REPORT_HEADING));
    for (int k = 2; k <= CQ_TOP_COLORS; ++k) {
        double error = s->error[k];
        (void)printf("%2d   %10.6f  %10.6f  ", k, error,
                     cq_priv_penalized(error, k));
        for (int i = 0; i < k; ++i) {
            uint32_t color = s->colors[k][i];
            unsigned rgba = (unsigned)((color << 8) | (color >> 24));
            (void)printf(" #%08X", rgba);
        }
        if (k == s->selected)
            (void)printf("  %s", cq_priv_translate(lang, CQ_MSG_REPORT_BEST));
        if (k == s->first)
            (void)printf("  %s",
                         cq_priv_translate(lang, CQ_MSG_REPORT_MINIMUM));
        (void)putchar('\n');
    }
}

static int extra(const CqRequest *req, const CqDrawing *d)
{
    if (req->info) {
        report(&req->language, d, req->trace);
        if (req->hidden) {
            int n = d->paths.pick.hidden;
            line(&req->language, n == 1 ? CQ_MSG_MASK_ONE : CQ_MSG_MASK_MANY,
                 n);
        }
    }
    if (req->palettes)
        show_palettes(&req->language, &d->analysis.suggestions);
    if (req->palette) {
        int code = cq_priv_palette_write(req->palette, d,
                                         req->opts.v[CQ_REPLACE]);
        if (code < 0)
            return code;
    }
    if (!req->regions)
        return CQ_OK;
    int status;
    CqImage *flat = cq_drawing_render(d, 0, 0, &status);
    if (flat)
        status = cq_image_write(flat, req->regions, &req->opts, 0);
    cq_image_free(&flat);
    return status;
}

static int proportional(int source, int other, int target)
{
    int size = (source * target + other / 2) / other;
    return size > 0 ? size : 1;
}

static CqImage *prepare_alloc(const CqRequest *req, const char *input,
                              int *code)
{
    CqImage *src = req->demo ? cq_priv_demo_alloc(code) :
                               cq_image_read(input, 0, code);
    if (!src)
        return NULL;
    if (req->turns || req->crop[2]) {
        int w = req->crop[2] ? req->crop[2] : src->width;
        int h = req->crop[3] ? req->crop[3] : src->height;
        CqImage *dst = cq_priv_crop_alloc(src, req->crop[0], req->crop[1], w, h,
                                          req->turns, code);
        cq_image_free(&src);
        if (!dst)
            return NULL;
        src = dst;
    }
    int w = req->size_pixels[0];
    int h = req->size_pixels[1];
    if (!w && !h)
        return src;
    if (!w)
        w = proportional(src->width, src->height, h);
    if (!h)
        h = proportional(src->height, src->width, w);
    if (w == src->width && h == src->height)
        return src;
    CqImage *dst = req->trace ? cq_priv_sample_alloc(src, w, h, 0, code) :
                                cq_priv_resize_alloc(src, w, h, code);
    cq_image_free(&src);
    return dst;
}

static int convert(const CqRequest *req, const char *input,
                   const CqOutputs *out)
{
    int code;
    CqImage *image = prepare_alloc(req, input, &code);
    if (!image)
        return code;
    if (req->shrink && cq_priv_shrink_factor(image) > 1) {
        CqImage *small = cq_priv_shrink_alloc(image, req->trace, &code);
        cq_image_free(&image);
        if (!small)
            return code;
        image = small;
    }
    if (req->source) {
        code = cq_priv_output_write(out, NULL, image, &req->opts);
        cq_image_free(&image);
        return code;
    }
    unsigned flags = req->hidden ? CQ_SELECTABLE : 0;
    CqDrawing *d = req->trace ?
                       cq_trace_alloc(image, &req->opts, flags, &code) :
                       cq_drawing_alloc(image, &req->opts, flags, &code);
    cq_image_free(&image);
    for (int i = 0; !code && i < req->hidden; ++i) {
        const int *at = req->hide[i];
        code = cq_drawing_set_hidden(d, at[0] + 0.5, at[1] + 0.5, 1, 0);
    }
    if (!code)
        code = extra(req, d);
    if (code == CQ_OK && out->count)
        code = cq_priv_output_write(out, d, NULL, &req->opts);
    cq_drawing_free(&d);
    return code;
}

static int auxiliaries(const CqRequest *req, const char *input,
                       const CqOutputs *out)
{
    const char *paths[] = {input, req->regions, req->palette, req->settings};
    for (int i = 1; i < 4; ++i) {
        for (int k = 0; k < i; ++k) {
            if (cq_priv_same_path(paths[i], paths[k]))
                return CQ_INVALID;
        }
        for (int k = 0; k < out->count; ++k) {
            if (cq_priv_same_path(paths[i], out->path[k]))
                return CQ_INVALID;
        }
        if (paths[i] && !req->opts.v[CQ_REPLACE] &&
            cq_priv_file_id(paths[i]).valid)
            return CQ_EXISTS;
    }
    return CQ_OK;
}

/* Validate every path before writing. With --replace, a batch must never turn
   an earlier output into a later input. */
static int destinations(const CqRequest *req, const CqFormats *types,
                        char *paths)
{
    CqFileId sources[CQ_APP_MAX_INPUTS];
    for (int i = 0; i < req->count; ++i) {
        sources[i] = cq_priv_file_id(req->args[i]);
        if (cq_priv_same_path(req->args[i], req->settings))
            return CQ_INVALID;
    }
    /* All inputs use identical suffixes, so one name per image suffices to
       detect duplicate stems. */
    char *storage = paths + req->count * CQ_PATH;
    for (int i = 0; i < req->count; ++i) {
        CqOutputs out;
        int code = cq_priv_batch_names(&out, storage, types, req->batch,
                                       req->args[i]);
        if (code < 0)
            return code;
        for (int k = 0; k < i; ++k) {
            if (cq_priv_equal(paths + k * CQ_PATH, out.path[0]))
                return CQ_EXISTS;
        }
        (void)memcpy(paths + i * CQ_PATH, out.path[0], strlen(out.path[0]) + 1);
        for (int j = 0; j < out.count; ++j) {
            if (req->source && cq_priv_format(out.path[j]) >= CQ_FMT_SVG)
                return CQ_FORMAT;
            if (cq_priv_same_path(out.path[j], req->settings))
                return CQ_INVALID;
            CqFileId target = cq_priv_file_id(out.path[j]);
            for (int k = 0; target.valid && k < req->count; ++k) {
                CqFileId id = sources[k];
                if (id.valid && target.volume == id.volume &&
                    target.number == id.number)
                    return CQ_INVALID;
            }
        }
    }
    return CQ_OK;
}

static int batch(const CqRequest *req)
{
    if (req->demo || !req->count || req->regions || req->palette ||
        (req->source && req->palettes))
        return CQ_INVALID;
    CqFormats types;
    int status = cq_priv_formats_parse(&types,
                                       req->format ? req->format : "svg");
    if (status < 0)
        return status;
    char *paths = cq_priv_array_alloc(req->count + types.count, CQ_PATH);
    if (!paths)
        return CQ_MEMORY;
    status = destinations(req, &types, paths);
    if (status == CQ_OK && req->settings)
        status = cq_priv_settings_write(req->settings, &req->opts);
    int errors = 0;
    for (int i = 0; status == CQ_OK && i < req->count; ++i) {
        const char *path = req->args[i];
        CqOutputs out;
        int code = cq_priv_batch_names(&out, paths, &types, req->batch, path);
        if (!code)
            code = cq_priv_output_check(&out, path, req->opts.v[CQ_REPLACE],
                                        req->source);
        if (!code)
            code = convert(req, path, &out);
        (void)fprintf(stderr, "[%d/%d] %s", i + 1, req->count, path);
        for (int j = 0; j < out.count; ++j)
            (void)fprintf(stderr, " → %s", out.path[j]);
        (void)fprintf(stderr, "   %s\n",
                      cq_priv_status_text(&req->language, code));
        if (code < 0)
            ++errors;
    }
    free(paths);
    return errors ? CQ_IO : status;
}

static int execute(const CqRequest *req)
{
    if (req->help) {
        usage(&req->language);
        return CQ_OK;
    }
    if (req->version) {
        (void)puts("Calque 1.0");
        return CQ_OK;
    }
    if (req->pending || (req->source && req->hidden))
        return CQ_INVALID;
    if (req->check_language)
        return check_language(req);
    if (req->batch)
        return batch(req);
    if (req->format)
        return CQ_INVALID;
    int n = req->count + req->demo;
    if (!n && !req->hidden && req->settings && !req->regions && !req->palette)
        return cq_priv_settings_write(req->settings, &req->opts);
    if (n < 1 || (n == 1 && !req->info && !req->regions && !req->palette))
        return CQ_INVALID;
    if (n > CQ_APP_MAX_OUTPUTS + 1)
        return CQ_LIMIT;
    const char *input = req->demo ? NULL : req->args[0];
    CqOutputs out = {.count = n - 1};
    for (int j = 0; j < out.count; ++j)
        out.path[j] = req->args[j + 1 - req->demo];
    if (req->source &&
        (!out.count || req->regions || req->palette || req->palettes))
        return CQ_INVALID;
    int code = cq_priv_output_check(&out, input, req->opts.v[CQ_REPLACE],
                                    req->source);
    if (!code)
        code = auxiliaries(req, input, &out);
    if (!code && req->settings)
        code = cq_priv_settings_write(req->settings, &req->opts);
    return code ? code : convert(req, input, &out);
}

static int finish(CqRequest *req, int status)
{
    if (req->demo)
        cq_priv_demo_options(&req->opts);
    if (status == CQ_OK)
        status = execute(req);

    /* A redirected report may fail only at flush or close. Keep an earlier
       command error and send diagnostics to stderr on a best-effort basis. */
    if (req->help || req->version || req->info || req->palettes ||
        req->check_language) {
        int failed = fflush(stdout) != 0 || ferror(stdout);
        if (fclose(stdout) != 0)
            failed = 1;
        if (status == CQ_OK && failed)
            status = CQ_IO;
    }
    if (status < 0) {
        const CqLanguage *lang = &req->language;
        (void)fprintf(stderr, cq_priv_translate(lang, CQ_MSG_REPORT_ERROR),
                      cq_priv_status_text(lang, status));
        (void)fputc('\n', stderr);
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}

#ifdef _WIN32
int wmain(int argc, wchar_t *argv[])
{
    CqRequest req = {.help = argc == 1};
    cq_priv_options_init(&req.opts);
    int capacity = 131072;
    char *args = cq_priv_array_alloc(capacity, sizeof(*args));
    if (!args)
        return EXIT_FAILURE;
    int pos = 0;
    int status = CQ_OK;
    for (int i = 1; i < argc && status == CQ_OK; ++i) {
        int n = WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, args + pos,
                                    capacity - pos, NULL, NULL);
        if (n <= 0 || n > capacity - pos) {
            status = CQ_LIMIT;
            break;
        }
        status = option(&req, args + pos);
        pos += n;
    }
    int result = finish(&req, status);
    free(args);
    return result;
}
#else
int main(int argc, char *argv[])
{
    CqRequest req = {.help = argc == 1};
    cq_priv_options_init(&req.opts);
    int status = CQ_OK;
    for (int i = 1; i < argc && status == CQ_OK; ++i)
        status = option(&req, argv[i]);
    return finish(&req, status);
}
#endif
