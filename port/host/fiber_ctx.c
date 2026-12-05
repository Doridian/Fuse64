/*
 * fiber.h on a context switch of our own: every fiber on the one OS thread,
 * as with ucontext, and everything a suspended one is in our memory: its
 * stack (runtime.c's, coro.c's: the image's) and the stack pointer it was
 * switched away at, a word of the pool.  Windows' and macOS's backend
 * (docs/PORT.md, "Threads and tasks"), and where there is no ucontext
 * (musl) on the architectures it has: x86-64, i386 and aarch64.
 *
 * Why not the host's: a snapshot of the console (state.c, docs/NETPLAY.md
 * "Snapshots") puts a suspended context back by copying bytes, so the
 * context has to be bytes we know of at an address that stays.  A Windows
 * fiber is a block the system allocates (its registers, its stack's bounds,
 * its fiber-local storage) with a stack the system allocates too, at
 * addresses that differ from run to run; macOS has ucontext only for x86
 * (getcontext and makecontext fail on arm64, ENOTSUP), so its threads were
 * host threads, whose contexts are the kernel's.  Here a switch is a
 * function call: port_ctx_swap pushes the registers a call must keep (the
 * ABI's callee-saved ones) on the running stack, stores the stack pointer
 * through its first argument, loads the second and pops the other's.  So
 * a suspended context is its stack from the saved pointer up, registers
 * included, which state.c takes as it takes ucontext's (with the pool,
 * where the pointer is), and nothing below it is live.
 *
 * Windows keeps a thread's stack bounds in its TEB (the TIB's StackBase
 * and StackLimit, and DeallocationStack), which its exception dispatch and
 * unwinding check a frame against; i386 also the head of the SEH chain
 * (fs:0).  A switch saves them with the registers and puts the other's
 * back, as Windows' SwitchToFiber does (and Boost.Context's fcontext);
 * a new context has its own stack's bounds and an empty chain.  The
 * floating-point control words (MXCSR, x87's, FPCR) are the thread's: the
 * port never changes them, and their sticky flags are no state of the
 * game's, so they aren't switched (nor in a snapshot).
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fiber.h"
#include "host.h"

#ifdef PORT_HAVE_CTX

/* ---- the switch -------------------------------------------------------------- */

#if defined(__APPLE__) || (defined(_WIN32) && defined(__i386__))
#define CTX_SYM(n) "_" #n
#else
#define CTX_SYM(n) #n
#endif
#if defined(__ELF__)
#define CTX_FUNC(n) ".globl " CTX_SYM(n) "\n.hidden " CTX_SYM(n) "\n.type " CTX_SYM(n) ",%function\n" CTX_SYM(n) ":\n"
#elif defined(__APPLE__)
#define CTX_FUNC(n) ".globl " CTX_SYM(n) "\n.private_extern " CTX_SYM(n) "\n" CTX_SYM(n) ":\n"
#else
#define CTX_FUNC(n) ".globl " CTX_SYM(n) "\n" CTX_SYM(n) ":\n"
#endif

/* port_ctx_swap(&from, &to): the running context suspended (its stack
   pointer stored in from), to's resumed.  (Both by address: the words
   left on a suspended stack are then the pool's addresses, not another
   stack's pointer: i386 passes them on the stack, where a snapshot has
   them, and the loop's stack pointer at a switch follows the host's
   calls, which differ between two games in the same state.)  port_ctx_start: where a new
   context begins (port_ctx_make's frame): entry(arg), from callee-saved
   registers, on a 16-aligned stack. */
#if defined(__x86_64__) && defined(_WIN32)
/* Win64: rbx, rbp, rdi, rsi, r12-r15 and xmm6-xmm15 kept; the TIB's
   StackBase (gs:0x08), StackLimit (gs:0x10) and DeallocationStack
   (gs:0x1478).  The frame below the eight pushes: xmm6-15 at 0-159, the
   TIB's three words at 160-183. */
#define CTX_WORDS 32
__asm__(".text\n.p2align 4\n" CTX_FUNC(port_ctx_swap)
        "pushq %rbp\n pushq %rbx\n pushq %rdi\n pushq %rsi\n"
        "pushq %r12\n pushq %r13\n pushq %r14\n pushq %r15\n"
        "subq $184, %rsp\n"
        "movups %xmm6, 0(%rsp)\n movups %xmm7, 16(%rsp)\n movups %xmm8, 32(%rsp)\n"
        "movups %xmm9, 48(%rsp)\n movups %xmm10, 64(%rsp)\n movups %xmm11, 80(%rsp)\n"
        "movups %xmm12, 96(%rsp)\n movups %xmm13, 112(%rsp)\n movups %xmm14, 128(%rsp)\n"
        "movups %xmm15, 144(%rsp)\n"
        "movq %gs:0x08, %rax\n movq %rax, 160(%rsp)\n"
        "movq %gs:0x10, %rax\n movq %rax, 168(%rsp)\n"
        "movq %gs:0x1478, %rax\n movq %rax, 176(%rsp)\n"
        "movq %rsp, (%rcx)\n"
        "movq (%rdx), %rsp\n"
        "movq 160(%rsp), %rax\n movq %rax, %gs:0x08\n"
        "movq 168(%rsp), %rax\n movq %rax, %gs:0x10\n"
        "movq 176(%rsp), %rax\n movq %rax, %gs:0x1478\n"
        "movups 0(%rsp), %xmm6\n movups 16(%rsp), %xmm7\n movups 32(%rsp), %xmm8\n"
        "movups 48(%rsp), %xmm9\n movups 64(%rsp), %xmm10\n movups 80(%rsp), %xmm11\n"
        "movups 96(%rsp), %xmm12\n movups 112(%rsp), %xmm13\n movups 128(%rsp), %xmm14\n"
        "movups 144(%rsp), %xmm15\n"
        "addq $184, %rsp\n"
        "popq %r15\n popq %r14\n popq %r13\n popq %r12\n"
        "popq %rsi\n popq %rdi\n popq %rbx\n popq %rbp\n"
        "ret\n"
        ".p2align 4\n" CTX_FUNC(port_ctx_start)
        "movq %r12, %rcx\n xorl %ebp, %ebp\n andq $-16, %rsp\n subq $32, %rsp\n"
        "callq *%rbx\n ud2\n");
#elif defined(__x86_64__)
/* SysV: rbx, rbp, r12-r15 kept */
#define CTX_WORDS 8
__asm__(".text\n.p2align 4\n" CTX_FUNC(port_ctx_swap)
        "pushq %rbp\n pushq %rbx\n pushq %r12\n pushq %r13\n pushq %r14\n pushq %r15\n"
        "movq %rsp, (%rdi)\n"
        "movq (%rsi), %rsp\n"
        "popq %r15\n popq %r14\n popq %r13\n popq %r12\n popq %rbx\n popq %rbp\n"
        "ret\n"
        ".p2align 4\n" CTX_FUNC(port_ctx_start)
        "movq %r12, %rdi\n xorl %ebp, %ebp\n andq $-16, %rsp\n"
        "callq *%rbx\n ud2\n");
#elif defined(__i386__)
/* cdecl: ebx, ebp, esi, edi kept; on Windows the TIB's ExceptionList
   (fs:0), StackBase (fs:4), StackLimit (fs:8) and DeallocationStack
   (fs:0xE0C) */
#define CTX_WORDS 12
#ifdef _WIN32
#define CTX_TIB_SAVE "pushl %fs:0\n pushl %fs:4\n pushl %fs:8\n pushl %fs:0xE0C\n"
#define CTX_TIB_LOAD "popl %fs:0xE0C\n popl %fs:8\n popl %fs:4\n popl %fs:0\n"
#else
#define CTX_TIB_SAVE ""
#define CTX_TIB_LOAD ""
#endif
__asm__(".text\n.p2align 4\n" CTX_FUNC(port_ctx_swap)
        "movl 4(%esp), %eax\n movl 8(%esp), %edx\n"
        "pushl %ebp\n pushl %ebx\n pushl %esi\n pushl %edi\n" CTX_TIB_SAVE
        "movl %esp, (%eax)\n"
        "movl (%edx), %esp\n" CTX_TIB_LOAD
        "popl %edi\n popl %esi\n popl %ebx\n popl %ebp\n"
        "ret\n"
        ".p2align 4\n" CTX_FUNC(port_ctx_start)
        "xorl %ebp, %ebp\n andl $-16, %esp\n subl $12, %esp\n pushl %esi\n"
        "calll *%ebx\n ud2\n");
#elif defined(__aarch64__)
/* AAPCS64: x19-x29, x30 (the return address) and d8-d15 kept (x18 is the
   platform's on macOS and Windows: not touched) */
#define CTX_WORDS 20
__asm__(".text\n.p2align 4\n" CTX_FUNC(port_ctx_swap)
        "sub sp, sp, #160\n"
        "stp x19, x20, [sp, #0]\n stp x21, x22, [sp, #16]\n stp x23, x24, [sp, #32]\n"
        "stp x25, x26, [sp, #48]\n stp x27, x28, [sp, #64]\n stp x29, x30, [sp, #80]\n"
        "stp d8, d9, [sp, #96]\n stp d10, d11, [sp, #112]\n stp d12, d13, [sp, #128]\n"
        "stp d14, d15, [sp, #144]\n"
        "mov x9, sp\n str x9, [x0]\n"
        "ldr x9, [x1]\n mov sp, x9\n"
        "ldp x19, x20, [sp, #0]\n ldp x21, x22, [sp, #16]\n ldp x23, x24, [sp, #32]\n"
        "ldp x25, x26, [sp, #48]\n ldp x27, x28, [sp, #64]\n ldp x29, x30, [sp, #80]\n"
        "ldp d8, d9, [sp, #96]\n ldp d10, d11, [sp, #112]\n ldp d12, d13, [sp, #128]\n"
        "ldp d14, d15, [sp, #144]\n"
        "add sp, sp, #160\n"
        "ret\n"
        ".p2align 4\n" CTX_FUNC(port_ctx_start)
        "mov x0, x20\n mov x29, xzr\n mov x30, xzr\n"
        "blr x19\n brk #0\n");
#endif

void port_ctx_start(void);

/* A new context's frame at the top of [stack, stack + size): what
   port_ctx_swap pops, the callee-saved registers zero but two (the entry
   and its argument), the return address port_ctx_start */
void *port_ctx_make(void *stack, size_t size, void (*entry)(void *), void *arg) {
    uintptr_t top = ((uintptr_t)stack + size) & ~(uintptr_t)15;
    void **sp = (void **)top - CTX_WORDS;
    memset(sp, 0, CTX_WORDS * sizeof *sp);
#if defined(__x86_64__) && defined(_WIN32)
    /* (xmm6-15: words 0-19; the TIB: 20-22; r15 r14 r13 r12 rsi rdi rbx
       rbp: 23-30; the return address: 31) */
    sp[20] = (void *)top;
    sp[21] = stack;
    sp[22] = stack;
    sp[26] = arg;
    sp[29] = (void *)entry;
    sp[31] = (void *)port_ctx_start;
#elif defined(__x86_64__)
    /* (r15 r14 r13 r12 rbx rbp: 0-5; the return address: 6; 7 pads) */
    sp[3] = arg;
    sp[4] = (void *)entry;
    sp[6] = (void *)port_ctx_start;
#elif defined(__i386__)
    /* (Windows: the TIB's DeallocationStack, StackLimit, StackBase and
       ExceptionList (-1: the chain's end): 0-3; edi esi ebx ebp: 4-7;
       the return address: 8) */
#ifdef _WIN32
    sp[0] = stack;
    sp[1] = stack;
    sp[2] = (void *)top;
    sp[3] = (void *)(intptr_t)-1;
    sp[5] = arg;
    sp[6] = (void *)entry;
    sp[8] = (void *)port_ctx_start;
#else
    /* (edi esi ebx ebp: 0-3; the return address: 4) */
    sp[1] = arg;
    sp[2] = (void *)entry;
    sp[4] = (void *)port_ctx_start;
#endif
#elif defined(__aarch64__)
    /* (x19-x30: 0-11; d8-d15: 12-19) */
    sp[0] = (void *)entry;
    sp[1] = arg;
    sp[11] = (void *)port_ctx_start;
#endif
    return sp;
}

/* ---- the fibers -------------------------------------------------------------- */

#if defined(__SANITIZE_ADDRESS__) || (defined(__has_feature) && __has_feature(address_sanitizer))
#define FIBER_ASAN 1
void __sanitizer_start_switch_fiber(void **fake_stack_save, const void *bottom, size_t size);
void __sanitizer_finish_switch_fiber(void *fake_stack_save, const void **bottom_old, size_t *size_old);
#endif

struct HostFiber {
    void *sp;                   /* its stack pointer while it isn't running */
    void (*fn)(void *);
    void *arg;
    void *stack;
    size_t size;
    int used;
#ifdef FIBER_ASAN
    void *fake;
#endif
};

/* The fibers: a pool in the image, as fiber_ucontext.c's, so that a
   snapshot has every suspended fiber's stack pointer where it was */
#define NPOOL (2 * PORT_MAX_THREADS)
static HostFiber pool[NPOOL];

static void *loop_sp;
#ifdef FIBER_ASAN
static void *loop_fake;
static const void *loop_bottom;
static size_t loop_size;
#endif

static void f_init(void) { }

static void entry(void *p) {
    HostFiber *f = p;
#ifdef FIBER_ASAN
    __sanitizer_finish_switch_fiber(NULL, &loop_bottom, &loop_size);
#endif
    fiber_enter(f->fn, f->arg, f->stack, f->size);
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
    f->stack = stack;
    f->size = size;
    f->sp = port_ctx_make(stack, size, entry, f);
    return f;
}

static void f_run(HostFiber *f) {
#ifdef FIBER_ASAN
    __sanitizer_start_switch_fiber(&loop_fake, f->stack, f->size);
#endif
    port_ctx_swap(&loop_sp, &f->sp);
#ifdef FIBER_ASAN
    __sanitizer_finish_switch_fiber(loop_fake, NULL, NULL);
#endif
}

static void switch_out(HostFiber *self, int last) {
#ifdef FIBER_ASAN
    __sanitizer_start_switch_fiber(last ? NULL : &self->fake, loop_bottom, loop_size);
#else
    (void)last;
#endif
    port_ctx_swap(&self->sp, &loop_sp);
#ifdef FIBER_ASAN
    __sanitizer_finish_switch_fiber(self->fake, &loop_bottom, &loop_size);
#endif
}

static void f_yield(HostFiber *self) { switch_out(self, 0); }

static __attribute__((noreturn)) void f_exit(HostFiber *self) {
    switch_out(self, 1);
    host_fatal("exited fiber resumed");
}

static void f_free(HostFiber *f) { f->used = 0; }

static void f_call_on_loop(void (*fn)(void *), void *arg) { fn(arg); }

/* the console's state (state.c): the pool, every fiber's stack pointer
   (a new one's too: its frame is at its stack's top) */
void fiber_ctx_state(HostStateAdd add) { add(pool, sizeof pool, "fiber.pool"); }
const void *fiber_ctx_sp(const HostFiber *f) { return f->sp; }

const FiberOps fiber_ctx_ops = {
    "ctx", f_init, f_create, f_run, f_yield, f_exit, f_free, f_call_on_loop,
};

/* ---- the check (--ctx-check) --------------------------------------------------
   Without the ROM, so that CI runs it on every package (the Windows x64 and
   macOS arm64 switches run nowhere else): a "thread" with ten doubles and
   a hash live across its switches (the callee-saved registers: xmm6-15 on
   Win64, d8-d15 on aarch64), which yields to the loop, and every third
   step runs a "task" on another stack, which touches 24 KiB of its frame
   (Windows' stack probes) and yields to the loop from there, as a game
   thread does from 530C0's tasks (coro.c).  Then the snapshot's model: each
   stack taken from its lowest saved stack pointer up, the rest of it
   scribbled over, put back, and the steps after it played again: the
   same values as the first time, and as a run from the start. */
#ifdef _WIN32
#include <windows.h>
#endif

#define CHK_STACK (128 * 1024)
#define CHK_N1 40
#define CHK_N2 40
static uint8_t chk_stack[2][CHK_STACK] __attribute__((aligned(16)));
static void *chk_main, *chk_fsp, *chk_a, *chk_b;
static uint64_t chk_out;
static const char *chk_why;

static uint64_t chk_bits(double d) {
    uint64_t u;
    memcpy(&u, &d, sizeof u);
    return u;
}

#ifdef _WIN32
static void chk_tib(int k) {
    NT_TIB *tib = (NT_TIB *)NtCurrentTeb();
    uint8_t *lo = chk_stack[k], *hi = lo + CHK_STACK;
    if ((uint8_t *)tib->StackLimit != lo || (uint8_t *)tib->StackBase != hi)
        chk_why = "the TIB's stack bounds aren't the context's";
}
#else
#define chk_tib(k) ((void)0)
#endif

static void chk_task(void *arg) {
    uint64_t x = (uintptr_t)arg;
    for (;;) {
        volatile uint8_t big[24 * 1024];
        chk_tib(1);
        x = x * 6364136223846793005ull + 1442695040888963407ull;
        /* (every page written, one at a place that varies read back: the
           whole array is in the frame) */
        for (size_t k = 0; k < sizeof big; k += 4096)
            big[k] = (uint8_t)(x >> (k / 4096));
        big[(x >> 20) % sizeof big] = (uint8_t)x;
        chk_out ^= x + big[(x >> 20) % sizeof big] + big[sizeof big - 4096];
        port_ctx_swap(&chk_fsp, &chk_main);
        port_ctx_swap(&chk_b, &chk_a);
    }
}

static void chk_thread(void *arg) {
    double s0 = 1, s1 = 2, s2 = 3, s3 = 4, s4 = 5, s5 = 6, s6 = 7, s7 = 8, s8 = 9, s9 = 10;
    uint64_t h = 1469598103934665603ull ^ (uintptr_t)arg;
    for (unsigned i = 0;; i++) {
        chk_tib(0);
        s0 = s0 * 1.0000001 + i;
        s1 = s1 * 0.9999999 + s0;
        s2 = s2 + s1 / 3.0;
        s3 = s3 * 1.5 - s2 / 7.0;
        s4 = s4 + s3 * 0.25;
        s5 = s5 - s4 / 11.0;
        s6 = s6 * 0.5 + s5;
        s7 = s7 + s6 / 13.0;
        s8 = s8 * 1.25 - s7 / 17.0;
        s9 = s9 + s8 * 0.125;
        h = (h ^ i) * 1099511628211ull;
        chk_out = h ^ chk_bits(s0) ^ chk_bits(s1) ^ chk_bits(s2) ^ chk_bits(s3) ^ chk_bits(s4) ^ chk_bits(s5) ^
                  chk_bits(s6) ^ chk_bits(s7) ^ chk_bits(s8) ^ chk_bits(s9);
        if (i % 3 == 2)
            port_ctx_swap(&chk_a, &chk_b);
        else
            port_ctx_swap(&chk_fsp, &chk_main);
    }
}

static void chk_start(void) {
    chk_fsp = port_ctx_make(chk_stack[0], CHK_STACK, chk_thread, (void *)(uintptr_t)5);
    chk_b = port_ctx_make(chk_stack[1], CHK_STACK, chk_task, (void *)(uintptr_t)7);
}

static uint64_t chk_step(void) {
#ifdef _WIN32
    NT_TIB *tib = (NT_TIB *)NtCurrentTeb();
    void *base = tib->StackBase, *limit = tib->StackLimit;
#endif
    port_ctx_swap(&chk_main, &chk_fsp);
#ifdef _WIN32
    if (tib->StackBase != base || tib->StackLimit != limit)
        chk_why = "the loop's TIB wasn't put back";
#endif
    return chk_out;
}

int port_ctx_check(void) {
    static uint64_t first[CHK_N1 + CHK_N2], again[CHK_N2], fresh[CHK_N1 + CHK_N2];
    static uint8_t saved[2][CHK_STACK];
    void *sps[3];
    uint8_t *low[2];
    size_t n[2];
    int i, k, j;
    chk_start();
    for (i = 0; i < CHK_N1; i++)
        first[i] = chk_step();
    /* the snapshot: from each stack's lowest saved pointer up */
    sps[0] = chk_fsp;
    sps[1] = chk_a;
    sps[2] = chk_b;
    for (k = 0; k < 2; k++) {
        uint8_t *lo = chk_stack[k], *hi = lo + CHK_STACK;
        low[k] = hi;
        for (j = 0; j < 3; j++)
            if ((uint8_t *)sps[j] >= lo && (uint8_t *)sps[j] < hi && (uint8_t *)sps[j] < low[k])
                low[k] = sps[j];
        n[k] = (size_t)(hi - low[k]);
        memcpy(saved[k], low[k], n[k]);
    }
    for (i = 0; i < CHK_N2; i++)
        first[CHK_N1 + i] = chk_step();
    /* put back, below the pointers scribbled over */
    for (k = 0; k < 2; k++) {
        memset(chk_stack[k], 0xA5, (size_t)(low[k] - chk_stack[k]));
        memcpy(low[k], saved[k], n[k]);
    }
    chk_fsp = sps[0];
    chk_a = sps[1];
    chk_b = sps[2];
    chk_out = first[CHK_N1 - 1];
    for (i = 0; i < CHK_N2; i++)
        again[i] = chk_step();
    /* and from the start again, on the scribbled stacks */
    memset(chk_stack, 0x5A, sizeof chk_stack);
    chk_out = 0;
    chk_start();
    for (i = 0; i < CHK_N1 + CHK_N2; i++)
        fresh[i] = chk_step();
    if (!chk_why && memcmp(again, first + CHK_N1, sizeof again))
        chk_why = "the steps after a restore differ from the first time";
    if (!chk_why && memcmp(fresh, first, sizeof fresh))
        chk_why = "a run from the start differs from the first";
    if (!chk_why && (first[0] == first[1] || first[1] == first[2]))
        chk_why = "the steps give nothing";
    if (chk_why) {
        fprintf(stderr, "ctx check: FAILED: %s\n", chk_why);
        return 1;
    }
    printf("ctx check: ok (%d steps, a restore after the %d-th: %lu and %lu bytes of stack, the same steps "
           "again)\n",
           CHK_N1 + CHK_N2, CHK_N1, (unsigned long)n[0], (unsigned long)n[1]);
    return 0;
}
#else
int port_ctx_check(void) {
    printf("ctx check: this build has no switch of its own (fiber_ctx.c)\n");
    return 0;
}
#endif
