/*
 * [DozerEncore's port/host/fiber_ucontext.c, the same author's (AGPL-3.0): NOTICES.md.]
 * fiber.h on ucontext: every fiber on the one OS thread (the default on
 * Linux, where it is the cheapest switch).  macOS has deprecated ucontext
 * and WebAssembly has none: those take fiber_pthread.c.
 */
#ifdef PORT_HAVE_UCONTEXT
#include <stdlib.h>
#include <string.h>
#include <ucontext.h>

#include "fiber.h"
#include "host.h"

/* ASan has to be told of a switch to another stack (its fake stacks, and the
   bounds it checks the stack pointer against): without these it warns that
   it "doesn't fully support makecontext/swapcontext" and may report what
   isn't there.  loop_bottom/loop_size are the loop's stack, which a fiber
   switches back to; each fiber's own are its create's.  (The functions are
   declared here: gcc's and clang's sanitizer headers are in different
   places.) */
#if defined(__SANITIZE_ADDRESS__) || (defined(__has_feature) && __has_feature(address_sanitizer))
#define FIBER_ASAN 1
void __sanitizer_start_switch_fiber(void **fake_stack_save, const void *bottom, size_t size);
void __sanitizer_finish_switch_fiber(void *fake_stack_save, const void **bottom_old, size_t *size_old);
#endif

struct HostFiber {
    ucontext_t uc;
    void (*fn)(void *);
    void *arg;
    const char *sp;             /* where its stack was when it last yielded (NULL: never run) */
    int used;
#ifdef FIBER_ASAN
    void *fake;                 /* the fiber's fake stack while it isn't running */
#endif
};

/* The fibers: a pool in the image, not the host's heap, so that a snapshot
   of the console (state.c) has every suspended fiber's context at the
   address it was taken from, with its stack (docs/NETPLAY.md,
   "Snapshots"). */
#define NPOOL (2 * PORT_MAX_THREADS)
static HostFiber pool[NPOOL];

static ucontext_t loop_uc;
static HostFiber *running;
#ifdef FIBER_ASAN
static void *loop_fake;
static const void *loop_bottom;
static size_t loop_size;
#endif

/* the switches: from the loop into a fiber, from a fiber back to the loop,
   and from a fiber for good (its fake stack is freed) */
static void switch_in(HostFiber *f) {
#ifdef FIBER_ASAN
    __sanitizer_start_switch_fiber(&loop_fake, f->uc.uc_stack.ss_sp, f->uc.uc_stack.ss_size);
#endif
    swapcontext(&loop_uc, &f->uc);
#ifdef FIBER_ASAN
    __sanitizer_finish_switch_fiber(loop_fake, NULL, NULL);
#endif
}

static void switch_out(HostFiber *self, int last) {
    volatile char here = 0;
    self->sp = (const char *)&here;
#ifdef FIBER_ASAN
    __sanitizer_start_switch_fiber(last ? NULL : &self->fake, loop_bottom, loop_size);
#else
    (void)last;
#endif
    swapcontext(&self->uc, &loop_uc);
#ifdef FIBER_ASAN
    __sanitizer_finish_switch_fiber(self->fake, &loop_bottom, &loop_size);
#endif
}

static void f_init(void) { }

static void trampoline(void) {
    HostFiber *f = running;
#ifdef FIBER_ASAN
    __sanitizer_finish_switch_fiber(NULL, &loop_bottom, &loop_size);
#endif
    fiber_enter(f->fn, f->arg, f->uc.uc_stack.ss_sp, f->uc.uc_stack.ss_size);
    host_fatal("fiber returned");
}

static HostFiber *f_create(void (*fn)(void *), void *arg, void *stack, size_t size) {
    HostFiber *f = NULL;
    for (int i = 0; i < NPOOL && !f; i++)
        if (!pool[i].used)
            f = &pool[i];
    if (!f || !stack)
        host_fatal("fiber_create: no fiber left or no stack");
    memset(f, 0, sizeof *f);
    f->used = 1;
    f->fn = fn;
    f->arg = arg;
    getcontext(&f->uc);
    f->uc.uc_stack.ss_sp = stack;
    f->uc.uc_stack.ss_size = size;
    f->uc.uc_link = NULL;
    makecontext(&f->uc, trampoline, 0);
    return f;
}

static void f_run(HostFiber *f) {
    running = f;
    switch_in(f);
    running = NULL;
}

static void f_yield(HostFiber *self) { switch_out(self, 0); }

static __attribute__((noreturn)) void f_exit(HostFiber *self) {
    switch_out(self, 1);
    host_fatal("exited fiber resumed");
}

static void f_free(HostFiber *f) { f->used = 0; }

/* the console's state (state.c): the pool, every fiber's context */
void fiber_ucontext_state(HostStateAdd add) { add(pool, sizeof pool, "fiber.pool"); }
const void *fiber_ucontext_sp(const HostFiber *f) { return f->sp ? host_uc_sp(&f->uc, f->sp) : NULL; }

/* The lowest byte of a suspended context's stack that is still to be read:
   the stack pointer swapcontext saved in it.  Nothing below it is live:
   glibc's setcontext pushes the return address there before it reads it
   (x86), or returns through a register (aarch64), and a function's red
   zone doesn't outlive the call to swapcontext.  The bytes below are what
   deeper calls left, which differ with the host's history (the first
   buffer of sound opening the outputs, a log line), so a snapshot that
   took them would differ between games in the same state (the loopback
   harness's three players found it).  Elsewhere: `here`, a local of the
   switch, less a margin for the switch's own frame. */
const void *host_uc_sp(const void *uc, const void *here) {
    const ucontext_t *u = uc;
#if defined(__x86_64__)
    (void)here;
    return (const void *)u->uc_mcontext.gregs[REG_RSP];
#elif defined(__i386__)
    (void)here;
    return (const void *)u->uc_mcontext.gregs[REG_ESP];
#elif defined(__aarch64__)
    (void)here;
    return (const void *)u->uc_mcontext.sp;
#else
    (void)u;
    return (const char *)here - 1024;
#endif
}

static void f_call_on_loop(void (*fn)(void *), void *arg) { fn(arg); }

const FiberOps fiber_ucontext_ops = {
    "ucontext", f_init, f_create, f_run, f_yield, f_exit, f_free, f_call_on_loop,
};
#endif
