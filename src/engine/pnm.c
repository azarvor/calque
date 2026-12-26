#include "stream.h"

#include <stdlib.h>
#include <string.h>

#include "color.h"

typedef struct CqPnm {
    CqBytes file;
    int pos;
    int type;
    int width;
    int height;
    int channels;
    int maximum;
} CqPnm;

static int space(unsigned char c)
{
    return c == 32 || (c >= 9 && c <= 13);
}

static void skip(CqPnm *pnm)
{
    int comment = 0;
    for (int i = pnm->pos; i < pnm->file.len_bytes; ++i) {
        unsigned char c = pnm->file.data[i];
        if (c == '#')
            comment = 1;
        if (!comment && !space(c))
            break;
        if (c == '\n' || c == '\r')
            comment = 0;
        ++pnm->pos;
    }
}

static int number(CqPnm *pnm)
{
    skip(pnm);
    int first = pnm->pos;
    int value = 0;
    for (int i = first; i < pnm->file.len_bytes; ++i) {
        int digit = pnm->file.data[i] - '0';
        if (digit < 0 || digit > 9)
            break;
        value = value * 10 + digit;
        if (value > 65535)
            return CQ_LIMIT;
        ++pnm->pos;
    }
    return pnm->pos != first ? value : CQ_CORRUPT;
}

static int header_pam(CqPnm *pnm)
{
    for (int k = 0; k < 64; ++k) {
        char word[64] = {0};
        skip(pnm);
        for (int j = 0; j < 63 && pnm->pos < pnm->file.len_bytes; ++j) {
            unsigned char c = pnm->file.data[pnm->pos];
            if (space(c))
                break;
            word[j] = (char)c;
            ++pnm->pos;
        }
        if (!strcmp(word, "ENDHDR"))
            return CQ_OK;
        if (!strcmp(word, "WIDTH"))
            pnm->width = number(pnm);
        else if (!strcmp(word, "HEIGHT"))
            pnm->height = number(pnm);
        else if (!strcmp(word, "DEPTH"))
            pnm->channels = number(pnm);
        else if (!strcmp(word, "MAXVAL"))
            pnm->maximum = number(pnm);
        else if (!strcmp(word, "TUPLTYPE")) {
            for (int i = pnm->pos; i < pnm->file.len_bytes; ++i) {
                ++pnm->pos;
                if (pnm->file.data[i] == '\n')
                    break;
            }
        } else {
            return CQ_FORMAT;
        }
    }
    return CQ_CORRUPT;
}

static int header(CqPnm *pnm)
{
    const unsigned char *p = pnm->file.data;
    if (pnm->file.len_bytes < 4 || p[0] != 'P' || p[1] < '1' || p[1] > '7')
        return CQ_FORMAT;
    pnm->type = p[1] - '0';
    pnm->pos = 2;
    if (pnm->type == 7) {
        int status = header_pam(pnm);
        if (status < 0)
            return status;
    } else {
        pnm->width = number(pnm);
        pnm->height = number(pnm);
        pnm->channels = pnm->type % 3 == 0 ? 3 : 1;
        pnm->maximum = pnm->type % 3 == 1 ? 1 : number(pnm);
    }
    if (pnm->maximum < 1 || pnm->channels < 1 || pnm->channels > 4)
        return CQ_CORRUPT;
    if (pnm->pos >= pnm->file.len_bytes || !space(p[pnm->pos]))
        return CQ_CORRUPT;
    if (p[pnm->pos++] == '\r' && pnm->pos < pnm->file.len_bytes &&
        p[pnm->pos] == '\n')
        ++pnm->pos;
    int status = cq_priv_dimensions(pnm->width, pnm->height);
    if (status < 0)
        return status;

    /* For text samples each value needs at least one digit. Binary samples
       occupy exactly one or two bytes, except packed one-bit PBM rows. */
    int sample_bytes = pnm->type <= 3 || pnm->maximum <= 255 ? 1 : 2;
    int row_bytes = pnm->type == 4 ? (pnm->width + 7) / 8 :
                                     pnm->width * pnm->channels * sample_bytes;
    if (pnm->height > (pnm->file.len_bytes - pnm->pos) / row_bytes)
        return CQ_CORRUPT;
    return CQ_OK;
}

static int component(CqPnm *pnm)
{
    int value = 0;
    if (pnm->type <= 3) {
        value = number(pnm);
    } else if (pnm->maximum > 255) {
        if (!cq_priv_fits(pnm->file, pnm->pos, 2))
            return CQ_CORRUPT;
        value = (int)cq_priv_be16(pnm->file.data + pnm->pos);
        pnm->pos += 2;
    } else {
        if (pnm->pos >= pnm->file.len_bytes)
            return CQ_CORRUPT;
        value = pnm->file.data[pnm->pos++];
    }
    if (value < 0 || value > pnm->maximum)
        return CQ_CORRUPT;
    if (pnm->type == 1)
        value = 1 - value;
    return (value * 255 + pnm->maximum / 2) / pnm->maximum;
}

static int pixel(CqPnm *pnm, uint32_t *out)
{
    uint32_t c[] = {0, 0, 0, 255};
    for (int i = 0; i < pnm->channels; ++i) {
        int v = component(pnm);
        if (v < 0)
            return v;
        c[i] = (uint32_t)v;
    }
    if (pnm->channels == 2)
        c[3] = c[1];
    if (pnm->channels <= 2) {
        c[1] = c[0];
        c[2] = c[0];
    }
    *out = (c[3] << 24) | (c[0] << 16) | (c[1] << 8) | c[2];
    return CQ_OK;
}

static int bitmap(const CqPnm *pnm, CqImage *image)
{
    int stride_bytes = (pnm->width + 7) / 8;
    for (int y = 0; y < pnm->height; ++y) {
        const unsigned char *row = pnm->file.data + pnm->pos + y * stride_bytes;
        for (int x = 0; x < pnm->width; ++x) {
            uint32_t black = row[x / 8] & (128u >> (x % 8));
            image->pixels[y * pnm->width + x] = black ? 0xff000000 : 0xffffffff;
        }
    }
    return CQ_OK;
}

CqImage *cq_priv_pnm_read(CqBytes bytes, int *status)
{
    CqPnm pnm = {.file = bytes};
    *status = header(&pnm);
    if (*status < 0)
        return NULL;
    CqImage *image = cq_image_alloc(pnm.width, pnm.height, 0, status);
    if (!image)
        return NULL;
    if (pnm.type == 4) {
        *status = bitmap(&pnm, image);
    } else {
        for (int i = 0; i < pnm.width * pnm.height; ++i) {
            *status = pixel(&pnm, &image->pixels[i]);
            if (*status < 0)
                break;
        }
    }
    if (*status < 0)
        cq_image_free(&image);
    return image;
}

void cq_priv_pnm_write(CqWriter *out, const CqImage *image, int alpha)
{
    int width = image->width;
    int height = image->height;
    if (alpha) {
        cq_priv_print(out,
                      "P7\nWIDTH %d\nHEIGHT %d\nDEPTH 4\nMAXVAL 255\n"
                      "TUPLTYPE RGB_ALPHA\nENDHDR\n",
                      width, height);
        cq_priv_write_pixels(out, image->pixels, width * height, CQ_RGBA8);
        return;
    }

    cq_priv_print(out, "P6\n%d %d\n255\n", width, height);
    if (out->status < 0)
        return;
    unsigned char *row = cq_priv_array_alloc(width, 3);
    if (!row) {
        out->status = CQ_MEMORY;
        return;
    }
    for (int y = 0; y < height && !out->status; ++y) {
        int k = 0;
        for (int x = 0; x < width; ++x) {
            uint32_t c = image->pixels[y * width + x];
            c = cq_priv_flatten(c, 0xffffffff);
            row[k++] = (unsigned char)(c >> 16);
            row[k++] = (unsigned char)(c >> 8);
            row[k++] = (unsigned char)c;
        }
        cq_priv_write(out, row, k);
    }
    free(row);
}
