#ifndef CQ_PASTEBOARD_H
#define CQ_PASTEBOARD_H

/** An open item owns one Core Foundation reference. Its byte view is
 * valid until close. On open failure the output is empty. */
typedef struct CqBoardImage {
    const void *owner;
    const unsigned char *data;
    int len_bytes;
} CqBoardImage;

int cq_priv_board_open(CqBoardImage *image, int max_bytes);
void cq_priv_board_close(CqBoardImage *image);
/** Borrow PNG bytes and an optional SVG for the duration of the write. */
int cq_priv_board_write(const unsigned char *png, int png_bytes,
                        const unsigned char *svg, int svg_bytes);

#endif
