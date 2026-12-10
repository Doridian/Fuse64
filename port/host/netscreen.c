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
 * Before it, with no room= given (--online), its form (nm_form), the
 * page's Online match form: the room's code, New room, the server, a
 * name; Host, Join or Watch.  Keys type (SDL_TEXTINPUT), Tab and the
 * arrows move, Enter goes on, Backspace, Ctrl+V pastes; a controller's A
 * on a field opens an on-screen keyboard (d-pad, A types, B deletes,
 * Start closes it), Start elsewhere goes.  The last room, server and name
 * are kept in netplay.txt (the player's data directory, or --save-dir).
 *
 * For the tests: PORT_LOBBY_KEYS="TOKEN ..." pushes window events, one a
 * token at least 150 ms apart, the form's and then the lobby's: up, down,
 * left, right, ok, ready, start, copy, any, watch, 1-4, esc, tab, bksp
 * (keys), pad-a, pad-b, pad-y, pad-start, pad-back, pad-up, pad-down,
 * pad-left, pad-right (a game controller's buttons), text:ABC (typed),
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

enum { K_UP = 1, K_DOWN, K_LEFT, K_RIGHT, K_OK, K_READY, K_START, K_PADSTART, K_COPY, K_ANY, K_WATCH, K_SLOT,
       K_PADA = K_SLOT + 4, K_BKSP, K_PASTE, K_ESC, K_CHAR = 256 /* + the character (the form) */ };
enum { M_PLAY, M_READY, M_START, M_COPY, M_LEAVE, M_N };

static uint32_t lpx[LW * LH];
static int active, keys[128], nkeys, focus, cursor = -1, axis_x, axis_y, left, shots;
static char status[256], room_copied;
static int status_kind, holding;
static uint32_t last_hash;
static double last_draw, next_token;
static const char *script, *shot_prefix;
static int script_read;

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

/* PORT_LOBBY_KEYS and PORT_LOBBY_SHOT, once: the form's keys and then the lobby's, one script */
static void script_init(void) {
    const char *e;
    if (script_read)
        return;
    script_read = 1;
    script = getenv("PORT_LOBBY_KEYS");
    shot_prefix = (e = getenv("PORT_LOBBY_SHOT")) && *e ? e : NULL;
}

int nm_screen_begin(void) {
    if (!host_video_window() || !nm_opt.screen)
        return 0;
    active = 1;
    nkeys = 0;
    focus = M_PLAY;
    cursor = -1;
    left = holding = room_copied = 0;
    script_init();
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

/* the status: two lines of 50 */
static void draw_status(Pic *p) {
    char line[64];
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
    text(p, 20, 414, 2, c, line, 51);
    if (n > (size_t)cut)
        text(p, 20, 432, 2, c, status + cut + (status[cut] == ' '), 51);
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
    draw_status(&p);
    text(&p, 20, 458, 1, C_DIM, holding ? "Any key or button closes this" : v->host ? "Arrows/d-pad move  Enter/A choose  R/Y ready  S/Start start  C copy  Esc leave"
                                        : "Arrows/d-pad move  Enter/A choose  R/Y or Start ready  C copy  Esc leave", 100);
}

/* the picture drawn (lpx) to the window, PORT_LOBBY_SHOT's file when it changed */
static void present_pic(void) {
    char path[1100];
    uint32_t h = 2166136261u;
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

static void present(const NmLobbyView *v) {
    draw(v);
    present_pic();
}

static int form_hook(const void *ev);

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
        { "tab", SDL_SCANCODE_TAB, -1 }, { "bksp", SDL_SCANCODE_BACKSPACE, -1 },
        { "pad-b", 0, SDL_CONTROLLER_BUTTON_B },
    };
    char tok[160];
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
        if (!v || !v->joined || !v->roster || v->roster->n < atoi(tok + 1))
            return;
    } else if (tok[0] == '+') {
        if (!next_token || now < next_token + atof(tok + 1)) {
            if (!next_token)
                next_token = now - 150;
            return;
        }
    } else if (!strncmp(tok, "text:", 5)) {
        /* (text typed: the form's fields; it can't hold a space or a comma.  Handed to the
           form's hook as the window's event, not pushed: sdl2-compat's SDL_PushEvent crashes
           on an SDL_TEXTINPUT) */
        for (const char *t = tok + 5; *t;) {
            SDL_Event e;
            memset(&e, 0, sizeof e);
            e.type = SDL_TEXTINPUT;
            snprintf(e.text.text, sizeof e.text.text, "%s", t);
            t += strlen(e.text.text);
            form_hook(&e);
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
        nm_screen_status(0, "left the room %s", nm_opt.room);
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


/* ---- the form before the lobby ------------------------------------------------------------ */

/* (no room= on the command line, a window: the page's "Online match" form
   natively; netmatch.c's host_netmatch_init comes back to it when the
   lobby is left or refuses) */

enum { F_ROOM, F_NEW, F_SERVER, F_NAME, F_GO, F_QUIT, F_N };
enum { GO_HOST, GO_JOIN, GO_WATCH };
static const char *const go_name[3] = { "Host", "Join", "Watch" };
/* the on-screen keyboard (a controller's way to type): '\b' deletes, '\n' closes it */
static const char *const kb_rows[6] = { "ABCDEFGHIJKLM", "NOPQRSTUVWXYZ", "abcdefghijklm", "nopqrstuvwxyz",
                                        "0123456789-_.", ":/ \b\n" };
static char f_room[65], f_server[sizeof nm_opt.server], f_name[NM_NAME + 1];
static int f_focus, f_go = 1, f_kb, f_kx, f_ky, f_want0 = NM_ANY, f_loaded;

int nm_form_able(void) {
    return host_video_window();
}

static char *f_field(int f, size_t *max) {
    *max = f == F_ROOM ? sizeof f_room : f == F_SERVER ? sizeof f_server : f == F_NAME ? sizeof f_name : 0;
    return f == F_ROOM ? f_room : f == F_SERVER ? f_server : f == F_NAME ? f_name : NULL;
}

/* a character a field takes: the room's code letters, digits, - and _; the
   server's no space or comma (SPEC's separator); the name's as netlobby.c
   shows them */
static int f_takes(int f, int c) {
    int alnum = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
    if (f == F_ROOM)
        return alnum || c == '-' || c == '_';
    if (f == F_SERVER)
        return c > ' ' && c <= '~' && c != ',';
    return alnum || c == ' ' || c == '-' || c == '_' || c == '.';
}

static void f_type(int f, int c) {
    size_t max, n;
    char *s = f_field(f, &max);
    if (!s || !f_takes(f, c) || (n = strlen(s)) + 1 >= max)
        return;
    s[n] = (char)c;
    s[n + 1] = 0;
}

static void f_erase(int f) {
    size_t max;
    char *s = f_field(f, &max);
    if (s && *s)
        s[strlen(s) - 1] = 0;
}

/* the player's data directory (romfind.c's: SDL_GetPrefPath), or --save-dir's */
static int settings_path(char *path, size_t n) {
    char *d;
    if (host_save_dir_given)
        return snprintf(path, n, "%s/netplay.txt", host_save_dir) < (int)n;
    if (!(d = SDL_GetPrefPath("", "Fuse64")))
        return 0;
    snprintf(path, n, "%snetplay.txt", d);
    SDL_free(d);
    return 1;
}

static void settings_load(void) {
    char path[1100], line[600];
    FILE *f;
    if (!settings_path(path, sizeof path) || !(f = fopen(path, "r")))
        return;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        /* (only what the command line didn't give; each filtered as typed) */
        int fld = !strncmp(line, "room=", 5) && !f_room[0] ? F_ROOM
                : !strncmp(line, "server=", 7) && !strcmp(f_server, NM_SERVER) ? F_SERVER
                : !strncmp(line, "name=", 5) && !f_name[0] ? F_NAME : -1;
        if (fld < 0)
            continue;
        if (fld == F_SERVER)
            f_server[0] = 0;
        for (const char *t = strchr(line, '=') + 1; *t; t++)
            f_type(fld, (unsigned char)*t);
        if (fld == F_SERVER && !f_server[0])
            snprintf(f_server, sizeof f_server, "%s", NM_SERVER);
    }
    fclose(f);
}

static void settings_save(void) {
    char path[1100];
    FILE *f;
    if (!settings_path(path, sizeof path) || !(f = fopen(path, "w")))
        return;
    fprintf(f, "# Fuse64's online match form (the lobby screen): the last room, server and name\n"
               "room=%s\nserver=%s\nname=%s\n", f_room, f_server, f_name);
    fclose(f);
}

/* each window event first while the form is up */
static int form_hook(const void *ev) {
    const SDL_Event *e = ev;
    if (e->type == SDL_TEXTINPUT) {
        for (const char *t = e->text.text; *t; t++)
            if (*t >= ' ' && *t <= '~')
                key(K_CHAR + *t);
        return 1;
    }
    if (e->type == SDL_KEYDOWN) {
        SDL_Scancode s = e->key.keysym.scancode;
        int mod = e->key.keysym.mod;
        if (s == SDL_SCANCODE_UP) key(K_UP);
        else if (s == SDL_SCANCODE_DOWN) key(K_DOWN);
        else if (s == SDL_SCANCODE_LEFT) key(K_LEFT);
        else if (s == SDL_SCANCODE_RIGHT) key(K_RIGHT);
        else if (s == SDL_SCANCODE_BACKSPACE) key(K_BKSP);
        else if (s == SDL_SCANCODE_TAB) key(mod & KMOD_SHIFT ? K_UP : K_DOWN);
        else if (e->key.repeat) return 1;
        else if (s == SDL_SCANCODE_RETURN || s == SDL_SCANCODE_KP_ENTER) key(K_OK);
        else if (s == SDL_SCANCODE_V && mod & KMOD_CTRL) key(K_PASTE);
        else if (s == SDL_SCANCODE_ESCAPE) {
            if (!f_kb)
                return 0;   /* (the window's quit) */
            key(K_ESC);
        }
        return 1;           /* (the rest: their text, SDL_TEXTINPUT) */
    }
    if (e->type == SDL_CONTROLLERBUTTONDOWN) {
        switch (e->cbutton.button) {
        case SDL_CONTROLLER_BUTTON_DPAD_UP: key(K_UP); break;
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN: key(K_DOWN); break;
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT: key(K_LEFT); break;
        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: key(K_RIGHT); break;
        case SDL_CONTROLLER_BUTTON_A: key(K_PADA); break;
        case SDL_CONTROLLER_BUTTON_B: key(K_BKSP); break;
        case SDL_CONTROLLER_BUTTON_START: key(K_PADSTART); break;
        default: break;
        }
        return 1;
    }
    if (e->type == SDL_CONTROLLERAXISMOTION)
        return hook(ev);    /* (the stick: as the lobby's) */
    return 0;
}

/* a field's box: its text, the end of it when it is longer and focused */
static void draw_field(Pic *p, int y, int f) {
    size_t max, n;
    const char *s = f_field(f, &max);
    char shown[40];
    int foc = f_focus == f, cols = 31;
    fill(p, 230, y - 4, 390, 22, foc ? (f_kb ? C_GOOD : 0x5070C0) : C_PANEL);
    fill(p, 232, y - 2, 386, 18, foc ? 0x26385A : 0x141E30);
    n = strlen(s);
    if (foc && (int)n >= cols)
        snprintf(shown, sizeof shown, "...%s_", s + n - (cols - 4));
    else
        snprintf(shown, sizeof shown, "%.*s%s", cols, s, foc ? "_" : "");
    text(p, 238, y, 2, C_TEXT, shown, foc ? cols + 1 : cols);
}

static void draw_form(void) {
    Pic p = { lpx, LW, LH };
    static const char *const label[F_N] = { "Room code", "New room", "Server", "Your name", "", "Quit" };
    fill(&p, 0, 0, LW, LH, C_BG);
    text(&p, 20, 12, 3, C_TITLE, "FUSE64 ONLINE MATCH", 34);
    text(&p, 20, 42, 1, C_DIM, "Everyone joins the same room of a signaling server; the host starts the match.", 100);
    for (int f = 0; f < F_N; f++) {
        int y = 70 + f * 34, foc = f == f_focus;
        if (foc && (f == F_NEW || f == F_QUIT))
            fill(&p, 16, y - 4, 200, 22, C_FOCUS);
        text(&p, 24, y, 2, foc ? C_TITLE : C_DIM, foc ? ">" : " ", 1);
        if (f == F_GO) {
            int x = 44;
            for (int i = 0; i < 3; i++) {
                int w = (int)strlen(go_name[i]) * 12 + 16, cur = foc && i == f_go;
                if (cur)
                    fill(&p, x - 4, y - 4, w, 22, C_FOCUS);
                else if (i == f_go)
                    fill(&p, x - 4, y + 16, w, 2, C_GOOD);
                text(&p, x + 4, y, 2, cur ? C_TITLE : C_TEXT, go_name[i], 8);
                x += w + 16;
            }
            text(&p, x + 8, y + 4, 1, C_DIM, f_go == GO_HOST ? "(a room of your own: the others join it)"
                                             : f_go == GO_JOIN ? "(a room someone hosts)" : "(a spectator)", 60);
        } else {
            text(&p, 44, y, 2, C_TEXT, label[f], 15);
            if (f == F_ROOM || f == F_SERVER || f == F_NAME)
                draw_field(&p, y, f);
        }
    }
    text(&p, 232, 70 + F_NEW * 34 + 4, 1, C_DIM, "(5 letters and digits made up: give the code to the others)", 70);
    if (f_kb) {
        /* the on-screen keyboard */
        fill(&p, 16, 276, LW - 32, 124, C_PANEL);
        for (int r = 0; r < 6; r++)
            for (int c = 0; kb_rows[r][c]; c++) {
                int ch = (unsigned char)kb_rows[r][c], cur = r == f_ky && c == f_kx, y = 282 + r * 19;
                const char *lab = ch == ' ' ? "Space" : ch == '\b' ? "Del" : ch == '\n' ? "Done" : NULL;
                int x = lab ? 40 + 2 * 44 + (c - 1) * 90 : 40 + c * 44;
                char one[2] = { (char)ch, 0 };
                if (cur)
                    fill(&p, x - 4, y - 3, lab ? (int)strlen(lab) * 12 + 8 : 22, 18, C_FOCUS);
                text(&p, x, y, 2, cur ? C_TITLE : C_TEXT, lab ? lab : one, 6);
            }
    } else
        text(&p, 24, 300, 1, C_DIM, "Type in a field, or A on it: the on-screen keyboard (B deletes, Start closes it).",
             100);
    draw_status(&p);
    text(&p, 20, 458, 1, C_DIM, f_kb ? "D-pad move  A types  B deletes  Start/Esc: the keyboard closes"
                                     : "Arrows/Tab/d-pad move  Enter/A choose  Bksp/B delete  Ctrl+V paste  "
                                       "Start: go  Esc quits", 100);
}

/* the form chosen: checked as the page's npGo, into nm_opt; 0, or -1 not yet */
static int f_submit(void) {
    size_t n;
    const char *host;
    if (!f_room[0] && f_go == GO_HOST) {
        nm_new_code(f_room);
        host_log("netplay: a new room, its code %s\n", f_room);
    }
    if (!f_room[0]) {
        nm_screen_status(2, "The room code: letters, digits, - and _ (New room makes one).");
        f_focus = F_ROOM;
        return -1;
    }
    host = !strncmp(f_server, "ws://", 5) ? f_server + 5 : !strncmp(f_server, "wss://", 6) ? f_server + 6 : NULL;
    if (!host || !*host || *host == '/') {
        nm_screen_status(2, "The signaling server: a ws:// or wss:// address.");
        f_focus = F_SERVER;
        return -1;
    }
    /* (the name: no spaces at its ends) */
    while (f_name[0] == ' ')
        memmove(f_name, f_name + 1, strlen(f_name));
    while ((n = strlen(f_name)) && f_name[n - 1] == ' ')
        f_name[n - 1] = 0;
    snprintf(nm_opt.room, sizeof nm_opt.room, "%s", f_room);
    snprintf(nm_opt.server, sizeof nm_opt.server, "%s", f_server);
    snprintf(nm_opt.name, sizeof nm_opt.name, "%s", f_name);
    nm_opt.host = f_go == GO_HOST;
    nm_opt.watch = f_go == GO_WATCH;
    nm_opt.want = f_go == GO_WATCH ? NM_WATCH : f_want0;
    settings_save();
    host_log("netplay: the form: room %s, server %s, %s%s%s\n", f_room, f_server,
             f_go == GO_HOST ? "hosting" : f_go == GO_JOIN ? "joining" : "joining to watch",
             f_name[0] ? " as " : "", f_name);
    nm_screen_status(0, "Room %s: %s...", f_room, f_go == GO_HOST ? "hosting" : f_go == GO_JOIN ? "joining"
                                                                  : "joining to watch");
    return 0;
}

/* a key of the form's: 0 the form chosen, 1 quit, -1 neither */
static int f_key(int k) {
    int text_row = f_focus == F_ROOM || f_focus == F_SERVER || f_focus == F_NAME;
    if (f_kb) {
        int c, w;
        switch (k) {
        case K_UP:
        case K_DOWN:
            f_ky = (f_ky + (k == K_DOWN ? 1 : 5)) % 6;
            if (f_kx >= (int)strlen(kb_rows[f_ky]))
                f_kx = (int)strlen(kb_rows[f_ky]) - 1;
            break;
        case K_LEFT:
        case K_RIGHT:
            w = (int)strlen(kb_rows[f_ky]);
            f_kx = (f_kx + (k == K_RIGHT ? 1 : w - 1)) % w;
            break;
        case K_OK:
        case K_PADA:
            c = (unsigned char)kb_rows[f_ky][f_kx];
            if (c == '\b')
                f_erase(f_focus);
            else if (c == '\n')
                f_kb = 0;
            else
                f_type(f_focus, c);
            break;
        case K_BKSP:
            f_erase(f_focus);
            break;
        case K_PADSTART:
        case K_ESC:
            f_kb = 0;
            break;
        default:
            if (k >= K_CHAR)
                f_type(f_focus, k - K_CHAR);
            break;
        }
        return -1;
    }
    if (k == K_PADSTART) {
        /* (Start: the role chosen, from anywhere) */
        f_focus = F_GO;
        k = K_OK;
        text_row = 0;
    }
    if (k == K_CHAR + ' ' && !text_row)
        k = K_OK;           /* (Space: a button's choice, as in the lobby) */
    switch (k) {
    case K_UP:
    case K_DOWN:
        f_focus = (f_focus + (k == K_DOWN ? 1 : F_N - 1)) % F_N;
        break;
    case K_LEFT:
    case K_RIGHT:
        if (f_focus == F_GO)
            f_go = (f_go + (k == K_RIGHT ? 1 : 2)) % 3;
        break;
    case K_BKSP:
        f_erase(f_focus);
        break;
    case K_PASTE:
        if (text_row) {
            char *c = SDL_GetClipboardText();
            for (const char *t = c ? c : ""; *t; t++)
                f_type(f_focus, (unsigned char)*t);
            SDL_free(c);
        }
        break;
    case K_OK:
    case K_PADA:
        if (text_row && k == K_PADA) {
            f_kb = 1;       /* (A on a field: the on-screen keyboard) */
            break;
        }
        if (text_row)
            f_focus++;      /* (Enter in a field: the next) */
        else if (f_focus == F_NEW) {
            nm_new_code(f_room);
            nm_screen_status(1, "A new room: %s (the others join it with this code). Host it.", f_room);
            f_focus = F_GO;
            f_go = GO_HOST;
        } else if (f_focus == F_GO)
            return f_submit();
        else if (f_focus == F_QUIT)
            return 1;
        break;
    default:
        if (k >= K_CHAR && text_row)
            f_type(f_focus, k - K_CHAR);
        break;
    }
    return -1;
}

int nm_form(void) {
    int done = -1;
    if (!f_loaded) {
        /* (the command line's first, then what was kept, then the defaults) */
        f_loaded = 1;
        f_want0 = nm_opt.want == NM_WATCH ? NM_ANY : nm_opt.want;
        f_go = nm_opt.watch || nm_opt.want == NM_WATCH ? GO_WATCH : nm_opt.host ? GO_HOST : GO_JOIN;
        snprintf(f_server, sizeof f_server, "%s", nm_opt.server);
        snprintf(f_name, sizeof f_name, "%.*s", NM_NAME, nm_opt.name);
        settings_load();
        status[0] = 0;
    } else if (strlen(nm_opt.room) < sizeof f_room)
        snprintf(f_room, sizeof f_room, "%s", nm_opt.room);     /* (room=new's code, say) */
    script_init();
    active = 1;
    nkeys = 0;
    f_kb = 0;
    f_focus = f_room[0] ? F_GO : F_ROOM;
    if (!status[0])
        nm_screen_status(0, f_room[0] ? "Host, Join or Watch room %s" : "A room's code, or New room", f_room);
    host_video_hook(form_hook);
    SDL_StartTextInput();
    host_log("netplay: the lobby screen's form (a room's code, the server, a name; Host, Join or Watch)\n");
    last_draw = 0;
    while (done < 0) {
        int changed = 0;
        run_script(NULL);
        for (int i = 0; i < nkeys && done < 0; i++) {
            changed = 1;
            done = f_key(keys[i]);
        }
        nkeys = 0;
        if (done >= 0)
            break;
        if (changed || nm_now_ms() - last_draw >= 50) {
            draw_form();
            present_pic();
        }
        host_video_events();
        if (host_quit_requested())
            done = 1;
        nm_sleep_ms(5);
    }
    draw_form();
    present_pic();
    host_video_hook(NULL);
    active = 0;
    if (done)
        host_log("netplay: the form: quit\n");
    return done;
}

#else

int nm_form_able(void) { return 0; }
int nm_form(void) { return 1; }
int nm_screen_begin(void) { return 0; }
int nm_screen_tick(const NmLobbyView *v) { (void)v; return 0; }
void nm_screen_status(int kind, const char *fmt, ...) { (void)kind, (void)fmt; }
void nm_screen_end(int st, const NmLobbyView *v) { (void)st, (void)v; }

#endif
