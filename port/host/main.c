/*
 * The host program: the cartridge and the "interrupt" loop (DozerEncore's
 * port/host/main.c, cut down).
 *
 * The game runs as fibers (threads.c) on the main OS thread.  This loop
 * runs whenever no game thread can: it delivers the events the hardware
 * would raise (the VI retrace at 60 Hz, 50 in eu; timers; SP and DP task
 * completion) and picks the next thread by libultra's priority rules.
 *
 * Time: --deterministic (and headless runs by default) keeps a virtual
 * clock that moves only from one event to the next when every thread
 * waits, so a run is the same on every host and every time; otherwise the
 * host's clock paces the retraces.
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifndef _WIN32
#include <signal.h>
#include <unistd.h>
#endif
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

#include "fiber.h"
#include "host.h"
#include "pack.h"

void port_spin_wait(void);

#if defined(VERSION_JP)
#define ROM_DEFAULT "baserom.jp.z64"
#define ROM_CODE "NBMJ"
#define ROM_NAME "Baku Bomberman (Japan)"
#elif defined(VERSION_EU)
#define ROM_DEFAULT "baserom.eu.z64"
#define ROM_CODE "NBMP"
#define ROM_NAME "Bomberman 64 (Europe)"
#else
#define ROM_DEFAULT "baserom.us.z64"
#define ROM_CODE "NBME"
#define ROM_NAME "Bomberman 64 (USA)"
#endif

int host_verbose;
int host_headless;
int host_max_frames;
int host_gfx_hud_sides = 1;          /* (widescreen) the HUD at the sides: --no-hud-sides 0 */
const char *host_screenshot_prefix;
int host_screenshot_every;
const char *host_save_dir = ".";
int host_save_dir_given;
const char *host_input_script;
unsigned host_vi_count;
static int deterministic = -1;
static uint8_t *rom;
static uint32_t rom_size;

void host_log(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
}

/* host_fatal shows its message in a box too while the ROM is found and
   loaded with a window to come (a package started from its icon has no
   terminal) */
static int fatal_box;

void host_fatal(const char *fmt, ...) {
    va_list ap;
    fprintf(stderr, "fuse64: ");
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fprintf(stderr, "\n");
    if (fatal_box) {
        char msg[1024];
        va_start(ap, fmt);
        vsnprintf(msg, sizeof msg, fmt, ap);
        va_end(ap);
        host_error_box(msg);
    }
    host_threads_dump();
    fflush(stderr);
    exit(1);
}

int host_is_deterministic(void) { return deterministic; }

/* ---- the cartridge ---------------------------------------------------------- */

uint32_t host_rom_size(void) { return rom_size; }
const uint8_t *host_rom(void) { return rom; }

void host_rom_read(void *dst, uint32_t addr, uint32_t len) {
    addr &= 0x0FFFFFFF;
    if (host_verbose > 2)
        host_log("rom %06X %X -> %p\n", (unsigned)addr, (unsigned)len, dst);
    if (addr >= rom_size) {
        memset(dst, 0, len);
        return;
    }
    if (addr + len > rom_size) {
        memset((uint8_t *)dst + (rom_size - addr), 0, addr + len - rom_size);
        len = rom_size - addr;
    }
    memcpy(dst, rom + addr, len);
    port_wc_mark(dst, len, 0);
}

/* ROM to .z64's byte order (from .n64's little-endian words or .v64's
   swapped halves); 1 if it is this build's ROM: an N64 ROM, this version's
   game code, and the data this build takes from it (host_rom_fill_check) */
int host_rom_ours(uint8_t *r, uint32_t n, char *err, size_t errn) {
    if (n < 0x1000) {
        if (err)
            snprintf(err, errn, "not a ROM");
        return 0;
    }
    if (r[0] == 0x40 && r[1] == 0x12) {
        for (uint32_t i = 0; i + 3 < n; i += 4) {
            uint8_t a = r[i], b = r[i + 1];
            r[i] = r[i + 3]; r[i + 1] = r[i + 2]; r[i + 2] = b; r[i + 3] = a;
        }
    } else if (r[0] == 0x37 && r[1] == 0x80) {
        for (uint32_t i = 0; i + 1 < n; i += 2) {
            uint8_t a = r[i];
            r[i] = r[i + 1]; r[i + 1] = a;
        }
    }
    if (r[0] != 0x80 || r[1] != 0x37) {
        if (err)
            snprintf(err, errn, "not an N64 ROM");
        return 0;
    }
    if (memcmp(r + 0x3B, ROM_CODE, 4) != 0) {
        if (err)
            snprintf(err, errn, "game code %.4s, this port is built for %s", (const char *)r + 0x3B, ROM_CODE);
        return 0;
    }
    if (!host_rom_fill_check(r, n)) {
        if (err)
            snprintf(err, errn, "this ROM's data isn't what this build was made from (give the %s ROM)", ROM_NAME);
        return 0;
    }
    return 1;
}

static void load_rom(const char *path) {
    char err[160];
    /* a resource pack (pack.c): the ROM's image made from its files */
    if (pack_is_pack(path)) {
        int edited = 0;
        struct timespec a, b;
        clock_gettime(CLOCK_MONOTONIC, &a);
        rom = pack_build_rom(path, &rom_size, &edited);
        clock_gettime(CLOCK_MONOTONIC, &b);
        if (host_verbose || edited)
            host_log("pack %s: the ROM image made in %.0f ms%s\n", path,
                     (double)(b.tv_sec - a.tv_sec) * 1e3 + (double)(b.tv_nsec - a.tv_nsec) / 1e6,
                     edited ? " (edited: not the ROM it was made from)" : "");
        if (!host_rom_ours(rom, rom_size, err, sizeof err))
            host_fatal("%s: %s", path, err);
        host_rom_fill(rom, rom_size);
        return;
    }
    FILE *f = fopen(path, "rb");
    if (!f)
        host_fatal("can't open the ROM %s (give the path of your own %s ROM)", path, ROM_NAME);
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n < 0x1000 || n > 64 * 1024 * 1024)
        host_fatal("%s: not a ROM", path);
    rom = malloc((size_t)n);
    if (!rom || fread(rom, 1, (size_t)n, f) != (size_t)n)
        host_fatal("%s: read error", path);
    fclose(f);
    rom_size = (uint32_t)n;
    if (!host_rom_ours(rom, rom_size, err, sizeof err))
        host_fatal("%s: %s", path, err);
    /* the game's data, before anything reads it */
    host_rom_fill(rom, rom_size);
}

/* ---- time -------------------------------------------------------------------- */

static uint64_t virtual_ns;
static struct timespec t0;

static uint64_t real_ns(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)(t.tv_sec - t0.tv_sec) * 1000000000ull + (uint64_t)(t.tv_nsec - t0.tv_nsec);
}

uint64_t host_now_ns(void) { return deterministic ? virtual_ns : real_ns(); }

/* the CPU's count runs at 46.875 MHz: 3 ticks every 64 ns */
uint64_t host_ticks(void) { return host_now_ns() * 3 / 64; }

/* ---- events raised for the loop ------------------------------------------------ */

static int pending[32];
static int npending;

void host_raise(int event) {
    if (npending < (int)(sizeof pending / sizeof pending[0]))
        pending[npending++] = event;
}

/* ---- the reset button ---------------------------------------------------------------- */

/* The N64's reset button (docs/PORT.md, "The reset button"): the PIF raises
   PRE-NMI at once (OS_EVENT_PRENMI: the game wipes the screen, then
   spins), and the NMI half a second later, which restarts the CPU: the
   boot as after a power-on, but with RDRAM as it was (port/src/reset.c).
   Here the NMI comes from the loop, no thread running: each part of the
   console is reset, then port_boot runs again.  F9, PORT_RESET=N[,N...]
   (at retrace N), --replay's resets and the page's button press it. */
#define NMI_DELAY_NS 500000000ull
static int nmi_pending;
static uint64_t nmi_at;
static int nmi_end;             /* a build without the soft reset: the run ends at the NMI */

#ifdef __EMSCRIPTEN__
EMSCRIPTEN_KEEPALIVE
#endif
void host_reset_button(void) {
    if (nmi_pending)
        return;
    if (host_netplay_active) {
        /* (one console's reset would be that peer's alone: a desync) */
        static int told;
        if (!told++)
            host_log("fuse64: no reset button in a netplay match\n");
        return;
    }
    nmi_pending = 1;
    nmi_at = host_now_ns() + NMI_DELAY_NS;
    if (host_verbose)
        host_log("%u: the reset button\n", host_vi_count);
    port_digest_mark("prenmi");
    host_raise(14);             /* OS_EVENT_PRENMI */
}

#if defined(__EMSCRIPTEN__) && defined(PORT_WASM_WEB)
/* the retraces so far, for the page's checks (Module._host_retraces():
   the speed, docs/PORT.md "The page") */
EMSCRIPTEN_KEEPALIVE unsigned host_retraces(void) { return host_vi_count; }
#endif

/* the game's spin after the reset's wipe (6BBE0.c): until the NMI */
void port_nmi_wait(void) { port_spin_wait(); }

static void soft_reset(void) {
    nmi_pending = 0;
    if (!port_reset_supported() || !port_coro_resettable()) {
        host_log("fuse64: no soft reset in this build (docs/PORT.md, \"The reset button\"): the run ends\n");
        nmi_end = 1;
        return;
    }
    if (host_verbose)
        host_log("%u: the NMI\n", host_vi_count);
    host_gfx_sync();            /* (RDRAM keeps what the RDP drew) */
    npending = 0;
    host_threads_reset();
    port_coro_reset();
    port_alloc_reset();
    port_reset_game();
    host_gfx_reset(0x100400);   /* (what IPL3 writes: port/src/reset.c) */
    host_vi_reset();
    host_ai_reset();
    host_asp_reset();
    host_input_reset();
    port_digest_mark("reset");
    port_boot();
}

/* PORT_RESET=N[,N...]: the button at those retraces */
static const char *reset_at;

static void reset_script(void) {
    for (const char *p = reset_at; p && *p;) {
        char *e;
        unsigned long n = strtoul(p, &e, 0);
        if (e == p)
            break;
        if (n == host_vi_count)
            host_reset_button();
        p = *e == ',' ? e + 1 : e;
    }
}

static void deliver_pending(void) {
    while (npending > 0) {
        int e = pending[0];
        memmove(pending, pending + 1, (size_t)(npending - 1) * sizeof pending[0]);
        npending--;
        port_irq_event(e);
    }
}

/* ---- the program ----------------------------------------------------------------- */

/* the release (CMake's PORT_RELEASE: CI's v* tag), or a build of no release */
#ifndef FUSE64_VERSION
#define FUSE64_VERSION "(no release)"
#endif

static void usage(const char *argv0) {
    fprintf(stderr,
            "Fuse64 " FUSE64_VERSION ", a port of Bomberman 64\n"
            "usage: %s [options] [ROM | PACK]   (default ROM: %s; with a window and none there, it asks)\n"
            "  PACK, --pack PACK   a resource pack (a .zip from port/make_pack.py, or its unpacked\n"
            "                      directory) instead of the ROM: docs/PORT.md, \"Resource packs\"\n"
            "  --no-hd-textures    the enhancement off: a pack's higher-resolution textures (NAME.hd.png)\n"
            "                      not drawn (gl-fast scaled draws them; --hd-textures)\n"
            "  --headless          no window and no sound (implies --deterministic)\n"
            "  --deterministic     a virtual clock: the same run every time\n"
            "  --frames N          stop after N retraces\n"
            "  --screenshot PREFIX write PREFIX_<retrace>.bmp at the end (and with --every N, every N)\n"
            "  --every N           ...\n"
            "  --input FILE        a scripted controller (port/tools/inputs)\n"
            "  --replay FILE       controller 1 from a PORT_DIGEST file, by the game's frame\n"
            "  --save-dir DIR      where the EEPROM and controller pak files go (default ., or the\n"
            "                      player's data directory with the ROM it asked for)\n"
            "  --wav FILE          the sound to a WAV file\n"
            "  --hash              print each retrace's picture hash\n"
            "  --state-hash FILE   each frame's state hash (pointer-free, the same on every host) to FILE\n"
            "  --pads FILE         the four controllers from FILE (`retrace W1 W2 W3 W4` lines, m64p words,\n"
            "                      held from that retrace on; docs/NETPLAY.md), implies --deterministic\n"
            "  --players N         controllers 1 to N plugged in (with --pads or --loopback; default 1)\n"
            "  --loopback SPEC     the netplay harness: N instances in this process over a simulated link\n"
            "                      (docs/NETPLAY.md, \"The loopback harness\"); exits 1 on a desync\n"
            "  --rollback-test SPEC  restore K frames back and play them again, every E frames: the hashes\n"
            "                      and the whole state must come out the same; exits 1 if not\n"
            "  --netplay SPEC      an online match (rollback or lockstep over WebRTC; docs/PORT.md, \"Netplay\"):\n"
            "                      room=NAME,server=ws://HOST:PORT,players=N,player=K|auto,delay=D,rollback=W,...\n"
            "                      (no room= in a window: the lobby screen's form asks for the room and server)\n"
            "  --online            an online match, the room, the server and a name from the window's form\n"
            "  --ctx-check         check the threads' context switch and a restore of its stacks (no ROM)\n"
            "  --vi-raw            show the color image as it is, without the VI's filters\n"
            "  --scale N           gl-fast's internal resolution, N times the N64's (1 to 8; with a window and\n"
            "                      no --renderer, 3; else 1: within the thresholds of soft's; more: the picture\n"
            "                      drawn larger, without the VI's filters)\n"
            "  --no-scale          the enhancement off: the N64's resolution (--scale 1)\n"
            "  --widescreen        the 3D world wider than 4:3, the 2D in the middle (gl-fast scaled; with a\n"
            "                      window and no --renderer, on: the window's shape, 16:9 at first)\n"
            "  --no-widescreen     the enhancement off: 4:3\n"
            "  --no-hud-sides      with widescreen, the HUD where the game puts it in the middle (by default it\n"
            "                      moves out to the picture's sides; --hud-sides)\n"
            "  --aspect W:H|window widescreen's shape (16:9, 21:9, up to 32:9; window: the window's, as it is\n"
            "                      resized); implies --widescreen (4:3: off)\n"
            "  --interpolation     in-between images for a display faster than the game's 60 frames a second\n"
            "                      (50 in eu): the game's frames as ever, the renderer's images between them\n"
            "                      blended (gl and gl-fast, not gl-fast's 1x multisampled; with a window and no\n"
            "                      --renderer, on)\n"
            "  --no-interpolation  the enhancement off\n"
            "  --display-hz N|auto the rate --interpolation presents at (with a window, auto: the display's;\n"
            "                      headless 120)\n"
            "  --no-enhancements   every enhancement off (--no-scale --no-widescreen --no-interpolation\n"
            "                      --no-hd-textures): with a\n"
            "                      window, the exact gl\n"
            "  --renderer NAME     the renderer: soft (the game's microcode on the RSP, the RDP in software:\n"
            "                      exact), hle-sw (the microcode's commands in C, the same RDP),\n"
            "                      gl (hle-sw's commands drawn by OpenGL, exact: docs/PORT.md, \"The OpenGL renderer\"),\n"
            "                      gl-fast (the same with the GPU's rasterizer: the base of the enhancements).\n"
            "                      Without it: with a window, gl-fast with an enhancement on (the default) and\n"
            "                      gl with none; headless, --deterministic and --replay runs soft\n"
            "  --audio NAME        the audio microcode: hle (in C, the default) or lle (the game's own on the\n"
            "                      RSP interpreter: docs/PORT.md, \"Audio\"; also PORT_AUDIO_LLE=1)\n"
            "  -v                  more log\n",
            argv0, ROM_DEFAULT);
    exit(2);
}

#if defined(__EMSCRIPTEN__) && defined(PORT_WASM_WEB)
/* the next animation frame, or a timer if none comes (a hidden page has
   none): the browser draws the canvas and takes input in between (Blast
   Corps' main.c, wait_display) */
EM_ASYNC_JS(void, wait_display, (void), {
    return new Promise(function (resolve) {
        var done = false;
        function fin() { if (!done) { done = true; resolve(); } }
        requestAnimationFrame(fin);
        setTimeout(fin, 50);
    });
});
static double last_yield;

/* the page's turn for a match (netmatch.c's waits, port/host): a timer for
   ms, or with none to wait, or on a hidden page (whose timers the browser
   slows to one a second, which would hold up every other player), the
   next task (a MessageChannel's message: no clamp, not slowed) */
EM_ASYNC_JS(void, page_wait, (double ms), {
    return new Promise(function (resolve) {
        if (ms >= 1 && !document.hidden) {
            setTimeout(resolve, ms);
            return;
        }
        var c = new MessageChannel();
        c.port1.onmessage = function () { resolve(); };
        c.port2.postMessage(0);
    });
});

void host_page_wait(double ms) {
    page_wait(ms);
    last_yield = emscripten_get_now();
}
#endif

/* PORT_DUMP_RDRAM=N[,N...]:FILE writes the RDRAM buffer (the work area,
   the regions) at retrace N (several: FILE.N each), to compare two hosts'
   or renderers' runs (a debugging aid; a GPU renderer's images synced
   first, as for anything that reads RDRAM) */
static void dump_rdram(void) {
    static int init, many;
    static const char *list, *path;
    if (!init) {
        const char *e = getenv("PORT_DUMP_RDRAM");
        init = 1;
        if (e && strchr(e, ':')) {
            list = e;
            path = strchr(e, ':') + 1;
            many = strchr(e, ',') && strchr(e, ',') < path;
        }
    }
    for (const char *p = list; p;) {
        char *end;
        unsigned long n = strtoul(p, &end, 10);
        if (end == p)
            break;
        if (n == host_vi_count) {
            char name[1100];
            snprintf(name, sizeof name, many ? "%s.%u" : "%s", path, host_vi_count);
            host_gfx_sync();
            FILE *f = fopen(name, "wb");
            uint8_t *img = malloc(PORT_RDRAM_SIZE);
            if (f && img) {
                port_image_copy(img);       /* (the N64 layout's RDRAM: the image) */
                fwrite(img, 1, PORT_RDRAM_SIZE, f);
            }
            if (f)
                fclose(f);
            free(img);
            /* (and its hidden bits, a byte a halfword: FILE.hb) */
            strncat(name, ".hb", sizeof name - strlen(name) - 1);
            f = fopen(name, "wb");
            if (f) {
                fwrite(host_gfx_hidden(), 1, PORT_RDRAM_SIZE / 2, f);
                fclose(f);
            }
        }
        if (*end != ',')
            break;
        p = end + 1;
    }
}

/* ---- the loop --------------------------------------------------------------------- */

/* The retraces' clock: the next one due and the last one raised (the
   console's state: host_main_state), and interpolation's display clock
   (the host's: what is presented, not what the game does). */
static uint64_t vi_period, next_vi, last_vi;
static uint64_t disp_period, next_disp;
static int print_hash;

/* the state hash at each frame's boundary (--state-hash FILE: `retrace hash`
   lines, port/host/state.c's pointer-free hash; docs/NETPLAY.md) */
static FILE *state_hash_out;

/* The loop until the next retrace is due: every thread waits for it,
   nothing is pending, and the frame the game began at the last retrace is
   done (a frame's boundary: where the state is saved and restored, and the
   controllers set for the next frame: docs/NETPLAY.md).  0 when the run
   ends there (an NMI in a build without the soft reset). */
static int run_to_retrace(void) {
    for (;;) {
        deliver_pending();
        uint64_t now = host_now_ns();
        if (nmi_pending && now >= nmi_at) {
            soft_reset();
            if (nmi_end)
                return 0;
            continue;
        }
        if (now >= next_vi) {
            if (state_hash_out)
                fprintf(state_hash_out, "%u %016llx\n", host_vi_count, (unsigned long long)host_state_hash());
            return 1;
        }
        uint64_t deadline = port_irq_timers(host_ticks());
        uint64_t wake = next_vi;
        /* (rounded up: at deadline * 64 / 3 the counter may not be there yet) */
        if (deadline != ~0ull && (deadline * 64 + 2) / 3 < wake)
            wake = (deadline * 64 + 2) / 3;
        if (nmi_pending && nmi_at < wake)
            wake = nmi_at;
        if (npending)
            continue;
        if (host_run_one())
            continue;
        if (disp_period) {
            /* (every thread waits: the game's frame is drawn) */
            now = host_now_ns();
            if (now >= next_disp) {
                while (next_disp <= now)
                    next_disp += disp_period;
                double phase = (double)(now - last_vi) / (double)vi_period;
                host_video_between(phase < 1 ? phase : 1);
                continue;
            }
            if (next_disp < wake)
                wake = next_disp;
        }
        if (deterministic) {
            if (wake > virtual_ns)
                virtual_ns = wake;
            continue;
        }
        now = host_now_ns();
        if (wake > now + 50000) {
#ifdef __EMSCRIPTEN__
            emscripten_sleep((unsigned)((wake - now) / 1000000));
#ifdef PORT_WASM_WEB
            last_yield = emscripten_get_now();
#endif
#else
            struct timespec ts = { (time_t)((wake - now) / 1000000000ull), (long)((wake - now) % 1000000000ull) };
            nanosleep(&ts, NULL);
#endif
        }
    }
}

/* The retrace at a boundary: the host's work at it (the picture shown,
   the controllers' next state) and the VI's interrupt, which starts the
   game's next frame.  0 when the run ends at it (--frames, the window
   closed). */
static int do_retrace(void) {
    uint64_t now = host_now_ns();
    last_vi = next_vi;
    next_vi += vi_period;
    if (!deterministic && now > next_vi + 4 * vi_period)
        next_vi = now + vi_period;      /* fell behind: don't catch up */
    host_vi_count++;
    host_gfx_retrace();
    dump_rdram();
    host_input_frame();
    host_video_frame();
    reset_script();
    if (print_hash)
        printf("%u %08x\n", host_vi_count, host_frame_hash());
    if (host_quit_requested() || (host_max_frames && (int)host_vi_count >= host_max_frames))
        return 0;
    port_irq_vi();
#if defined(__EMSCRIPTEN__) && defined(PORT_WASM_WEB)
    /* the page: the browser's turn (input, sound, the picture shown)
       after a retrace when it hasn't had one for 12 ms, even when
       the game is behind and never sleeps, or the tab hangs */
    if (emscripten_get_now() - last_yield >= 12.0) {
        if (host_netplay_active)
            host_page_wait(0);  /* (a match: netmatch.c's pace, not the display's) */
        else
            wait_display();
        last_yield = emscripten_get_now();
    }
#endif
    return 1;
}

/* One frame, for the netplay harness (port/host/netplay.c): from a
   boundary (the controllers set) to the next.  0 when the run ends. */
int host_frame(void) { return do_retrace() && run_to_retrace(); }

/* the loop's part of the console's state (port/host/state.c): the clock,
   the events raised and not yet delivered, the reset button's NMI to come */
void host_main_state(HostStateAdd add) {
    add(&virtual_ns, sizeof virtual_ns, "main.virtual_ns");
    add(pending, sizeof pending, "main.pending");
    add(&npending, sizeof npending, "main.npending");
    add(&nmi_pending, sizeof nmi_pending, "main.nmi_pending");
    add(&nmi_at, sizeof nmi_at, "main.nmi_at");
    add(&host_vi_count, sizeof host_vi_count, "main.host_vi_count");
    add(&next_vi, sizeof next_vi, "main.next_vi");
    add(&last_vi, sizeof last_vi, "main.last_vi");
}

#ifdef PORT_AUDIO_RECORD
#include <sys/personality.h>
#endif

int main(int argc, char **argv) {
    const char *rom_path = NULL;
    int save_dir_given = 0;
    int renderer_given = 0, scale_given = 0, no_scale = 0;
    int wide = -1;                      /* --widescreen 1, --no-widescreen 0, else -1 */
    int interp = -1;                    /* --interpolation 1, --no-interpolation 0, else -1 */
    int display_hz = -1;                /* --display-hz (-1: auto) */
    double aspect = -1;                 /* --aspect's (-1: the window's) */
    const char *netplay_mode = NULL, *netplay_spec = "";  /* --loopback, --rollback-test */
    const char *state_hash_path = NULL;
    int netplay_status = 0;
#ifdef PORT_AUDIO_RECORD
    /* (the libaudio oracle's recorder: the same addresses every run, the
       heap's too, for the replay to map) */
    if (!(personality(0xFFFFFFFF) & ADDR_NO_RANDOMIZE)) {
        personality(ADDR_NO_RANDOMIZE);
        execv("/proc/self/exe", argv);
    }
#endif
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "--headless"))
            host_headless = 1;
        else if (!strcmp(a, "--deterministic"))
            deterministic = 1;
        else if (!strcmp(a, "--realtime"))
            deterministic = 0;
        else if (!strcmp(a, "--frames") && i + 1 < argc)
            host_max_frames = atoi(argv[++i]);
        else if (!strcmp(a, "--screenshot") && i + 1 < argc)
            host_screenshot_prefix = argv[++i];
        else if (!strcmp(a, "--every") && i + 1 < argc)
            host_screenshot_every = atoi(argv[++i]);
        else if (!strcmp(a, "--input") && i + 1 < argc)
            host_input_script = argv[++i];
        else if (!strcmp(a, "--replay") && i + 1 < argc) {
            host_replay_path = argv[++i];
            deterministic = 1;
        }
        else if (!strcmp(a, "--save-dir") && i + 1 < argc) {
            host_save_dir = argv[++i];
            save_dir_given = host_save_dir_given = 1;
        }
        else if (!strcmp(a, "--wav") && i + 1 < argc)
            host_wav_path = argv[++i];
        else if (!strcmp(a, "--hash"))
            print_hash = 1;
        else if (!strcmp(a, "--state-hash") && i + 1 < argc)
            state_hash_path = argv[++i];
        else if (!strcmp(a, "--pads") && i + 1 < argc) {
            host_pads_path = argv[++i];
            deterministic = 1;
        }
        else if (!strcmp(a, "--players") && i + 1 < argc)
            host_players = atoi(argv[++i]);
        else if (!strcmp(a, "--online")) {
            /* (an online match, the room and the server from the lobby screen's form) */
            netplay_mode = "netplay";
            netplay_spec = "";
            deterministic = 1;
        }
        else if ((!strcmp(a, "--loopback") || !strcmp(a, "--rollback-test") || !strcmp(a, "--netplay")) &&
                 i + 1 < argc) {
            netplay_mode = a + 2;
            netplay_spec = argv[++i];
            deterministic = 1;
        }
        else if (!strcmp(a, "--vi-raw"))
            host_vi_raw = 1;
        else if (!strcmp(a, "--no-scale"))
            no_scale = 1;
        else if (!strcmp(a, "--no-enhancements"))
            no_scale = 1, wide = 0, interp = 0, pack_hd_enabled = 0;
        else if (!strcmp(a, "--pack") && i + 1 < argc)
            rom_path = argv[++i];
        else if (!strcmp(a, "--hd-textures"))
            pack_hd_enabled = 1;
        else if (!strcmp(a, "--no-hd-textures"))
            pack_hd_enabled = 0;
        else if (!strcmp(a, "--interpolation"))
            interp = 1;
        else if (!strcmp(a, "--no-interpolation"))
            interp = 0;
        else if (!strcmp(a, "--display-hz") && i + 1 < argc) {
            const char *v = argv[++i];
            display_hz = !strcmp(v, "auto") ? -1 : atoi(v);
            if (display_hz == 0 || display_hz > 1000) {
                fprintf(stderr, "fuse64: --display-hz %s: from 1 to 1000, or auto\n", v);
                exit(2);
            }
        }
        else if (!strcmp(a, "--widescreen"))
            wide = 1;
        else if (!strcmp(a, "--no-widescreen"))
            wide = 0;
        else if (!strcmp(a, "--hud-sides"))
            host_gfx_hud_sides = 1;
        else if (!strcmp(a, "--no-hud-sides"))
            host_gfx_hud_sides = 0;
        else if (!strcmp(a, "--aspect") && i + 1 < argc) {
            const char *v = argv[++i];
            int aw, ah;
            if (!strcmp(v, "window"))
                aspect = -1;
            else if (sscanf(v, "%d:%d", &aw, &ah) == 2 && aw > 0 && ah > 0 && aw * 3 >= ah * 4 && aw * 9 <= ah * 32)
                aspect = (double)aw / ah;
            else {
                fprintf(stderr, "fuse64: --aspect %s: W:H from 4:3 to 32:9, or window\n", v);
                exit(2);
            }
            wide = aspect > 0 && aspect * 3 < 4.0001 ? 0 : 1;
        }
        else if (!strcmp(a, "--scale") && i + 1 < argc) {
            scale_given = 1;
            host_gfx_scale = atoi(argv[++i]);
            if (host_gfx_scale < 1 || host_gfx_scale > 8) {
                fprintf(stderr, "fuse64: --scale %s: from 1 to 8\n", argv[i]);
                exit(2);
            }
        }
        else if (!strcmp(a, "--renderer") && i + 1 < argc) {
            renderer_given = 1;
            if (!host_gfx_renderer(argv[++i])) {
                fprintf(stderr, "fuse64: --renderer %s: no such renderer (there are soft, hle-sw and, in a build with OpenGL, gl and gl-fast)\n", argv[i]);
                exit(2);
            }
        }
        else if (!strcmp(a, "--audio") && i + 1 < argc) {
            const char *n = argv[++i];
            if (!strcmp(n, "hle") || !strcmp(n, "lle"))
                host_audio_lle = n[0] == 'l';
            else {
                fprintf(stderr, "fuse64: --audio %s: no such audio path (there are hle and lle)\n", n);
                exit(2);
            }
        }
        else if (!strcmp(a, "-v"))
            host_verbose++;
        else if (!strcmp(a, "--ctx-check"))
            return port_ctx_check();
        else if (a[0] == '-')
            usage(argv[0]);
        else
            rom_path = a;
    }
    if (deterministic < 0)
        deterministic = host_headless;
    /* (a match: the virtual clock, paced by netmatch.c in real time; in a
       window the window's renderer and enhancements, but no interpolation,
       whose display clock is the loop's) */
    int net_window = netplay_mode && !strcmp(netplay_mode, "netplay") && !host_headless;
    if (net_window)
        interp = 0;
    /* the renderer, when none was asked for (docs/PORT.md, "Which
       renderer"): with a window, the approximate OpenGL path with any
       enhancement on (the default: now the scale, 3, the window's 960x720),
       the exact one with all of them off; headless, deterministic and
       replayed runs stay soft, 1x (the window's falls back to soft where
       there is no OpenGL: host_gfx_init) */
    if (no_scale)
        host_gfx_scale = 1;
    if (!renderer_given && (!deterministic || net_window)) {
        if (!scale_given && !no_scale)
            host_gfx_scale = 3;
        /* (widescreen: on by default here, scaled; it rides on the scale, so
           --no-scale leaves the exact gl at 4:3) */
        if (wide < 0)
            wide = 1;
        /* (interpolation too: gl-fast's scaled, or with --no-scale the
           exact gl's) */
        if (interp < 0)
            interp = 1;
        host_gfx_policy(host_gfx_scale > 1);
    }
#ifdef __EMSCRIPTEN__
    host_gfx_webgl();
#endif
    /* (headless, deterministic and replayed runs, and an explicit
       --renderer, only when asked: --renderer gl-fast --scale 3
       --interpolation; host_gfx_init turns it off where the renderer can't) */
    gfx_interp = interp > 0;
    /* (else only when asked: headless, deterministic and replayed runs, and
       an explicit --renderer, stay 4:3 unless --widescreen or --aspect) */
    host_gfx_aspect = wide > 0 && host_gfx_scale > 1 && host_gfx_fast() ? aspect : 0;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    fatal_box = !host_headless;
    if (!rom_path && !host_headless)
        rom_path = host_find_rom(ROM_DEFAULT, save_dir_given ? NULL : &host_save_dir);
    load_rom(rom_path ? rom_path : ROM_DEFAULT);
    fatal_box = 0;
    fiber_init();
    host_video_init();
    host_audio_init();
    host_input_init();
    host_gfx_init();
    if (netplay_mode)
        host_netplay_init(netplay_mode, netplay_spec);
    port_boot();

    vi_period = 1000000000ull / PORT_RETRACE_HZ;
    next_vi = host_now_ns() + vi_period;
    last_vi = next_vi - vi_period;
    /* interpolation's display clock (docs/PORT.md, "Interpolation"): a
       present every 1/display_hz s (the virtual clock's with
       --deterministic, so the run stays the same), each the in-between
       image at its phase between the retraces, which then present nothing
       themselves.  Only for a display faster than the retraces: the game
       draws a frame every retrace. */
    if (gfx_interp) {
        if (display_hz < 0)
            display_hz = host_headless ? 120 : host_video_display_hz();
        if (display_hz > PORT_RETRACE_HZ) {
            disp_period = 1000000000ull / (uint64_t)display_hz;
            next_disp = host_now_ns() + disp_period;
            host_video_interp();
        }
        if (disp_period)
            host_log("interpolation: in-between images at %d Hz\n", display_hz);
        else {
            host_log("interpolation: off, the display isn't faster than the game (--display-hz N for one that is)\n");
            gfx_interp = 0;
        }
    }

    reset_at = getenv("PORT_RESET");
    if (state_hash_path && !(state_hash_out = fopen(state_hash_path, "w")))
        host_fatal("--state-hash %s: can't write it", state_hash_path);
    if (run_to_retrace()) {
        if (netplay_mode)
            netplay_status = host_netplay_run(netplay_mode, netplay_spec);
        else
            while (do_retrace() && run_to_retrace())
                ;
    }
    if (host_screenshot_prefix && !host_screenshot_every) {
        char path[1024];
        snprintf(path, sizeof path, "%s_%05u.bmp", host_screenshot_prefix, host_vi_count);
        host_frame_shot(path);
    }
    if (host_verbose) {
        host_log("%u retraces, %llu triangles\n", host_vi_count, (unsigned long long)host_gfx_tris());
        host_threads_dump();
    }
    host_gfx_interp_report();
    host_audio_shutdown();
    host_video_shutdown();
    host_digest_close();
    /* (and any other file still open, PORT_DUMP_DL's: under node nothing
       flushes them at the exit) */
    fflush(NULL);
#if defined(__EMSCRIPTEN__) && !defined(PORT_WASM_WEB)
    /* (under node main's return value is lost: the first fiber switch
       unwound main, so emscripten's callMain took main as returned then,
       and ends the run with 0 after this; a failed check's status has to
       end the process itself: the output is written, synchronously) */
    if (netplay_status)
        EM_ASM({ process.exit($0); }, netplay_status);
#endif
#ifdef _WIN32
    if (netplay_mode && !strcmp(netplay_mode, "netplay"))
        host_netmatch_exit(netplay_status);
#endif
    return netplay_status;
}
