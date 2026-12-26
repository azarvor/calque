#include "ui.h"

#include <math.h>
#include <assert.h>

typedef struct CqSymbol {
    signed char points[64];
} CqSymbol;

/* Coordinates use a 20-pixel em. A stroke break keeps separate icon parts
   disconnected. */
static const CqSymbol symbols[] = {
    [CQ_ICON_NONE] = {{0}},
    [CQ_ICON_OPEN] = {{2,  15, 2, 4,  8, 4, 10, 6, 17, 6,  17, 9,
                       -1, 0,  2, 16, 5, 9, 19, 9, 16, 16, 2,  16}},
    [CQ_ICON_SAVE] = {{10, 2,  10, 13, -1, 0, 6,  9,  10, 13, 14,
                       9,  -1, 0,  3,  12, 3, 17, 17, 17, 17, 12}},
    [CQ_ICON_UPLOAD] = {{10, 13, 10, 3, -1, 0, 6,  7,  10, 3,  14,
                         7,  -1, 0,  3, 12, 3, 17, 17, 17, 17, 12}},
    [CQ_ICON_UNDO] = {{7,  4, 3,  8,  7,  12, -1, 0,  3,  8,  13, 8,
                       16, 9, 17, 11, 17, 13, 16, 15, 14, 16, 10, 16}},
    [CQ_ICON_REDO] = {{13, 4, 17, 8,  13, 12, -1, 0,  17, 8,  7,  8,
                       4,  9, 3,  11, 3,  13, 4,  15, 6,  16, 10, 16}},
    [CQ_ICON_HELP] = {{7, 8, 8, 6, 10, 5, 12, 6, 13, 8, 12, 10, 10, 11, 10,
                       12}},
    [CQ_ICON_MENU] = {{3, 5, 17, 5, -1, 0, 3, 10, 17, 10, -1, 0, 3, 15, 17,
                       15}},
    [CQ_ICON_BACK] = {{12, 5, 7, 10, 12, 15}},
    [CQ_ICON_NEXT] = {{8, 5, 13, 10, 8, 15}},
    [CQ_ICON_UP] = {{5, 12, 10, 7, 15, 12}},
    [CQ_ICON_DOWN] = {{5, 8, 10, 13, 15, 8}},
    [CQ_ICON_PLUS] = {{4, 10, 16, 10, -1, 0, 10, 4, 10, 16}},
    [CQ_ICON_MINUS] = {{4, 10, 16, 10}},
    [CQ_ICON_CLOSE] = {{5, 5, 15, 15, -1, 0, 5, 15, 15, 5}},
    [CQ_ICON_CHECK] = {{3, 10, 8, 15, 17, 5}},
    [CQ_ICON_FIT] = {{3, 8,  3,  3,  8,  3,  -1, 0,  12, 3, 17, 3, 17, 8, -1,
                      0, 17, 12, 17, 17, 12, 17, -1, 0,  8, 17, 3, 17, 3, 12}},
    [CQ_ICON_ZOOM] = {{13, 13, 18, 18, -1, 0, 6, 8, 10, 8, -1, 0, 8, 6, 8, 10}},
    [CQ_ICON_PAN] = {{6,  12, 6,  4,  7,  3,  8,  4, 8,  9,  -1, 0,
                      9,  8,  9,  2,  10, 1,  11, 2, 11, 8,  -1, 0,
                      12, 8,  12, 4,  13, 3,  14, 4, 14, 9,  -1, 0,
                      15, 9,  15, 6,  16, 5,  17, 6, 17, 13, 14, 18,
                      8,  18, 3,  12, 2,  10, 3,  9, 6,  12}},
    [CQ_ICON_CROP] = {{5, 2, 5, 15, 18, 15, -1, 0, 2, 5, 15, 5, 15, 18}},
    [CQ_ICON_PICK] = {{11, 6,  4,  13, 3, 17, 7, 16, 14, 9,  -1, 0,  9,
                       4,  16, 11, -1, 0, 12, 6, 16, 2,  18, 4,  14, 8}},
    [CQ_ICON_PAINT] = {{6, 12, 8, 9,  16, 2,  18, 3,  12, 11,
                        9, 14, 6, 12, -1, 0,  6,  12, 4,  13,
                        3, 16, 2, 17, 6,  17, 8,  16, 9,  14}},
    [CQ_ICON_FILL] = {{9,  4,  2,  11, 8,  17, 15, 10, 9,  4,  -1,
                       0,  10, 8,  4,  2,  -1, 0,  3,  10, 15, 10,
                       -1, 0,  17, 13, 16, 16, 18, 16, 17, 13}},
    [CQ_ICON_CLEAR] = {{2,  16, 12, 6, 14, 8, 4,  18, 2,  16, -1, 0, 10, 8,
                        12, 10, -1, 0, 16, 1, 16, 5,  -1, 0,  14, 3, 18, 3,
                        -1, 0,  5,  3, 5,  7, -1, 0,  3,  5,  7,  5}},
    [CQ_ICON_HIDE] = {{2,  3,  18, 17, -1, 0,  7,  5,  10, 4,  14, 5,  17,
                       8,  19, 10, 16, 13, -1, 0,  13, 15, 10, 16, 6,  15,
                       3,  12, 1,  10, 4,  7,  -1, 0,  7,  9,  7,  11, 9,
                       13, 11, 13, -1, 0,  10, 7,  12, 7,  13, 9}},
    [CQ_ICON_ERASE] = {{2,  12, 12, 2, 18, 8,  9,  17, 7, 17, 2,  12,
                        -1, 0,  6,  8, 12, 14, -1, 0,  9, 17, 18, 17}},
    [CQ_ICON_IMAGE] = {{3, 3, 17, 3, 17, 17, 3,  17, 3,  3,  -1,
                        0, 3, 15, 8, 10, 11, 13, 14, 10, 17, 13}},
    [CQ_ICON_SPLIT] = {{8,  4, 3,  4,  3,  16, 8,  16, -1, 0, 12, 4,
                        17, 4, 17, 16, 12, 16, -1, 0,  10, 2, 10, 18}},
    [CQ_ICON_VECTOR] = {{3, 3, 14, 6, 16, 12, 12, 16, 6,  14,
                         3, 3, 9,  9, -1, 0,  11, 17, 17, 11}},
    [CQ_ICON_LAYERS] = {{10, 2,  2,  6,  10, 10, 18, 6, 10, 2,  -1, 0,  2,
                         10, 10, 14, 18, 10, -1, 0,  2, 14, 10, 18, 18, 14}},
    [CQ_ICON_PATH] = {{3,  14, 4,  10, 6,  7, 10, 6, 14, 7,
                       16, 10, 17, 14, -1, 0, 3,  6, 17, 6}},
    [CQ_ICON_ROTATE] = {{4, 8,  4, 4,  8,  4,  -1, 0,  4,  4, 10, 4, 14,
                         5, 16, 8, 16, 11, 14, 15, 10, 17, 6, 16, 4, 13}},
    [CQ_ICON_RESET] = {{3, 3,  3, 8,  8, 8,  -1, 0,  3,  8,  5,  5, 8,  3, 12,
                        3, 15, 5, 17, 8, 17, 12, 15, 15, 12, 17, 8, 17, 5, 15}},
    [CQ_ICON_SETTINGS] = {{3, 5,  6,  5,  -1, 0, 10, 5,  17, 5,  -1, 0,
                           3, 10, 11, 10, -1, 0, 15, 10, 17, 10, -1, 0,
                           3, 15, 6,  15, -1, 0, 10, 15, 17, 15}},
    [CQ_ICON_FILE] = {{5, 2,  12, 2,  16, 6,  16, 18, 5,  18, 5,
                       2, -1, 0,  12, 2,  12, 6,  16, 6,  -1, 0,
                       8, 10, 13, 10, -1, 0,  8,  13, 11, 13}},
    [CQ_ICON_LOCK] = {{4, 9, 16, 9, 16, 17, 4,  17, 4,  9, -1, 0, 6,  9,
                       6, 6, 7,  4, 9,  3,  11, 3,  13, 4, 14, 6, 14, 9}},
    [CQ_ICON_UNLOCK] = {{4, 9, 16, 9, 16, 17, 4, 17, 4, 9,  -1, 0,  6,
                         9, 6, 6,  7, 4,  9,  3, 11, 3, 13, 4,  14, 6}},
    [CQ_ICON_PALETTE] = {{5,  16, 3,  13, 2,  10, 3, 6,  6,  3,  10,
                          2,  14, 3,  17, 6,  18, 9, 17, 11, 12, 11,
                          11, 13, 12, 16, 10, 18, 7, 17, 5,  16}},
    [CQ_ICON_MAGIC] = {{8, 4, 10, 9,  15, 11, 10, 13, 8, 18, 6, 13, 1, 11, 6,
                        9, 8, 4,  -1, 0,  15, 1,  15, 7, -1, 0, 12, 4, 18, 4}},
    [CQ_ICON_ARROW] = {{3, 10, 17, 10, -1, 0, 11, 4, 17, 10, 11, 16}},
    [CQ_ICON_COPY] = {{7, 7, 17, 7, 17, 17, 7, 17, 7, 7,  -1,
                       0, 4, 13, 3, 13, 3,  3, 13, 3, 13, 4}},
    [CQ_ICON_PASTE] = {{7,  4, 4, 4, 4,  17, 16, 17, 16, 4, 13, 4,
                        -1, 0, 7, 2, 13, 2,  13, 6,  7,  6, 7,  2}},
    [CQ_ICON_BATCH] = {{3, 5,  4, 5,  -1, 0, 8, 5,  17, 5,  -1, 0,
                        3, 10, 4, 10, -1, 0, 8, 10, 17, 10, -1, 0,
                        3, 15, 4, 15, -1, 0, 8, 15, 17, 15}},
    [CQ_ICON_FOLDER] = {{2, 16, 2, 4, 8, 4, 10, 6, 18, 6, 18, 16, 2, 16}},
    [CQ_ICON_CLOCK] = {{10, 5, 10, 10, 14, 12}},
    [CQ_ICON_TRASH] = {{3,  5, 17, 5, -1, 0,  8,  3,  12, 3,
                        -1, 0, 5,  5, 6,  17, 14, 17, 15, 5}},
    [CQ_ICON_EDIT] = {{2, 18, 3, 14, 14, 3, 17, 6, 6, 17, 2, 18, -1, 0, 11, 6,
                       14, 9}},
    [CQ_ICON_MORE] = {{0}},
    [CQ_ICON_GRID] = {{3, 3, 17, 3,  17, 17, 3, 17, 3, 3,  -1,
                       0, 3, 10, 17, 10, -1, 0, 10, 3, 10, 17}},
    [CQ_ICON_INFO] = {{10, 10, 10, 14}},
    [CQ_ICON_NODES] = {{4, 5, 16, 5, 16, 15, 4, 15, 4, 5}},
    [CQ_ICON_SIZE] = {{3, 10, 3,  3,  10, 3,  -1, 0,  3, 3,  9,  9,  -1,
                       0, 10, 17, 17, 17, 17, 10, -1, 0, 17, 17, 11, 11}},
    [CQ_ICON_COLOR] = {{0}},
    [CQ_ICON_RUN] = {{5, 3, 17, 10, 5, 17, 5, 3}},
    [CQ_ICON_STAR] = {{10, 2, 13, 7, 19, 8, 15, 12, 16, 18, 10,
                       15, 4, 18, 5, 12, 1, 8,  7,  7,  10, 2}},
    [CQ_ICON_MOON] = {{9,  2,  8,  4,  8,  7,  9,  10, 11, 12, 14, 13, 16,
                       13, 18, 12, 17, 15, 14, 17, 11, 18, 8,  18, 5,  16,
                       3,  14, 2,  11, 2,  8,  4,  5,  6,  3,  9,  2}},
    [CQ_ICON_SUN] = {{0}},
    [CQ_ICON_GLOBE] = {{2, 10, 18, 10, -1, 0,  10, 2,  8,  5, 7,  10,
                        8, 15, 10, 18, 12, 15, 13, 10, 12, 5, 10, 2}}};

static void ring(CqCanvas *c, double x, double y, double radius, uint32_t color)
{
    CqPoint last = {x + radius, y};
    for (int j = 1; j <= 24; ++j) {
        double angle = 6.283185307179586 * j / 24;
        CqPoint next = {x + radius * cos(angle), y + radius * sin(angle)};
        cq_priv_line(c, last, next, 1.5, color);
        last = next;
    }
}

static void details(CqCanvas *c, CqIcon icon, double x, double y,
                    uint32_t color)
{
    if (icon == CQ_ICON_HELP || icon == CQ_ICON_INFO || icon == CQ_ICON_CLOCK ||
        icon == CQ_ICON_GLOBE)
        ring(c, x + 10, y + 10, 8, color);
    if (icon == CQ_ICON_HELP || icon == CQ_ICON_INFO)
        cq_priv_circle(c,
                       (CqPoint){x + 10, y + (icon == CQ_ICON_HELP ? 15 : 6)},
                       1, color);
    if (icon == CQ_ICON_ZOOM)
        ring(c, x + 8, y + 8, 6, color);
    if (icon == CQ_ICON_IMAGE)
        cq_priv_circle(c, (CqPoint){x + 12, y + 7}, 1.5, color);
    if (icon == CQ_ICON_VECTOR)
        ring(c, x + 10, y + 10, 1.6, color);
    if (icon == CQ_ICON_PATH || icon == CQ_ICON_NODES) {
        for (int k = 0; k < 4; ++k) {
            double u = icon == CQ_ICON_PATH ? 3 : 4;
            double v = icon == CQ_ICON_PATH ? 6 : 5;
            CqPoint p = {x + (k % 2 ? u : 20 - u), y + (k < 2 ? v : 20 - v)};
            cq_priv_circle(c, p, 2, color);
        }
    }
    if (icon == CQ_ICON_SETTINGS) {
        ring(c, x + 8, y + 5, 2, color);
        ring(c, x + 13, y + 10, 2, color);
        ring(c, x + 8, y + 15, 2, color);
    }
    if (icon == CQ_ICON_PALETTE) {
        cq_priv_circle(c, (CqPoint){x + 6, y + 8}, 1.1, color);
        cq_priv_circle(c, (CqPoint){x + 10, y + 6}, 1.1, color);
        cq_priv_circle(c, (CqPoint){x + 14, y + 8}, 1.1, color);
    }
    if (icon == CQ_ICON_MORE) {
        for (int j = 0; j < 3; ++j)
            cq_priv_circle(c, (CqPoint){x + 4 + j * 6, y + 10}, 1.65, color);
    }
    if (icon == CQ_ICON_COLOR) {
        ring(c, x + 7, y + 12, 5, color);
        ring(c, x + 13, y + 12, 5, color);
        ring(c, x + 10, y + 7, 5, color);
    }
    if (icon == CQ_ICON_SUN) {
        ring(c, x + 10, y + 10, 4, color);
        for (int i = 0; i < 8; ++i) {
            double a = 0.7853981633974483 * i;
            CqPoint p = {x + 10 + 7 * cos(a), y + 10 + 7 * sin(a)};
            CqPoint q = {x + 10 + 9 * cos(a), y + 10 + 9 * sin(a)};
            cq_priv_line(c, p, q, 1.5, color);
        }
    }
}

void cq_priv_icon(CqCanvas *c, CqRect r, CqIcon icon, uint32_t color)
{
    assert((size_t)icon < sizeof(symbols) / sizeof(*symbols));
    double x = r.x + r.w / 2 - 9.5;
    double y = r.y + r.h / 2 - 9.5;
    const signed char *points = symbols[icon].points;
    int active = 0;
    CqPoint last = {0};
    double scale = icon == CQ_ICON_CHECK && r.w < 18 ? 0.74 : 1;
    double width = icon == CQ_ICON_PAN ? 1.25 : 1.55;
    for (int i = 0; i < 64 && points[i]; i += 2) {
        if (points[i] < 0) {
            active = 0;
            continue;
        }
        CqPoint next = {x + 10 + (points[i] - 10) * scale,
                        y + 10 + (points[i + 1] - 10) * scale};
        if (active)
            cq_priv_line(c, last, next, width, color);
        last = next;
        active = 1;
    }
    details(c, icon, x, y, color);
}

void cq_priv_logo(CqCanvas *c, CqRect r)
{
    double k = r.w / 35.0;
    double x = r.x + 0.5 * k;
    double y = r.y + 0.5 * k;
    CqCurve mark = {{x + 7 * k, y + 25 * k},
                    {x + 8 * k, y - 3 * k},
                    {x + 25 * k, y + 37 * k},
                    {x + 27 * k, y + 8 * k},
                    0};
    CqPoint left = {mark.a.x, mark.d.y};
    CqPoint right = {mark.d.x, mark.a.y};
    cq_priv_round(c, r, 10 * k, CQ_BRAND_COLOR);
    cq_priv_bezier(c, mark, 2.3 * k, CQ_WHITE);
    cq_priv_line(c, left, mark.a, 1.3 * k, 0xffc7cd);
    cq_priv_line(c, mark.d, right, 1.3 * k, 0xffc7cd);
    cq_priv_circle(c, left, 2 * k, 0xffdd85);
    cq_priv_circle(c, right, 2 * k, 0xffdd85);
    cq_priv_circle(c, mark.a, 2.6 * k, CQ_WHITE);
    cq_priv_circle(c, mark.d, 2.6 * k, CQ_WHITE);
}

CqImage *cq_priv_badge_alloc(int side, int *status)
{
    CqImage *image = cq_image_alloc(side, side, 0, status);
    if (image) {
        CqRect bounds = cq_priv_rect(0, 0, side, side);
        CqCanvas canvas = {.image = image, .clip = bounds};
        cq_priv_logo(&canvas, bounds);
    }
    return image;
}
