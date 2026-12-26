#include "choice.h"

#include <assert.h>

void cq_priv_rank(CqScores *s)
{
    assert(s && s->distinct > 0);
    double lowest = s->raw[2];
    double highest = s->raw[2];
    for (int k = 2; k <= CQ_TOP_COLORS; ++k) {
        float cost = cq_priv_penalized(s->raw[k], k);
        int rank = 0;
        int pure = 0;
        for (int j = 2; j <= CQ_TOP_COLORS; ++j) {
            float other = cq_priv_penalized(s->raw[j], j);
            rank += other < cost || (other == cost && j < k);
            pure += s->raw[j] < s->raw[k] || (s->raw[j] == s->raw[k] && j < k);
        }
        assert(rank <= CQ_TOP_COLORS - 2 && pure <= CQ_TOP_COLORS - 2);
        s->order[rank] = k;
        s->rank[k] = rank;
        s->pure[pure] = k;
        if (s->raw[k] < lowest)
            lowest = s->raw[k];
        if (s->raw[k] > highest)
            highest = s->raw[k];
    }
    for (int k = 2; k <= CQ_TOP_COLORS; ++k) {
        s->relative[k] = highest > lowest ?
                             (s->raw[k] - lowest) / (highest - lowest) :
                             0;
    }
}

static int small_range(const CqScores *s, double worst)
{
    if (worst < 1.73555)
        return s->minority >= 217.677 || s->weakest >= 35.25 ? 2 : 3;
    if (s->minority >= 995.704 || s->peaks < 3)
        return 2;
    if (s->relative[3] < 0.351533)
        return 3;
    return s->raw[s->pure[3]] < 0.938407 && worst >= 2.52056 ? 4 : CQ_FLEXIBLE;
}

static int low_error(const CqScores *s)
{
    if (s->relative[3] < 0.333629)
        return 3;
    if (s->rank[3] >= 7)
        return 4;
    if (s->raw[s->pure[2]] >= 2.2514)
        return CQ_FLEXIBLE;
    return s->peaks >= 4 && s->relative[3] >= 0.413465 ? 4 : 3;
}

static int wide_range(const CqScores *s)
{
    if (s->peaks < 6)
        return s->relative[5] >= 0.136787 ? 4 : 5;
    if (s->order[1] >= 9)
        return s->relative[8] >= 0.129347 ? 9 : 8;
    if (s->rank[4] < 7)
        return CQ_FLEXIBLE;
    return s->relative[6] >= 0.313304 ? 7 : 6;
}

int cq_priv_recommend(const CqScores *s)
{
    assert(s && s->distinct >= 1);
    assert(s->pure[CQ_TOP_COLORS - 2] >= 2 && s->order[0] >= 2);
    double worst = s->raw[s->pure[CQ_TOP_COLORS - 2]];
    if (worst < 2.69034)
        return small_range(s, worst);
    if (s->relative[4] < 0.288933)
        return low_error(s);
    if (s->raw[s->pure[3]] >= 2.04511) {
        if (s->peaks >= 8)
            return CQ_FLEXIBLE;
        if (worst < 3.56775)
            return s->minority < 3296.27 ? CQ_FLEXIBLE : 2;
        return s->relative[5] >= 0.160751 ? CQ_FLEXIBLE : 5;
    }
    if (s->rank[3] >= 8)
        return wide_range(s);
    if (s->minority < 2004.84)
        return s->peaks < 7 || s->raw[s->pure[0]] >= 1.24186 ? CQ_FLEXIBLE : 8;
    return s->distinct < 986 ? 2 : 3;
}
