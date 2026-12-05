/*
 * The soft reset's N64 side (docs/PORT.md, "The reset button").
 *
 * After the NMI the N64 boots again as after a power-on: IPL3 copies the
 * cartridge's first MiB to 0x80000400 again, boot_code's entry clears its
 * bss, the boot thread loads main_code again (its data as in the ROM) and
 * main_code's init clears its bss, and an overlay is inflated again when
 * the game loads it.  The rest of RDRAM keeps what it had.  libultra's
 * osInitialize sets osResetType to 1 (an NMI) and keeps osAppNMIBuffer's
 * 64 bytes, which it clears after a power-on.
 *
 * The port: the variables of the N64 side's C (port_reset_section.h's
 * sections) as they were at startup, the overlays' too, RDRAM below
 * 0x80100400 as at startup (zero: the port has no IPL3 copy at power-on
 * either), the rest of it as it is: the fixed-address names there that the
 * game's C defines (common.h's PORT_FIXED: the framebuffers, the archive's
 * buffers, the audio heap...) are in those sections, and keep what they
 * had (keep_save, keep_restore).  osAppNMIBuffer is carried
 * over, and port_reset_count() is osInitialize's osResetType.
 */
#include <stdlib.h>
#include <string.h>
#include "port.h"
#include "port_overlay.h"

#undef malloc
#undef free
void *malloc(size_t n);
void free(void *p);

#if defined(__EMSCRIPTEN__)
extern char __start_fuse64r[] __attribute__((weak)), __stop_fuse64r[] __attribute__((weak));
#define DATA_LO __start_fuse64r
#define DATA_HI __stop_fuse64r
#define BSS_LO ((char *)0)
#define BSS_HI ((char *)0)
#elif defined(__APPLE__)
/* (Mach-O has no __start_/__stop_ names: the linker's section$ names,
   port_reset_section.h's __DATA,f64rd and f64rb) */
extern char f64rd_lo[] __asm("section$start$__DATA$f64rd");
extern char f64rd_hi[] __asm("section$end$__DATA$f64rd");
extern char f64rb_lo[] __asm("section$start$__DATA$f64rb");
extern char f64rb_hi[] __asm("section$end$__DATA$f64rb");
#define DATA_LO f64rd_lo
#define DATA_HI f64rd_hi
#define BSS_LO f64rb_lo
#define BSS_HI f64rb_hi
#elif defined(_WIN32)
/* (PE's linker has no such names: port_reset_section.h's .f64rd$m and
   .f64rb$m go between these, which lld sorts by what follows the $.  The
   markers' own bytes are in the bounds; nothing reads them.  The data
   ones aren't zero, or they would be the bss's.) */
#pragma clang section data = ".f64rd$a" bss = ".f64rb$a"
char port_f64rd_lo[1] = {1};
char port_f64rb_lo[1];
#pragma clang section data = ".f64rd$z" bss = ".f64rb$z"
char port_f64rd_hi[1] = {1};
char port_f64rb_hi[1];
#pragma clang section data = "" bss = ""
#define DATA_LO port_f64rd_lo
#define DATA_HI port_f64rd_hi
#define BSS_LO port_f64rb_lo
#define BSS_HI port_f64rb_hi
#else
extern char __start_fuse64rd[] __attribute__((weak)), __stop_fuse64rd[] __attribute__((weak));
extern char __start_fuse64rb[] __attribute__((weak)), __stop_fuse64rb[] __attribute__((weak));
#define DATA_LO __start_fuse64rd
#define DATA_HI __stop_fuse64rd
#define BSS_LO __start_fuse64rb
#define BSS_HI __stop_fuse64rb
#endif

/* what IPL3 writes at every boot: 1 MiB from 0x80000400 */
#define IPL3_END 0x100400u

extern s32 osAppNMIBuffer[16];

static char *data_copy;
static int resets;

/* (the sections' bytes, redzones and all, under AddressSanitizer) */
#if defined(__has_feature)
#if __has_feature(address_sanitizer)
#define NO_ASAN __attribute__((no_sanitize("address")))
#endif
#endif
#ifndef NO_ASAN
#define NO_ASAN
#endif

static NO_ASAN void copy(char *d, const char *s, size_t n) {
    for (size_t i = 0; i < n; i++)
        d[i] = s[i];
}

static NO_ASAN void zero(char *d, size_t n) {
    for (size_t i = 0; i < n; i++)
        d[i] = 0;
}

int port_reset_supported(void) {
    /* (the sections exist where the build made them: a section with no
       initialized variable would be missing, but the game has both) */
    return DATA_LO && DATA_HI > DATA_LO
#if !defined(__EMSCRIPTEN__)
           && BSS_LO && BSS_HI > BSS_LO
#endif
        ;
}

/* at startup, before anything of the game's runs */
void port_reset_init(void) {
    size_t n;
    if (data_copy || !port_reset_supported())
        return;
    n = (size_t)(DATA_HI - DATA_LO);
    data_copy = malloc(n);
    if (!data_copy)
        host_fatal("no memory for the soft reset's copy of the game's data");
    copy(data_copy, DATA_LO, n);
    if (host_verbose)
        host_log("reset: data %p+%ld, bss %p+%ld\n", (void *)DATA_LO, (long)n, (void *)BSS_LO,
                 (long)(BSS_HI - BSS_LO));
}

/* the fixed-address names from 0x80100400 on that are in the reset's
   sections (the game's C's: PORT_FIXED), whose bytes RDRAM keeps over the
   NMI: saved (keep_save) before the sections are put back, and put back
   after them (keep_restore) */
static struct {
    char *p;
    size_t n;
} keep[64];
static unsigned nkeep;
static char *keep_buf;

static int in_sections(const char *p) {
    return (p >= DATA_LO && p < DATA_HI) || (BSS_LO && p >= BSS_LO && p < BSS_HI);
}

static void keep_one(const void *p, size_t n) {
    if (!in_sections(p))
        return;
    if (nkeep == sizeof keep / sizeof keep[0])
        host_fatal("reset: more than %u fixed-address names to keep", nkeep);
    keep[nkeep].p = (char *)p;
    keep[nkeep].n = n;
    nkeep++;
}

static void keep_save(void) {
    size_t total = 0, at = 0;
    unsigned i;
    nkeep = 0;
    port_image_each(IPL3_END, PORT_RDRAM_SIZE, keep_one);
    for (i = 0; i < nkeep; i++)
        total += keep[i].n;
    free(keep_buf);
    keep_buf = malloc(total ? total : 1);
    if (!keep_buf)
        host_fatal("no memory for the soft reset's copy of RDRAM");
    for (i = 0; i < nkeep; at += keep[i].n, i++)
        copy(keep_buf + at, keep[i].p, keep[i].n);
}

static void keep_restore(void) {
    size_t at = 0;
    unsigned i;
    for (i = 0; i < nkeep; at += keep[i].n, i++)
        copy(keep[i].p, keep_buf + at, keep[i].n);
}

/* how many NMIs since the power-on: osInitialize's osResetType is 1 after one */
int port_reset_count(void) { return resets; }

/* the NMI: the N64 side's memory as the boot after it finds it (the host
   resets its devices and threads: port/host/main.c) */
void port_reset_game(void) {
    s32 nmi[16];
    unsigned i;
    if (!data_copy)
        host_fatal("no soft reset in this build (docs/PORT.md, \"The reset button\")");
    resets++;
    memcpy(nmi, osAppNMIBuffer, sizeof nmi);
    keep_save();
    copy(DATA_LO, data_copy, (size_t)(DATA_HI - DATA_LO));
    if (BSS_LO) {
        zero(BSS_LO, (size_t)(BSS_HI - BSS_LO));
        /* (the variables there whose values are the ROM's: zeros in the
           executable, docs/PORT.md "The ROM's data") */
        host_rom_refill(BSS_LO, BSS_HI);
    }
    keep_restore();
    memcpy(osAppNMIBuffer, nmi, sizeof nmi);
    for (i = 0; i < port_noverlays; i++)
        port_overlay_reset(i);
    port_image_zero(IPL3_END);
}

/* the console's state (port/host/state.c): the N64 side's C's variables
   (the reset's sections) and the NMIs so far; a build without the
   sections has no snapshots */
void port_reset_state(HostStateAdd add) {
    if (!port_reset_supported())
        host_fatal("no snapshots in this build: the N64 side's variables aren't in sections of their own "
                   "(docs/NETPLAY.md, \"Snapshots\")");
    add(DATA_LO, (size_t)(DATA_HI - DATA_LO), "fuse64rd");
    if (BSS_LO)
        add(BSS_LO, (size_t)(BSS_HI - BSS_LO), "fuse64rb");
    add(&resets, sizeof resets, "reset.resets");
}
