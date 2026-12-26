#include "studio.h"

#include <assert.h>
#include <locale.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>

/* The doubling strategy below cannot exceed this power-of-two limit. */
enum { CQ_PROPERTY_LIMIT = 64 * 1024 * 1024 };

typedef struct CqAtoms {
    Atom close;
    Atom clipboard;
    Atom png;
    Atom svg;
    Atom text;
    Atom targets;
    Atom property;
    Atom incremental;
    Atom uri;
    Atom aware;
    Atom enter;
    Atom position;
    Atom status;
    Atom drop;
    Atom dropped;
    Atom finished;
    Atom copy;
} CqAtoms;

typedef struct CqTransfer {
    unsigned char *data;
    int capacity_bytes;
    int len_bytes;
    Atom type;
} CqTransfer;

typedef struct CqDisplayState {
    Display *display;
    Screen *screen;
    Window window;
    Window sender;
    GC context;
    XIM method;
    XIC input;
    CqAtoms atoms;
    CqTransfer offered;
    CqTransfer vector;
    CqTransfer incoming;
    int width;
    int height;
    int redisplay;
    int paste;
    int hidden;
} CqDisplayState;

static void atoms_init(CqAtoms *a, Display *display)
{
    a->close = XInternAtom(display, "WM_DELETE_WINDOW", False);
    a->clipboard = XInternAtom(display, "CLIPBOARD", False);
    a->svg = XInternAtom(display, "image/svg+xml", False);
    a->png = XInternAtom(display, "image/png", False);
    a->text = XInternAtom(display, "UTF8_STRING", False);
    a->targets = XInternAtom(display, "TARGETS", False);
    a->property = XInternAtom(display, "CALQUE_SELECTION", False);
    a->incremental = XInternAtom(display, "INCR", False);
    a->uri = XInternAtom(display, "text/uri-list", False);
    a->aware = XInternAtom(display, "XdndAware", False);
    a->enter = XInternAtom(display, "XdndEnter", False);
    a->position = XInternAtom(display, "XdndPosition", False);
    a->status = XInternAtom(display, "XdndStatus", False);
    a->drop = XInternAtom(display, "XdndDrop", False);
    a->dropped = XInternAtom(display, "XdndSelection", False);
    a->finished = XInternAtom(display, "XdndFinished", False);
    a->copy = XInternAtom(display, "XdndActionCopy", False);
}

static void transfer_uninit(CqTransfer *t)
{
    free(t->data);
    *t = (CqTransfer){0};
}

static void display_close(CqDisplayState *state)
{
    transfer_uninit(&state->vector);
    transfer_uninit(&state->offered);
    transfer_uninit(&state->incoming);
    if (state->input)
        XDestroyIC(state->input);
    if (state->method)
        (void)XCloseIM(state->method);
    if (state->context)
        (void)XFreeGC(state->display, state->context);
    if (state->window)
        (void)XDestroyWindow(state->display, state->window);
    if (state->display)
        (void)XCloseDisplay(state->display);
    *state = (CqDisplayState){0};
}

static void input_open(CqDisplayState *state)
{
    if (!XSupportsLocale() || !XSetLocaleModifiers(""))
        return;
    state->method = XOpenIM(state->display, NULL, NULL, NULL);
    if (!state->method)
        return;
    state->input = XCreateIC(state->method, XNInputStyle,
                             XIMPreeditNothing | XIMStatusNothing,
                             XNClientWindow, state->window, XNFocusWindow,
                             state->window, NULL);
}

static void identify(Display *d, Window window)
{
    char name[] = "calque-studio";
    char group[] = "Calque";
    XClassHint hint = {name, group};
    (void)XSetClassHint(d, window, &hint);
    Atom key = XInternAtom(d, "_NET_WM_ICON", False);
    if (key == None)
        return;
    enum { CQ_ICON_SIDE = 64, CQ_ICON_PIXELS = CQ_ICON_SIDE * CQ_ICON_SIDE };
    CqImage *image = cq_priv_badge_alloc(CQ_ICON_SIDE, NULL);
    if (!image)
        return;
    /* For 32-bit data, Xlib expects a long per value even on LP64. */
    unsigned long *icon = cq_priv_array_alloc(2 + CQ_ICON_PIXELS,
                                              sizeof(*icon));
    if (icon) {
        icon[0] = CQ_ICON_SIDE;
        icon[1] = CQ_ICON_SIDE;
        for (int i = 0; i < CQ_ICON_PIXELS; ++i)
            icon[i + 2] = image->pixels[i];
        (void)XChangeProperty(d, window, key, XA_CARDINAL, 32, PropModeReplace,
                              (const unsigned char *)icon, 2 + CQ_ICON_PIXELS);
        free(icon);
    }
    cq_image_free(&image);
}

static int display_open(CqDisplayState *state, CqStudio *s)
{
    (void)setlocale(LC_CTYPE, "");
    Display *d = XOpenDisplay(NULL);
    if (!d)
        return CQ_IO;
    state->display = d;
    Screen *screen = DefaultScreenOfDisplay(d);
    state->screen = screen;
    Visual *visual = DefaultVisualOfScreen(screen);
    if (DefaultDepthOfScreen(screen) != 24 || visual->red_mask != 0xff0000u ||
        visual->green_mask != 0xff00u || visual->blue_mask != 0xffu)
        return CQ_FORMAT;
    int w = cq_priv_clamp(WidthOfScreen(screen) - 74, CQ_MIN_WIDTH, 1280);
    int h = cq_priv_clamp(HeightOfScreen(screen) - 106, CQ_MIN_HEIGHT, 820);
    int status = cq_priv_resize(s, w, h);
    if (status < 0)
        return status;
    state->width = w;
    state->height = h;
    state->window = XCreateSimpleWindow(d, RootWindowOfScreen(screen), 40, 35,
                                        (unsigned)w, (unsigned)h, 0, 0,
                                        WhitePixelOfScreen(screen));
    Window window = state->window;
    if (!window)
        return CQ_IO;
    state->context = XCreateGC(d, window, 0, NULL);
    if (!state->context)
        return CQ_IO;
    atoms_init(&state->atoms, d);
    XSizeHints hints = {.flags = PMinSize,
                        .min_width = CQ_MIN_WIDTH,
                        .min_height = CQ_MIN_HEIGHT};
    XSetWMNormalHints(d, window, &hints);
    (void)XStoreName(d, window, "Calque");
    identify(d, window);
    (void)XSetWMProtocols(d, window, &state->atoms.close, 1);
    long version = 5;
    (void)XChangeProperty(d, window, state->atoms.aware, XA_ATOM, 32,
                          PropModeReplace, (const unsigned char *)&version, 1);
    long mask = ExposureMask | StructureNotifyMask | KeyPressMask |
                ButtonPressMask | ButtonReleaseMask | PointerMotionMask |
                PropertyChangeMask | FocusChangeMask | LeaveWindowMask;
    (void)XSelectInput(d, window, mask);
    input_open(state);
    if (!state->hidden)
        (void)XMapWindow(d, window);
    return CQ_OK;
}

static int present(CqDisplayState *state, CqStudio *s)
{
    if (s->dirty)
        cq_priv_frame(s);
    XImage surface = {0};
    CqImage *image = s->canvas.image;
    surface.width = image->width;
    surface.height = image->height;
    surface.depth = 24;
    surface.format = ZPixmap;
    surface.data = (char *)image->pixels;
    surface.bits_per_pixel = 32;
    surface.bytes_per_line = image->width * 4;
    surface.bitmap_unit = 32;
    surface.bitmap_pad = 32;
    uint16_t one = 1;
    surface.byte_order = *(const unsigned char *)&one ? LSBFirst : MSBFirst;
    surface.bitmap_bit_order = surface.byte_order;
    surface.red_mask = 0xff0000;
    surface.green_mask = 0xff00;
    surface.blue_mask = 0xff;
    if (!XInitImage(&surface))
        return CQ_FORMAT;
    (void)XPutImage(state->display, state->window, state->context, &surface, 0,
                    0, 0, 0, (unsigned)image->width, (unsigned)image->height);
    (void)XFlush(state->display);
    state->redisplay = 0;
    return CQ_OK;
}

static void drag_reply(CqDisplayState *state, Atom target, int accept)
{
    XEvent reply = {0};
    reply.xclient.type = ClientMessage;
    reply.xclient.display = state->display;
    reply.xclient.window = state->sender;
    reply.xclient.message_type = target;
    reply.xclient.format = 32;
    reply.xclient.data.l[0] = (long)state->window;
    reply.xclient.data.l[1] = accept;
    int index = target == state->atoms.status ? 4 : 2;
    reply.xclient.data.l[index] = accept ? (long)state->atoms.copy : 0;
    if (state->sender)
        (void)XSendEvent(state->display, state->sender, False, NoEventMask,
                         &reply);
}

static void client(CqDisplayState *state, CqStudio *s,
                   const XClientMessageEvent *e)
{
    CqAtoms *a = &state->atoms;
    if (e->format != 32)
        return;
    if (e->message_type == a->enter) {
        state->sender = (Window)e->data.l[0];
    } else if (e->message_type == a->position) {
        state->sender = (Window)e->data.l[0];
        drag_reply(state, a->status, !s->work);
    } else if (e->message_type == a->drop) {
        state->sender = (Window)e->data.l[0];
        (void)XConvertSelection(state->display, a->dropped, a->uri, a->property,
                                state->window, (Time)e->data.l[2]);
    } else if ((Atom)e->data.l[0] == a->close) {
        cq_priv_action(s, CQ_ACTION_QUIT, 0);
    }
}

static void offer(CqDisplayState *state, const XSelectionRequestEvent *e)
{
    XEvent reply = {0};
    reply.xselection = (XSelectionEvent){.type = SelectionNotify,
                                         .display = e->display,
                                         .requestor = e->requestor,
                                         .selection = e->selection,
                                         .target = e->target,
                                         .time = e->time};
    Atom property = e->property ? e->property : e->target;
    CqTransfer *item = e->target == state->atoms.svg ? &state->vector :
                                                       &state->offered;
    if (item->data && e->target == state->atoms.targets) {
        Atom types[] = {state->atoms.targets, item->type, state->atoms.svg};
        int count = state->vector.data ? 3 : 2;
        (void)XChangeProperty(e->display, e->requestor, property, XA_ATOM, 32,
                              PropModeReplace, (const unsigned char *)types,
                              count);
        reply.xselection.property = property;
    } else if (item->data && e->target == item->type) {
        (void)XChangeProperty(e->display, e->requestor, property, item->type, 8,
                              PropModeReplace, item->data, item->len_bytes);
        reply.xselection.property = property;
    }
    (void)XSendEvent(e->display, e->requestor, False, NoEventMask, &reply);
}

static int copy(CqDisplayState *state, CqStudio *s)
{
    CqTransfer item = {0};
    if (s->copy == 2) {
        item.len_bytes = (int)strlen(s->field.text);
        item.data = cq_priv_array_alloc(item.len_bytes + 1, 1);
        if (!item.data)
            return CQ_MEMORY;
        (void)memcpy(item.data, s->field.text, (size_t)item.len_bytes + 1);
        item.type = state->atoms.text;
    } else {
        int status;
        item.data = cq_priv_clip_alloc(s, &item.len_bytes, &status);
        if (!item.data)
            return status;
        item.type = state->atoms.png;
    }
    long maximum = XExtendedMaxRequestSize(state->display);
    if (maximum == 0)
        maximum = XMaxRequestSize(state->display);
    if (item.len_bytes / 4 + 128 > maximum) {
        transfer_uninit(&item);
        return CQ_LIMIT;
    }
    Atom clip = state->atoms.clipboard;
    (void)XSetSelectionOwner(state->display, clip, state->window, CurrentTime);
    if (XGetSelectionOwner(state->display, clip) != state->window) {
        transfer_uninit(&item);
        return CQ_IO;
    }
    transfer_uninit(&state->vector);
    transfer_uninit(&state->offered);
    state->offered = item;
    if (s->copy == 1) {
        /* The PNG offer stays available even if SVG exceeds X's limit. */
        CqTransfer *vector = &state->vector;
        int code;
        vector->type = state->atoms.svg;
        vector->data = cq_priv_vector_alloc(s->drawing, &s->opts, CQ_FMT_SVG,
                                            &vector->len_bytes, &code);
        if (code < 0 || vector->len_bytes / 4 + 128 > maximum)
            transfer_uninit(vector);
    }
    cq_priv_notice(s, cq_priv_tr(s, CQ_MSG_NOTICE_COPIED));
    return CQ_OK;
}

static int receive(CqDisplayState *state, CqStudio *s, Atom type, CqBytes bytes)
{
    if (!bytes.data)
        return CQ_IO;
    if (type == state->atoms.uri)
        return cq_priv_uris(s, bytes);
    if (type == state->atoms.png)
        return cq_priv_paste_image(s, bytes);
    if (type == state->atoms.text || type == XA_STRING) {
        const char *text = (const char *)bytes.data;
        if (state->paste == 2) {
            cq_priv_input(s, text);
            return CQ_OK;
        }
        if (bytes.len_bytes > 7 && !memcmp(text, "file://", 7))
            return cq_priv_uris(s, bytes);
        if (bytes.len_bytes && text[0] == '/' && bytes.len_bytes < CQ_PATH)
            return cq_priv_drop(s, text, 0);
    }
    return CQ_FORMAT;
}

/* INCR advertises a lower bound. Grow the buffer only for bytes that
   arrived, with one spare byte for text. A nonzero type marks an active
   transfer even before its first block. */
static int append_part(CqTransfer *item, CqBytes block)
{
    if (!block.data || block.len_bytes <= 0 ||
        block.len_bytes > CQ_PROPERTY_LIMIT - item->len_bytes)
        return CQ_LIMIT;
    int needed = item->len_bytes + block.len_bytes;
    if (needed > item->capacity_bytes) {
        int capacity_bytes = item->capacity_bytes ? item->capacity_bytes : 4096;
        while (capacity_bytes < needed)
            capacity_bytes *= 2;
        unsigned char *data = realloc(item->data, (size_t)capacity_bytes + 1);
        if (!data)
            return CQ_MEMORY;
        item->data = data;
        item->capacity_bytes = capacity_bytes;
    }
    memcpy(item->data + item->len_bytes, block.data, (size_t)block.len_bytes);
    item->len_bytes = needed;
    item->data[needed] = 0;
    return CQ_OK;
}

static int receive_part(CqDisplayState *state, CqStudio *s, Atom type,
                        CqBytes bytes)
{
    CqTransfer *item = &state->incoming;
    if (!item->type)
        return receive(state, s, type, bytes);
    if (type != item->type)
        return CQ_FORMAT;
    if (bytes.len_bytes)
        return append_part(item, bytes);
    int code = receive(state, s, type, (CqBytes){item->data, item->len_bytes});
    transfer_uninit(item);
    return code;
}

static int read_property(CqDisplayState *state, CqStudio *s, Atom target)
{
    Atom type;
    int format;
    unsigned long count;
    unsigned long remaining;
    unsigned char *data = NULL;
    int status =
        XGetWindowProperty(state->display, state->window, state->atoms.property,
                           0, CQ_PROPERTY_LIMIT / 4, True, AnyPropertyType,
                           &type, &format, &count, &remaining, &data);
    int code = CQ_FORMAT;
    if (status != Success) {
        code = CQ_IO;
    } else if (remaining || count > CQ_PROPERTY_LIMIT) {
        code = CQ_LIMIT;
    } else if (type == state->atoms.incremental && data && format == 32 &&
               count == 1 && !state->incoming.type) {
        /* Format 32 properties use one long per element, also on LP64. */
        unsigned long announced_bytes;
        memcpy(&announced_bytes, data, sizeof announced_bytes);
        if (announced_bytes <= CQ_PROPERTY_LIMIT) {
            state->incoming.type = target;
            code = CQ_OK;
        } else {
            code = CQ_LIMIT;
        }
    } else if (format == 8 && type == target && (data || !count)) {
        code = receive_part(state, s, type, (CqBytes){data, (int)count});
    }
    if (data)
        (void)XFree(data);
    if (code < 0)
        transfer_uninit(&state->incoming);
    return code;
}

static void paste(CqDisplayState *state, int mode)
{
    CqAtoms *a = &state->atoms;
    state->paste = mode;
    transfer_uninit(&state->incoming);
    Atom target = mode == 1 ? a->png : a->text;
    (void)XConvertSelection(state->display, a->clipboard, target, a->property,
                            state->window, CurrentTime);
}

static void selection(CqDisplayState *state, CqStudio *s,
                      const XSelectionEvent *e)
{
    if (e->property == None && e->target == state->atoms.png) {
        paste(state, 3);
        return;
    }
    int status = e->property == state->atoms.property ?
                     read_property(state, s, e->target) :
                     CQ_FORMAT;
    if (e->selection == state->atoms.dropped) {
        drag_reply(state, state->atoms.finished, status == CQ_OK);
        state->sender = 0;
    }
    cq_priv_error(s, status);
}

static int key_code(KeySym sym)
{
    switch (sym) {
    case XK_Escape:
        return CQ_KEY_ESC;
    case XK_Return:
    case XK_KP_Enter:
        return CQ_KEY_ENTER;
    case XK_BackSpace:
        return CQ_KEY_BACK;
    case XK_Delete:
        return CQ_KEY_DELETE;
    case XK_Left:
        return CQ_KEY_LEFT;
    case XK_Right:
        return CQ_KEY_RIGHT;
    case XK_Up:
        return CQ_KEY_UP;
    case XK_Down:
        return CQ_KEY_DOWN;
    case XK_Home:
        return CQ_KEY_HOME;
    case XK_End:
        return CQ_KEY_END;
    case XK_Tab:
    case XK_ISO_Left_Tab:
        return CQ_KEY_TAB;
    case XK_F1:
        return CQ_KEY_F1;
    case XK_KP_Add:
        return '+';
    case XK_KP_Subtract:
        return '-';
    default:
        return sym <= 127 ? (int)sym : CQ_KEY_NONE;
    }
}

static void key(CqDisplayState *state, CqStudio *s, XKeyEvent *e)
{
    char text[128];
    KeySym sym = NoSymbol;
    int n;
    if (state->input) {
        Status status;
        n = Xutf8LookupString(state->input, e, text, 127, &sym, &status);
        if (status == XBufferOverflow || status == XLookupNone)
            return;
    } else {
        n = XLookupString(e, text, 127, &sym, NULL);
        if (n == 1 && (unsigned char)text[0] >= 128)
            n = cq_priv_encode(text, (unsigned char)text[0]);
    }
    int ctrl = (e->state & ControlMask) != 0;
    int shift = (e->state & ShiftMask) != 0;
    int code = key_code(sym);
    int input = s->field.id != CQ_ACTION_NONE;
    cq_priv_key(s, code, ctrl, shift);
    if (input && !ctrl && n > 0 && n < 128 && (unsigned char)text[0] >= 32 &&
        code != CQ_KEY_DELETE) {
        text[n] = '\0';
        cq_priv_input(s, text);
    }
}

static void button(CqStudio *s, const XButtonEvent *e)
{
    int shift = (e->state & ShiftMask) != 0;
    int alt = (e->state & Mod1Mask) != 0;
    if (e->button == Button4 || e->button == Button5) {
        if (e->type == ButtonPress)
            cq_priv_scroll(s, e->x, e->y, e->button == Button4 ? 1 : -1, shift);
    } else if (e->button <= Button3) {
        if (e->type == ButtonPress)
            cq_priv_press(s, e->x, e->y, (int)e->button, alt);
        else
            cq_priv_release(s, e->x, e->y, (int)e->button);
    }
}

static void window_event(CqDisplayState *state, CqStudio *s,
                         const XEvent *event)
{
    switch (event->type) {
    case DestroyNotify:
        state->window = 0;
        s->quit = 1;
        break;
    case ClientMessage:
        client(state, s, &event->xclient);
        break;
    case ConfigureNotify:
        state->width = event->xconfigure.width;
        state->height = event->xconfigure.height;
        state->redisplay = 1;
        break;
    case Expose:
        if (!event->xexpose.count)
            state->redisplay = 1;
        break;
    case FocusIn:
        if (state->input)
            XSetICFocus(state->input);
        break;
    case FocusOut:
        if (state->input)
            XUnsetICFocus(state->input);
        break;
    case LeaveNotify:
        if (!s->mouse.button)
            cq_priv_move(s, -1, -1);
        break;
    default:
        break;
    }
}

static void event_received(CqDisplayState *state, CqStudio *s, XEvent *event)
{
    switch (event->type) {
    case ButtonPress:
    case ButtonRelease:
        button(s, &event->xbutton);
        break;
    case KeyPress:
        key(state, s, &event->xkey);
        break;
    case MotionNotify:
        cq_priv_move(s, event->xmotion.x, event->xmotion.y);
        break;
    case SelectionNotify:
        selection(state, s, &event->xselection);
        break;
    case SelectionRequest:
        offer(state, &event->xselectionrequest);
        break;
    case SelectionClear:
        transfer_uninit(&state->vector);
        transfer_uninit(&state->offered);
        break;
    case PropertyNotify:
        if (event->xproperty.state == PropertyNewValue &&
            event->xproperty.atom == state->atoms.property &&
            state->incoming.type)
            cq_priv_error(s, read_property(state, s, state->incoming.type));
        break;
    default:
        window_event(state, s, event);
        break;
    }
}

static int update(CqDisplayState *state, CqStudio *s)
{
    if (s->paste) {
        paste(state, s->paste);
        s->paste = 0;
    }
    if (s->copy) {
        cq_priv_error(s, copy(state, s));
        s->copy = 0;
    }
    int status = cq_priv_resize(s, state->width, state->height);
    if (status < 0)
        return status;
    if (s->dirty || state->redisplay) {
        status = present(state, s);
        if (status < 0)
            return status;
    }
    if (s->work || s->batch.running) {
        status = cq_priv_advance(s);
        if (status < 0 && state->hidden)
            return status;
    }
    return CQ_OK;
}

static int events(CqDisplayState *state, CqStudio *s)
{
    for (uint64_t turn = 0; turn < UINT64_MAX && !s->quit; ++turn) {
        int status = update(state, s);
        if (status < 0)
            return status;
        int working = s->work || s->batch.running || s->dirty;
        if (state->hidden && !working) {
            (void)XSync(state->display, False);
            return s->drawing ? CQ_OK : CQ_IO;
        }
        for (int j = 0; j < 64 && !s->quit; ++j) {
            if ((working || j > 0) && !XPending(state->display))
                break;
            XEvent event;
            if (XNextEvent(state->display, &event))
                return CQ_IO;
            if (XFilterEvent(&event, None))
                continue;
            event_received(state, s, &event);
            if (event.type == ButtonRelease || event.type == KeyPress)
                break;
        }
    }
    return CQ_OK;
}

int cq_priv_platform(CqStudio *s, int hidden)
{
    CqDisplayState state = {.hidden = hidden};
    int status = display_open(&state, s);
    if (status == CQ_OK)
        status = events(&state, s);
    display_close(&state);
    return status;
}
