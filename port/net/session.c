/*
 * The netplay session: session.h has the model.
 *
 * The packet, little-endian:
 *
 *   0  'F' 'N' 1 sender        magic, version, the sender's player
 *   4  u32 ack                 the sender has the receiver's inputs for every frame below ack
 *   8  u32 first               the sender's inputs from this frame ...
 *   12 u8 count, u8 nhash, 0, 0  ... count of them, and nhash hashes
 *   16 u32 hash_frame          the newest of the hashes (hashes for hash_frame - nhash + 1 ...)
 *   20 u32 0
 *   24 nhash x u64 hash        oldest first
 *   .. count x pad             u16 buttons, s8 x, s8 y
 */
#include <stdlib.h>
#include <string.h>

#include "session.h"

struct NetSession {
    int np, local, delay;
    NsPad pads[NS_MAXP][NS_RING];
    uint32_t have[NS_MAXP];             /* each player's pads known for every frame below this */
    uint32_t acked[NS_MAXP];            /* each peer has ours below this */
    uint32_t played;                    /* frames played (a slot is free again NS_RING frames on) */
    /* this peer's hashes, and the peers' ones that came before this peer's */
    struct {
        uint32_t frame;
        int valid;
        uint64_t h;
    } mine[NS_RING], theirs[NS_MAXP][NS_RING];
    uint32_t hashed;                    /* this peer's hashes known below this frame */
    int desync;
    uint32_t desync_frame;
    int desync_peer;
    unsigned long compared;
};

static void put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static uint32_t get32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

NetSession *ns_new(int nplayers, int local, int delay) {
    NetSession *s;
    int p;
    if (nplayers < 1 || nplayers > NS_MAXP || local < 0 || local >= nplayers || delay < 0 || delay >= NS_RING / 2)
        return NULL;
    s = calloc(1, sizeof *s);
    if (!s)
        return NULL;
    s->np = nplayers;
    s->local = local;
    s->delay = delay;
    /* (the first `delay` frames: every pad blank) */
    for (p = 0; p < nplayers; p++)
        s->have[p] = (uint32_t)delay;
    return s;
}

void ns_free(NetSession *s) { free(s); }

uint32_t ns_next_local(const NetSession *s) { return s->have[s->local]; }

void ns_local(NetSession *s, uint32_t frame, NsPad pad) {
    if (frame != s->have[s->local] || frame >= s->played + NS_RING)
        return;
    s->pads[s->local][frame % NS_RING] = pad;
    s->have[s->local]++;
}

int ns_ready(const NetSession *s, uint32_t frame) {
    int p;
    for (p = 0; p < s->np; p++)
        if (frame >= s->have[p])
            return 0;
    return 1;
}

void ns_pads(const NetSession *s, uint32_t frame, NsPad out[4]) {
    int p;
    memset(out, 0, 4 * sizeof *out);
    for (p = 0; p < s->np; p++)
        out[p] = s->pads[p][frame % NS_RING];
}

void ns_played(NetSession *s, uint32_t frame) {
    if (frame + 1 > s->played)
        s->played = frame + 1;
}

static void compare(NetSession *s, int peer, uint32_t frame, uint64_t theirs) {
    uint64_t ours = s->mine[frame % NS_RING].h;
    s->compared++;
    if (ours != theirs && (!s->desync || frame < s->desync_frame)) {
        s->desync = 1;
        s->desync_frame = frame;
        s->desync_peer = peer;
    }
}

void ns_hash(NetSession *s, uint32_t frame, uint64_t hash) {
    int p;
    s->mine[frame % NS_RING].frame = frame;
    s->mine[frame % NS_RING].valid = 1;
    s->mine[frame % NS_RING].h = hash;
    if (frame + 1 > s->hashed)
        s->hashed = frame + 1;
    for (p = 0; p < s->np; p++) {
        if (p == s->local || !s->theirs[p][frame % NS_RING].valid || s->theirs[p][frame % NS_RING].frame != frame)
            continue;
        compare(s, p, frame, s->theirs[p][frame % NS_RING].h);
        s->theirs[p][frame % NS_RING].valid = 0;
    }
}

size_t ns_packet(NetSession *s, int peer, uint8_t *buf) {
    uint32_t first = s->acked[peer], n = s->have[s->local] - first, nh = 0, i;
    uint8_t *p;
    if (n > NS_MAX_SEND)
        n = NS_MAX_SEND;
    while (nh < NS_HASHES && nh < s->hashed && s->mine[(s->hashed - 1 - nh) % NS_RING].valid &&
           s->mine[(s->hashed - 1 - nh) % NS_RING].frame == s->hashed - 1 - nh)
        nh++;
    buf[0] = 'F';
    buf[1] = 'N';
    buf[2] = 1;
    buf[3] = (uint8_t)s->local;
    put32(buf + 4, s->have[peer]);
    put32(buf + 8, first);
    buf[12] = (uint8_t)n;
    buf[13] = (uint8_t)nh;
    buf[14] = buf[15] = 0;
    put32(buf + 16, s->hashed ? s->hashed - 1 : 0);
    put32(buf + 20, 0);
    p = buf + 24;
    for (i = 0; i < nh; i++, p += 8) {
        uint64_t h = s->mine[(s->hashed - nh + i) % NS_RING].h;
        put32(p, (uint32_t)h);
        put32(p + 4, (uint32_t)(h >> 32));
    }
    for (i = 0; i < n; i++, p += 4) {
        const NsPad *d = &s->pads[s->local][(first + i) % NS_RING];
        p[0] = (uint8_t)d->buttons;
        p[1] = (uint8_t)(d->buttons >> 8);
        p[2] = (uint8_t)d->x;
        p[3] = (uint8_t)d->y;
    }
    return (size_t)(p - buf);
}

int ns_receive(NetSession *s, int peer, const uint8_t *buf, size_t n) {
    uint32_t ack, first, count, nh, hf, i;
    const uint8_t *p;
    if (n < 24 || buf[0] != 'F' || buf[1] != 'N' || buf[2] != 1 || buf[3] != peer || peer == s->local ||
        peer >= s->np)
        return -1;
    count = buf[12];
    nh = buf[13];
    if (n != 24 + nh * 8 + count * 4)
        return -1;
    ack = get32(buf + 4);
    first = get32(buf + 8);
    hf = get32(buf + 16);
    if (ack > s->acked[peer] && ack <= s->have[s->local])
        s->acked[peer] = ack;
    p = buf + 24;
    for (i = 0; i < nh; i++, p += 8) {
        uint32_t f = hf - (nh - 1 - i);
        uint64_t h = (uint64_t)get32(p) | (uint64_t)get32(p + 4) << 32;
        if (f + NS_RING <= s->hashed)
            continue;           /* (too old to compare) */
        if (f < s->hashed && s->mine[f % NS_RING].valid && s->mine[f % NS_RING].frame == f) {
            if (!(s->theirs[peer][f % NS_RING].frame == f && s->theirs[peer][f % NS_RING].valid == 2))
                compare(s, peer, f, h);
            s->theirs[peer][f % NS_RING].frame = f;
            s->theirs[peer][f % NS_RING].valid = 2;     /* (compared: not again) */
        } else if (f >= s->hashed) {
            s->theirs[peer][f % NS_RING].frame = f;
            s->theirs[peer][f % NS_RING].valid = 1;
            s->theirs[peer][f % NS_RING].h = h;
        }
    }
    for (i = 0; i < count; i++, p += 4) {
        uint32_t f = first + i;
        if (f != s->have[peer] || f >= s->played + NS_RING)
            continue;           /* (one we have, or past the ring) */
        s->pads[peer][f % NS_RING].buttons = (uint16_t)(p[0] | p[1] << 8);
        s->pads[peer][f % NS_RING].x = (int8_t)p[2];
        s->pads[peer][f % NS_RING].y = (int8_t)p[3];
        s->have[peer]++;
    }
    return 0;
}

int ns_desync(const NetSession *s, uint32_t *frame, int *peer) {
    if (s->desync) {
        if (frame)
            *frame = s->desync_frame;
        if (peer)
            *peer = s->desync_peer;
    }
    return s->desync;
}

unsigned long ns_compared(const NetSession *s) { return s->compared; }

uint32_t ns_have(const NetSession *s, int player) {
    return player >= 0 && player < s->np ? s->have[player] : 0;
}

uint32_t ns_acked(const NetSession *s, int peer) {
    return peer >= 0 && peer < s->np ? s->acked[peer] : 0;
}
