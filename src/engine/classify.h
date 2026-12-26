#ifndef CQ_CLASSIFY_H
#define CQ_CLASSIFY_H

#include "segment.h"

/* The three residuals measure mass outside peaks, then outside their
   neighborhoods or the segments joining two peaks in color space. */
typedef struct CqFeatures {
    double energy;
    double laplace;
    double outer;
    double inner;
    double center;
    double ratio;
    double total_error;
    double edge_error;
    double flat_error;
    int pixels;
    int regions;
    double density;
    double complexity;
    int distinct;
    double variance;
    double moment;
    double residual;
    double distant;
    double unmixed;
    int known_suffix;
} CqFeatures;

typedef struct CqPeaks {
    int count;
    uint32_t values[CQ_TOP_COLORS];
} CqPeaks;

typedef struct CqGradient {
    float energy;
    double norm;
} CqGradient;

CqGradient cq_priv_gradient(const CqImage *image, int i);
double cq_priv_edge_energy(const CqImage *image, int i);
double cq_priv_edge_weight(double energy);
int cq_priv_distinct(const CqImage *image, int *alpha_kind);
int cq_priv_histogram_stats(CqFeatures *f, CqPeaks *result,
                            const CqImage *image, unsigned char *levels);
int cq_priv_laplace(const CqImage *image, const int *labels, double *sums,
                    double *rms);
int cq_priv_decide(const CqFeatures *f);
int cq_priv_mixtures_needed(const CqFeatures *f);

#endif
