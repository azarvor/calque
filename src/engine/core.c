#include "core.h"

#include <assert.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

#include "color.h"
#include "work.h"

/* Packed pixels, file offsets and the public integer ABI use 8-bit bytes
   and 32-bit int on every supported desktop and WebAssembly target. */
_Static_assert(CHAR_BIT == 8, "Calque requires 8-bit bytes");
_Static_assert(sizeof(int) == 4 && INT_MAX == INT32_MAX, "32-bit int required");
_Static_assert(sizeof(uint32_t) == 4, "One pixel occupies four bytes");
_Static_assert(CQ_PIXELS <= INT_MAX / 4, "Four channels per pixel must fit");

/* The lookup table is immutable and shared across contexts. */
const float cq_priv_srgb_lut[256] = {
    0.0f, 0.000303526991f, 0.000607053982f, 0.000910581031f,
    0.00121410796f, 0.00151763496f, 0.00182116206f, 0.00212468905f,
    0.00242821593f, 0.00273174304f, 0.00303526991f, 0.00334653561f,
    0.00367650692f, 0.00402471703f, 0.00439144205f, 0.00477695325f,
    0.00518151606f, 0.00560539169f, 0.00604883255f, 0.0065120901f,
    0.00699541019f, 0.00749903172f, 0.00802319217f, 0.00856812485f,
    0.00913405698f, 0.00972121768f, 0.010329823f, 0.0109600937f,
    0.0116122449f, 0.012286487f, 0.0129830306f, 0.0137020806f,
    0.0144438408f, 0.0152085144f, 0.0159962922f, 0.0168073755f,
    0.0176419523f, 0.0185002182f, 0.0193823576f, 0.0202885587f,
    0.0212190095f, 0.0221738834f, 0.0231533647f, 0.0241576303f,
    0.0251868572f, 0.0262412187f, 0.0273208879f, 0.0284260381f,
    0.0295568425f, 0.0307134502f, 0.0318960398f, 0.0331047736f,
    0.0343398117f, 0.0356013179f, 0.0368894525f, 0.0382043757f,
    0.0395462364f, 0.0409151986f, 0.0423114225f, 0.0437350422f,
    0.0451862141f, 0.0466650948f, 0.0481718332f, 0.0497065745f,
    0.0512694679f, 0.0528606549f, 0.0544802807f, 0.0561284944f,
    0.0578054339f, 0.0595112406f, 0.0612460561f, 0.063010022f,
    0.0648032799f, 0.0666259527f, 0.068478182f, 0.0703601092f,
    0.0722718611f, 0.0742135793f, 0.0761853904f, 0.0781874284f,
    0.0802198276f, 0.0822827145f, 0.0843762159f, 0.0865004659f,
    0.088655591f, 0.0908417106f, 0.093058981f, 0.0953074843f,
    0.0975873619f, 0.0998987406f, 0.102241747f, 0.104616493f,
    0.107023112f, 0.109461717f, 0.111932434f, 0.114435382f,
    0.116970696f, 0.119538449f, 0.122138798f, 0.124771841f,
    0.127437696f, 0.13013652f, 0.132868364f, 0.135633364f,
    0.138431653f, 0.141263321f, 0.144128501f, 0.147027299f,
    0.149959818f, 0.152926177f, 0.155926496f, 0.158960864f,
    0.1620294f, 0.165132225f, 0.168269426f, 0.171441153f,
    0.17464745f, 0.177888468f, 0.181164294f, 0.184475034f,
    0.187820807f, 0.191201717f, 0.194617867f, 0.198069349f,
    0.201556295f, 0.205078766f, 0.208636895f, 0.212230787f,
    0.215860531f, 0.219526231f, 0.223227978f, 0.226965889f,
    0.23074007f, 0.234550595f, 0.238397583f, 0.242281139f,
    0.246201396f, 0.25015837f, 0.254152179f, 0.258182913f,
    0.262250721f, 0.266355664f, 0.270497859f, 0.274677366f,
    0.278894335f, 0.283148795f, 0.287440896f, 0.291770697f,
    0.296138316f, 0.300543845f, 0.304987371f, 0.309468955f,
    0.313988745f, 0.318546832f, 0.323143244f, 0.327778131f,
    0.332451582f, 0.337163657f, 0.341914445f, 0.346704096f,
    0.351532638f, 0.356400162f, 0.361306787f, 0.366252601f,
    0.371237785f, 0.376262218f, 0.381326109f, 0.386429518f,
    0.391572565f, 0.396755308f, 0.401977867f, 0.407240301f,
    0.412542701f, 0.417885154f, 0.423267752f, 0.428690553f,
    0.434153706f, 0.439657241f, 0.445201248f, 0.450785846f,
    0.456411064f, 0.462077051f, 0.467783839f, 0.473531544f,
    0.479320228f, 0.48514998f, 0.491020888f, 0.496933043f,
    0.502886474f, 0.50888133f, 0.514917672f, 0.520995617f,
    0.527115226f, 0.533276498f, 0.539479673f, 0.54572469f,
    0.552011609f, 0.558340609f, 0.56471169f, 0.571125031f,
    0.577580631f, 0.58407861f, 0.590619028f, 0.597202003f,
    0.603827536f, 0.610495746f, 0.617206752f, 0.623960555f,
    0.630757332f, 0.637597024f, 0.644479871f, 0.651405811f,
    0.658374965f, 0.665387452f, 0.67244333f, 0.679542601f,
    0.686685443f, 0.693871915f, 0.701102018f, 0.708375931f,
    0.715693653f, 0.723055243f, 0.730461001f, 0.737910688f,
    0.745404482f, 0.752942443f, 0.76052475f, 0.768151402f,
    0.775822461f, 0.783538043f, 0.791298151f, 0.799102962f,
    0.806952477f, 0.814846814f, 0.822785974f, 0.830770075f,
    0.838799238f, 0.846873462f, 0.854992807f, 0.863157392f,
    0.871367335f, 0.879622579f, 0.887923181f, 0.89626956f,
    0.904661238f, 0.913098812f, 0.921581924f, 0.930111051f,
    0.938685775f, 0.947306693f, 0.955973506f, 0.964686573f,
    0.973445475f, 0.982250869f, 0.991102219f, 1.0f
};

const char *cq_message(int status)
{
    switch (status) {
    case CQ_OK:
        return "Done";
    case CQ_INVALID:
        return "Invalid argument";
    case CQ_MEMORY:
        return "Not enough memory";
    case CQ_LIMIT:
        return "Size or complexity limit exceeded";
    case CQ_IO:
        return "Could not read or write the file";
    case CQ_FORMAT:
        return "Unsupported format or variant";
    case CQ_CORRUPT:
        return "Inconsistent or truncated data";
    case CQ_EXISTS:
        return "The destination already exists";
    case CQ_GEOMETRY:
        return "Invalid contour";
    case CQ_CANCELLED:
        return "Operation canceled";
    default:
        return "Unknown error";
    }
}

void cq_priv_status(int *status, int code)
{
    if (status)
        *status = code;
}

void *cq_priv_array_alloc(int count, size_t element_bytes)
{
    if (count < 1 || element_bytes == 0 ||
        (size_t)count > SIZE_MAX / element_bytes)
        return NULL;
    return calloc((size_t)count, element_bytes);
}

int cq_priv_dimensions(int width, int height)
{
    if (width <= 0 || height <= 0)
        return CQ_INVALID;
    if (width > CQ_SIDE || height > CQ_SIDE || width > CQ_PIXELS / height)
        return CQ_LIMIT;
    return CQ_OK;
}

void cq_image_free(CqImage **ptr)
{
    if (!ptr || !*ptr)
        return;
    free((*ptr)->pixels);
    free(*ptr);
    *ptr = NULL;
}

CqImage *cq_image_alloc(int width, int height, unsigned flags, int *status)
{
    int code = flags ? CQ_INVALID : cq_priv_dimensions(width, height);
    if (code < 0) {
        cq_priv_status(status, code);
        return NULL;
    }

    int nb_pixels = width * height;
    CqImage *image = malloc(sizeof(*image));
    if (image) {
        *image = (CqImage){.width = width, .height = height};
        image->pixels = cq_priv_array_alloc(nb_pixels, sizeof(*image->pixels));
        if (!image->pixels)
            cq_image_free(&image);
    }
    cq_priv_status(status, image ? CQ_OK : CQ_MEMORY);
    return image;
}

uint32_t *cq_image_pixels(CqImage *image, int *width, int *height)
{
    if (!image)
        return NULL;
    if (width)
        *width = image->width;
    if (height)
        *height = image->height;
    return image->pixels;
}

/* The default -1 defers a choice to the profile. It is not a user value. */
typedef struct CqOptionRange {
    int minimum;
    int maximum;
    int initial;
} CqOptionRange;

static const CqOptionRange ranges[] = {
    [CQ_CATEGORY]      = {0, CQ_AUTO, CQ_AUTO},
    [CQ_QUALITY]       = {0, CQ_AUTO, CQ_AUTO},
    [CQ_COLORS]        = {0, CQ_FLEXIBLE, 0},
    [CQ_SENSITIVITY]   = {0, 2, 1},
    [CQ_PALETTE_AA]    = {0, 1, -1},
    [CQ_DETAIL]        = {1, 12, -1},
    [CQ_MIN_AREA]      = {0, 1000000, -1},
    [CQ_REJECTION]     = {0, 2, -1},
    [CQ_CLUSTER]       = {0, 1, 1},
    [CQ_SMOOTH]        = {1, 12, -1},
    [CQ_CORNERS]       = {0, 1, -1},
    [CQ_CURVES]        = {1, 12, -1},
    [CQ_CONTOUR_AA]    = {0, 1, -1},
    [CQ_NOISE]         = {0, 3, -1},
    [CQ_LINES]         = {0, 1, 0},
    [CQ_STROKE]        = {0, 1, 0},
    [CQ_GROUP]         = {0, CQ_BY_COLOR, CQ_BY_COLOR},
    [CQ_ALPHA]         = {0, 1, 0},
    [CQ_SCALE]         = {1, 6400, 100},
    [CQ_DPI]           = {1, CQ_MAX_DPI, 72},
    [CQ_ADVANCED]      = {0, 1, 0},
    [CQ_DXF_MODE]      = {0, CQ_DXF_POLYLINE, CQ_DXF_FINE},
    [CQ_REPLACE]       = {0, 1, 0},
    [CQ_EPS_FULL]      = {0, 1, 1},
    [CQ_RASTER_WIDTH]  = {0, CQ_SIDE, 0},
    [CQ_RASTER_HEIGHT] = {0, CQ_SIDE, 0},
    [CQ_GRID]          = {0, 1, 0},
    [CQ_KEEP_ISLANDS]  = {0, 1, 0},
    [CQ_SUGGESTION]    = {0, CQ_FLEXIBLE, 0},
    [CQ_DECIMALS]      = {1, 6, 2}
};

_Static_assert(sizeof ranges / sizeof *ranges == CQ_KEYS,
               "Missing option range");

void cq_priv_options_init(CqOptions *options)
{
    *options = (CqOptions){.background = CQ_BACKGROUND_AUTO};
    for (int i = 0; i < CQ_KEYS; ++i)
        options->v[i] = ranges[i].initial;
}

CqOptions *cq_options_alloc(unsigned flags)
{
    if (flags)
        return NULL;
    CqOptions *options = malloc(sizeof(*options));
    if (options)
        cq_priv_options_init(options);
    return options;
}

void cq_options_free(CqOptions **ptr)
{
    if (!ptr || !*ptr)
        return;
    free(*ptr);
    *ptr = NULL;
}

int cq_options_set(CqOptions *options, uint32_t key, int value)
{
    if (!options || key >= CQ_KEYS)
        return CQ_INVALID;
    const CqOptionRange *range = &ranges[key];
    if (value == -1)
        value = range->initial;
    else if (value < range->minimum || value > range->maximum)
        return CQ_INVALID;
    if (key == CQ_SUGGESTION && value != 0 && value != CQ_FLEXIBLE &&
        (value < 2 || value > CQ_TOP_COLORS))
        return CQ_INVALID;

    if (key == CQ_SCALE) {
        options->v[CQ_RASTER_WIDTH] = 0;
        options->v[CQ_RASTER_HEIGHT] = 0;
    }
    if (key == CQ_SUGGESTION && value > 0) {
        options->count = 0;
        options->v[CQ_COLORS] = 0;
        options->proposal = (CqSelection){0};
    }
    if (key == CQ_COLORS) {
        options->v[CQ_SUGGESTION] = 0;
        if (!options->count)
            options->proposal = (CqSelection){0};
    }
    options->v[key] = value;
    return CQ_OK;
}

int cq_options_palette(CqOptions *options, const uint32_t *colors, int count)
{
    if (!options || count < 0 || count > CQ_PALETTE || (count && !colors))
        return CQ_INVALID;
    if (count) {
        (void)memmove(options->colors, colors, (size_t)count * sizeof(*colors));
        options->v[CQ_SUGGESTION] = 0;
    }
    options->count = count;
    options->proposal = (CqSelection){0};
    return CQ_OK;
}

int cq_options_background(CqOptions *options, uint32_t color)
{
    if (!options ||
        (color && color != CQ_BACKGROUND_AUTO && (color >> 24) != 255))
        return CQ_INVALID;
    options->background = color;
    return CQ_OK;
}

void cq_drawing_free(CqDrawing **ptr)
{
    if (!ptr || !*ptr)
        return;
    CqDrawing *drawing = *ptr;
    cq_priv_paths_uninit(&drawing->paths);
    free(drawing->labels);
    free(drawing->colors);
    free(drawing->inks);
    free(drawing);
    *ptr = NULL;
}

CqDrawing *cq_priv_drawing_alloc(int width, int height)
{
    if (cq_priv_dimensions(width, height) < 0)
        return NULL;
    CqDrawing *d = calloc(1, sizeof(*d));
    if (d) {
        d->width = width;
        d->height = height;
        d->labels = cq_priv_array_alloc(width * height, sizeof(*d->labels));
        if (!d->labels)
            cq_drawing_free(&d);
    }
    return d;
}

CqDrawing *cq_drawing_alloc(const CqImage *image, const CqOptions *options,
                            unsigned flags, int *status)
{
    CqWork *work = cq_priv_work_alloc(image, options, flags, status);
    if (!work)
        return NULL;
    int code = CQ_OK;
    int maximum = 2048 + image->width * image->height;
    for (int step = 0; step < maximum; ++step) {
        code = cq_priv_work_step(work);
        if (code <= 0)
            break;
    }
    if (code > 0)
        code = CQ_LIMIT;
    CqDrawing *drawing = code == CQ_OK ? cq_priv_work_take(work, NULL) : NULL;
    cq_priv_work_free(&work);
    cq_priv_status(status, code);
    return drawing;
}
