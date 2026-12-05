/*
 * The netplay harness (docs/NETPLAY.md, "The loopback harness" and
 * "Rollback"): main.c runs it in place of its loop with --loopback SPEC or
 * --rollback-test SPEC, from the first frame's boundary after the boot.
 *
 * --loopback: N games (2 to 4) in this process, each a peer of a netplay
 * session (port/net/session.c) with one player, exchanging packets over a
 * simulated link that delays, reorders and loses them.  The game's
 * variables are the process's globals, so the games take turns: each has
 * a snapshot of the whole console (state.c), restored before its frame
 * and saved after it.  A peer plays frame f once every player's pad for f
 * has arrived (delay-based lockstep), so the peers drift apart by up to
 * the input delay and wait for each other; anything of a game's state
 * the snapshot missed would leak from one game into another, and show.
 * Every frame each game's state hash goes into its session (compared
 * there with the peers' as their packets bring them), and the harness
 * compares every game's hash at every frame and, at the end, the games'
 * whole snapshots byte for byte.  A difference fails the run (exit 1).
 *
 * --rollback-test: one game; every E frames from FROM, its state saved,
 * K frames played (their hashes and the state after them kept), the state
 * restored and the same K frames played again: every hash and the whole
 * state after them must be the same.  The snapshot's size and the time to
 * save and restore one are measured.
 *
 * SPEC is key=value pairs separated by commas:
 *   players=N  the players (default 2; --rollback-test: --players's)
 *   frames=N   the session's frames to play (default 2400)
 *   delay=N    the input delay (default 3)
 *   rollback=W rollback (rollback.c): play up to W frames ahead of the
 *              confirmed ones with predicted pads, and again when the real
 *              ones differ (default 0: delay-based lockstep)
 *   loss=P     the link's loss, percent (default 10)
 *   lat=N      the link's latency in frames (default 2), jitter=N more at random (default 2)
 *   seed=N     the link's and the generated players' seed (default 1)
 *   from=N     the generated players' first retrace (default 1300: the battle's arena)
 *   depth=K, every=E  --rollback-test's (default 8, 7)
 *   draw=1     the graphics tasks drawn (default: not, the game's logic alone)
 *   record=FILE  the pads played, as --pads reads them (the cross-host check)
 *   hashes=FILE  the hash at each frame's boundary, as --state-hash writes it
 *   fault=P:F  (the harness's own check) peer P plays frame F with player 1's
 *              A button and stick changed: the run must fail there
 *
 * Player 1's pad is --input's script (the scenarios' battle.<v>.txt: the
 * menus to battle mode and the arena), the others' are made up: nothing
 * until retrace FROM, then the stick held one way or another for 16
 * frames at a time and A and B now and then, from a hash of the seed, the
 * player and the retrace (the same on every host).  With 2 to 4
 * controllers plugged in at boot the battle setup makes those players
 * human.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../net/session.h"
#include "host.h"
#include "rollback.h"

void host_snapshot_report(const HostSnapshot *s);
NsPad host_netplay_gen(int p, unsigned vi, unsigned seed, unsigned from);
void host_netmatch_init(const char *spec);
int host_netmatch_run(void);

static struct {
    int players, frames, delay, loss, lat, jitter, depth, every, draw, fault_peer;
    unsigned seed, from, fault_frame;
    const char *record, *hashes;
    int rollback;
} opt = { 2, 2400, 3, 10, 2, 2, 8, 7, 0, -1, 1, 1300, 0, NULL, NULL, 0 };

static void parse(const char *spec) {
    char buf[1024], *p, *next;
    snprintf(buf, sizeof buf, "%s", spec);
    for (p = buf; p && *p; p = next) {
        char *v;
        next = strchr(p, ',');
        if (next)
            *next++ = 0;
        v = strchr(p, '=');
        static char paths[2][512];
        if (!v)
            host_fatal("netplay: %s: key=value", p);
        *v++ = 0;
        if (!strcmp(p, "players"))
            opt.players = atoi(v);
        else if (!strcmp(p, "frames"))
            opt.frames = atoi(v);
        else if (!strcmp(p, "delay"))
            opt.delay = atoi(v);
        else if (!strcmp(p, "rollback"))
            opt.rollback = atoi(v);
        else if (!strcmp(p, "loss"))
            opt.loss = atoi(v);
        else if (!strcmp(p, "lat"))
            opt.lat = atoi(v);
        else if (!strcmp(p, "jitter"))
            opt.jitter = atoi(v);
        else if (!strcmp(p, "seed"))
            opt.seed = (unsigned)strtoul(v, NULL, 0);
        else if (!strcmp(p, "from"))
            opt.from = (unsigned)strtoul(v, NULL, 0);
        else if (!strcmp(p, "depth"))
            opt.depth = atoi(v);
        else if (!strcmp(p, "every"))
            opt.every = atoi(v);
        else if (!strcmp(p, "draw"))
            opt.draw = atoi(v);
        else if (!strcmp(p, "fault") && sscanf(v, "%d:%u", &opt.fault_peer, &opt.fault_frame) == 2)
            ;
        else if (!strcmp(p, "record"))
            opt.record = strcpy(paths[0], v);
        else if (!strcmp(p, "hashes"))
            opt.hashes = strcpy(paths[1], v);
        else
            host_fatal("netplay: no key %s", p);
    }
    if (opt.players < 1 || opt.players > 4 || opt.frames < 1 || opt.delay < 0 || opt.delay > 60 || opt.depth < 1 ||
        opt.every < 1 || opt.loss < 0 || opt.loss > 90 || opt.lat < 0 || opt.jitter < 0 || opt.rollback < 0 ||
        opt.rollback > RB_MAX_WINDOW)
        host_fatal("netplay: %s: out of range", spec);
}

/* ---- the generated players -------------------------------------------------------- */

static uint32_t mix(uint32_t a, uint32_t b, uint32_t c) {
    uint32_t h = a * 0x9E3779B1u ^ b * 0x85EBCA77u ^ c * 0xC2B2AE3Du;
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 12;
    h *= 0x297A2D39u;
    h ^= h >> 15;
    return h;
}

static int have_script;

/* player p's pad at retrace vi (from: the generated players' first
   retrace; the match's, netmatch.c, too) */
NsPad host_netplay_gen(int p, unsigned vi, unsigned seed, unsigned from) {
    static const int8_t dir[9][2] = { { 0, 0 },    { 80, 0 },  { 56, 56 },  { 0, 80 },  { -56, 56 },
                                      { -80, 0 }, { -56, -56 }, { 0, -80 }, { 56, -56 } };
    NsPad d = { 0, 0, 0 };
    if (p == 0 && have_script) {
        HostPad h;
        host_pad_from_word(&h, host_script_at(vi));
        d.buttons = h.buttons;
        d.x = h.x;
        d.y = h.y;
        return d;
    }
    if (vi < from)
        return d;
    {
        uint32_t r = mix(seed, (uint32_t)p, vi / 16);
        int k = (int)(r % 12);
        if (k < 9) {
            d.x = dir[k][0];
            d.y = dir[k][1];
        }
        if ((mix(seed, (uint32_t)p + 8, vi / 6) & 7) == 0)
            d.buttons |= B_A;
        if ((mix(seed, (uint32_t)p + 16, vi / 6) & 31) == 0)
            d.buttons |= B_B;
    }
    return d;
}

static NsPad gen(int p, unsigned vi) { return host_netplay_gen(p, vi, opt.seed, opt.from); }

static void set_pads(const NsPad in[4]) {
    HostPad h[4];
    for (int i = 0; i < 4; i++) {
        h[i].buttons = in[i].buttons;
        h[i].x = in[i].x;
        h[i].y = in[i].y;
    }
    host_pads_set(h);
}

/* ---- timing ------------------------------------------------------------------------- */

static double now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static struct {
    double save, restore, frame, hash;
    unsigned long saves, restores, frames, hashes;
    size_t max_size;
} tm;

static void t_save(HostSnapshot *s) {
    double t = now_ms();
    host_snapshot_save(s);
    tm.save += now_ms() - t;
    tm.saves++;
    if (host_snapshot_size(s) > tm.max_size)
        tm.max_size = host_snapshot_size(s);
}

static void t_restore(const HostSnapshot *s) {
    double t = now_ms();
    host_snapshot_restore(s);
    tm.restore += now_ms() - t;
    tm.restores++;
}

static int t_frame(void) {
    double t = now_ms();
    int r = host_frame();
    tm.frame += now_ms() - t;
    tm.frames++;
    return r;
}

static uint64_t t_hash(void) {
    double t = now_ms();
    uint64_t h = host_state_hash();
    tm.hash += now_ms() - t;
    tm.hashes++;
    return h;
}

static void t_report(void) {
    char h[64];
    if (tm.hashes)
        snprintf(h, sizeof h, "), its hash %.3f ms", tm.hash / tm.hashes);
    else
        snprintf(h, sizeof h, "; with its hash, and a snapshot when it predicts)");
    host_log("netplay: snapshot %.2f MiB (at most), save %.3f ms, restore %.3f ms (%lu, %lu); a frame %.3f ms (%lu, "
             "%s%s\n",
             tm.max_size / 1048576.0, tm.saves ? tm.save / tm.saves : 0, tm.restores ? tm.restore / tm.restores : 0,
             tm.saves, tm.restores, tm.frames ? tm.frame / tm.frames : 0, tm.frames, opt.draw ? "drawn" : "not drawn",
             h);
}

/* ---- the loopback harness ------------------------------------------------------------- */

typedef struct {
    HostSnapshot *snap;
    NetSession *ns;
    Rollback *rb;
    uint32_t frame;             /* the session's frames played (with rollback: the present) */
    unsigned long stalls;
    int index;
    uint64_t *hash;             /* each confirmed frame's */
} Peer;

static FILE *rec, *hout;
static NsPad last_rec[4];
static unsigned lb_base;

/* a peer's frame confirmed (rollback.c): its hash, and peer 0's pads and
   hash to the files */
static void confirmed(void *ctx, uint32_t frame, uint64_t h, const NsPad pads[4]) {
    Peer *p = ctx;
    int j;
    if (frame < (uint32_t)opt.frames)
        p->hash[frame] = h;
    if (p->index != 0)
        return;
    if (rec && memcmp(pads, last_rec, sizeof last_rec)) {
        HostPad hp[4];
        fprintf(rec, "%u", lb_base + 1 + frame);
        for (j = 0; j < 4; j++) {
            hp[j].buttons = pads[j].buttons;
            hp[j].x = pads[j].x;
            hp[j].y = pads[j].y;
            fprintf(rec, " %08x", (unsigned)host_pad_word(&hp[j]));
        }
        fprintf(rec, "\n");
        memcpy(last_rec, pads, sizeof last_rec);
    }
    if (hout)
        fprintf(hout, "%u %016llx\n", lb_base + 1 + frame, (unsigned long long)h);
}

typedef struct {
    unsigned long at;           /* the tick it arrives at */
    int from, to;
    size_t n;
    uint8_t b[NS_PACKET_MAX];
} Packet;

static uint32_t rng_state;
static uint32_t rnd(void) {
    rng_state = rng_state * 1664525u + 1013904223u;
    return mix(rng_state, 0, 0);
}

static int loopback(void) {
    Peer peer[4];
    int np = opt.players, i, j, fail = 0;
    unsigned base = host_vi_count;     /* the session's frame k is retrace base + 1 + k */
    uint64_t *hash[4];
    uint32_t checked = 0;
    unsigned long tick, sent = 0, lost = 0, maxq = 0;
    Packet *q = NULL;
    size_t nq = 0, capq = 0;
    int cur = 0;
    lb_base = base;
    host_scrub_stacks = 1;     /* (state.c: the games share the stacks' dead bytes) */
    if (np < 2)
        host_fatal("--loopback: players=2 to 4");
    if (opt.record && !(rec = fopen(opt.record, "w")))
        host_fatal("--loopback: record=%s: can't write it", opt.record);
    if (opt.hashes && !(hout = fopen(opt.hashes, "w")))
        host_fatal("--loopback: hashes=%s: can't write it", opt.hashes);
    if (rec)
        fprintf(rec, "# fuse64 --loopback's pads (--pads), %d players\n", np);
    memset(last_rec, 0xFF, sizeof last_rec);
    rng_state = opt.seed;
    for (i = 0; i < np; i++) {
        peer[i].snap = host_snapshot_new();
        peer[i].ns = ns_new(np, i, opt.delay);
        peer[i].frame = 0;
        peer[i].stalls = 0;
        peer[i].index = i;
        hash[i] = calloc((size_t)opt.frames, sizeof *hash[i]);
        peer[i].hash = hash[i];
        peer[i].rb = peer[i].ns ? rb_new(peer[i].ns, opt.rollback, confirmed, &peer[i]) : NULL;
        if (!peer[i].ns || !hash[i] || !peer[i].rb)
            host_fatal("--loopback: out of memory");
        if (i == opt.fault_peer)
            rb_fault(peer[i].rb, opt.fault_frame);
        /* (every game from the boot's state: as each peer's own boot,
           which is the same everywhere) */
        t_save(peer[i].snap);
    }
    host_snapshot_report(peer[0].snap);
    for (tick = 0;; tick++) {
        size_t k;
        int done = 1;
        /* the packets that arrive now, in the order they arrive */
        for (k = 0; k < nq;) {
            if (q[k].at <= tick) {
                if (ns_receive(peer[q[k].to].ns, q[k].from, q[k].b, q[k].n) != 0)
                    host_fatal("--loopback: a bad packet");
                q[k] = q[--nq];
            } else
                k++;
        }
        /* each peer: its player's pads up to the input delay, a packet to
           every other peer */
        for (i = 0; i < np; i++) {
            while (ns_next_local(peer[i].ns) <= peer[i].frame + (uint32_t)opt.delay &&
                   ns_next_local(peer[i].ns) < (uint32_t)opt.frames)
                ns_local(peer[i].ns, ns_next_local(peer[i].ns), gen(i, base + 1 + ns_next_local(peer[i].ns)));
            for (j = 0; j < np; j++) {
                if (j == i)
                    continue;
                if (nq == capq) {
                    capq = capq ? capq * 2 : 64;
                    q = realloc(q, capq * sizeof *q);
                    if (!q)
                        host_fatal("--loopback: out of memory");
                }
                q[nq].n = ns_packet(peer[i].ns, j, q[nq].b);
                q[nq].from = i;
                q[nq].to = j;
                q[nq].at = tick + 1 + (unsigned long)opt.lat + (opt.jitter ? rnd() % (unsigned)(opt.jitter + 1) : 0);
                sent++;
                if ((int)(rnd() % 100) < opt.loss)
                    lost++;
                else
                    nq++;
            }
        }
        if (nq > maxq)
            maxq = nq;
        /* each peer: a misprediction played again (rollback), then its next
           frame if every pad for it is here (or, with rollback, within the
           window); the console is each peer's in turn */
        for (i = 0; i < np; i++) {
            Peer *p = &peer[i];
            int rolled, played = 0;
            if (rb_confirmed(p->rb) >= (uint32_t)opt.frames)
                continue;
            done = 0;
            rolled = rb_sync(p->rb);
            if (rolled < 0)
                host_fatal("--loopback: the run ended at retrace %u", host_vi_count);
            if (rolled)
                cur = i;    /* (the state restored was this peer's own) */
            if (rb_frame(p->rb) < (uint32_t)opt.frames) {
                if (rb_can_advance(p->rb)) {
                    if (cur != i)
                        t_restore(p->snap);
                    cur = i;
                    {
                        /* (a frame, its hash, and its snapshot when it predicts) */
                        double t = now_ms();
                        if (!rb_advance(p->rb))
                            host_fatal("--loopback: the run ended at retrace %u", host_vi_count);
                        tm.frame += now_ms() - t;
                        tm.frames++;
                    }
                    played = 1;
                } else
                    p->stalls++;
            }
            p->frame = rb_frame(p->rb);
            if (rolled || played)
                t_save(p->snap);
        }
        /* every game's hash at every frame they have all played */
        {
            uint32_t m = rb_confirmed(peer[0].rb);
            for (i = 1; i < np; i++)
                if (rb_confirmed(peer[i].rb) < m)
                    m = rb_confirmed(peer[i].rb);
            if (m > (uint32_t)opt.frames)
                m = (uint32_t)opt.frames;
            for (; checked < m; checked++)
                for (i = 1; i < np; i++)
                    if (hash[i][checked] != hash[0][checked]) {
                        host_log("netplay: DESYNC at frame %u (retrace %u): peer 0 %016llx, peer %d %016llx\n",
                                 checked, base + 1 + checked, (unsigned long long)hash[0][checked], i,
                                 (unsigned long long)hash[i][checked]);
                        fail = 1;
                        break;
                    }
            if (fail)
                break;
        }
        if (done)
            break;
        if (tick > (unsigned long)opt.frames * 50 + 1000)
            host_fatal("--loopback: no progress (a deadlock) at tick %lu", tick);
    }
    for (i = 0; i < np && !fail; i++) {
        uint32_t f;
        int who;
        if (ns_desync(peer[i].ns, &f, &who)) {
            host_log("netplay: peer %d's session saw peer %d's hash differ at frame %u\n", i, who, f);
            fail = 1;
        }
    }
    if (!fail) {
        /* the games' whole state at the end, byte for byte */
        char why[2048];
        for (i = 1; i < np; i++)
            if (host_snapshot_cmp(peer[0].snap, peer[i].snap, why, sizeof why)) {
                host_log("netplay: DESYNC: peer 0's and peer %d's states differ after frame %d: %s\n", i, opt.frames,
                         why);
                fail = 1;
            }
    }
    for (i = 0; i < np; i++) {
        const RbStats *st = rb_stats(peer[i].rb);
        host_log("netplay: peer %d: %u frames, %lu ticks waited, %lu hashes compared in its session\n", i,
                 peer[i].frame, peer[i].stalls, ns_compared(peer[i].ns));
        if (opt.rollback)
            host_log("netplay: peer %d: rollback %d: %lu frames predicted, %lu rollbacks (%.2f a second of play), "
                     "%lu frames played again (%u at most at once), %.3f ms a rollback, %.3f ms at most; %lu "
                     "snapshots, %.3f ms each\n",
                     i, opt.rollback, st->predicted, st->rollbacks, st->rollbacks * (double)PORT_RETRACE_HZ / opt.frames,
                     st->resimulated, st->max_depth, st->rollbacks ? st->resim_ms / st->rollbacks : 0,
                     st->max_resim_ms, st->saves, st->saves ? st->save_ms / st->saves : 0);
    }
    host_log("netplay: %lu ticks, %lu packets sent, %lu lost, %lu in flight at most; %u frames' hashes compared "
             "across the %d games\n",
             tick, sent, lost, maxq, checked, np);
    t_report();
    host_log("netplay: %s\n", fail ? "FAIL" : "ok: every game the same at every frame");
    if (rec)
        fclose(rec);
    if (hout)
        fclose(hout);
    rec = hout = NULL;
    for (i = 0; i < np; i++) {
        host_snapshot_free(peer[i].snap);
        rb_free(peer[i].rb);
        ns_free(peer[i].ns);
        free(hash[i]);
    }
    free(q);
    return fail;
}

/* ---- the rollback smoke test ----------------------------------------------------------- */

static int rollback_test(void) {
    HostSnapshot *s = host_snapshot_new(), *t1 = host_snapshot_new(), *t2 = host_snapshot_new();
    uint64_t *h = calloc((size_t)opt.depth, sizeof *h);
    unsigned base = host_vi_count;
    int fail = 0, k, n = 0;
    FILE *hout = NULL;
    if (!h)
        host_fatal("--rollback-test: out of memory");
    if (opt.hashes && !(hout = fopen(opt.hashes, "w")))
        host_fatal("--rollback-test: hashes=%s: can't write it", opt.hashes);
    while ((int)(host_vi_count - base) < opt.frames && !fail) {
        NsPad pads[4];
        unsigned vi = host_vi_count;
        if (vi + 1 >= opt.from && (vi + 1 - opt.from) % (unsigned)opt.every == 0) {
            char why[2048];
            t_save(s);
            for (k = 0; k < opt.depth; k++) {
                for (int p = 0; p < 4; p++)
                    pads[p] = gen(p, host_vi_count + 1);
                set_pads(pads);
                if (!t_frame())
                    host_fatal("--rollback-test: the run ended at retrace %u", host_vi_count);
                h[k] = t_hash();
            }
            t_save(t1);
            t_restore(s);
            if (host_vi_count != vi)
                host_fatal("--rollback-test: the restore gave retrace %u, not %u", host_vi_count, vi);
            for (k = 0; k < opt.depth && !fail; k++) {
                uint64_t again;
                for (int p = 0; p < 4; p++)
                    pads[p] = gen(p, host_vi_count + 1);
                set_pads(pads);
                if (!t_frame())
                    host_fatal("--rollback-test: the run ended at retrace %u", host_vi_count);
                again = t_hash();
                if (again != h[k]) {
                    host_log("netplay: ROLLBACK DIFFERS: from retrace %u, frame %d again (retrace %u): %016llx, "
                             "first %016llx\n",
                             vi, k + 1, host_vi_count, (unsigned long long)again, (unsigned long long)h[k]);
                    fail = 1;
                }
            }
            if (!fail) {
                t_save(t2);
                if (host_snapshot_cmp(t1, t2, why, sizeof why)) {
                    host_log("netplay: ROLLBACK DIFFERS: the state %d frames after retrace %u: %s\n", opt.depth, vi,
                             why);
                    fail = 1;
                }
            }
            if (hout)
                for (k = 0; k < opt.depth; k++)
                    fprintf(hout, "%u %016llx\n", vi + 1 + k, (unsigned long long)h[k]);
            n++;
            continue;
        }
        for (int p = 0; p < 4; p++)
            pads[p] = gen(p, vi + 1);
        set_pads(pads);
        if (!t_frame())
            host_fatal("--rollback-test: the run ended at retrace %u", host_vi_count);
        if (hout)
            fprintf(hout, "%u %016llx\n", host_vi_count, (unsigned long long)t_hash());
    }
    host_snapshot_report(s);
    host_log("netplay: %d rollbacks of %d frames, every %d from retrace %u, to retrace %u\n", n, opt.depth, opt.every,
             opt.from, host_vi_count);
    t_report();
    host_log("netplay: %s\n", fail ? "FAIL" : "ok: every frame played again the same");
    if (hout)
        fclose(hout);
    host_snapshot_free(s);
    host_snapshot_free(t1);
    host_snapshot_free(t2);
    free(h);
    return fail;
}

/* before the boot: the SPEC, the controllers plugged in (the game asks at
   boot), the pads the harness's (blank until it sets them) */
void host_netplay_init(const char *mode, const char *spec) {
    static const HostPad none[4];
    if (!strcmp(mode, "netplay")) {
        host_netmatch_init(spec);
        host_pads_set(none);
        return;
    }
    if (!strcmp(mode, "rollback-test"))
        opt.players = host_players > 1 ? host_players : 4;
    parse(spec);
    if (host_players < opt.players)
        host_players = opt.players;
    host_pads_set(none);
}

int host_netplay_run(const char *mode, const char *spec) {
    (void)spec;
    have_script = host_input_script != NULL;
    if (!strcmp(mode, "netplay"))
        return host_netmatch_run();
    host_gfx_no_draw = !opt.draw;
    if (!strcmp(mode, "loopback"))
        return loopback();
    return rollback_test();
}
