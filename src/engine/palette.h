#ifndef CQ_PALETTE_H
#define CQ_PALETTE_H

#include "choice.h"

/**
 * Weighted color bins. Shift is the number of low bits discarded per
 * channel. Size counts bins, including empty ones.
 */
typedef struct CqHistogram {
    const CqImage *image;
    double *bins;
    unsigned char *edges;
    double weights[8];
    int distinct;
    int size;
    int shift;
    int aa;
    int row_offset;
    int peaks;
    int *ids;
} CqHistogram;

typedef enum CqPalettePass {
    CQ_SINGLE_PALETTE,
    CQ_INITIAL_PALETTE,
    CQ_FINAL_PALETTE
} CqPalettePass;

/**
 * State for an incremental palette search. The source remains borrowed
 * while the search owns the preview, histogram and scoring workspace.
 */
typedef struct CqPaletteSearch {
    CqHistogram hist;
    CqImage *preview;
    CqScores scores;
    double interior[CQ_TOP_COLORS + 1];
    int unexplained[CQ_TOP_COLORS + 1];
    unsigned char *map;
    CqTint *oklab;
    unsigned seed;
    int index;
    int suggestion;
    CqPalettePass pass;
} CqPaletteSearch;

/* The caller supplies the result and list. Keep the image read-only until
   cq_priv_search_uninit(). */
int cq_priv_search_init(CqPaletteSearch *search, CqPalette *p,
                        const CqImage *image, const CqOptions *opts, int aa,
                        CqPalettePass pass);
int cq_priv_search_step(CqPaletteSearch *search, CqPalette *p,
                        CqSuggestions *list);
void cq_priv_search_uninit(CqPaletteSearch *search);

#endif
