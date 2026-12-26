#ifndef CQ_CALQUE_H
#define CQ_CALQUE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file calque.h
 * @brief Trace rasters and export vector or raster files.
 *
 * Each allocation returns a sole owner. Release it with the matching free
 * function from this library. Borrowed inputs last for the call. Output
 * pointers must be writable and separate from one another and from the
 * inputs, except where explicitly permitted.
 *
 * Independent objects can be used on different threads. Keep shared inputs
 * read-only for the duration of a call. Serialize mutations, destruction
 * and access to the same output path. Calls are synchronous.
 *
 * Paths are NUL-terminated UTF-8 strings of at most 4096 bytes including
 * the final NUL, subject to system limits. Output files are created
 * exclusively unless CQ_REPLACE is enabled. Replacement uses a temporary
 * file in the same directory, published only after a successful close.
 * No disk synchronization is requested.
 */

/** Pixels are straight (unpremultiplied) 0xAARRGGBB integers. Rows run from
 * top to bottom and pixels from left to right with no padding. */
typedef struct CqImage CqImage;

/** Opaque settings reusable across images. */
typedef struct CqOptions CqOptions;

/** Self-contained result independent of the source image and options. */
typedef struct CqDrawing CqDrawing;

/** Operation results and diagnostic output codes. */
typedef enum CqStatus {
    CQ_OK = 0,          /**< Operation completed. */
    CQ_INVALID = -1,    /**< Invalid argument. */
    CQ_MEMORY = -2,     /**< Insufficient memory. */
    CQ_LIMIT = -3,      /**< Size or complexity limit exceeded. */
    CQ_IO = -4,         /**< Read or write failure. */
    CQ_FORMAT = -5,     /**< Unsupported format or variant. */
    CQ_CORRUPT = -6,    /**< Inconsistent or truncated data. */
    CQ_EXISTS = -7,     /**< Destination already exists. */
    CQ_GEOMETRY = -8,   /**< Invalid contour. */
    CQ_CANCELLED = -9   /**< Operation canceled. */
} CqStatus;

/** Shape organization for vector export. */
typedef enum CqGrouping {
    CQ_STACKED = 0, /**< Stack opaque shapes and cut out transparent ones. */
    CQ_CUTOUT = 1, /**< One shape with its own holes. */
    CQ_BY_COLOR = 2 /**< One group per RGBA color in scan order. */
} CqGrouping;

/** DXF curve representation. */
typedef enum CqDxfMode {
    CQ_DXF_SPLINE = 0, /**< Lines and cubic splines. */
    CQ_DXF_SIMPLE = 1, /**< Lines with curvature threshold 0.002. */
    CQ_DXF_FINE = 2, /**< Lines with curvature threshold 0.0005. */
    CQ_DXF_POLYLINE = 3 /**< One closed polyline per contour. */
} CqDxfMode;

/** Integer settings for cq_options_set(). Use -1 to restore the default. */
typedef enum CqKey {
    CQ_CATEGORY, /**< 0 photo, 1 smooth artwork, 2 sharp artwork, 3 auto. */
    CQ_QUALITY, /**< 0 high, 1 medium, 2 low, 3 auto. */
    CQ_COLORS, /**< 0 auto, 1 to 256 colors, 257 unlimited. */
    CQ_SENSITIVITY, /**< 0 low, 1 normal, 2 high. */
    CQ_PALETTE_AA, /**< Set to 1 to estimate edge colors. */
    CQ_DETAIL, /**< Segmentation complexity from 1 to 12. */
    CQ_MIN_AREA, /**< Minimum region area from 0 to 1000000. */
    CQ_REJECTION, /**< Antialias rejection, 0 strong, 1 mild, 2 none. */
    CQ_CLUSTER, /**< Set to 1 to cluster similar colors. */
    CQ_SMOOTH, /**< Contour smoothing from 1 to 12. */
    CQ_CORNERS, /**< Set to 1 to preserve corners. */
    CQ_CURVES, /**< Curve complexity from 1 to 12. */
    CQ_CONTOUR_AA, /**< Set to 1 to estimate subpixel positions. */
    CQ_NOISE, /**< Noise reduction filter order from 0 to 3. */
    CQ_LINES, /**< Set to 1 for straight lines only. */
    CQ_STROKE, /**< Set to 1 to add matching strokes. Default is 0. */
    CQ_GROUP, /**< CqGrouping value. Defaults to CQ_BY_COLOR. */
    CQ_ALPHA, /**< Vector colors, 0 legacy, 1 precise RGB and alpha. */
    CQ_SCALE, /**< Scale from 1 to 6400 percent. Resets dimensions. */
    CQ_DPI, /**< Resolution from 1 to 9600 dots per inch. */
    CQ_ADVANCED, /**< Set to 1 to enable advanced settings. */
    CQ_DXF_MODE, /**< CqDxfMode value. Defaults to CQ_DXF_FINE. */
    CQ_REPLACE, /**< Set to 1 to allow overwriting files. */
    CQ_EPS_FULL, /**< Set to 1 for full EPS operators, the default. */
    CQ_RASTER_WIDTH, /**< Render width from 1 to 32768 px or 0 for auto. */
    CQ_RASTER_HEIGHT, /**< Render height from 1 to 32768 px or 0 for auto. */
    CQ_GRID, /**< Set to 1 to follow exact segmented pixel edges. */
    CQ_KEEP_ISLANDS, /**< Set to 1 to protect islands and fix crossings. */
    CQ_SUGGESTION, /**< Choose one of eleven trial palettes from 2 to 12, 257
                           for unlimited, or 0 for the recommendation. */
    CQ_DECIMALS /**< Use 1 to 6 decimal places for pixel coordinates in
                           SVG, PDF, EPS and AI paths. Defaults to 2. */
} CqKey;

/** Get a diagnostic in English.
 * @param status A CqStatus code, including 0.
 * @return Static text even for an unknown code. Do not free it.
 */
const char *cq_message(int status);

/** Create a transparent image of at most 20 million pixels.
 * @param width Width from 1 to 32768 pixels.
 * @param height Height from 1 to 32768 pixels.
 * @param flags Reserved. Must be 0.
 * @param status Optional output set to CQ_OK, CQ_INVALID, CQ_LIMIT or
 *     CQ_MEMORY.
 * @return Image to release with cq_image_free(), or NULL on error.
 */
CqImage *cq_image_alloc(int width, int height, unsigned flags, int *status);

/** Read a raster into memory and close the file.
 * @param path Borrowed, nonempty UTF-8 path. Must be non-NULL.
 * @param flags Reserved. Must be 0.
 * @param status Optional output set to CQ_OK or a CqStatus error.
 * @return Image to release with cq_image_free(), or NULL on error.
 */
CqImage *cq_image_read(const char *path, unsigned flags, int *status);

/** Access the pixels directly in row order without padding.
 * @param image Valid caller-owned image.
 * @param width Optional output for the width in pixels.
 * @param height Optional output for the height in pixels.
 * @return Writable width × height array owned by the image until
 *     cq_image_free(). A NULL image returns NULL and leaves outputs untouched.
 */
uint32_t *cq_image_pixels(CqImage *image, int *width, int *height);

/** Write an image in the format indicated by its extension.
 * @param image Borrowed non-NULL image.
 * @param path Borrowed, nonempty UTF-8 path. Must be non-NULL.
 * @param options Borrowed output settings, or NULL for defaults.
 * @param flags Reserved. Must be 0.
 * @return CQ_OK or a negative CqStatus error.
 */
int cq_image_write(const CqImage *image, const char *path,
                   const CqOptions *options, unsigned flags);

/** Destroy an image.
 * @param ptr Address of the owning pointer, which is reset to NULL. Accepts
 *     NULL and a NULL *ptr.
 */
void cq_image_free(CqImage **ptr);

/** Create a configuration in automatic mode.
 * @param flags Reserved. Must be 0.
 * @return Settings to release with cq_options_free(), or NULL on error.
 */
CqOptions *cq_options_alloc(unsigned flags);

/** Change one option. Errors leave the configuration unchanged. A nonzero
 * CQ_SUGGESTION overrides CQ_COLORS and any fixed palette. Setting CQ_COLORS
 * again cancels the trial selection.
 * @param options Non-NULL caller-owned configuration.
 * @param key A CqKey constant passed as an unsigned 32-bit value.
 * @param value Valid value for the key or -1 to restore the default.
 * @return CQ_OK or CQ_INVALID.
 */
int cq_options_set(CqOptions *options, uint32_t key, int value);

/** Set the fixed palette, which overrides CQ_COLORS. A nonempty palette
 * disables CQ_SUGGESTION. An error leaves the previous palette in place.
 * @param options Non-NULL caller-owned configuration.
 * @param colors Borrowed array of count 0xAARRGGBB values. The copy may
 *     overlap the old palette. NULL is valid for a count of zero.
 * @param count From 1 to 256, or 0 to remove the fixed palette.
 * @return CQ_OK or CQ_INVALID.
 */
int cq_options_palette(CqOptions *options, const uint32_t *colors, int count);

/** Automatic background is the default. Smooth artwork with binary transparency
    gets a white background except in advanced mode. */
#define CQ_BACKGROUND_AUTO 0x00ffffffu

/** Flatten transparency onto a background or preserve the alpha channel.
 * @param options Non-NULL caller-owned configuration.
 * @param color Opaque 0xFFRRGGBB background, 0 to preserve alpha, or
 *     CQ_BACKGROUND_AUTO to restore automatic selection.
 * @return CQ_OK or CQ_INVALID.
 */
int cq_options_background(CqOptions *options, uint32_t color);

/** Destroy a configuration.
 * @param ptr Address of the owning pointer, which is reset to NULL. Accepts
 *     NULL and a NULL *ptr.
 */
void cq_options_free(CqOptions **ptr);

/** Keep components and their polygons so shapes can be hidden by position. Pass
    this flag to cq_drawing_alloc() or cq_trace_alloc(). */
#define CQ_SELECTABLE 1u

/** Trace the image without modifying the raster.
 * @param image Non-NULL image borrowed for the duration of the call.
 * @param options Borrowed settings, or NULL for defaults.
 * @param flags 0 or CQ_SELECTABLE to allow masking.
 * @param status Optional output set to CQ_OK or a CqStatus error.
 * @return Drawing to release with cq_drawing_free(), or NULL on error.
 */
CqDrawing *cq_drawing_alloc(const CqImage *image, const CqOptions *options,
                            unsigned flags, int *status);

/** Trace a region map without changing its labels. Each distinct RGBA value
 * represents one color. Segmentation settings are ignored. The automatic
 * profile uses sharp artwork.
 * @param regions Non-NULL image borrowed for the duration of the call.
 * @param options Borrowed curve settings, or NULL for defaults.
 * @param flags 0 or CQ_SELECTABLE to allow masking.
 * @param status Optional output set to CQ_OK or a negative CqStatus error.
 * @return Drawing to release with cq_drawing_free(), or NULL on error.
 */
CqDrawing *cq_trace_alloc(const CqImage *regions, const CqOptions *options,
                          unsigned flags, int *status);

/** Hide or reveal a shape without changing curves or the region map. Subsequent
 * renders and exports use the new visibility. Pixel centers in drawing
 * coordinates are (i + 0.5, j + 0.5). The drawing retains all selection
 * buffers.
 * @param drawing Non-NULL drawing created with CQ_SELECTABLE. Modified in
 *     place.
 * @param x Finite coordinate greater than or equal to 0 and below the width.
 * @param y Finite coordinate greater than or equal to 0 and below the height.
 * @param hidden 1 to hide or 0 to reveal.
 * @param flags Reserved. Must be 0.
 * @return CQ_OK, CQ_INVALID for an invalid argument, or CQ_GEOMETRY when no
 *     polygon contains the position.
 */
int cq_drawing_set_hidden(CqDrawing *drawing, double x, double y, int hidden,
                          unsigned flags);

/** Render curves or extract regions before smoothing.
 * @param drawing Borrowed non-NULL drawing.
 * @param scale From 1 to 6400 percent, or 0 for original-size regions.
 * @param flags Reserved. Must be 0.
 * @param status Optional output set to CQ_OK or a CqStatus error.
 * @return Image to release with cq_image_free(), or NULL on error.
 */
CqImage *cq_drawing_render(const CqDrawing *drawing, int scale, unsigned flags,
                           int *status);

/** Export paths or their rasterization according to the file extension. For
 * raster output, CQ_RASTER_WIDTH and CQ_RASTER_HEIGHT override CQ_SCALE. One
 * fixed dimension preserves the aspect ratio to the nearest pixel. Two fixed
 * dimensions stretch the result. The limit is 20 million pixels.
 * @param drawing Borrowed non-NULL drawing.
 * @param path Borrowed, nonempty UTF-8 path. Must be non-NULL.
 * @param options Borrowed export settings, or NULL for defaults.
 * @param flags Reserved. Must be 0.
 * @return CQ_OK or a negative CqStatus error.
 */
int cq_drawing_write(const CqDrawing *drawing, const char *path,
                     const CqOptions *options, unsigned flags);

/** Destroy a drawing.
 * @param ptr Address of the owning pointer, which is reset to NULL. Accepts
 *     NULL and a NULL *ptr.
 */
void cq_drawing_free(CqDrawing **ptr);

#ifdef __cplusplus
}
#endif

#endif
