#ifndef CQ_THEME_H
#define CQ_THEME_H

#include <stdint.h>

typedef struct CqTheme {
    int light;
    uint32_t face;
    uint32_t field;
    uint32_t surface;
    uint32_t ink;
    uint32_t text;
    uint32_t muted;
    uint32_t faint;
    uint32_t border;
    uint32_t stroke;
    uint32_t raised;
    uint32_t accent;
    uint32_t on_accent;
    uint32_t hover;
    uint32_t link;
    uint32_t select;
    uint32_t highlight;
    uint32_t warning;
    uint32_t warm;
    uint32_t board;
    uint32_t dots;
} CqTheme;

const CqTheme *cq_priv_theme(int light);

#endif
