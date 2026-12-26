#include "segment.h"

#include <assert.h>

static int corner(const CqImage *image, const int *labels, int i, int dx,
                  int dy)
{
    int w = image->width;
    int x = i % w + dx;
    int y = i / w + dy;
    if (x < 0 || x >= w || y < 0 || y >= image->height)
        return 0;
    int id = labels[i];
    return labels[i + dx] == id && labels[y * w + i % w] == id &&
           labels[y * w + x] != id;
}

static float bend(const CqImage *image, int i, int slope)
{
    int w = image->width;
    int x = i % w;
    int y = i / w;
    if (!x || x + 1 == w || !y || y + 1 == image->height)
        return 0;
    const uint32_t *p = image->pixels + i;
    uint32_t first = p[-1 - w * slope];
    uint32_t last = p[1 + w * slope];
    float sum = 0;
    for (int c = 0; c < 32; c += 8) {
        int a = (int)((first >> c) & 255u);
        int b = (int)((last >> c) & 255u);
        int mid = (int)((*p >> c) & 255u);
        float delta = (float)(a - 2 * mid + b) * (1.0f / 255.0f);
        sum += delta * delta;
    }
    return sum;
}

static int choose(const CqImage *image, const int *labels, int i)
{
    int w = image->width;
    int main_axis = labels[i] == labels[i + w + 1];
    int other = labels[i + 1] == labels[i + w];
    if (!main_axis || !other)
        return main_axis - other;
    float down = 0;
    float up = 0;
    for (int j = 0; j < 4; ++j) {
        int pixel = i + j / 2 * w + j % 2;
        down += bend(image, pixel, 1);
        up += bend(image, pixel, -1);
    }
    return (up > down) - (up < down);
}

static double distance(uint32_t p, uint32_t q)
{
    double sum = 0;
    for (int c = 0; c < 32; c += 8) {
        int a = (int)((p >> c) & 255u);
        int b = (int)((q >> c) & 255u);
        double delta = (float)(a - b) * (1.0f / 255.0f);
        sum += delta * delta;
    }
    return sum;
}

static int nearest(const uint32_t *pixels, int i, int w, int direction)
{
    uint32_t first = pixels[i + 1 + (direction > 0 ? w : 0)];
    uint32_t second = pixels[i + (direction > 0 ? 0 : w)];
    uint32_t top = pixels[i + (direction > 0)];
    uint32_t bottom = pixels[i + w + (direction < 0)];
    /* All three rounding steps precede the final comparison. They break ties on
       some checkerboards of nearly identical colors. */
    float a = (float)distance(first, top);
    float b = (float)distance(first, bottom);
    float upper = (float)(a + distance(second, top));
    return b + distance(second, bottom) <= upper;
}

/* When two diagonals cross, extend the smoother one through an orthogonal
   neighbor without cutting an existing concave corner. */
static int connect(const CqImage *image, int *labels, int i, int direction)
{
    int w = image->width;
    int a = i + (direction < 0);
    int top = i + (direction > 0);
    int bottom = i + w + (direction < 0);
    assert(labels[a] == labels[i + w + (direction > 0)]);
    assert(labels[a] != labels[top] && labels[a] != labels[bottom]);
    int keep_top = corner(image, labels, top, direction, -1);
    int keep_bottom = corner(image, labels, bottom, -direction, 1);
    if (keep_top && keep_bottom)
        return 0;
    int index = keep_top ? bottom : top;
    if (!keep_top && !keep_bottom && nearest(image->pixels, i, w, direction))
        index = bottom;
    labels[index] = labels[a];
    return 1;
}

int cq_priv_diagonals(const CqImage *image, int *labels)
{
    assert(image && image->pixels && labels);
    assert(image->width > 0 && image->height > 0);
    int w = image->width;
    int changed = 0;
    for (int y = 0; y + 1 < image->height; ++y) {
        for (int x = 0; x + 1 < w; ++x) {
            int i = y * w + x;
            int a = labels[i];
            int b = labels[i + w + 1];
            if (a == labels[i + 1] || a == labels[i + w] ||
                b == labels[i + 1] || b == labels[i + w])
                continue;
            int direction = choose(image, labels, i);
            if (direction)
                changed += connect(image, labels, i, direction);
        }
    }
    return changed;
}
