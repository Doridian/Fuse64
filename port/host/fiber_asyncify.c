/*
 * [DozerEncore's port/host/fiber_asyncify.c, the same author's (AGPL-3.0): NOTICES.md.]
 * fiber.h on emscripten's fibers (Asyncify): every fiber on the page's one
 * thread, as with ucontext.  A switch unwinds the wasm stack into the
 * fiber's Asyncify buffer and rewinds the other's from its own, so the C
 * stacks (runtime.c's, as everywhere) stay where they are; the build's
 * -sASYNCIFY instruments whatever can be on the stack at a switch.  The
 * browser build's backend: no SharedArrayBuffer, no workers, and the loop
 * can hand the page its thread back between two fiber_run()s
 * (emscripten_sleep, main.c).
 *
 * A suspended fiber is three things, all in linear memory: its
 * emscripten_fiber_t (the C stack pointer stackSave() gave at the switch,
 * the Asyncify buffer's fill pointer, and the id of the function its
 * rewind starts from: a key of the JS runtime's map, which only grows, so
 * an id stays good in the process), its Asyncify buffer up to the fill
 * pointer (the wasm frames' locals and where each was in its function:
 * Asyncify pushes them as it unwinds and pops them as it rewinds, so a
 * suspended fiber's are from the buffer's start to the pointer, and a
 * rewind reads no more), and its C stack from the saved pointer up.  A
 * snapshot of the console (state.c, docs/NETPLAY.md "Snapshots") takes
 * the pool and those bytes (fiber_asyncify_state) and the stack
 * (fiber_asyncify_sp); as ucontext's, the fibers and their buffers are a
 * pool in the image, so each is where it was.
 */
#ifdef PORT_HAVE_ASYNCIFY
#include <emscripten/fiber.h>
#include <stdlib.h>
#include <string.h>

#include "fiber.h"
#include "host.h"

/* a suspended fiber's wasm frames (the locals Asyncify saves; the C
   stack holds the rest).  The image's bss: a page costs only once touched. */
#define ASYNCIFY_BUF (512 * 1024)
#define NPOOL (2 * PORT_MAX_THREADS)

struct HostFiber {
    emscripten_fiber_t ctx;
    void (*fn)(void *);
    void *arg;
    void *stack;
    size_t size;
    int used;
    int ran;                    /* it has switched away once: ctx has its frames */
};

static HostFiber pool[NPOOL];
static char abufs[NPOOL][ASYNCIFY_BUF] __attribute__((aligned(16)));
static emscripten_fiber_t loop_ctx;
static char loop_abuf[ASYNCIFY_BUF] __attribute__((aligned(16)));

static void f_init(void) { emscripten_fiber_init_from_current_context(&loop_ctx, loop_abuf, ASYNCIFY_BUF); }

static void entry(void *p) {
    HostFiber *f = p;
    fiber_enter(f->fn, f->arg, f->stack, f->size);
    host_fatal("fiber returned");
}

static HostFiber *f_create(void (*fn)(void *), void *arg, void *stack, size_t size) {
    HostFiber *f = NULL;
    int i;
    for (i = 0; i < NPOOL && !f; i++)
        if (!pool[i].used)
            f = &pool[i];
    if (!f || !stack)
        host_fatal("fiber_create: no fiber left or no stack");
    i = (int)(f - pool);
    memset(f, 0, sizeof *f);
    f->used = 1;
    f->fn = fn;
    f->arg = arg;
    f->stack = stack;
    f->size = size;
    emscripten_fiber_init(&f->ctx, entry, f, stack, size, abufs[i], ASYNCIFY_BUF);
    return f;
}

static void f_run(HostFiber *f) { emscripten_fiber_swap(&loop_ctx, &f->ctx); }

static void f_yield(HostFiber *self) {
    self->ran = 1;
    emscripten_fiber_swap(&self->ctx, &loop_ctx);
}

static __attribute__((noreturn)) void f_exit(HostFiber *self) {
    self->ran = 1;
    emscripten_fiber_swap(&self->ctx, &loop_ctx);
    host_fatal("an exited fiber ran again");
}

/* a suspended fiber's frames are only its Asyncify buffer's data */
static void f_free(HostFiber *f) { f->used = 0; }

static void f_call_on_loop(void (*fn)(void *), void *arg) { fn(arg); }

/* the console's state (state.c): the pool, and each suspended fiber's
   Asyncify data (the loop's own context is the loop's, which is running) */
void fiber_asyncify_state(HostStateAdd add) {
    add(pool, sizeof pool, "fiber.pool");
    for (int i = 0; i < NPOOL; i++)
        if (pool[i].used && pool[i].ran)
            add(abufs[i], (size_t)((char *)pool[i].ctx.asyncify_data.stack_ptr - abufs[i]), "fiber.asyncify");
}

const void *fiber_asyncify_sp(const HostFiber *f) { return f->ran ? f->ctx.stack_ptr : NULL; }

const FiberOps fiber_asyncify_ops = {
    "asyncify", f_init, f_create, f_run, f_yield, f_exit, f_free, f_call_on_loop,
};
#endif
