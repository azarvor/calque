#include "studio.h"

#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>

#include "color.h"

typedef struct CqWinState {
    HWND window;
    int hidden;
    int high;
    UINT png;
    UINT svg;
    int wheel;
    int tracking;
    int painted;
    int tested;
} CqWinState;

static int to_utf8(char *dst, const wchar_t *src)
{
    int n = WideCharToMultiByte(CP_UTF8, 0, src, -1, dst, CQ_PATH, NULL, NULL);
    return n > 0 ? CQ_OK : CQ_LIMIT;
}

static int to_wide(wchar_t *dst, const char *src)
{
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, src, -1, dst,
                                CQ_PATH);
    return n > 0 ? CQ_OK : CQ_LIMIT;
}

static int selected_files(CqStudio *s, const wchar_t *files, int multi)
{
    char path[CQ_PATH];
    int status = to_utf8(path, files);
    if (status < 0)
        return status;
    size_t offset = wcslen(files) + 1;
    if (!multi || offset >= CQ_PATH || !files[offset])
        return cq_priv_file(s, s->browser.intent, path, 0);
    for (int i = 0; i < CQ_MAX_BATCH && offset < CQ_PATH && files[offset];
         ++i) {
        char base[CQ_PATH];
        char full[CQ_PATH];
        status = to_utf8(base, files + offset);
        if (!status)
            status = cq_priv_join(full, path, base);
        if (!status)
            status = cq_priv_batch_add(s, full);
        if (status < 0)
            return status;
        offset += wcslen(files + offset) + 1;
    }
    s->modal = CQ_BATCH_MODAL;
    return offset < CQ_PATH && !files[offset] ? CQ_OK : CQ_LIMIT;
}

static int filter(const CqStudio *s, wchar_t *out)
{
    static const char images[] =
        "*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.tiff;*.tif;*.tga;"
        "*.ico;*.ppm;*.pgm;*.pam;*.pbm;*.pnm";
    CqIntent intent = s->browser.intent;
    CqMessage title = CQ_MSG_FILTER_ALL;
    const char *pattern = NULL;
    if (intent == CQ_LOAD_IMAGE || intent == CQ_BATCH_INPUT ||
        intent == CQ_IMPORT_LABELS) {
        title = CQ_MSG_FILTER_IMAGES;
        pattern = images;
    } else if (intent == CQ_LOAD_SETTINGS || intent == CQ_SAVE_SETTINGS) {
        title = CQ_MSG_FILTER_SETTINGS;
        pattern = "*.cq;*.ini";
    } else if (intent == CQ_LOAD_FAVORITES || intent == CQ_SAVE_FAVORITES) {
        title = CQ_MSG_FILTER_FAVORITES;
        pattern = "*.cqs";
    } else if (intent == CQ_LOAD_PALETTE || intent == CQ_SAVE_PALETTE) {
        title = CQ_MSG_PALETTE_LABEL;
        pattern = "*.pal;*.txt";
    } else if (intent == CQ_LOAD_LANGUAGE) {
        title = CQ_MSG_LANGUAGE_FILES;
        pattern = "*.lang";
    }
    const char *fields[] = {cq_priv_tr(s, title), pattern,
                            cq_priv_tr(s, CQ_MSG_FILTER_ALL), "*.*"};
    int used = 0;
    for (int i = pattern ? 0 : 2; i < 4; ++i) {
        int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, fields[i],
                                    -1, out + used, CQ_PATH - used - 1);
        if (n <= 0 || n >= CQ_PATH - used)
            return CQ_LIMIT;
        used += n;
    }
    out[used] = L'\0';
    return CQ_OK;
}

static int choose_file(CqWinState *state, CqStudio *s)
{
    wchar_t file[CQ_PATH] = {0};
    wchar_t dir[CQ_PATH];
    CqBrowser *b = &s->browser;
    int output = b->suggested[0] != '\0';
    int multi = b->intent == CQ_BATCH_INPUT;
    int group = b->intent == CQ_SAVE_DRAWING && cq_priv_formats(s).count > 1;
    wchar_t options[CQ_PATH];
    if (to_wide(file, b->suggested) < 0 || to_wide(dir, b->folder) < 0 ||
        filter(s, options) < 0)
        return CQ_LIMIT;
    OPENFILENAMEW dialog = {0};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = state->window;
    dialog.lpstrFilter = options;
    dialog.lpstrFile = file;
    dialog.nMaxFile = CQ_PATH;
    dialog.lpstrInitialDir = dir;
    dialog.Flags = OFN_EXPLORER | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR |
                   OFN_HIDEREADONLY | OFN_DONTADDTORECENT;
    BOOL ok;
    if (output) {
        wchar_t suffix[16];
        const wchar_t *ext = wcsrchr(file, L'.');
        if (ext && wcslen(ext + 1) < 16) {
            (void)wcscpy(suffix, ext + 1);
            dialog.lpstrDefExt = suffix;
        }
        if (!group)
            dialog.Flags |= OFN_OVERWRITEPROMPT;
        ok = GetSaveFileNameW(&dialog);
    } else {
        dialog.Flags |= OFN_FILEMUSTEXIST;
        if (multi)
            dialog.Flags |= OFN_ALLOWMULTISELECT;
        ok = GetOpenFileNameW(&dialog);
    }
    if (!ok) {
        DWORD code = CommDlgExtendedError();
        if (code == FNERR_BUFFERTOOSMALL)
            return CQ_LIMIT;
        return code ? CQ_IO : CQ_CANCELLED;
    }
    char path[CQ_PATH];
    int status = to_utf8(path, file);
    if (status < 0)
        return status;
    if (cq_priv_copy_string(b->folder, path) == CQ_OK &&
        !cq_priv_directory(path))
        cq_priv_parent(b->folder);
    if (group) {
        status = cq_priv_copy_string(s->target, path);
        return status < 0 ? status : cq_priv_submit(s, 0);
    }
    if (output)
        return cq_priv_file(s, b->intent, path, 1);
    if (b->intent == CQ_LOAD_IMAGE)
        return cq_priv_drop(s, path, 0);
    return selected_files(s, file, multi);
}

static void drop_files(CqStudio *s, HDROP drop)
{
    UINT n = DragQueryFileW(drop, 0xffffffffu, NULL, 0);
    int status = n > CQ_MAX_BATCH ? CQ_LIMIT : CQ_OK;
    for (UINT i = 0; !status && i < n; ++i) {
        wchar_t file[CQ_PATH];
        char path[CQ_PATH];
        UINT length = DragQueryFileW(drop, i, NULL, 0);
        if (!length || length >= CQ_PATH ||
            DragQueryFileW(drop, i, file, CQ_PATH) != length) {
            status = CQ_LIMIT;
            break;
        }
        status = to_utf8(path, file);
        if (!status)
            status = cq_priv_drop(s, path, n > 1);
    }
    DragFinish(drop);
    cq_priv_error(s, status);
}

static void put32(unsigned char *dst, uint32_t value)
{
    for (int i = 0; i < 4; ++i)
        dst[i] = (unsigned char)(value >> (i * 8));
}

static int paste_dib(CqStudio *s, CqBytes input)
{
    if (!cq_priv_fits(input, 0, 40) || input.len_bytes > CQ_BYTES - 14)
        return CQ_LIMIT;
    uint32_t size = cq_priv_le32(input.data);
    uint32_t bits = cq_priv_le16(input.data + 14);
    uint32_t compression = cq_priv_le32(input.data + 16);
    uint32_t colors = cq_priv_le32(input.data + 32);
    if (size < 40 || size > (unsigned)input.len_bytes || colors > 65536)
        return CQ_FORMAT;
    if (!colors && bits <= 8)
        colors = 1u << bits;
    uint32_t offset = 14 + size + 4 * colors;
    if (size == 40 && (compression == 3 || compression == 6))
        offset += compression == 6 ? 16u : 12u;
    int n = input.len_bytes + 14;
    if (offset >= (unsigned)n)
        return CQ_CORRUPT;
    unsigned char *data = cq_priv_array_alloc(n, 1);
    if (!data)
        return CQ_MEMORY;
    data[0] = 'B';
    data[1] = 'M';
    put32(data + 2, (uint32_t)n);
    put32(data + 10, offset);
    (void)memcpy(data + 14, input.data, (size_t)input.len_bytes);
    int code = cq_priv_paste_image(s, (CqBytes){data, n});
    free(data);
    return code;
}

static int paste_text(CqStudio *s, const wchar_t *text, size_t size)
{
    size_t n = size / sizeof(*text);
    if (!n || !wmemchr(text, L'\0', n))
        return CQ_CORRUPT;
    char path[CQ_PATH];
    int status = to_utf8(path, text);
    if (status < 0)
        return status;
    if (s->paste == 2) {
        cq_priv_input(s, path);
        return CQ_OK;
    }
    return cq_priv_drop(s, path, 0);
}

static int paste(CqWinState *state, CqStudio *s)
{
    UINT type = CF_UNICODETEXT;
    if (s->paste == 1) {
        if (state->png && IsClipboardFormatAvailable(state->png))
            type = state->png;
        else if (IsClipboardFormatAvailable(CF_DIB))
            type = CF_DIB;
    }
    if (!OpenClipboard(state->window))
        return CQ_IO;
    HGLOBAL handle = GetClipboardData(type);
    const void *data = handle ? GlobalLock(handle) : NULL;
    int status = CQ_FORMAT;
    if (data) {
        SIZE_T n = GlobalSize(handle);
        if (n > CQ_BYTES)
            status = CQ_LIMIT;
        else if (type == CF_UNICODETEXT)
            status = paste_text(s, data, n);
        else if (type == CF_DIB)
            status = paste_dib(s, (CqBytes){data, (int)n});
        else
            status = cq_priv_paste_image(s, (CqBytes){data, (int)n});
        (void)GlobalUnlock(handle);
    }
    if (!CloseClipboard() && status == CQ_OK)
        status = CQ_IO;
    return status;
}

static HGLOBAL clipboard_block(const void *src, size_t size)
{
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, size);
    if (!memory)
        return NULL;
    void *p = GlobalLock(memory);
    if (!p) {
        (void)GlobalFree(memory);
        return NULL;
    }
    (void)memcpy(p, src, size);
    (void)GlobalUnlock(memory);
    return memory;
}

typedef struct CqBoard {
    HGLOBAL text;
    HGLOBAL png;
    HGLOBAL dib;
    HGLOBAL svg;
    HENHMETAFILE metafile;
} CqBoard;

static HGLOBAL dib_alloc(const CqImage *image)
{
    if (cq_priv_dimensions(image->width, image->height) < 0)
        return NULL;
    int n = image->width * image->height;
    if ((size_t)n > (SIZE_MAX - sizeof(BITMAPINFOHEADER)) / sizeof(uint32_t))
        return NULL;
    size_t size = sizeof(BITMAPINFOHEADER) + (size_t)n * sizeof(uint32_t);
    HGLOBAL block = GlobalAlloc(GMEM_MOVEABLE, size);
    if (!block)
        return NULL;
    BITMAPINFOHEADER *header = GlobalLock(block);
    if (!header) {
        (void)GlobalFree(block);
        return NULL;
    }
    *header = (BITMAPINFOHEADER){.biSize = sizeof(*header),
                                 .biWidth = image->width,
                                 .biHeight = image->height,
                                 .biPlanes = 1,
                                 .biBitCount = 32,
                                 .biCompression = BI_RGB};
    uint32_t *pixels = (uint32_t *)(header + 1);
    int w = image->width;
    for (int y = 0; y < image->height; ++y) {
        int base = (image->height - y - 1) * w;
        for (int x = 0; x < w; ++x) {
            uint32_t c = image->pixels[y * w + x];
            pixels[base + x] = cq_priv_flatten(c, 0xffffffffu) & 0x00ffffffu;
        }
    }
    (void)GlobalUnlock(block);
    return block;
}

static void formats(CqBoard *board, const CqWinState *state, const CqStudio *s)
{
    int status;
    int len_bytes;
    unsigned char *data = cq_priv_vector_alloc(s->drawing, &s->opts, CQ_FMT_EMF,
                                               &len_bytes, &status);
    if (data) {
        board->metafile = SetEnhMetaFileBits((UINT)len_bytes, data);
        free(data);
    }
    if (state->svg) {
        data = cq_priv_vector_alloc(s->drawing, &s->opts, CQ_FMT_SVG,
                                    &len_bytes, &status);
        if (data) {
            board->svg = clipboard_block(data, (size_t)len_bytes + 1);
            free(data);
        }
    }
}

static int board_init(CqBoard *board, const CqWinState *state,
                      const CqStudio *s)
{
    if (s->copy == 2) {
        wchar_t text[CQ_PATH];
        if (to_wide(text, s->field.text) < 0)
            return CQ_LIMIT;
        size_t bytes = (wcslen(text) + 1) * sizeof(*text);
        board->text = clipboard_block(text, bytes);
        return board->text ? CQ_OK : CQ_MEMORY;
    }
    int status;
    CqImage *image = cq_drawing_render(s->drawing, 100, 0, &status);
    if (!image)
        return status;
    if (state->png) {
        int len_bytes;
        unsigned char *bytes = cq_priv_png_alloc(image, s->opts.v[CQ_DPI],
                                                 &len_bytes, &status);
        if (bytes) {
            board->png = clipboard_block(bytes, (size_t)len_bytes);
            free(bytes);
        }
    }
    board->dib = dib_alloc(image);
    cq_image_free(&image);
    if (!board->png && !board->dib)
        return status < 0 ? status : CQ_MEMORY;
    /* EMF and SVG are optional. A raster is sufficient for a valid copy. */
    formats(board, state, s);
    return CQ_OK;
}

static void board_uninit(const CqBoard *board)
{
    if (board->text)
        (void)GlobalFree(board->text);
    if (board->png)
        (void)GlobalFree(board->png);
    if (board->dib)
        (void)GlobalFree(board->dib);
    if (board->svg)
        (void)GlobalFree(board->svg);
    if (board->metafile)
        (void)DeleteEnhMetaFile(board->metafile);
}

/* Windows takes ownership of an accepted format after SetClipboardData. */
static int publish(CqBoard *board, const CqWinState *state)
{
    if (!EmptyClipboard())
        return CQ_IO;
    if (board->text) {
        if (!SetClipboardData(CF_UNICODETEXT, board->text))
            return CQ_IO;
        board->text = NULL;
        return CQ_OK;
    }
    int status = CQ_IO;
    if (board->svg && SetClipboardData(state->svg, board->svg))
        board->svg = NULL;
    if (board->metafile && SetClipboardData(CF_ENHMETAFILE, board->metafile))
        board->metafile = NULL;
    if (board->png && SetClipboardData(state->png, board->png)) {
        board->png = NULL;
        status = CQ_OK;
    }
    if (board->dib && SetClipboardData(CF_DIB, board->dib)) {
        board->dib = NULL;
        status = CQ_OK;
    }
    return status;
}

static int copy(const CqWinState *state, CqStudio *s)
{
    CqBoard board = {0};
    int status = board_init(&board, state, s);
    if (!status) {
        if (OpenClipboard(state->window)) {
            status = publish(&board, state);
            if (!CloseClipboard())
                status = CQ_IO;
        } else {
            status = CQ_IO;
        }
    }
    board_uninit(&board);
    if (!status)
        cq_priv_notice(s, cq_priv_tr(s, CQ_MSG_NOTICE_COPIED));
    return status;
}

static int translate_key(WPARAM key)
{
    switch (key) {
    case VK_BACK:
        return CQ_KEY_BACK;
    case VK_ESCAPE:
        return CQ_KEY_ESC;
    case VK_RETURN:
        return CQ_KEY_ENTER;
    case VK_TAB:
        return CQ_KEY_TAB;
    case VK_DELETE:
        return CQ_KEY_DELETE;
    case VK_LEFT:
        return CQ_KEY_LEFT;
    case VK_RIGHT:
        return CQ_KEY_RIGHT;
    case VK_UP:
        return CQ_KEY_UP;
    case VK_DOWN:
        return CQ_KEY_DOWN;
    case VK_HOME:
        return CQ_KEY_HOME;
    case VK_END:
        return CQ_KEY_END;
    case VK_PRIOR:
        return CQ_KEY_PAGE_UP;
    case VK_NEXT:
        return CQ_KEY_PAGE_DOWN;
    case VK_F1:
        return CQ_KEY_F1;
    case VK_OEM_PLUS:
    case VK_ADD:
        return '+';
    case VK_OEM_MINUS:
    case VK_SUBTRACT:
        return '-';
    case VK_OEM_4:
        return '[';
    case VK_OEM_6:
        return ']';
    default:
        if (key >= VK_NUMPAD0 && key <= VK_NUMPAD9)
            return (int)key - VK_NUMPAD0 + '0';
        if ((key >= '0' && key <= '9') || (key >= 'A' && key <= 'Z'))
            return (int)key;
        return CQ_KEY_NONE;
    }
}

static void character(CqWinState *state, CqStudio *s, WPARAM value)
{
    int code = (int)(value & 65535u);
    int high = state->high;
    state->high = 0;
    if (s->field.id == CQ_ACTION_NONE || code < 32)
        return;
    if (code >= 0xd800 && code < 0xdc00) {
        state->high = code;
        return;
    }
    if (code >= 0xdc00 && code < 0xe000 && high)
        code = 65536 + (high - 0xd800) * 1024 + code - 0xdc00;
    char text[5];
    int length = cq_priv_encode(text, code);
    if (length > 0) {
        text[length] = '\0';
        cq_priv_input(s, text);
    }
}

static int button(UINT message)
{
    if (message == WM_LBUTTONDOWN || message == WM_LBUTTONUP)
        return 1;
    if (message == WM_MBUTTONDOWN || message == WM_MBUTTONUP)
        return 2;
    return 3;
}

static void pointer(CqWinState *state, CqStudio *s, const MSG *msg)
{
    int x = (int)(short)LOWORD(msg->lParam);
    int y = (int)(short)HIWORD(msg->lParam);
    switch (msg->message) {
    case WM_MOUSEMOVE:
        if (!state->tracking) {
            TRACKMOUSEEVENT event = {sizeof(event), TME_LEAVE, state->window,
                                     0};
            state->tracking = TrackMouseEvent(&event) != 0;
        }
        cq_priv_move(s, x, y);
        break;
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_MBUTTONDOWN:
        (void)SetCapture(state->window);
        cq_priv_press(s, x, y, button(msg->message), GetKeyState(VK_MENU) < 0);
        break;
    case WM_LBUTTONUP:
    case WM_RBUTTONUP:
    case WM_MBUTTONUP:
        cq_priv_release(s, x, y, button(msg->message));
        if (!s->mouse.button && GetCapture() == state->window)
            (void)ReleaseCapture();
        break;
    case WM_MOUSEWHEEL: {
        POINT p = {x, y};
        if (!ScreenToClient(state->window, &p))
            break;
        state->wheel += (int)(short)HIWORD(msg->wParam);
        cq_priv_scroll(s, p.x, p.y, state->wheel / WHEEL_DELTA,
                       GetKeyState(VK_SHIFT) < 0);
        state->wheel %= WHEEL_DELTA;
        break;
    }
    default:
        break;
    }
}

static int close_request(const MSG *msg)
{
    switch (msg->message) {
    case WM_SYSKEYDOWN:
        return msg->wParam == VK_F4;
    case WM_NCLBUTTONDOWN:
        return msg->wParam == HTCLOSE;
    case WM_NCLBUTTONDBLCLK:
        return msg->wParam == HTSYSMENU;
    case WM_SYSCOMMAND:
        return (msg->wParam & 0xfff0u) == SC_CLOSE;
    case WM_CLOSE:
        return 1;
    default:
        return 0;
    }
}

static void dispatch(CqWinState *state, CqStudio *s, const MSG *msg)
{
    UINT type = msg->message;
    if (type == WM_QUIT) {
        s->quit = 1;
    } else if (msg->hwnd != state->window) {
        (void)TranslateMessage(msg);
        (void)DispatchMessageW(msg);
    } else if (close_request(msg)) {
        cq_priv_action(s, CQ_ACTION_QUIT, 0);
    } else if (type == WM_PAINT) {
        state->painted = 0;
    } else if (type == WM_KEYDOWN) {
        (void)TranslateMessage(msg);
        cq_priv_key(s, translate_key(msg->wParam), GetKeyState(VK_CONTROL) < 0,
                    GetKeyState(VK_SHIFT) < 0);
    } else if (type == WM_CHAR) {
        character(state, s, msg->wParam);
    } else if (type >= WM_MOUSEFIRST && type <= WM_MOUSEWHEEL) {
        pointer(state, s, msg);
    } else if (type == WM_MOUSELEAVE) {
        state->tracking = 0;
        if (!s->mouse.button)
            cq_priv_move(s, -1, -1);
    } else if (type == WM_DROPFILES) {
        drop_files(s, (HDROP)msg->wParam);
    } else {
        (void)TranslateMessage(msg);
        (void)DispatchMessageW(msg);
        if (type == WM_NCLBUTTONDOWN || type == WM_NCLBUTTONDBLCLK)
            state->painted = 0;
    }
}

static int present(CqWinState *state, CqStudio *s)
{
    if (s->dirty)
        cq_priv_frame(s);
    const CqImage *image = s->canvas.image;
    assert(image && image->width >= CQ_MIN_WIDTH);
    assert(image->height >= CQ_MIN_HEIGHT && image->pixels);
    BITMAPINFO info = {0};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = image->width;
    info.bmiHeader.biHeight = -image->height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    HDC dc = GetDC(state->window);
    if (!dc)
        return CQ_IO;
    int rows = SetDIBitsToDevice(dc, 0, 0, (DWORD)image->width,
                                 (DWORD)image->height, 0, 0, 0,
                                 (UINT)image->height, image->pixels, &info,
                                 DIB_RGB_COLORS);
    if (!ReleaseDC(state->window, dc))
        return CQ_IO;
    if (rows < 0 || !ValidateRect(state->window, NULL))
        return CQ_IO;
    state->painted = 1;
    return CQ_OK;
}

static int resize(HWND window, CqStudio *s)
{
    RECT r;
    if (!GetClientRect(window, &r))
        return CQ_IO;
    if (r.right < CQ_MIN_WIDTH || r.bottom < CQ_MIN_HEIGHT) {
        RECT frame;
        if (!GetWindowRect(window, &frame))
            return CQ_IO;
        int w = frame.right - frame.left - r.right;
        int h = frame.bottom - frame.top - r.bottom;
        if (r.right < CQ_MIN_WIDTH)
            r.right = CQ_MIN_WIDTH;
        if (r.bottom < CQ_MIN_HEIGHT)
            r.bottom = CQ_MIN_HEIGHT;
        if (!SetWindowPos(window, NULL, 0, 0, w + r.right, h + r.bottom,
                          SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE))
            return CQ_IO;
    }
    return cq_priv_resize(s, r.right, r.bottom);
}

static int update(CqWinState *state, CqStudio *s)
{
    if (s->native_open) {
        s->native_open = 0;
        cq_priv_error(s, choose_file(state, s));
        state->painted = 0;
    }
    if (s->paste) {
        cq_priv_error(s, paste(state, s));
        s->paste = 0;
    }
    if (s->copy) {
        cq_priv_error(s, copy(state, s));
        s->copy = 0;
    }
    if (!IsIconic(state->window)) {
        int status = resize(state->window, s);
        if (status < 0)
            return status;
        if (!state->painted || s->dirty) {
            status = present(state, s);
            if (status < 0)
                return status;
        }
    } else if (!state->painted && !ValidateRect(state->window, NULL)) {
        return CQ_IO;
    }
    if (s->work || s->batch.running) {
        int code = cq_priv_advance(s);
        if (state->hidden && code < 0)
            return code;
    }
    return CQ_OK;
}

static int events(CqWinState *state, CqStudio *s)
{
    for (uint64_t turn = 0; turn < UINT64_MAX && !s->quit; ++turn) {
        if (!IsWindow(state->window))
            break;
        int status = update(state, s);
        if (status < 0)
            return status;
        int idle = !s->work && !s->batch.running &&
                   (!s->dirty || IsIconic(state->window));
        if (state->hidden && idle) {
            if (state->tested)
                return s->drawing && s->view.view == CQ_SPLIT_VIEW ? CQ_OK :
                                                                     CQ_IO;
            if (!PostMessageW(state->window, WM_KEYDOWN, '3', 0))
                return CQ_IO;
            state->tested = 1;
        }
        if (idle) {
            DWORD r = MsgWaitForMultipleObjectsEx(
                0, NULL, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
            if (r == WAIT_FAILED)
                return CQ_IO;
        }
        for (int j = 0; j < 64 && !s->quit; ++j) {
            MSG msg;
            if (!PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
                break;
            dispatch(state, s, &msg);
            if (msg.message == WM_PAINT || msg.message == WM_KEYDOWN ||
                msg.message == WM_LBUTTONUP || !IsWindow(state->window))
                break;
        }
    }
    return CQ_OK;
}

static void set_icon(HWND window, HINSTANCE module, int small)
{
    int w = GetSystemMetrics(small ? SM_CXSMICON : SM_CXICON);
    int h = GetSystemMetrics(small ? SM_CYSMICON : SM_CYICON);
    if (w <= 0 || h <= 0)
        return;
    HICON icon = LoadImageW(module, MAKEINTRESOURCEW(1), IMAGE_ICON, w, h,
                            LR_SHARED);
    if (icon)
        (void)SendMessageW(window, WM_SETICON, small ? ICON_SMALL : ICON_BIG,
                           (LPARAM)icon);
}

int cq_priv_platform(CqStudio *s, int hidden)
{
    CqWinState state = {.hidden = hidden};
    state.png = RegisterClipboardFormatW(L"PNG");
    state.svg = RegisterClipboardFormatW(L"image/svg+xml");
    RECT area;
    if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0))
        return CQ_IO;
    RECT box = {0, 0, s->canvas.image->width, s->canvas.image->height};
    DWORD style = WS_OVERLAPPEDWINDOW | SS_NOTIFY | SS_NOPREFIX;
    DWORD extra = WS_EX_APPWINDOW | WS_EX_ACCEPTFILES;
    if (!AdjustWindowRectEx(&box, style, FALSE, extra))
        return CQ_IO;
    int w = cq_priv_clamp(box.right - box.left, 1, area.right - area.left);
    int h = cq_priv_clamp(box.bottom - box.top, 1, area.bottom - area.top);
    int x = area.left + (area.right - area.left - w) / 2;
    int y = area.top + (area.bottom - area.top - h) / 2;
    HINSTANCE module = GetModuleHandleW(NULL);
    if (!module)
        return CQ_IO;
    /* The system class handles the frame and resizing. The loop consumes input
       and client painting requests directly. */
    state.window = CreateWindowExW(extra, L"STATIC", L"Calque", style, x, y, w,
                                   h, NULL, NULL, module, NULL);
    if (!state.window)
        return CQ_IO;
    set_icon(state.window, module, 0);
    set_icon(state.window, module, 1);
    if (!hidden)
        (void)ShowWindow(state.window, SW_SHOWNORMAL);
    int status = events(&state, s);
    if (IsWindow(state.window) && !DestroyWindow(state.window))
        return CQ_IO;
    return status;
}
