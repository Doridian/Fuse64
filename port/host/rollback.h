/*
 * Rollback (docs/NETPLAY.md, phase 4): a netplay session's frames played
 * ahead of the peers' pads, and played again when they come and differ.
 * rollback.c has the model.  The loopback harness (netplay.c) and a match
 * (netmatch.c) drive it the same way: give the local pads to the session,
 * give it the packets that came, then
 *
 *   rb_sync      a misprediction: the state restored, the frames played
 *                again to the present (not drawn, not heard); every frame
 *                newly confirmed to the session (its hash) and to `done`
 *   rb_can_advance / rb_advance  the present frame, when every pad for it
 *                is here or it is within the window (predicting)
 *
 * A window of 0 is delay-based lockstep: a frame waits for every pad, as
 * before phase 4.
 */
#ifndef HOST_ROLLBACK_H
#define HOST_ROLLBACK_H

#include <stdint.h>

#include "../net/session.h"

#define RB_MAX_WINDOW 60

typedef struct Rollback Rollback;

/* a frame confirmed: its state hash after it and the pads it was played with */
typedef void (*RbConfirmed)(void *ctx, uint32_t frame, uint64_t hash, const NsPad pads[4]);

typedef struct {
    unsigned long frames;           /* frames played the first time */
    unsigned long predicted;        /* ... of them with a pad predicted */
    unsigned long rollbacks;        /* mispredictions: the state restored */
    unsigned long resimulated;      /* frames played again */
    unsigned max_depth;             /* the most frames played again at once */
    double resim_ms, max_resim_ms;  /* the time a rollback took (restore and frames), all and the worst */
    unsigned long saves;            /* snapshots taken */
    double save_ms;
    unsigned long waits;            /* rb_can_advance said no: the window was full */
} RbStats;

/* window: the most frames played ahead of the confirmed ones (0 to
   RB_MAX_WINDOW); the session's frame 0 is the next host_frame */
Rollback *rb_new(NetSession *ns, int window, RbConfirmed done, void *ctx);
void rb_free(Rollback *r);

uint32_t rb_frame(const Rollback *r);       /* the present: the next frame to play */
uint32_t rb_confirmed(const Rollback *r);   /* frames below this confirmed (to the session and `done`) */
const RbStats *rb_stats(const Rollback *r);
/* (the loopback harness's own check) frame played with player 1's A
   button and stick changed, every time it is played */
void rb_fault(Rollback *r, uint32_t frame);
/* the frames from frame on played again at the next rb_sync (if they were
   played): the game plays them otherwise than it did (a player handed to
   the CPU from there, netmatch.c), whatever their pads; frame must have
   been played with a prediction (so saved before) and within the window */
void rb_rewind(Rollback *r, uint32_t frame);

/* 1 if it played frames again (the console's state is this session's
   present), 0 if not, -1 if the run ended */
int rb_sync(Rollback *r);
int rb_can_advance(Rollback *r);
/* the present frame, drawn as host_gfx_no_draw says: 1, or 0 if the run ended */
int rb_advance(Rollback *r);

#endif
