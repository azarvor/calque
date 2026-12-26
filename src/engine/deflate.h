#ifndef CQ_DEFLATE_H
#define CQ_DEFLATE_H

#include "stream.h"

/**
 * Decode from a borrowed range into a disjoint buffer. Return the number
 * of bytes produced or CQ_CORRUPT. Discard partial output on failure.
 * GIF uses least-significant bits first, TIFF uses most-significant first.
 */
int cq_priv_lzw(CqBytes stream, unsigned char *dst, int capacity_bytes,
                int bits, int msb);
/** Same buffer and error contract as cq_priv_lzw(), for zlib data. */
int cq_priv_inflate(CqBytes compressed, unsigned char *dst, int capacity_bytes);
/** Return an owned zlib stream to free(), or NULL with *len_bytes zero. */
unsigned char *cq_priv_deflate_alloc(CqBytes raw, int *len_bytes);
uint32_t cq_priv_adler(CqBytes bytes);
uint32_t cq_priv_crc(uint32_t initial, CqBytes bytes);

#endif
