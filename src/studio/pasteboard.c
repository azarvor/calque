#include "pasteboard.h"

#include <ApplicationServices/ApplicationServices.h>
#include <stddef.h>

#include "stream.h"

static PasteboardRef clipboard(void)
{
    PasteboardRef board = NULL;
    if (PasteboardCreate(kPasteboardClipboard, &board) != 0 || !board)
        return NULL;
    (void)PasteboardSynchronize(board);
    return board;
}

static CFDataRef item_data(PasteboardRef board, PasteboardItemID item)
{
    CFDataRef data = NULL;
    if (PasteboardCopyItemFlavorData(board, item, CFSTR("public.png"), &data) ==
            0 &&
        data)
        return data;
    if (PasteboardCopyItemFlavorData(board, item, CFSTR("public.tiff"),
                                     &data) == 0 &&
        data)
        return data;
    if (PasteboardCopyItemFlavorData(board, item, CFSTR("public.jpeg"),
                                     &data) == 0 &&
        data)
        return data;
    return NULL;
}

int cq_priv_board_open(CqBoardImage *image, int max_bytes)
{
    if (!image)
        return CQ_INVALID;
    *image = (CqBoardImage){0};
    if (max_bytes <= 0 || max_bytes > CQ_BYTES)
        return CQ_INVALID;
    PasteboardRef board = clipboard();
    if (!board)
        return CQ_IO;
    PasteboardItemID item = NULL;
    CFDataRef data = NULL;
    if (!PasteboardGetItemIdentifier(board, 1, &item))
        data = item_data(board, item);
    CFRelease(board);
    if (!data)
        return CQ_FORMAT;
    CFIndex size = CFDataGetLength(data);
    const UInt8 *bytes = CFDataGetBytePtr(data);
    if (size <= 0 || size > max_bytes || !bytes) {
        CFRelease(data);
        return size > max_bytes ? CQ_LIMIT : CQ_FORMAT;
    }
    *image = (CqBoardImage){data, bytes, (int)size};
    return CQ_OK;
}

void cq_priv_board_close(CqBoardImage *image)
{
    if (!image)
        return;
    if (image->owner)
        CFRelease(image->owner);
    *image = (CqBoardImage){0};
}

int cq_priv_board_write(const unsigned char *png, int png_bytes,
                        const unsigned char *svg, int svg_bytes)
{
    if (!png || png_bytes <= 0 || png_bytes > CQ_BYTES || svg_bytes < 0 ||
        svg_bytes > CQ_BYTES || !!svg != !!svg_bytes)
        return CQ_INVALID;
    PasteboardRef board = clipboard();
    if (!board)
        return CQ_IO;
    CFDataRef bitmap = CFDataCreate(NULL, png, png_bytes);
    CFDataRef drawing = svg ? CFDataCreate(NULL, svg, svg_bytes) : NULL;
    int status = bitmap ? CQ_IO : CQ_MEMORY;
    if (bitmap && !PasteboardClear(board)) {
        PasteboardItemID id = &board;
        (void)PasteboardSynchronize(board);
        /* Other applications can still use the required PNG if SVG fails. */
        if (drawing)
            (void)PasteboardPutItemFlavor(board, id, CFSTR("public.svg-image"),
                                          drawing, 0);
        if (!PasteboardPutItemFlavor(board, id, CFSTR("public.png"), bitmap, 0))
            status = CQ_OK;
    }
    if (drawing)
        CFRelease(drawing);
    if (bitmap)
        CFRelease(bitmap);
    CFRelease(board);
    return status;
}
