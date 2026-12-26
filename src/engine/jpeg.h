#ifndef CQ_JPEG_H
#define CQ_JPEG_H

#include "stream.h"

enum { CQ_JPEG_BLOCK = 64, CQ_JPEG_PLANES = 4, CQ_JPEG_TABLES = 4 };

typedef struct CqBasis {
    double value[8][8];
} CqBasis;

typedef struct CqHuffman {
    int first[17];
    int end[17];
    int index[17];
    unsigned char codes[256];
    int count;
} CqHuffman;

/**
 * One component at its native sampling resolution. Width and height count
 * pixels, columns and rows count padded 8 by 8 blocks. The reader owns the
 * coefficient and sample buffers until the final image has been copied.
 */
typedef struct CqPlane {
    int id;
    int h; ///< Horizontal sampling factor, 1 to 4.
    int v; ///< Vertical sampling factor, 1 to 4.
    int width;
    int height;
    int columns;
    int rows;
    int quant;
    int dc;
    int ac;
    int predictor;
    int progression
        [CQ_JPEG_BLOCK]; ///< -1 until the first scan of a coefficient.
    int16_t *coeffs;
    unsigned char *samples;
} CqPlane;

typedef struct CqJpeg {
    CqBytes file; ///< Borrowed until decoding completes.
    int offset_bytes;
    int width;
    int height;
    int count;
    int h;
    int v;
    int columns;
    int rows;
    int progressive;
    int orientation;
    int adobe;
    int interval;
    int scans;
    int failed;
    uint16_t quant[CQ_JPEG_TABLES][CQ_JPEG_BLOCK];
    CqPlane plane[CQ_JPEG_PLANES];
    CqHuffman tables[2][CQ_JPEG_TABLES];
} CqJpeg;

typedef struct CqJpegScan {
    CqJpeg *image;
    int planes[CQ_JPEG_PLANES];
    int count;
    int first;
    int last;
    int high;
    int low;
    int eob;
    unsigned bits; ///< Unconsumed low bits in word.
    uint32_t word;
} CqJpegScan;

int cq_priv_zigzag(int n);
void cq_priv_basis_init(CqBasis *basis);
int cq_priv_scan_jpeg(CqJpeg *image, CqBytes header);
int cq_priv_marker(CqJpeg *image);
CqImage *cq_priv_jpeg_pixels(CqJpeg *image, int *status);

#endif
