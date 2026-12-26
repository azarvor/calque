#ifndef CQ_STUDIO_H
#define CQ_STUDIO_H

#include "app.h"
#include "canvas.h"
#include "work.h"

enum {
    CQ_MIN_WIDTH = 800,
    CQ_MIN_HEIGHT = 530,
    CQ_TOP_BAR = 64,
    CQ_FOOT_BAR = 32,
    CQ_TOOL_BAR = 62,
    CQ_PANE_TOP = 100,
    CQ_PANE_BOTTOM = 74,
    CQ_MAX_HITS = 384,
    CQ_MAX_SAVE = 32,
    CQ_MAX_RECENT = 8,
    CQ_LANGUAGES_PER_PAGE = 4,
    CQ_MAX_ENTRIES = 4096,
    CQ_LIST_BYTES = 524288,
    CQ_MAX_BATCH = 256,
    CQ_MAX_PAINT = 256,
    CQ_STUDIO_FORMATS = 13
};

typedef enum CqView {
    CQ_SOURCE_VIEW,
    CQ_SPLIT_VIEW,
    CQ_VECTOR_VIEW,
    CQ_LABEL_VIEW,
    CQ_PATH_VIEW
} CqView;

typedef enum CqLayer {
    CQ_SHOW_EDGES,
    CQ_SHOW_NODES,
    CQ_SHOW_HANDLES,
    CQ_SHOW_GRID,
    CQ_LAYER_COUNT
} CqLayer;

typedef enum CqTool {
    CQ_PAN_TOOL,
    CQ_LENS_TOOL,
    CQ_CROP_TOOL,
    CQ_PICK_TOOL,
    CQ_BRUSH_TOOL,
    CQ_FILL_TOOL,
    CQ_ERASER_TOOL,
    CQ_CLEAR_TOOL,
    CQ_HEAL_TOOL,
    CQ_MASK_TOOL,
    CQ_TOOL_COUNT
} CqTool;

typedef enum CqModal {
    CQ_NO_MODAL,
    CQ_EXPORT_MODAL,
    CQ_COLOR_MODAL,
    CQ_FILE_MODAL,
    CQ_MENU_MODAL,
    CQ_HELP_MODAL,
    CQ_IMAGE_MODAL,
    CQ_CONFIRM_MODAL,
    CQ_BATCH_MODAL,
    CQ_ERROR_MODAL,
    CQ_PALETTE_MODAL,
    CQ_SETTINGS_MODAL,
    CQ_SUGGEST_MODAL,
    CQ_LARGE_MODAL,
    CQ_SAMPLE_MODAL,
    CQ_LAYERS_MODAL,
    CQ_HISTORY_MODAL,
    CQ_ADVICE_MODAL,
    CQ_LANGUAGE_MODAL
} CqModal;

typedef enum CqAdvice {
    CQ_LOGO_PALETTE,
    CQ_HIGH_QUALITY,
    CQ_MEDIUM_QUALITY,
    CQ_LOW_QUALITY,
    CQ_LIMIT_COLORS,
    CQ_FREE_COLORS,
    CQ_FIX_REGIONS,
    CQ_REVIEW_SOURCE,
    CQ_CLEAR_BACKGROUND
} CqAdvice;

typedef enum CqIntent {
    CQ_LOAD_IMAGE,
    CQ_SAVE_DRAWING,
    CQ_SAVE_SOURCE,
    CQ_SAVE_LABELS,
    CQ_SAVE_PALETTE,
    CQ_LOAD_PALETTE,
    CQ_SAVE_SETTINGS,
    CQ_LOAD_SETTINGS,
    CQ_BATCH_INPUT,
    CQ_BATCH_FOLDER,
    CQ_IMPORT_LABELS,
    CQ_SAVE_FAVORITES,
    CQ_LOAD_FAVORITES,
    CQ_LOAD_LANGUAGE
} CqIntent;

typedef enum CqAction {
    CQ_ACTION_NONE,
    CQ_ACTION_APPEARANCE,
    CQ_ACTION_LANGUAGE_MENU,
    CQ_ACTION_RESET_LANGUAGE,
    CQ_ACTION_CHOOSE_LANGUAGE,
    CQ_ACTION_LANGUAGE_PAGE,
    CQ_ACTION_OPEN,
    CQ_ACTION_EXPORT,
    CQ_ACTION_MENU,
    CQ_ACTION_HELP,
    CQ_ACTION_DEMO,
    CQ_ACTION_RECENT,
    CQ_ACTION_UNDO,
    CQ_ACTION_REDO,
    CQ_ACTION_RESET,
    CQ_ACTION_RUN,
    CQ_ACTION_CANCEL,
    CQ_ACTION_PROCEED,
    CQ_ACTION_CLOSE,
    CQ_ACTION_FIT,
    CQ_ACTION_ZOOM,
    CQ_ACTION_VIEW,
    CQ_ACTION_TOOL,
    CQ_ACTION_GRAB,
    CQ_ACTION_SPLIT,
    CQ_ACTION_IMAGE_SIZE,
    CQ_ACTION_WIDTH,
    CQ_ACTION_HEIGHT,
    CQ_ACTION_RESTORE,
    CQ_ACTION_ROTATE,
    CQ_ACTION_APPLY_CROP,
    CQ_ACTION_APPLY_SIZE,
    CQ_ACTION_MODE,
    CQ_ACTION_SETTING,
    CQ_ACTION_CHOICE,
    CQ_ACTION_RANGE,
    CQ_ACTION_SCROLL,
    CQ_ACTION_GROUP,
    CQ_ACTION_PALETTE,
    CQ_ACTION_COLOR,
    CQ_ACTION_FOREGROUND,
    CQ_ACTION_BACKGROUND,
    CQ_ACTION_NEW_COLOR,
    CQ_ACTION_CLEAR_COLOR,
    CQ_ACTION_REPLACE_COLOR,
    CQ_ACTION_DROP_COLOR,
    CQ_ACTION_RGB_FIELD,
    CQ_ACTION_HUE,
    CQ_ACTION_SV,
    CQ_ACTION_OPACITY,
    CQ_ACTION_PAGE,
    CQ_ACTION_FORMAT,
    CQ_ACTION_SCALE,
    CQ_ACTION_DPI,
    CQ_ACTION_FILE_NAME,
    CQ_ACTION_LOCATE,
    CQ_ACTION_ACCEPT,
    CQ_ACTION_OPEN_DIR,
    CQ_ACTION_UP_DIR,
    CQ_ACTION_FILE_ENTRY,
    CQ_ACTION_BROWSE,
    CQ_ACTION_START_BATCH,
    CQ_ACTION_BATCH_LIST,
    CQ_ACTION_REMOVE_FILE,
    CQ_ACTION_CLEAR_LIST,
    CQ_ACTION_PATH_TEXT,
    CQ_ACTION_SELECT_DIR,
    CQ_ACTION_PASTE,
    CQ_ACTION_QUIT,
    CQ_ACTION_LAYER,
    CQ_ACTION_LAYER_MENU,
    CQ_ACTION_LAST_EXPORT,
    CQ_ACTION_SAVE_QUICK,
    CQ_ACTION_LOAD_RECENT,
    CQ_ACTION_CLOSE_DOCUMENT,
    CQ_ACTION_BRUSH_SIZE,
    CQ_ACTION_SELECT_COLOR,
    CQ_ACTION_SET_TRANSPARENT,
    CQ_ACTION_PALETTE_PAGE,
    CQ_ACTION_COPY,
    CQ_ACTION_NAME_SCALE,
    CQ_ACTION_NAME_DPI,
    CQ_ACTION_FREEZE,
    CQ_ACTION_COLOR_COUNT,
    CQ_ACTION_RATIO,
    CQ_ACTION_RESTORE_COLOR,
    CQ_ACTION_ADD_DIRECTORY,
    CQ_ACTION_CLEAR_HISTORY,
    CQ_ACTION_APPLY_INPUT,
    CQ_ACTION_CUSTOM_COUNT,
    CQ_ACTION_SUGGEST,
    CQ_ACTION_USE_PALETTE,
    CQ_ACTION_SHAPE_ORDER,
    CQ_ACTION_PROCESS_SIZE,
    CQ_ACTION_SHRINK_BATCH,
    CQ_ACTION_PICK_SOURCE,
    CQ_ACTION_SAMPLE_AT,
    CQ_ACTION_REVERT_EDITS,
    CQ_ACTION_HISTORY_MENU,
    CQ_ACTION_USE_PRESET,
    CQ_ACTION_NAME_PRESET,
    CQ_ACTION_RENAME_PRESET,
    CQ_ACTION_DELETE_RECENT,
    CQ_ACTION_RENDER_WIDTH,
    CQ_ACTION_RENDER_HEIGHT,
    CQ_ACTION_PIXEL_RATIO,
    CQ_ACTION_VIEW_SCALE,
    CQ_ACTION_DXF_KIND,
    CQ_ACTION_DECIMALS,
    CQ_ACTION_ADVISE,
    CQ_ACTION_MARK_FILE,
    CQ_ACTION_MARK_ALL,
    CQ_ACTION_REMOVE_MARKED,
    CQ_ACTION_ADD_FAVORITE,
    CQ_ACTION_RUN_FAVORITE,
    CQ_ACTION_MULTIPLE_FORMATS,
    CQ_ACTION_REVEAL_ALL
} CqAction;

typedef enum CqInputKey {
    CQ_KEY_NONE = 0,
    CQ_KEY_BACK = 8,
    CQ_KEY_TAB = 9,
    CQ_KEY_ENTER = 13,
    CQ_KEY_ESC = 27,
    CQ_KEY_DELETE = 127,
    CQ_KEY_LEFT = 256,
    CQ_KEY_RIGHT,
    CQ_KEY_UP,
    CQ_KEY_DOWN,
    CQ_KEY_HOME,
    CQ_KEY_END,
    CQ_KEY_F1,
    CQ_KEY_PAGE_UP,
    CQ_KEY_PAGE_DOWN
} CqInputKey;

typedef enum CqDrag {
    CQ_NO_DRAG,
    CQ_DRAG_PAN,
    CQ_DRAG_SPLIT,
    CQ_DRAG_CROP,
    CQ_DRAG_BRUSH,
    CQ_DRAG_RANGE,
    CQ_DRAG_SV,
    CQ_DRAG_HUE,
    CQ_DRAG_OPACITY,
    CQ_DRAG_SCROLL
} CqDrag;

typedef struct CqInterface CqInterface;

typedef struct CqHit {
    CqRect area;
    CqAction action;
    int value;
    int low;
    int high;
    const char *hint;
    int widget;
} CqHit;

/** Mouse capture in canvas pixels. Button zero means no button is held. */
typedef struct CqPointer {
    int x;
    int y;
    int start_x;
    int start_y;
    int last_x;
    int last_y;
    CqDrag drag;
    CqHit held;
    int button;
    int alt;
} CqPointer;

/**
 * Bounds and origin use canvas pixels. Crop, stroke and brush radius
 * use source pixels. Zoom is canvas pixels per source pixel. Split is a
 * fraction of the displayed image width.
 */
typedef struct CqViewport {
    CqRect bounds;
    CqRect crop;
    CqImage *cache;
    CqPoint origin;
    double zoom;
    double split;
    int fit;
    int stale;
    int failed;
    CqView view;
    CqTool tool;
    int radius;
    int selected;
    int anchor_x;
    int anchor_y;
    CqPoint stroke;
} CqViewport;

typedef struct CqEditRun {
    int index;
    int length;
    int before;
    int after;
} CqEditRun;

typedef enum CqEditKind {
    CQ_CHANGE_LABELS,
    CQ_CHANGE_COLOR,
    CQ_CHANGE_VISIBILITY,
    CQ_REVEAL_SHAPES
} CqEditKind;

typedef struct CqMark {
    CqEditKind kind;
    int first;
    int count;
    int masks;
    int slot;
    uint32_t from;
    uint32_t to;
    int previous;
    int current;
} CqMark;

/**
 * Owned undo storage. Marks refer to runs by index. The painting buffer
 * keeps uncommitted changes separate from the current drawing.
 */
typedef struct CqHistory {
    int *buffer;
    int *queue;
    CqEditRun *runs;
    int capacity;
    int allocated;
    CqMark marks[CQ_MAX_SAVE];
    int count;
    int position;
    int saved;
    int dropped;
    int used;
    int painting;
    int paint_id;
    int paint_count;
    uint32_t added[CQ_MAX_PAINT];
    int changed;
} CqHistory;

typedef struct CqEntry {
    int name;
    int directory;
} CqEntry;

/**
 * Directory entries borrow UTF-8 names by byte offset from names.
 * Refreshing the directory invalidates all entry views.
 */
typedef struct CqBrowser {
    char folder[CQ_PATH];
    char suggested[CQ_PATH];
    char names[CQ_LIST_BYTES];
    CqEntry entries[CQ_MAX_ENTRIES];
    int count;
    int name_bytes;
    int scroll;
    int truncated;
    int active;
    CqIntent intent;
    CqModal origin;
} CqBrowser;

typedef struct CqBatchItem {
    char path[CQ_PATH];
    CqImage *preview;
    int preview_status;
    int width;
    int height;
    int marked;
    int result;
} CqBatchItem;

typedef struct CqBatch {
    CqBatchItem items[CQ_MAX_BATCH];
    char destination[CQ_PATH];
    int count;
    int marked;
    int scroll;
    int running;
    int index;
    int completed;
    int errors;
    int shrink;
    CqImage *image;
} CqBatch;

typedef struct CqPicker {
    double hue;
    double saturation;
    double value;
    int opacity;
    int slot;
    uint32_t original;
    CqModal return_to;
} CqPicker;

/** One UTF-8 input field. The cursor always sits on a character boundary. */
typedef struct CqField {
    char text[CQ_PATH];
    int cursor_bytes;
    int selected;
    int changed;
    CqAction id;
} CqField;

typedef enum CqChange { CQ_UNCHANGED, CQ_REDRAW, CQ_SEGMENT_AGAIN } CqChange;

typedef struct CqPreset {
    CqOptions opts;
    int profile;
    int colors;
    char name[96];
} CqPreset;

enum { CQ_LAST_FILES, CQ_LAST_PRESETS, CQ_FAVORITES };

typedef struct CqFavorites {
    CqPreset items[CQ_MAX_RECENT];
    int count;
} CqFavorites;

/**
 * State of a single editor on its event thread. Cancel work before
 * releasing any image it borrows. The candidate replaces the current
 * document only after a successful conversion. UI hit rectangles and
 * their text views are rebuilt during each frame.
 */
typedef struct CqStudio {
    CqLanguage language;
    CqLanguageItem languages[CQ_MAX_LANGUAGES];
    int language_count;
    int language_page;
    char language_path[CQ_PATH];
    unsigned language_revision;
    CqImage *cover;
    CqImage *original;
    CqImage *image;
    CqImage *filtered;
    CqImage *candidate; ///< Pending input, owned until commit or cancellation.
    CqImage *unscaled;
    CqDrawing *drawing;
    CqOptions opts;
    CqOptions applied; ///< Options used to produce the current drawing.
    CqWork *work;
    CqStage stage;
    int progress; ///< Estimated completion percentage.
    int mode;
    int modified;
    int edited;
    int dirty;
    int quit;
    int detail;
    int layers[CQ_LAYER_COUNT];
    int palette_page;
    int pane_scroll;
    int pane_max;
    int target_w;
    int target_h;
    int aspect;
    int rotation;
    int format;
    unsigned formats;
    int last_format;
    unsigned last_formats;
    int native_open;
    int paste;
    int copy;
    int pasted;
    int pasting;
    int restore;
    int open_after;
    int reverting;
    int proposing;
    CqProposals proposals;
    CqCanvas canvas;
    CqInterface *ui;
    CqViewport view;
    CqHistory history;
    CqPointer mouse;
    CqRect pane;
    CqHit hits[CQ_MAX_HITS];
    int hit_count;
    int hover; ///< Hit index, or -1 outside any control.
    int last_hover;
    CqModal modal;
    CqModal previous;
    CqAction confirm;
    int confirm_value;
    CqField field;
    CqBrowser browser;
    CqBatch batch;
    CqPicker picker;
    char name[CQ_PATH];
    char waiting[CQ_PATH];
    char last_export[CQ_PATH];
    char target[CQ_PATH];
    char outputs[CQ_STUDIO_FORMATS * CQ_PATH];
    CqOutputs pending_files;
    CqFileId confirmed[CQ_STUDIO_FORMATS];
    char recent[CQ_MAX_RECENT][CQ_PATH];
    int recent_count;
    CqPreset presets[CQ_MAX_RECENT];
    int preset_count;
    CqFavorites favorites;
    int preset_tab;
    int renaming;
    char notice[256];
    char message[256];
    char hint[256];
} CqStudio;

static inline const char *cq_priv_tr(const CqStudio *s, CqMessage id)
{
    return cq_priv_translate(&s->language, id);
}

int cq_priv_studio_language(CqStudio *s, const char *name);
/** Create one editor. Return NULL and set the optional status on failure. */
CqStudio *cq_priv_studio_alloc(int *status);
CqImage *cq_priv_badge_alloc(int side, int *status);
/** Cancel work, release the editor and clear the caller's handle. */
void cq_priv_studio_free(CqStudio **ptr);
/** Resize frame and preview together, in pixels. Failure preserves both. */
int cq_priv_resize(CqStudio *s, int width, int height);
int cq_priv_open(CqStudio *s, const char *path);
/**
 * Consume the image even on failure. Copy the borrowed path before
 * starting work or requesting a decision about a large input.
 */
int cq_priv_accept_image(CqStudio *s, CqImage *image, const char *path,
                         int prompt);
int cq_priv_process_size(CqStudio *s, int shrink);
int cq_priv_geometry_only(const CqStudio *s);
int cq_priv_vectorize(CqStudio *s);
void cq_priv_propose(CqStudio *s);
int cq_priv_revert(CqStudio *s);
int cq_priv_advance(CqStudio *s);
void cq_priv_cancel(CqStudio *s);
void cq_priv_dirty(CqStudio *s);
CqChange cq_priv_settings_change(const CqOptions *old, const CqOptions *next);
void cq_priv_remember(CqStudio *s);
void cq_priv_sync_mode(CqStudio *s);
void cq_priv_recent_action(CqStudio *s, CqAction action, int value);
int cq_priv_favorites_read(CqFavorites *items, const char *path);
int cq_priv_favorites_write(const CqFavorites *items, const char *path,
                            int replace);
void cq_priv_action(CqStudio *s, CqAction action, int value);
void cq_priv_error(CqStudio *s, int code);
void cq_priv_alert(CqStudio *s, const char *reason);
void cq_priv_notice(CqStudio *s, const char *text);
void cq_priv_confirm(CqStudio *s, CqAction action, int value,
                     const char *message);
CqInterface *cq_priv_ui_alloc(CqTypography *fonts);
void cq_priv_ui_free(CqInterface **ptr);
int cq_priv_ui_click(CqStudio *s, CqHit target);
void cq_priv_frame(CqStudio *s);
void cq_priv_press(CqStudio *s, int x, int y, int button, int alt);
void cq_priv_release(CqStudio *s, int x, int y, int button);
void cq_priv_move(CqStudio *s, int x, int y);
void cq_priv_scroll(CqStudio *s, int x, int y, int steps, int shift);
void cq_priv_key(CqStudio *s, int key, int control, int shift);
/** Insert accepted UTF-8 characters, stopping before a partial character.
 * The borrowed text can overlap the active field. */
void cq_priv_input(CqStudio *s, const char *text);
void cq_priv_field(CqStudio *s, CqAction id, const char *text);
void cq_priv_blur(CqStudio *s);
int cq_priv_apply_field(CqStudio *s);
void cq_priv_edit_key(CqStudio *s, int key, int control);
void cq_priv_scalar(CqStudio *s, CqAction action);
void cq_priv_output_size(CqStudio *s, CqAction action);
void cq_priv_update_option(CqStudio *s, CqKey key, int value);
void cq_priv_export_name(CqStudio *s);
CqFormats cq_priv_formats(const CqStudio *s);
void cq_priv_select_format(CqStudio *s, CqAction action, int value);
int cq_priv_submit(CqStudio *s, int replace);
void cq_priv_dismiss(CqStudio *s);
void cq_priv_batch_prepare(CqStudio *s);
void cq_priv_fit_view(CqStudio *s);
void cq_priv_zoom(CqStudio *s, int x, int y, double zoom);
int cq_priv_position(const CqStudio *s, int x, int y);
void cq_priv_tool(CqStudio *s, CqTool tool);
void cq_priv_view_drag(CqStudio *s, int x, int y);
void cq_priv_view_press(CqStudio *s, int x, int y);
void cq_priv_view_release(CqStudio *s);
int cq_priv_transform(CqStudio *s, CqAction action);
void cq_priv_workspace(CqStudio *s);
void cq_priv_history_uninit(CqHistory *h);
int cq_priv_begin_paint(CqStudio *s, uint32_t color);
void cq_priv_stamp(CqStudio *s, double x, double y, double to_x, double to_y);
void cq_priv_bucket(CqStudio *s, int pixel);
void cq_priv_heal(CqStudio *s, int pixel);
int cq_priv_finish_paint(CqStudio *s, int commit);
int cq_priv_recolor(CqStudio *s, int index, uint32_t color);
int cq_priv_toggle_shape(CqStudio *s, CqPoint at);
int cq_priv_reveal_shapes(CqStudio *s);
int cq_priv_history(CqStudio *s, int delta);
int cq_priv_import_labels(CqStudio *s, const CqImage *image);
/**
 * Copy a NUL-terminated path into CQ_PATH bytes. Overlap is permitted.
 * Leave the destination intact if the string does not fit.
 */
int cq_priv_copy_string(char *dest, const char *src);
const char *cq_priv_basename(const char *path);
void cq_priv_parent(char *path);
int cq_priv_directory(const char *path);
int cq_priv_current_dir(char *path);
int cq_priv_read_dir(CqBrowser *browser, const char *path);
int cq_priv_join(char *path, const char *folder, const char *name);
void cq_priv_file_action(CqStudio *s, CqAction action, int value);
int cq_priv_file(CqStudio *s, CqIntent intent, const char *path, int replace);
int cq_priv_batch_add(CqStudio *s, const char *path);
void cq_priv_batch_clear(CqBatch *b);
void cq_priv_batch_preview(CqStudio *s, int lines);
void cq_priv_batch_action(CqStudio *s, CqAction action, int value);
int cq_priv_batch_next(CqStudio *s);
void cq_priv_color_action(CqStudio *s, CqAction action, int value);
uint32_t cq_priv_picker_color(const CqPicker *picker);
void cq_priv_pick_drag(CqStudio *s, int x, int y);
int cq_priv_drop(CqStudio *s, const char *path, int multiple);
int cq_priv_uris(CqStudio *s, CqBytes input);
int cq_priv_paste_image(CqStudio *s, CqBytes bytes);
/**
 * Encode an owned PNG buffer for the clipboard. Release with free().
 * Both functions require len_bytes and status. On failure they return
 * NULL, clear *len_bytes and store a negative status.
 */
unsigned char *cq_priv_png_alloc(const CqImage *image, int dpi, int *len_bytes,
                                 int *status);
unsigned char *cq_priv_clip_alloc(CqStudio *s, int *len_bytes, int *status);
int cq_priv_startup(CqStudio *s, const char *path);
int cq_priv_platform(CqStudio *s, int hidden);
int cq_priv_capture(CqStudio *s, const char *path);

#endif
