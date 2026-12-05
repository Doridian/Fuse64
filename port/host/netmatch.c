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
 *   room=NAME     the room (a matchbox room: the path; or the whole url, ws://...)
 *   server=URL    the signaling server (default ws://127.0.0.1:3536)
 *   players=N     the players, one a peer (default 2)
 *   player=K|auto this peer's player, 1 to N, or auto (default): by the
 *                 server's ids, sorted
 *   delay=N       the input delay in frames (default 3)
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
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#endif
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
void host_page_wait(double ms);
#endif

#include "../net/session.h"
#include "../net/sha1.h"
#include "host.h"
#include "rollback.h"
#ifdef PORT_HAVE_RTC
#include "../net/rtc.h"
#endif

NsPad host_netplay_gen(int p, unsigned vi, unsigned seed, unsigned from);
extern uint16_t host_live_buttons[4];
extern int8_t host_live_x[4], host_live_y[4];

int host_netplay_active;

#define MAX_ICE 8

static struct {
    char url[512];
    int players, player, delay, nice, save_own, live, frames, wait, pace, draw, loss, log;
    unsigned seed, from;
    const char *ice[MAX_ICE];
    char hashes[512];
    int rollback, steer;        /* rollback.c's window (-1: auto), frame advantage balancing */
    int lag;                    /* ms the session's packets are held before they are sent (a check) */
} opt;

static void parse(const char *spec) {
    static char buf[2048];
    char room[256] = "", server[256] = "ws://127.0.0.1:3536", *p, *next;
    int ice_set = 0;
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
            snprintf(room, sizeof room, "%s", v);
        else if (!strcmp(p, "server"))
            snprintf(server, sizeof server, "%s", v);
        else if (!strcmp(p, "players"))
            opt.players = atoi(v);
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
                if (opt.nice == MAX_ICE)
                    host_fatal("--netplay: %d ice servers at most", MAX_ICE);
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
        else
            host_fatal("--netplay: no key %s", p);
    }
    if (!ice_set)
        opt.ice[opt.nice++] = "stun:stun.l.google.com:19302";
    if (!room[0])
        host_fatal("--netplay: room=NAME (the room every peer of the match joins)");
    if (strstr(room, "://"))
        snprintf(opt.url, sizeof opt.url, "%s", room);
    else
        snprintf(opt.url, sizeof opt.url, "%s%s%s", server, server[strlen(server) - 1] == '/' ? "" : "/", room);
    if (opt.players < 2 || opt.players > NS_MAXP || opt.player < 0 || opt.player > opt.players || opt.delay < 0 ||
        opt.delay > 30 || opt.frames < 0 || opt.loss < 0 || opt.loss > 90 || opt.lag < 0 || opt.lag > 2000 || opt.rollback < -1 || opt.rollback > RB_MAX_WINDOW)
        host_fatal("--netplay: %s: out of range (players 2 to 4, player 1 to players or auto, delay 0 to 30, "
                   "rollback 0 to %d)", spec, RB_MAX_WINDOW);
}

/* before the boot: the controllers plugged in, the save */
void host_netmatch_init(const char *spec) {
#ifndef PORT_HAVE_RTC
    host_fatal("--netplay: this build has no WebRTC transport (libdatachannel: docs/PORT.md, \"Netplay\")");
#endif
    parse(spec);
    host_netplay_active = 1;
    if (host_players < opt.players)
        host_players = opt.players;
    host_eeprom_blank = !opt.save_own;
}

#ifndef PORT_HAVE_RTC

int host_netmatch_run(void) { return 3; }

#else

/* ---- time ----------------------------------------------------------------------------- */

static double now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static void sleep_ms(double ms) {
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

static void put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static uint32_t get32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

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

/* ---- rollback (rollback.c) and the clocks ------------------------------------------------ */

static FILE *hout;
static unsigned hout_base;

/* a frame confirmed: its hash to hashes=FILE */
static void confirmed(void *ctx, uint32_t frame, uint64_t h, const NsPad pads[4]) {
    (void)ctx;
    (void)pads;
    if (hout)
        fprintf(hout, "%u %016llx\n", hout_base + 1 + frame, (unsigned long long)h);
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
        if (p != local && ns_advantage(ns, p, &l, &r)) {
            adv_avg[p] += ((l - r) / 2.0 - adv_avg[p]) / 32;
            if (adv_avg[p] > ahead)
                ahead = adv_avg[p];
        }
    if (ahead < 1)
        return 0;
    steered++;
    return period / 8;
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
    host_log("netplay: %s, ROM %s, %d players, delay %d, %s save; joining %s\n", me.game, hex, opt.players,
             opt.delay, opt.save_own ? "own" : "a blank", opt.url);
    t = nt_open(opt.url, opt.ice, opt.nice, opt.log);
    if (!t)
        host_fatal("--netplay: can't open the transport");
    host_gfx_no_draw = !opt.draw;

    while (!quit) {
        NtEvent ev;
        double now;
        int fed = 0;
        /* ---- the network's events ---- */
        while (nt_poll(t, &ev) != NT_EV_NONE) {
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
                    if (!ns || l->slot < 0)
                        break;
                    recvd++;
                    if (ns_receive(ns, l->slot, b, ev.size) != 0)
                        host_log("netplay: a bad packet from player %d\n", l->slot + 1);
                    else
                        l->live = 1;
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
                    host_log("netplay: player %d left the match at frame %u\n", l->slot + 1, frame);
                    status = status ? status : 2;
                    quit = 1;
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
                if (!link[i].open || link[i].refused || link[i].live || now - link[i].hello_sent < 100)
                    continue;
                nt_send(t, i, b, hello_pack(&me, b));
                link[i].hello_sent = now;
            }
        /* ---- the start: every other player's hello ---- */
        if (!ns) {
            int n = 0;
            for (i = 0; i < NT_MAX_LINKS; i++)
                n += link[i].hello && link[i].open;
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
                            if (link[i].h.slot >= opt.players || slot_link[link[i].h.slot] >= 0) {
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
                host_log("netplay: the match begins: player %d of %d (%.1f s to connect)\n", local + 1, opt.players,
                         (now - start) / 1000);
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
                d = host_netplay_gen(local, base + 1 + f, opt.seed, opt.from);
            ns_local(ns, f, d);
            fed = 1;
        }
        /* ---- a packet to each player: with new input, else every 16 ms ---- */
        for (int p = 0; p < opt.players; p++) {
            uint8_t b[NS_PACKET_MAX];
            Link *l;
            if (p == local || slot_link[p] < 0)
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
           all of this one's inputs ---- */
        if (opt.frames && frame >= (uint32_t)opt.frames) {
            int all = rb_confirmed(rb) >= (uint32_t)opt.frames;
            if (!linger)
                linger = now;
            for (int p = 0; p < opt.players; p++)
                if (p != local && slot_link[p] >= 0 && link[slot_link[p]].open &&
                    ns_acked(ns, p) < ns_next_local(ns))
                    all = 0;
            if (all || now - linger > 5000)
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
            due += period;
            if (opt.pace && now > due + 4 * period)
                due = now;      /* (fell behind: no more catching up) */
            due += steer(ns, local, period);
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
    ns_free(ns);
    return status;
}

#endif
