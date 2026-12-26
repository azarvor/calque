#include "classify.h"

#include <assert.h>

enum {
    CQ_SHARP = 2,
    CQ_AA_LOW = 3,
    CQ_AA_MID = 4,
    CQ_AA_HIGH = 5,
    CQ_PHOTO = 7
};

/* Combine repeated leaves of each class. Thresholds use the original
   measurement units, independent of 8-bit intensity. */
static int textured_edges(const CqFeatures *f)
{
    if (f->outer < 0.0124402) {
        if (f->center >= 0.984352)
            return CQ_SHARP;
        return f->inner >= 0.091711 || f->edge_error < 0.00301763 ? CQ_AA_HIGH :
                                                                    CQ_PHOTO;
    }
    if (f->energy >= 0.241446)
        return f->inner >= 0.132534 ? CQ_AA_HIGH : CQ_PHOTO;
    if (f->inner >= 0.183605)
        return f->edge_error >= 0.00268996 && f->variance < 1.19829 ?
                   CQ_AA_MID :
                   CQ_PHOTO;
    if (f->outer >= 0.0225216)
        return f->outer >= 0.103327 ? CQ_AA_MID : CQ_PHOTO;
    if (f->ratio < 0.915114)
        return CQ_PHOTO;
    return f->center < 0.649337 || f->distinct > 80543 ? CQ_AA_HIGH : CQ_PHOTO;
}

static int textured(const CqFeatures *f)
{
    if (f->ratio >= 0.867741)
        return textured_edges(f);
    if (f->distant < 0.0649332) {
        if (f->variance < 0.0323685)
            return CQ_AA_HIGH;
        return f->regions > 9497 ? CQ_AA_MID : CQ_PHOTO;
    }
    if (f->energy >= 0.20806)
        return f->energy >= 0.928628 ? CQ_AA_LOW : CQ_PHOTO;
    if (f->variance >= 0.158062 || f->center >= 0.619184 ||
        f->edge_error >= 0.00190362)
        return CQ_PHOTO;
    return f->laplace < 0.00002355 ? CQ_AA_HIGH : CQ_PHOTO;
}

static int wide(const CqFeatures *f)
{
    if (f->distant >= 0.00291393) {
        if (f->complexity < 2.63168)
            return f->outer >= 0.0540923 ? CQ_AA_MID : CQ_PHOTO;
        if (f->outer >= 0.0380126 || f->energy >= 0.400423 ||
            f->inner >= 0.136656)
            return CQ_AA_MID;
        return f->flat_error >= 0.000193388 ? CQ_AA_HIGH : CQ_PHOTO;
    }
    if (f->outer >= 0.0285461)
        return CQ_AA_MID;
    if (f->center < 0.674069)
        return f->outer >= 0.0238979 ? CQ_AA_MID : CQ_AA_HIGH;
    return f->distant < 0.00132773 && f->known_suffix ? CQ_AA_MID : CQ_AA_HIGH;
}

int cq_priv_decide(const CqFeatures *f)
{
    assert(f && f->pixels > 0);
    assert(f->regions >= 1 && f->regions <= f->pixels);
    if (f->distant >= 0.0134977)
        return textured(f);
    if (f->center >= 0.960049) {
        if (f->distant < 0.000000516)
            return f->outer >= 0.00130897 ? CQ_AA_HIGH : CQ_SHARP;
        return f->energy >= 0.380912 || f->outer >= 0.00114401 ? CQ_AA_MID :
                                                                 CQ_AA_HIGH;
    }
    if (f->outer >= 0.0197072)
        return wide(f);
    if (f->distant >= 0.00219943)
        return f->energy >= 0.406237 || f->outer < 0.0162755 ? CQ_AA_HIGH :
                                                               CQ_PHOTO;
    if (f->inner < 0.0923396) {
        if (f->moment < 0.111529 || f->density >= 0.00792502)
            return CQ_AA_HIGH;
        return f->distinct < 58 ? CQ_AA_LOW : CQ_AA_MID;
    }
    if (f->outer < 0.0111265)
        return CQ_AA_HIGH;
    if (f->flat_error >= 0.000665414)
        return CQ_AA_MID;
    return f->pixels >= 400368 && f->unmixed < 0.0000003515 ? CQ_AA_MID :
                                                              CQ_AA_HIGH;
}

int cq_priv_mixtures_needed(const CqFeatures *f)
{
    CqFeatures low = *f;
    low.unmixed = 0;
    return cq_priv_decide(&low) != cq_priv_decide(f);
}
