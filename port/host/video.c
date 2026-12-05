/*
 * The VI's picture (vi.c) to a window (SDL) or, headless, to screenshots
 * and hashes.  With the OpenGL renderer the window has an OpenGL context,
 * the renderer's, and shows the picture the GPU made (vi.c, host_vi_show);
 * else SDL's renderer shows it.  The keyboard and game controllers come in
 * through the window's events.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gfx.h"
#include "host.h"

#ifdef PORT_HAVE_SDL
#include <SDL.h>
static SDL_Window *win;
static SDL_Renderer *ren;
static SDL_Texture *tex;
static int tex_w, tex_h;
static SDL_GameController *pads[4];
static SDL_GLContext glctx;             /* the OpenGL renderer's, the window's */
#endif

/* the OpenGL renderer draws with the window's context (gfx_gl.c), and the
   VI's picture is shown from it (vi.c, host_vi_show) */
int host_video_gl(void) {
#ifdef PORT_HAVE_SDL
    return glctx != NULL;
#else
    return 0;
#endif
}

static int quit;

/* the port's own pictures and keys (netscreen.c: the lobby screen, the
   match's overlay) */
static int (*ev_hook)(const void *ev);
int host_video_overlay_on;
static const uint32_t *ov_px;
static int ov_w, ov_h;

extern uint16_t host_live_buttons[4];
extern int8_t host_live_x[4], host_live_y[4];
extern int host_live_present[4];

int host_quit_requested(void) { return quit; }

/* FNV-1a of the shown picture (--vi-raw: of the framebuffer's bytes, 0
   while there is none) */
uint32_t host_frame_hash(void) {
    uint32_t h = 2166136261u;
    if (host_vi_raw) {
        const uint8_t *fb = host_vi_raw_fb();
        if (!fb)
            return 0;
        host_gfx_sync();
        for (size_t i = 0; i < 320 * 240 * 2; i++)
            h = (h ^ fb[i]) * 16777619u;
        return h;
    }
    int w, ht;
    const uint32_t *px = host_vi_picture(&w, &ht);
    for (size_t i = 0; i < (size_t)w * ht; i++)
        h = (h ^ px[i]) * 16777619u;
    return h;
}

/* the picture as a BMP; the VI's lines twice (a field's lines are two of
   the screen's) */
void host_frame_shot(const char *path) {
    int w, h;
    const uint32_t *px = host_vi_picture(&w, &h);
    int rep = host_vi_raw ? 1 : 2;
    uint32_t size = (uint32_t)(w * 3) * (uint32_t)(h * rep);
    uint8_t hdr[54] = { 'B', 'M' };
    FILE *f = fopen(path, "wb");
    if (!f) {
        host_log("can't write %s\n", path);
        return;
    }
    port_wle32(hdr + 2, 54 + size);
    port_wle32(hdr + 10, 54);
    port_wle32(hdr + 14, 40);
    port_wle32(hdr + 18, (uint32_t)w);
    port_wle32(hdr + 22, (uint32_t)(h * rep));
    port_wle16(hdr + 26, 1);
    port_wle16(hdr + 28, 24);
    port_wle32(hdr + 34, size);
    fwrite(hdr, 1, sizeof hdr, f);
    for (int y = h * rep - 1; y >= 0; y--)
        for (int x = 0; x < w; x++) {
            uint32_t c = px[(y / rep) * w + x];
            uint8_t b[3] = { (uint8_t)c, (uint8_t)(c >> 8), (uint8_t)(c >> 16) };
            fwrite(b, 1, 3, f);
        }
    fclose(f);
}

#ifdef PORT_HAVE_SDL
/* the window's size at first: the picture's at the scale (--scale N: N
   times the N64's 320x240; at 1x twice), and with widescreen its shape
   (--aspect's, or 16:9): 960x720 at 3x, 1280x720 with widescreen */
static void window_size(int *w, int *h) {
    int s = host_gfx_scale > 1 ? host_gfx_scale : 2;
    double a = host_gfx_aspect > 0 ? host_gfx_aspect : host_gfx_aspect < 0 ? 16.0 / 9.0 : 4.0 / 3.0;
    *h = 240 * s;
    *w = (int)(*h * a + 0.5);
}
#endif

void host_video_init(void) {
#ifdef PORT_HAVE_SDL
    int ww, wh;
    window_size(&ww, &wh);
    if (host_headless)
        return;
    /* (main is the program's own, not SDL_main: SDL2 on Windows refuses to
       start without this) */
    SDL_SetMainReady();
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER | SDL_INIT_EVENTS) != 0) {
        host_log("SDL: %s: running headless\n", SDL_GetError());
        host_headless = 1;
        return;
    }
#ifdef PORT_HAVE_GL
    /* the OpenGL renderer: a window with an OpenGL 3.3 core context, which
       the renderer draws with and the picture is shown from */
    if (host_gfx_gl()) {
#ifdef __EMSCRIPTEN__
        /* (the page: WebGL 2, OpenGL ES 3.0 to SDL; and no
           emscripten_sleep(0) in each SDL_GL_SwapWindow, a 4 ms timer and
           an Asyncify unwind: the loop gives the browser its turn itself,
           main.c's wait_display, as DozerEncore's.  SDL reads the hint at
           each swap: soft's SDL renderer keeps its sleep, as before) */
        SDL_SetHint(SDL_HINT_EMSCRIPTEN_ASYNCIFY, "0");
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
#else
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
#endif
#ifdef __APPLE__
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
#endif
        SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
        SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
        win = SDL_CreateWindow("Fuse64", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, ww, wh,
                               SDL_WINDOW_RESIZABLE | SDL_WINDOW_OPENGL);
        if (win) {
            glctx = SDL_GL_CreateContext(win);
            if (glctx && SDL_GL_MakeCurrent(win, glctx) == 0) {
#ifndef __EMSCRIPTEN__      /* (the page shows the canvas when the loop gives the browser its turn: main.c) */
                SDL_GL_SetSwapInterval(1);
#endif
                return;
            }
        }
        /* (else the renderer's own context, offscreen, and the picture read
           back for SDL's software renderer, as without the window's; on
           the page, without WebGL 2, the soft renderer: host_gfx_init) */
        host_log("SDL: no window with an OpenGL 3.3 core context (%s): the picture is read back\n",
                 SDL_GetError());
        if (glctx)
            SDL_GL_DeleteContext(glctx);
        glctx = NULL;
        if (win)
            SDL_DestroyWindow(win);
        win = NULL;
    }
#endif
    win = SDL_CreateWindow("Fuse64", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, ww, wh,
                           SDL_WINDOW_RESIZABLE);
    if (!win) {
        host_log("SDL: %s: running headless\n", SDL_GetError());
        host_headless = 1;
        return;
    }
    /* (without the window's context, the OpenGL renderer's is current on
       this thread behind SDL's back: SDL's renderer then mustn't be
       OpenGL's) */
    if (host_gfx_gl())
        SDL_SetHint(SDL_HINT_RENDER_DRIVER, "software");
    ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_PRESENTVSYNC);
    if (!ren)
        ren = SDL_CreateRenderer(win, -1, 0);
    /* (the picture at 4:3, letterboxed or pillarboxed in the window) */
    SDL_RenderSetLogicalSize(ren, wh * 4 / 3, wh);
#endif
}

#ifdef PORT_HAVE_SDL
static void keyboard(void) {
    const uint8_t *k = SDL_GetKeyboardState(NULL);
    uint16_t b = 0;
    int x = 0, y = 0;
    if (k[SDL_SCANCODE_X] || k[SDL_SCANCODE_SPACE]) b |= B_A;
    if (k[SDL_SCANCODE_C] || k[SDL_SCANCODE_LCTRL]) b |= B_B;
    if (k[SDL_SCANCODE_Z]) b |= B_Z;
    if (k[SDL_SCANCODE_RETURN]) b |= B_START;
    if (k[SDL_SCANCODE_A]) b |= B_L;
    if (k[SDL_SCANCODE_S]) b |= B_R;
    if (k[SDL_SCANCODE_I]) b |= B_CU;
    if (k[SDL_SCANCODE_K]) b |= B_CD;
    if (k[SDL_SCANCODE_J]) b |= B_CL;
    if (k[SDL_SCANCODE_L]) b |= B_CR;
    if (k[SDL_SCANCODE_T]) b |= B_DU;
    if (k[SDL_SCANCODE_G]) b |= B_DD;
    if (k[SDL_SCANCODE_F]) b |= B_DL;
    if (k[SDL_SCANCODE_H]) b |= B_DR;
    if (k[SDL_SCANCODE_LEFT]) x -= 80;
    if (k[SDL_SCANCODE_RIGHT]) x += 80;
    if (k[SDL_SCANCODE_UP]) y += 80;
    if (k[SDL_SCANCODE_DOWN]) y -= 80;
    /* pad 0: the keyboard, or the first game controller */
    for (int i = 0; i < 4; i++) {
        if (!pads[i])
            continue;
        SDL_GameController *c = pads[i];
        uint16_t pb = 0;
        static const struct { int s; uint16_t n; } map[] = {
            { SDL_CONTROLLER_BUTTON_A, B_A }, { SDL_CONTROLLER_BUTTON_B, B_B },
            { SDL_CONTROLLER_BUTTON_X, B_B }, { SDL_CONTROLLER_BUTTON_START, B_START },
            { SDL_CONTROLLER_BUTTON_LEFTSHOULDER, B_L }, { SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, B_R },
            { SDL_CONTROLLER_BUTTON_DPAD_UP, B_DU }, { SDL_CONTROLLER_BUTTON_DPAD_DOWN, B_DD },
            { SDL_CONTROLLER_BUTTON_DPAD_LEFT, B_DL }, { SDL_CONTROLLER_BUTTON_DPAD_RIGHT, B_DR },
        };
        for (unsigned j = 0; j < sizeof map / sizeof map[0]; j++)
            if (SDL_GameControllerGetButton(c, map[j].s))
                pb |= map[j].n;
        if (SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 16000)
            pb |= B_Z;
        int rx = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_RIGHTX);
        int ry = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_RIGHTY);
        if (rx > 16000) pb |= B_CR;
        if (rx < -16000) pb |= B_CL;
        if (ry > 16000) pb |= B_CD;
        if (ry < -16000) pb |= B_CU;
        int ax = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_LEFTX) * 80 / 32767;
        int ay = -SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_LEFTY) * 80 / 32767;
        host_live_present[i] = 1;
        if (i == 0) {
            b |= pb;
            if (ax * ax + ay * ay > x * x + y * y) {
                x = ax;
                y = ay;
            }
        } else {
            host_live_buttons[i] = pb;
            host_live_x[i] = (int8_t)ax;
            host_live_y[i] = (int8_t)ay;
        }
    }
    host_live_buttons[0] = b;
    host_live_x[0] = (int8_t)x;
    host_live_y[0] = (int8_t)y;
}
#endif

/* ---- the port's own pictures (netscreen.c) -------------------------------------------------- */

void host_video_hook(int (*fn)(const void *ev)) { ev_hook = fn; }

int host_video_window(void) {
#ifdef PORT_HAVE_SDL
    return win != NULL;
#else
    return 0;
#endif
}

void host_video_overlay(const uint32_t *px, int w, int h) {
    ov_px = px;
    ov_w = w;
    ov_h = h;
}

void host_video_clipboard(const char *text) {
#ifdef PORT_HAVE_SDL
    if (win)
        SDL_SetClipboardText(text);
#else
    (void)text;
#endif
}

#ifdef PORT_HAVE_SDL
static void bmp_write(const char *path, const uint32_t *px, int w, int h) {
    uint32_t row = (uint32_t)(w * 3 + 3) & ~3u, size = row * (uint32_t)h;
    uint8_t hdr[54] = { 'B', 'M' }, pad[3] = { 0 };
    FILE *f = fopen(path, "wb");
    if (!f) {
        host_log("can't write %s\n", path);
        return;
    }
    port_wle32(hdr + 2, 54 + size);
    port_wle32(hdr + 10, 54);
    port_wle32(hdr + 14, 40);
    port_wle32(hdr + 18, (uint32_t)w);
    port_wle32(hdr + 22, (uint32_t)h);
    port_wle16(hdr + 26, 1);
    port_wle16(hdr + 28, 24);
    port_wle32(hdr + 34, size);
    fwrite(hdr, 1, sizeof hdr, f);
    for (int y = h - 1; y >= 0; y--) {
        for (int x = 0; x < w; x++) {
            uint32_t c = px[(size_t)y * w + x];
            uint8_t b[3] = { (uint8_t)c, (uint8_t)(c >> 8), (uint8_t)(c >> 16) };
            fwrite(b, 1, 3, f);
        }
        fwrite(pad, 1, row - (uint32_t)w * 3, f);
    }
    fclose(f);
}

static SDL_Texture *ptex, *otex;
static int ptex_w, ptex_h, otex_w, otex_h;

static SDL_Texture *texture_of(SDL_Texture *t, int *tw, int *th, int w, int h) {
    if (!t || w != *tw || h != *th) {
        if (t)
            SDL_DestroyTexture(t);
        t = SDL_CreateTexture(ren, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, w, h);
        *tw = w;
        *th = h;
    }
    return t;
}

/* the window as drawn so far (before the present): a BMP */
static void window_shot(const char *path) {
    int w = 0, h = 0;
    uint32_t *px;
    if (glctx)
        SDL_GL_GetDrawableSize(win, &w, &h);
    else
        SDL_GetRendererOutputSize(ren, &w, &h);
    if (w <= 0 || h <= 0 || !(px = malloc((size_t)w * h * 4)))
        return;
#ifdef PORT_HAVE_GL
    if (glctx)
        gfx_gl_window_read(px, w, h);
    else
#endif
    {
        int lw, lh;
        SDL_RenderGetLogicalSize(ren, &lw, &lh);
        SDL_RenderSetLogicalSize(ren, 0, 0);
        SDL_RenderSetViewport(ren, NULL);
        if (SDL_RenderReadPixels(ren, NULL, SDL_PIXELFORMAT_XRGB8888, px, w * 4) != 0)
            host_log("SDL: can't read the window back: %s\n", SDL_GetError());
        SDL_RenderSetLogicalSize(ren, lw, lh);
    }
    bmp_write(path, px, w, h);
    free(px);
}

/* PORT_WINDOW_SHOT=N:FILE: the window as presented at retrace N (the
   game's picture and what is drawn over it: the match's overlay), a BMP */
static void retrace_shot(void) {
    static int init;
    static unsigned at;
    static const char *path;
    if (!init) {
        const char *e = getenv("PORT_WINDOW_SHOT");
        init = 1;
        if (e && strchr(e, ':')) {
            at = (unsigned)strtoul(e, NULL, 10);
            path = strchr(e, ':') + 1;
        }
    }
    if (path && host_vi_count == at)
        window_shot(path);
}

/* the match's overlay over the picture, at its top left (its pixels as
   large as the window's height makes 360 lines' of them) */
static void overlay_gl(int dw, int dh) {
#ifdef PORT_HAVE_GL
    if (host_video_overlay_on && ov_px) {
        int k = dh / 360 > 1 ? dh / 360 : 1;
        gfx_gl_picture(ov_px, ov_w, ov_h, 0, 0, ov_w * k, ov_h * k, dw, dh, 0);
    }
#else
    (void)dw, (void)dh;
#endif
}

static void overlay_sdl(void) {
    int lw, lh;
    if (!host_video_overlay_on || !ov_px)
        return;
    SDL_RenderGetLogicalSize(ren, &lw, &lh);
    int k = lh / 360 > 1 ? lh / 360 : 1;
    SDL_Rect r = { 0, 0, ov_w * k, ov_h * k };
    otex = texture_of(otex, &otex_w, &otex_h, ov_w, ov_h);
    if (!otex)
        return;
    SDL_UpdateTexture(otex, NULL, ov_px, ov_w * 4);
    SDL_RenderCopy(ren, otex, NULL, &r);
}
#endif

/* a picture of the port's own (the lobby screen: w by h, XRGB, at its
   shape) as the window's, instead of the game's; shot: the window as
   presented, to that BMP too */
void host_video_picture(const uint32_t *px, int w, int h, const char *shot) {
#ifdef PORT_HAVE_SDL
    if (!win)
        return;
    if (glctx) {
#ifdef PORT_HAVE_GL
        int dw, dh, pw, ph;
        SDL_GL_GetDrawableSize(win, &dw, &dh);
        pw = dw, ph = (int)((long long)dw * h / w);
        if (ph > dh)
            ph = dh, pw = (int)((long long)dh * w / h);
        gfx_gl_picture(px, w, h, (dw - pw) / 2, (dh - ph) / 2, pw, ph, dw, dh, 1);
        if (shot)
            window_shot(shot);
        SDL_GL_SwapWindow(win);
#endif
        return;
    }
    ptex = texture_of(ptex, &ptex_w, &ptex_h, w, h);
    if (!ptex)
        return;
    SDL_UpdateTexture(ptex, NULL, px, w * 4);
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
    SDL_RenderClear(ren);
    SDL_RenderCopy(ren, ptex, NULL, NULL);
    if (shot)
        window_shot(shot);
    SDL_RenderPresent(ren);
#else
    (void)px, (void)w, (void)h, (void)shot;
#endif
}

/* PORT_INTERP_LOG=FILE: a line for each present, "NS VI KIND T": the
   host's time (ns), the retrace, R a retrace's (the frame: without the
   display clock), B an in-between image at T, F the display clock's with
   none to make (the frame again); for port/tools/interp_pacing.py */
static FILE *ilog;
static void ilog_line(char kind, double t) {
    static int init;
    if (!init) {
        init = 1;
        const char *e = getenv("PORT_INTERP_LOG");
        if (e && *e)
            ilog = fopen(e, "w");
    }
    if (ilog)
        fprintf(ilog, "%llu %u %c %.4f\n", (unsigned long long)host_now_ns(), host_vi_count, kind, t);
}

int host_video_display_hz(void) {
#ifdef PORT_HAVE_SDL
    SDL_DisplayMode m;
    if (win && SDL_GetCurrentDisplayMode(SDL_GetWindowDisplayIndex(win) < 0 ? 0 : SDL_GetWindowDisplayIndex(win), &m) == 0)
        return m.refresh_rate;
#endif
    return 0;
}

/* (interpolation) the presents are the display clock's from now
   (host_video_between, main.c), every one of them; a retrace only takes
   the events and the screenshots.  The swaps don't wait for the display:
   the clock is the loop's. */
static int clocked;

void host_video_interp(void) {
    clocked = 1;
#if defined(PORT_HAVE_SDL) && !defined(__EMSCRIPTEN__)
    if (glctx)
        SDL_GL_SetSwapInterval(0);
#endif
}

void host_video_between(double phase) {
    int made = host_gfx_between(phase);
    ilog_line(made ? 'B' : 'F', phase);
#ifdef PORT_HAVE_SDL
    if (glctx) {
        int dw, dh;
        SDL_GL_GetDrawableSize(win, &dw, &dh);
#ifdef PORT_HAVE_GL
        if (made)
            gl_twin_present(dw, dh);
        else
#endif
            host_vi_show(dw, dh);
        SDL_GL_SwapWindow(win);
    }
#endif
}

/* the window's events and the live pads' state (each retrace, and while
   a netplay match waits for a peer: netmatch.c) */
void host_video_events(void) {
#ifdef PORT_HAVE_SDL
    if (!win)
        return;
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_QUIT)
            quit = 1;
        else if (e.type == SDL_CONTROLLERDEVICEADDED) {
            for (int i = 0; i < 4; i++)
                if (!pads[i]) {
                    pads[i] = SDL_GameControllerOpen(e.cdevice.which);
                    break;
                }
        } else if (ev_hook && ev_hook(&e))
            continue;
        else if (e.type == SDL_KEYDOWN && e.key.keysym.scancode == SDL_SCANCODE_ESCAPE)
            quit = 1;
        else if (e.type == SDL_KEYDOWN && e.key.keysym.scancode == SDL_SCANCODE_F3 && !e.key.repeat &&
                 host_netplay_active)
            host_video_overlay_on = !host_video_overlay_on;   /* (the match's overlay: netscreen.c) */
        else if (e.type == SDL_KEYDOWN && e.key.keysym.scancode == SDL_SCANCODE_F9 && !e.key.repeat)
            host_reset_button();        /* the console's reset button (main.c) */
    }
    keyboard();
#endif
}

void host_video_frame(void) {
    if (!clocked)
        ilog_line('R', 0);
    host_vi_frame();
    if (host_screenshot_prefix && host_screenshot_every && host_vi_count % host_screenshot_every == 0) {
        char path[1024];
        snprintf(path, sizeof path, "%s_%05u.bmp", host_screenshot_prefix, host_vi_count);
        host_frame_shot(path);
    }
#ifdef PORT_HAVE_SDL
    if (!win)
        return;
    host_video_events();
    /* a frame not drawn (played again by a rollback, caught up in a match,
       PORT_NO_DRAW): its framebuffer is the last drawn one's, so the window
       keeps showing that, and the VI's filter isn't run for nothing (on
       the page with soft's VI, 3 ms a frame: an 8-frame rollback's 25) */
    if (host_gfx_no_draw > 0)
        return;
    if (glctx) {
        int dw, dh;
        SDL_GL_GetDrawableSize(win, &dw, &dh);
        /* (--aspect window follows it: gfx_gl.c, at the next retrace) */
        host_gfx_win_w = dw;
        host_gfx_win_h = dh;
        if (!clocked) {
            host_vi_show(dw, dh);
            overlay_gl(dw, dh);
            retrace_shot();
            SDL_GL_SwapWindow(win);
        }
        return;
    }
    /* the picture at 4:3, whatever its pixels */
    int w, h;
    const uint32_t *px = host_vi_picture(&w, &h);
    if (!tex || w != tex_w || h != tex_h) {
        if (tex)
            SDL_DestroyTexture(tex);
        tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, w, h);
        tex_w = w;
        tex_h = h;
    }
    SDL_UpdateTexture(tex, NULL, px, w * 4);
    SDL_RenderClear(ren);
    SDL_RenderCopy(ren, tex, NULL, NULL);
    overlay_sdl();
    retrace_shot();
    SDL_RenderPresent(ren);
#endif
}

void host_video_shutdown(void) {
#ifdef PORT_HAVE_SDL
    if (win) {
        if (glctx)
            SDL_GL_DeleteContext(glctx);
        SDL_DestroyWindow(win);
        SDL_Quit();
    }
#endif
}
