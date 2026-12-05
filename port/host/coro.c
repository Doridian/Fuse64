/*
 * 530C0's tasks as coroutines (port/include/port_task.h has the model).
 *
 * The scheduler and its tasks all run on the game's main thread: the
 * scheduler is coroutine 0, that thread's own context, and each task one
 * with a host stack of its own.  A switch saves the running context and
 * resumes another (ucontext's swapcontext; fiber_ctx.c's switch, with the
 * ctx threads; emscripten's fibers), and the one resumed longjmps (the
 * host's) to the buffer it was asked for.  A switch happens inside the
 * thread's fiber (threads.c), and a task can block in libultra like any
 * code of its thread: the thread's fiber then yields from the task's
 * stack, and resumes there.
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <setjmp.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "fiber.h"
#include "host.h"
#include "port_task.h"
#ifdef PORT_ASAN
#include <sanitizer/asan_interface.h>
#endif

#if defined(__EMSCRIPTEN__)
#include <emscripten/fiber.h>
#define CORO_EMSCRIPTEN 1
#elif defined(PORT_HAVE_UCONTEXT) || defined(PORT_HAVE_CTX)
/* (with both, the threads' backend picks: fiber_ctx.c's switch with its
   threads, ucontext with the others) */
#ifdef PORT_HAVE_UCONTEXT
#include <ucontext.h>
#define CORO_UCONTEXT 1
#endif
#ifdef PORT_HAVE_CTX
#define CORO_CTX 1
#endif
#else
/* no ucontext (musl): a host thread per task, exactly one of them (or the
   thread that runs the scheduler) going at a time, as fiber_pthread.c's */
#include <pthread.h>
#define CORO_PTHREAD 1
#endif

#define CORO_STACK (256 * 1024)
#define MAX_BUFS 128
/* (a coroutine for each buffer at most: the 80 tasks' (D_80063370) and the
   scheduler's; the story to its first stage has had 35.  The stacks are the
   image's bss, which costs only the pages a task touches.) */
#define MAX_COROS MAX_BUFS
#define MARK 0x434F524Fu        /* "CORO": the buffer was saved since func_80238A10 set it up */

typedef struct Coro {
#if CORO_UCONTEXT
    ucontext_t uc;
#endif
#if CORO_CTX
    void *csp;                  /* its stack pointer while it isn't running (fiber_ctx.c) */
#endif
#if CORO_EMSCRIPTEN
    emscripten_fiber_t f;
    void *astack;
#elif CORO_PTHREAD
    pthread_t th;
    pthread_cond_t cv;
    int go, started;
    unsigned gen;               /* coro_start's count: a new run of the entry */
    jmp_buf top;                /* the thread's start, where a new run begins */
#endif
    void *stack;
    void (*entry)(void);
    int live;
    const char *sp;             /* where its stack was when it last switched away (state.c) */
} Coro;

typedef struct {
    intptr_t *buf;              /* the game's buffer */
    port_jmp_buf jb;            /* the host's, for it */
    Coro *owner;                /* the coroutine that saved it (main: coroutine 0) */
} Buf;

static Coro main_coro;
static Coro *cur = &main_coro;
static Buf bufs[MAX_BUFS];
static int nbufs;
static Buf *resume_buf;         /* what the coroutine switched to longjmps to */
static int resume_v;
static Coro *free_coros[MAX_BUFS];
static int nfree;

/* The coroutines and their stacks, in the image rather than the host's
   heap: a task's buffer keeps its stack pointer (func_80238A10's), the
   game's structures pointers to its locals, so where a stack is must not
   depend on what else the host allocated (the GL driver, from its threads
   too: docs/PORT.md, "The host's blocks the game keeps").  Taken in
   order, the same every run; a killed task's is used again (free_coros). */
static Coro coros[MAX_COROS];
static uint8_t coro_stacks[MAX_COROS][CORO_STACK] __attribute__((aligned(0x1000)));
static int ncoros;

static Buf *find(intptr_t *buf, int create) {
    for (int i = 0; i < nbufs; i++)
        if (bufs[i].buf == buf)
            return &bufs[i];
    if (!create)
        return NULL;
    if (nbufs == MAX_BUFS)
        host_fatal("tasks: more than %d setjmp buffers", MAX_BUFS);
    bufs[nbufs].buf = buf;
    bufs[nbufs].owner = NULL;
    return &bufs[nbufs++];
}

#if defined(_WIN32) && !defined(__x86_64__)
int port_task_v;
#endif

port_jmp_buf *port_task_save(intptr_t *buf) {
    Buf *b = find(buf, 1);
    b->owner = cur;
    buf[0] = (intptr_t)MARK;
    return &b->jb;
}

/* ---- the switch ---------------------------------------------------------------- */

static void after_switch(void) {
    if (resume_buf) {
        Buf *b = resume_buf;
        resume_buf = NULL;
        PORT_LONGJMP(b->jb, resume_v);
    }
}

static void coro_main(void) {
    Coro *c = cur;
    /* a task that returns from its entry starts it again: on the N64 the
       entry's own $ra is the entry (func_80238A10 put it there) */
    for (;;)
        c->entry();
}

#if CORO_UCONTEXT || CORO_CTX
/* fiber_ctx.c's switch or ucontext's: the threads' backend's (both are
   there on Linux) */
static int use_ctx(void) {
#if CORO_UCONTEXT && CORO_CTX
    static int v = -1;
    if (v < 0)
        v = !strcmp(fiber_backend(), "ctx");
    return v;
#else
    return CORO_CTX;
#endif
}

#if CORO_UCONTEXT
static void trampoline(void) { coro_main(); }
#endif
#if CORO_CTX
static void ctx_entry(void *p) {
    (void)p;
    coro_main();
}
#endif

static void coro_start(Coro *c) {
#if CORO_CTX
    if (use_ctx()) {
        c->csp = port_ctx_make(c->stack, CORO_STACK, ctx_entry, c);
        return;
    }
#endif
#if CORO_UCONTEXT
    getcontext(&c->uc);
    c->uc.uc_stack.ss_sp = c->stack;
    c->uc.uc_stack.ss_size = CORO_STACK;
    c->uc.uc_link = NULL;
    makecontext(&c->uc, trampoline, 0);
#endif
}

static void coro_switch(Coro *to) {
    Coro *from = cur;
    volatile char here = 0;
    from->sp = (const char *)&here;
    cur = to;
#if CORO_CTX
    if (use_ctx()) {
        port_ctx_swap(&from->csp, &to->csp);
        return;
    }
#endif
#if CORO_UCONTEXT
    swapcontext(&from->uc, &to->uc);
#endif
}
#elif CORO_EMSCRIPTEN
/* Each coroutine's Asyncify buffer (fiber_asyncify.c has what a suspended
   emscripten fiber is), coroutine 0's too: the image's, as the stacks are,
   so that a snapshot (host_coro_state) finds each where it was */
#define CORO_ASTACK (64 * 1024)
static uint8_t coro_astacks[MAX_COROS][CORO_ASTACK] __attribute__((aligned(16)));
static uint8_t main_astack[CORO_ASTACK] __attribute__((aligned(16)));
static int main_init;

static void fiber_proc(void *p) {
    (void)p;
    coro_main();
}

static void coro_start(Coro *c) {
    c->astack = coro_astacks[c - coros];
    c->sp = NULL;
    emscripten_fiber_init(&c->f, fiber_proc, c, c->stack, CORO_STACK, c->astack, CORO_ASTACK);
}

static void coro_switch(Coro *to) {
    Coro *from = cur;
    volatile char here = 0;
    if (!main_init) {
        emscripten_fiber_init_from_current_context(&main_coro.f, main_astack, sizeof main_astack);
        main_coro.astack = main_astack;
        main_init = 1;
    }
    from->sp = (const char *)&here;
    cur = to;
    emscripten_fiber_swap(&from->f, &to->f);
}
#elif CORO_PTHREAD
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;

/* with mu held: wait for the baton; a coroutine started again meanwhile
   (coro_start of a killed task's) begins its entry afresh */
static void wait_go(Coro *self) {
    unsigned gen = self->gen;
    while (!self->go)
        pthread_cond_wait(&self->cv, &mu);
    self->go = 0;
    if (self != &main_coro && self->gen != gen) {
        pthread_mutex_unlock(&mu);
        longjmp(self->top, 1);
    }
}

static void *thread_start(void *p) {
    Coro *c = p;
    pthread_mutex_lock(&mu);
    while (!c->go)
        pthread_cond_wait(&c->cv, &mu);
    c->go = 0;
    pthread_mutex_unlock(&mu);
    setjmp(c->top);
    cur = c;
    coro_main();
    return NULL;
}

static void coro_start(Coro *c) {
    if (!c->started) {
        pthread_attr_t a;
        pthread_cond_init(&c->cv, NULL);
        pthread_attr_init(&a);
        pthread_attr_setstack(&a, c->stack, CORO_STACK);
        if (pthread_create(&c->th, &a, thread_start, c) != 0)
            host_fatal("tasks: pthread_create failed");
        pthread_attr_destroy(&a);
        c->started = 1;
    } else {
        c->gen++;
    }
}

static void coro_switch(Coro *to) {
    static int main_init;
    Coro *from = cur;
    pthread_mutex_lock(&mu);
    if (!main_init) {
        pthread_cond_init(&main_coro.cv, NULL);
        main_init = 1;
    }
    cur = to;
    to->go = 1;
    pthread_cond_signal(&to->cv);
    wait_go(from);
    cur = from;
    pthread_mutex_unlock(&mu);
}
#endif

void port_task_jump(intptr_t *buf, int v) {
    {
        /* PORT_HEAPCHECK=1: the game's heap checked at each switch */
        static int check = -1;
        int port_heap_check(void);
        if (check < 0) {
            const char *e = getenv("PORT_HEAPCHECK");
            check = e && *e && *e != '0';
        }
        if (check && port_heap_check())
            host_fatal("the heap went bad before a switch to task buffer %p (entry %p)", (void *)buf,
                       (void *)buf[3]);
    }
    Buf *b = find(buf, 0);
    if (b == NULL || (uintptr_t)buf[0] != MARK) {
        /* a buffer func_80238A10 set up: a new task at its entry (word 3)
           on a stack of its own; the coroutine the buffer had (a task
           that was killed) is done with */
        Coro *c;
        if (b == NULL)
            b = find(buf, 1);
        if (b->owner && b->owner != &main_coro && b->owner != cur) {
            b->owner->live = 0;
            free_coros[nfree++] = b->owner;
        }
        if (nfree > 0) {
            c = free_coros[--nfree];
        } else {
            if (ncoros == MAX_COROS)
                host_fatal("tasks: more than %d coroutines", MAX_COROS);
            c = &coros[ncoros];
            c->stack = coro_stacks[ncoros++];
            if (host_verbose)
                host_log("tasks: coroutine %d\n", ncoros);
        }
        c->entry = (void (*)(void))buf[3];
        if (host_verbose > 1)
            host_log("task %p: entry %p\n", (void *)buf, (void *)c->entry);
        c->live = 1;
#ifdef PORT_ASAN
        /* (a killed task's frames leave their redzones poisoned) */
        ASAN_UNPOISON_MEMORY_REGION(c->stack, CORO_STACK);
#endif
        coro_start(c);
        b->owner = c;
        buf[0] = (intptr_t)MARK;
        resume_buf = NULL;
        coro_switch(c);
        after_switch();
        host_fatal("tasks: a coroutine resumed with nothing to do");
    }
    if (b->owner == cur)
        PORT_LONGJMP(b->jb, v);
    resume_buf = b;
    resume_v = v;
    coro_switch(b->owner);
    after_switch();
    host_fatal("tasks: a coroutine resumed with nothing to do");
}

/* The NMI (main.c, after the threads' frames are dropped): every task
   done with, its coroutine free for the next, the scheduler coroutine 0
   again.  Not with a host thread per task (CORO_PTHREAD): a game thread
   can be waiting inside one, and the threads' reset can't end it there. */
/* whether a snapshot can take the tasks (ucontext's, fiber_ctx.c's and
   emscripten's: host_coro_state) */
int host_coro_snapshots(void) {
#if CORO_UCONTEXT || CORO_CTX || CORO_EMSCRIPTEN
    return 1;
#else
    return 0;
#endif
}

int port_coro_resettable(void) {
#if CORO_PTHREAD
    return 0;
#else
    return 1;
#endif
}

void port_coro_reset(void) {
    /* (every coroutine done with, taken again from the first as at
       power-on, so that the tasks' stacks are where they were then) */
    for (int i = 0; i < ncoros; i++) {
        Coro *c = &coros[i];
        c->live = 0;
    }
    ncoros = 0;
    nfree = 0;
    memset(bufs, 0, sizeof bufs);
    nbufs = 0;
    cur = &main_coro;
    resume_buf = NULL;
    resume_v = 0;
}

/* whether p is on a task's stack (port/src/memory.c: a display list built
   in a local) */
int port_coro_stack(const void *p) {
    for (int i = 0; i < nbufs; i++) {
        Coro *c = bufs[i].owner;
        if (c && c->stack && (const char *)p >= (const char *)c->stack &&
            (const char *)p < (const char *)c->stack + CORO_STACK)
            return 1;
    }
    return 0;
}

/* The console's state (state.c): the coroutines, the buffers, and the part
   of each task's stack in use (ucontext's, fiber_ctx.c's and emscripten's:
   the host threads' contexts are the host's).  A suspended emscripten
   fiber's frames are its Asyncify buffer up to its fill pointer, and its
   stack pointer the one emscripten_fiber_swap saved (fiber_asyncify.c). */
#if CORO_UCONTEXT || CORO_CTX
static const void *coro_sp(const Coro *c) {
#if CORO_CTX
    if (use_ctx())
        return c->csp;
#endif
#if CORO_UCONTEXT
    return host_uc_sp(&c->uc, c->sp);
#else
    return c->csp;
#endif
}
#elif CORO_EMSCRIPTEN
static const void *coro_sp(const Coro *c) { return c->f.stack_ptr; }

static void add_frames(HostStateAdd add, const Coro *c) {
    if (c->sp && c->astack)
        add(c->astack, (size_t)((uint8_t *)c->f.asyncify_data.stack_ptr - (uint8_t *)c->astack), "coro.asyncify");
}
#endif

void host_coro_state(HostStateAdd add) {
#if CORO_UCONTEXT || CORO_CTX || CORO_EMSCRIPTEN
    add(&main_coro, sizeof main_coro, "coro.main_coro");
    add(&cur, sizeof cur, "coro.cur");
    add(bufs, (size_t)nbufs * sizeof bufs[0], "coro.bufs");
    add(&nbufs, sizeof nbufs, "coro.nbufs");
    add(&resume_buf, sizeof resume_buf, "coro.resume_buf");
    add(&resume_v, sizeof resume_v, "coro.resume_v");
    add(free_coros, sizeof free_coros, "coro.free_coros");
    add(&nfree, sizeof nfree, "coro.nfree");
    add(coros, (size_t)ncoros * sizeof coros[0], "coro.coros");
    add(&ncoros, sizeof ncoros, "coro.ncoros");
#if CORO_EMSCRIPTEN
    add(&main_init, sizeof main_init, "coro.main_init");
    add_frames(add, &main_coro);
    for (int i = 0; i < ncoros; i++)
        add_frames(add, &coros[i]);
#endif
    if (main_coro.sp)
        host_state_sp(coro_sp(&main_coro));
    for (int i = 0; i < ncoros; i++) {
        host_state_stack(coro_stacks[i], CORO_STACK, 0);
        if (coros[i].sp)
            host_state_sp(coro_sp(&coros[i]));
    }
#else
    (void)add;
    host_fatal("no snapshots with this build's tasks (docs/NETPLAY.md, \"Snapshots\")");
#endif
}
