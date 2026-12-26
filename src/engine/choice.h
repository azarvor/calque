#ifndef CQ_CHOICE_H
#define CQ_CHOICE_H

#include "classify.h"

/** Error and ranking data for palettes of two through twelve colors. */
typedef struct CqScores {
    double raw[CQ_TOP_COLORS + 1];
    double relative[CQ_TOP_COLORS + 1];
    double minority;
    double weakest;
    int rank[CQ_TOP_COLORS + 1];
    int order[CQ_TOP_COLORS + 1];
    int pure[CQ_TOP_COLORS + 1];
    int peaks;
    int distinct;
} CqScores;

static inline float cq_priv_penalized(double error, int count)
{
    return (float)error + 0.15f * (float)(count - 2);
}

void cq_priv_rank(CqScores *s);
int cq_priv_recommend(const CqScores *s);
float cq_priv_palette_error(const CqImage *image, const CqTint *colors,
                            const unsigned char *map, int i);
float cq_priv_palette_error_ok(const CqImage *image, const CqTint *colors,
                               const unsigned char *map, int i, CqTint pixel_ok,
                               float direct);

#endif
