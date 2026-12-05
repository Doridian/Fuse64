/*
 * [DozerEncore's port/host/fiber.c, the same author's (AGPL-3.0): NOTICES.md.]
 * fiber.h's front: the backend, chosen once at startup (fiber.h).
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "fiber.h"
#include "host.h"

static const FiberOps *ops;

void fiber_init(void) {
#if defined(PORT_HAVE_ASYNCIFY)
    /* (the only backend there: no threads, no ucontext) */
    ops = &fiber_asyncify_ops;
#else
    /* the default: ucontext (Linux), else our own switch (Windows, macOS,
       musl), else host threads */
#if defined(PORT_HAVE_UCONTEXT)
    ops = &fiber_ucontext_ops;
#elif defined(PORT_HAVE_CTX)
    ops = &fiber_ctx_ops;
#elif defined(_WIN32)
#error "Windows needs fiber_ctx.c's switch (x86-64 or i386)"
#else
    ops = &fiber_pthread_ops;
#endif
    const char *e = getenv("PORT_THREADS");
    if (e && *e) {
        static const FiberOps *const all[] = {
#ifdef PORT_HAVE_UCONTEXT
            &fiber_ucontext_ops,
#endif
#ifdef PORT_HAVE_CTX
            &fiber_ctx_ops,
#endif
#if defined(PORT_HAVE_PTHREAD) && !defined(_WIN32)
            /* (not Windows': winpthreads' threads can't take our stacks) */
            &fiber_pthread_ops,
#endif
        };
        char names[64] = "";
        size_t i;
        for (i = 0; i < sizeof all / sizeof all[0]; i++) {
            if (!strcmp(e, all[i]->name))
                break;
            strcat(names, i ? " " : "");
            strcat(names, all[i]->name);
        }
        if (i == sizeof all / sizeof all[0])
            host_fatal("PORT_THREADS=%s: this build has %s", e, names);
        ops = all[i];
    }
#endif
    if (host_verbose)
        host_log("threads: %s\n", ops->name);
    ops->init();
}

const char *fiber_backend(void) { return ops->name; }

/* Where a fiber's first frame is: FIBER_TOP_GAP below the top of its
   stack in either backend.  The game's C stores the addresses of its
   locals in RDRAM (a message queue on a thread's stack, the RSP's scratch
   area), so for a run to be byte for byte the same on both, the frames
   have to be at the same addresses; what the backends put at the top of
   the stack first (glibc's thread descriptor and TLS, the start
   routines) differs.  The alloca takes the stack down to the same place
   from wherever this was called: both calls come in 16-aligned, and the
   rounding is the same. */
void fiber_enter(void (*fn)(void *), void *arg, void *stack, size_t size) {
    volatile char *pad = NULL;
    if (stack) {
        /* (the frame's address, not a local's: under ASan's fake stacks a
           local is on the heap, and the frame is where the real stack is) */
        uintptr_t here = (uintptr_t)__builtin_frame_address(0);
        uintptr_t target = (uintptr_t)stack + size - FIBER_TOP_GAP;
        if (here < target + 256)
            host_fatal("fiber_enter: %s's stack top is %#lx bytes in use (the gap is %#x)", ops->name,
                       (unsigned long)((uintptr_t)stack + size - here), FIBER_TOP_GAP);
        pad = __builtin_alloca(here - target);
        pad[0] = 0;
    }
    fn(arg);
    if (pad)
        pad[0] = 1;             /* (no tail call: the alloca stays) */
}

HostFiber *fiber_create(void (*fn)(void *), void *arg, void *stack, size_t size) {
    return ops->create(fn, arg, stack, size);
}
void fiber_run(HostFiber *f) { ops->run(f); }
void fiber_yield(HostFiber *self) { ops->yield(self); }
void fiber_exit(HostFiber *self) { ops->exit(self); }
void fiber_free(HostFiber *f) { ops->free(f); }
void fiber_call_on_loop(void (*fn)(void *), void *arg) { ops->call_on_loop(fn, arg); }

/* The console's state (state.c): the fibers' contexts, in the ucontext,
   ctx and asyncify backends (pthread's are the host's); 0 where there is
   none to give */
#ifdef PORT_HAVE_UCONTEXT
void fiber_ucontext_state(HostStateAdd add);
const void *fiber_ucontext_sp(const HostFiber *f);
#endif
#ifdef PORT_HAVE_CTX
void fiber_ctx_state(HostStateAdd add);
const void *fiber_ctx_sp(const HostFiber *f);
#endif
#ifdef PORT_HAVE_ASYNCIFY
void fiber_asyncify_state(HostStateAdd add);
const void *fiber_asyncify_sp(const HostFiber *f);
#endif

int fiber_state(HostStateAdd add) {
#ifdef PORT_HAVE_UCONTEXT
    if (ops == &fiber_ucontext_ops) {
        fiber_ucontext_state(add);
        return 1;
    }
#endif
#ifdef PORT_HAVE_CTX
    if (ops == &fiber_ctx_ops) {
        fiber_ctx_state(add);
        return 1;
    }
#endif
#ifdef PORT_HAVE_ASYNCIFY
    if (ops == &fiber_asyncify_ops) {
        fiber_asyncify_state(add);
        return 1;
    }
#endif
    (void)add;
    return 0;
}

const void *fiber_sp(const HostFiber *f) {
#ifdef PORT_HAVE_UCONTEXT
    if (ops == &fiber_ucontext_ops)
        return fiber_ucontext_sp(f);
#endif
#ifdef PORT_HAVE_CTX
    if (ops == &fiber_ctx_ops)
        return fiber_ctx_sp(f);
#endif
#ifdef PORT_HAVE_ASYNCIFY
    if (ops == &fiber_asyncify_ops)
        return fiber_asyncify_sp(f);
#endif
    (void)f;
    return NULL;
}
