/* Host-side internals (port/host). */
#ifndef HOST_H
#define HOST_H

#include <stddef.h>
#include <stdio.h>

#include "port.h"

/* main.c's options */
extern int host_headless;               /* no window, no sound device */
extern int host_max_frames;             /* stop after so many retraces (0: never) */
extern const char *host_screenshot_prefix;  /* --screenshot: PREFIX_<frame>.bmp */
extern int host_screenshot_every;       /* ... every so many retraces (0: at the end only) */
extern const char *host_save_dir;       /* where the EEPROM and pak files go */
extern int host_save_dir_given;         /* --save-dir: the netplay form's settings go there too */

/* the ROM: ROM to .z64's byte order, 1 if it is this build's (main.c; ERR,
   if not NULL, says why not); the ROM to load when none is given
   (romfind.c: the player's, asked for once and kept, SAVE_DIR then its
   directory); a message box */
int host_rom_ours(uint8_t *rom, uint32_t size, char *err, size_t errn);
const char *host_find_rom(const char *def, const char **save_dir);
void host_error_box(const char *msg);
extern const char *host_input_script;   /* --input: a scripted controller */
extern const char *host_replay_path;    /* --replay: a digest's pads, by the game's frame */
extern unsigned host_vi_count;          /* retraces so far */

/* video.c */
void host_video_init(void);
void host_video_frame(void);            /* at each retrace: present (and screenshot) */
/* (interpolation) the presents the display clock's from now (each a
   host_video_between; a retrace's host_video_frame then presents
   nothing); a present `phase` of the way from the last retrace to the
   next: the in-between image if one is made, else the frame; the
   display's refresh rate (0: unknown, or no window) */
void host_video_interp(void);
void host_video_between(double phase);
int host_video_display_hz(void);
void host_video_shutdown(void);
int host_quit_requested(void);
uint32_t host_frame_hash(void);         /* FNV-1a of the shown picture */
void host_frame_shot(const char *path); /* the shown picture to a BMP */
/* the window's OpenGL context is current, the OpenGL renderer's (gfx_gl.c
   then has no EGL context of its own) */
int host_video_gl(void);
/* the port's own pictures and keys (netscreen.c: the lobby screen, the
   match's overlay): whether there is a window; each window event (an
   SDL_Event) to fn first, which takes it (1) or leaves it; a picture as
   the window's instead of the game's (w by h, XRGB, at its shape; shot:
   the window as presented to that BMP too); a picture over the game's at
   its top left while host_video_overlay_on (F3 in a match; NULL: none);
   text to the clipboard */
int host_video_window(void);
void host_video_hook(int (*fn)(const void *ev));
void host_video_picture(const uint32_t *px, int w, int h, const char *shot);
extern int host_video_overlay_on;
void host_video_overlay(const uint32_t *px, int w, int h);
void host_video_clipboard(const char *text);

/* vi.c: the VI's picture */
extern int host_vi_raw;
extern int host_gfx_scale;               /* --scale N: gl-fast's images N times the N64's (1: its own) */                 /* --vi-raw: the color image as it is, no VI */
/* the picture the VI shows at this retrace, XRGB (*w by *h); with
   --vi-raw the color image (320x240), or NULL while there is none */
const uint32_t *host_vi_picture(int *w, int *h);
/* with --vi-raw: the framebuffer shown (big-endian RGBA5551) */
const uint8_t *host_vi_raw_fb(void);
void host_vi_frame(void);               /* at each retrace (PORT_VI_REF) */
/* the picture to the window (its OpenGL context the renderer's: video.c),
   its drawable dw by dh */
void host_vi_show(int dw, int dh);
/* (interpolation, the exact gl) the twin's picture, with these registers
   and the gamma dither's noise of retrace seed (gfx_gl_vi_twin); 0 if
   the GPU can't make it */
int host_vi_twin(uint32_t seed);

/* audio.c */
void host_audio_init(void);
void host_audio_shutdown(void);
void host_digest_close(void);
extern const char *host_wav_path;
/* rollback's frames played again (rollback.c): the buffers they queue
   reach the AI's queue (the game reads it) but not the outputs, which had
   the sound of those frames when they were first played */
extern int host_audio_mute;

/* input.c */
void host_input_init(void);
void host_input_frame(void);            /* once a retrace: the script's next line, SDL's events */
/* The four controllers as one (docs/NETPLAY.md, "Input"): a pad (the N64's
   buttons and stick); all four set for the next frame by a program (the
   netplay session), and from then on every read gets them; --pads FILE
   sets them from a file instead; how many are plugged in (--players) */
typedef struct {
    uint16_t buttons;
    int8_t x, y;
} HostPad;
void host_pads_set(const HostPad pads[4]);
extern const char *host_pads_path;
extern int host_players;
/* a pad as the input scripts' word (mupen64plus's BUTTONS layout) and back;
   the --input script's word at a retrace */
uint32_t host_pad_word(const HostPad *p);
void host_pad_from_word(HostPad *p, uint32_t w);
uint32_t host_script_at(unsigned frame);

/* The console's state (port/host/state.c; docs/NETPLAY.md, "Snapshots"):
   each module's part, given region by region to `add` (a place, its size,
   a name for the reports) */
void host_main_state(HostStateAdd add);     /* main.c: the clock, the events */
void host_threads_state(HostStateAdd add);  /* threads.c, fiber_ucontext.c/fiber_ctx.c/fiber_asyncify.c: the threads and their stacks */
void host_coro_state(HostStateAdd add);     /* coro.c: 530C0's tasks and their stacks */
void host_audio_state(HostStateAdd add);    /* audio.c: the AI's queue */
void host_vi_state(HostStateAdd add);       /* vi.c: the VI's registers */
void host_asp_state(HostStateAdd add);      /* aspmain.c, asp_lle.c: the audio microcode's DMEM */
void host_saves_state(HostStateAdd add);    /* saves.c: the EEPROM */
/* (port/src's part: port.h's port_n64_state) */
/* a stack in use (its lowest byte and size; gap: the bytes from top - gap
   up that nothing uses, fiber_enter's alloca) and where a context
   suspended on some stack had its stack pointer: what of a stack the
   snapshot takes is from the lowest such place up (state.c) */
void host_state_stack(const void *lo, size_t n, size_t gap);
/* a suspended ucontext_t's stack pointer, the lowest byte in use (here: a
   local of the switch, the fallback less a margin; fiber_ucontext.c) */
const void *host_uc_sp(const void *uc, const void *here);
void host_state_sp(const void *sp);
/* a snapshot: the bytes of every region at a frame's boundary, restored
   at one (main.c's loop between frames, no thread running) */
typedef struct HostSnapshot HostSnapshot;
HostSnapshot *host_snapshot_new(void);
void host_snapshot_free(HostSnapshot *s);
void host_snapshot_save(HostSnapshot *s);
void host_snapshot_restore(const HostSnapshot *s);
size_t host_snapshot_size(const HostSnapshot *s);
/* the dead bytes just below every stack pointer cleared (state.c): with
   host_scrub_stacks, after every restore too, and by rollback.c after
   every frame (rollback and the loopback harness: snapshots are there) */
void host_state_scrub(void);
extern int host_scrub_stacks;
/* whether this build and run can take snapshots (ucontext's or
   fiber_ctx.c's threads and tasks with the reset's sections, or
   WebAssembly's Asyncify fibers; elsewhere host_snapshot_new stops) */
int host_snapshot_supported(void);
/* two snapshots' first difference: 0 if the same, else 1 and what differs
   written to `why` */
int host_snapshot_cmp(const HostSnapshot *a, const HostSnapshot *b, char *why, size_t n);
/* the pointer-free hash of the game's state (digest.c: the gameplay
   digest's fields and pools, the same on every host) */
uint64_t host_state_hash(void);
/* main.c: one frame, from a boundary to the next (0: the run ends); the
   netplay harness (netplay.c: --loopback, --rollback-test), its exit code */
int host_frame(void);
void host_netplay_init(const char *mode, const char *spec);
int host_netplay_run(const char *mode, const char *spec);
#ifdef _WIN32
/* netmatch.c: the end of a --netplay run on Windows, with its status */
void host_netmatch_exit(int status) __attribute__((noreturn));
#endif
/* a netplay match is on (--netplay): nothing local may reach the game
   (the reset button is off) */
extern int host_netplay_active;
/* video.c: the window's events and the live pads, without a picture */
void host_video_events(void);
/* saves.c: the EEPROM's bytes (512); blank: an empty one, never read from
   or written to a file (a netplay match's default) */
const uint8_t *host_eeprom_bytes(void);
extern int host_eeprom_blank;
/* gfx.c: the graphics tasks not drawn (PORT_NO_DRAW=1, or the harness) */
extern int host_gfx_no_draw;

/* gfx.c: the graphics tasks (gfx.h has the renderer's parts) */
int host_gfx_renderer(const char *name);    /* --renderer: 0 if there is none of that name */
int host_gfx_gl(void);                      /* whether the renderer has a GL context (gfx_gl.c) */
/* the renderer chosen for a window run (no --renderer): gl-fast with an
   enhancement on, else gl; soft where there is no OpenGL */
void host_gfx_policy(int enhanced);
void host_gfx_webgl(void);                  /* (the page: what WebGL 2 can't draw, soft) */
/* widescreen (docs/PORT.md, "Widescreen"; gl-fast scaled only): the
   picture's aspect asked for, width over height (0: 4:3, off; -1: the
   window's, --aspect window), and the window's drawable as it is now
   (video.c, each retrace: what --aspect window follows) */
extern double host_gfx_aspect;
extern int host_gfx_win_w, host_gfx_win_h;
/* (widescreen) the HUD moved to the picture's sides (--no-hud-sides: 0;
   docs/PORT.md, "Widescreen") */
extern int host_gfx_hud_sides;
int host_gfx_fast(void);                    /* the renderer is gl-fast */
/* interpolation (gfx.c; docs/PORT.md, "Interpolation"): --interpolation
   (main.c; host_gfx_init turns it off where the renderer can't); an
   in-between image at t (0: the frame shown, 1: the next) made into the
   twin, 0 if there is none to make; the counts, at the exit */
extern int gfx_interp;
int host_gfx_between(double t);
void host_gfx_interp_report(void);
void host_gfx_init(void);
void host_gfx_retrace(void);                /* each retrace (main.c) */
/* gfx_soft.c: RDRAM's hidden bits, a byte a halfword (HB_CLEAN: never
   written by the RDP, its hidden bits its low bit twice) */
#define HB_CLEAN 4
const uint8_t *host_gfx_hidden(void);
/* the hidden bits of the halfword at p, wherever the image is (gfx.c) */
uint8_t host_gfx_hb(const uint8_t *p);
uint64_t host_gfx_tris(void);           /* triangles drawn so far */

/* gfxcensus.c: PORT_GFX_CENSUS=FILE, what the graphics tasks use, counted */
extern int host_census_on;
void host_census_init(void);
void host_census(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/* fbwatch.c: PORT_FB_WATCH=FILE, the CPU's reads and writes of the color
   and depth images between graphics tasks */
extern int host_fbw_on;
void host_fbw_init(void);
void host_fbw_image(const uint8_t *p, size_t n, int z);    /* an image the RDP drew to */
void host_fbw_task(int begin);          /* a task's start (1) and end (0) */

/* the reset button (main.c; docs/PORT.md, "The reset button"): PRE-NMI
   now, the NMI half a second later, when every part below is reset and
   the game boots again */
void host_reset_button(void);
void host_threads_reset(void);          /* threads.c: every thread's frames dropped */
int port_coro_resettable(void);         /* coro.c */
void port_coro_reset(void);
void port_alloc_reset(void);            /* port/src/memory.c: port_alloc's arena emptied */
void host_vi_reset(void);               /* vi.c */
void host_ai_reset(void);               /* audio.c */
void host_asp_reset(void);              /* aspmain.c */
/* asp_lle.c: --audio lle, the audio microcode on the RSP interpreter */
extern int host_audio_lle;
void host_asp_lle_reset(void);
void host_asp_lle_task(const void *cmd, uint32_t data_size, const void *boot, uint32_t boot_size, const void *text,
                       const void *data);
void host_gfx_reset(uint32_t clean);    /* gfx.c: the hidden bits below clean too */
void host_input_reset(void);            /* input.c: --replay's next part */
int host_replay_seed(unsigned *seed);   /* input.c: --replay's part's `# seed N` */
void port_digest_mark(const char *what);    /* digest.c: `# what VI` */

/* N64 buttons */
enum {
    B_A = 0x8000, B_B = 0x4000, B_Z = 0x2000, B_START = 0x1000, B_DU = 0x0800, B_DD = 0x0400,
    B_DL = 0x0200, B_DR = 0x0100, B_L = 0x0020, B_R = 0x0010, B_CU = 0x0008, B_CD = 0x0004,
    B_CL = 0x0002, B_CR = 0x0001,
};

#endif
