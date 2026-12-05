/*
 * A spectator (docs/NETPLAY.md, "Spectators"): --netplay ...,watch=1, in
 * the lobby or with players=N.  It boots as the players do (the same
 * controllers plugged in, the same save) and plays the match's confirmed
 * frames from the first one, each with the pads every player had in it,
 * so its game is theirs: it sends no input and never rolls back.  The
 * frames come from one player (netmatch.c's feed), the first to answer
 * its pulls: a pull says the frames it has (all below `need`), and the
 * player sends up to 384 from there, each frame's four pads and its
 * state hash, and which players were handed to the CPU from which frame
 * (port/src/netcpu.c then does it here at that frame too).  The pulls
 * repeat every 50 ms, and at once when a batch is in, so a lost message
 * costs only time; if that player leaves, the next to answer feeds it.
 *
 * Coming late, it catches up from the first frame, as fast as it can and
 * not drawn (a frame is about 0.1-0.3 ms undrawn: ten minutes of a match
 * in a few seconds); then it follows the confirmed frames as they come,
 * paced and drawn, about the latency and the input delay behind the
 * players.  A snapshot instead would save the catching up but is the
 * process's own (native pointers: a native and a page can't share one,
 * nor two builds), megabytes to send, and not every build takes one
 * (Windows and macOS don't yet): the replay works
 * everywhere and checks itself, each frame's hash against the player's
 * (a difference: exit 1, DESYNC).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "host.h"
#include "netmatch.h"

#ifdef PORT_HAVE_RTC

#define opt nm_opt
#define put32 nm_put32
#define get32 nm_get32
#define now_ms nm_now_ms

int nm_watch_run(void) {
    NetTransport *t;
    unsigned base = host_vi_count;
    NsPad (*pads)[4] = NULL;
    uint64_t *hash = NULL;
    uint8_t *got = NULL;
    uint32_t cap = 0, have = 0, play = 0, avail = 0, pulled_at = ~0u;
    int feeder = -1, status = -1, had_feeder = 0;
    double start = now_ms(), last_pull = 0, due = 0, period = 1000.0 / PORT_RETRACE_HZ, lost_at = 0;
    unsigned long caught_up = 0, drawn = 0;
    FILE *hout = NULL;
    int draw_was = host_gfx_no_draw;

    if (opt.hashes[0] && !(hout = fopen(opt.hashes, "w")))
        host_fatal("--netplay: hashes=%s: can't write it", opt.hashes);
    t = nm_t ? nm_t : nt_open(opt.url, opt.ice, opt.nice, opt.log);
    if (!t)
        host_fatal("--netplay: can't open the transport");
    nm_t = t;
    host_log("netplay: watching a match of %d players in %s\n", opt.players, opt.url);

    while (status < 0) {
        NtEvent ev;
        double now;
        int pull_now = 0;
        while (status < 0 && nt_poll(t, &ev) != NT_EV_NONE) {
            const uint8_t *b = (const uint8_t *)ev.data;
            switch (ev.type) {
            case NT_EV_MESSAGE:
                if (ev.size >= 4 && b[0] == 'F' && b[1] == 'B' && b[2] == 1 && b[3] == 2) {
                    host_log("netplay: %s refused this spectator: %.*s\n", nt_link_id(t, ev.link), (int)ev.size - 4,
                             (const char *)b + 4);
                    status = 3;
                    break;
                }
                if (ev.size >= 16 && b[0] == 'F' && b[1] == 'W' && b[2] == 1 && b[3] == 1) {
                    uint32_t first = get32(b + 4), n = b[8] | b[9] << 8, ntk = b[10];
                    const uint8_t *q = b + 16;
                    if (ev.size != 16 + ntk * 8 + n * 24 || b[11] != opt.players || ntk > NS_MAXP)
                        break;
                    if (feeder < 0) {
                        feeder = ev.link;
                        had_feeder = 1;
                        host_log("netplay: %s feeds this spectator (%u frames confirmed)\n", nt_link_id(t, ev.link),
                                 get32(b + 12));
                    }
                    if (ev.link != feeder)
                        break;
                    if (get32(b + 12) > avail)
                        avail = get32(b + 12);
                    for (uint32_t i = 0; i < ntk; i++, q += 8)
                        if (q[0] < NS_MAXP && nm_cpu_from[q[0]] == ~0u) {
                            nm_cpu_from[q[0]] = base + 1 + get32(q + 4);
                            host_log("netplay: player %d: the CPU's from frame %u (retrace %u)\n", q[0] + 1,
                                     get32(q + 4), nm_cpu_from[q[0]]);
                        }
                    if (first + n > cap) {
                        uint32_t c = cap ? cap : 4096;
                        while (c < first + n)
                            c *= 2;
                        pads = realloc(pads, c * sizeof *pads);
                        hash = realloc(hash, c * sizeof *hash);
                        got = realloc(got, c);
                        if (!pads || !hash || !got)
                            host_fatal("netplay: out of memory");
                        memset(got + cap, 0, c - cap);
                        cap = c;
                    }
                    for (uint32_t i = 0; i < n; i++, q += 24) {
                        for (int p = 0; p < 4; p++)
                            pads[first + i][p] = nm_get_pad(q + p * 4);
                        hash[first + i] = (uint64_t)get32(q + 16) | (uint64_t)get32(q + 20) << 32;
                        got[first + i] = 1;
                    }
                    while (have < cap && got[have])
                        have++;
                    if (have >= pulled_at)
                        pull_now = 1;
                }
                break;
            case NT_EV_CLOSED:
                if (ev.link == feeder) {
                    host_log("netplay: the player feeding this spectator left\n");
                    feeder = -1;
                    lost_at = now_ms();
                    pull_now = 1;
                }
                break;
            case NT_EV_ERROR:
                if (!had_feeder) {
                    host_log("netplay: the signaling server (%s): %.*s\n", opt.url, (int)ev.size, ev.data);
                    status = 3;
                }
                break;
            }
        }
        if (status >= 0)
            break;
        now = now_ms();
        /* ---- the pull: to the player feeding it, or to every peer until one does ---- */
        if (pull_now || now - last_pull >= 50) {
            uint8_t b[12] = { 'F', 'W', 1, 0 };
            put32(b + 4, have);
            put32(b + 8, base);
            for (int i = 0; i < NT_MAX_LINKS; i++)
                if ((feeder < 0 || i == feeder) && nt_link_open(t, i))
                    nt_send(t, i, b, sizeof b);
            last_pull = now;
            pulled_at = have + 6 * 64;
        }
        /* ---- the frames: as fast as they come while behind, then paced ---- */
        if (play < have) {
            int behind = avail > play + 8 || !opt.pace;
            if (behind || now >= due) {
                HostPad h[4];
                uint64_t mine;
                for (int p = 0; p < 4; p++) {
                    h[p].buttons = pads[play][p].buttons;
                    h[p].x = pads[play][p].x;
                    h[p].y = pads[play][p].y;
                }
                host_pads_set(h);
                host_gfx_no_draw = !opt.draw || behind;
                drawn += !host_gfx_no_draw;
                caught_up += behind;
                if (!host_frame()) {
                    host_log("netplay: the run ended at retrace %u\n", host_vi_count);
                    status = 3;
                    break;
                }
                mine = host_state_hash();
                if (hout)
                    fprintf(hout, "%u %016llx\n", base + 1 + play, (unsigned long long)mine);
                if (mine != hash[play]) {
                    host_log("netplay: DESYNC: the spectator's state hash differs from the players' at frame %u "
                             "(retrace %u)\n", play, base + 1 + play);
                    status = 1;
                    break;
                }
                play++;
                due = behind ? now + period : due + period;
                if (now > due + 4 * period)
                    due = now;
                if (opt.frames && play >= (uint32_t)opt.frames)
                    status = 0;
                continue;
            }
        }
        /* ---- the end: the players gone ---- */
        if (feeder < 0 && had_feeder && now - lost_at > 5000) {
            host_log("netplay: no player left to feed this spectator\n");
            status = 0;
            break;
        }
        if (!had_feeder && opt.wait && now - start > opt.wait * 1000.0) {
            host_log("netplay: no player fed this spectator in %d s\n", opt.wait);
            status = 3;
            break;
        }
        host_video_events();
        if (host_quit_requested())
            status = 0;
        nm_sleep_ms(play < have && due - now > 1 ? (due - now > 4 ? 4 : due - now) : 1);
    }
    host_gfx_no_draw = draw_was;
    host_log("netplay: spectator: %u frames in %.1f s (%lu caught up undrawn, %lu drawn), every hash the players'%s\n",
             play, (now_ms() - start) / 1000, caught_up, drawn, status == 1 ? " but one" : "");
    host_log("netplay: %s\n", status == 0 ? "ok" : status == 1 ? "FAIL: a desync" : "no match");
    if (hout)
        fclose(hout);
    nt_close(t);
    nm_t = NULL;
    free(pads);
    free(hash);
    free(got);
    return status;
}

#endif
