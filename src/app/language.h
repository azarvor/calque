#ifndef CQ_LANGUAGE_H
#define CQ_LANGUAGE_H

#include <stddef.h>

#include "messages.h"

enum {
    CQ_LANGUAGE_BYTES = 131072,
    CQ_TRANSLATION_BYTES = 512,
    CQ_LANGUAGE_CODE_BYTES = 6,
    CQ_LANGUAGE_NAME_BYTES = 95,
    CQ_MAX_LANGUAGES = 256
};

/** One row of the generated index. Sizes exclude the NUL terminator. */
typedef struct CqLanguageItem {
    char code[CQ_LANGUAGE_CODE_BYTES + 1];
    char name[CQ_LANGUAGE_NAME_BYTES + 1];
} CqLanguageItem;

/**
 * Owned UTF-8 catalog. Each offset is measured in bytes from storage.
 * A zero offset falls back to the built-in English message.
 */
typedef struct CqLanguage {
    char storage[CQ_LANGUAGE_BYTES + 1];
    int offset_bytes[CQ_MSG_COUNT];
    int count;
} CqLanguage;

typedef struct CqLanguageError {
    int line;
    CqMessage reason;
} CqLanguageError;

/**
 * Read one scalar from a UTF-8 view. For an empty view return zero and
 * consume nothing. Invalid sequences consume one byte and return U+FFFD.
 */
int cq_priv_decode_utf8(const char *text, int len_bytes, int *used_bytes);

/**
 * Format display-only UTF-8 text. Inputs must not overlap dst. If the
 * result is too long, end it with an ellipsis at a character boundary.
 * @param capacity_bytes Destination size including the terminator.
 * @return Bytes stored excluding NUL, or a negative status. Errors leave
 *         a nonempty destination buffer holding an empty string.
 */
int cq_priv_caption(char *dst, size_t capacity_bytes, const char *format, ...);

/* Zero initialization selects built-in English. Returned strings are borrowed
   until the next successful load or destruction of this language. */
const char *cq_priv_translate(const CqLanguage *lang, CqMessage id);
const char *cq_priv_status_text(const CqLanguage *lang, int status);
int cq_priv_language_load(CqLanguage *lang, const char *name,
                          CqLanguageError *error);
/**
 * Load a complete or partial catalog. Keep the previous translations on
 * failure and report the first invalid line, numbered from one.
 */
int cq_priv_language_file(CqLanguage *lang, const char *path,
                          CqLanguageError *error);
/* Accept two or three lowercase letters and an optional uppercase region. */
int cq_priv_language_code(const char *code);

/**
 * Return the number of additional bundled languages in menu order.
 * English is built in and remains available if the index cannot be read.
 */
int cq_priv_language_list(CqLanguageItem items[CQ_MAX_LANGUAGES]);

#endif
