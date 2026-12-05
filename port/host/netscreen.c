/*
 * The netplay screens of a native window (docs/NETPLAY.md, "The lobby";
 * docs/PORT.md, "Netplay"): the lobby screen, drawn by the port instead of
 * the game's picture before the boot, and the match's overlay (overlay=1,
 * or F3), a box of text over the picture.  Both are pictures of the port's
 * own (XRGB, a font of our own: 5x7, drawn by hand for Fuse64, ASCII 32 to
 * 126), shown by video.c in the window whatever the renderer (soft's and
 * hle-sw's SDL renderer, gl's and gl-fast's window context: gfx_gl.c's
 * gfx_gl_picture), scaled to the window's height at 4:3.
 *
 * The lobby screen takes the window's keys and game controllers (video.c
 * hands it each event first) and says what they choose through
 * fuse64_lobby (netlobby.c), as the page's panel and the terminal's words
 * do:
 *   arrows / d-pad / left stick   move between the choices
 *   Enter, Space, X / A           choose (a slot, ready, start, copy, leave)
 *   1-4, 0 (any), W (watch)       play as
 *   R / Y                         ready or not
 *   S / Start                     the host: start (Start, not the host: ready)
 *   C / Back                      the room's code to the clipboard
 *   Escape                        leave (the window's quit, as before)
 * Headless runs have no window and no screen; the terminal's words work
 * beside it.
 *
 * For the tests: PORT_LOBBY_KEYS="TOKEN ..." pushes window events, one a
 * token at least 150 ms apart: up, down, left, right, ok, ready, start,
 * copy, any, watch, 1-4, esc (keys), pad-a, pad-y, pad-start, pad-back,
 * pad-up, pad-down, pad-left, pad-right (a game controller's buttons),
 * @N (wait until the roster has N entries), +MS (wait MS ms).
 * PORT_LOBBY_SHOT=PREFIX writes the window as presented, PREFIX_NN.bmp,
 * each time the screen's picture changes (60 at most).  PORT_LOBBY_HOLD=MS:
 * how long a refusal stays shown (default 10000; a key ends it).
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "host.h"
#include "netmatch.h"

#if defined(PORT_HAVE_SDL) && !defined(__EMSCRIPTEN__)
#include <SDL.h>
#define SCREEN 1
#endif

/* ---- the font and the pictures ------------------------------------------------------------ */

static const uint8_t font[95][7] = {
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00}, {0x04,0x04,0x04,0x04,0x04,0x00,0x04}, {0x0A,0x0A,0x00,0x00,0x00,0x00,0x00}, {0x0A,0x0A,0x1F,0x0A,0x1F,0x0A,0x0A}, {0x04,0x0F,0x14,0x0E,0x05,0x1E,0x04}, {0x18,0x19,0x02,0x04,0x08,0x13,0x03},
    {0x0C,0x12,0x14,0x08,0x15,0x12,0x0D}, {0x04,0x04,0x00,0x00,0x00,0x00,0x00}, {0x02,0x04,0x08,0x08,0x08,0x04,0x02}, {0x08,0x04,0x02,0x02,0x02,0x04,0x08}, {0x00,0x04,0x15,0x0E,0x15,0x04,0x00}, {0x00,0x04,0x04,0x1F,0x04,0x04,0x00},
    {0x00,0x00,0x00,0x00,0x0C,0x04,0x08}, {0x00,0x00,0x00,0x1F,0x00,0x00,0x00}, {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C}, {0x00,0x01,0x02,0x04,0x08,0x10,0x00}, {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}, {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E},
    {0x0E,0x11,0x01,0x02,0x04,0x08,0x1F}, {0x1F,0x02,0x04,0x02,0x01,0x11,0x0E}, {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}, {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E}, {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}, {0x1F,0x01,0x02,0x04,0x08,0x08,0x08},
    {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}, {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C}, {0x00,0x0C,0x0C,0x00,0x0C,0x0C,0x00}, {0x00,0x0C,0x0C,0x00,0x0C,0x04,0x08}, {0x02,0x04,0x08,0x10,0x08,0x04,0x02}, {0x00,0x00,0x1F,0x00,0x1F,0x00,0x00},
    {0x08,0x04,0x02,0x01,0x02,0x04,0x08}, {0x0E,0x11,0x01,0x02,0x04,0x00,0x04}, {0x0E,0x11,0x01,0x0D,0x15,0x15,0x0E}, {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11}, {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E}, {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E},
    {0x1C,0x12,0x11,0x11,0x11,0x12,0x1C}, {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F}, {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10}, {0x0E,0x11,0x10,0x17,0x11,0x11,0x0F}, {0x11,0x11,0x11,0x1F,0x11,0x11,0x11}, {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E},
    {0x07,0x02,0x02,0x02,0x02,0x12,0x0C}, {0x11,0x12,0x14,0x18,0x14,0x12,0x11}, {0x10,0x10,0x10,0x10,0x10,0x10,0x1F}, {0x11,0x1B,0x15,0x15,0x11,0x11,0x11}, {0x11,0x11,0x19,0x15,0x13,0x11,0x11}, {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E},
    {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10}, {0x0E,0x11,0x11,0x11,0x15,0x12,0x0D}, {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11}, {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E}, {0x1F,0x04,0x04,0x04,0x04,0x04,0x04}, {0x11,0x11,0x11,0x11,0x11,0x11,0x0E},
    {0x11,0x11,0x11,0x11,0x11,0x0A,0x04}, {0x11,0x11,0x11,0x15,0x15,0x15,0x0A}, {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11}, {0x11,0x11,0x0A,0x04,0x04,0x04,0x04}, {0x1F,0x01,0x02,0x04,0x08,0x10,0x1F}, {0x0E,0x08,0x08,0x08,0x08,0x08,0x0E},
    {0x00,0x10,0x08,0x04,0x02,0x01,0x00}, {0x0E,0x02,0x02,0x02,0x02,0x02,0x0E}, {0x04,0x0A,0x11,0x00,0x00,0x00,0x00}, {0x00,0x00,0x00,0x00,0x00,0x00,0x1F}, {0x08,0x04,0x00,0x00,0x00,0x00,0x00}, {0x00,0x00,0x0E,0x01,0x0F,0x11,0x0F},
    {0x10,0x10,0x16,0x19,0x11,0x11,0x1E}, {0x00,0x00,0x0E,0x10,0x10,0x11,0x0E}, {0x01,0x01,0x0D,0x13,0x11,0x11,0x0F}, {0x00,0x00,0x0E,0x11,0x1F,0x10,0x0E}, {0x06,0x09,0x08,0x1C,0x08,0x08,0x08}, {0x00,0x0F,0x11,0x11,0x0F,0x01,0x0E},
    {0x10,0x10,0x16,0x19,0x11,0x11,0x11}, {0x04,0x00,0x0C,0x04,0x04,0x04,0x0E}, {0x02,0x00,0x06,0x02,0x02,0x12,0x0C}, {0x10,0x10,0x12,0x14,0x18,0x14,0x12}, {0x0C,0x04,0x04,0x04,0x04,0x04,0x0E}, {0x00,0x00,0x1A,0x15,0x15,0x11,0x11},
    {0x00,0x00,0x16,0x19,0x11,0x11,0x11}, {0x00,0x00,0x0E,0x11,0x11,0x11,0x0E}, {0x00,0x00,0x1E,0x11,0x1E,0x10,0x10}, {0x00,0x00,0x0D,0x13,0x0F,0x01,0x01}, {0x00,0x00,0x16,0x19,0x10,0x10,0x10}, {0x00,0x00,0x0E,0x10,0x0E,0x01,0x1E},
    {0x08,0x08,0x1C,0x08,0x08,0x09,0x06}, {0x00,0x00,0x11,0x11,0x11,0x13,0x0D}, {0x00,0x00,0x11,0x11,0x11,0x0A,0x04}, {0x00,0x00,0x11,0x11,0x15,0x15,0x0A}, {0x00,0x00,0x11,0x0A,0x04,0x0A,0x11}, {0x00,0x00,0x11,0x11,0x0F,0x01,0x0E},
    {0x00,0x00,0x1F,0x02,0x04,0x08,0x1F}, {0x02,0x04,0x04,0x08,0x04,0x04,0x02}, {0x04,0x04,0x04,0x04,0x04,0x04,0x04}, {0x08,0x04,0x04,0x02,0x04,0x04,0x08}, {0x00,0x00,0x08,0x15,0x02,0x00,0x00},
};

typedef struct {
    uint32_t *px;
    int w, h;
} Pic;

static void fill(Pic *p, int x, int y, int w, int h, uint32_t c) {
    for (int j = y < 0 ? 0 : y; j < y + h && j < p->h; j++)
        for (int i = x < 0 ? 0 : x; i < x + w && i < p->w; i++)
            p->px[(size_t)j * p->w + i] = c;
}

/* text at x, y (its top left), its pixels s by s, at most max characters
   (longer: cut, "..."); its width */
static int text(Pic *p, int x, int y, int s, uint32_t c, const char *str, int max) {
    int n = (int)strlen(str), x0 = x;
    for (int k = 0; k < n && k < max; k++) {
        int ch = (unsigned char)str[k];
        if (n > max && k >= max - 3)
            ch = '.';
        if (ch < 32 || ch > 126)
            ch = '?';
        for (int row = 0; row < 7; row++)
            for (int col = 0; col < 5; col++)
                if (font[ch - 32][row] >> (4 - col) & 1)
                    fill(p, x + col * s, y + row * s, s, s, c);
        x += 6 * s;
    }
    return x - x0;
}

/* ---- the match's overlay ------------------------------------------------------------------ */

#define OV_COLS 48
#define OV_LINES 4
static uint32_t ov_px[(OV_COLS * 6 + 4) * (OV_LINES * 9 + 3)];

void nm_overlay(const char *const *lines, int n) {
    int cols = 0;
    Pic p;
    if (n > OV_LINES)
        n = OV_LINES;
    for (int i = 0; i < n; i++)
        cols = (int)strlen(lines[i]) > cols ? (int)strlen(lines[i]) : cols;
    cols = cols > OV_COLS ? OV_COLS : cols;
    p.px = ov_px;
    p.w = cols * 6 + 4;
    p.h = n * 9 + 3;
    fill(&p, 0, 0, p.w, p.h, 0x101828);
    for (int i = 0; i < n; i++)
        text(&p, 2, 2 + i * 9, 1, i ? 0xE0E0E0 : 0xFFD040, lines[i], OV_COLS);
    host_video_overlay(n ? ov_px : NULL, p.w, p.h);
}

/* ---- the lobby screen --------------------------------------------------------------------- */

#ifdef SCREEN

#define LW 640
#define LH 480
#define C_BG 0x101828
#define C_PANEL 0x1C2A44
#define C_FOCUS 0x3050A0
#define C_TITLE 0xFFD040
#define C_TEXT 0xE8E8E8
#define C_DIM 0x8090A0
#define C_GOOD 0x60E060
#define C_BAD 0xFF7060

enum { K_UP = 1, K_DOWN, K_LEFT, K_RIGHT, K_OK, K_READY, K_START, K_PADSTART, K_COPY, K_ANY, K_WATCH, K_SLOT };
enum { M_PLAY, M_READY, M_START, M_COPY, M_LEAVE, M_N };

static uint32_t lpx[LW * LH];
static int active, keys[32], nkeys, focus, cursor = -1, axis_x, axis_y, left, shots;
static char status[256], room_copied;
static int status_kind, holding;
static uint32_t last_hash;
static double last_draw, next_token;
static const char *script, *shot_prefix;

static void key(int k) {
    if (nkeys < (int)(sizeof keys / sizeof keys[0]))
        keys[nkeys++] = k;
}

/* each window event first (video.c): the lobby's keys taken */
static int hook(const void *ev) {
    const SDL_Event *e = ev;
    if (holding && (e->type == SDL_KEYDOWN || e->type == SDL_CONTROLLERBUTTONDOWN)) {
        key(K_OK);
        return 1;
    }
    if (e->type == SDL_KEYDOWN) {
        SDL_Scancode s = e->key.keysym.scancode;
        if (s == SDL_SCANCODE_UP) key(K_UP);
        else if (s == SDL_SCANCODE_DOWN) key(K_DOWN);
        else if (s == SDL_SCANCODE_LEFT) key(K_LEFT);
        else if (s == SDL_SCANCODE_RIGHT) key(K_RIGHT);
        else if (e->key.repeat) return 1;
        else if (s == SDL_SCANCODE_RETURN || s == SDL_SCANCODE_KP_ENTER || s == SDL_SCANCODE_SPACE ||
                 s == SDL_SCANCODE_X) key(K_OK);
        else if (s == SDL_SCANCODE_R) key(K_READY);
        else if (s == SDL_SCANCODE_S) key(K_START);
        else if (s == SDL_SCANCODE_C) key(K_COPY);
        else if (s == SDL_SCANCODE_0) key(K_ANY);
        else if (s == SDL_SCANCODE_W) key(K_WATCH);
        else if (s >= SDL_SCANCODE_1 && s <= SDL_SCANCODE_4) key(K_SLOT + (s - SDL_SCANCODE_1));
        else return 0;      /* (Escape: the window's quit) */
        return 1;
    }
    if (e->type == SDL_CONTROLLERBUTTONDOWN) {
        switch (e->cbutton.button) {
        case SDL_CONTROLLER_BUTTON_DPAD_UP: key(K_UP); break;
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN: key(K_DOWN); break;
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT: key(K_LEFT); break;
        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: key(K_RIGHT); break;
        case SDL_CONTROLLER_BUTTON_A: key(K_OK); break;
        case SDL_CONTROLLER_BUTTON_Y: key(K_READY); break;
        case SDL_CONTROLLER_BUTTON_START: key(K_PADSTART); break;
        case SDL_CONTROLLER_BUTTON_BACK: key(K_COPY); break;
        default: break;
        }
        return 1;
    }
    if (e->type == SDL_CONTROLLERAXISMOTION) {
        int v = e->caxis.value, d = v > 16000 ? 1 : v < -16000 ? -1 : 0;
        if (e->caxis.axis == SDL_CONTROLLER_AXIS_LEFTX) {
            if (d && d != axis_x)
                key(d > 0 ? K_RIGHT : K_LEFT);
            axis_x = d;
        } else if (e->caxis.axis == SDL_CONTROLLER_AXIS_LEFTY) {
            if (d && d != axis_y)
                key(d > 0 ? K_DOWN : K_UP);
            axis_y = d;
        }
        return 1;
    }
    return 0;
}

void nm_screen_status(int kind, const char *fmt, ...) {
    va_list ap;
    if (!active)
        return;
    va_start(ap, fmt);
    vsnprintf(status, sizeof status, fmt, ap);
    va_end(ap);
    status_kind = kind;
    last_draw = 0;
}

int nm_screen_begin(void) {
    const char *e;
    if (!host_video_window() || !nm_opt.screen)
        return 0;
    active = 1;
    nkeys = 0;
    focus = M_PLAY;
    cursor = -1;
    script = getenv("PORT_LOBBY_KEYS");
    shot_prefix = (e = getenv("PORT_LOBBY_SHOT")) && *e ? e : NULL;
    host_video_hook(hook);
    nm_screen_status(0, "connecting to the signaling server...");
    host_log("netplay: the lobby screen (arrows or the d-pad, Enter or A to choose, R/Y ready, %sC copies the "
             "room's code, Escape leaves)\n", nm_opt.host ? "S/Start starts, " : "");
    return 1;
}

/* the play-as choices: any, 1-4, watch */
static const int wishes[6] = { NM_ANY, 0, 1, 2, 3, NM_WATCH };
static const char *const wish_name[6] = { "Any", "1", "2", "3", "4", "Watch" };

static int wish_index(int want) {
    for (int i = 0; i < 6; i++)
        if (wishes[i] == want)
            return i;
    return 0;
}

static void draw(const NmLobbyView *v) {
    Pic p = { lpx, LW, LH };
    char line[128];
    int y, x;
    const NmRoster *r = v->roster;
    fill(&p, 0, 0, LW, LH, C_BG);
    text(&p, 20, 12, 3, C_TITLE, "FUSE64 ONLINE LOBBY", 34);
    /* the room's code, large */
    text(&p, 20, 52, 2, C_DIM, "Room code", 20);
    text(&p, 150, 44, 4, C_TITLE, nm_opt.room, 18);
    text(&p, 20, 80, 1, C_DIM, room_copied ? "(copied to the clipboard)" : "(C or Back: copy it)", 60);
    snprintf(line, sizeof line, "server %s", nm_opt.url);
    text(&p, 260, 80, 1, C_DIM, line, 62);
    /* the roster */
    fill(&p, 16, 96, LW - 32, 184, C_PANEL);
    text(&p, 24, 102, 2, C_DIM, "PLAYER  NAME", 30);
    text(&p, 476, 102, 2, C_DIM, "READY", 10);
    y = 124;
    if (!v->joined)
        text(&p, 24, y, 2, C_DIM, v->self[0] ? "waiting for the host's roster..." : "joining the room...", 50);
    /* (the players in their slots' order, then the spectators, then those waiting) */
    int order[NM_MAX_ENTRIES], no = 0;
    for (int pass = 0; r && pass < NS_MAXP + 2; pass++)
        for (int i = 0; i < r->n; i++)
            if (r->e[i].slot == (pass < NS_MAXP ? pass : pass == NS_MAXP ? NM_WATCH : NM_WAIT))
                order[no++] = i;
    for (int k = 0; r && v->joined && k < no && k < 8; k++, y += 18) {
        const NmEntry *e = &r->e[order[k]];
        int me = !strcmp(e->id, v->self);
        char who[16], nm[NM_NAME + 12];
        if (e->slot < NS_MAXP)
            snprintf(who, sizeof who, "%d", e->slot + 1);
        else
            snprintf(who, sizeof who, "%s", e->slot == NM_WATCH ? "watch" : "wait");
        snprintf(nm, sizeof nm, "%.16s", e->name[0] ? e->name : e->id);
        if (!e->name[0] && strlen(e->id) > 8)
            nm[8] = 0;
        snprintf(line, sizeof line, "%s%s%s", nm, e->host ? " (host)" : "", me ? " (you)" : "");
        if (me)
            fill(&p, 18, y - 2, LW - 36, 18, 0x26385A);
        text(&p, 24, y, 2, e->slot < NS_MAXP ? C_TEXT : C_DIM, who, 6);
        text(&p, 120, y, 2, me ? C_TITLE : C_TEXT, line, 29);
        if (e->slot < NS_MAXP)
            text(&p, 476, y, 2, e->ready ? C_GOOD : C_BAD, e->ready ? "ready" : "not yet", 10);
    }
    if (r && v->joined && r->n > 8) {
        snprintf(line, sizeof line, "and %d more", r->n - 8);
        text(&p, 24, y, 2, C_DIM, line, 30);
    }
    /* the choices */
    y = 292;
    for (int m = 0; m < M_N; m++) {
        int dim = m == M_START && !v->can_start;
        if (m == M_START && !v->host)
            continue;
        if (m)
            y += 22;
        if (m == focus)
            fill(&p, 16, y - 3, LW - 32, 20, C_FOCUS);
        text(&p, 24, y, 2, m == focus ? C_TITLE : C_DIM, m == focus ? ">" : " ", 1);
        switch (m) {
        case M_PLAY:
            text(&p, 44, y, 2, C_TEXT, "Play as", 10);
            x = 160;
            for (int i = 0; i < 6; i++) {
                int sel = wishes[i] == v->want, cur = focus == M_PLAY && i == cursor;
                int w = (int)strlen(wish_name[i]) * 12 + 8;
                if (cur)
                    fill(&p, x - 4, y - 3, w, 20, 0x5070C0);
                if (sel) {
                    fill(&p, x - 4, y + 15, w, 2, C_GOOD);
                }
                text(&p, x, y, 2, sel ? C_GOOD : C_TEXT, wish_name[i], 8);
                x += w + 10;
            }
            break;
        case M_READY:
            text(&p, 44, y, 2, C_TEXT, "Ready", 10);
            text(&p, 160, y, 2, v->ready ? C_GOOD : C_BAD, v->ready ? "yes" : "no", 10);
            break;
        case M_START:
            text(&p, 44, y, 2, dim ? C_DIM : C_TEXT,
                 dim ? "Start the match (once every player is ready)" : "Start the match", 50);
            break;
        case M_COPY:
            text(&p, 44, y, 2, C_TEXT, "Copy the room's code", 30);
            break;
        case M_LEAVE:
            text(&p, 44, y, 2, C_TEXT, "Leave", 10);
            break;
        }
    }
    /* the status: two lines of 50 */
    {
        uint32_t c = status_kind == 2 ? C_BAD : status_kind == 1 ? C_GOOD : C_TEXT;
        size_t n = strlen(status);
        int cut = n > 50 ? 50 : (int)n;
        if (n > 50)
            for (int k = 50; k > 30; k--)
                if (status[k] == ' ') {
                    cut = k;
                    break;
                }
        snprintf(line, sizeof line, "%.*s", cut, status);
        text(&p, 20, 414, 2, c, line, 51);
        if (n > (size_t)cut)
            text(&p, 20, 432, 2, c, status + cut + (status[cut] == ' '), 51);
    }
    text(&p, 20, 458, 1, C_DIM, holding ? "Any key or button closes this" : v->host ? "Arrows/d-pad move  Enter/A choose  R/Y ready  S/Start start  C copy  Esc leave"
                                        : "Arrows/d-pad move  Enter/A choose  R/Y or Start ready  C copy  Esc leave", 100);
}

static void present(const NmLobbyView *v) {
    char path[1100];
    uint32_t h = 2166136261u;
    draw(v);
    for (size_t i = 0; i < sizeof lpx / sizeof lpx[0]; i++)
        h = (h ^ lpx[i]) * 16777619u;
    if (shot_prefix && h != last_hash && shots < 60) {
        snprintf(path, sizeof path, "%s_%02d.bmp", shot_prefix, shots++);
        host_video_picture(lpx, LW, LH, path);
        host_log("netplay: the lobby screen: %s\n", path);
    } else
        host_video_picture(lpx, LW, LH, NULL);
    last_hash = h;
    last_draw = nm_now_ms();
}

/* PORT_LOBBY_KEYS: the next token's events, when it is due */
static void run_script(const NmLobbyView *v) {
    static const struct { const char *n; int sc, pad; } names[] = {
        { "up", SDL_SCANCODE_UP, -1 }, { "down", SDL_SCANCODE_DOWN, -1 }, { "left", SDL_SCANCODE_LEFT, -1 },
        { "right", SDL_SCANCODE_RIGHT, -1 }, { "ok", SDL_SCANCODE_RETURN, -1 }, { "ready", SDL_SCANCODE_R, -1 },
        { "start", SDL_SCANCODE_S, -1 }, { "copy", SDL_SCANCODE_C, -1 }, { "any", SDL_SCANCODE_0, -1 },
        { "watch", SDL_SCANCODE_W, -1 }, { "1", SDL_SCANCODE_1, -1 }, { "2", SDL_SCANCODE_2, -1 },
        { "3", SDL_SCANCODE_3, -1 }, { "4", SDL_SCANCODE_4, -1 }, { "esc", SDL_SCANCODE_ESCAPE, -1 },
        { "pad-a", 0, SDL_CONTROLLER_BUTTON_A }, { "pad-y", 0, SDL_CONTROLLER_BUTTON_Y },
        { "pad-start", 0, SDL_CONTROLLER_BUTTON_START }, { "pad-back", 0, SDL_CONTROLLER_BUTTON_BACK },
        { "pad-up", 0, SDL_CONTROLLER_BUTTON_DPAD_UP }, { "pad-down", 0, SDL_CONTROLLER_BUTTON_DPAD_DOWN },
        { "pad-left", 0, SDL_CONTROLLER_BUTTON_DPAD_LEFT }, { "pad-right", 0, SDL_CONTROLLER_BUTTON_DPAD_RIGHT },
    };
    char tok[32];
    size_t n;
    double now = nm_now_ms();
    if (!script || now < next_token)
        return;
    script += strspn(script, " ,");
    if (!*script) {
        script = NULL;
        return;
    }
    n = strcspn(script, " ,");
    snprintf(tok, sizeof tok, "%.*s", (int)(n < sizeof tok ? n : sizeof tok - 1), script);
    if (tok[0] == '@') {
        if (!v->joined || !v->roster || v->roster->n < atoi(tok + 1))
            return;
    } else if (tok[0] == '+') {
        if (!next_token || now < next_token + atof(tok + 1)) {
            if (!next_token)
                next_token = now - 150;
            return;
        }
    } else {
        unsigned i;
        SDL_Event e;
        for (i = 0; i < sizeof names / sizeof names[0] && strcmp(names[i].n, tok); i++)
            ;
        if (i == sizeof names / sizeof names[0])
            host_fatal("PORT_LOBBY_KEYS: no key \"%s\"", tok);
        memset(&e, 0, sizeof e);
        if (names[i].pad < 0) {
            e.type = SDL_KEYDOWN;
            e.key.state = SDL_PRESSED;
            e.key.keysym.scancode = (SDL_Scancode)names[i].sc;
            e.key.keysym.sym = SDL_GetKeyFromScancode((SDL_Scancode)names[i].sc);
        } else {
            e.type = SDL_CONTROLLERBUTTONDOWN;
            e.cbutton.state = SDL_PRESSED;
            e.cbutton.button = (uint8_t)names[i].pad;
        }
        SDL_PushEvent(&e);
    }
    script += n;
    next_token = now + 150;
}

int nm_screen_tick(const NmLobbyView *v) {
    int changed = 0;
    if (!active)
        return 0;
    run_script(v);
    if (cursor < 0)
        cursor = wish_index(v->want);
    for (int i = 0; i < nkeys; i++) {
        int k = keys[i];
        changed = 1;
        if (k == K_PADSTART)
            k = v->host ? K_START : K_READY;
        switch (k) {
        case K_UP:
        case K_DOWN:
            do
                focus = (focus + (k == K_DOWN ? 1 : M_N - 1)) % M_N;
            while (focus == M_START && !v->host);
            break;
        case K_LEFT:
        case K_RIGHT:
            if (focus == M_PLAY)
                cursor = (cursor + (k == K_RIGHT ? 1 : 5)) % 6;
            else if (focus == M_READY)
                fuse64_lobby(1, !v->ready);
            break;
        case K_OK:
            if (focus == M_PLAY)
                fuse64_lobby(0, wishes[cursor]);
            else if (focus == M_READY)
                fuse64_lobby(1, !v->ready);
            else if (focus == M_START)
                fuse64_lobby(2, 0);
            else if (focus == M_COPY)
                k = K_COPY;
            else if (focus == M_LEAVE)
                left = 1;
            break;
        case K_READY:
            fuse64_lobby(1, !v->ready);
            break;
        case K_START:
            if (v->host)
                fuse64_lobby(2, 0);
            break;
        case K_ANY:
            cursor = 0;
            fuse64_lobby(0, NM_ANY);
            break;
        case K_WATCH:
            cursor = 5;
            fuse64_lobby(0, NM_WATCH);
            break;
        default:
            if (k >= K_SLOT && k < K_SLOT + NS_MAXP) {
                cursor = 1 + k - K_SLOT;
                fuse64_lobby(0, k - K_SLOT);
            }
            break;
        }
        if (k == K_COPY) {
            host_video_clipboard(nm_opt.room);
            room_copied = 1;
            nm_screen_status(1, "the room's code %s is on the clipboard", nm_opt.room);
        }
    }
    nkeys = 0;
    if (left) {
        host_log("netplay: left the lobby (the lobby screen's Leave)\n");
        return 1;
    }
    if (changed || nm_now_ms() - last_draw >= 50)
        present(v);
    return 0;
}

void nm_screen_end(int st, const NmLobbyView *v) {
    double until;
    const char *e;
    if (!active)
        return;
    if (st && !left && !host_quit_requested()) {
        /* (a refusal, the host gone: shown until a key, or a while) */
        e = getenv("PORT_LOBBY_HOLD");
        until = nm_now_ms() + (e ? atof(e) : 10000);
        if (status_kind != 2)
            nm_screen_status(2, "no match");
        nkeys = 0;
        holding = 1;
        present(v);
        while (nm_now_ms() < until && !nkeys && !host_quit_requested()) {
            host_video_events();
            if (nm_now_ms() - last_draw >= 100)
                present(v);
            nm_sleep_ms(10);
        }
    } else if (!st) {
        nm_screen_status(1, "the match is starting");
        present(v);
    }
    host_video_hook(NULL);
    active = 0;
}

#else

int nm_screen_begin(void) { return 0; }
int nm_screen_tick(const NmLobbyView *v) { (void)v; return 0; }
void nm_screen_status(int kind, const char *fmt, ...) { (void)kind, (void)fmt; }
void nm_screen_end(int st, const NmLobbyView *v) { (void)st, (void)v; }

#endif
