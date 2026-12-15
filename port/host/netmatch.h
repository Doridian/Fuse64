/*
 * What netmatch.c (the match), netlobby.c (the lobby before it) and
 * netwatch.c (a spectator's run) share: docs/NETPLAY.md, "The lobby".
 */
#ifndef HOST_NETMATCH_H
#define HOST_NETMATCH_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "../net/session.h"

#define NM_MAX_ICE 8
#define NM_ID 40                /* a signaling server's id, at most (matchbox's: a UUID, 36) */
#define NM_NAME 16
#define NM_SERVER "wss://netplay.doridian.net/fuse64"  /* the signaling server when none is given */
#define NM_STUN "stun:netplay.doridian.net:3478"         /* the STUN server when no ice= is given */
#define NM_MAX_ENTRIES 16       /* the lobby's peers (NT_MAX_LINKS + 1 at most are reachable) */

/* a lobby entry's slot besides a player's 0-3 */
#define NM_ANY 0xFF             /* (a wish: any free slot) */
#define NM_WATCH 0xFD           /* watching: a spectator */
#define NM_WAIT 0xFE            /* waiting for a free slot (the lobby is full) */

typedef struct {
    char url[512], room[256], server[256];
    int players, player, delay, nice, save_own, live, frames, wait, pace, draw, loss, log;
    unsigned seed, from;
    const char *ice[NM_MAX_ICE];
    char hashes[512];
    int rollback, steer;        /* rollback.c's window (-1: auto), frame advantage balancing */
    int lag;                    /* ms the session's packets are held before they are sent (a check) */
    /* phase 5 */
    int lobby;                  /* no players= given: the lobby decides them */
    int host, want, ready, start, late_watch, watch, leave_cpu, die;
    int script, die_decide, die_lobby;                 /* (a check) this peer plays --input's script, whatever its player */
    char name[NM_NAME + 1];
    int screen, overlay;        /* a window's lobby screen (default 1), the match's overlay (default 0) */
    int form;                   /* no room= given, a window: the lobby screen's form asks (netscreen.c) */
    int ready_set;              /* ready= given */
    int gave_up;                /* the lobby: no match after wait= (not back to the form) */
} NmOpt;

extern NmOpt nm_opt;

/* the lobby's roster: the players (slots 0..players-1 once started), the
   spectators and those waiting */
typedef struct {
    char id[NM_ID + 1], name[NM_NAME + 1];
    int slot, ready, host, left;
} NmEntry;

typedef struct {
    int started, delay, players, n;
    uint32_t seq;
    NmEntry e[NM_MAX_ENTRIES];
} NmRoster;

extern NmRoster nm_roster;      /* the match's, once started (netlobby.c, or netmatch.c's start) */

#ifdef PORT_HAVE_RTC
#include "../net/rtc.h"
extern NetTransport *nm_t;      /* the lobby's transport, the match's then */
#endif

/* the lobby (netlobby.c): before the boot, until the host starts the
   match; 0, and nm_opt's players, player (or watch) and delay set from
   the roster, or the run's status (3: no match) */
int nm_lobby(void);
/* a roster's message (the started one: to a late joiner), into b (at
   least NM_ROSTER_MAX bytes): its size */
#define NM_ROSTER_MAX (12 + NM_MAX_ENTRIES * 60)
size_t nm_roster_pack(const NmRoster *r, int state, uint8_t *b);
/* a lobby message to a peer after the start ('F' 'B'): answered */
void nm_lobby_late(int link, const uint8_t *b, size_t n);

/* the started roster's player in slot p: its peer's slot (-1: not a
   player), whether it is gone (its connection closed) */
int nm_roster_slot(const char *id);
int nm_roster_gone(int slot);

/* the page's, the terminal's and the lobby screen's word (netlobby.c):
   what 0 a wish (a slot 0-3, NM_ANY, NM_WATCH), 1 ready (v), 2 start */
void fuse64_lobby(int what, int v);

/* a native window's lobby screen (netscreen.c): begun (1: there is one,
   it takes the window's keys), each turn of the lobby's loop (its choices
   through fuse64_lobby; 1: Leave chosen), a status line (kind 0, 1 good,
   2 bad), the end (the lobby's status: a refusal stays shown a while) */
typedef struct {
    const NmRoster *roster;     /* the host's last (joined: one has come) */
    const char *self;           /* this peer's id ("" before the server's word) */
    int joined, host, can_start, want, ready;
} NmLobbyView;
int nm_screen_begin(void);
int nm_screen_tick(const NmLobbyView *v);
void nm_screen_status(int kind, const char *fmt, ...);
void nm_screen_end(int status, const NmLobbyView *v);
/* the form before the lobby (netscreen.c), in a window when no room= was
   given: the room's code, the server, the name, and Host, Join or Watch
   into nm_opt (room, server, name, host, watch); 0, or 1: the window's
   quit.  nm_form_able: there is a window for it */
int nm_form_able(void);
int nm_form(void);
/* a room's code made up (room=new, the form's New room): 5 of 32 letters
   and digits, none to mistake for another; out: 6 bytes */
void nm_new_code(char *out);
/* the match's overlay (netscreen.c): these lines over the picture (n 0: none) */
void nm_overlay(const char *const *lines, int n);

/* a spectator's run (netwatch.c): the match's confirmed frames, from the
   start, from a player */
int nm_watch_run(void);

/* the players handed to the CPU: from which retrace (~0u: none) */
extern unsigned nm_cpu_from[NS_MAXP];

/* the compatibility of two peers (netmatch.c): the ROM, the version */
typedef struct {
    char game[5];
    uint32_t hz;
    uint8_t rom[20];
    int blank;
} NmCompat;
void nm_compat_self(NmCompat *c);
const char *nm_compat_mismatch(const NmCompat *a, const NmCompat *b);

double nm_now_ms(void);
void nm_sleep_ms(double ms);

static inline void nm_put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static inline uint32_t nm_get32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static inline void nm_put_pad(uint8_t *p, NsPad d) {
    p[0] = (uint8_t)d.buttons;
    p[1] = (uint8_t)(d.buttons >> 8);
    p[2] = (uint8_t)d.x;
    p[3] = (uint8_t)d.y;
}

static inline NsPad nm_get_pad(const uint8_t *p) {
    NsPad d;
    d.buttons = (uint16_t)(p[0] | p[1] << 8);
    d.x = (int8_t)p[2];
    d.y = (int8_t)p[3];
    return d;
}

#endif
