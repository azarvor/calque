#ifndef CQ_APP_H
#define CQ_APP_H

#include "language.h"
#include "stream.h"

#ifdef _WIN32
/* Both desktop executables use the Unicode CRT entry point. */
int wmain(int argc, wchar_t *argv[]);
#endif

enum { CQ_APP_MAX_INPUTS = 512, CQ_APP_MAX_OUTPUTS = 13 };

typedef struct CqFormats {
    char ext[CQ_APP_MAX_OUTPUTS][6];
    int count;
} CqFormats;

/* Names borrowed from arguments or the current batch buffer. */
typedef struct CqOutputs {
    const char *path[CQ_APP_MAX_OUTPUTS];
    /* Files listed in the overwrite prompt in original destination order. NULL
       for a command or batch. */
    const struct CqFileId *confirmed;
    int count;
} CqOutputs;

typedef struct CqFileId {
    uint64_t volume;
    uint64_t number;
    int valid;
} CqFileId;

int cq_priv_executable(char *path);
int cq_priv_shrink_factor(const CqImage *src);
CqImage *cq_priv_shrink_alloc(const CqImage *src, int labels, int *code);
CqImage *cq_priv_resize_alloc(const CqImage *src, int w, int h, int *status);
CqImage *cq_priv_crop_alloc(const CqImage *src, int left, int top, int w, int h,
                            int turns, int *status);
CqImage *cq_priv_demo_alloc(int *status);
void cq_priv_demo_options(CqOptions *opts);
int cq_priv_setting_key(const char *name);
/**
 * Parse one to ten decimal digits. Return a value in [0, maximum] or
 * CQ_INVALID for an empty string, extra characters or an out-of-range value.
 */
int cq_priv_number_parse(const char *text, int maximum);

/**
 * Parse a borrowed RRGGBB or RRGGBBAA byte range with an optional leading
 * '#'. No terminator is required. Leave the output unchanged on error.
 */
int cq_priv_color_parse(const char *text, size_t len_bytes, uint32_t *color);
int cq_priv_palette_parse(CqOptions *opts, const char *list);
void cq_priv_settings_store(CqWriter *out, const CqOptions *opts);
int cq_priv_settings_line(FILE *file, char *line);
int cq_priv_settings_scan(FILE *file, CqOptions *opts, int section);
int cq_priv_settings_read(const char *path, CqOptions *opts);
int cq_priv_settings_write(const char *path, const CqOptions *opts);
int cq_priv_palette_read(CqOptions *opts, const char *path);
int cq_priv_palette_write(const char *path, const CqDrawing *d, int replace);
int cq_priv_same_path(const char *a, const char *b);
CqFileId cq_priv_file_id(const char *path);
int cq_priv_batch_path(char *dest, const char *folder, const char *path,
                       const char *ext);
int cq_priv_formats_parse(CqFormats *types, const char *text);
int cq_priv_batch_names(CqOutputs *out, char *storage, const CqFormats *types,
                        const char *folder, const char *input);
int cq_priv_output_check(const CqOutputs *out, const char *input, int replace,
                         int source);
int cq_priv_output_write(const CqOutputs *out, const CqDrawing *d,
                         const CqImage *source, const CqOptions *opts);

#endif
