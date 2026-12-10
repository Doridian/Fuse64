/*
 * The lobby (docs/NETPLAY.md, "The lobby"; docs/PORT.md, "Netplay"):
 * --netplay without players=, before the boot.  The peers meet in a room
 * of the signaling server (its code is the room's name: room=new makes
 * one up), connect to each other as for a match (rtc.c), and one of them,
 * the host (host=1), keeps the roster: who is in, each one's battle-mode
 * player (slot=K, or the first free one), who watches (watch=1) and who
 * waits for a slot (a fifth), and who is ready.  Every peer sends the host
 * a join every 250 ms (its wish, ready or not, its name, its game and ROM:
 * a peer whose aren't the host's is refused), and the host sends every
 * peer the roster every 500 ms and whenever it changes.  The host starts
 * the match (start=N: once N players are in and ready; or by hand, the
 * page's Start or "start" on the terminal): the players are numbered from
 * 1 in their slots' order, and the started roster goes to every peer,
 * which then boots with that many controllers plugged in and plays the
 * match (netmatch.c: the hellos, the session from the boot's first frame,
 * the same frame for everyone) or watches it (netwatch.c).  A peer that
 * comes later, or waited for a slot, is told the started roster and
 * refused (exit 3), or watches with late=watch; a player that leaves
 * before the match begins is handed to the CPU from its first frame.
 * The host leaving before the start hands the lobby to the lowest id of
 * its last roster still in (take_over); with no one, the lobby ends
 * (exit 3).
 *
 * The messages, on the data channels as the match's ('F' 'B' 1 kind):
 *   kind 0, a join:   4 u8 wish (0-3 a slot, 0xFF any, 0xFD watch), u8 flags (1 ready,
 *                     2 the host), 0, 0; 8 game code[4], 12 u32 retrace Hz, 16 ROM SHA-1[20],
 *                     36 0[20], 56 u8 a blank save, 0, 0, 0, 60 name[16]
 *   kind 1, the roster: 4 u8 state (0 the lobby, 1 started), u8 delay, u8 entries,
 *                     u8 players (started), 8 u32 its change count, 12 entries of 60 bytes:
 *                     id[40], name[16], u8 slot (0-3, 0xFD watching, 0xFE waiting),
 *                     u8 flags (1 ready, 2 the host), 0, 0
 *   kind 2, a refusal: its reason from 4 (text)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
#include <sys/select.h>
#include <unistd.h>
#define LOBBY_TERMINAL 1
#endif
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <unistd.h>
#endif

#include "host.h"
#include "netmatch.h"

#define opt nm_opt

/* the page's and the terminal's word: a wish (-2: none new), ready (-1:
   none new), start */
static int ctl_want = -2, ctl_ready = -1, ctl_start;

#ifdef __EMSCRIPTEN__
EMSCRIPTEN_KEEPALIVE
#endif
void fuse64_lobby(int what, int v) {
    if (what == 0)
        ctl_want = v;
    else if (what == 1)
        ctl_ready = v != 0;
    else if (what == 2)
        ctl_start = 1;
}

#ifndef PORT_HAVE_RTC

int nm_lobby(void) { return 3; }
int nm_watch_run(void) { return 3; }
void nm_lobby_late(int link, const uint8_t *b, size_t n) { (void)link, (void)b, (void)n; }
size_t nm_roster_pack(const NmRoster *r, int state, uint8_t *b) { (void)r, (void)state, (void)b; return 0; }
int nm_roster_slot(const char *id) { (void)id; return -1; }
int nm_roster_gone(int slot) { (void)slot; return 0; }

#else

#define put32 nm_put32
#define get32 nm_get32
#define now_ms nm_now_ms

/* ---- the messages ------------------------------------------------------------------------ */

#define JOIN_SIZE 76

typedef struct {
    int want, ready, host;
    NmCompat c;
    char name[NM_NAME + 1];
} Join;

static size_t join_pack(const Join *j, uint8_t *b) {
    memset(b, 0, JOIN_SIZE);
    b[0] = 'F', b[1] = 'B', b[2] = 1, b[3] = 0;
    b[4] = (uint8_t)j->want;
    b[5] = (uint8_t)((j->ready ? 1 : 0) | (j->host ? 2 : 0));
    memcpy(b + 8, j->c.game, 4);
    put32(b + 12, j->c.hz);
    memcpy(b + 16, j->c.rom, 20);
    b[56] = (uint8_t)(j->c.blank ? 1 : 0);
    memcpy(b + 60, j->name, strlen(j->name));
    return JOIN_SIZE;
}

static int join_unpack(Join *j, const uint8_t *b, size_t n) {
    if (n != JOIN_SIZE || b[0] != 'F' || b[1] != 'B' || b[2] != 1 || b[3] != 0)
        return -1;
    memset(j, 0, sizeof *j);
    j->want = b[4];
    j->ready = b[5] & 1;
    j->host = (b[5] & 2) != 0;
    memcpy(j->c.game, b + 8, 4);
    j->c.hz = get32(b + 12);
    memcpy(j->c.rom, b + 16, 20);
    j->c.blank = b[56] & 1;
    memcpy(j->name, b + 60, NM_NAME);
    return 0;
}

size_t nm_roster_pack(const NmRoster *r, int state, uint8_t *b) {
    uint8_t *q = b + 12;
    b[0] = 'F', b[1] = 'B', b[2] = 1, b[3] = 1;
    b[4] = (uint8_t)state;
    b[5] = (uint8_t)r->delay;
    b[6] = (uint8_t)r->n;
    b[7] = (uint8_t)r->players;
    put32(b + 8, r->seq);
    for (int i = 0; i < r->n; i++, q += 60) {
        memset(q, 0, 60);
        memcpy(q, r->e[i].id, strlen(r->e[i].id));
        memcpy(q + 40, r->e[i].name, strlen(r->e[i].name));
        q[56] = (uint8_t)r->e[i].slot;
        q[57] = (uint8_t)((r->e[i].ready ? 1 : 0) | (r->e[i].host ? 2 : 0));
    }
    return (size_t)(q - b);
}

static int roster_unpack(NmRoster *r, const uint8_t *b, size_t n) {
    const uint8_t *q = b + 12;
    if (n < 12 || b[0] != 'F' || b[1] != 'B' || b[2] != 1 || b[3] != 1 || b[6] > NM_MAX_ENTRIES ||
        n != 12 + (size_t)b[6] * 60 || b[7] > NS_MAXP)
        return -1;
    memset(r, 0, sizeof *r);
    r->started = b[4] == 1;
    r->delay = b[5];
    r->n = b[6];
    r->players = b[7];
    r->seq = get32(b + 8);
    for (int i = 0; i < r->n; i++, q += 60) {
        memcpy(r->e[i].id, q, NM_ID);
        memcpy(r->e[i].name, q + 40, NM_NAME);
        r->e[i].slot = q[56];
        r->e[i].ready = q[57] & 1;
        r->e[i].host = (q[57] & 2) != 0;
    }
    return 0;
}

static void refuse(NetTransport *t, int link, const char *why) {
    uint8_t b[300] = { 'F', 'B', 1, 2 };
    int k = snprintf((char *)b + 4, sizeof b - 4, "%s", why);
    nt_send(t, link, b, 4 + (size_t)k);
}

/* ---- the host's book ---------------------------------------------------------------------- */

typedef struct {
    NmEntry e;
    int want, link;             /* link: -1 for the host itself */
} Book;

static Book book[NM_MAX_ENTRIES];
static int nbook;

static Book *book_find(const char *id) {
    for (int i = 0; i < nbook; i++)
        if (!strcmp(book[i].e.id, id))
            return &book[i];
    return NULL;
}

static void book_remove(const char *id) {
    for (int i = 0; i < nbook; i++)
        if (!strcmp(book[i].e.id, id)) {
            memmove(&book[i], &book[i + 1], (size_t)(nbook - i - 1) * sizeof book[0]);
            nbook--;
            return;
        }
}

/* the slots: each wish for a slot of its own, first come first served,
   then the rest in the order they came to the first free slots; no slot
   free: waiting */
static void assign(void) {
    int used[NS_MAXP] = { 0 };
    for (int i = 0; i < nbook; i++)
        book[i].e.slot = -1;
    for (int i = 0; i < nbook; i++)
        if (book[i].want < NS_MAXP && !used[book[i].want])
            book[i].e.slot = book[i].want, used[book[i].want] = 1;
    for (int i = 0; i < nbook; i++) {
        if (book[i].e.slot >= 0)
            continue;
        if (book[i].want == NM_WATCH) {
            book[i].e.slot = NM_WATCH;
            continue;
        }
        book[i].e.slot = NM_WAIT;
        for (int s = 0; s < NS_MAXP; s++)
            if (!used[s]) {
                book[i].e.slot = s, used[s] = 1;
                break;
            }
    }
}

static void book_roster(NmRoster *r) {
    uint32_t seq = r->seq;
    memset(r, 0, sizeof *r);
    r->seq = seq;
    r->delay = opt.delay;
    r->n = nbook;
    for (int i = 0; i < nbook; i++) {
        r->e[i] = book[i].e;
        if (r->e[i].slot < NS_MAXP)
            r->players++;
    }
}

/* the started roster: the players numbered from 0 in their slots' order */
static int book_start(NmRoster *r) {
    int k = 0;
    book_roster(r);
    for (int s = 0; s < NS_MAXP; s++)
        for (int i = 0; i < r->n; i++)
            if (r->e[i].slot == s) {
                r->e[i].slot = k++;
                break;
            }
    r->players = k;
    r->started = 1;
    r->seq++;
    return k;
}

/* ---- what is shown: the log's line, the page's form ------------------------------------- */

static void clean_name(char *s) {
    for (; *s; s++)
        if (!((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') || *s == ' ' ||
              *s == '-' || *s == '_' || *s == '.'))
            *s = '_';
}

#if defined(__EMSCRIPTEN__) && defined(PORT_WASM_WEB)
EM_JS(void, lobby_page, (const char *json), {
    if (Module.netplayLobby)
        Module.netplayLobby(JSON.parse(UTF8ToString(json)));
});
#endif

static void show(const NmRoster *r, const char *self, int is_host, int can_start) {
    char line[2048], json[4096];
    size_t n = 0, j = 0;
    n += (size_t)snprintf(line + n, sizeof line - n, "netplay: lobby %s:", opt.room);
    j += (size_t)snprintf(json + j, sizeof json - j, "{\"room\":\"%s\",\"host\":%d,\"canStart\":%d,\"started\":%d,"
                          "\"entries\":[", opt.room, is_host, can_start, r->started);
    for (int i = 0; i < r->n && n < sizeof line - 200 && j < sizeof json - 300; i++) {
        const NmEntry *e = &r->e[i];
        char nm[NM_NAME + 1], who[16];
        snprintf(nm, sizeof nm, "%s", e->name);
        clean_name(nm);
        if (e->slot < NS_MAXP)
            snprintf(who, sizeof who, "player %d", e->slot + 1);
        else
            snprintf(who, sizeof who, "%s", e->slot == NM_WATCH ? "watching" : "waiting");
        n += (size_t)snprintf(line + n, sizeof line - n, "%s %s %s%.8s%s%s%s%s", i ? " |" : "", who, nm,
                              nm[0] ? " (" : "", e->id, nm[0] ? ")" : "", e->host ? " host" : "",
                              !strcmp(e->id, self) ? " (this peer)" : "");
        if (e->slot < NS_MAXP)
            n += (size_t)snprintf(line + n, sizeof line - n, "%s", e->ready ? ", ready" : ", not ready");
        j += (size_t)snprintf(json + j, sizeof json - j,
                              "%s{\"id\":\"%.8s\",\"name\":\"%s\",\"slot\":%d,\"watch\":%d,\"wait\":%d,\"ready\":%d,"
                              "\"host\":%d,\"self\":%d}", i ? "," : "", e->id, nm, e->slot < NS_MAXP ? e->slot + 1 : 0,
                              e->slot == NM_WATCH, e->slot == NM_WAIT, e->ready, e->host, !strcmp(e->id, self));
    }
    snprintf(json + j, sizeof json - j, "]}");
    host_log("%s\n", line);
#if defined(__EMSCRIPTEN__) && defined(PORT_WASM_WEB)
    lobby_page(json);
#else
    (void)json;
#endif
}

/* ---- the terminal ------------------------------------------------------------------------ */

#ifdef LOBBY_TERMINAL
static void terminal(void) {
    static int off = -1;
    fd_set f;
    struct timeval tv = { 0, 0 };
    char buf[256], *p, *nl;
    ssize_t n;
    if (off < 0) {
        off = !isatty(0);
        if (!off)
            host_log("netplay: the lobby's words (then Enter): ready, wait (not ready), slot N, slot any, watch%s\n",
                     opt.host ? ", start" : "");
    }
    if (off)
        return;
    FD_ZERO(&f);
    FD_SET(0, &f);
    if (select(1, &f, NULL, NULL, &tv) <= 0)
        return;
    n = read(0, buf, sizeof buf - 1);
    if (n <= 0) {
        off = 1;
        return;
    }
    buf[n] = 0;
    for (p = buf; *p; p = nl ? nl + 1 : p + strlen(p)) {
        nl = strchr(p, '\n');
        if (nl)
            *nl = 0;
        if (!strcmp(p, "ready"))
            ctl_ready = 1;
        else if (!strcmp(p, "wait"))
            ctl_ready = 0;
        else if (!strcmp(p, "watch"))
            ctl_want = NM_WATCH;
        else if (!strcmp(p, "slot any"))
            ctl_want = NM_ANY;
        else if (!strncmp(p, "slot ", 5) && atoi(p + 5) >= 1 && atoi(p + 5) <= NS_MAXP)
            ctl_want = atoi(p + 5) - 1;
        else if (!strcmp(p, "start"))
            ctl_start = 1;
        else if (*p)
            host_log("netplay: the lobby: no word \"%s\"\n", p);
        if (!nl)
            break;
    }
}
#else
static void terminal(void) {}
#endif

/* ---- the host's handover ----------------------------------------------------------------- */

/* The host gone before the start: the lowest id of the last roster's
   others still connected (to this peer; self counts as connected) takes
   it over.  Every peer works it out from the same roster, so they agree
   unless they disagree on who is still connected; then two hosts meet
   and the smaller id keeps the lobby, as for any two hosts.  The new host
   starts its book from that roster (each player keeping its slot, each
   one's readiness, the roster's input delay) and the joins go on from
   there.  "" when the roster has no one else (no lobby). */
static const char *successor(NetTransport *t, const NmRoster *r, const char *old, const char *self) {
    const char *best = NULL;
    for (int i = 0; i < r->n; i++) {
        const char *id = r->e[i].id;
        if (!strcmp(id, old) || (strcmp(id, self) && !nt_link_open(t, nt_link_find(t, id))))
            continue;
        if (!best || strcmp(id, best) < 0)
            best = id;
    }
    return best ? best : "";
}

static void take_over(NetTransport *t, const NmRoster *r, const char *self) {
    nbook = 0;
    for (int i = 0; i < r->n && nbook < NM_MAX_ENTRIES; i++) {
        Book *k;
        int self_e = !strcmp(r->e[i].id, self);
        if (r->e[i].host || (!self_e && !nt_link_open(t, nt_link_find(t, r->e[i].id))))
            continue;
        k = &book[nbook++];
        memset(k, 0, sizeof *k);
        k->e = r->e[i];
        k->e.host = self_e;
        k->link = self_e ? -1 : nt_link_find(t, r->e[i].id);
        k->want = r->e[i].slot < NS_MAXP || r->e[i].slot == NM_WATCH ? r->e[i].slot : NM_ANY;
    }
    opt.delay = r->delay;
}

/* ---- the lobby ---------------------------------------------------------------------------- */

static int take_refused;

/* the started roster: this peer's part in it (opt's players, player, delay,
   watch): 0, or 3 (refused) */
static int take(const NmRoster *r, const char *self) {
    const NmEntry *me = NULL;
    nm_roster = *r;
    for (int i = 0; i < r->n; i++)
        if (!strcmp(r->e[i].id, self))
            me = &r->e[i];
    opt.players = r->players;
    opt.delay = r->delay;
    if (me && me->slot < NS_MAXP) {
        opt.player = me->slot + 1;
        opt.watch = 0;
        host_log("netplay: the match is starting: player %d of %d, delay %d\n", opt.player, opt.players, opt.delay);
        return 0;
    }
    if ((me && me->slot == NM_WATCH) || opt.watch || opt.late_watch) {
        opt.watch = 1;
        opt.live = 0;
        host_log("netplay: the match is starting (%d players): watching it\n", opt.players);
        return 0;
    }
    host_log("netplay: the match has begun (%d players) without a slot for this peer: refused (watch=1 or late=watch "
             "to watch it)\n", opt.players);
    take_refused = 1;
    return 3;
}

int nm_lobby(void) {
    NetTransport *t;
    Join me;
    NmRoster cur, shown;
    char self[NM_ID + 1] = "", host_id[NM_ID + 1] = "";
    int host_link = -1, status = -1, changed = 1;
    NmLobbyView view;
    double start = now_ms(), last_join = 0, last_roster = 0;
    uint8_t buf[NM_ROSTER_MAX];

    memset(&me, 0, sizeof me);
    memset(&cur, 0, sizeof cur);
    memset(&shown, 0xFF, sizeof shown);
    /* (again after the form, the lobby left: nothing of the last time) */
    ctl_want = -2, ctl_ready = -1, ctl_start = 0;
    take_refused = 0;
    nm_compat_self(&me.c);
    me.want = opt.want;
    me.ready = opt.ready;
    me.host = opt.host;
    snprintf(me.name, sizeof me.name, "%s", opt.name);
    nbook = 0;
    t = nt_open(opt.url, opt.ice, opt.nice, opt.log);
    if (!t)
        host_fatal("--netplay: can't open the transport");
    nm_t = t;
    host_log("netplay: the lobby of room %s (%s), %s\n", opt.room, opt.url,
             opt.host ? "its host" : opt.watch ? "to watch" : "to play");
    memset(&view, 0, sizeof view);
    view.roster = &cur;
    view.self = self;
    nm_screen_begin();

    while (status < 0) {
        NtEvent ev;
        double now;
        while (status < 0 && nt_poll(t, &ev) != NT_EV_NONE) {
            const uint8_t *b = (const uint8_t *)ev.data;
            const char *lid = nt_link_id(t, ev.link);
            switch (ev.type) {
            case NT_EV_ID:
                snprintf(self, sizeof self, "%s", nt_self_id(t));
                host_log("netplay: in the room as %s\n", self);
                nm_screen_status(0, me.host ? "hosting the room: waiting for players" : "in the room: waiting for "
                                 "the host");
                changed = 1;
                break;
            case NT_EV_OPEN:
                host_log("netplay: connected to %s\n", lid);
                last_join = 0;
                break;
            case NT_EV_MESSAGE:
                if (ev.size < 4 || b[0] != 'F' || b[1] != 'B' || b[2] != 1)
                    break;
                if (b[3] == 0) {
                    Join j;
                    const char *why;
                    Book *k;
                    if (join_unpack(&j, b, ev.size))
                        break;
                    if (j.host && me.host && strcmp(lid, self) < 0) {
                        host_log("netplay: two hosts in the room: %s's lobby is the one\n", lid);
                        nm_screen_status(0, "two hosts in the room: the other one's lobby is the one");
                        me.host = opt.host = 0;
                        nbook = 0;
                        changed = 1;
                    }
                    if (!me.host)
                        break;
                    if (*(why = nm_compat_mismatch(&me.c, &j.c))) {
                        host_log("netplay: %s can't play with this peer: %s\n", lid, why);
                        refuse(t, ev.link, why);
                        break;
                    }
                    if (!(k = book_find(lid))) {
                        if (nbook == NM_MAX_ENTRIES) {
                            refuse(t, ev.link, "the lobby is full");
                            break;
                        }
                        k = &book[nbook++];
                        memset(k, 0, sizeof *k);
                        snprintf(k->e.id, sizeof k->e.id, "%s", lid);
                        k->link = ev.link;
                        host_log("netplay: %s joins the lobby\n", lid);
                        nm_screen_status(0, "%.8s joins the lobby", lid);
                    }
                    if (k->want != (j.want < NS_MAXP || j.want == NM_WATCH ? j.want : NM_ANY) ||
                        k->e.ready != j.ready || strncmp(k->e.name, j.name, NM_NAME))
                        changed = 1;
                    k->want = j.want < NS_MAXP || j.want == NM_WATCH ? j.want : NM_ANY;
                    k->e.ready = j.ready;
                    snprintf(k->e.name, sizeof k->e.name, "%s", j.name);
                } else if (b[3] == 1) {
                    NmRoster r;
                    if (roster_unpack(&r, b, ev.size))
                        break;
                    if (r.started) {
                        /* (the host's start, or a player's word to a peer come late;
                           a host other than the known one: it left, and its
                           successor started before the close came) */
                        for (int i = 0; i < r.n; i++)
                            if (r.e[i].host && host_id[0] && strcmp(r.e[i].id, host_id))
                                host_log("netplay: the lobby's host was %s: %s hosts the lobby now\n", host_id,
                                         r.e[i].id);
                        status = take(&r, self);
                        break;
                    }
                    if (me.host) {
                        if (strcmp(lid, self) < 0) {
                            host_log("netplay: two hosts in the room: %s's lobby is the one\n", lid);
                            me.host = opt.host = 0;
                            nbook = 0;
                        } else
                            break;
                    }
                    if (host_id[0] && strcmp(lid, host_id) > 0)
                        break;
                    /* (another's roster, a lower id's, while a host is known: the
                       host left and its successor's roster came before the
                       close, which then is no longer the host's) */
                    if (host_id[0] && strcmp(lid, host_id)) {
                        host_log("netplay: the lobby's host was %s: %s hosts the lobby now\n", host_id, lid);
                        nm_screen_status(0, "%.8s hosts the lobby now", lid);
                    } else if (strcmp(lid, host_id)) {
                        host_log("netplay: the lobby's host is %s\n", lid);
                        nm_screen_status(0, "in the lobby: the host starts the match");
                    }
                    snprintf(host_id, sizeof host_id, "%s", lid);
                    host_link = ev.link;
                    cur = r;
                } else if (b[3] == 2) {
                    host_log("netplay: %s refused this peer: %.*s\n", lid, (int)ev.size - 4, (const char *)b + 4);
                    nm_screen_status(2, "refused: %.*s", (int)ev.size - 4, (const char *)b + 4);
                    status = 3;
                }
                break;
            case NT_EV_CLOSED:
                if (me.host && book_find(lid)) {
                    host_log("netplay: %s left the lobby\n", lid);
                    nm_screen_status(0, "%.8s left the lobby", lid);
                    book_remove(lid);
                    changed = 1;
                }
                if (ev.link == host_link && !strcmp(lid, host_id)) {
                    /* (the handover above: none but self left takes it too) */
                    const char *next = successor(t, &cur, host_id, self);
                    if (!next[0] || !self[0]) {
                        host_log("netplay: the lobby's host left: no match\n");
                        nm_screen_status(2, "the lobby's host left: no match");
                        status = 3;
                    } else if (!strcmp(next, self)) {
                        host_log("netplay: the lobby's host left: this peer hosts the lobby now\n");
                        nm_screen_status(0, "the lobby's host left: this peer hosts the lobby now");
                        take_over(t, &cur, self);
                        me.host = opt.host = 1;
                        me.want = book_find(self) ? book_find(self)->want : me.want;
                        host_id[0] = 0;
                        host_link = -1;
                        changed = 1;
                    } else {
                        host_log("netplay: the lobby's host left: %s hosts the lobby now\n", next);
                        nm_screen_status(0, "the lobby's host left: %.8s hosts the lobby now", next);
                        snprintf(host_id, sizeof host_id, "%s", next);
                        host_link = nt_link_find(t, next);
                    }
                }
                break;
            case NT_EV_ERROR:
                host_log("netplay: the signaling server (%s): %.*s\n", opt.url, (int)ev.size, ev.data);
                nm_screen_status(2, "the signaling server: %.*s", (int)ev.size, ev.data);
                status = 3;
                break;
            }
        }
        if (status >= 0)
            break;
        now = now_ms();
        /* ---- this peer's word: the terminal's, the page's ---- */
        terminal();
        {
            int players = 0, ready = 1;
            for (int i = 0; i < cur.n; i++)
                if (cur.e[i].slot < NS_MAXP)
                    players++, ready &= cur.e[i].ready;
            view.joined = self[0] && (me.host || host_id[0]) && cur.n > 0;
            view.host = me.host;
            view.can_start = me.host && players && ready;
            view.want = me.want;
            view.ready = me.ready;
            if (nm_screen_tick(&view)) {
                status = 3;
                break;
            }
        }
        if (ctl_want != -2) {
            me.want = ctl_want;
            opt.watch = ctl_want == NM_WATCH;
            ctl_want = -2;
            last_join = 0, changed = 1;
        }
        if (ctl_ready >= 0) {
            me.ready = ctl_ready;
            ctl_ready = -1;
            last_join = 0, changed = 1;
        }
        /* ---- the join, to every peer (the host's: for two hosts to meet) ---- */
        if (self[0] && now - last_join >= 250) {
            size_t n = join_pack(&me, buf);
            for (int i = 0; i < NT_MAX_LINKS; i++)
                if (nt_link_open(t, i))
                    nt_send(t, i, buf, n);
            last_join = now;
        }
        /* ---- the host: the roster, the start ---- */
        if (me.host && self[0]) {
            Book *k = book_find(self);
            int players = 0, ready = 1;
            if (!k) {
                memmove(&book[1], &book[0], (size_t)nbook * sizeof book[0]);
                nbook++;
                k = &book[0];
                memset(k, 0, sizeof *k);
                snprintf(k->e.id, sizeof k->e.id, "%s", self);
                k->link = -1;
                k->e.host = 1;
                changed = 1;
            }
            k->want = me.want;
            k->e.ready = me.ready;
            snprintf(k->e.name, sizeof k->e.name, "%s", me.name);
            if (changed) {
                assign();
                book_roster(&cur);
                cur.seq++;
            }
            for (int i = 0; i < cur.n; i++)
                if (cur.e[i].slot < NS_MAXP) {
                    players++;
                    ready &= cur.e[i].ready;
                }
            if (changed || now - last_roster >= 500) {
                size_t n = nm_roster_pack(&cur, 0, buf);
                for (int i = 0; i < NT_MAX_LINKS; i++)
                    if (nt_link_open(t, i))
                        nt_send(t, i, buf, n);
                last_roster = now;
            }
            if (ctl_start && !(players && ready)) {
                host_log("netplay: not yet: %s\n", players ? "a player isn't ready" : "no players");
                nm_screen_status(2, "not yet: %s", players ? "a player isn't ready" : "no players");
                ctl_start = 0;
            }
            if ((ctl_start || (opt.start && players >= opt.start)) && players && ready) {
                /* ---- the start: the started roster to every peer, a few times
                   (the channel loses; one that missed them hears it from a player
                   then: nm_lobby_late) ---- */
                NmRoster r;
                size_t n;
                {
                    book_start(&r);
                    n = nm_roster_pack(&r, 1, buf);
                    for (int rep = 0; rep < 3; rep++)
                        for (int i = 0; i < NT_MAX_LINKS; i++)
                            if (nt_link_open(t, i))
                                nt_send(t, i, buf, n);
                    host_log("netplay: the host starts the match: %d players\n", r.players);
                    status = take(&r, self);
                    break;
                }
            }
        }
        /* ---- shown when it changed ---- */
        if (self[0] && (cur.seq != shown.seq || changed) && (me.host || host_id[0])) {
            int players = 0, ready = 1;
            for (int i = 0; i < cur.n; i++)
                if (cur.e[i].slot < NS_MAXP)
                    players++, ready &= cur.e[i].ready;
            show(&cur, self, me.host, me.host && players && ready);
            shown = cur;
        }
        changed = 0;
        if (opt.die_lobby && now - start > opt.die_lobby) {
            /* (a check: gone from the lobby at once, as a killed process) */
            host_log("netplay: dielobby=%d: leaving the lobby without a word\n", opt.die_lobby);
            fflush(NULL);
            _exit(9);
        }
        if (opt.wait && now - start > opt.wait * 1000.0) {
            host_log("netplay: no match after %d s\n", opt.wait);
            nm_screen_status(2, "no match after %d s", opt.wait);
            opt.gave_up = 1;
            status = 3;
            break;
        }
        host_video_events();
        if (host_quit_requested()) {
            status = 3;
            break;
        }
        nm_sleep_ms(5);
    }
    if (take_refused)
        nm_screen_status(2, "the match began without a slot for this peer: refused");
    nm_screen_end(status, &view);
    if (status) {
        nt_close(t);
        nm_t = NULL;
    }
    return status;
}

/* ---- after the start ----------------------------------------------------------------------- */

void nm_lobby_late(int link, const uint8_t *b, size_t n) {
    uint8_t r[NM_ROSTER_MAX];
    Join j;
    if (!nm_t || join_unpack(&j, b, n))
        return;
    nt_send(nm_t, link, r, nm_roster_pack(&nm_roster, 1, r));
}

int nm_roster_slot(const char *id) {
    for (int i = 0; i < nm_roster.n; i++)
        if (!strcmp(nm_roster.e[i].id, id))
            return nm_roster.e[i].slot < NS_MAXP ? nm_roster.e[i].slot : -1;
    return -1;
}

int nm_roster_gone(int slot) {
    for (int i = 0; i < nm_roster.n; i++)
        if (nm_roster.e[i].slot == slot && nm_roster.e[i].id[0])
            return nm_t && nt_link_state(nm_t, nt_link_find(nm_t, nm_roster.e[i].id)) == 2;
    return 0;
}

#endif
