#ifndef CQ_WORK_H
#define CQ_WORK_H

#include "core.h"

typedef enum CqStage {
    CQ_STAGE_FINISHED,
    CQ_STAGE_PREPARING,
    CQ_STAGE_CLASSIFYING,
    CQ_STAGE_SEARCHING,
    CQ_STAGE_FILTERING,
    CQ_STAGE_TILING,
    CQ_STAGE_MERGING,
    CQ_STAGE_REFINING,
    CQ_STAGE_MIXING,
    CQ_STAGE_ASSIGNING,
    CQ_STAGE_OUTLINING,
    CQ_STAGE_FITTING
} CqStage;

typedef struct CqWork CqWork;

typedef struct CqProposals {
    CqSuggestions list;
    uint32_t background;
} CqProposals;

/**
 * Start a synchronous trace. The caller advances it on one thread and
 * ultimately frees it, including after an error or cancellation.
 * @param image Borrowed read-only until completion or cancellation.
 * @param options Copied immediately. NULL selects automatic settings.
 * @param flags Zero or CQ_SELECTABLE.
 * @param status Optional output, CQ_OK or a negative status.
 * @return Sole owner of the operation, or NULL on failure.
 */
CqWork *cq_priv_work_alloc(const CqImage *image, const CqOptions *options,
                           unsigned flags, int *status);

/**
 * Compare palettes without changing image or regions. The current profile
 * resolves automatic settings. Only a successful final step updates result.
 * The caller keeps image and result alive until the operation ends.
 */
CqWork *cq_priv_proposals_alloc(const CqImage *image, const CqOptions *options,
                                const CqAnalysis *current, CqProposals *result,
                                int *status);

/**
 * Borrow d and source to refit existing labels. Do not edit them until
 * completion or cancellation. Only taking the result replaces d's curves.
 */
CqWork *cq_priv_retrace_alloc(CqDrawing *d, const CqImage *source,
                              const CqOptions *opts, int *status);

/** Return a pending stage, CQ_OK on completion, or the first failure.
 * A completed operation can be polled until its result has been taken.
 */
int cq_priv_work_step(CqWork *work);

/** Return an estimate in percent from 0 to 100, or a negative status. */
int cq_priv_work_progress(const CqWork *work);

/**
 * Transfer a finished result once. Return the original drawing for a
 * retrace, a new owner for a new trace, or NULL if no result is available.
 * @param work Borrowed operation. Still release it with cq_priv_work_free().
 * @param filtered Optional output set to a transferred denoised image for
 *     editing, or NULL. Release the image with cq_image_free().
 */
CqDrawing *cq_priv_work_take(CqWork *work, CqImage **filtered);

/** Cancel pending work, release unclaimed results and clear the owner. */
void cq_priv_work_free(CqWork **ptr);

#endif
