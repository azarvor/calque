#ifndef CQ_UI_H
#define CQ_UI_H

#include "studio.h"

enum {
    CQ_WHITE = 0xffffff,
    CQ_NAVY = 0x103246,
    CQ_GOLD = 0xc57700,
    CQ_CHECKER = 0xcad4d9,
    CQ_BRAND_COLOR = 0xe81123,
    CQ_BRAND_HOVER = 0xcd0f1f,
    CQ_BRAND_PRESSED = 0xb20d1b
};

typedef enum CqIcon {
    CQ_ICON_NONE,
    CQ_ICON_OPEN,
    CQ_ICON_SAVE,
    CQ_ICON_UPLOAD,
    CQ_ICON_UNDO,
    CQ_ICON_REDO,
    CQ_ICON_HELP,
    CQ_ICON_MENU,
    CQ_ICON_BACK,
    CQ_ICON_NEXT,
    CQ_ICON_UP,
    CQ_ICON_DOWN,
    CQ_ICON_PLUS,
    CQ_ICON_MINUS,
    CQ_ICON_CLOSE,
    CQ_ICON_CHECK,
    CQ_ICON_FIT,
    CQ_ICON_ZOOM,
    CQ_ICON_PAN,
    CQ_ICON_CROP,
    CQ_ICON_PICK,
    CQ_ICON_PAINT,
    CQ_ICON_FILL,
    CQ_ICON_CLEAR,
    CQ_ICON_HIDE,
    CQ_ICON_ERASE,
    CQ_ICON_IMAGE,
    CQ_ICON_SPLIT,
    CQ_ICON_VECTOR,
    CQ_ICON_LAYERS,
    CQ_ICON_PATH,
    CQ_ICON_ROTATE,
    CQ_ICON_RESET,
    CQ_ICON_SETTINGS,
    CQ_ICON_FILE,
    CQ_ICON_LOCK,
    CQ_ICON_UNLOCK,
    CQ_ICON_PALETTE,
    CQ_ICON_MAGIC,
    CQ_ICON_ARROW,
    CQ_ICON_COPY,
    CQ_ICON_PASTE,
    CQ_ICON_BATCH,
    CQ_ICON_FOLDER,
    CQ_ICON_CLOCK,
    CQ_ICON_TRASH,
    CQ_ICON_EDIT,
    CQ_ICON_MORE,
    CQ_ICON_GRID,
    CQ_ICON_INFO,
    CQ_ICON_NODES,
    CQ_ICON_SIZE,
    CQ_ICON_COLOR,
    CQ_ICON_RUN,
    CQ_ICON_STAR,
    CQ_ICON_MOON,
    CQ_ICON_SUN,
    CQ_ICON_GLOBE
} CqIcon;

typedef enum CqButtonStyle {
    CQ_BUTTON_PLAIN,
    CQ_BUTTON_NEUTRAL,
    CQ_BUTTON_PRIMARY,
    CQ_BUTTON_FLOATING,
    CQ_BUTTON_SECONDARY,
    CQ_BUTTON_SELECTED,
    CQ_BUTTON_DISABLED,
    CQ_BUTTON_CAUTION,
    CQ_BUTTON_TAB_ACTIVE,
    CQ_BUTTON_CLOSE_BUTTON,
    CQ_BUTTON_LINK
} CqButtonStyle;

typedef struct CqTab {
    const char *label;
    int value;
    CqIcon icon;
} CqTab;

void cq_priv_ui_begin(CqStudio *s, int interactive);
void cq_priv_ui_end(CqStudio *s);
void cq_priv_window(CqCanvas *c, CqRect r, const char *title);
void cq_priv_toolbar(CqCanvas *c, CqRect r);
void cq_priv_recess(CqCanvas *c, CqRect r, int focus);
void cq_priv_check(CqCanvas *c, CqRect box, int hover, int checked);
void cq_priv_icon(CqCanvas *c, CqRect r, CqIcon icon, uint32_t color);
void cq_priv_logo(CqCanvas *c, CqRect r);
void cq_priv_swatch(CqCanvas *c, CqRect r, uint32_t color, int active);
int cq_priv_item(CqStudio *s, CqRect r, CqAction action, int value,
                 const char *hint);
int cq_priv_hit(CqStudio *s, CqRect r, CqAction action, int value,
                const char *hint);
void cq_priv_button(CqStudio *s, CqRect r, CqAction action, int value,
                    CqIcon icon, const char *text, CqButtonStyle style,
                    const char *hint);
void cq_priv_tabs(CqStudio *s, CqRect r, CqAction action, int active,
                  const CqTab *tabs, int count);
void cq_priv_slider(CqStudio *s, CqRect r, CqAction action, int value,
                    int current, int low, int high);
void cq_priv_toggle(CqStudio *s, CqRect r, CqAction action, int value,
                    int current, const char *text);
void cq_priv_entry(CqStudio *s, CqRect r, CqAction action, const char *text);
void cq_priv_panel(CqStudio *s);
void cq_priv_color_modal(CqStudio *s, CqRect box);
void cq_priv_sample_view(CqStudio *s);
void cq_priv_suggest_modal(CqStudio *s, CqRect box);
int cq_priv_palette_height(const CqStudio *s);
void cq_priv_palette_modal(CqStudio *s, CqRect box);
void cq_priv_browser_modal(CqStudio *s, CqRect box);
void cq_priv_batch_modal(CqStudio *s, CqRect box);
void cq_priv_export_modal(CqStudio *s, CqRect box);
void cq_priv_chrome(CqStudio *s);
void cq_priv_welcome(CqStudio *s);
void cq_priv_board(CqCanvas *c, CqRect r);
int cq_priv_appearance(CqStudio *s, int right);
void cq_priv_overlays(CqStudio *s, CqRect area);
void cq_priv_layer_menu(CqStudio *s);
void cq_priv_recent_modal(CqStudio *s, CqRect r);

#endif
