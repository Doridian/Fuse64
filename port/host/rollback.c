/*
 * Rollback (docs/NETPLAY.md, phase 4; rollback.h has the calls).
 *
 * The present frame is played as soon as it is due, with every pad that
 * hasn't come predicted: the player's last known pad, repeated
 * (ns_predict).  Before a frame played with a prediction, the console's
 * state is saved into a ring of snapshots (one per frame, window + 1 of
 * them; a frame whose pads are all real needs none, since a rollback
 * starts at the first mispredicted frame).  When a player's real pads come
 * (rb_sync), each is compared with the one its frame was played with; at
 * the first that differs the state before that frame is restored and the
 * frames from there to the present are played again with the pads now
 * known, predicting the rest, not drawn and not heard.  At most `window`
 * frames are ever ahead of the confirmed ones; past that the present
 * waits for the pads (the window full: lockstep's wait).
 *
 * A frame is confirmed once every player's pad for it has come and its
 * pads have been checked: the hash kept from when it was last played is
 * then the right one (it was played, or played again, with the real pads
 * after real pads), and it goes to the session (ns_hash, compared with the
 * peers') and to the caller.  Only confirmed frames are hashed into the
 * session, so a desync is never a misprediction.
 *
 * The sound: a frame's sound is heard when the frame is first played, with
 * the pads predicted then; played again, its buffers go to the AI's queue
 * (which the game reads: osAiGetLength) but not to the outputs
 * (host_audio_mute).  So nothing is heard twice and the stream has no
 * gaps; what a misprediction costs is a frame or few of sound that the
 * real pads would have made a little different (a bomb's fuse heard a
 * few frames late), as in GGRS's games.  Holding the sound back until its
 * frame is confirmed would be exact but late by the window (8 frames: 133
 * ms) all the time.  The game's state never depends on it: what is muted is
 * only the host's output, after the AI's queue has taken the buffer.
 */
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "host.h"
#include "rollback.h"

#define RB_RING NS_RING                 /* the pads and hashes of the frames played */

struct Rollback {
    NetSession *ns;
    int window, nring;
    RbConfirmed done;
    void *ctx;
    uint32_t frame;                     /* the present */
    uint32_t confirmed;
    uint32_t verified[NS_MAXP];         /* each player's pads checked below this */
    uint32_t wait_frame;
    uint32_t fault;                     /* rb_fault's frame (~0: none) */
    uint32_t rewind;                    /* rb_rewind's frame (~0: none) */
    HostSnapshot **ring;                /* the state before frame f, in f % nring */
    uint32_t *ring_frame;
    NsPad used[RB_RING][4];             /* the pads frame f was (last) played with */
    uint64_t hash[RB_RING];             /* the state's hash after it */
    uint8_t predicted[RB_RING];         /* the players predicted then */
    RbStats st;
};

static double now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static void set_pads(const NsPad in[4]) {
    HostPad h[4];
    for (int i = 0; i < 4; i++) {
        h[i].buttons = in[i].buttons;
        h[i].x = in[i].x;
        h[i].y = in[i].y;
    }
    host_pads_set(h);
}

Rollback *rb_new(NetSession *ns, int window, RbConfirmed done, void *ctx) {
    Rollback *r;
    if (window < 0 || window > RB_MAX_WINDOW)
        return NULL;
    r = calloc(1, sizeof *r);
    if (!r)
        return NULL;
    r->ns = ns;
    r->window = window;
    r->done = done;
    r->ctx = ctx;
    r->wait_frame = ~0u;
    r->fault = ~0u;
    r->rewind = ~0u;
    if (window > 0) {
        host_scrub_stacks = 1;
        r->nring = window + 1;
        r->ring = calloc((size_t)r->nring, sizeof *r->ring);
        r->ring_frame = calloc((size_t)r->nring, sizeof *r->ring_frame);
        if (!r->ring || !r->ring_frame) {
            rb_free(r);
            return NULL;
        }
    }
    return r;
}

void rb_free(Rollback *r) {
    if (!r)
        return;
    for (int i = 0; i < r->nring && r->ring; i++)
        if (r->ring[i])
            host_snapshot_free(r->ring[i]);
    free(r->ring);
    free(r->ring_frame);
    free(r);
}

uint32_t rb_frame(const Rollback *r) { return r->frame; }
uint32_t rb_confirmed(const Rollback *r) { return r->confirmed; }
const RbStats *rb_stats(const Rollback *r) { return &r->st; }
void rb_fault(Rollback *r, uint32_t frame) { r->fault = frame; }
void rb_rewind(Rollback *r, uint32_t frame) {
    if (frame < r->rewind)
        r->rewind = frame;
}

/* frame f, the console at the boundary before it: 1, or 0 if the run ended */
static int play(Rollback *r, uint32_t f) {
    NsPad pads[4];
    int mask = ns_predict(r->ns, f, pads);
    if (mask) {
        int k = (int)(f % (uint32_t)r->nring);
        double t = now_ms();
        if (!r->ring[k])
            r->ring[k] = host_snapshot_new();
        host_snapshot_save(r->ring[k]);
        r->ring_frame[k] = f;
        r->st.saves++;
        r->st.save_ms += now_ms() - t;
    }
    memcpy(r->used[f % RB_RING], pads, sizeof pads);
    if (f == r->fault) {
        /* (the harness's check: this peer alone plays it otherwise) */
        pads[0].buttons ^= B_A;
        pads[0].x ^= 0x40;
    }
    set_pads(pads);
    if (!host_frame())
        return 0;
    if (host_scrub_stacks)
        host_state_scrub();     /* (state.c: what a rolled-back frame left below the stacks) */
    r->predicted[f % RB_RING] = (uint8_t)mask;
    r->hash[f % RB_RING] = host_state_hash();
    ns_played(r->ns, f);
    return 1;
}

int rb_can_advance(Rollback *r) {
    if (ns_ready(r->ns, r->frame))
        return 1;
    /* (r->confirmed, not the session's: a rollback starts at or after it,
       so its saved state is one of the last window + 1) */
    if (r->window > 0 && r->frame - r->confirmed < (uint32_t)r->window)
        return 1;
    if (r->wait_frame != r->frame) {
        r->wait_frame = r->frame;
        r->st.waits++;
    }
    return 0;
}

/* the frames confirmed now: every pad real and checked */
static void confirm(Rollback *r) {
    uint32_t c = ns_confirmed(r->ns), f;
    if (c > r->frame)
        c = r->frame;
    for (; r->confirmed < c; r->confirmed++) {
        f = r->confirmed;
        ns_hash(r->ns, f, r->hash[f % RB_RING]);
        if (r->done)
            r->done(r->ctx, f, r->hash[f % RB_RING], r->used[f % RB_RING]);
    }
}

int rb_advance(Rollback *r) {
    if (!play(r, r->frame))
        return 0;
    r->st.frames++;
    r->frame++;
    ns_set_frame(r->ns, r->frame);
    /* (confirmed by the next rb_sync, which checks the pads first) */
    r->st.predicted += r->predicted[(r->frame - 1) % RB_RING] != 0;
    return 1;
}

int rb_sync(Rollback *r) {
    uint32_t target = r->frame, f;
    int p, rolled = 0;
    NsPad real[4];
    /* the first frame played with a pad that wasn't the player's */
    for (p = 0; p < NS_MAXP; p++) {
        uint32_t upto = ns_have(r->ns, p);
        if (upto > r->frame)
            upto = r->frame;
        for (f = r->verified[p]; f < upto && f < target; f++) {
            if (!(r->predicted[f % RB_RING] & 1 << p))
                continue;
            ns_pads(r->ns, f, real);
            if (memcmp(&real[p], &r->used[f % RB_RING][p], sizeof real[p])) {
                target = f;
                break;
            }
        }
        if (upto > r->verified[p])
            r->verified[p] = upto;
    }
    /* (rb_rewind: a frame from which the game plays otherwise, a player
       handed to the CPU, not a pad) */
    if (r->rewind < target)
        target = r->rewind;
    r->rewind = ~0u;
    if (target < r->frame) {
        /* (played with a prediction, so saved before it; within the window,
           so its slot is still its own) */
        int k = (int)(target % (uint32_t)r->nring);
        int draw_was = host_gfx_no_draw;
        uint32_t depth = r->frame - target;
        double t = now_ms(), took;
        if (!r->ring || !r->ring[k] || r->ring_frame[k] != target)
            host_fatal("rollback: no state saved before frame %u", target);
        host_snapshot_restore(r->ring[k]);
        host_gfx_no_draw = 1;
        host_audio_mute = 1;
        for (f = target; f < r->frame; f++)
            if (!play(r, f)) {
                host_gfx_no_draw = draw_was;
                host_audio_mute = 0;
                return -1;
            }
        host_gfx_no_draw = draw_was;
        host_audio_mute = 0;
        took = now_ms() - t;
        r->st.rollbacks++;
        r->st.resimulated += depth;
        if (depth > r->st.max_depth)
            r->st.max_depth = depth;
        r->st.resim_ms += took;
        if (took > r->st.max_resim_ms)
            r->st.max_resim_ms = took;
        rolled = 1;
    }
    confirm(r);
    return rolled;
}
