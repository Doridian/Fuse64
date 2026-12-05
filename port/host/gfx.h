/*
 * The renderer's parts (docs/PORT.md, "Graphics"):
 *
 *   gfx.c       the graphics task: the display list's flow, the game's
 *               microcode on the RSP interpreter (rsp.c) for the rest, and
 *               the RDP commands it sends, which change the RDP's state
 *               (gfx_rdp.c) or draw (the back end); the debugging outputs
 *               (PORT_DUMP_DL, PORT_GFX_REF, PORT_GFX_CENSUS, PORT_FB_WATCH)
 *   gfx_rdp.c   the RDP's state and its decoding: the state commands, the
 *               tiles, TMEM and its loads, the texel formats, the
 *               combiner's selectors.  What a back end draws with: the
 *               software one samples and combines from it, a GPU one would
 *               make its shaders and textures of it.
 *   gfx_hle.c   the HLE front end (--renderer hle-sw): the microcode's
 *               commands decoded in C, to the same RDP commands
 *   gfx_soft.c  the software back end (--renderer soft): the RDP's
 *               rasterizer as it computes, exact (triangles from their
 *               coefficients, rectangles, the pixel pipeline, coverage and
 *               RDRAM's hidden bits, the z-buffer), into the game's images
 *   gfx_gl.c    the OpenGL back end (--renderer gl): the same commands
 *               drawn by the GPU into a copy of the color image, read
 *               back into it at the task's end
 *
 * The task draws through a back end (GfxBackend), which --renderer picks;
 * a primitive is drawn with the state gs holds when it comes.
 */
#ifndef GFX_H
#define GFX_H

#include <stddef.h>
#include <stdint.h>

/* ---- the RDP's state (gfx_rdp.c) ------------------------------------------------------ */

typedef struct {
    int fmt, siz, line, tmem, pal;
    int cms, cmt, masks, maskt, shifts, shiftt;
    int sl, tl, sh, th;         /* the tile's bounds, 10.2 */
} GfxTile;

typedef struct {
    uint32_t om_h, om_l;                /* the other modes, high and low words */
    int tex_tile;                       /* the primitive's tile (the back end sets it) */
    uint8_t *cimg;
    int cimg_fmt, cimg_siz, cimg_w;
    uint8_t *zimg;
    uint8_t *timg;
    int timg_fmt, timg_siz, timg_w;
    GfxTile tile[8];
    uint64_t combine;
    uint8_t env[4], prim[4], blend[4], fog[4];
    uint32_t fill;
    float prim_lod;
    uint32_t prim_z, prim_dz;           /* (z18, and dz) */
    int sc_xh, sc_yh, sc_xl, sc_yl;     /* the scissor, 10.2 */
    uint32_t noise_task;                /* the tasks drawn since the power-on (the noise's seed) */
} GfxRdpState;

extern GfxRdpState gs;
/* the SetColorImage commands seen since the start (gfx_rdp.c; widescreen's
   HUD at the sides tells the frame's overlay by them) */
extern unsigned gfx_rdp_cimg_sets;

/* The noise (the combiner's NOISE input, the dither's noise, the alpha
   compare's random threshold): the N64's sequence is unknown, so it is a
   function of the pixel and the task, which a back end that draws pixels in
   any order (the GPU's) computes the same: a pixel's generator starts from
   this hash of its x, y and gs.noise_task, and each use takes its next value
   (xorshift32, its low 8 bits), in the RDP's order (the combiner, the color
   dither, the alpha dither, the alpha compare).  gfx_gl.c's shader has the
   same in GLSL. */
static inline uint32_t gfx_noise_start(int x, int y, uint32_t task) {
    uint32_t h = (uint32_t)x * 0x9E3779B1u ^ (uint32_t)y * 0x85EBCA77u ^ task * 0xC2B2AE3Du;
    h ^= h >> 16;
    h *= 0x7FEB352Du;
    h ^= h >> 15;
    h *= 0x846CA68Bu;
    h ^= h >> 16;
    return h | 1;
}
extern uint8_t gfx_tmem[4096];
extern uint32_t gfx_tmem_gen;           /* bumped by every TMEM load */
/* (interpolation, gfx.c) where a TMEM load's n bytes at src in the texture
   image come from, each run of them in the order the load reads them (a
   LOADTILE's a run a line): NULL, or what it returns, src itself or the
   bytes the frame's own pass read there */
extern const uint8_t *(*gfx_tex_bytes)(const uint8_t *src, size_t n);

/* an RDP command that sets state or loads TMEM (the scissor, primitive
   depth, other modes, the loads, tiles, fill and constant colors, the
   combiner, the images; others are ignored), img the image command's
   address resolved */
void gfx_rdp_set(uint32_t w0, uint32_t w1, uint8_t *img);
void gfx_rdp_reset(void);               /* the NMI: the state as at the power-on */

/* a texel of the tile (0..255 a channel), at s and t relative to the
   tile's first texel, clamped and masked (gfx_tmask) */
void gfx_texel(const GfxTile *t, int s, int tt, int *o);

/* the mask and mirror, on a texel coordinate */
static inline int gfx_tmask(int c, int cm, int mask) {
    if (!mask)
        return c;
    int m = (1 << mask) - 1;
    if ((cm & 1) && ((c >> mask) & 1))
        return ~c & m;
    return c & m;
}

/* the combiner's inputs, as slots: a colour each (RGBA, 0..255, ONE 256);
   an alpha input is a slot's component 3.  A colour selector a, b, c or d
   up to 5 is its slot */
enum {
    CC_COMB, CC_TEX0, CC_TEX1, CC_PRIM, CC_SHADE, CC_ENV, CC_ONE, CC_ZERO, CC_NOISE,
    CC_COMB_A, CC_TEX0_A, CC_TEX1_A, CC_PRIM_A, CC_SHADE_A, CC_ENV_A, CC_LOD, CC_PRIM_LOD, CC_N
};

/* the combiner's selectors decoded (gfx_cc_decode, from gs.combine and the
   cycle type): per cycle, the colour's a, b, c, d and the alpha's (slots),
   and which inputs the combine reads */
typedef struct {
    uint64_t combine;
    uint32_t cyc;
    int8_t col[2][4], alp[2][4];
    int tex0, tex1, noise;
} GfxCombiner;

extern GfxCombiner gfx_cc;
void gfx_cc_decode(void);               /* (does nothing when they haven't changed) */

/* ---- the back ends ------------------------------------------------------------------------ */

/* What the task calls to draw: the RDP's primitives, as their commands'
   words, with gs's state.  A GPU back end will add what it needs. */
typedef struct {
    const char *name;                   /* --renderer's */
    void (*init)(void);                 /* once, at the start */
    void (*reset)(uint32_t clean);      /* the NMI: as at the power-on (RDRAM's below clean) */
    void (*tri)(const uint32_t *w);     /* a triangle command (8 to 44 words) */
    void (*fill_rect)(uint32_t w0, uint32_t w1);
    void (*tex_rect)(uint32_t w0, uint32_t w1, uint32_t h1, uint32_t h2, int flip);   /* h1 h2: s t, steps */
    /* (may be NULL) a task's end; a TMEM load from gs.timg about to be done */
    void (*task_end)(void);
    void (*texture_source)(const uint8_t *timg);
    /* (may be NULL) RDRAM made what the RDP left there, for what reads it
       outside the tasks (host_gfx_sync: n bytes at p, or with p NULL all of
       it); a retrace (host_gfx_retrace) */
    void (*sync)(const uint8_t *p, size_t n);
    void (*retrace)(void);
} GfxBackend;

extern const GfxBackend gfx_soft;       /* gfx_soft.c */
#ifdef PORT_HAVE_GL
extern const GfxBackend gfx_gl;         /* gfx_gl.c */
extern const GfxBackend gfx_gl_fast;    /* gfx_gl.c and gfx_glfast.c */
int gfx_gl_available(void);             /* an OpenGL context: the window's, or EGL's */
#endif
/* The VI's picture as vi.c works it out from the registers (vi.c's make):
   w by h pixels (640 by 240 or 288), black unless shown; the image's lines
   from img_base (halfwords in RDRAM), img_w apart; the picture's pixels
   x_lo to x_hi of vres lines, at h_start and v_start, from the columns and
   lines x_start + x * x_add and y_start + y * y_add (10 bits of fraction);
   the filters' switches; the gamma dither's retrace. */
typedef struct {
    int shown, w, h;
    int gamma, gamma_dither, divot, dither_filter, aa_on, lerping;
    int h_start, v_start, vres, x_lo, x_hi, col_s0, col_s1;
    uint32_t x_start, x_add, y_start, y_add, img_base, img_w, seed;
} ViSetup;

#ifdef PORT_HAVE_GL
/* gfx_gl.c: the VI's picture made by the GPU from its copy of the color
   image, exactly as vi.c's (0 if it can't: the image isn't the GPU's, or
   the picture reads past it); read back (XRGB, *w by *h); or vi.c's
   uploaded instead; shown in the window's drawable, dw by dh, at 4:3 */
int gfx_gl_vi_make(const ViSetup *v, int read);
int gfx_gl_vi_current(void);
void gfx_gl_vi_read(uint32_t *out, int *w, int *h);
void gfx_gl_vi_upload(const uint32_t *px, int w, int h);
void gfx_gl_vi_present(int dw, int dh);
/* the port's own pictures (netscreen.c's, through video.c): px (XRGB, w
   by h) to the drawable's x, y (from the top left) at ow by oh (clear: the
   drawable black first); the drawable read back (XRGB, from the top) */
void gfx_gl_picture(const uint32_t *px, int w, int h, int x, int y, int ow, int oh, int dw, int dh, int clear);
void gfx_gl_window_read(uint32_t *out, int dw, int dh);
/* interpolation's in-between images (docs/PORT.md, "Interpolation"):
   whether the renderer can make them (gl-fast scaled, or the exact gl);
   an in-between pass of the frame recorded as rec begun (what is drawn
   to the color image fb goes to the twin, an image of its own, the rest
   is dropped), a task of it begun, and ended (the twin resolved); the
   twin shown in the window's drawable, written as a PPM */
int gl_twin_ok(void);
int gl_twin_exact(void);                /* (the twin the exact path's: gl, and gl-fast's fragment lists) */
void gl_twin_begin(uint8_t *fb, int rec);
void gl_twin_task(void);
void gl_twin_end(void);
void gl_twin_present(int dw, int dh);
void gl_twin_shot(const char *name);
/* (the exact path's twin, gl_twin_exact) the frame being recorded (gfx.c's record, 0 or 1; -1: none), whose
   images are kept as the frame finds them (the pass rec's twins start
   from them: gl_twin_begin); a frame's record begun; the twin's picture
   made with the VI's registers v (0: the VI doesn't read the GPU's) */
extern int gl_rec;
void gl_twin_rec_start(int rec);
int gfx_gl_vi_twin(const ViSetup *v);
#endif

/* gfx_soft.c: a 16-bit color pixel's coverage (0..7: its low bit and
   RDRAM's hidden bits), read and written as the RDP does (the OpenGL back
   end's copy of the color image) */
int gfx_soft_cvg(const uint8_t *p);
void gfx_soft_set_cvg(uint8_t *p, int cvg);
/* the hidden bits' byte of the halfword at p (HB_CLEAN or its two bits);
   an image's are consecutive */
uint8_t *gfx_soft_hb(const uint8_t *p);

/* ---- the HLE front end (gfx_hle.c) ------------------------------------------------------------ */

/* The microcode's DMEM as the HLE keeps it (big-endian, the microcode's
   addresses: CULLDL and BRANCH_Z read the vertices there) */
extern uint8_t gfx_hle_dmem[4096];
/* where its RDP commands go (whole commands: 2, 4 or 8 to 44 words) */
extern void (*gfx_hle_out)(const uint32_t *w, int n);
/* widescreen (gl-fast scaled: docs/PORT.md, "Widescreen"): the columns
   the picture has each side of the game's 320, which the clip flags (the
   trivial reject, the guard band's clipping, CULLDL) widen x's planes by
   (0: the microcode's, 4:3); and whether the triangle being sent has the
   same w at its three vertices (an orthographic projection's: the 2D) */
extern int gfx_hle_wide;
extern int gfx_hle_tri_flat_w;
extern void (*gfx_hle_vtx_persp)(void);
/* interpolation (gfx.c; docs/PORT.md, "Interpolation"): called with each
   vertex's clip coordinates (s15.16: x y z w) as VTX makes them, in the
   command's order, before the rest of the vertex is made from them; it
   may change them (NULL: not called) */
extern void (*gfx_hle_vtx_clip)(int32_t *c);
/* a task's start: the microcode's data (as DMEM has it at the boot), the
   matrix stack's address and size (the task's) */
void gfx_hle_begin(const uint8_t *data, uint32_t data_size, uint32_t dram_stack, uint32_t dram_stack_size);
/* a command (MTX, MOVEMEM, VTX, TRI1, TRI2, MODIFYVTX, the geometry and
   other modes, TEXTURE, MOVEWORD, POPMTX; others do nothing), `in` what
   it loads in the N64's order (uc_load) */
void gfx_hle_cmd(uint32_t w0, uint32_t w1, const uint8_t *in);

#endif
