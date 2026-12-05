/*
 * The RSP's graphics tasks: F3DEX 1.x display lists (Bomberman 64's
 * microcode, "F3DEX.NoN 1.21"), so that the RDP gets the commands it gets
 * on the N64; their RDP commands change the RDP's state (gfx_rdp.c) or
 * draw through the back end (gfx.h; gfx_soft.c, which draws into the
 * game's images in its own memory as the RDP would).  The port's own
 * (docs/PORT.md, "Graphics"), after DozerEncore's port/host/gfx.c.
 *
 * The game's own microcode runs on the port's RSP interpreter
 * (port/host/rsp.c) for the matrices, vertices, lighting, texture
 * generation, fog, clipping, culling and the triangles' setup; the display
 * list's flow stays here.  It reads the game's structures in the host's
 * order (display list words, vertices, matrices, viewports: the C wrote
 * them), which go into the microcode's memory in the N64's order
 * (uc_load).  With --renderer hle-sw the HLE front end (gfx_hle.c) does
 * the microcode's part in C instead, to the same RDP commands; and
 * PORT_HLE_CHECK runs both and compares them.
 *
 * And the debugging outputs: PORT_DUMP_DL (the lists as text),
 * PORT_GFX_REF (a task for a reference renderer), PORT_GFX_CENSUS and
 * PORT_FB_WATCH.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

#include "gfx.h"
#include "host.h"
#include "rsp.h"

/* ---- addresses -------------------------------------------------------------------- */

static uintptr_t seg[16];

/* a display list's address word: segmented (segment 1-15, an offset below
   16 MiB) through the segment table, else as the game made it (port_addr) */
static const void *cur_cmd;     /* the command being run (for addr_check) */

static uint8_t *addr_check(uint8_t *p, uintptr_t w) {
    /* host -v -v: an address that is in none of the game's memory, with
       the command it came in */
    if (host_verbose > 1 && p != NULL && !port_is_game_memory(p))
        host_log("gfx: the address %#lx (%p) of the command at %p is in no memory\n", (unsigned long)w,
                 (void *)p, cur_cmd);
    return p;
}

static uint8_t *addr(uintptr_t w) {
    w = port_unproxy(w);
    uint32_t v = (uint32_t)w;
    if (w == v && (v >> 28) == 0 && ((v >> 24) & 0xF) != 0) {
        uintptr_t b = seg[(v >> 24) & 0xF];
        return addr_check(port_addr(b + (v & 0xFFFFFF)), w);
    }
    return addr_check(port_addr(w), w);
}

/* ---- the display list's words -------------------------------------------------------------- */

static uint32_t rdphalf1;               /* (RDPHALF_1: BRANCH_Z's list) */
static int full_sync;
/* (interpolation, below) 1: recording the frame, 2: an in-between pass;
   an in-between pass is drawing; a VTX's load */
static int i_mode, i_twin;
static void i_vtx_load(const void *src, int n);
static void i_in_keep(uint32_t w0, uintptr_t w1, const uint8_t *in, uint32_t n);
static uint32_t i_in_load(uint32_t w0, uintptr_t w1, uint8_t *in);
static void i_tex_begin(uint32_t w0, uint32_t w1);
static void i_tex_end(void);
static const GfxBackend *be = &gfx_soft;

typedef struct {
    uintptr_t w0, w1;
} Cmd;

/* A display list the game builds has the port's commands, two words as
   wide as a pointer; one of the ROM's (a model's, in the asset cache) has
   the N64's, two 32-bit words in the host's order (port/src/native.c),
   which where pointers are 8 bytes is another stride: each list runs at
   the stride of where it is (port_narrow_dl). */
#define NSTRIDE 8u
static unsigned stride_at(const void *p) {
    return sizeof(Cmd) != NSTRIDE && port_narrow_dl(p) ? NSTRIDE : (unsigned)sizeof(Cmd);
}
static uint32_t cmd_w0(const uint8_t *c, unsigned st) {
    return st == NSTRIDE ? ((const uint32_t *)c)[0] : (uint32_t)((const Cmd *)c)->w0;
}
static uintptr_t cmd_w1(const uint8_t *c, unsigned st) {
    return st == NSTRIDE ? ((const uint32_t *)c)[1] : ((const Cmd *)c)->w1;
}

/* ---- PORT_DUMP_DL: the display lists, as text ------------------------------------------ */

/* PORT_DUMP_DL=FROM:TO[:FILE] writes every command of the graphics tasks
   of retraces FROM to TO (stderr, or FILE), one line each: its depth in
   the call stack, the two words, and what it loads (a vertex's numbers, a
   matrix's, a movemem's bytes, TMEM's checksum after a load).  Addresses
   are written as where they are (an offset in the image, port_rdram in the
   N64 layout, or "host"),
   not as the run's pointers, so two builds' dumps compare with diff (a
   big-endian host against a little-endian one: "Byte order" in
   docs/PORT.md). */
static FILE *dl_out;
static int dl_on;
static unsigned dl_task;

static void dl_init(void) {
    static int done;
    static unsigned from, to;
    if (!done) {
        const char *e = getenv("PORT_DUMP_DL");
        char path[1024] = "";
        done = 1;
        if (e && sscanf(e, "%u:%u:%1023s", &from, &to, path) >= 2) {
            dl_out = path[0] ? fopen(path, "w") : stderr;
            if (!dl_out)
                host_fatal("PORT_DUMP_DL: can't write %s", path);
        } else {
            from = 1, to = 0;
        }
    }
    dl_on = dl_out && host_vi_count >= from && host_vi_count <= to;
    if (dl_on)
        fprintf(dl_out, "== retrace %u task %u\n", host_vi_count, dl_task);
    dl_task++;
}

static void dl_where(const void *p) {
    long off = port_image_off(p);
    if (off >= 0)
        fprintf(dl_out, " @%06X", (unsigned)off);
    else
        fprintf(dl_out, " @%s", p ? "host" : "null");
}

static uint32_t dl_crc(const uint8_t *p, size_t n) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++)
        h = (h ^ p[i]) * 16777619u;
    return h;
}

static void dl_cmd(int depth, uint32_t w0, uintptr_t w1) {
    uint8_t op = w0 >> 24;
    /* (an address word that is a pointer of the run's as "ptr", where it
       is written after) */
    int a = op == 0x01 || op == 0x03 || op == 0x04 || op == 0x06 || op >= 0xFD ||
            (op == 0xBC && (w0 & 0xFF) == 0x06);
    uintptr_t u = port_unproxy(w1);
    if (a && !(u < 0x10000000u || (u >= 0x80000000u && u < 0x80000000u + PORT_RDRAM_SIZE) ||
               (u >= 0xA0000000u && u < 0xA0000000u + PORT_RDRAM_SIZE)))
        fprintf(dl_out, "%*s%08X ptr     ", depth * 2, "", w0);
    else
        fprintf(dl_out, "%*s%08X %08X", depth * 2, "", w0, (unsigned)w1);
    switch (op) {
    case 0xBC:                          /* MOVEWORD: a segment's base */
        if ((w0 & 0xFF) == 0x06)
            dl_where(port_addr(w1));
        break;
    case 0x01: {                      /* MTX: the 16 s15.16 elements */
        const uint32_t *w = (const uint32_t *)addr(w1);
        dl_where(w);
        for (int i = 0; i < 16; i++) {
            uint32_t iw = w[i / 2], fw = w[8 + i / 2];
            fprintf(dl_out, " %08X", (i & 1) ? (iw & 0xFFFF) << 16 | (fw & 0xFFFF) : (iw & 0xFFFF0000u) | fw >> 16);
        }
        break;
    }
    case 0x03: {                        /* MOVEMEM: its bytes */
        const uint8_t *m = addr(w1);
        int n = w0 & 0xFFFF;
        dl_where(m);
        if (n > 32)
            n = 32;
        fprintf(dl_out, " ");
        for (int i = 0; i < n; i++)
            fprintf(dl_out, "%02X", m[i]);
        break;
    }
    case 0x04: {                        /* VTX: x y z flag s t and the colour or normal, each vertex */
        int n = (w0 >> 10) & 0x3F;
        const uint8_t *v = addr(w1);
        dl_where(v);
        for (int i = 0; i < n; i++, v += 16) {
            const int16_t *h = (const int16_t *)v;
            fprintf(dl_out, "\n%*s  v%d: %d %d %d %d  %d %d  %02X%02X%02X%02X", depth * 2, "",
                    ((w0 >> 16) & 0xFF) / 2 + i, h[0], h[1], h[2], h[3], h[4], h[5], v[12], v[13], v[14], v[15]);
        }
        break;
    }
    case 0x06: case 0xFD: case 0xFE: case 0xFF:
        dl_where(addr(w1));
        break;
    }
    fprintf(dl_out, "\n");
}

/* ---- PORT_GFX_REF: a task for a reference renderer -------------------------------------- */

/* PORT_GFX_REF=FROM:TO:DIR writes each graphics task of retraces FROM to
   TO as the N64 would have it in RDRAM, for port/tools/gfx_ref.py, which
   runs it through the game's own microcode on an RSP interpreter and an
   accurate RDP (docs/PORT.md, "Graphics") and compares the color images
   with the port's: DIR/rRRRRR_tT.in is a 16 MiB image, the low 8 MiB
   port_rdram as the task finds it, the high 8 MiB the display lists, the
   vertices, matrices and viewports the task reads, in the N64's order and
   with N64 addresses (segments resolved), and the textures it loads from
   outside port_rdram; DIR/rRRRRR_tT.out is port_rdram after the port drew
   the task; both are followed by the RDP's hidden bits of the low 8 MiB
   (4 MiB, a byte a halfword: the coverage in memory carries from task to
   task); and DIR/rRRRRR_tT.cmd the RDP commands its RDP took (the
   microcode's and the list's own, one line each, the words in hex).  The
   RDP's state at the task's start (the port carries it from
   the last task, as the RDP does) goes first, as RDP commands, and the
   microcode (the task's boot, text and data) is in the image too.  The
   header (XR_HEAD big-endian words after the magic): the retrace, the
   task, the root list's address, the preamble's start and end, the
   number of color images and four words each (address, width, size,
   lines), then the boot's, text's and data's addresses and sizes, the z
   image's address and the matrix stack's size.  The reference keeps the
   image's top 256 KiB for the RDP's FIFO and the RSP's stack. */
#define XR_LIMIT 0xFC0000u
#define XR_HEAD (8 + 4 * 16 + 8)
static uint32_t rdp_raw[64][2];         /* the last of each RDP state command */
static uint32_t tile_raw[8][2][2];      /* SETTILE and SETTILESIZE, per tile */
static const uint8_t *uc_boot, *uc_text, *uc_data;
static uint32_t uc_boot_size, uc_text_size, uc_data_size, uc_stack_size;

void host_gfx_ucode(const void *boot, uint32_t boot_size, const void *text, uint32_t text_size, const void *data,
                    uint32_t data_size, uint32_t dram_stack_size) {
    uc_stack_size = dram_stack_size;
    uc_text_size = text_size;
    uc_boot = boot;
    uc_boot_size = boot_size;
    uc_text = text;
    uc_data = data;
    uc_data_size = data_size;
}

static struct {
    int on;
    uint8_t *img;                       /* 16 MiB, big-endian */
    uint32_t top;                       /* the high half's next free byte */
    int full;
    /* textures and images outside port_rdram: a copy each, placed at the end */
    struct { const uint8_t *p; long lo, hi; } blob[512];
    int nblob;
    struct { uint32_t at; int blob; } fix[4096];
    int nfix;
    struct { uint32_t addr, w, siz, h; } cimg[16];
    int ncimg;
    int cur_cimg;
    uint32_t sc_y1;
    const uint8_t *timg;
    int timg_blob, timg_siz, timg_w;
    uint32_t zimg;                      /* (not compared: the port's depth is its own) */
} xr;

static uint32_t xr_alloc(uint32_t n) {
    uint32_t a = (xr.top + 7) & ~7u;
    if (a + n > XR_LIMIT) {
        xr.full = 1;
        return 0xF00000u;
    }
    xr.top = a + n;
    return a;
}

/* a host pointer the RDP reads or writes: its N64 address, or -1 when it is
   outside port_rdram (a blob, placed later) */
static long xr_phys(const void *p) { return port_image_off(p); }

static int xr_blob(const uint8_t *p) {
    for (int i = 0; i < xr.nblob; i++)
        if (xr.blob[i].p == p)
            return i;
    if (xr.nblob == (int)(sizeof xr.blob / sizeof xr.blob[0])) {
        xr.full = 1;
        return 0;
    }
    xr.blob[xr.nblob].p = p;
    xr.blob[xr.nblob].lo = 0;
    xr.blob[xr.nblob].hi = 0;
    return xr.nblob++;
}

static void xr_extent(int b, long lo, long hi) {
    if (xr.blob[b].lo == xr.blob[b].hi) {
        xr.blob[b].lo = lo;
        xr.blob[b].hi = hi;
    } else {
        if (lo < xr.blob[b].lo) xr.blob[b].lo = lo;
        if (hi > xr.blob[b].hi) xr.blob[b].hi = hi;
    }
}

static void xr_w32(uint32_t at, uint32_t v) { port_wbe32(xr.img + at, v); }

/* an image's address word for the command written at `at` (its second word) */
static uint32_t xr_image(uint32_t at, const uint8_t *p, int *blob) {
    long a = xr_phys(p);
    *blob = -1;
    if (a >= 0)
        return (uint32_t)a;
    *blob = xr_blob(p);
    if (xr.nfix < (int)(sizeof xr.fix / sizeof xr.fix[0])) {
        xr.fix[xr.nfix].at = at;
        xr.fix[xr.nfix].blob = *blob;
        xr.nfix++;
    } else {
        xr.full = 1;
    }
    return 0;
}

/* a load's bytes from the texture image */
static void xr_load(uint32_t w0, uint32_t w1, int block) {
    if (xr.timg_blob < 0)
        return;
    long uls, ult, lrs, lrt, lo, hi, w = xr.timg_w;
    int siz = xr.timg_siz;
    if (block) {
        uls = (w0 >> 12) & 0xFFF, ult = w0 & 0xFFF, lrs = (w1 >> 12) & 0xFFF;
        lo = ((ult * w + uls) << siz) >> 1;
        hi = lo + ((((lrs - uls + 1) << siz) >> 1) + 7) / 8 * 8;
    } else {
        uls = ((w0 >> 12) & 0xFFF) >> 2, ult = (w0 & 0xFFF) >> 2;
        lrs = ((w1 >> 12) & 0xFFF) >> 2, lrt = (w1 & 0xFFF) >> 2;
        lo = ((ult * w + uls) << siz) >> 1;
        hi = (((lrt * w + lrs + 1) << siz) >> 1) + 8;
    }
    xr_extent(xr.timg_blob, lo, hi);
}

/* the RSP's structures, in the N64's order: 16-bit or 32-bit host words, or bytes */
static uint32_t xr_copy(const uint8_t *p, uint32_t n, int unit) {
    uint32_t a = xr_alloc(n);
    if (xr.full)
        return a;
    for (uint32_t i = 0; i < n; i += unit) {
        if (unit == 4)
            port_wbe32(xr.img + a + i, *(const uint32_t *)(p + i));
        else if (unit == 2)
            port_wbe16(xr.img + a + i, *(const uint16_t *)(p + i));
        else
            xr.img[a + i] = p[i];
    }
    return a;
}

static uint32_t xr_vtx(const uint8_t *p, int n) {
    uint32_t a = xr_alloc((uint32_t)n * 16);
    if (xr.full)
        return a;
    for (int i = 0; i < n; i++, p += 16) {
        for (int k = 0; k < 6; k++)
            port_wbe16(xr.img + a + i * 16 + k * 2, *(const uint16_t *)(p + k * 2));
        memcpy(xr.img + a + i * 16 + 12, p + 12, 4);
    }
    return a;
}

static uint32_t xr_dl(const uint8_t *pc, int depth);

/* one command into `out` (two words), what it points at exported */
static void xr_cmd(uint32_t *out, uint32_t w0, uintptr_t w1, int depth, uint32_t at, int *ended) {
    uint8_t op = w0 >> 24;
    uint32_t w1l = (uint32_t)w1;
    out[0] = w0;
    out[1] = w1l;
    switch (op) {
    case 0x01:
        out[1] = xr_copy(addr(w1), 64, 4);
        break;
    case 0x03: {
        int idx = (w0 >> 16) & 0xFF, n = w0 & 0xFFFF;
        if (n < 16 || n > 256)
            n = 16;
        out[1] = xr_copy(addr(w1), (uint32_t)n, idx == 0x80 ? 2 : 1);
        break;
    }
    case 0x04:
        out[1] = xr_vtx(addr(w1), (w0 >> 10) & 0x3F);
        break;
    case 0x06:
        out[1] = xr_dl(addr(w1), depth + 1);
        if (((w0 >> 16) & 0xFF) != 0)
            *ended = 1;
        break;
    case 0xAF:
        host_log("gfx ref: LOAD_UCODE at retrace %u\n", host_vi_count);
        break;
    case 0xB8:
        *ended = 1;
        break;
    case 0xBC:
        if ((w0 & 0xFF) == 0x06) {
            seg[((w0 >> 8) & 0xFFFF) / 4 & 15] = w1;
            out[1] = 0;                 /* (every address is resolved) */
        }
        break;
    case 0xED:
        if ((w1l & 0xFFF) > xr.sc_y1)
            xr.sc_y1 = w1l & 0xFFF;
        if (xr.cur_cimg >= 0 && xr.cimg[xr.cur_cimg].h < xr.sc_y1)
            xr.cimg[xr.cur_cimg].h = xr.sc_y1;
        break;
    case 0xF0:
    case 0xF4:
        xr_load(w0, w1l, 0);
        break;
    case 0xF3:
        xr_load(w0, w1l, 1);
        break;
    case 0xFD: {
        const uint8_t *p = addr(w1);
        int b;
        out[1] = xr_image(at + 4, p, &b);
        xr.timg_blob = b;
        xr.timg_siz = (w0 >> 19) & 3;
        xr.timg_w = (w0 & 0xFFF) + 1;
        break;
    }
    case 0xFE:
    case 0xFF: {
        const uint8_t *p = addr(w1);
        int b;
        out[1] = xr_image(at + 4, p, &b);
        if (b >= 0) {
            /* (a color or z image outside port_rdram: room for 320x240) */
            xr_extent(b, 0, (long)((((w0 & 0xFFF) + 1) << ((w0 >> 19) & 3)) >> 1) * 240);
            if (op == 0xFF)
                host_log("gfx ref: a color image outside port_rdram at retrace %u\n", host_vi_count);
        } else if (op == 0xFE) {
            xr.zimg = out[1];
        } else {
            int i;
            for (i = 0; i < xr.ncimg; i++)
                if (xr.cimg[i].addr == out[1])
                    break;
            if (i == xr.ncimg && i < 16) {
                xr.cimg[i].addr = out[1];
                xr.cimg[i].w = (w0 & 0xFFF) + 1;
                xr.cimg[i].siz = (w0 >> 19) & 3;
                xr.cimg[i].h = 0;
                xr.ncimg++;
            }
            xr.cur_cimg = i < 16 ? i : -1;
            if (xr.cur_cimg >= 0 && xr.cimg[i].h < xr.sc_y1)
                xr.cimg[i].h = xr.sc_y1;
        }
        break;
    }
    }
}

/* a display list (as the task runs it: segments as they are when it is
   called), written to the high half; its address there */
static uint32_t xr_dl(const uint8_t *pc, int depth) {
    if (depth > 64 || xr.full) {
        xr.full = 1;
        return 0xF00000u;
    }
    unsigned st = stride_at(pc);
    /* the list's length first (to its end or its branch) */
    int n = 0, ended = 0;
    for (const uint8_t *c = pc; n < 100000; c += st) {
        uint8_t op = cmd_w0(c, st) >> 24;
        n++;
        if (op == 0xB8 || (op == 0x06 && ((cmd_w0(c, st) >> 16) & 0xFF) != 0))
            break;
    }
    uint32_t base = xr_alloc((uint32_t)n * 8);
    if (xr.full)
        return base;
    uint32_t last_b4 = 0;
    uintptr_t last_b4_w1 = 0;
    for (int i = 0; i < n && !ended; i++, pc += st) {
        uint32_t w0 = cmd_w0(pc, st), out[2];
        uintptr_t w1 = cmd_w1(pc, st);
        /* BRANCH_Z: its list's address is the RDPHALF_1 before it */
        if ((w0 >> 24) == 0xB0 && last_b4)
            xr_w32(last_b4 + 4, xr_dl(addr((uint32_t)last_b4_w1), depth + 1));
        xr_cmd(out, w0, w1, depth, base + i * 8, &ended);
        if ((w0 >> 24) == 0xB4) {
            last_b4 = base + i * 8;
            last_b4_w1 = w1;
        }
        xr_w32(base + i * 8, out[0]);
        xr_w32(base + i * 8 + 4, out[1]);
    }
    return base;
}

/* a task's file: the header (if any), the memory, then the RDP's hidden
   bits of the low 8 MiB (a byte a halfword, HB_CLEAN as it is) */
static void xr_write(const char *path, const void *p, size_t n, const void *head, size_t hn) {
    FILE *f = fopen(path, "wb");
    if (!f || (hn && fwrite(head, 1, hn, f) != hn) || fwrite(p, 1, n, f) != n ||
        fwrite(host_gfx_hidden(), 1, PORT_RDRAM_SIZE / 2, f) != PORT_RDRAM_SIZE / 2)
        host_fatal("PORT_GFX_REF: can't write %s", path);
    fclose(f);
}

static char xr_dir[1024];
static FILE *xr_cmds;                   /* the task's RDP commands (gfx_ref.py compares them) */
static unsigned xr_task;

static void xr_begin(const void *dl) {
    static int done;
    static unsigned from, to;
    if (!done) {
        const char *e = getenv("PORT_GFX_REF");
        done = 1;
        if (!e || sscanf(e, "%u:%u:%1000s", &from, &to, xr_dir) != 3)
            from = 1, to = 0;
    }
    xr.on = host_vi_count >= from && host_vi_count <= to;
    if (!xr.on)
        return;
    host_gfx_sync();
    if (!xr.img)
        xr.img = malloc(0x1000000);
    if (!xr.img)
        host_fatal("PORT_GFX_REF: no memory");
    port_image_copy(xr.img);
    memset(xr.img + PORT_RDRAM_SIZE, 0, 0x1000000 - PORT_RDRAM_SIZE);
    xr.top = PORT_RDRAM_SIZE;
    xr.full = 0;
    xr.nblob = xr.nfix = xr.ncimg = 0;
    xr.cur_cimg = -1;
    xr.timg_blob = -1;
    xr.zimg = gs.zimg && xr_phys(gs.zimg) >= 0 ? (uint32_t)xr_phys(gs.zimg) : 0xFFFFFFFFu;
    xr.sc_y1 = rdp_raw[0x2D][1] & 0xFFF;
    /* the RDP's state, as commands (the preamble) */
    uint32_t pre = xr_alloc(64 * 8), at = pre;
    int b;
    for (int op = 0xED; op <= 0xFF; op++) {
        uint32_t w0 = rdp_raw[op & 0x3F][0], w1 = rdp_raw[op & 0x3F][1];
        if ((w0 >> 24) != (uint32_t)op || op == 0xF0 || op == 0xF2 || op == 0xF3 || op == 0xF4 || op == 0xF5 ||
            op == 0xF6)
            continue;
        if (op == 0xEF) {
            w0 = 0xEF000000u | gs.om_h;
            w1 = gs.om_l;
        }
        if (op >= 0xFD)
            w1 = xr_image(at + 4, op == 0xFD ? gs.timg : op == 0xFE ? gs.zimg : gs.cimg, &b);
        xr_w32(at, w0);
        xr_w32(at + 4, w1);
        at += 8;
    }
    for (int t = 0; t < 8; t++)
        for (int k = 0; k < 2; k++)
            if (tile_raw[t][k][0]) {
                xr_w32(at, tile_raw[t][k][0]);
                xr_w32(at + 4, tile_raw[t][k][1]);
                at += 8;
            }
    uint32_t pre_end = at;
    /* the task's lists, with the segments as the last task left them (the
       game sets them in every task) */
    uintptr_t seg_save[16];
    memcpy(seg_save, seg, sizeof seg);
    if (gs.cimg && xr_phys(gs.cimg) >= 0 && gs.cimg_w > 0) {
        xr.cimg[0].addr = (uint32_t)xr_phys(gs.cimg);
        xr.cimg[0].w = (uint32_t)gs.cimg_w;
        xr.cimg[0].siz = (uint32_t)gs.cimg_siz;
        xr.cimg[0].h = xr.sc_y1;
        xr.ncimg = 1;
        xr.cur_cimg = 0;
    }
    uint32_t root = xr_dl(dl, 0);
    memcpy(seg, seg_save, sizeof seg);
    /* the blobs */
    for (int i = 0; i < xr.nblob; i++) {
        long lo = xr.blob[i].lo, hi = xr.blob[i].hi;
        if (hi <= lo)
            hi = lo + 8;
        uint32_t a = xr_alloc((uint32_t)(hi - lo + 8));
        if (xr.full)
            break;
        memcpy(xr.img + a, xr.blob[i].p + lo, (size_t)(hi - lo));
        for (int k = 0; k < xr.nfix; k++)
            if (xr.fix[k].blob == i)
                xr_w32(xr.fix[k].at, (uint32_t)(a - lo));
    }
    /* the microcode: F3DEX.NoN 1.21's text is 0x1430 bytes (D_8029D320) */
    uint32_t boot = 0, text = 0, data = 0;
    if (uc_boot && uc_text && uc_data) {
        boot = xr_copy(uc_boot, uc_boot_size, 1);
        text = xr_copy(uc_text, 0x1430, 1);
        data = xr_copy(uc_data, uc_data_size, 1);
    }
    if (xr.full)
        host_log("gfx ref: retrace %u task %u doesn't fit\n", host_vi_count, xr_task);
    /* the header: magic, retrace, task, root list, preamble, the color images */
    uint32_t head[XR_HEAD];
    memset(head, 0, sizeof head);
    memcpy(head, "F64GREF1", 8);
    head[2] = host_vi_count;
    head[3] = xr_task;
    head[4] = root;
    head[5] = pre;
    head[6] = pre_end;
    head[7] = (uint32_t)xr.ncimg;
    for (int i = 0; i < xr.ncimg; i++) {
        head[8 + i * 4] = xr.cimg[i].addr;
        head[9 + i * 4] = xr.cimg[i].w;
        head[10 + i * 4] = xr.cimg[i].siz;
        head[11 + i * 4] = xr.cimg[i].h ? xr.cimg[i].h / 4 : 240;
    }
    head[72] = boot;
    head[73] = uc_boot_size;
    head[74] = text;
    head[75] = uc_text_size;
    head[76] = data;
    head[77] = uc_data_size;
    head[78] = xr.zimg;
    head[79] = uc_stack_size;
    for (int i = 2; i < XR_HEAD; i++)
        port_wbe32(&head[i], head[i]);
    char path[1100];
    snprintf(path, sizeof path, "%s/r%06u_t%u.in", xr_dir, host_vi_count, xr_task);
    xr_write(path, xr.img, 0x1000000, head, sizeof head);
    snprintf(path, sizeof path, "%s/r%06u_t%u.cmd", xr_dir, host_vi_count, xr_task);
    xr_cmds = fopen(path, "w");
}

static void xr_end(void) {
    if (!xr.on)
        return;
    host_gfx_sync();
    char path[1100];
    snprintf(path, sizeof path, "%s/r%06u_t%u.out", xr_dir, host_vi_count, xr_task);
    static uint8_t *out;
    if (!out && !(out = malloc(PORT_RDRAM_SIZE)))
        host_fatal("PORT_GFX_REF: no memory");
    port_image_copy(out);
    xr_write(path, out, PORT_RDRAM_SIZE, NULL, 0);
    if (xr_cmds)
        fclose(xr_cmds);
    xr_cmds = NULL;
}

static int dl_depth;

/* ---- PORT_GFX_CENSUS and PORT_FB_WATCH -------------------------------------------------- */

/* PORT_GFX_CENSUS (gfxcensus.c, port/tools/gbi_census.py): what each
   primitive draws with (its kind, cycle type, combiner and other modes),
   what it samples (the tiles), what is loaded into TMEM and from where:
   a load from a color or z image the RDP drew to is "fbload" */
static struct {
    const uint8_t *p;
    size_t n;
    int z;
} cs_img[32];
static int cs_nimg;
static uint32_t cs_geom;                /* the geometry mode, as the list set it this task */

static size_t cs_bytes(int siz) { return siz == 0 ? 1 : (size_t)1 << (siz - 1); }

static void cs_image(const uint8_t *p, int w, int siz, int z) {
    /* (an image's lines aren't in its command: 240, the screen's) */
    size_t n = (size_t)w * 240 * (siz == 0 ? 1 : cs_bytes(siz));
    if (siz == 0)
        n /= 2;
    if (port_image_room(p) && n > port_image_room(p))
        n = port_image_room(p);
    if (host_fbw_on)
        host_fbw_image(p, n, z);
    if (!host_census_on)
        return;
    for (int i = 0; i < cs_nimg; i++)
        if (cs_img[i].p == p) {
            if (n > cs_img[i].n)
                cs_img[i].n = n;
            return;
        }
    if (cs_nimg < 32) {
        cs_img[cs_nimg].p = p;
        cs_img[cs_nimg].n = n;
        cs_img[cs_nimg++].z = z;
    }
}

static long cs_off(const void *p) { return port_image_off(p); }

static void cs_tile(const char *kind, int tile) {
    const GfxTile *t = &gs.tile[tile & 7];
    host_census("tile %s fmt=%d siz=%d cms=%d cmt=%d masks=%d maskt=%d shifts=%d shiftt=%d", kind, t->fmt, t->siz,
                t->cms, t->cmt, t->masks, t->maskt, t->shifts, t->shiftt);
}

/* a primitive the RDP draws: KIND (tri.S/T/Z, texrect, fillrect) */
static void cs_prim(const char *kind, int textured, int tile, int levels) {
    int cyc = (gs.om_h >> 20) & 3;
    host_census("prim %s cyc=%d cc=%014llX omh=%06X oml=%08X", kind, cyc, (unsigned long long)gs.combine,
                (unsigned)gs.om_h, (unsigned)gs.om_l);
    host_census("target %s cimg=%06lX fmt=%d siz=%d w=%d%s", kind, cs_off(gs.cimg), gs.cimg_fmt, gs.cimg_siz,
                gs.cimg_w, gs.cimg == gs.zimg ? " (the z image)" : "");
    if (textured && cyc != 3) {
        host_census("ptex %s tile=%d levels=%d", kind, tile, levels);
        cs_tile(kind, tile);
        if (cyc == 1)
            cs_tile("tri.2nd", tile + 1);
    }
}

/* a load into TMEM from gs.timg */
static void cs_load(const char *kind, size_t n) {
    host_census("load %s fmt=%d siz=%d w=%d", kind, gs.timg_fmt, gs.timg_siz, gs.timg_w);
    const uint8_t *a = gs.timg, *b = gs.timg + n;
    for (int i = 0; i < cs_nimg; i++)
        if (a < cs_img[i].p + cs_img[i].n && b > cs_img[i].p)
            host_census("fbload %s from %s %06lX (+%ld) fmt=%d siz=%d w=%d", kind, cs_img[i].z ? "zimg" : "cimg",
                        cs_off(cs_img[i].p), (long)(a - cs_img[i].p), gs.timg_fmt, gs.timg_siz, gs.timg_w);
}

/* ---- the RDP's commands ------------------------------------------------------------------------- */

/* one of the RDP's two-word commands (a pointer's width for the images):
   the state's (gfx_rdp.c), a fill rectangle (the back end's) or a sync */
static void rdp_op(uint32_t w0, uintptr_t w1) {
    uint32_t w1l = (uint32_t)w1;
    if (host_census_on)
        host_census("rdp %02X", (unsigned)((w0 >> 24) | 0xC0));
    uint8_t op = (w0 >> 24) | 0xC0;
    if (op >= 0xED) {
        if (op == 0xF5 || op == 0xF2) {
            tile_raw[(w1l >> 24) & 7][op == 0xF2][0] = w0;
            tile_raw[(w1l >> 24) & 7][op == 0xF2][1] = w1l;
        } else {
            rdp_raw[op & 0x3F][0] = w0;
            rdp_raw[op & 0x3F][1] = w1l;
        }
    }
    switch (op) {
    case 0xE9:
        full_sync = 1;
        break;
    case 0xED:
        gfx_rdp_set(w0, w1l, NULL);
        if (host_census_on)
            host_census("scissor %d %d %d %d mode=%d", gs.sc_xh, gs.sc_yh, gs.sc_xl, gs.sc_yl, (int)(w1l >> 24) & 3);
        break;
    case 0xF0: case 0xF3: case 0xF4:
        if (be->texture_source && !i_twin)
            be->texture_source(gs.timg);
        if (host_census_on) {
            if (op == 0xF0)
                cs_load("tlut", (((w1l >> 14) & 0x3FF) - ((w0 >> 14) & 0x3FF) + 1) * 2);
            else if (op == 0xF3)
                cs_load("block", ((((w1l >> 12) & 0xFFF) - ((w0 >> 12) & 0xFFF) + 1) * cs_bytes(gs.timg_siz)) /
                                     (gs.timg_siz ? 1 : 2));
            else
                cs_load("tile",
                        (size_t)gs.timg_w * (((w1l & 0xFFF) >> 2) + 1) * (gs.timg_siz ? cs_bytes(gs.timg_siz) : 1));
        }
        if (i_mode)
            i_tex_begin(w0, w1l);
        gfx_rdp_set(w0, w1l, NULL);
        if (i_mode)
            i_tex_end();
        if (dl_on)
            fprintf(dl_out, "%*s  tmem %08X\n", dl_depth * 2, "", dl_crc(gfx_tmem, sizeof gfx_tmem));
        break;
    case 0xF6:
        if (host_census_on)
            cs_prim("fillrect", 0, 0, 0);
        be->fill_rect(w0, w1l);
        break;
    case 0xFD:
        gfx_rdp_set(w0, w1l, addr(w1));
        break;
    case 0xFE:
        gfx_rdp_set(w0, w1l, addr(w1));
        if (host_census_on || host_fbw_on) {
            cs_image(gs.zimg, 320, 2, 1);
            if (host_census_on)
                host_census("zimg %06lX", cs_off(gs.zimg));
        }
        break;
    case 0xFF:
        gfx_rdp_set(w0, w1l, addr(w1));
        if (host_census_on || host_fbw_on) {
            cs_image(gs.cimg, gs.cimg_w, gs.cimg_siz, gs.cimg == gs.zimg);
            if (host_census_on)
                host_census("cimg %06lX fmt=%d siz=%d w=%d%s", cs_off(gs.cimg), gs.cimg_fmt, gs.cimg_siz, gs.cimg_w,
                            gs.cimg == gs.zimg ? " (the z image)" : "");
        }
        break;
    default:
        gfx_rdp_set(w0, w1l, NULL);
        break;
    }
}

/* a texture rectangle (TEXRECT, TEXRECTFLIP: the corners, then s and t and
   their steps) */
static void tex_rect(uint32_t w0, uint32_t w1, uint32_t h1, uint32_t h2, int flip) {
    if (host_census_on) {
        int cyc = (gs.om_h >> 20) & 3, one = cyc == 2 ? 4 << 10 : 1 << 10;
        int dsdx = (int16_t)(h2 >> 16), dtdy = (int16_t)(h2 & 0xFFFF);
        host_census("rdp %02X", flip ? 0xE5 : 0xE4);
        cs_prim(flip ? "texrectflip" : "texrect", 1, (w1 >> 24) & 7, 1);
        host_census("texrect cyc=%d flip=%d scale=%s", cyc, flip,
                    dsdx == one && dtdy == 1 << 10 ? "1:1" : dsdx == -one ? "mirrored" : "scaled");
    }
    be->tex_rect(w0, w1, h1, h2, flip);
}

/* a command's words for PORT_GFX_REF's comparison (gfx_ref.py: the
   reference's are the microcode's on its RSP) */
static void rdp_log(const uint32_t *w, int n) {
    if (!xr_cmds)
        return;
    for (int i = 0; i < n; i++)
        fprintf(xr_cmds, i ? " %08X" : "%08X", w[i]);
    fputc('\n', xr_cmds);
}

/* the length of a command in words */
static int rdp_len(uint32_t w0) {
    int op = (w0 >> 24) & 0x3F;
    if (op >= 0x08 && op <= 0x0F)
        return 8 + ((op & 4) ? 16 : 0) + ((op & 2) ? 16 : 0) + ((op & 1) ? 4 : 0);
    if (op == 0x24 || op == 0x25)
        return 4;
    return 2;
}

/* PORT_HLE_CHECK: the microcode's commands, for the HLE's to be compared with */
static int hle_check;
static uint32_t hc_mc[4096], hc_hle[4096];
static int hc_nmc, hc_nhle;

static void hc_put(uint32_t *b, int *nb, const uint32_t *w, int n) {
    for (int i = 0; i < n && *nb < 4096; i++)
        b[(*nb)++] = w[i];
}

/* a command the microcode (or the HLE) sent */
static void rdp_cmd(const uint32_t *w, int n) {
    if (hle_check)
        hc_put(hc_mc, &hc_nmc, w, n);
    rdp_log(w, n);
    if (dl_on) {
        fprintf(dl_out, "%*s>", dl_depth * 2, "");
        for (int i = 0; i < n; i++)
            fprintf(dl_out, " %08X", w[i]);
        fputc('\n', dl_out);
    }
    int op = (w[0] >> 24) & 0x3F;
    if (host_census_on && op >= 0x08 && op <= 0x0F) {
        char k[16];
        snprintf(k, sizeof k, "tri.%s%s%s", op & 4 ? "S" : "", op & 2 ? "T" : "", op & 1 ? "Z" : "");
        host_census("rdp %02X", op | 0xC0);
        cs_prim(k, op & 2, (w[0] >> 16) & 7, ((w[0] >> 19) & 7) + 1);
    }
    if (op >= 0x08 && op <= 0x0F)
        be->tri(w);
    else if (op == 0x24 || op == 0x25)
        tex_rect(w[0], w[1], w[2], w[3], op == 0x25);
    else
        rdp_op(w[0], w[1]);
}

/* the microcode's output, a word at a time */
static uint32_t rdp_buf[44];
static int rdp_pos, rdp_n;

static void rdp_feed(uint32_t w) {
    if (rdp_pos == 0)
        rdp_n = rdp_len(w);
    rdp_buf[rdp_pos++] = w;
    if (rdp_pos == rdp_n) {
        rdp_pos = 0;
        rdp_cmd(rdp_buf, rdp_n);
    }
}

/* ---- the microcode -------------------------------------------------------------------------------- */

/* The game's microcode, run on the RSP's interpreter (port/host/rsp.c) for
   the commands that are its arithmetic: the matrices, the vertices (their
   transform, lighting, texture coordinates, fog, clip flags), the
   triangles (clipping, culling, and the setup of the RDP's edge, shade,
   texture and depth coefficients), and the state they need (geometry
   mode, the texture scale, the other modes, moveword's and movemem's).
   The display list's flow (calls, branches, ends, CULLDL and BRANCH_Z,
   which read the microcode's vertices), texture rectangles, and the
   commands it sends the RDP as they are stay the port's: each of the
   others is put in the microcode's command buffer (DMEM 0x9A0) with what
   it loads (DMEM 0xAE0, in the N64's order), and run from its dispatch
   (IMEM 0x090) until it is back for the next; the RDP commands it leaves
   in its output buffer go to the RDP in order.  Its RDRAM is the port's
   own: these addresses (the task's) are only seen by the DMAs below. */
#define UC_TEXT 0x100000u
#define UC_DATA 0x102000u
#define UC_STACK 0x104000u
#define UC_LIST 0x108000u
#define UC_YIELD 0x10C000u
#define UC_FIFO 0x200000u
#define UC_FIFO_END 0x800000u
#define UC_TEXT_SIZE 0x1430u            /* F3DEX.NoN 1.21's (D_8029D320) */
#define UC_BUF 0x9A0u
#define UC_IN 0xAE0u
#define UC_OUT 0xCE0u

static uint8_t uc_stack[0x2000];        /* the matrix stack, big-endian */
static int uc_ok;

static void uc_dma(int write, uint32_t dram, uint8_t *mem, uint32_t len) {
    dram &= 0xFFFFFF;
    if (write) {
        if (dram >= UC_FIFO && dram < UC_FIFO_END) {
            for (uint32_t i = 0; i + 4 <= len; i += 4)
                rdp_feed(port_be32(mem + i));
        } else if (dram >= UC_STACK && dram - UC_STACK + len <= sizeof uc_stack) {
            memcpy(uc_stack + (dram - UC_STACK), mem, len);
        }
        return;
    }
    const uint8_t *src = NULL;
    uint32_t off = 0, n = 0;
    if (dram >= UC_TEXT && dram < UC_TEXT + UC_TEXT_SIZE)
        src = uc_text, off = dram - UC_TEXT, n = UC_TEXT_SIZE;
    else if (dram >= UC_DATA && dram < UC_DATA + uc_data_size)
        src = uc_data, off = dram - UC_DATA, n = uc_data_size;
    else if (dram >= UC_STACK && dram < UC_STACK + sizeof uc_stack)
        src = uc_stack, off = dram - UC_STACK, n = sizeof uc_stack;
    for (uint32_t i = 0; i < len; i++)
        mem[i] = src && off + i < n ? src[off + i] : 0;
}

static void uc_w32(uint32_t at, uint32_t v) { port_wbe32(rsp_dmem + at, v); }

/* the task's start: the boot loads the microcode and its data, which
   initializes itself and stops at its display list loop */
static int fe_hle;                      /* --renderer hle-sw: the HLE front end (gfx_hle.c) */
static void hc_begin(void);

/* the FNV-1a (32 bits) of n bytes */
static uint32_t uc_fnv(const uint8_t *p, uint32_t n) {
    uint32_t h = 0x811C9DC5u;
    while (n--)
        h = (h ^ *p++) * 0x01000193u;
    return h;
}

static void uc_begin(void) {
    uc_ok = uc_boot && uc_text && uc_data && uc_data_size >= 0x2D0 &&
            /* (its name, "RSP Gfx ucode F3DEX.NoN     1.21", by its FNV-1a:
               the executable carries no run of the ROM's, and the name as
               strings was one wherever the strings sit side by side, as
               under AddressSanitizer, its redzones zeros between them) */
            uc_fnv(uc_data + 0x2B0, 32) == 0x10CAA324u;
    uint32_t stack_size = uc_stack_size < sizeof uc_stack ? uc_stack_size : (uint32_t)sizeof uc_stack;
    if (uc_ok && (fe_hle || hle_check)) {
        gfx_hle_out = rdp_cmd;
        gfx_hle_begin(uc_data, uc_data_size, UC_STACK, stack_size);
    }
    if (host_census_on) {
        host_census("task");
        cs_geom = 0;
        if (uc_data && uc_data_size >= 0x2D0)
            host_census("ucode %.32s", (const char *)uc_data + 0x2B0);
        else
            host_census("ucode none");
    }
    if (!uc_ok) {
        static int said;
        if (!said)
            host_log("gfx: not the game's microcode: no 3D\n");
        said = 1;
        return;
    }
    if (fe_hle)
        return;
    rsp_reset();
    rsp_dma = uc_dma;
    rsp_trace = NULL;
    memset(uc_stack, 0, sizeof uc_stack);
    memcpy(rsp_imem, uc_boot, uc_boot_size < 0x1000 ? uc_boot_size : 0x1000);
    uint32_t task[16] = {
        1, 0, 0, uc_boot_size, UC_TEXT, uc_text_size, UC_DATA, uc_data_size,
        UC_STACK, stack_size,
        UC_FIFO, UC_FIFO_END, UC_LIST, 0x100000, UC_YIELD, 0xC00,
    };
    for (int i = 0; i < 16; i++)
        uc_w32(0xFC0 + i * 4, task[i]);
    static const uint32_t stop[] = { 0x058 };
    if (rsp_run(0x000, stop, 1, 1000000L) != 0x058) {
        host_log("gfx: the microcode didn't start\n");
        uc_ok = 0;
    }
    if (hle_check && uc_ok)
        hc_begin();
}

/* the microcode's output buffer, to the RDP */
static void uc_drain(void) {
    uint32_t end = rsp_r[23] & 0xFFF;
    for (uint32_t a = UC_OUT; a + 4 <= end; a += 4)
        rdp_feed(port_be32(rsp_dmem + a));
    rsp_r[23] = UC_OUT;
}

/* a command on the microcode (what it loads already at UC_IN) */
static void uc_cmd(uint32_t w0, uint32_t w1) {
    static const uint32_t stops[] = { 0x09C, 0x0AC };
    if (!uc_ok)
        return;
    uc_w32(UC_BUF, w0);
    uc_w32(UC_BUF + 4, w1);
    rsp_r[25] = w0;
    rsp_r[24] = w1;
    rsp_r[27] = UC_BUF + 8;
    rsp_r[1] = (w0 >> 29) & 6;
    rsp_r[18] = w0 & 0x3FF;
    rsp_r[19] = w1 & 0xFFFFFF;
    rsp_r[20] = rsp_r[22] = UC_IN;
    if (rsp_run(0x090, stops, 2, 10000000L) < 0) {
        host_log("gfx: the microcode is lost at command %08X %08X\n", w0, w1);
        uc_begin();
        return;
    }
    uc_drain();
}

/* a command's data, as the N64 has it (the game's C wrote it in the
   host's order), to d; its length */
static uint32_t uc_load(uint32_t w0, uintptr_t w1, uint8_t *d) {
    const uint8_t *p = addr(w1);
    uint8_t op = w0 >> 24;
    uint32_t n = op == 0x03 ? 16 : (w0 & 0x3FF) + 1;
    if (n > 0x200)
        n = 0x200;
    if (!p) {
        memset(d, 0, n);
        return n;
    }
    if (op == 0x01) {                   /* MTX: words */
        for (uint32_t i = 0; i < 64; i += 4)
            port_wbe32(d + i, *(const uint32_t *)(p + i));
    } else if (op == 0x04) {            /* VTX: six halfwords, then the colour's or normal's bytes */
        for (uint32_t i = 0; i + 16 <= n; i += 16) {
            for (int k = 0; k < 12; k += 2)
                port_wbe16(d + i + k, *(const uint16_t *)(p + i + k));
            memcpy(d + i + 12, p + i + 12, 4);
        }
    } else {                            /* MOVEMEM */
        int idx = (w0 >> 16) & 0xFF;
        for (uint32_t i = 0; i < 16; i += 4) {
            if (idx == 0x80) {          /* the viewport: halfwords */
                port_wbe16(d + i, *(const uint16_t *)(p + i));
                port_wbe16(d + i + 2, *(const uint16_t *)(p + i + 2));
            } else if (idx >= 0x9E && idx <= 0xA4) {        /* a matrix's rows: words */
                port_wbe32(d + i, *(const uint32_t *)(p + i));
            } else {                    /* lights, look-at: bytes */
                memcpy(d + i, p + i, 4);
            }
        }
    }
    return n;
}

/* the front end's DMEM: the microcode's, or the HLE's (laid out the same) */
static uint8_t *fe_dmem(void) { return fe_hle ? gfx_hle_dmem : rsp_dmem; }

/* a vertex's record in DMEM, by the index a command gives (times 2) */
static uint32_t dm_vtx(const uint8_t *dm, uint32_t i) { return port_be16(dm + ((i + 0x31E) & 0xFFE)) & 0xFFF; }
static uint32_t uc_vtx(uint32_t i) { return dm_vtx(fe_dmem(), i); }

/* CULLDL's test: the vertices a to b (their records) all outside one plane */
static uint32_t dm_culldl(const uint8_t *dm, uint32_t w0, uint32_t w1) {
    uint32_t a = dm_vtx(dm, w0), b = dm_vtx(dm, w1), f = 0x7030;
    for (int k = 0; k < 64; k++, a = (a + 0x28) & 0xFFF) {
        f &= port_be16(dm + ((a + 0x24) & 0xFFE));
        if (a == b)
            break;
    }
    return f;
}

/* ---- PORT_HLE_CHECK: the HLE front end against the microcode ------------------------------------ */

/* PORT_HLE_CHECK=1 (with the soft renderer, the microcode drawing): each
   command is run on the HLE front end too, from the same state, and the
   RDP commands both send and the state they leave in DMEM (the modes, the
   lights, the matrices, the vertices' records) are compared, word for
   word; a difference is logged (the first few) and counted, and the HLE
   takes the microcode's state again.  The counts are logged at the exit. */
static uint8_t hc_in[0x200];
static unsigned long hc_cmds, hc_tris, hc_bad_rdp, hc_bad_dmem, hc_culldl, hc_bad_culldl, hc_said;
static unsigned hc_task;

/* the DMEM that is state (not the buffers or the scratch): the modes, the
   segments, the lights, the viewport and fog, the matrices, the vertices;
   not the output's pointers, 0x128 and 0x150-0x157, nor the clipper's 0x158) */
static const uint16_t hc_ranges[][2] = {
    { 0x110, 0x128 }, { 0x12C, 0x150 }, { 0x15C, 0x160 }, { 0x160, 0x1A0 }, { 0x1A0, 0x370 }, { 0x380, 0x3A0 },
    { 0x3E0, 0x4A0 }, { 0x4A0, 0x9A0 },
};

static int hc_dmem(uint32_t w0, uint32_t w1) {
    int bad = 0;
    for (size_t r = 0; r < sizeof hc_ranges / sizeof hc_ranges[0]; r++) {
        uint32_t lo = hc_ranges[r][0], hi = hc_ranges[r][1];
        if (!memcmp(rsp_dmem + lo, gfx_hle_dmem + lo, hi - lo))
            continue;
        bad = 1;
        if (hc_said < 40) {
            hc_said++;
            host_log("hle check: task %u, %08X %08X: DMEM differs", hc_task, w0, w1);
            int k = 0;
            for (uint32_t a = lo; a < hi && k < 8; a += 2)
                if (port_be16(rsp_dmem + a) != port_be16(gfx_hle_dmem + a)) {
                    host_log(" %03X:%04X/%04X", a, port_be16(rsp_dmem + a), port_be16(gfx_hle_dmem + a));
                    k++;
                }
            host_log("\n");
        }
    }
    if (bad) {
        hc_bad_dmem++;
        memcpy(gfx_hle_dmem, rsp_dmem, sizeof gfx_hle_dmem);
    }
    return bad;
}

static void hc_out(const uint32_t *w, int n) { hc_put(hc_hle, &hc_nhle, w, n); }

static void hc_begin(void) {
    hc_task++;
    hc_dmem(0, 0);
}

static void hc_report(void) {
    host_log("hle check: %u tasks, %lu commands (%lu triangle commands), %lu with other RDP commands, %lu with other "
             "state; CULLDL %lu, %lu decided otherwise\n",
             hc_task, hc_cmds, hc_tris, hc_bad_rdp, hc_bad_dmem, hc_culldl, hc_bad_culldl);
}

/* after the microcode ran a command (its RDP commands in hc_mc) */
static void hc_cmd(uint32_t w0, uint32_t w1, const uint8_t *in) {
    uint8_t op = w0 >> 24;
    hc_cmds++;
    if (op == 0xB1 || op == 0xBF)
        hc_tris++;
    hc_nhle = 0;
    gfx_hle_out = hc_out;
    gfx_hle_cmd(w0, w1, in ? in : hc_in);
    gfx_hle_out = rdp_cmd;
    if (hc_nhle != hc_nmc || memcmp(hc_hle, hc_mc, (size_t)hc_nmc * 4)) {
        hc_bad_rdp++;
        if (hc_said < 40) {
            hc_said++;
            host_log("hle check: task %u, %08X %08X: the microcode sent %d words, the HLE %d", hc_task, w0, w1, hc_nmc,
                     hc_nhle);
            int k = 0;
            for (int i = 0; i < (hc_nmc > hc_nhle ? hc_nmc : hc_nhle) && k < 8; i++) {
                uint32_t a = i < hc_nmc ? hc_mc[i] : 0, b = i < hc_nhle ? hc_hle[i] : 0;
                if (a != b || i >= hc_nmc || i >= hc_nhle) {
                    host_log(" [%d]%08X/%08X", i, a, b);
                    k++;
                }
            }
            host_log("\n");
        }
    }
    hc_dmem(w0, w1);
}

/* a command to the front end: the microcode's (and the HLE's, checked), or the HLE's */
static void fe_cmd(uint32_t w0, uint32_t w1, const uint8_t *in, uint32_t n) {
    if (!uc_ok)
        return;
    if (fe_hle) {
        gfx_hle_cmd(w0, w1, in);
        return;
    }
    if (in)
        memcpy(rsp_dmem + UC_IN, in, n);
    hc_nmc = 0;
    uc_cmd(w0, w1);
    if (hle_check)
        hc_cmd(w0, w1, in);
}

/* ---- the display list ----------------------------------------------------------------------------- */

/* PORT_GFX_CENSUS: a display list's command, and what it sets */
static void cs_dl(uint32_t w0, uint32_t w1) {
    uint8_t op = w0 >> 24;
    host_census("dl %02X", op);
    switch (op) {
    case 0x01:
        host_census("mtx params=%02X", (w0 >> 16) & 0xFF);
        break;
    case 0x03:
        host_census("movemem %02X len=%d", (w0 >> 16) & 0xFF, w0 & 0xFFFF);
        break;
    case 0x04:
        host_census("geom vtx %08X", cs_geom);
        host_census("vtx n=%d", (w0 >> 10) & 0x3F);
        break;
    case 0x06:
        host_census("dl 06 %s", ((w0 >> 16) & 0xFF) ? "branch" : "call");
        break;
    case 0xAF:
        host_census("loaducode %08X %08X", w0, w1);
        break;
    case 0xB1: case 0xBF:
        host_census("geom tri %08X", cs_geom);
        break;
    case 0xB5:
        host_census("geom line %08X", cs_geom);
        host_census("line3d width=%d", w1 & 0xFF);
        break;
    case 0xB2:
        host_census("modifyvtx where=%02X", (w0 >> 16) & 0xFF);
        break;
    case 0xB6:
        cs_geom &= ~w1;
        break;
    case 0xB7:
        cs_geom |= w1;
        break;
    case 0xBB:
        host_census("texture level=%d tile=%d on=%d scale=%s", (w0 >> 11) & 7, (w0 >> 8) & 7, w0 & 0xFF,
                    w1 == 0xFFFFFFFFu ? "1" : w1 == 0x80008000u ? "1/2" : "other");
        break;
    case 0xBC:
        if ((w0 & 0xFF) == 0x06)
            host_census("moveword 06 segment %d", ((w0 >> 8) & 0xFFFF) / 4);
        else if ((w0 & 0xFF) == 0x08)
            host_census("moveword 08 fog %08X", w1);
        else
            host_census("moveword %02X off=%04X", w0 & 0xFF, (w0 >> 8) & 0xFFFF);
        break;
    }
}

static void run(const Cmd *dl) {
    const uint8_t *stack[18];
    unsigned stack_st[18];
    int sp = 0;
    const uint8_t *pc = (const uint8_t *)dl;
    unsigned st = stride_at(pc);
    for (int guard = 0; guard < 2000000; guard++) {
        const uint8_t *c = pc;
        cur_cmd = c;
        pc += st;
        uint32_t w0 = cmd_w0(c, st);
        uintptr_t w1 = cmd_w1(c, st);
        uint32_t w1l = (uint32_t)w1;
        uint8_t op = w0 >> 24;
        if (host_verbose > 3)
            host_log("  %p: %08X %08X\n", (const void *)c, w0, (unsigned)w1);
        dl_depth = sp;
        if (dl_on)
            dl_cmd(sp, w0, w1);
        if (host_census_on)
            cs_dl(w0, w1l);
        switch (op) {
        case 0x01: case 0x03: case 0x04: {
            static uint8_t in[0x200];
            if (op == 0x04 && i_mode)
                i_vtx_load(addr(w1), (w0 >> 10) & 0x3F);
            uint32_t n;
            if (i_mode == 2 && (n = i_in_load(w0, w1, in)) != ~0u)
                ;
            else {
                n = uc_load(w0, w1, in);
                if (i_mode == 1)
                    i_in_keep(w0, w1, in, n);
            }
            fe_cmd(w0, w1l, in, n);
            break;
        }
        case 0x00:
        case 0xB1: case 0xB2: case 0xB5: case 0xB6: case 0xB7: case 0xB9: case 0xBA: case 0xBB: case 0xBC:
        case 0xBD: case 0xBF:
            if (op == 0xBC && (w0 & 0xFF) == 0x06)          /* SEGMENT: the port's too, */
                seg[(((w0 >> 8) & 0xFFFF) / 4) & 15] = w1;  /* (an address: as wide as a pointer) */
            fe_cmd(w0, w1l, NULL, 0);
            break;
        case 0x06:
            if (((w0 >> 16) & 0xFF) == 0) {
                if (sp < 18) {
                    stack_st[sp] = st;
                    stack[sp++] = pc;
                }
            }
            pc = addr(w1);
            st = stride_at(pc);
            break;
        case 0xAF:                      /* LOAD_UCODE */
            break;
        case 0xB0:                      /* BRANCH_Z: on the vertex's screen z */
            if (uc_ok && (int32_t)(port_be32(fe_dmem() + uc_vtx(w0) + 0x1C) - w1l) <= 0) {
                if (host_census_on)
                    host_census("branchz taken");
                pc = addr(rdphalf1);
                st = stride_at(pc);
            } else if (host_census_on) {
                host_census("branchz not taken");
            }
            break;
        case 0xB3:                      /* RDPHALF_2 (a texture rectangle's are taken with it) */
            break;
        case 0xB4:
            rdphalf1 = w1l;
            break;
        case 0xB8:
            if (sp == 0)
                return;
            --sp, pc = stack[sp], st = stack_st[sp];
            break;
        case 0xBE: {                    /* CULLDL: the vertices' clip flags, all outside one plane */
            if (!uc_ok)
                break;
            uint32_t f = dm_culldl(fe_dmem(), w0, w1l);
            if (hle_check) {
                hc_culldl++;
                if (!f != !dm_culldl(gfx_hle_dmem, w0, w1l))
                    hc_bad_culldl++;
            }
            if (host_census_on)
                host_census("culldl %s", f ? "culled" : "drawn");
            if (f) {
                if (sp == 0)
                    return;
                --sp, pc = stack[sp], st = stack_st[sp];
            }
            break;
        }
        case 0xE4:
        case 0xE5: {
            uint32_t h1 = 0, h2 = 0;
            /* the next two commands carry s, t and their steps */
            /* (F3DEX's RDPHALF_1 and _2; Fast3D's RDPHALF_2 and _CONT) */
            uint32_t o1 = cmd_w0(pc, st) >> 24;
            if (o1 == 0xB4 || o1 == 0xB3 || o1 == 0xE1) {
                h1 = (uint32_t)cmd_w1(pc, st);
                pc += st;
            }
            uint32_t o2 = cmd_w0(pc, st) >> 24;
            if (o2 == 0xB3 || o2 == 0xB2 || o2 == 0xF1) {
                h2 = (uint32_t)cmd_w1(pc, st);
                pc += st;
            }
            uint32_t w[4] = { w0, w1l, h1, h2 };
            rdp_log(w, 4);
            tex_rect(w0, w1l, h1, h2, op == 0xE5);
            break;
        }
        default:
            if (op >= 0xC0) {           /* the RDP's, as they are */
                uint32_t w[2] = { w0, w1l };
                rdp_log(w, 2);
                rdp_op(w0, w1);
            } else if (host_verbose > 2) {
                host_log("gfx: command %02X\n", op);
            }
            break;
        }
    }
    host_log("gfx: a display list that doesn't end\n");
}

/* ---- interpolation: in-between images (docs/PORT.md, "Interpolation") ------------------------- */

/* --interpolation (gl-fast scaled or with the fragment lists, and the exact gl: the HLE
   front end): the game draws its frames as ever; the renderer shows more,
   between the retraces, for a
   display faster than the game (main.c's display clock, video.c), each an
   in-between pass of the frame about to be shown, its vertices moved back
   toward where the frame being shown had them.

   - Recording.  Each frame's tasks (the display list, the RDP's state,
     TMEM and the segments as each began) and every VTX's vertices, their
     clip coordinates as the front end made them (gfx_hle_vtx_clip), in
     order, with where they were loaded from, and the bytes every matrix,
     movemem and VTX command and every TMEM load (from the texture image)
     read.  A frame is the tasks drawn since the VI last moved to a new
     framebuffer (port_vi_swaps).
   - Pairing.  A load of this frame is paired with a load of the frame
     before from the same address and of as many vertices, the nearest
     (the sum of its vertices' squared distances in clip space), each used
     once, nearest pairs first: so the instances of a model (the stage's
     blocks, drawn from one vertex list) pair with themselves, however
     many came before them in the list.  A pair whose vertex moved by more
     than a quarter of its distance from the eye (w), or crossed it, isn't
     one (an object that appeared or was moved, a camera cut); a load all
     of whose vertices have w = 1 (an orthographic projection: the 2D) is
     never moved; and a frame in which more of the loads that had a
     candidate were refused than paired is a cut, shown as it is.
   - The in-between pass, at t between the frame being shown (0) and the
     next (1): the next frame's tasks run again from their recorded state
     through the same front end and back end, each paired vertex at
     prev + (this - prev) * t in clip space before the front end makes the
     rest of it (the clip flags, the screen position, 1/w, fog), so
     clipping, culling, CULLDL and the triangles' setup are the moved
     vertices'.  Its loads read the recorded bytes (ISeq), not RDRAM, which
     the game may have changed for its next frame by then.  It draws into
     the twin (gfx_gl.c), not the frame's color image, and nothing else:
     no RDRAM written, no read-back, the
     RDP's state, TMEM and the segments put back as the frame left them.
     Texture rectangles (the HUD, text, menus) and every other primitive
     are drawn where the frame has them.  On the exact path the twins (a
     color image and a z image as the exact shader keeps them) start from
     the images as the frame found them (gfx_gl.c's snapshots, gl_rec),
     and the VI's filters make the twin's picture (host_vi_twin): at t = 1
     it is the next retrace's picture, pixel for pixel. */
int gfx_interp;

typedef struct {
    const void *src;            /* where the vertices were loaded from */
    int n, first;               /* how many; the first's index in the record's vertices */
    int match;                  /* the load of the frame before paired with it (-1: none) */
    int flat;                   /* all w 1 (the 2D): never moved */
} ILoad;

typedef struct {
    uint32_t w0, n;             /* a matrix's, movemem's or VTX's command and size */
    uintptr_t w1;               /* (its address) */
    size_t off;                 /* its bytes in IRec's in */
} IInLoad;

typedef struct {
    uint32_t w0, w1;            /* the load (LOADBLOCK, LOADTILE, LOADTLUT) */
    const uint8_t *timg;        /* the texture image it read (SETTIMG's) */
    uint32_t form;              /* (its size and width) */
    uint32_t n;                 /* the bytes it read, IRec's tx from off */
    size_t off;
} ITexLoad;

#define ITASKS 4
typedef struct {
    const void *dl;
    GfxRdpState gs;
    uint8_t tmem[4096];
    uintptr_t seg[16];
    uint32_t rdphalf1;
    const uint8_t *uc_boot, *uc_text, *uc_data;
    uint32_t uc_boot_size, uc_text_size, uc_data_size, uc_stack_size;
} ITask;

typedef struct {
    int used, ok, matched, cut;
    unsigned swaps;             /* port_vi_swaps() as its first task began */
    int32_t (*vtx)[4];
    int nv, vcap;
    ILoad *ld;
    int nl, lcap;
    ITask task[ITASKS];
    int ntask;
    /* (what each matrix, movemem and VTX command loaded, in order: the
       pass loads it from here, not from RDRAM, which the game may have
       changed for its next frame since: a model's vertex colors, the
       fading walls' alpha) */
    uint8_t *in;
    size_t nin, incap;
    IInLoad *inw;
    int ninw, inwcap;
    /* (and what each TMEM load read from the texture image, likewise: a
       texture the game rewrites for its next frame, an image it drew) */
    uint8_t *tx;
    size_t ntx, txcap;
    ITexLoad *txl;
    int ntxl, txlcap;
} IRec;

static IRec irec[2];
static int i_shooting;          /* (PORT_INTERP_SHOT's passes, at a retrace) */
static int icur;                /* irec[icur]: the frame drawn last; the other, the one before */
static double i_t;
static int i_load, i_vert;      /* (the pass: the load it is in, -1 none, -2 to be found; its vertex) */
static const void *i_ld_src;    /* (the pass: the VTX command's, its load to be found) */
static int i_ld_n;
static size_t i_tx_off, i_tx_left;

/* The pass's loads found in the recording: its loads of the same command
   from the same place, in order, a few on from the last found at most
   (each found once; the first not yet found where the search begins).
   The pass's moved vertices may take another branch at a CULLDL or a
   BRANCH_Z than the frame did, and so skip loads the frame made or make
   ones it didn't: those find nothing and read RDRAM, as before the
   recording, and the loads after them are found again. */
typedef struct {
    uint8_t *used;
    int cap, n, first, last;
} ISeq;
static ISeq iq_in, iq_ld, iq_tx;
#define ISEQ_LOOK 256

static void iseq_start(ISeq *q, int n) {
    if (q->cap < n) {
        q->cap = n * 2;
        q->used = realloc(q->used, (size_t)q->cap);
        if (!q->used)
            host_fatal("interpolation: out of memory");
    }
    if (n)
        memset(q->used, 0, (size_t)n);
    q->n = n;
    q->first = 0;
    q->last = -1;
}

static int iseq_end(const ISeq *q) {
    int e = q->last + 1 + ISEQ_LOOK;
    return e < q->n ? e : q->n;
}

static void iseq_take(ISeq *q, int j) {
    q->used[j] = 1;
    q->last = j;
    while (q->first < q->n && q->used[q->first])
        q->first++;
    if (q->first < q->last - ISEQ_LOOK)
        q->first = q->last - ISEQ_LOOK;
}

static unsigned long long is_vtx_missed, is_in_missed;
static unsigned long long is_tex_loads, is_tex_bytes, is_tex_played, is_tex_missed;
static size_t is_tex_max;
static unsigned long long is_passes, is_loads, is_paired, is_flat, is_refused, is_cuts, is_frames;

static void i_vtx(int32_t *c) {
    IRec *r = &irec[icur];
    if (i_mode == 1) {
        if (r->nv == r->vcap) {
            r->vcap = r->vcap ? r->vcap * 2 : 4096;
            r->vtx = realloc(r->vtx, (size_t)r->vcap * sizeof *r->vtx);
            if (!r->vtx)
                host_fatal("interpolation: out of memory");
        }
        memcpy(r->vtx[r->nv++], c, 4 * sizeof(int32_t));
        return;
    }
    if (i_mode != 2)
        return;
    int k = i_vert++;
    if (i_load == -2) {
        /* (the VTX command's load: the recording's whose first vertex the
           frame made as the pass makes it, its matrices and vertices the
           same, so that a list drawn many times, the stage's blocks, finds
           the same block's) */
        i_load = -1;
        for (int j = iq_ld.first, e = iseq_end(&iq_ld); j < e; j++) {
            const ILoad *q = &r->ld[j];
            if (!iq_ld.used[j] && q->src == i_ld_src && q->n == i_ld_n &&
                !memcmp(r->vtx[q->first], c, 4 * sizeof(int32_t))) {
                iseq_take(&iq_ld, j);
                i_load = j;
                break;
            }
        }
        is_vtx_missed += i_load < 0;
    }
    if (i_load < 0)
        return;
    const ILoad *l = &r->ld[i_load];
    if (l->match < 0 || k >= l->n || memcmp(r->vtx[l->first + k], c, 4 * sizeof(int32_t)))
        return;
    const IRec *p = &irec[icur ^ 1];
    const int32_t *pv = p->vtx[p->ld[l->match].first + k];
    for (int j = 0; j < 4; j++)
        c[j] = (int32_t)floor((double)pv[j] + ((double)c[j] - pv[j]) * i_t + 0.5);
}

/* a load's bytes (run: a matrix, a movemem, a VTX) kept in the record */
static void i_in_keep(uint32_t w0, uintptr_t w1, const uint8_t *in, uint32_t n) {
    IRec *r = &irec[icur];
    if (r->nin + n > r->incap) {
        r->incap = (r->nin + n) * 2 + 65536;
        r->in = realloc(r->in, r->incap);
    }
    if (r->ninw == r->inwcap) {
        r->inwcap = r->inwcap ? r->inwcap * 2 : 4096;
        r->inw = realloc(r->inw, (size_t)r->inwcap * sizeof *r->inw);
    }
    if (!r->in || !r->inw)
        host_fatal("interpolation: out of memory");
    memcpy(r->in + r->nin, in, n);
    r->inw[r->ninw++] = (IInLoad){ w0, n, w1, r->nin };
    r->nin += n;
}

/* the pass's load: the recording's bytes (ISeq, above; ~0u if it has none
   for it, which reads RDRAM) */
static uint32_t i_in_load(uint32_t w0, uintptr_t w1, uint8_t *in) {
    const IRec *r = &irec[icur];
    for (int j = iq_in.first, e = iseq_end(&iq_in); j < e; j++) {
        const IInLoad *l = &r->inw[j];
        if (!iq_in.used[j] && l->w0 == w0 && l->w1 == w1) {
            iseq_take(&iq_in, j);
            memcpy(in, r->in + l->off, l->n);
            return l->n;
        }
    }
    is_in_missed++;
    return ~0u;
}

/* a TMEM load's run of bytes from the texture image (gfx_tex_bytes): kept
   in the record, or, in the pass, the record's */
static const uint8_t *i_tex_keep(const uint8_t *src, size_t n) {
    IRec *r = &irec[icur];
    if (r->ntx + n > r->txcap) {
        r->txcap = (r->ntx + n) * 2 + 65536;
        r->tx = realloc(r->tx, r->txcap);
        if (!r->tx)
            host_fatal("interpolation: out of memory");
    }
    memcpy(r->tx + r->ntx, src, n);
    r->ntx += n;
    r->txl[r->ntxl - 1].n += (uint32_t)n;
    return src;
}

static const uint8_t *i_tex_play(const uint8_t *src, size_t n) {
    if (n > i_tx_left)
        return src;
    const uint8_t *p = irec[icur].tx + i_tx_off;
    i_tx_off += n;
    i_tx_left -= n;
    return p;
}

/* a TMEM load about to be done (rdp_op): recorded, or in the pass the
   recording's (ISeq, above; one it hasn't reads RDRAM) */
static void i_tex_begin(uint32_t w0, uint32_t w1) {
    IRec *r = &irec[icur];
    uint32_t form = (uint32_t)gs.timg_siz << 16 | (uint32_t)gs.timg_w;
    if (i_mode == 1) {
        if (r->ntxl == r->txlcap) {
            r->txlcap = r->txlcap ? r->txlcap * 2 : 1024;
            r->txl = realloc(r->txl, (size_t)r->txlcap * sizeof *r->txl);
            if (!r->txl)
                host_fatal("interpolation: out of memory");
        }
        r->txl[r->ntxl++] = (ITexLoad){ w0, w1, gs.timg, form, 0, r->ntx };
        gfx_tex_bytes = i_tex_keep;
        return;
    }
    for (int j = iq_tx.first, e = iseq_end(&iq_tx); j < e; j++) {
        const ITexLoad *l = &r->txl[j];
        if (!iq_tx.used[j] && l->w0 == w0 && l->w1 == w1 && l->timg == gs.timg && l->form == form) {
            iseq_take(&iq_tx, j);
            i_tx_off = l->off;
            i_tx_left = l->n;
            gfx_tex_bytes = i_tex_play;
            is_tex_played++;
            return;
        }
    }
    is_tex_missed++;
}

static void i_tex_end(void) {
    gfx_tex_bytes = NULL;
}

/* a VTX command's load (run): recorded, or found in the record */
static void i_vtx_load(const void *src, int n) {
    IRec *r = &irec[icur];
    if (i_mode == 1) {
        if (r->nl == r->lcap) {
            r->lcap = r->lcap ? r->lcap * 2 : 1024;
            r->ld = realloc(r->ld, (size_t)r->lcap * sizeof *r->ld);
            if (!r->ld)
                host_fatal("interpolation: out of memory");
        }
        r->ld[r->nl++] = (ILoad){ src, n, r->nv, -1, 0 };
    } else if (i_mode == 2) {
        /* (found in the recording at its first vertex, i_vtx: one it
           hasn't, a list the frame culled, isn't moved) */
        i_load = -2;
        i_ld_src = src;
        i_ld_n = n;
        i_vert = 0;
    }
}

/* is the pair a's vertices and b's the same vertices, moved? (and their
   squared distance) */
static int i_near(const int32_t (*a)[4], const int32_t (*b)[4], int n, double *d) {
    double sum = 0;
    for (int k = 0; k < n; k++) {
        double dx = a[k][0] - (double)b[k][0], dy = a[k][1] - (double)b[k][1], dz = a[k][2] - (double)b[k][2];
        double wa = a[k][3], wb = b[k][3];
        double e = dx * dx + dy * dy + dz * dz, w = fabs(wa) > fabs(wb) ? fabs(wa) : fabs(wb);
        if ((wa < 0) != (wb < 0) || e > w * w / 16)
            return 0;
        sum += e;
    }
    *d = sum;
    return 1;
}

typedef struct {
    double d;
    int a, b;
} IPair;

static int i_pair_cmp(const void *x, const void *y) {
    const IPair *p = x, *q = y;
    return p->d < q->d ? -1 : p->d > q->d ? 1 : p->a != q->a ? p->a - q->a : p->b - q->b;
}

static const ILoad *i_sort_ld;
static int i_key_cmp(const void *x, const void *y) {
    const ILoad *p = &i_sort_ld[*(const int *)x], *q = &i_sort_ld[*(const int *)y];
    if (p->src != q->src)
        return (uintptr_t)p->src < (uintptr_t)q->src ? -1 : 1;
    if (p->n != q->n)
        return p->n - q->n;
    return *(const int *)x - *(const int *)y;
}

/* the frame's loads paired with the frame before's (above) */
static void i_match(IRec *c, const IRec *p) {
    int *ci = malloc(((size_t)c->nl + 1) * sizeof *ci), *pi = malloc(((size_t)p->nl + 1) * sizeof *pi);
    if (!ci || !pi)
        host_fatal("interpolation: out of memory");
    for (int i = 0; i < c->nl; i++)
        ci[i] = i;
    for (int i = 0; i < p->nl; i++)
        pi[i] = i;
    i_sort_ld = c->ld;
    qsort(ci, (size_t)c->nl, sizeof *ci, i_key_cmp);
    i_sort_ld = p->ld;
    qsort(pi, (size_t)p->nl, sizeof *pi, i_key_cmp);
    static IPair *pairs;
    static size_t pcap;
    static uint8_t *used;
    static size_t ucap;
    if (ucap < (size_t)p->nl + 1) {
        ucap = (size_t)p->nl + 1;
        used = realloc(used, ucap);
    }
    int paired = 0, refused = 0;
    for (int i = 0; i < c->nl; i++) {
        ILoad *l = &c->ld[i];
        l->match = -1;
        l->flat = 1;
        for (int k = 0; k < l->n && l->flat; k++)
            l->flat = c->vtx[l->first + k][3] == 0x10000;
    }
    int a0 = 0, b0 = 0;
    while (a0 < c->nl && b0 < p->nl) {
        const ILoad *la = &c->ld[ci[a0]], *lb = &p->ld[pi[b0]];
        if (la->src != lb->src || la->n != lb->n) {
            if ((uintptr_t)la->src < (uintptr_t)lb->src || (la->src == lb->src && la->n < lb->n))
                a0++;
            else
                b0++;
            continue;
        }
        int a1 = a0, b1 = b0;
        while (a1 < c->nl && c->ld[ci[a1]].src == la->src && c->ld[ci[a1]].n == la->n)
            a1++;
        while (b1 < p->nl && p->ld[pi[b1]].src == lb->src && p->ld[pi[b1]].n == lb->n)
            b1++;
        /* (the group: every pair that is one, nearest first; a group too
           large for that, in order) */
        size_t na = (size_t)(a1 - a0), nb = (size_t)(b1 - b0), np = 0;
        int big = na * nb > 262144;
        if (!big && pcap < na * nb) {
            pcap = na * nb;
            pairs = realloc(pairs, pcap * sizeof *pairs);
        }
        for (size_t x = 0; x < na; x++)
            for (size_t y = big ? x : 0; y < (big ? x + 1 : nb) && y < nb; y++) {
                const ILoad *qa = &c->ld[ci[a0 + x]], *qb = &p->ld[pi[b0 + y]];
                double d;
                if (qa->flat || !i_near((const int32_t (*)[4])c->vtx + qa->first, (const int32_t (*)[4])p->vtx + qb->first,
                                        qa->n, &d))
                    continue;
                if (big)
                    c->ld[ci[a0 + x]].match = pi[b0 + y];
                else
                    pairs[np++] = (IPair){ d, ci[a0 + x], pi[b0 + y] };
            }
        if (!big) {
            qsort(pairs, np, sizeof *pairs, i_pair_cmp);
            for (size_t y = 0; y < nb; y++)
                used[pi[b0 + y]] = 0;
            for (size_t k = 0; k < np; k++)
                if (c->ld[pairs[k].a].match < 0 && !used[pairs[k].b]) {
                    c->ld[pairs[k].a].match = pairs[k].b;
                    used[pairs[k].b] = 1;
                }
        }
        for (int x = a0; x < a1; x++) {
            if (c->ld[ci[x]].flat)
                continue;
            if (c->ld[ci[x]].match >= 0)
                paired++;
            else
                refused++;
        }
        a0 = a1;
        b0 = b1;
    }
    for (int i = 0; i < c->nl; i++)
        is_flat += c->ld[i].flat;
    is_loads += (unsigned long long)c->nl;
    is_frames++;
    /* (a cut: more refused than paired) */
    c->cut = refused > paired;
    if (c->cut) {
        is_cuts++;
        for (int i = 0; i < c->nl; i++)
            c->ld[i].match = -1;
    } else {
        is_paired += (unsigned long long)paired;
        is_refused += (unsigned long long)refused;
    }
    free(ci);
    free(pi);
}

/* a task's start (host_gfx_task): the frame's record, its state */
static void i_task(const void *dl) {
    i_mode = 0;
    gfx_hle_vtx_clip = NULL;
#ifdef PORT_HAVE_GL
    gl_rec = -1;
#endif
    if (!gfx_interp || !fe_hle)
        return;
    unsigned sw = port_vi_swaps();
    IRec *r = &irec[icur];
    if (!r->used || r->swaps != sw) {
        icur ^= 1;
        r = &irec[icur];
        r->used = r->ok = 1;
        r->matched = r->cut = 0;
        r->swaps = sw;
        r->nv = r->nl = r->ntask = 0;
        r->nin = 0;
        r->ninw = 0;
        r->ntx = 0;
        r->ntxl = 0;
#ifdef PORT_HAVE_GL
        gl_twin_rec_start(icur);
#endif
    }
    if (r->ntask == ITASKS) {
        r->ok = 0;
        return;
    }
    ITask *k = &r->task[r->ntask++];
    k->dl = dl;
    k->gs = gs;
    memcpy(k->tmem, gfx_tmem, sizeof k->tmem);
    memcpy(k->seg, seg, sizeof seg);
    k->rdphalf1 = rdphalf1;
    k->uc_boot = uc_boot, k->uc_text = uc_text, k->uc_data = uc_data;
    k->uc_boot_size = uc_boot_size, k->uc_text_size = uc_text_size, k->uc_data_size = uc_data_size;
    k->uc_stack_size = uc_stack_size;
    r->matched = 0;
    i_mode = 1;
    gfx_hle_vtx_clip = i_vtx;
#ifdef PORT_HAVE_GL
    gl_rec = icur;              /* (the exact path: the images as the frame finds them kept) */
#endif
}

/* An in-between image at t (0: the frame shown, 1: the one the VI shows
   next), into the twin (gfx_gl.c): 0 if there is none to make (no next
   frame yet, either frame unrecorded, or a cut) */
int host_gfx_between(double t) {
#ifdef PORT_HAVE_GL
    if (!gfx_interp || !fe_hle)
        return 0;
    uint8_t *fb = port_vi_pending();
    unsigned sw = port_vi_swaps();
    IRec *c = &irec[icur], *p = &irec[icur ^ 1];
    if (!fb || !c->used || !c->ok || !c->ntask || c->swaps != sw || !p->used || !p->ok || p->swaps + 1 != sw)
        return 0;
    if (!c->matched) {
        i_match(c, p);
        c->matched = 1;
        is_tex_loads += (unsigned long long)c->ntxl;
        is_tex_bytes += c->ntx;
        if (c->ntx > is_tex_max)
            is_tex_max = c->ntx;
    }
    if (c->cut)
        return 0;
    /* (as the frame left them, put back after) */
    static ITask end;
    end.gs = gs;
    memcpy(end.tmem, gfx_tmem, sizeof end.tmem);
    memcpy(end.seg, seg, sizeof seg);
    end.rdphalf1 = rdphalf1;
    int dl_was = dl_on, cs_was = host_census_on, fbw_was = host_fbw_on, fs_was = full_sync;
    FILE *xr_was = xr_cmds;
    dl_on = host_census_on = host_fbw_on = 0;
    xr_cmds = NULL;
    const uint8_t *ub = uc_boot, *ut = uc_text, *ud = uc_data;
    uint32_t ubs = uc_boot_size, uts = uc_text_size, uds = uc_data_size, uss = uc_stack_size;
    gl_twin_begin(fb, icur);
    i_twin = 1;
    i_mode = 2;
    i_t = t;
    i_load = -1;
    iseq_start(&iq_in, c->ninw);
    iseq_start(&iq_ld, c->nl);
    iseq_start(&iq_tx, c->ntxl);
    gfx_hle_vtx_clip = i_vtx;
    for (int i = 0; i < c->ntask; i++) {
        const ITask *k = &c->task[i];
        gs = k->gs;
        memcpy(gfx_tmem, k->tmem, sizeof gfx_tmem);
        gfx_tmem_gen++;
        memcpy(seg, k->seg, sizeof seg);
        rdphalf1 = k->rdphalf1;
        uc_boot = k->uc_boot, uc_text = k->uc_text, uc_data = k->uc_data;
        uc_boot_size = k->uc_boot_size, uc_text_size = k->uc_text_size, uc_data_size = k->uc_data_size;
        uc_stack_size = k->uc_stack_size;
        rdp_pos = 0;
        gl_twin_task();
        uc_begin();
        run((const Cmd *)k->dl);
    }
    gl_twin_end();
    gfx_hle_vtx_clip = NULL;
    i_mode = 0;
    i_twin = 0;
    gs = end.gs;
    memcpy(gfx_tmem, end.tmem, sizeof gfx_tmem);
    gfx_tmem_gen++;
    memcpy(seg, end.seg, sizeof seg);
    rdphalf1 = end.rdphalf1;
    uc_boot = ub, uc_text = ut, uc_data = ud;
    uc_boot_size = ubs, uc_text_size = uts, uc_data_size = uds, uc_stack_size = uss;
    rdp_pos = 0;
    dl_on = dl_was;
    host_census_on = cs_was;
    host_fbw_on = fbw_was;
    full_sync = fs_was;
    xr_cmds = xr_was;
    /* (the exact path: the VI's picture of the twin, with the gamma
       dither's noise of the retrace that will show the frame: the next
       one in PORT_INTERP_SHOT, before the VI moves to it; the one after,
       between the retraces) */
    if (gl_twin_exact() && !host_vi_twin(host_vi_count + (i_shooting ? 1 : 2)))
        return 0;
    is_passes++;
    return 1;
#else
    (void)t;
    return 0;
#endif
}

void host_gfx_interp_report(void) {
    if (!gfx_interp)
        return;
    host_log("interpolation: %llu in-between images; %llu frames paired (%llu cuts), %llu vertex loads: "
             "%llu moved, %llu 2D, %llu too far, %llu with no candidate (or in a cut)\n",
             is_passes, is_frames, is_cuts, is_loads, is_paired, is_flat, is_refused,
             is_loads - is_paired - is_flat - is_refused);
    host_log("interpolation: in the passes, %llu VTX commands not the recording's (not moved), %llu matrix, movemem "
             "and VTX loads from RDRAM (not the recording's)\n", is_vtx_missed, is_in_missed);
    if (is_frames)
        host_log("interpolation: TMEM loads kept: %llu (%.1f a frame), %.1f KiB a frame (at most %.1f; with the "
                 "buffers, %.1f KiB); in the passes %llu from the record, %llu from RDRAM\n",
                 is_tex_loads, (double)is_tex_loads / is_frames, is_tex_bytes / 1024.0 / is_frames,
                 is_tex_max / 1024.0, (irec[0].txcap + irec[1].txcap) / 1024.0, is_tex_played, is_tex_missed);
}

/* PORT_INTERP_SHOT=N[,N...]:PREFIX: at retrace N (before the VI moves to
   the next frame), PREFIX_N_0.ppm the frame shown, _1.ppm the next, and
   _25, _50, _75 the in-between images at t = 1/4, 1/2, 3/4 (scaled, as
   PORT_GL_HI_DUMP; for review, headless) */
static void i_shot(void) {
#ifdef PORT_HAVE_GL
    static int init;
    static const char *list, *path;
    if (!init) {
        init = 1;
        const char *e = getenv("PORT_INTERP_SHOT");
        if (e && strchr(e, ':')) {
            list = e;
            path = strchr(e, ':') + 1;
        }
    }
    if (!list || !gfx_interp)
        return;
    int hit = 0;
    for (const char *q = list; q < path;) {
        char *end;
        unsigned long n = strtoul(q, &end, 10);
        if (end == q)
            break;
        hit |= n == host_vi_count;
        if (*end != ',')
            break;
        q = end + 1;
    }
    if (!hit)
        return;
    char name[1100];
    static const int ts[5] = { 0, 25, 50, 75, 100 };
    for (int k = 0; k < 5; k++) {
        snprintf(name, sizeof name, "%s_%u_%d.ppm", path, host_vi_count, ts[k]);
        i_shooting = 1;
        int made = host_gfx_between(ts[k] / 100.0);
        i_shooting = 0;
        if (made)
            gl_twin_shot(name);
        else
            host_log("PORT_INTERP_SHOT: no in-between image at retrace %u\n", host_vi_count);
    }
#endif
}

/* ---- the task and the renderer ------------------------------------------------------------------ */

/* --renderer: a front end (the microcode, or "hle-") and a back end;
   gl and gl-fast are the HLE front end's */
static const GfxBackend *const backends[] = {
    &gfx_soft,
#ifdef PORT_HAVE_GL
    &gfx_gl,
    &gfx_gl_fast,
#endif
};

int host_gfx_gl(void) {
#ifdef PORT_HAVE_GL
    return be == &gfx_gl || be == &gfx_gl_fast;
#else
    return 0;
#endif
}

int host_gfx_renderer(const char *name) {
    int hle = !strcmp(name, "hle-sw") || !strcmp(name, "gl") || !strcmp(name, "gl-fast");
    if (!strcmp(name, "hle-sw"))
        name = "soft";
    for (size_t i = 0; i < sizeof backends / sizeof backends[0]; i++)
        if (!strcmp(name, backends[i]->name)) {
            be = backends[i];
            fe_hle = hle;
            return 1;
        }
    return 0;
}

static int gfx_auto;                    /* the renderer the policy's, not --renderer's */

double host_gfx_aspect;
int host_gfx_win_w, host_gfx_win_h;

int host_gfx_fast(void) {
#ifdef PORT_HAVE_GL
    return be == &gfx_gl_fast;
#else
    return 0;
#endif
}

void host_gfx_policy(int enhanced) {
#ifdef PORT_HAVE_GL
    host_gfx_renderer(enhanced ? "gl-fast" : "gl");
    gfx_auto = 1;
#else
    (void)enhanced;
#endif
}

#ifdef __EMSCRIPTEN__
/* (the page) WebGL 2 has the approximate path scaled only: ES 3.0 has no
   texture barriers or framebuffer fetch (the exact gl), and no
   multisampled textures or storage buffers (gl-fast at 1x); else soft.
   So is a browser without WebGL 2, or whose WebGL 2 is drawn by the CPU
   (SwiftShader, llvmpipe: Chromium's SwiftShader stops its GPU process in
   gl-fast's first frames, and would be slower than soft anyway;
   PORT_WEBGL_SOFTWARE=1 tries it all the same) */
void host_gfx_webgl(void) {
#ifdef PORT_HAVE_GL
    if (be != &gfx_gl && be != &gfx_gl_fast)
        return;
    if (host_gfx_scale <= 1 || be == &gfx_gl) {
        host_log("gfx: WebGL 2 has gl-fast scaled only (--scale 2 or more): the soft renderer\n");
        host_gfx_renderer("soft");
        host_gfx_scale = 1;
        return;
    }
    /* (a canvas of its own, asked what draws: 0 no WebGL 2, 1 the CPU, 2 a GPU) */
    int k = EM_ASM_INT({
        var g = document.createElement('canvas').getContext('webgl2');
        if (!g)
            return 0;
        var e = g.getExtension('WEBGL_debug_renderer_info');
        var r = String(g.getParameter(e ? e.UNMASKED_RENDERER_WEBGL : g.RENDERER));
        var l = g.getExtension('WEBGL_lose_context');
        if (l)
            l.loseContext();
        console.log('gfx: WebGL 2: ' + r);
        return /swiftshader|llvmpipe|softpipe|software/i.test(r) ? 1 : 2;
    });
    const char *e = getenv("PORT_WEBGL_SOFTWARE");
    if (k == 2 || (k == 1 && e && *e == '1'))
        return;
    host_log("gfx: %s: the soft renderer\n", k ? "WebGL 2 drawn by the CPU" : "no WebGL 2");
    host_gfx_renderer("soft");
    host_gfx_scale = 1;
#endif
}
#endif

void host_gfx_init(void) {
#ifdef PORT_HAVE_GL
    /* (the policy's OpenGL renderer without OpenGL, the window's or EGL's:
       soft, which needs neither) */
    if (gfx_auto && host_gfx_gl() && !gfx_gl_available()) {
        host_log("gfx: no OpenGL: the soft renderer\n");
        host_gfx_renderer("soft");
        host_gfx_scale = 1;
    }
    if (host_gfx_gl() || gfx_auto)
        host_log("gfx: the %s renderer%s\n", be->name, be == &gfx_gl_fast && host_gfx_scale > 1 ? ", scaled" : "");
#endif
    const char *e = getenv("PORT_HLE_CHECK");
    hle_check = !fe_hle && e && *e && *e != '0';
    if (hle_check)
        atexit(hc_report);
    be->init();
    /* (interpolation: gl's and gl-fast's, scaled or with the fragment lists; docs/PORT.md "Interpolation") */
#ifdef PORT_HAVE_GL
    if (gfx_interp && !((be == &gfx_gl_fast || be == &gfx_gl) && gl_twin_ok())) {
        host_log("interpolation: off (it is gl's and gl-fast's, scaled or with the fragment lists)\n");
        gfx_interp = 0;
    }
#else
    gfx_interp = 0;
#endif
    host_census_init();
    host_fbw_init();
}

void host_gfx_sync(void) {
    if (be->sync)
        be->sync(NULL, 0);
}

void host_gfx_sync_range(const void *p, size_t n) {
    if (be->sync)
        be->sync(p, n);
}

void host_gfx_retrace(void) {
    i_shot();
    if (be->retrace)
        be->retrace();
}

/* the graphics tasks not drawn: PORT_NO_DRAW=1 (-1: not read yet), or the
   netplay harness's choice */
int host_gfx_no_draw = -1;

int host_gfx_task(const void *dl, uint32_t size) {
    if (host_gfx_no_draw < 0) {
        const char *e = getenv("PORT_NO_DRAW");
        host_gfx_no_draw = e && *e && *e != '0';
    }
    if (host_verbose > 1)
        host_log("gfx task %p at retrace %u\n", dl, host_vi_count);
    dl_init();
    (void)size;
    if (host_gfx_no_draw)   /* (debugging: the game's logic alone) */
        return 1;
    if (host_fbw_on)
        host_fbw_task(1);
    full_sync = 0;
    if (!gs.sc_xl) {
        gs.sc_xl = 320 << 2;
        gs.sc_yl = 240 << 2;
    }
    xr_begin(dl);
    rdp_pos = 0;
    i_task(dl);
    uc_begin();
    run((const Cmd *)dl);
    i_mode = 0;
    gfx_hle_vtx_clip = NULL;
#ifdef PORT_HAVE_GL
    gl_rec = -1;
#endif
    if (be->task_end)
        be->task_end();
    gs.noise_task++;
    xr_end();
    xr_task++;
    if (host_fbw_on) {
        host_gfx_sync();
        host_fbw_task(0);
    }
    if (dl_on)
        fflush(dl_out);
    return full_sync;
}

/* The NMI (main.c): the RSP's and the RDP's state as at the power-on, and
   RDRAM's hidden bits below `clean` (what IPL3 writes again, port/src/
   reset.c) as at startup; the rest of RDRAM keeps its hidden bits, as it
   keeps its bytes. */
void host_gfx_reset(uint32_t clean) {
    gfx_rdp_reset();
    be->reset(clean);
    memset(seg, 0, sizeof seg);
    rdphalf1 = 0;
    full_sync = 0;
    memset(rdp_raw, 0, sizeof rdp_raw);
    memset(tile_raw, 0, sizeof tile_raw);
    uc_boot = uc_text = uc_data = NULL;
    uc_boot_size = uc_text_size = uc_data_size = uc_stack_size = 0;
    memset(rdp_buf, 0, sizeof rdp_buf);
    rdp_pos = rdp_n = 0;
    memset(uc_stack, 0, sizeof uc_stack);
    uc_ok = 0;
    dl_depth = 0;
    cur_cmd = NULL;
    rsp_reset();
    irec[0].used = irec[1].used = 0;
}
