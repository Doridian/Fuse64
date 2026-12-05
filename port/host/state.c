/*
 * Snapshots of the console's state (docs/NETPLAY.md, "Snapshots"): every
 * byte the game's next frames can depend on, saved at a frame's boundary
 * (main.c's loop between frames: no thread running, every one suspended in
 * libultra) and put back at one, in the process that saved it.  Rollback
 * plays frames again from one; the loopback harness (netplay.c) keeps
 * several games in one process by swapping theirs.
 *
 * What is in it, each module giving its regions (host.h's *_state):
 *
 * - the N64 side's C's variables: the soft reset's sections, fuse64rd and
 *   fuse64rb (port_reset_section.h: the game's C, port/src, libaudio,
 *   gmalloc), and the overlay in the slot's own sections;
 * - the fixed-address names (the image: the work area, the framebuffers,
 *   the display lists, the audio heap, the sbrk arena: gmalloc's heap);
 * - port_alloc's arena as far as it was ever used, and its records;
 * - the host's part of the console: the loop's clock and pending events
 *   (main.c), the threads and their fibers' contexts (threads.c,
 *   fiber_ucontext.c's, fiber_ctx.c's or fiber_asyncify.c's pool), 530C0's tasks
 *   (coro.c), the AI's queue, the VI's registers, the audio microcode's
 *   DMEM, the EEPROM;
 * - on WebAssembly, each suspended fiber's Asyncify buffer up to its fill
 *   pointer (the wasm frames' locals: fiber_asyncify.c), the threads' and
 *   the tasks' alike;
 * - of each stack in use (the threads', the tasks'), the part from the
 *   lowest place a context suspended on it had its stack pointer at
 *   (the one swapcontext saved: host_uc_sp; the one port_ctx_swap
 *   stored, below which it pushed the registers; emscripten_fiber_swap's
 *   stackSave) to its top; a thread's stack without fiber_enter's gap
 *   below its first frame.
 *
 * Not in it: what is only drawn or heard (the renderer's state, RDRAM's
 * hidden bits, the picture, the sound played), the input sources and the
 * files written.  The pointers in it are the process's own, so a snapshot
 * means nothing in another process (rollback needs no more); what crosses
 * hosts is the pointer-free hash (digest.c's host_state_hash).
 *
 * With the ucontext threads and tasks (Linux's default) or fiber_ctx.c's
 * (Windows', macOS's, musl's) in a build with the reset's sections (ELF,
 * Mach-O, PE; not the scattered layout), and on WebAssembly (Asyncify's
 * fibers, the reset's section fuse64r): with host threads (PORT_THREADS=
 * pthread, and the musl builds without fiber_ctx.c's switch) the contexts
 * are the host's, and host_snapshot_new stops with a message.
 */
#include <stdlib.h>
#include <string.h>

#include "host.h"

typedef struct {
    char *p;
    size_t n;
    const char *name;
} Region;

struct HostSnapshot {
    Region *r;
    int nr, rcap;
    uint8_t *data;
    size_t size, cap;
};

/* a stack with no context suspended on it yet: its top (makecontext's) */
#define FRESH_TOP 4096

static Region *coll;
static int ncoll, capcoll;
static struct {
    char *lo;
    size_t n, gap;
    char *low;          /* collect's: the lowest byte in use (hi: none) */
} stacks[256];
static int nstacks;
static const char *sps[512];
static int nsps;

/* PORT_STATE_SKIP=NAME[,NAME...]: the regions of those names (or names
   that begin so) left out, to see what the harness finds without them (a
   debugging aid: docs/NETPLAY.md, "Snapshots") */
static int skipped(const char *name) {
    static const char *skip;
    static int init;
    const char *p;
    size_t n;
    if (!init) {
        skip = getenv("PORT_STATE_SKIP");
        init = 1;
    }
    for (p = skip; p && *p; p += n + (p[n] == ',')) {
        n = strcspn(p, ",");
        if (n && !strncmp(name, p, n))
            return 1;
    }
    return 0;
}

static void add(void *p, size_t n, const char *name) {
    if (!n || skipped(name))
        return;
    if (ncoll == capcoll) {
        capcoll = capcoll ? capcoll * 2 : 256;
        coll = realloc(coll, (size_t)capcoll * sizeof *coll);
        if (!coll)
            host_fatal("state: out of memory");
    }
    coll[ncoll].p = p;
    coll[ncoll].n = n;
    coll[ncoll].name = name;
    ncoll++;
}

void host_state_stack(const void *lo, size_t n, size_t gap) {
    if (nstacks == (int)(sizeof stacks / sizeof stacks[0]))
        host_fatal("state: too many stacks");
    stacks[nstacks].lo = (char *)lo;
    stacks[nstacks].n = n;
    stacks[nstacks].gap = gap;
    nstacks++;
}

void host_state_sp(const void *sp) {
    if (nsps == (int)(sizeof sps / sizeof sps[0]))
        host_fatal("state: too many stack pointers");
    sps[nsps++] = sp;
}

static int by_place(const void *a, const void *b) {
    const Region *x = a, *y = b;
    return x->p < y->p ? -1 : x->p > y->p;
}

/* every region, in address order, overlapping ones joined */
static void collect(void) {
    int i, j, k;
    ncoll = nstacks = nsps = 0;
    host_main_state(add);
    host_threads_state(add);
    host_coro_state(add);
    host_audio_state(add);
    host_vi_state(add);
    host_asp_state(add);
    host_saves_state(add);
    port_n64_state(add);
    for (i = 0; i < nstacks; i++) {
        char *lo = stacks[i].lo, *hi = lo + stacks[i].n, *low = hi;
        for (j = 0; j < nsps; j++)
            if (sps[j] >= lo && sps[j] < hi && sps[j] < low)
                low = (char *)sps[j];
        /* (a context's saved stack pointer: host_uc_sp) */
        stacks[i].low = low;
        if (low == hi) {
            add(hi - FRESH_TOP, FRESH_TOP, "stack (fresh)");
            continue;
        }
        if (stacks[i].gap && low < hi - stacks[i].gap) {
            /* (fiber_enter's first frame: the gap's bottom word, written) */
            add(low, (size_t)(hi - stacks[i].gap + 64 - low), "stack");
            add(hi - FRESH_TOP, FRESH_TOP, "stack (top)");
        } else
            add(low, (size_t)(hi - low), "stack");
    }
    qsort(coll, (size_t)ncoll, sizeof *coll, by_place);
    for (i = 0, k = 0; i < ncoll; i++) {
        if (k > 0 && coll[i].p <= coll[k - 1].p + coll[k - 1].n) {
            char *e = coll[i].p + coll[i].n;
            if (e > coll[k - 1].p + coll[k - 1].n)
                coll[k - 1].n = (size_t)(e - coll[k - 1].p);
            continue;
        }
        coll[k++] = coll[i];
    }
    ncoll = k;
}

/* Below each stack pointer, what deeper calls left: dead, and not in a
   snapshot, so it follows the host's history rather than the game's: a
   frame played and then rolled back leaves its own there, which a later
   frame's slots that are never written (padding, a variable's unused
   half, a slot for a branch not taken) then keep in the live part, and
   two games in the same state differ in those bytes (the loopback
   harness's comparison of whole snapshots found it).  So with
   host_scrub_stacks (rollback, the loopback harness) SCRUB bytes below
   every stack pointer are cleared at each frame's boundary (rollback.c,
   after every frame) and after every restore: what a frame's new stack
   slots hold to begin with is then the same however the game got there.
   It costs about 10 microseconds a frame; the game's state never reads
   it. */
#define SCRUB (16 * 1024)

int host_scrub_stacks;

void host_state_scrub(void) {
    int i;
    collect();
    for (i = 0; i < nstacks; i++) {
        char *lo = stacks[i].lo, *hi = lo + stacks[i].n, *low = stacks[i].low;
        char *z = low - lo > SCRUB ? low - SCRUB : lo;
        if (low < hi && low > z)
            memset(z, 0, (size_t)(low - z));
    }
}

static void add_none(void *p, size_t n, const char *name) {
    (void)p;
    (void)n;
    (void)name;
}

int host_snapshot_supported(void) {
    int port_reset_supported(void);
    int host_coro_snapshots(void);
    int fiber_state(HostStateAdd add);
    return port_reset_supported() && host_coro_snapshots() && fiber_state(add_none);
}

HostSnapshot *host_snapshot_new(void) {
    HostSnapshot *s = calloc(1, sizeof *s);
    if (!s)
        host_fatal("state: out of memory");
    return s;
}

void host_snapshot_free(HostSnapshot *s) {
    if (!s)
        return;
    free(s->r);
    free(s->data);
    free(s);
}

size_t host_snapshot_size(const HostSnapshot *s) { return s->size; }

void host_snapshot_save(HostSnapshot *s) {
    size_t total = 0, at = 0;
    int i;
    collect();
    for (i = 0; i < ncoll; i++)
        total += coll[i].n;
    if (total > s->cap) {
        free(s->data);
        s->cap = total + total / 8;
        s->data = malloc(s->cap);
        if (!s->data)
            host_fatal("state: no memory for a snapshot of %lu bytes", (unsigned long)total);
    }
    if (ncoll > s->rcap) {
        s->rcap = ncoll + 16;
        s->r = realloc(s->r, (size_t)s->rcap * sizeof *s->r);
        if (!s->r)
            host_fatal("state: out of memory");
    }
    memcpy(s->r, coll, (size_t)ncoll * sizeof *coll);
    s->nr = ncoll;
    for (i = 0; i < ncoll; i++) {
        memcpy(s->data + at, coll[i].p, coll[i].n);
        at += coll[i].n;
    }
    s->size = total;
}

void host_snapshot_restore(const HostSnapshot *s) {
    size_t at = 0;
    int i;
    if (!s->nr)
        host_fatal("state: restoring a snapshot never saved");
    for (i = 0; i < s->nr; i++) {
        memcpy(s->r[i].p, s->data + at, s->r[i].n);
        at += s->r[i].n;
    }
    /* (below the stacks restored: what the frames since left, cleared) */
    if (host_scrub_stacks)
        host_state_scrub();
}

int host_snapshot_cmp(const HostSnapshot *a, const HostSnapshot *b, char *why, size_t n) {
    size_t at = 0;
    int i, bad = 0, len = 0;
    if (a->nr != b->nr || memcmp(a->r, b->r, (size_t)a->nr * sizeof *a->r) != 0) {
        /* (the regions differ: which first) */
        for (i = 0; i < a->nr && i < b->nr; i++)
            if (a->r[i].p != b->r[i].p || a->r[i].n != b->r[i].n)
                break;
        snprintf(why, n, "the regions differ (%d and %d regions, from the %d-th: %s %p+%#lx and %s %p+%#lx)", a->nr,
                 b->nr, i, i < a->nr ? a->r[i].name : "-", i < a->nr ? (void *)a->r[i].p : NULL,
                 i < a->nr ? (unsigned long)a->r[i].n : 0ul, i < b->nr ? b->r[i].name : "-",
                 i < b->nr ? (void *)b->r[i].p : NULL, i < b->nr ? (unsigned long)b->r[i].n : 0ul);
        return 1;
    }
    why[0] = 0;
    for (i = 0; i < a->nr; i++) {
        const uint8_t *x = a->data + at, *y = b->data + at;
        if (memcmp(x, y, a->r[i].n) != 0) {
            size_t o = 0, c = 0, k;
            while (x[o] == y[o])
                o++;
            for (k = o; k < a->r[i].n; k++)
                c += x[k] != y[k];
            if (bad < 8 && len < (int)n)
                len += snprintf(why + len, n - (size_t)len, "%s%s %p+%#lx (+%#lx: %02x/%02x, %lu bytes differ)",
                                bad ? "; " : "", a->r[i].name, (void *)a->r[i].p, (unsigned long)a->r[i].n,
                                (unsigned long)o, x[o], y[o], (unsigned long)c);
            bad++;
        }
        at += a->r[i].n;
    }
    if (bad > 8 && len < (int)n)
        snprintf(why + len, n - (size_t)len, "; %d regions in all", bad);
    return bad != 0;
}

/* -v: the regions of a snapshot, by name (the sizes measured: docs/NETPLAY.md) */
void host_snapshot_report(const HostSnapshot *s) {
    int i;
    host_log("snapshot: %lu bytes in %d regions\n", (unsigned long)s->size, s->nr);
    for (i = 0; i < s->nr; i++)
        if (s->r[i].n >= 16384)
            host_log("  %-24s %p %8lu\n", s->r[i].name, (void *)s->r[i].p, (unsigned long)s->r[i].n);
}
