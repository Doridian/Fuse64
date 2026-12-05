/*
 * [DozerEncore's port/host/fiber.h, the same author's (AGPL-3.0): NOTICES.md.]
 * The context switch under threads.c: how a game thread's native C gets a
 * stack of its own and hands the CPU back.  threads.c does all the
 * scheduling; a backend only switches, and only between the loop and one
 * fiber (a star: the loop runs a fiber, the fiber yields back to the
 * loop, never fiber to fiber).  So the loop is never inside a fiber, and
 * can return to its caller (a browser's frame callback) between any two
 * fiber_run()s.
 *
 * Backends:
 *   ucontext  makecontext/swapcontext on the one OS thread (Linux's default)
 *   pthread   an OS thread per fiber, exactly one of them (or the loop)
 *             running at a time, handed the CPU with a mutex and condition
 *             variables (macOS, and emscripten with pthreads)
 *   asyncify  emscripten's fibers, all on the page's one thread (the
 *             browser build: fiber_asyncify.c)
 *   ctx       a switch of our own (fiber_ctx.c), all on the one OS thread
 *             (Windows, macOS, and musl on x86-64, i386 and aarch64)
 * The first of ucontext, ctx and pthread that the build has is the
 * default; the environment's PORT_THREADS=ucontext|ctx|pthread picks
 * another the build has at startup, so the same executable runs either.
 * All run the same code in the same order, so a deterministic run is the
 * same on any (docs/PORT.md, "Threads without ucontext").
 */
#ifndef FIBER_H
#define FIBER_H

#include <stddef.h>

/* fiber_ctx.c's switch: where it has the assembly (not on WebAssembly) */
#if !defined(__EMSCRIPTEN__) && (defined(__x86_64__) || defined(__i386__) || (defined(__aarch64__) && !defined(_WIN32)))
#define PORT_HAVE_CTX 1
/* a new context on [stack, stack + size) that will run entry(arg): its
   stack pointer, for port_ctx_swap */
void *port_ctx_make(void *stack, size_t size, void (*entry)(void *), void *arg);
/* the running context suspended, its stack pointer stored in *from, and
   the one at *to resumed (until something swaps back to *from) */
void port_ctx_swap(void **from, void *const *to);
#endif

typedef struct HostFiber HostFiber;

/* on the loop's thread, before any other call */
void fiber_init(void);
/* the backend chosen: "ucontext", "ctx", "pthread" or "asyncify" */
const char *fiber_backend(void);
/* --ctx-check: fiber_ctx.c's switch and a restore of its stacks, without
   the ROM (0: as it should be; a build without it says so and gives 0) */
int port_ctx_check(void);
/* a fiber that will run fn(arg) on `stack` (size bytes, owned by the
   caller) from its first fiber_run; stack may be NULL for the backend's
   own (pthread only: the others need one) */
HostFiber *fiber_create(void (*fn)(void *), void *arg, void *stack, size_t size);
/* the loop: run f until it yields or exits */
void fiber_run(HostFiber *f);
/* the running fiber: back to the loop, until the next fiber_run(self) */
void fiber_yield(HostFiber *self);
/* the running fiber: back to the loop for good; fn's frames are dropped */
void fiber_exit(HostFiber *self) __attribute__((noreturn));
/* free a fiber that isn't running (suspended, exited or never run); its
   frames are dropped, and then its stack is the caller's again */
void fiber_free(HostFiber *f);
/* run fn(arg) on the loop's OS thread and return: for what is tied to it
   (the GL context, SDL's window).  A plain call but in the pthread backend. */
void fiber_call_on_loop(void (*fn)(void *), void *arg);

/* Where a fiber's first frame is: FIBER_TOP_GAP below the top of its
   stack (fiber.c's fiber_enter) */
#define FIBER_TOP_GAP 0x10000
/* the console's state (state.c, docs/NETPLAY.md "Snapshots"): the fibers'
   contexts given to add (0: the backend can't: its contexts are the host's),
   and where a suspended fiber's stack was when it yielded (NULL: never run,
   or unknown) */
#include "host.h"
int fiber_state(HostStateAdd add);
const void *fiber_sp(const HostFiber *f);

/* a backend's entry points (fiber.c dispatches to one) */
typedef struct {
    const char *name;
    void (*init)(void);
    HostFiber *(*create)(void (*fn)(void *), void *arg, void *stack, size_t size);
    void (*run)(HostFiber *f);
    void (*yield)(HostFiber *self);
    void (*exit)(HostFiber *self) __attribute__((noreturn));
    void (*free)(HostFiber *f);
    void (*call_on_loop)(void (*fn)(void *), void *arg);
} FiberOps;
extern const FiberOps fiber_ucontext_ops, fiber_ctx_ops, fiber_pthread_ops, fiber_asyncify_ops;
/* a backend's start of a fiber: fn(arg), from the same stack address in
   every backend (fiber.c) */
void fiber_enter(void (*fn)(void *), void *arg, void *stack, size_t size);

#endif
