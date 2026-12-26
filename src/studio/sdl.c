#include "studio.h"

#define SDL_MAIN_HANDLED
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <assert.h>
#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifdef __APPLE__
#include "pasteboard.h"
#endif

typedef struct CqSdlState {
    SDL_Window *window;
    int hidden;
    int repaint;
    int minimized;
    int editing;
    float density;
    double wheel;
    int dropped;
    int grouping;
    char first[CQ_PATH];
} CqSdlState;

static int copy_drawing(CqStudio *s)
{
    int status;
    int svg_bytes;
    unsigned char *svg = cq_priv_vector_alloc(s->drawing, &s->opts, CQ_FMT_SVG,
                                              &svg_bytes, &status);
#ifdef __APPLE__
    /* PNG is the required pasteboard format. SVG is an optional flavor. */
    int png_bytes;
    unsigned char *png = cq_priv_clip_alloc(s, &png_bytes, &status);
    if (png)
        status = cq_priv_board_write(png, png_bytes, svg, svg_bytes);
    free(png);
#else
    if (svg && !SDL_SetClipboardText((const char *)svg))
        status = CQ_IO;
#endif
    free(svg);
    return status;
}

static int paste(CqStudio *s)
{
#ifdef __APPLE__
    if (s->paste == 1) {
        CqBoardImage image;
        int code = cq_priv_board_open(&image, CQ_BYTES);
        if (!code) {
            code = cq_priv_paste_image(s,
                                       (CqBytes){image.data, image.len_bytes});
            cq_priv_board_close(&image);
            return code;
        }
        if (code != CQ_FORMAT)
            return code;
    }
#else
    if (s->paste == 1 && SDL_HasClipboardData("image/png")) {
        size_t size = 0;
        void *bytes = SDL_GetClipboardData("image/png", &size);
        if (!bytes)
            return CQ_IO;
        int code = size > CQ_BYTES ?
                       CQ_LIMIT :
                       cq_priv_paste_image(s, (CqBytes){bytes, (int)size});
        SDL_free(bytes);
        return code;
    }
#endif
    if (!SDL_HasClipboardText())
        return CQ_FORMAT;
    char *text = SDL_GetClipboardText();
    if (!text)
        return CQ_IO;
    int status = CQ_OK;
    size_t n = strlen(text);
    if (s->paste == 2)
        cq_priv_input(s, text);
    else if (!n || n >= CQ_PATH)
        status = CQ_FORMAT;
    else if (!strncmp(text, "file://", 7))
        status = cq_priv_uris(s,
                              (CqBytes){(const unsigned char *)text, (int)n});
    else
        status = cq_priv_drop(s, text, 0);
    SDL_free(text);
    return status;
}

static void clipboard(CqStudio *s)
{
    if (s->copy) {
        int status = CQ_OK;
        if (s->copy == 1)
            status = copy_drawing(s);
        else if (!SDL_SetClipboardText(s->field.text))
            status = CQ_IO;
        if (!status)
            cq_priv_notice(s, cq_priv_tr(s, CQ_MSG_NOTICE_COPIED));
        cq_priv_error(s, status);
        s->copy = 0;
    }
    if (s->paste) {
        cq_priv_error(s, paste(s));
        s->paste = 0;
    }
}

static int drop(CqSdlState *state, CqStudio *s, const char *path)
{
    if (!path || !*path)
        return CQ_INVALID;
    if (!state->grouping)
        return cq_priv_drop(s, path, 0);
    if (state->dropped >= CQ_MAX_BATCH)
        return CQ_LIMIT;
    int count = state->dropped++;
    if (!count)
        return cq_priv_copy_string(state->first, path);
    if (count == 1) {
        int status = cq_priv_drop(s, state->first, 1);
        if (status < 0)
            return status;
    }
    return cq_priv_drop(s, path, 1);
}

static int translate_key(SDL_Keycode key)
{
    switch (key) {
    case SDLK_LEFT:
        return CQ_KEY_LEFT;
    case SDLK_RIGHT:
        return CQ_KEY_RIGHT;
    case SDLK_UP:
        return CQ_KEY_UP;
    case SDLK_DOWN:
        return CQ_KEY_DOWN;
    case SDLK_HOME:
        return CQ_KEY_HOME;
    case SDLK_END:
        return CQ_KEY_END;
    case SDLK_F1:
        return CQ_KEY_F1;
    case SDLK_PAGEUP:
        return CQ_KEY_PAGE_UP;
    case SDLK_PAGEDOWN:
        return CQ_KEY_PAGE_DOWN;
    case SDLK_KP_ENTER:
        return CQ_KEY_ENTER;
    case SDLK_KP_PLUS:
        return '+';
    case SDLK_KP_MINUS:
        return '-';
    case SDLK_KP_0:
        return '0';
    default:
        if (key >= SDLK_KP_1 && key <= SDLK_KP_9)
            return '1' + (int)(key - SDLK_KP_1);
        return key > 0 && key <= 127 ? (int)key : CQ_KEY_NONE;
    }
}

/* Mouse positions use window units. The canvas uses surface pixels. */
static int pixel(float value, float density)
{
    double point = (double)value * density;
    if (!(fabs(point) <= DBL_MAX))
        return -1;
    if (point <= -(double)CQ_SIDE)
        return -CQ_SIDE;
    if (point >= (double)CQ_SIDE)
        return CQ_SIDE;
    return (int)floor(point);
}

static void scroll(CqSdlState *state, CqStudio *s,
                   const SDL_MouseWheelEvent *wheel)
{
    double delta = wheel->y;
    if (!(fabs(delta) <= FLT_MAX))
        return;
    if (wheel->direction == SDL_MOUSEWHEEL_FLIPPED)
        delta = -delta;
    /* A trackpad can send several fractions of one wheel step. */
    double total = state->wheel + delta;
    int steps = total >= 12 ? 12 : (total <= -12 ? -12 : (int)total);
    state->wheel = fabs(total) >= 12 ? 0 : total - steps;
    if (!steps)
        return;
    int x = pixel(wheel->mouse_x, state->density);
    int y = pixel(wheel->mouse_y, state->density);
    int shift = (SDL_GetModState() & SDL_KMOD_SHIFT) != 0;
    cq_priv_scroll(s, x, y, steps, shift);
}

static void pointer(CqSdlState *state, CqStudio *s, const SDL_Event *event)
{
    float scale = state->density;
    const SDL_MouseButtonEvent *button = &event->button;
    switch (event->type) {
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        cq_priv_press(s, pixel(button->x, scale), pixel(button->y, scale),
                      button->button, (SDL_GetModState() & SDL_KMOD_ALT) != 0);
        break;
    case SDL_EVENT_MOUSE_BUTTON_UP:
        cq_priv_release(s, pixel(button->x, scale), pixel(button->y, scale),
                        button->button);
        break;
    case SDL_EVENT_MOUSE_MOTION:
        cq_priv_move(s, pixel(event->motion.x, scale),
                     pixel(event->motion.y, scale));
        break;
    case SDL_EVENT_MOUSE_WHEEL:
        scroll(state, s, &event->wheel);
        break;
    default:
        break;
    }
}

static void window_event(CqSdlState *state, CqStudio *s, Uint32 event)
{
    switch (event) {
    case SDL_EVENT_WINDOW_EXPOSED:
    case SDL_EVENT_WINDOW_RESIZED:
    case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        state->repaint = 1;
        break;
    case SDL_EVENT_WINDOW_MINIMIZED:
        state->minimized = 1;
        break;
    case SDL_EVENT_WINDOW_RESTORED:
    case SDL_EVENT_WINDOW_SHOWN:
        state->minimized = 0;
        state->repaint = 1;
        break;
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        if (!s->mouse.button)
            cq_priv_move(s, -1, -1);
        break;
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
        if (s->modal != CQ_CONFIRM_MODAL)
            cq_priv_action(s, CQ_ACTION_QUIT, 0);
        break;
    default:
        break;
    }
}

static void dispatch(CqSdlState *state, CqStudio *s, const SDL_Event *event)
{
    if (event->type >= SDL_EVENT_WINDOW_FIRST &&
        event->type <= SDL_EVENT_WINDOW_LAST) {
        window_event(state, s, event->type);
        return;
    }
    switch (event->type) {
    case SDL_EVENT_QUIT:
        if (s->modal != CQ_CONFIRM_MODAL)
            cq_priv_action(s, CQ_ACTION_QUIT, 0);
        break;
    case SDL_EVENT_KEY_DOWN: {
        SDL_Keymod mod = event->key.mod;
        int control = (mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI)) != 0;
        cq_priv_key(s, translate_key(event->key.key), control,
                    (mod & SDL_KMOD_SHIFT) != 0);
        break;
    }
    case SDL_EVENT_TEXT_INPUT:
        cq_priv_input(s, event->text.text);
        break;
    case SDL_EVENT_DROP_BEGIN:
        state->first[0] = '\0';
        state->grouping = 1;
        state->dropped = 0;
        break;
    case SDL_EVENT_DROP_FILE:
        /* SDL owns the event string. Only the first path needs a copy. */
        cq_priv_error(s, drop(state, s, event->drop.data));
        break;
    case SDL_EVENT_DROP_TEXT:
        if (event->drop.data && s->field.id != CQ_ACTION_NONE)
            cq_priv_input(s, event->drop.data);
        break;
    case SDL_EVENT_DROP_COMPLETE:
        if (state->dropped == 1 && state->first[0])
            cq_priv_error(s, cq_priv_drop(s, state->first, 0));
        state->grouping = 0;
        state->dropped = 0;
        break;
    default:
        pointer(state, s, event);
        break;
    }
}

static int present(CqSdlState *state, CqStudio *s)
{
    SDL_Surface *surface = SDL_GetWindowSurface(state->window);
    if (!surface || surface->w <= 0 || surface->h <= 0)
        return CQ_IO;
    if (state->repaint) {
        state->density = SDL_GetWindowPixelDensity(state->window);
        if (!(state->density > 0 && state->density <= FLT_MAX))
            return CQ_IO;
    }
    int status = cq_priv_resize(s, surface->w, surface->h);
    if (status < 0)
        return status;
    if (s->dirty)
        cq_priv_frame(s);
    const CqImage *image = s->canvas.image;
    assert(surface->w <= image->width && surface->h <= image->height);
    assert(image->width <= CQ_SIDE && image->pixels);
    int lock = SDL_MUSTLOCK(surface);
    if (lock && !SDL_LockSurface(surface))
        return CQ_IO;
    int converted = SDL_ConvertPixels(surface->w, surface->h,
                                      SDL_PIXELFORMAT_ARGB8888, image->pixels,
                                      image->width * 4, surface->format,
                                      surface->pixels, surface->pitch);
    if (lock)
        SDL_UnlockSurface(surface);
    if (!converted || !SDL_UpdateWindowSurface(state->window))
        return CQ_IO;
    state->repaint = 0;
    return CQ_OK;
}

static int update(CqSdlState *state, CqStudio *s)
{
    if (s->copy || s->paste)
        clipboard(s);
    if (!state->minimized && (s->dirty || state->repaint)) {
        int status = present(state, s);
        if (status < 0)
            return status;
    }
    int editing = s->field.id != CQ_ACTION_NONE;
    if (state->editing != editing) {
        int ok = editing ? SDL_StartTextInput(state->window) :
                           SDL_StopTextInput(state->window);
        if (!ok)
            return CQ_IO;
        state->editing = editing;
    }
    if (s->work || s->batch.running) {
        int status = cq_priv_advance(s);
        if (status < 0 && state->hidden)
            return status;
    }
    return CQ_OK;
}

static int events(CqSdlState *state, CqStudio *s)
{
    for (uint64_t turn = 0; turn < UINT64_MAX && !s->quit; ++turn) {
        int status = update(state, s);
        if (status < 0)
            return status;
        int busy = s->work || s->batch.running ||
                   (s->dirty && !state->minimized);
        if (state->hidden && !busy)
            return s->drawing ? CQ_OK : CQ_IO;
        for (int j = 0; j < 64 && !s->quit; ++j) {
            SDL_Event event;
            if (!j && !busy) {
                if (!SDL_WaitEvent(&event))
                    return CQ_IO;
            } else if (!SDL_PollEvent(&event)) {
                break;
            }
            dispatch(state, s, &event);
            if (event.type == SDL_EVENT_MOUSE_BUTTON_UP ||
                event.type == SDL_EVENT_KEY_DOWN)
                break;
        }
    }
    return CQ_OK;
}

static void set_icon(SDL_Window *window)
{
    CqImage *icon = cq_priv_badge_alloc(64, NULL);
    if (!icon)
        return;
    SDL_Surface *surface = SDL_CreateSurfaceFrom(icon->width, icon->height,
                                                 SDL_PIXELFORMAT_ARGB8888,
                                                 icon->pixels, 4 * icon->width);
    if (surface) {
        (void)SDL_SetWindowIcon(window, surface);
        SDL_DestroySurface(surface);
    }
    cq_image_free(&icon);
}

int cq_priv_platform(CqStudio *s, int hidden)
{
    SDL_SetMainReady();
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        SDL_Quit();
        return CQ_IO;
    }
    /* X11 can present pixels directly. Wayland and Cocoa need a texture. */
    const char *driver = SDL_GetCurrentVideoDriver();
    if (driver && !strcmp(driver, "x11"))
        (void)SDL_SetHint(SDL_HINT_FRAMEBUFFER_ACCELERATION, "0");
    int width = s->canvas.image->width;
    int height = s->canvas.image->height;
    SDL_Rect space;
    SDL_DisplayID display = SDL_GetPrimaryDisplay();
    if (display && SDL_GetDisplayUsableBounds(display, &space)) {
        if (space.w >= CQ_MIN_WIDTH + 32)
            width = cq_priv_clamp(width, CQ_MIN_WIDTH, space.w - 32);
        if (space.h >= CQ_MIN_HEIGHT + 48)
            height = cq_priv_clamp(height, CQ_MIN_HEIGHT, space.h - 48);
    }
    SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE;
    if (hidden)
        flags |= SDL_WINDOW_HIDDEN;
    CqSdlState state = {.hidden = hidden, .repaint = 1};
    state.window = SDL_CreateWindow("Calque", width, height, flags);
    int status = CQ_IO;
    if (state.window) {
        set_icon(state.window);
        if (SDL_SetWindowMinimumSize(state.window, CQ_MIN_WIDTH, CQ_MIN_HEIGHT))
            status = events(&state, s);
        if (state.editing)
            (void)SDL_StopTextInput(state.window);
        SDL_DestroyWindow(state.window);
    }
    SDL_Quit();
    return status;
}
