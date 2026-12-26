#ifndef CQ_WEB_H
#define CQ_WEB_H

#include "studio.h"

/**
 * Synchronous browser bridge for the page's main thread. The page owns
 * the handle from open until close. All other calls borrow a live handle.
 * String arguments are NUL-terminated UTF-8 views valid for one call.
 * Consume returned views before changing the studio or growing WASM memory.
 */
CqStudio *cq_priv_web_open(int32_t light);
void cq_priv_web_close(CqStudio *s);
const char *cq_priv_web_translate(const CqStudio *s, const char *key);
uint32_t cq_priv_web_revision(const CqStudio *s);
const char *cq_priv_web_language(const CqStudio *s);
int32_t cq_priv_web_state(const CqStudio *s);
const uint32_t *cq_priv_web_frame(CqStudio *s);
int32_t cq_priv_web_paper(const CqStudio *s, int32_t axis);
void cq_priv_web_export(CqStudio *s, int32_t format);
int32_t cq_priv_web_request(CqStudio *s);
void cq_priv_web_load(CqStudio *s, const char *path, int32_t kind);
int32_t cq_priv_web_kept(const CqStudio *s, const char *path);
const char *cq_priv_web_text(const CqStudio *s);
int32_t cq_priv_web_copy(CqStudio *s);

#endif
