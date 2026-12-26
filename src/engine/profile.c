#include "core.h"

#include <assert.h>

typedef struct CqProfilePreset {
    int noise;
    int steps;
    int minimum;
    double threshold;
    double fit;
    double prior[CQ_PHASES];
    double length[CQ_PHASES];
} CqProfilePreset;

/* Index 0 in each family denotes a low quality source. Define parameters shared
   by several profiles only once. */
static const CqProfilePreset presets[] = {
    {0, 50, 4, 1, 2.5, {20, 20, 20}, {5, 0.5, 0.1}},
    {0, 50, 4, 0.5, 1.8, {10, 10, 20}, {5, 0.5, 0.1}},
    {0, 50, 3, 0.1, 1.2, {10, 10, 20}, {5, 0.5, 0.1}},
    {2, 50, 0, 1, 3.6, {6.0, 5.0, 9.0}, {5.0, 0.6, 0.6}},
    {1, 50, 0, 0.5, 2.4, {2.8, 2.0, 6.0}, {3.5, 0.45, 0.40}},
    {0, 50, 0, 0.1, 1.8, {1.8, 1.2, 4.8}, {2.5, 0.35, 0.30}},
    {3, 100, 2, 10, 3.5, {6, 4, 9}, {0.5, 0.5, 0.5}},
    {2, 75, 4, 1, 2.0, {3, 2, 6}, {0.5, 0.5, 0.5}},
    {1, 50, 7, 0.1, 1.2, {2, 1.5, 4.5}, {0.5, 0.5, 0.5}},
    {0, 5, 0, 0.1, 0.2, {10, 10, 10}, {5, 0.5, 0.5}}
};

static void phase_init(CqPhase *phase, int code, int step)
{
    static const int minimum[] = {10, 50, 20};
    static const int maximum[] = {30, 200, 500};
    static const int aa_max[] = {30, 225, 300};
    int aa = code >= 3 && code <= 5;
    int photo = code >= 6 && code <= 8;
    int active = step != 1 || !photo || code == 8;

    phase->enabled = active;
    phase->corners = step == 1 && (!photo || code == 8);
    phase->elastic = step == 2;
    phase->restart = step ? 100 : 10;
    if (code >= 3)
        phase->restart = aa && step ? 25 : 5;
    phase->minimum = minimum[step];
    phase->maximum = aa ? aa_max[step] : maximum[step];
    if (photo || (code == CQ_CLASSIFY && step == 2))
        phase->maximum = 200;
    phase->patience = photo && !step ? 5 : 10;
    phase->search = aa ? 5 : 0;
    phase->prior = presets[code].prior[step];
    phase->length = presets[code].length[step];
    phase->epsilon = photo ? 0.0001 : 0.000001;
    phase->relative = 0.00001;
    phase->absolute = aa && step == 2 ? 0.001 : 0.00001;
}

/* Sliders have twelve fixed positions. These factors equal R^(k/11). Computing
   in x87 ramp order avoids depending on host rounding of pow, log or exp2. */
static const double ratio_20[] = {
    1.0, 1.3130324344878839, 1.7240541740171793,
    2.2637390492987746, 2.9723627949460583, 3.902808756829234,
    5.1245144833201195, 6.728653727602239, 8.834940584779542,
    11.60056354458889, 15.23191619238295, 20.000000000000004
};

static const double ratio_200_over_9[] = {
    1.0, 1.3256693826085366, 1.7573993119856988,
    2.3297304609167484, 3.0884523417678076, 4.094266709127218,
    5.427644020523365, 7.195261497706126, 9.538537867371053,
    12.644947605625935, 16.76301988546742, 22.222222222222236
};

static const double ratio_40[] = {
    1.0, 1.3984334944969823, 1.9556162385310416,
    2.734799250344009, 3.8244348724062998, 5.348217823095262,
    7.4791269396821525, 10.459061622046235, 14.62630209327739,
    20.45391074787042, 28.603433883273823, 40.00000000000001
};

static const double ratio_400_over_9[] = {
    1.0, 1.4118923634905987, 1.9934400460830688,
    2.8145227781410314, 3.973803217327667, 5.610582416559305,
    7.921538468674711, 11.184359671018834, 15.791112010043719,
    22.295350458005405, 31.478635053004453, 44.44444444444447
};

static const double ratio_80[] = {
    1.0, 1.4893891324884, 2.2182799879745487,
    3.303882106905792, 4.920766105048365, 7.328935560376307,
    10.915636976332255, 16.257631086737796, 24.213939060592857,
    36.06397769158338, 53.71329644814836, 79.99999999999997
};

static const double ratio_200[] = {
    1.0, 1.618767755640066, 2.6204090466999763,
    4.241833671385445, 6.866543572027079, 11.115339327094997,
    17.99315289569932, 29.126735729859746, 47.1494206265464,
    76.32396180736396, 123.55076835646464, 199.99999999999994
};

static const double ratio_400[] = {
    1.0, 1.7240541740171793, 2.9723627949460583,
    5.1245144833201195, 8.834940584779542, 15.23191619238295,
    26.260648689757673, 45.274780985975504, 78.05617513658468,
    134.57307455204477, 232.01127089177794, 400.00000000000017
};

static const double ratio_1000[] = {
    1.0, 1.873817422860384, 3.5111917342151315,
    6.579332246575679, 12.328467394420663, 23.1012970008316,
    43.28761281083057, 81.11308307896871, 151.99110829529343,
    284.8035868435804, 533.6699231206311, 1000.0000000000011
};

static const double ratio_2000[] = {
    1.0, 1.9956925494548066, 3.9827887519494256,
    7.948421838317878, 15.862606242654865, 31.656885093401616,
    63.17740971984855, 126.08268587175539, 251.6222768095131,
    502.1607031056001, 1002.1583738168334, 2000.0
};

static void smooth_settings(CqProfile *p, const int *v)
{
    int k = v[CQ_SMOOTH] - 1;
    CqPhase *phase = p->phase;
    assert(k >= 0 && k < 12);
    assert(p->contour_aa == 0 || p->contour_aa == 1);

    if (p->contour_aa) {
        phase[0].prior = 0.05 * ratio_200[k];
        phase[1].prior = 0.01 * ratio_1000[k];
        phase[2].prior = 0.45 * ratio_200_over_9[k];
        phase[0].length = 0.25 * ratio_40[k];
        phase[1].length = 0.05 * ratio_20[k];
        phase[2].length = 0.005 * ratio_200[k];
    } else {
        phase[0].prior = 0.05 * ratio_400[k];
        phase[1].prior = 0.01 * ratio_2000[k];
        phase[2].prior = 0.45 * ratio_400_over_9[k];
        for (int i = 0; i < CQ_PHASES; ++i)
            phase[i].length = 0.5 * ratio_80[k];
    }
    phase[1].enabled = v[CQ_CORNERS] != 0;
    phase[1].corners = phase[1].enabled;
}

static void overrides(CqProfile *p, const int *v)
{
    p->lines = v[CQ_LINES];
    p->grid = v[CQ_GRID];
    p->keep_islands = v[CQ_KEEP_ISLANDS];
    p->cluster = v[CQ_CLUSTER];
    if (v[CQ_NOISE] >= 0)
        p->noise = v[CQ_NOISE];
    if (v[CQ_DETAIL] >= 1) {
        int offset = 12 - v[CQ_DETAIL];
        p->initial = (1 + offset) * 0.0001;
        p->preliminary = (float)p->initial;
        p->final = 0.05 * ratio_400[offset];
    }
    if (v[CQ_MIN_AREA] >= 0)
        p->minimum = v[CQ_MIN_AREA];
    if (v[CQ_REJECTION] >= 0)
        p->rejection = v[CQ_REJECTION];
    if (v[CQ_CONTOUR_AA] >= 0 && v[CQ_CONTOUR_AA] != p->contour_aa) {
        p->contour_aa = v[CQ_CONTOUR_AA];
        int mapped = p->contour_aa ?
                         (p->code <= 2 ? p->code + 3 : p->code - 3) :
                         (p->code >= 3 && p->code <= 5 ? p->code - 3 : p->code);
        for (int i = 0; i < CQ_PHASES; ++i)
            phase_init(&p->phase[i], mapped, i);
    }
    if (v[CQ_SMOOTH] >= 1)
        smooth_settings(p, v);
    if (v[CQ_CORNERS] >= 0) {
        p->phase[1].enabled = v[CQ_CORNERS];
        p->phase[1].corners = v[CQ_CORNERS];
        if (v[CQ_CORNERS])
            p->phase[2].enabled = 1;
    }
    if (v[CQ_CURVES] >= 1) {
        int offset = 12 - v[CQ_CURVES];
        p->fit_start = (offset + 1) * 0.0001;
        p->fit_end = 0.1 * ratio_200[offset];
    }
}

void cq_priv_profile_init(CqProfile *p, int code, const CqOptions *options)
{
    assert(p && code >= 0 && code <= CQ_CLASSIFY);
    assert(options || code == CQ_CLASSIFY);
    const CqProfilePreset *preset = &presets[code];
    int photo = code >= 6 && code <= 8;
    int aa = code >= 3 && code <= 5;

    p->code = code;
    p->noise = preset->noise;
    p->iterations = preset->steps;
    p->minimum = preset->minimum;
    p->renumber = aa ? 5 : 1;
    p->rejection = aa ? 0 : 2;
    p->cluster = 1;
    p->contour_aa = aa;
    p->lines = 0;
    p->grid = 0;
    p->keep_islands = 0;
    p->diagonal = code <= 2;
    p->initial = photo ? 0.001 : 0.0001;
    /* Compare variance in double precision after storing the threshold in
       single precision like the other Ward thresholds. */
    p->preliminary = code == CQ_CLASSIFY ? 0.00001f : (float)p->initial;
    p->final = preset->threshold;
    p->rise = 0.4;
    p->perturbation = 0.01;
    p->fit_start = photo ? 0.0001 : 0.00000001;
    p->fit_end = preset->fit;
    p->fit_steps = photo ? 10 : 20;
    for (int i = 0; i < CQ_PHASES; ++i)
        phase_init(&p->phase[i], code, i);
    if (options && code != CQ_CLASSIFY)
        overrides(p, options->v);
}

void cq_priv_advanced(CqOptions *opts)
{
    if (opts->v[CQ_DETAIL] < 0)
        opts->v[CQ_DETAIL] = 5;
    if (opts->v[CQ_MIN_AREA] < 0)
        opts->v[CQ_MIN_AREA] = 0;
    if (opts->v[CQ_SMOOTH] < 0)
        opts->v[CQ_SMOOTH] = 6;
    if (opts->v[CQ_CURVES] < 0)
        opts->v[CQ_CURVES] = 6;
    if (opts->v[CQ_CORNERS] < 0)
        opts->v[CQ_CORNERS] = 1;
    if (opts->v[CQ_CONTOUR_AA] < 0)
        opts->v[CQ_CONTOUR_AA] = 1;
    if (opts->v[CQ_PALETTE_AA] < 0)
        opts->v[CQ_PALETTE_AA] = 1;
}
