/*
 * An online match (docs/NETPLAY.md, phase 3; docs/PORT.md, "Netplay"):
 * main.c runs it in place of its loop with --netplay SPEC, from the first
 * frame's boundary after the boot.
 *
 * Every peer boots the same way (the virtual clock, a blank save unless
 * save=own, the same number of controllers plugged in), so every peer is
 * at the same boundary when the match starts.  The peers find each other
 * through a signaling server (matchbox's protocol) and connect over WebRTC
 * data channels (port/net/rtc.c); over them each sends a hello (the game,
 * the ROM's and the save's SHA-1, the players, the input delay, its
 * player slot), and a peer whose hello isn't this one's refuses the match.
 * Then each plays the session (port/net/session.c) through rollback.c:
 * each frame one host_frame step of the virtual clock, paced in real time
 * (a frame every 1/60 s, 1/50 in eu, never more than four frames' catching
 * up, and those not drawn but the last), with the pads that haven't come
 * predicted and the frames played again when they come and differ, up to
 * `rollback` frames ahead (phase 4); past that, or with rollback=0
 * (delay-based lockstep, phase 3), it waits for them.  The peers' clocks
 * are steered to each other (steer).  Each confirmed frame's state hash
 * goes to the peers, and a difference ends the match (exit 1).
 *
 * SPEC is key=value pairs separated by commas:
 *   room=NAME     the room (a matchbox room: the path; or the whole url, ws://...);
 *                 room=new: a new room, its code made up (5 letters and digits) and logged;
 *                 none, in a window: the lobby screen's form asks (netscreen.c; --online)
 *   server=URL    the signaling server (default ws://127.0.0.1:3536; the form: the last one)
 *   players=N     the players, one a peer (1 to 4); without it, the lobby (netlobby.c)
 *                 decides them: the host starts the match with the peers in the room
 *   player=K|auto this peer's player, 1 to N, or auto (default): by the
 *                 server's ids, sorted (with players=)
 *   delay=N       the input delay in frames (default 3; in the lobby, the host's)
 *   host=1        the lobby's host (room=new implies it): it gives the slots and starts
 *   slot=K|any    the player this peer would be in the lobby (default any: the first free)
 *   watch=1       a spectator: the match's confirmed frames from a player, from the start
 *                 (netwatch.c); in the lobby, or with players=N
 *   ready=0|1     ready in the lobby (default 1; the page's form starts with 0)
 *   start=N       the host starts once N players are in the lobby and ready (default: by
 *                 hand: the page's Start, or "start" on the terminal)
 *   name=NAME     this peer's name in the lobby (16 characters)
 *   late=watch|refuse  a peer that comes after the start, or has no slot then, watches
 *                 it (late=watch) or is refused (the default, exit 3)
 *   leave=cpu|end a player who leaves (its connection closes) is handed to the game's
 *                 CPU at a frame every peer agrees on (cpu, the default), or ends it
 *   die=F         (a check) leave at frame F at once, without a word, as a killed process
 *   dielobby=MS   (a check) leave the lobby MS ms in, without a word (exit 9)
 *   diedecide=1   (a check) deciding for a player who left, send the decision to the
 *                 highest-numbered player still in alone and leave at once (exit 9)
 *   script=1      (a check) this peer's pad is --input's script whatever its player (pads=gen:
 *                 player 1's), as when it takes over the menus from a player 1 who left
 *   rollback=W|auto  play up to W frames ahead of the pads with predicted ones,
 *                 and again when they differ (default auto: 8 where this build can
 *                 take snapshots, else 0: delay-based lockstep)
 *   steer=0|1     frame advantage balancing: the peer ahead of another slows by an
 *                 eighth of a frame a frame until it isn't (default 1; paced only)
 *   ice=URL       a STUN or TURN server (stun:HOST:PORT, turn:USER:PASS@HOST:PORT; several
 *                 ice= keys for several); ice=none: none, host candidates only (default:
 *                 stun:stun.l.google.com:19302)
 *   save=blank|own  a blank EEPROM, never written (default), or this peer's own save
 *                 (every peer's must be the same: its SHA-1 is in the hello)
 *   pads=live|gen this peer's pad: the live one (a window's keyboard or first controller:
 *                 the default with a window), or the harness's scripted players (headless:
 *                 player 1 --input's script, the others made up from retrace FROM;
 *                 netplay.c)
 *   seed=N, from=N  the made-up players' (as --loopback's)
 *   frames=N      end after N frames (default: never)
 *   wait=S        give up when the match hasn't started in S seconds (default: never)
 *   pace=0        not paced: frames as fast as the inputs come (the tests)
 *   draw=0|1      draw the frames (default: with a window)
 *   loss=P        drop P percent of the session's packets sent (a check)
 *   lag=MS        hold the session's packets MS ms before sending them (a check: latency)
 *   hashes=FILE   each confirmed frame's hash at its boundary (`retrace hash`, as --state-hash)
 *   log=N         libdatachannel's log level (0 none ... 6 verbose; default 2, errors)
 *   screen=0|1    a window's lobby screen (netscreen.c; default 1: with a window)
 *   overlay=0|1   the match's overlay in a window: rollbacks, latency (default 0; F3 too)
 *
 * A player who leaves (phase 5): each peer that sees it go (its channel
 * closed, or another peer's word) stops taking its pads and tells the
 * other players how far it has them (the last 128 with it); the
 * lowest-numbered player still in, once every one has told, takes the
 * furthest, F, and tells them all (until each acknowledges): the pads
 * below F every peer now has, those from F on are blank, and from frame
 * F the game's CPU plays that player (port/src/netcpu.c, nm_cpu_from).
 * No peer played past its own pads of it, so none played past F; with
 * rollback a peer played ahead with predicted pads, and plays again from
 * F (rb_rewind).  Spectators get the frames and F with them.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
void host_page_wait(double ms);
#endif

#include "../net/session.h"
#include "../net/sha1.h"
#include "host.h"
#include "netmatch.h"
#include "rollback.h"
#ifdef PORT_HAVE_RTC
#include "../net/rtc.h"
#endif

NsPad host_netplay_gen(int p, unsigned vi, unsigned seed, unsigned from);
extern uint16_t host_live_buttons[4];
extern int8_t host_live_x[4], host_live_y[4];

int host_netplay_active;

NmOpt nm_opt;
#define opt nm_opt
NmRoster nm_roster;
unsigned nm_cpu_from[NS_MAXP] = { ~0u, ~0u, ~0u, ~0u };
static int init_status;         /* the lobby's, before the boot: the run's then */

/* a room's code (room=new): 5 of 32 letters and digits, none to mistake for another */
void nm_new_code(char *out) {
    static const char a[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    unsigned char r[5] = { 0 };
    FILE *f = fopen("/dev/urandom", "rb");
    if (!f || fread(r, 1, sizeof r, f) != sizeof r) {
        unsigned x = (unsigned)time(NULL) * 2654435761u ^ (unsigned)clock();
        for (int i = 0; i < 5; i++) {
            x = x * 1664525u + 1013904223u;
            r[i] = (unsigned char)(x >> 24);
        }
    }
    if (f)
        fclose(f);
    for (int i = 0; i < 5; i++)
        out[i] = a[r[i] % 32];
    out[5] = 0;
}

static int live_spec;           /* pads=, before a spectator's */

static void parse(const char *spec) {
    static char buf[2048];
    char *server = opt.server, *p, *next;
    int ice_set = 0, players_set = 0;
    char *room = opt.room;
    room[0] = 0;
    snprintf(server, sizeof opt.server, "%s", NM_SERVER);
    opt.players = 2;
    opt.player = 0;
    opt.delay = 3;
    opt.live = !host_headless;
    opt.draw = !host_headless;
    opt.pace = 1;
    opt.seed = 1;
    opt.from = 1300;
    opt.log = 2;
    opt.rollback = -1;
    opt.steer = 1;
    opt.want = NM_ANY;
    opt.ready = 1;
    opt.leave_cpu = 1;
    opt.screen = 1;
    snprintf(buf, sizeof buf, "%s", spec);
    for (p = buf; p && *p; p = next) {
        char *v;
        next = strchr(p, ',');
        if (next)
            *next++ = 0;
        v = strchr(p, '=');
        if (!v)
            host_fatal("--netplay: %s: key=value", p);
        *v++ = 0;
        if (!strcmp(p, "room"))
            snprintf(room, sizeof opt.room, "%s", v);
        else if (!strcmp(p, "server"))
            snprintf(server, sizeof opt.server, "%s", v);
        else if (!strcmp(p, "players"))
            opt.players = atoi(v), players_set = 1;
        else if (!strcmp(p, "player"))
            opt.player = !strcmp(v, "auto") ? 0 : atoi(v);
        else if (!strcmp(p, "delay"))
            opt.delay = atoi(v);
        else if (!strcmp(p, "rollback"))
            opt.rollback = !strcmp(v, "auto") ? -1 : atoi(v);
        else if (!strcmp(p, "steer"))
            opt.steer = atoi(v);
        else if (!strcmp(p, "ice")) {
            ice_set = 1;
            if (strcmp(v, "none")) {
                if (opt.nice == NM_MAX_ICE)
                    host_fatal("--netplay: %d ice servers at most", NM_MAX_ICE);
                opt.ice[opt.nice++] = v;
            }
        } else if (!strcmp(p, "save") && (!strcmp(v, "blank") || !strcmp(v, "own")))
            opt.save_own = v[0] == 'o';
        else if (!strcmp(p, "pads") && (!strcmp(v, "live") || !strcmp(v, "gen")))
            opt.live = v[0] == 'l';
        else if (!strcmp(p, "seed"))
            opt.seed = (unsigned)strtoul(v, NULL, 0);
        else if (!strcmp(p, "from"))
            opt.from = (unsigned)strtoul(v, NULL, 0);
        else if (!strcmp(p, "frames"))
            opt.frames = atoi(v);
        else if (!strcmp(p, "wait"))
            opt.wait = atoi(v);
        else if (!strcmp(p, "pace"))
            opt.pace = atoi(v);
        else if (!strcmp(p, "draw"))
            opt.draw = atoi(v);
        else if (!strcmp(p, "loss"))
            opt.loss = atoi(v);
        else if (!strcmp(p, "lag"))
            opt.lag = atoi(v);
        else if (!strcmp(p, "hashes"))
            snprintf(opt.hashes, sizeof opt.hashes, "%s", v);
        else if (!strcmp(p, "log"))
            opt.log = atoi(v);
        else if (!strcmp(p, "host"))
            opt.host = atoi(v);
        else if (!strcmp(p, "slot"))
            opt.want = !strcmp(v, "any") ? NM_ANY : !strcmp(v, "watch") ? NM_WATCH : atoi(v) - 1;
        else if (!strcmp(p, "watch"))
            opt.watch = atoi(v);
        else if (!strcmp(p, "ready"))
            opt.ready = atoi(v), opt.ready_set = 1;
        else if (!strcmp(p, "start"))
            opt.start = atoi(v);
        else if (!strcmp(p, "name"))
            snprintf(opt.name, sizeof opt.name, "%s", v);
        else if (!strcmp(p, "late") && (!strcmp(v, "watch") || !strcmp(v, "refuse")))
            opt.late_watch = v[0] == 'w';
        else if (!strcmp(p, "leave") && (!strcmp(v, "cpu") || !strcmp(v, "end")))
            opt.leave_cpu = v[0] == 'c';
        else if (!strcmp(p, "die"))
            opt.die = atoi(v);
        else if (!strcmp(p, "screen"))
            opt.screen = atoi(v);
        else if (!strcmp(p, "overlay"))
            opt.overlay = atoi(v);
        else if (!strcmp(p, "dielobby"))
            opt.die_lobby = atoi(v);
        else if (!strcmp(p, "diedecide"))
            opt.die_decide = atoi(v);
        else if (!strcmp(p, "script"))
            opt.script = atoi(v);
        else
            host_fatal("--netplay: no key %s", p);
    }
    if (!ice_set)
        opt.ice[opt.nice++] = "stun:stun.l.google.com:19302";
    opt.lobby = !players_set;
    live_spec = opt.live;
    if (!room[0]) {
        /* (in a window the lobby screen's form asks for it: netscreen.c) */
        if (!opt.screen || !nm_form_able())
            host_fatal("--netplay: room=NAME (the room every peer of the match joins), or room=new");
        opt.form = 1;
        if (!opt.ready_set)
            opt.ready = 0;      /* (as the page's form: ready by hand) */
    }
}

/* the room, the server and the role, given or from the form: the url, the checks */
static void settle(const char *spec) {
    char *room = opt.room, *server = opt.server;
    if (!strcmp(room, "new")) {
        nm_new_code(room);
        opt.host = 1;
        host_log("netplay: a new room, its code %s (the others join with room=%s)\n", room, room);
    }
    if (opt.want == NM_WATCH)
        opt.watch = 1;
    opt.live = live_spec;
    if (opt.watch)
        opt.want = NM_WATCH, opt.live = 0;
    if (strstr(room, "://"))
        snprintf(opt.url, sizeof opt.url, "%s", room);
    else
        snprintf(opt.url, sizeof opt.url, "%s%s%s", server, server[strlen(server) - 1] == '/' ? "" : "/", room);
    if (opt.players < 1 || opt.players > NS_MAXP || opt.player < 0 || opt.player > opt.players || opt.delay < 0 ||
        opt.delay > 30 || opt.frames < 0 || opt.loss < 0 || opt.loss > 90 || opt.lag < 0 || opt.lag > 2000 ||
        opt.rollback < -1 || opt.rollback > RB_MAX_WINDOW || (opt.want != NM_ANY && opt.want != NM_WATCH &&
        (opt.want < 0 || opt.want >= NS_MAXP)) || opt.start < 0 || opt.start > NS_MAXP || opt.die < 0)
        host_fatal("--netplay: %s: out of range (players 1 to 4, player 1 to players or auto, delay 0 to 30, "
                   "rollback 0 to %d, slot 1 to 4, any or watch, start 0 to 4)", spec, RB_MAX_WINDOW);
    if (!opt.lobby && !opt.watch && opt.players < 2)
        host_fatal("--netplay: players=%d: 2 to 4 (the lobby, without players=, takes one and spectators)",
                   opt.players);
}

/* before the boot: the lobby, the controllers plugged in, the save */
void host_netmatch_init(const char *spec) {
#ifndef PORT_HAVE_RTC
    host_fatal("--netplay: this build has no WebRTC transport (libdatachannel: docs/PORT.md, \"Netplay\")");
#endif
    parse(spec);
    host_netplay_active = 1;
    for (int i = 0; i < NS_MAXP; i++)
        nm_cpu_from[i] = ~0u;
    for (;;) {
        /* (no room given, a window: the form, and back to it when the lobby is left or
           refuses; the window's quit ends the run) */
        if (opt.form && nm_form()) {
            init_status = 3;
            break;
        }
        settle(spec);
        if (!opt.lobby)
            break;
        init_status = nm_lobby();
        if (!init_status || !opt.form || opt.gave_up || host_quit_requested())
            break;
    }
    if (host_players < opt.players)
        host_players = opt.players;
    host_eeprom_blank = !opt.save_own;
}

/* a player handed to the CPU (port/src/netcpu.c): from its retrace on
   (host_frame counts the retrace before the frame's game code runs) */
int host_netplay_cpu(int player) {
    return player >= 0 && player < NS_MAXP && nm_cpu_from[player] != ~0u && host_vi_count >= nm_cpu_from[player];
}

/* a player of the match still played by its peer (not handed to the CPU) */
int host_netplay_human(int player) {
    return host_netplay_active && player >= 0 && player < opt.players && !host_netplay_cpu(player);
}

void host_netplay_cpu_done(int player) {
    static unsigned logged[NS_MAXP];
    /* (once, not again when a rollback plays the frame again) */
    if (logged[player] == nm_cpu_from[player] + 1)
        return;
    logged[player] = nm_cpu_from[player] + 1;
    host_log("netplay: player %d is the CPU's now (retrace %u)\n", player + 1, host_vi_count);
}

/* ---- time ----------------------------------------------------------------------------- */

double nm_now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

void nm_sleep_ms(double ms) {
#if defined(__EMSCRIPTEN__) && defined(PORT_WASM_WEB)
    /* (the page: the browser's turn, its events, the picture shown) */
    host_page_wait(ms);
    return;
#elif defined(__EMSCRIPTEN__)
    emscripten_sleep(ms < 1 ? 0 : (unsigned)ms);
    return;
#endif
    if (ms <= 0)
        return;
#ifdef _WIN32
    Sleep((DWORD)(ms < 1 ? 1 : ms));
#else
    struct timespec ts = { (time_t)(ms / 1000), (long)((ms - (time_t)(ms / 1000) * 1000) * 1e6) };
    nanosleep(&ts, NULL);
#endif
}

#define now_ms nm_now_ms
#define sleep_ms nm_sleep_ms
#define put32 nm_put32
#define get32 nm_get32

/* ---- compatibility --------------------------------------------------------------------- */

void nm_compat_self(NmCompat *c) {
    memset(c, 0, sizeof *c);
    memcpy(c->game, host_rom() + 0x3B, 4);
    c->hz = PORT_RETRACE_HZ;
    net_sha1(host_rom(), host_rom_size(), c->rom);
    c->blank = !opt.save_own;
}

const char *nm_compat_mismatch(const NmCompat *a, const NmCompat *b) {
    if (memcmp(a->game, b->game, 4))
        return "another game or version (the ROM's game code differs: us, eu and jp don't play alike)";
    if (a->hz != b->hz)
        return "another retrace rate";
    if (memcmp(a->rom, b->rom, 20))
        return "another ROM (its SHA-1 differs)";
    if (a->blank != b->blank)
        return "one peer plays from its own save, the other from a blank one (save=)";
    return "";
}

#ifdef _WIN32
/* The process ends here, its status kept: returned from main, exit()'s
   ExitProcess raced with the transport's threads ending (libjuice's,
   usrsctp's), and under wine the last thread's 0 sometimes became the
   process's (a refused match's 3 came out as 0, one run in five).  Every
   file is flushed by then (main). */
void host_netmatch_exit(int status) {
    TerminateProcess(GetCurrentProcess(), (UINT)status);
    for (;;)
        Sleep(1000);
}
#endif

#ifndef PORT_HAVE_RTC

int host_netmatch_run(void) { return 3; }

#else

NetTransport *nm_t;

/* ---- the hello --------------------------------------------------------------------------- */

/*   0  'F' 'H' 1 kind        kind 0: a hello; 1: a refusal, its reason from 4 (text)
     4  u8 players, delay, slot (0xFF: auto), flags (1: a blank save)
     8  u32 base              the retrace of the session's frame 0, less 1
     12 u32 retrace Hz
     16 game code[4]          the ROM's (NBME, NBMP, NBMJ)
     20 ROM SHA-1[20]
     40 save SHA-1[20]        (the EEPROM's 512 bytes at the boot)
     60 id[40]                the sender's id of the signaling server's (NUL-padded) */
#define HELLO_SIZE 100

typedef struct {
    int players, delay, slot, blank;
    uint32_t base, hz;
    char game[5];
    uint8_t rom[20], save[20];
    char id[41];
} Hello;

static size_t hello_pack(const Hello *h, uint8_t *b) {
    memset(b, 0, HELLO_SIZE);
    b[0] = 'F', b[1] = 'H', b[2] = 1, b[3] = 0;
    b[4] = (uint8_t)h->players;
    b[5] = (uint8_t)h->delay;
    b[6] = h->slot < 0 ? 0xFF : (uint8_t)h->slot;
    b[7] = (uint8_t)(h->blank ? 1 : 0);
    put32(b + 8, h->base);
    put32(b + 12, h->hz);
    memcpy(b + 16, h->game, 4);
    memcpy(b + 20, h->rom, 20);
    memcpy(b + 40, h->save, 20);
    memcpy(b + 60, h->id, strlen(h->id) < 40 ? strlen(h->id) : 40);
    return HELLO_SIZE;
}

static int hello_unpack(Hello *h, const uint8_t *b, size_t n) {
    if (n != HELLO_SIZE || b[0] != 'F' || b[1] != 'H' || b[2] != 1 || b[3] != 0)
        return -1;
    h->players = b[4];
    h->delay = b[5];
    h->slot = b[6] == 0xFF ? -1 : b[6];
    h->blank = b[7] & 1;
    h->base = get32(b + 8);
    h->hz = get32(b + 12);
    memcpy(h->game, b + 16, 4);
    h->game[4] = 0;
    memcpy(h->rom, b + 20, 20);
    memcpy(h->save, b + 40, 20);
    memcpy(h->id, b + 60, 40);
    h->id[40] = 0;
    return 0;
}

/* why a peer's hello can't be in a match with ours ("" if it can) */
static const char *mismatch(const Hello *me, const Hello *h) {
    if (memcmp(me->game, h->game, 4))
        return "another game or version (the ROM's game code differs: us, eu and jp don't play alike)";
    if (me->hz != h->hz)
        return "another retrace rate";
    if (memcmp(me->rom, h->rom, 20))
        return "another ROM (its SHA-1 differs)";
    if (me->blank != h->blank)
        return "one peer plays from its own save, the other from a blank one (save=)";
    if (memcmp(me->save, h->save, 20))
        return "another save (the EEPROM's SHA-1 differs: save=blank, or the same save everywhere)";
    if (me->players != h->players)
        return "another number of players";
    if (me->delay != h->delay)
        return "another input delay";
    if ((me->slot < 0) != (h->slot < 0))
        return "one peer has player=auto, the other a player of its own";
    if (me->slot >= 0 && me->slot == h->slot)
        return "the same player";
    if (me->base != h->base)
        return "another boot (the first frame's retrace differs)";
    return "";
}

/* ---- the match ------------------------------------------------------------------------- */

typedef struct {
    int open, hello, refused, slot, live;   /* live: the session heard from it */
    Hello h;
    double hello_sent, sent;
    int watcher;                /* a spectator's: it pulls the confirmed frames */
    uint32_t watch_need;        /* ... and has them below this */
} Link;

static uint32_t lcg = 1;
static int lost(void) {
    lcg = lcg * 1664525u + 1013904223u;
    return opt.loss && (int)((lcg >> 8) % 100) < opt.loss;
}

/* lag=MS: the session's packets held, sent when their time comes */
#define LAGQ 1024
static struct {
    double at;
    int link;
    size_t n;
    uint8_t b[NS_PACKET_MAX];
} lagq[LAGQ];
static int nlag;

static void lag_flush(NetTransport *t, double now) {
    int i, k = 0;
    for (i = 0; i < nlag; i++)
        if (lagq[i].at <= now)
            nt_send(t, lagq[i].link, lagq[i].b, lagq[i].n);
        else
            lagq[k++] = lagq[i];
    nlag = k;
}

static void send_session(NetTransport *t, int link, const uint8_t *b, size_t n, double now) {
    if (!opt.lag) {
        nt_send(t, link, b, n);
        return;
    }
    if (nlag == LAGQ)
        lag_flush(t, 1e300);    /* (full: out now) */
    lagq[nlag].at = now + opt.lag;
    lagq[nlag].link = link;
    lagq[nlag].n = n;
    memcpy(lagq[nlag].b, b, n);
    nlag++;
}

static int cmp_str(const void *a, const void *b) { return strcmp(*(const char *const *)a, *(const char *const *)b); }

/* ---- the confirmed frames, for the spectators ------------------------------------------- */

static FILE *hout;
static unsigned hout_base;
static struct {
    NsPad (*pads)[4];
    uint64_t *hash;
    uint32_t n, cap;
} clog;

/* a frame confirmed: its hash to hashes=FILE, its pads and hash kept */
static void confirmed(void *ctx, uint32_t frame, uint64_t h, const NsPad pads[4]) {
    (void)ctx;
    if (hout)
        fprintf(hout, "%u %016llx\n", hout_base + 1 + frame, (unsigned long long)h);
    if (frame != clog.n)
        return;
    if (clog.n == clog.cap) {
        uint32_t cap = clog.cap ? clog.cap * 2 : 4096;
        NsPad(*p)[4] = realloc(clog.pads, cap * sizeof *p);
        uint64_t *hh;
        if (!p)
            host_fatal("netplay: out of memory");
        clog.pads = p;
        hh = realloc(clog.hash, cap * sizeof *hh);
        if (!hh)
            host_fatal("netplay: out of memory");
        clog.hash = hh;
        clog.cap = cap;
    }
    memcpy(clog.pads[clog.n], pads, sizeof clog.pads[0]);
    clog.hash[clog.n++] = h;
}

/* a desync seen by the session: logged, status 1 */
static int match_desync(NetSession *ns, unsigned base, int *status) {
    uint32_t df;
    int who;
    if (!ns_desync(ns, &df, &who))
        return 0;
    host_log("netplay: DESYNC: player %d's state hash differs from this one's at frame %u (retrace %u)\n", who + 1,
             df, base + 1 + df);
    *status = 1;
    return 1;
}

/* Frame advantage balancing (steer=1, paced): each peer's advantage over
   another, its frame less the newest that peer said, includes the one-way
   latency, which cancels in the difference of the two sides' (session.h,
   ns_advantage): half of it is how many frames this peer is ahead.  Ahead
   by a frame or more of any peer, this one plays its next frame an eighth
   of a frame later, until it isn't: the peers' clocks meet without a
   stall, and the one that started first stops predicting (and rolling
   back) more than the other.  The extra time, in ms, for the next frame. */
static unsigned long steered;
static double adv_avg[NS_MAXP];
static double steer(NetSession *ns, int local, double period) {
    double ahead = 0;
    int p, l, r;
    if (!opt.steer || !opt.pace)
        return 0;
    /* (each peer's averaged over about 32 frames: one packet's advantage
       is off by a frame or two with the latency's jitter and the loss) */
    for (p = 0; p < opt.players; p++)
        if (p != local && !ns_dropped(ns, p) && ns_advantage(ns, p, &l, &r)) {
            adv_avg[p] += ((l - r) / 2.0 - adv_avg[p]) / 32;
            if (adv_avg[p] > ahead)
                ahead = adv_avg[p];
        }
    if (ahead < 1)
        return 0;
    steered++;
    return period / 8;
}

/* the match's overlay (overlay=1, F3; a window's): 4 times a second.  The
   round trip is each peer's two frame advantages added (each has the
   one-way latency in it, and the clocks' difference cancels: session.h),
   so in frames: a 60th of a second's steps */
static int gone(int p);
static void overlay_tick(NetSession *ns, Rollback *rb, int local, uint32_t frame, unsigned long stalls) {
    static double last;
    char l[4][96];
    const char *lp[4] = { l[0], l[1], l[2], l[3] };
    const RbStats *st = rb_stats(rb);
    double now = now_ms();
    size_t n = 0;
    if (!host_video_overlay_on || now - last < 250)
        return;
    last = now;
    snprintf(l[0], sizeof l[0], "netplay: player %d of %d, frame %u", local + 1, opt.players, frame);
    snprintf(l[1], sizeof l[1], "delay %d, rollback %d: %lu rollbacks, %lu%% predicted", opt.delay, opt.rollback,
             st->rollbacks, st->frames ? st->predicted * 100 / st->frames : 0);
    l[2][0] = 0;
    for (int p = 0; p < opt.players && n < sizeof l[2] - 24; p++) {
        int lo, re;
        if (p == local)
            continue;
        if (gone(p))
            n += (size_t)snprintf(l[2] + n, sizeof l[2] - n, "%sP%d CPU", n ? "  " : "", p + 1);
        else if (ns_advantage(ns, p, &lo, &re))
            n += (size_t)snprintf(l[2] + n, sizeof l[2] - n, "%sP%d ~%d ms %+d", n ? "  " : "", p + 1,
                                  (int)((lo + re > 0 ? lo + re : 0) * 1000.0 / PORT_RETRACE_HZ + 0.5), (lo - re) / 2);
        else
            n += (size_t)snprintf(l[2] + n, sizeof l[2] - n, "%sP%d ?", n ? "  " : "", p + 1);
    }
    snprintf(l[3], sizeof l[3], "%lu waits for a pad (F3 hides this)", stalls);
    nm_overlay(lp, 4);
}

static void rb_report(const Rollback *rb, int local, double secs) {
    const RbStats *st = rb_stats(rb);
    if (!opt.rollback)
        return;
    host_log("netplay: player %d: rollback %d: %lu of %lu frames predicted, %lu rollbacks (%.2f a second), %lu frames "
             "played again (%u at most at once), %.3f ms a rollback, %.3f ms at most; %lu snapshots (%.3f ms each); "
             "%lu waits for the window; %lu frames slowed to the peers' clocks\n",
             local + 1, opt.rollback, st->predicted, st->frames, st->rollbacks, secs > 0 ? st->rollbacks / secs : 0,
             st->resimulated, st->max_depth, st->rollbacks ? st->resim_ms / st->rollbacks : 0, st->max_resim_ms,
             st->saves, st->saves ? st->save_ms / st->saves : 0, st->waits, steered);
}

/* ---- a player who leaves: handed to the CPU (the comment at the top) ----------------------- */

/*   0  'F' 'D' 1 kind        0: a report (how far the sender has the player's pads),
                              1: the decision (the frame F), 2: its acknowledgement; in a
                              report the high nibble is the player the sender takes for the
                              decider, plus 1 (only a report to the decider it names counts)
     4  u8 player, sender's player, u16 count
     8  u32 have | F
     12 u32 first             count of the player's pads from first (the last below have | F) */
#define LEAVE_PADS 128
#define LEAVE_MAX (16 + LEAVE_PADS * 4)

typedef struct {
    int state;                  /* 0 in, 1 gone (the reports), 2 decided: the CPU's from F */
    uint32_t have, F;           /* this peer's pads of it when it went; the decision */
    int64_t report[NS_MAXP];    /* each player's report (-1: none yet, or not to this peer as decider) */
    int acked[NS_MAXP];
    /* the pads each report brought: kept apart, given to the session only by the decider
       (a peer that took them as they came could play past the F decided without them) */
    NsPad rpad[NS_MAXP][LEAVE_PADS];
    uint32_t rfirst[NS_MAXP], rcount[NS_MAXP];
    double sent, since;
} Leave;

static Leave lv[NS_MAXP];
static int gone(int p) { return lv[p].state != 0; }

typedef struct {
    NetTransport *t;
    NetSession *ns;
    Rollback *rb;
    Link *link;
    int *slot_link;
    int local, *status, *quit;
    unsigned base;
} Match;

/* the lowest-numbered player still in: it decides */
static int decider(Match *m) {
    for (int q = 0; q < opt.players; q++)
        if (!gone(q))
            return q;
    return m->local;
}

static void leave_send(Match *m, int p, int kind, int to) {
    uint8_t b[LEAVE_MAX];
    uint32_t upto = kind == 0 ? lv[p].have : lv[p].F, first = upto > LEAVE_PADS ? upto - LEAVE_PADS : 0, n = 0;
    if (to < 0 || m->slot_link[to] < 0 || !m->link[m->slot_link[to]].open)
        return;
    memset(b, 0, 16);
    b[0] = 'F', b[1] = 'D', b[2] = 1, b[3] = (uint8_t)(kind | (kind == 0 ? (decider(m) + 1) << 4 : 0));
    b[4] = (uint8_t)p;
    b[5] = (uint8_t)m->local;
    put32(b + 8, upto);
    for (uint32_t f = first; f < upto; f++) {
        NsPad d;
        if (!ns_pad_known(m->ns, p, f, &d)) {
            first = f + 1, n = 0;   /* (only the run up to upto) */
            continue;
        }
        nm_put_pad(b + 16 + n * 4, d);
        n++;
    }
    b[6] = (uint8_t)n;
    b[7] = (uint8_t)(n >> 8);
    put32(b + 12, first);
    nt_send(m->t, m->slot_link[to], b, 16 + n * 4);
}

static void leave_ack(Match *m, int p, int to) {
    uint8_t a[16] = { 'F', 'D', 1, 2, (uint8_t)p, (uint8_t)m->local };
    put32(a + 8, lv[p].F);
    if (m->slot_link[to] >= 0)
        nt_send(m->t, m->slot_link[to], a, 16);
}

static void dropped_out(Match *m, const char *why) {
    host_log("netplay: the other players took this one for gone (%s): out of the match\n", why);
    if (!*m->status)
        *m->status = 2;
    *m->quit = 1;
}

static void leave_begin(Match *m, int p, const char *why) {
    if (p == m->local) {
        dropped_out(m, why);
        return;
    }
    if (gone(p))
        return;
    host_log("netplay: player %d left the match at frame %u (%s)%s\n", p + 1, rb_frame(m->rb), why,
             opt.leave_cpu ? ": the CPU plays it from a frame the players agree on" : "");
    if (!opt.leave_cpu) {
        if (!*m->status)
            *m->status = 2;
        *m->quit = 1;
        return;
    }
    lv[p].state = 1;
    lv[p].have = ns_have_direct(m->ns, p);
    lv[p].since = now_ms();
    for (int q = 0; q < NS_MAXP; q++)
        lv[p].report[q] = -1, lv[p].acked[q] = 0, lv[p].rcount[q] = 0;
    lv[p].report[m->local] = lv[p].have;
    lv[p].sent = 0;
}

static void leave_apply(Match *m, int p, uint32_t F) {
    if (lv[p].state == 2) {
        /* (never: a decision is made once, by a decider every player still in reported to,
           and one that has it answers reports with it: the hashes would show the rest) */
        if (F != lv[p].F)
            host_log("netplay: player %d: a decision for frame %u after the one for %u: kept\n", p + 1, F,
                     lv[p].F);
        return;
    }
    if (ns_drop(m->ns, p, F)) {
        host_log("netplay: player %d's pads below frame %u aren't all here: can't hand it to the CPU\n", p + 1, F);
        if (!*m->status)
            *m->status = 2;
        *m->quit = 1;
        return;
    }
    lv[p].state = 2;
    lv[p].F = F;
    lv[p].acked[m->local] = 1;
    lv[p].sent = 0;
    nm_cpu_from[p] = m->base + 1 + F;
    rb_rewind(m->rb, F);
    host_log("netplay: player %d: the CPU's from frame %u (retrace %u)\n", p + 1, F, m->base + 1 + F);
}

static void leave_tick(Match *m, double now) {
    for (int p = 0; p < opt.players && !*m->quit; p++) {
        if (lv[p].state == 1 && decider(m) == m->local) {
            int all = 1;
            uint32_t F = 0;
            for (int q = 0; q < opt.players; q++)
                if (!gone(q)) {
                    if (lv[p].report[q] < 0)
                        all = 0;
                    else if ((uint32_t)lv[p].report[q] > F)
                        F = (uint32_t)lv[p].report[q];
                }
            if (all)
                for (int q = 0; q < opt.players; q++)
                    if (q != m->local && !gone(q))
                        ns_fill(m->ns, p, lv[p].rfirst[q], lv[p].rcount[q], lv[p].rpad[q]);
            if (all && (ns_have_direct(m->ns, p) >= F || now - lv[p].since > 5000)) {
                leave_apply(m, p, F);   /* (pads missing after 5 s: fails, the match ends) */
                if (opt.die_decide && lv[p].state == 2) {
                    /* (a check: the decider gone with its decision half sent) */
                    for (int q = opt.players - 1; q >= 0; q--)
                        if (q != m->local && !gone(q)) {
                            leave_send(m, p, 1, q);
                            host_log("netplay: diedecide: player %d's decision sent to player %d alone, "
                                     "leaving\n", p + 1, q + 1);
                            break;
                        }
                    fflush(NULL);
                    nm_sleep_ms(100);
                    _exit(9);
                }
            }
        }
        if (lv[p].state && now - lv[p].sent >= 100) {
            lv[p].sent = now;
            for (int q = 0; q < opt.players; q++)
                if (q != m->local && !gone(q) && !(lv[p].state == 2 && lv[p].acked[q]))
                    leave_send(m, p, lv[p].state == 1 ? 0 : 1, q);
        }
    }
}

static void leave_message(Match *m, int from, const uint8_t *b, size_t n) {
    int kind = b[3] & 15, view = (b[3] >> 4) - 1, p, cnt;
    uint32_t v, first;
    NsPad pads[LEAVE_PADS];
    if (n < 16 || from < 0 || from >= opt.players || gone(from))
        return;
    p = b[4];
    cnt = b[6] | b[7] << 8;
    v = get32(b + 8);
    first = get32(b + 12);
    if (p >= opt.players || cnt > LEAVE_PADS || n != 16 + (size_t)cnt * 4 || kind > 2)
        return;
    if (kind == 2) {
        lv[p].acked[from] = 1;
        return;
    }
    if (p == m->local) {
        dropped_out(m, "the other players' word");
        return;
    }
    for (int i = 0; i < cnt; i++)
        pads[i] = nm_get_pad(b + 16 + i * 4);
    if (lv[p].state == 0)
        leave_begin(m, p, kind ? "the others' decision" : "another player saw it go");
    if (*m->quit)
        return;
    if (lv[p].state == 2) {
        if (kind == 1)
            leave_ack(m, p, from);
        else
            leave_send(m, p, 1, from);   /* (it hasn't the decision yet) */
        return;
    }
    if (kind == 0) {
        /* (counted only when it names this peer the decider: a peer that names another
           may still take that one's decision) */
        lv[p].report[from] = view == m->local ? (int64_t)v : -1;
        memcpy(lv[p].rpad[from], pads, (size_t)cnt * sizeof *pads);
        lv[p].rfirst[from] = first;
        lv[p].rcount[from] = (uint32_t)cnt;
        return;
    }
    ns_fill(m->ns, p, first, (uint32_t)cnt, pads);
    if (ns_have_direct(m->ns, p) >= v) {
        leave_apply(m, p, v);
        leave_ack(m, p, from);
    }
}

/* ---- the spectators' feed ----------------------------------------------------------------- */

/*   0  'F' 'W' 1 kind        0: a spectator's pull, 1: the frames
   pull:    4 u32 need (it has the frames below), 8 u32 base (its first frame's retrace, less 1)
   frames:  4 u32 first, 8 u16 count, 10 u8 the players handed to the CPU, 11 u8 players,
            12 u32 the frames confirmed (the sender's), then 8 bytes each player handed to the
            CPU (u8 player, 3 0, u32 F), then count frames of 4 pads and the hash (u64) */
#define FEED_FRAMES 64
#define FEED_CHUNKS 6

static void feed(Match *m, int link, uint32_t need) {
    for (int k = 0; k < FEED_CHUNKS; k++) {
        uint8_t b[16 + NS_MAXP * 8 + FEED_FRAMES * 24], *q;
        uint32_t first = need + (uint32_t)k * FEED_FRAMES, n, ntk = 0;
        if (first > clog.n || (k && first == clog.n))
            break;
        n = clog.n - first < FEED_FRAMES ? clog.n - first : FEED_FRAMES;
        b[0] = 'F', b[1] = 'W', b[2] = 1, b[3] = 1;
        put32(b + 4, first);
        b[8] = (uint8_t)n, b[9] = 0;
        b[11] = (uint8_t)opt.players;
        put32(b + 12, clog.n);
        q = b + 16;
        for (int p = 0; p < opt.players; p++)
            if (lv[p].state == 2) {
                memset(q, 0, 8);
                q[0] = (uint8_t)p;
                put32(q + 4, lv[p].F);
                q += 8, ntk++;
            }
        b[10] = (uint8_t)ntk;
        for (uint32_t i = 0; i < n; i++) {
            for (int p = 0; p < 4; p++)
                nm_put_pad(q + p * 4, clog.pads[first + i][p]);
            put32(q + 16, (uint32_t)clog.hash[first + i]);
            put32(q + 20, (uint32_t)(clog.hash[first + i] >> 32));
            q += 24;
        }
        nt_send(m->t, link, b, (size_t)(q - b));
    }
}

int host_netmatch_run(void) {
    NetTransport *t;
    Link link[NT_MAX_LINKS];
    Hello me;
    NetSession *ns = NULL;
    int local = -1, slot_link[NS_MAXP], i, status = 0, quit = 0;
    unsigned base = host_vi_count;     /* the session's frame k is retrace base + 1 + k */
    uint32_t frame = 0;
    double start = now_ms(), due = 0, period = 1000.0 / PORT_RETRACE_HZ, linger = 0, last_wait_log = 0;
    double waited = 0, t_frames = 0, last = start;
    uint32_t stall_frame = ~0u;
    unsigned long sent = 0, recvd = 0, dropped = 0, stalls = 0, undrawn = 0;
    Rollback *rb = NULL;
    char hex[41];
    int draw_was = host_gfx_no_draw;
    Match m;

    if (init_status) {
        nt_close(nm_t);
        nm_t = NULL;
        return init_status;
    }
    if (opt.watch)
        return nm_watch_run();
    host_video_overlay_on = opt.overlay && host_video_window();
    /* (rollback=auto: 8 frames where this build can take snapshots: Linux's
       ucontext builds and WebAssembly, the page too, whose 8-frame rollback
       takes 5-8 ms at worst in Chromium: docs/NETPLAY.md, "Rollback") */
    if (opt.rollback < 0)
        opt.rollback = host_snapshot_supported() ? 8 : 0;
    else if (opt.rollback > 0 && !host_snapshot_supported())
        host_fatal("--netplay: rollback=%d: this build or run has no snapshots (docs/NETPLAY.md, \"Snapshots\"); "
                   "rollback=0 plays delay-based lockstep", opt.rollback);
    hout = NULL;
    hout_base = base;
    steered = 0;
    memset(adv_avg, 0, sizeof adv_avg);
    memset(lv, 0, sizeof lv);

    memset(link, 0, sizeof link);
    for (i = 0; i < NT_MAX_LINKS; i++)
        link[i].slot = -1;
    for (i = 0; i < NS_MAXP; i++)
        slot_link[i] = -1;
    memset(&me, 0, sizeof me);
    me.players = opt.players;
    me.delay = opt.delay;
    me.slot = opt.player - 1;
    me.blank = !opt.save_own;
    me.base = base;
    me.hz = PORT_RETRACE_HZ;
    memcpy(me.game, host_rom() + 0x3B, 4);
    net_sha1(host_rom(), host_rom_size(), me.rom);
    net_sha1(host_eeprom_bytes(), 512, me.save);
    if (opt.hashes[0] && !(hout = fopen(opt.hashes, "w")))
        host_fatal("--netplay: hashes=%s: can't write it", opt.hashes);
    net_sha1_hex(me.rom, hex);
    host_log("netplay: %s, ROM %s, %d players, delay %d, %s save; %s %s\n", me.game, hex, opt.players, opt.delay,
             opt.save_own ? "own" : "a blank", nm_t ? "in" : "joining", opt.url);
    t = nm_t ? nm_t : nt_open(opt.url, opt.ice, opt.nice, opt.log);
    if (!t)
        host_fatal("--netplay: can't open the transport");
    nm_t = t;
    snprintf(me.id, sizeof me.id, "%s", nt_self_id(t));
    /* (the lobby's links: open already) */
    for (i = 0; i < NT_MAX_LINKS; i++)
        link[i].open = nt_link_open(t, i);
    host_gfx_no_draw = !opt.draw;
    m.t = t, m.ns = NULL, m.rb = NULL, m.link = link, m.slot_link = slot_link, m.local = -1;
    m.status = &status, m.quit = &quit, m.base = base;

    while (!quit) {
        NtEvent ev;
        double now;
        int fed = 0;
        /* ---- the network's events ---- */
        while (!quit && nt_poll(t, &ev) != NT_EV_NONE) {
            Link *l = ev.link >= 0 && ev.link < NT_MAX_LINKS ? &link[ev.link] : NULL;
            switch (ev.type) {
            case NT_EV_ID:
                snprintf(me.id, sizeof me.id, "%s", nt_self_id(t));
                host_log("netplay: in the room as %s\n", me.id);
                break;
            case NT_EV_OPEN:
                if (l) {
                    l->open = 1;
                    host_log("netplay: connected to %s\n", nt_link_id(t, ev.link));
                }
                break;
            case NT_EV_MESSAGE: {
                const uint8_t *b = (const uint8_t *)ev.data;
                if (!l || ev.size < 4)
                    break;
                if (b[0] == 'F' && b[1] == 'H' && b[2] == 1 && b[3] == 1) {
                    host_log("netplay: %s refused the match: %.*s\n", nt_link_id(t, ev.link), (int)ev.size - 4,
                             (const char *)b + 4);
                    if (!ns || l->slot >= 0) {
                        status = 3;
                        quit = 1;
                    }
                    break;
                }
                if (b[0] == 'F' && b[1] == 'H') {
                    Hello h;
                    const char *why;
                    uint8_t r[300];
                    if (l->hello || hello_unpack(&h, b, ev.size))
                        break;
                    why = mismatch(&me, &h);
                    if (!*why && ns)
                        why = "the match has begun without it";
                    if (*why) {
                        int k;
                        host_log("netplay: %s can't play with this peer: %s\n", nt_link_id(t, ev.link), why);
                        k = snprintf((char *)r + 4, sizeof r - 4, "%s", why);
                        r[0] = 'F', r[1] = 'H', r[2] = 1, r[3] = 1;
                        nt_send(t, ev.link, r, 4 + (size_t)k);
                        l->refused = 1;
                        if (!ns) {
                            /* (a peer of this match that isn't this one's: no match) */
                            status = 3;
                            quit = 1;
                        }
                        break;
                    }
                    l->h = h;
                    l->hello = 1;
                    break;
                }
                if (b[0] == 'F' && b[1] == 'N') {
                    if (!ns || l->slot < 0 || gone(l->slot))
                        break;
                    recvd++;
                    if (ns_receive(ns, l->slot, b, ev.size) != 0)
                        host_log("netplay: a bad packet from player %d\n", l->slot + 1);
                    else
                        l->live = 1;
                    break;
                }
                if (b[0] == 'F' && b[1] == 'D' && b[2] == 1) {
                    if (ns && l->slot >= 0)
                        leave_message(&m, l->slot, b, ev.size);
                    break;
                }
                if (b[0] == 'F' && b[1] == 'W' && b[2] == 1 && b[3] == 0 && ev.size >= 12) {
                    /* (a spectator's pull: the frames from its need) */
                    if (get32(b + 8) != base) {
                        static const char why[] = "another boot (the first frame's retrace differs)";
                        uint8_t r[4 + sizeof why] = { 'F', 'B', 1, 2 };
                        memcpy(r + 4, why, sizeof why - 1);
                        nt_send(t, ev.link, r, 4 + sizeof why - 1);
                        break;
                    }
                    if (!l->watcher)
                        host_log("netplay: %s watches\n", nt_link_id(t, ev.link));
                    l->watcher = 1;
                    l->watch_need = get32(b + 4);
                    if (ns)
                        feed(&m, ev.link, l->watch_need);
                    break;
                }
                if (b[0] == 'F' && b[1] == 'B' && b[2] == 1) {
                    /* (the lobby's word from a peer that came late: the match's roster) */
                    if (nm_roster.started)
                        nm_lobby_late(ev.link, b, ev.size);
                    break;
                }
                break;
            }
            case NT_EV_CLOSED:
                if (!l)
                    break;
                l->open = 0;
                if (ns && l->slot >= 0) {
                    if (opt.frames && ns_have(ns, l->slot) >= (uint32_t)opt.frames)
                        break;      /* (it had played to the end) */
                    leave_begin(&m, l->slot, "its connection closed");
                } else if (l->hello)
                    host_log("netplay: %s left before the match\n", nt_link_id(t, ev.link)), l->hello = 0;
                break;
            case NT_EV_ERROR:
                if (!ns) {
                    host_log("netplay: the signaling server (%s): %.*s\n", opt.url, (int)ev.size, ev.data);
                    status = 3;
                    quit = 1;
                } else if (host_verbose)
                    host_log("netplay: the signaling server: %.*s (the match goes on)\n", (int)ev.size, ev.data);
                break;
            }
        }
        if (quit)
            break;
        now = now_ms();
        if (!ns)
            last = now;
        /* ---- the hellos, to every peer not yet heard from in the session ---- */
        if (me.id[0])
            for (i = 0; i < NT_MAX_LINKS; i++) {
                uint8_t b[HELLO_SIZE];
                if (!link[i].open || link[i].refused || link[i].live || link[i].watcher ||
                    now - link[i].hello_sent < 100)
                    continue;
                if (opt.lobby && nm_roster_slot(nt_link_id(t, i)) < 0)
                    continue;   /* (the lobby's spectators and late peers: no hello) */
                nt_send(t, i, b, hello_pack(&me, b));
                link[i].hello_sent = now;
            }
        /* ---- the start: every other player's hello (in the lobby's match,
           the roster's players; one gone already is handed to the CPU) ---- */
        if (!ns) {
            int n = 0, missing[NS_MAXP] = { 0 };
            for (i = 0; i < NT_MAX_LINKS; i++)
                n += link[i].hello && link[i].open;
            if (opt.lobby)
                for (int p = 0; p < opt.players; p++)
                    if (p != opt.player - 1 && nm_roster_gone(p)) {
                        missing[p] = 1;
                        n++;
                    }
            if (n >= opt.players - 1) {
                const char *ids[NS_MAXP];
                int k = 0;
                if (me.slot < 0) {
                    /* (auto: by the ids, sorted) */
                    ids[k++] = me.id;
                    for (i = 0; i < NT_MAX_LINKS && k < opt.players; i++)
                        if (link[i].hello && link[i].open)
                            ids[k++] = link[i].h.id;
                    qsort(ids, (size_t)k, sizeof ids[0], cmp_str);
                    for (int j = 0; j < k; j++) {
                        if (ids[j] == me.id)
                            local = j;
                        for (i = 0; i < NT_MAX_LINKS; i++)
                            if (link[i].hello && link[i].open && ids[j] == link[i].h.id)
                                link[i].slot = j;
                    }
                } else {
                    local = me.slot;
                    for (i = 0, k = 0; i < NT_MAX_LINKS && k < opt.players - 1; i++)
                        if (link[i].hello && link[i].open) {
                            if (link[i].h.slot >= opt.players || slot_link[link[i].h.slot] >= 0 ||
                                missing[link[i].h.slot]) {
                                host_log("netplay: two peers are player %d\n", link[i].h.slot + 1);
                                status = 3;
                                quit = 1;
                                break;
                            }
                            link[i].slot = link[i].h.slot;
                            slot_link[link[i].slot] = i;
                            k++;
                        }
                }
                for (i = 0; i < NS_MAXP; i++)
                    slot_link[i] = -1;
                for (i = 0; i < NT_MAX_LINKS; i++)
                    if (link[i].slot >= 0 && link[i].hello && link[i].open)
                        slot_link[link[i].slot] = i;
                if (quit)
                    break;
                ns = ns_new(opt.players, local, opt.delay);
                rb = ns ? rb_new(ns, opt.rollback, confirmed, NULL) : NULL;
                if (!rb)
                    host_fatal("--netplay: out of memory");
                m.ns = ns, m.rb = rb, m.local = local;
                if (!opt.lobby) {
                    /* (the roster a late peer is told) */
                    memset(&nm_roster, 0, sizeof nm_roster);
                    nm_roster.started = 1;
                    nm_roster.players = opt.players;
                    nm_roster.delay = opt.delay;
                    for (int p = 0; p < opt.players; p++) {
                        NmEntry *e = &nm_roster.e[nm_roster.n++];
                        snprintf(e->id, sizeof e->id, "%s", p == local ? me.id : slot_link[p] >= 0 ?
                                 link[slot_link[p]].h.id : "");
                        e->slot = p;
                        e->ready = 1;
                    }
                }
                host_log("netplay: the match begins: player %d of %d (%.1f s to connect)\n", local + 1, opt.players,
                         (now - start) / 1000);
                for (int p = 0; p < opt.players; p++)
                    if (missing[p])
                        leave_begin(&m, p, "it left before the match began");
                due = now;
            } else {
                if (opt.wait && now - start > opt.wait * 1000.0) {
                    host_log("netplay: no match after %d s (%d of %d other players)\n", opt.wait, n,
                             opt.players - 1);
                    status = 3;
                    break;
                }
                if (now - last_wait_log > 5000) {
                    if (last_wait_log)
                        host_log("netplay: waiting for players (%d of %d)\n", n + 1, opt.players);
                    last_wait_log = now;
                }
                host_video_events();
                if (host_quit_requested())
                    break;
                sleep_ms(2);
                continue;
            }
        }
        /* ---- the players who left: the reports, the decision ---- */
        leave_tick(&m, now);
        if (quit)
            break;
        /* ---- this player's pads, up to the input delay ahead ---- */
        while (ns_next_local(ns) <= frame + (uint32_t)opt.delay &&
               (!opt.frames || ns_next_local(ns) < (uint32_t)opt.frames)) {
            uint32_t f = ns_next_local(ns);
            NsPad d;
            if (opt.live) {
                d.buttons = host_live_buttons[0];
                d.x = host_live_x[0];
                d.y = host_live_y[0];
            } else
                d = host_netplay_gen(opt.script ? 0 : local, base + 1 + f, opt.seed, opt.from);
            ns_local(ns, f, d);
            fed = 1;
        }
        /* ---- a packet to each player: with new input, else every 16 ms ---- */
        for (int p = 0; p < opt.players; p++) {
            uint8_t b[NS_PACKET_MAX];
            Link *l;
            if (p == local || slot_link[p] < 0 || gone(p))
                continue;
            l = &link[slot_link[p]];
            if (!l->open || (!fed && now - l->sent < 16))
                continue;
            l->sent = now;
            {
                size_t n = ns_packet(ns, p, b);
                sent++;
                if (lost())
                    dropped++;
                else
                    send_session(t, slot_link[p], b, n, now);
            }
        }
        lag_flush(t, now);
        /* ---- rollback: a misprediction played again, the frames confirmed ---- */
        if (rb_sync(rb) < 0) {
            host_log("netplay: the run ended at retrace %u\n", host_vi_count);
            break;
        }
        if (match_desync(ns, base, &status))
            break;
        /* ---- the end: once every frame is confirmed and every player has
           all of this one's inputs, and every spectator the frames ---- */
        if (opt.frames && frame >= (uint32_t)opt.frames) {
            int all = rb_confirmed(rb) >= (uint32_t)opt.frames;
            if (!linger)
                linger = now;
            for (int p = 0; p < opt.players; p++)
                if (p != local && !gone(p) && slot_link[p] >= 0 && link[slot_link[p]].open &&
                    ns_acked(ns, p) < ns_next_local(ns))
                    all = 0;
            for (i = 0; i < NT_MAX_LINKS; i++)
                if (link[i].watcher && link[i].open && link[i].watch_need < (uint32_t)opt.frames)
                    all = 0;
            for (int p = 0; p < opt.players; p++) {
                if (lv[p].state == 1)
                    all = 0;    /* (a decision to make, or to hear) */
                for (int q = 0; q < opt.players; q++)
                    if (lv[p].state == 2 && !gone(q) && !lv[p].acked[q])
                        all = 0;    /* (... or to tell) */
            }
            if (all || now - linger > 10000)
                break;
            sleep_ms(2);
            continue;
        }
        /* ---- the next frame, when it is due and every pad is here (or,
           with rollback, it is within the window: predicted) ---- */
        if ((!opt.pace || now >= due) && rb_can_advance(rb)) {
            double t0;
            int behind = opt.pace && now >= due + period;
            /* (catching up: the frames not drawn but the last; a frame is
               the same drawn or not, docs/PORT.md "The TAS") */
            if (opt.draw)
                host_gfx_no_draw = behind;
            undrawn += opt.draw && host_gfx_no_draw;
            t0 = now_ms();
            if (!rb_advance(rb)) {
                host_log("netplay: the run ended at retrace %u\n", host_vi_count);
                break;
            }
            t_frames += now_ms() - t0;
            frame = rb_frame(rb);
            last = now_ms();
            if (opt.draw)
                overlay_tick(ns, rb, local, frame, stalls);
            due += period;
            if (opt.pace && now > due + 4 * period)
                due = now;      /* (fell behind: no more catching up) */
            due += steer(ns, local, period);
            if (opt.die && frame >= (uint32_t)opt.die) {
                /* (a check: gone at once, the others hand this player to the CPU) */
                host_log("netplay: die=%d: leaving at frame %u without a word\n", opt.die, frame);
                fflush(NULL);
                _exit(9);
            }
            continue;
        }
        /* ---- waiting: for the time, or a late pad ---- */
        if (now >= due && opt.pace) {
            if (stall_frame != frame)
                stalls++, stall_frame = frame;
            waited += now - last;
        }
        last = now;
        host_video_events();
        if (host_quit_requested())
            break;
        sleep_ms(opt.pace && due - now > 1 ? (due - now > 4 ? 4 : due - now) : 0.5);
    }
    /* (the hashes of the last frames, which the peers' packets bring) */
    if (ns && !status)
        match_desync(ns, base, &status);
    host_gfx_no_draw = draw_was;
    if (ns)
        host_log("netplay: player %d: %u frames in %.1f s (%.3f ms a frame), %lu waits for a pad (%.0f ms), %lu frames "
                 "not drawn; %lu packets sent (%lu dropped), %lu received; %lu hashes compared with the peers'\n",
                 local + 1, frame, (now_ms() - start) / 1000, frame ? t_frames / frame : 0, stalls, waited, undrawn, sent,
                 dropped, recvd, ns_compared(ns));
    if (rb)
        rb_report(rb, local, (now_ms() - start) / 1000);
    rb_free(rb);
    host_log("netplay: %s\n", status == 0 ? "ok" : status == 1 ? "FAIL: a desync" : status == 2 ? "a player left"
                                                                                                  : "no match");
    if (hout)
        fclose(hout);
    hout = NULL;
    nt_close(t);
    nm_t = NULL;
    ns_free(ns);
    free(clog.pads);
    free(clog.hash);
    memset(&clog, 0, sizeof clog);
    return status;
}

#endif
