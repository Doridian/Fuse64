/*
 * The OpenGL back end's approximate path (--renderer gl-fast; docs/PORT.md,
 * "The approximate path"), beside gfx_gl.c's exact one: the RDP's
 * primitives drawn as DozerEncore's gfx_gl.c draws them (AGPL-3.0-or-later,
 * as this port; NOTICES.md), with the GPU's own rasterizer, depth test and
 * blending, and no per-pixel emulation of the RDP's memory.  The base the
 * enhancements (scaling, widescreen, interpolation) are to be built on.
 *
 * At 1x with OpenGL 4.3 (gl_list) each pixel's fragments are kept instead,
 * as records in a list for each pixel, and replayed at the flush's end
 * through gfx_gl.c's memory stage (rdp_mem), in the commands' order: the
 * fragment lists, below; the RDP's pixels exactly.  What follows is the
 * multisampled path: scaled, or without OpenGL 4.3 (PORT_GL_LIST=0).
 *
 * It shares gfx_gl.c's images (the color image a texture, read back where
 * something reads RDRAM; the z image a depth texture here), its texture
 * cache, its draw state (the uniforms) and its VI.  What it does instead:
 *
 * - A triangle command becomes the polygon its edges bound (the major
 *   edge against the middle and low ones: a triangle, or a rectangle's
 *   quad), its vertices where the edges cross the top, middle and bottom
 *   lines, a sixteenth of a pixel down and right (the driver's eight
 *   samples are at odd sixteenths, each column and row once, so an edge
 *   covers as many of them as of the RDP's at quarters).  Each vertex
 *   carries the attributes' planes (shade, s t w, z) evaluated there,
 *   which the GPU interpolates linearly in the screen as the RDP steps
 *   them (a pixel's at its corner).  Fill and copy rectangles are quads
 *   over their whole pixels.
 * - The images are drawn multisampled (8 samples; PORT_GL_MSAA), the
 *   color image with a second attachment: each sample's primitive (a
 *   number) and flags (whether it drew over, the coverage it wrote).  At a
 *   flush's end the color image is resolved into its texture as the RDP
 *   would have left it (glf_resolve: a pixel inside one surface the
 *   samples' average and the coverage written, one on a silhouette the
 *   front primitive's color and its samples' count less one, which the
 *   VI's filter then blends as it does the RDP's), and the depth blitted.
 * - The fragment shader is the exact one's pixel without the edges and the
 *   memory: the perspective divide with the RDP's table, the tile's
 *   clamp, mask, mirror and three-point filter (texelFetch from gfx_gl.c's
 *   decoded tiles), the combiner, the dither, alpha compare, coverage times
 *   alpha, the noise, in integers as the RDP; the coverage is the samples'
 *   (full, for the shader) and the memory's taken as full (7).  Scaled, no
 *   color dither and the color whole, the noise by the scaled pixel (the
 *   readers' 1x image dithered when it is reduced: glf_reduce; docs/PORT.md,
 *   "No dither when scaled").  CVG_DST's
 *   clamp writes cvg - 1, zap 7; save and wrap keep the memory's (the
 *   samples' primitives masked: a full primitive's wrap gives the
 *   memory's back).
 * - The blender's cycle that reads the memory is the GL blend: the shader
 *   gives the sum's other terms premultiplied (with the dither's rounding)
 *   and the memory's weight as the color's alpha (ONE, SRC_ALPHA),
 *   FORCE_BL's weights over 32 or the divided ones.  A FORCE_BL triangle
 *   blends a pixel whatever its coverage, so it is drawn over its pixels'
 *   box, the shader taking their coverage from the RDP's edges (as the
 *   exact shader) and writing every sample of a pixel it touches.
 *   (Not multisampled: dual-source blending, the coverage from the edges
 *   where GL draws a pixel, written as the color's alpha.)
 * - The z image is a depth texture (DEPTH_COMPONENT32F: the 18-bit depth
 *   over 0x3FFFF, uncompressed), cleared by its fill rectangle; Z_CMP is
 *   the depth test (LEQUAL; LESS for ZMODE_XLU; ZMODE_DEC LEQUAL against
 *   the depth less the primitive's slope, written by the shader), Z_UPD
 *   the depth mask, primitive depth the vertices'; depth clamping, no
 *   clipping.  The z image read back is the depth squeezed as the RDP
 *   keeps it, without the slope bits.
 * - Primitives are drawn in the commands' order, a draw for each run of
 *   one draw state (the uniforms, the textures, the GL state); none reads
 *   another's pixels, so there are no layers or barriers.
 */
#ifdef PORT_HAVE_GL

#ifdef __EMSCRIPTEN__
#include <emscripten/html5.h>
#else
#include <epoxy/gl.h>
#endif
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>

#include "gfx.h"
#include "gfx_gl_int.h"
#include "host.h"

/* a vertex: GL's pixels (the image's line 0 at y 0), the depth (0 to 1),
   the decal's slack (depth units); the shade (0 to 255); s, t and w as the
   RDP's integers (its s15.16 coefficients' integer parts), whether the
   command has them */
typedef struct {
    float x, y, z, dz;
    float c[4];
    float s, t, w, tex;
    int32_t e[3][4];            /* the RDP's edges (the coverage), as the exact shader's v_e0-v_e2 */
    uint32_t seq;               /* the primitive's number (multisampled: the resolve's coverage) */
    uint32_t st, pad[2];        /* (the fragment lists: its draw state's number in the flush) */
    int32_t a[8][4];            /* the attributes' coefficients (start, x, e, y: the RDP's at the pixel) */
} FVtx;

/* a draw state: gfx_gl.c's uniforms and textures, and the GL state */
typedef struct {
    int32_t st[S_N][4];
    GLuint tex[2];
    int blend, akeep, cmask, amask, depth, dfunc, dmask, fragz;
    int sc[4];                  /* the scissor, pixels: x y w h */
} FState;

typedef struct {
    int first, count, state;
} Run;

static GLuint prog[2], vao, vbo;        /* prog[1]: writes gl_FragDepth (decals, the z image's clear) */
static GLint u_st[2];
static FVtx *vb;
static int nv, vcap;
static Run *runs;
static int nruns, rcap;
static FState *fst;
static int nfst, fcap;
static uint64_t last_hash;
static int have_hash;
static unsigned long long st_draws, st_flushes, st_verts;
static uint32_t seq;                    /* the primitives' numbers (the last one's) */

/* widescreen: is the scissor the frame's, over all 320 columns but a
   border of up to WIDE_EDGE each side? (then the wide image's: glf_begin; the
   game's is 8 to 311, its picture's black border) */
#define WIDE_EDGE 16
static int wide_scissor(void) { return gs.sc_xh <= WIDE_EDGE << 2 && gs.sc_xl >= (TW - WIDE_EDGE) << 2; }

/* widescreen's backdrops (docs/PORT.md, "Widescreen"): the stages' skies
   and panoramas are texture rectangles drawn before the world, as the
   full-screen pictures are.  A frame drew the world when the front end
   loaded vertices through a perspective projection (a w not 1; even if
   none of their triangles is on the screen): wb_now in the retrace wb_vi;
   the in-between pass (interpolation's twin) redraws the last frame, so it
   keeps what the frame before it left (wb_back*) and its own wb_tnow.
   The texture images of the rectangles with the frame's scissor a frame
   draws before the world are kept (wb_cand); a frame that then drew the
   world was a backdrop frame, and in the frame after it a texture
   rectangle with the frame's scissor, before the world, from one of those
   images, is a backdrop: continued into the sides (glf_tex_rect) instead
   of pillarboxed.  (A full-screen picture right after a stage draws from
   its own images: pillarboxed from its first frame.)  One over the frame
   after the world (the last boss's after-image: the frame before blended
   over this one, a texture rectangle a row pair) is neither: the sides
   keep the world (and the after-image's, glf_tex_rect). */
#define WB_IMGS 8
static unsigned wb_vi = ~0u;
static int wb_now, wb_tnow, wb_ncand, wb_nback;
static const uint8_t *wb_cand[WB_IMGS], *wb_back[WB_IMGS];
static unsigned wb_cimg, wb_tcimg;      /* (gfx_rdp_cimg_sets at the world's first vertices: the HUD's) */
static void hud_frame(void);
static void wb_frame(void) {
    if (gl_twin || wb_vi == host_vi_count)
        return;
    wb_nback = wb_now ? wb_ncand : 0;
    memcpy(wb_back, wb_cand, sizeof wb_back);
    wb_now = wb_ncand = 0;
    wb_vi = host_vi_count;
    hud_frame();
}
static int wb_world(void) {
    wb_frame();
    return gl_twin ? wb_tnow : wb_now;
}
static int wb_backdrop(void) {
    if (!gl_off || !wide_scissor() || wb_world())
        return 0;
    if (!gl_twin && wb_ncand < WB_IMGS) {
        int k = 0;
        while (k < wb_ncand && wb_cand[k] != gs.timg)
            k++;
        if (k == wb_ncand)
            wb_cand[wb_ncand++] = gs.timg;
    }
    for (int k = 0; k < wb_nback; k++)
        if (wb_back[k] == gs.timg)
            return 1;
    return 0;
}
void glf_wide_twin(void) { wb_tnow = 0; }
static void wb_persp(void) {
    if (!gl_off)
        return;
    wb_frame();
    int *now = gl_twin ? &wb_tnow : &wb_now;
    if (!*now)
        *(gl_twin ? &wb_tcimg : &wb_cimg) = gfx_rdp_cimg_sets;
    *now = 1;
}

/* widescreen's HUD at the sides (docs/PORT.md, "Widescreen"; --no-hud-sides
   off): the game draws its HUD (the battle's clock and scores, the story's
   score, gems and hearts) as small texture rectangles after the world and
   before it sets the color image again for the frame's overlay (the
   dialogue boxes, the banners, the continue screen, the after-image, the
   pause screen), in the upper half.  Such a rectangle (at most HUD_MAX
   pixels each way, its bottom above row HUD_ROWS) moves towards the side
   it is on by its group's share of gl_off: a group is the rectangles of
   this frame and the one before (hud_cur, hud_prev) that touch it, HUD_GAP
   pixels apart or less, in its rows (an icon and its digits), and its
   share is its middle's distance from x = 160 over HUD_RAMP, at most 1:
   the clock and the score go left, the gems and hearts right, the
   battle's four scores spread between them evenly-ish. */
#define HUD_MAX 32
#define HUD_ROWS 120
#define HUD_GAP 6
#define HUD_RAMP 80
#define HUD_N 64
typedef struct { int16_t x0, x1, y0, y1; } HudBox;
static HudBox hud_cur[HUD_N], hud_prev[HUD_N];
static int hud_ncur, hud_nprev;
static void hud_frame(void) {
    memcpy(hud_prev, hud_cur, sizeof hud_prev);
    hud_nprev = hud_ncur;
    hud_ncur = 0;
}
/* the columns a texture rectangle (10.2) of the HUD moves by, 0 if it isn't */
static int hud_shift(int xh, int yh, int xl, int yl, int flip) {
    if (!gl_off || !host_gfx_hud_sides || flip || !wide_scissor() || !wb_world() ||
        gfx_rdp_cimg_sets != (gl_twin ? wb_tcimg : wb_cimg))
        return 0;
    HudBox b = { (int16_t)(xh >> 2), (int16_t)((xl + 3) >> 2), (int16_t)(yh >> 2), (int16_t)((yl + 3) >> 2) };
    if (b.x1 - b.x0 > HUD_MAX || b.y1 - b.y0 > HUD_MAX || b.y1 > HUD_ROWS)
        return 0;
    if (!gl_twin && hud_ncur < HUD_N)
        hud_cur[hud_ncur++] = b;
    /* (its group: grown by the boxes that touch it until none does) */
    HudBox g = b;
    for (int more = 1; more;) {
        more = 0;
        for (int i = 0; i < hud_ncur + hud_nprev; i++) {
            const HudBox *o = i < hud_ncur ? &hud_cur[i] : &hud_prev[i - hud_ncur];
            if (o->y0 >= g.y1 || o->y1 <= g.y0 || o->x0 > g.x1 + HUD_GAP || o->x1 < g.x0 - HUD_GAP)
                continue;
            if (o->x0 < g.x0 || o->x1 > g.x1) {
                g.x0 = o->x0 < g.x0 ? o->x0 : g.x0;
                g.x1 = o->x1 > g.x1 ? o->x1 : g.x1;
                more = 1;
            }
        }
    }
    double t = ((g.x0 + g.x1) / 2.0 - TW / 2.0) / HUD_RAMP;
    t = t < -1 ? -1 : t > 1 ? 1 : t;
    return (int)lround(t * gl_off);
}

static const char *vs_src =
    "layout(location = 0) in vec4 a_pos;\n"
    "layout(location = 1) in vec4 a_col;\n"
    "layout(location = 2) in vec4 a_stw;\n"
    "layout(location = 3) in ivec4 a_e0;\n"
    "layout(location = 4) in ivec4 a_e1;\n"
    "layout(location = 5) in ivec4 a_e2;\n"
    "layout(location = 6) in uint a_seq;\n"
    "layout(location = 7) in ivec4 a_a7;\n"
    "layout(location = 8) in ivec4 a_a0;\n"
    "layout(location = 9) in ivec4 a_a1;\n"
    "layout(location = 10) in ivec4 a_a2;\n"
    "layout(location = 11) in ivec4 a_a3;\n"
    "layout(location = 12) in ivec4 a_a4;\n"
    "layout(location = 13) in ivec4 a_a5;\n"
    "layout(location = 14) in ivec4 a_a6;\n"
    "layout(location = 15) in uint a_st;\n"
    "flat out uint v_st;\n"
    "flat out ivec4 v_e0, v_e1, v_e2, v_a0, v_a1, v_a2, v_a3, v_a4, v_a5, v_a6, v_a7;\n"
    "flat out uint v_seq;\n"
    "noperspective out vec4 v_col;\n"
    "noperspective out vec4 v_stw;\n"
    "flat out float v_dz;\n"
    /* (widescreen: the columns each side of the game's 320, and half the
       images' width; else 0 and 160) */
    "uniform vec2 u_wide;\n"
    "void main() {\n"
    "    float x = u_wide.x == 0.0 ? a_pos.x / 160.0 - 1.0 : (a_pos.x + u_wide.x) / u_wide.y - 1.0;\n"
    "    gl_Position = vec4(x, a_pos.y / 120.0 - 1.0, a_pos.z * 2.0 - 1.0, 1.0);\n"
    "    v_col = a_col;\n"
    "    v_stw = a_stw;\n"
    "    v_dz = a_pos.w;\n"
    "    v_e0 = a_e0; v_e1 = a_e1; v_e2 = a_e2; v_a7 = a_a7;\n"
    "    v_a0 = a_a0; v_a1 = a_a1; v_a2 = a_a2; v_a3 = a_a3; v_a4 = a_a4; v_a5 = a_a5; v_a6 = a_a6;\n"
    "    v_seq = a_seq;\n"
    "    v_st = a_st;\n"
    "}\n";

static const char *fs_head =
    "noperspective in vec4 v_col;\n"
    "noperspective in vec4 v_stw;\n"
    "flat in float v_dz;\n"
    "flat in ivec4 v_e0, v_e1, v_e2, v_a0, v_a1, v_a2, v_a3, v_a4, v_a5, v_a6, v_a7;\n"
    "flat in uint v_seq;\n"
    "uniform vec2 u_wide;\n"
    /* (multisampled: the color and the memory's weight as its alpha, and
       the primitive's number and flags, the coverage it writes; else the
       weight as the second source's alpha) */
    "#ifdef MSAA\n"
    "layout(location = 0) out vec4 o_col;\n"
    /* (WebGL 2's renderbuffers: the color alone, MS_RB) */
    "#ifndef MS_RB\n"
    "layout(location = 1) out uvec4 o_id;\n"
    "layout(location = 2) out vec4 o_cnt;\n"
    "#endif\n"
    "uint g_fl = 0u;\nfloat g_z;\nvec4 g_cnt = vec4(1.0, 0.0, 0.0, 1.0);\n"
    "#ifdef SAMPLE_MASK\n"
    "uniform int u_map[MSAA];\n"
    "#endif\n"
    "bool g_m1 = false;\n"
    /* (the color's alpha: the memory's weight for GL's blend (ONE,
       SRC_ALPHA); else the coverage written, (cvg + 1) / 8, which a
       FORCE_BL blend weighing the memory by its coverage takes as
       DST_ALPHA) */
    "#ifdef MS_RB\n"
    "#define OUT(c, w, cv) { o_col = vec4((c).rgb, g_m1 ? (w) : float((cv) + 1) / 8.0); }\n"
    "#else\n"
    "#define OUT(c, w, cv) { o_col = vec4((c).rgb, g_m1 ? (w) : float((cv) + 1) / 8.0); o_id = uvec4(v_seq, uint(u_st[17].y) | (uint(cv) << 1) | g_fl, floatBitsToUint(g_z), 0u); o_cnt = g_cnt; }\n"
    "#endif\n"
    "#else\n"
    "layout(location = 0, index = 0) out vec4 o_col;\n"
    "layout(location = 0, index = 1) out vec4 o_f;\n"
    "#define OUT(c, w, cv) { o_col = vec4((c).rgb, float(cv) / 7.0); o_f = vec4(w); }\n"
    "#endif\n";

/* gfx_gl.c's pixel without the edges and the memory (above); the
   attributes a little up before they are truncated, as the RDP's exact
   integers (a rectangle's texels, a flat shade) come interpolated a hair
   under them */
static const char *fs_main =
    "#define EPS 0.002\n"
    "void main() {\n"
    /* (the N64's pixel: scaled, each of its SCALE x SCALE; widescreen,
       the sides' columns negative or past 319) */
    "    int X = int(gl_FragCoord.x) / SCALE - int(u_wide.x), Y = int(gl_FragCoord.y) / SCALE;\n"
    /* (the pixel the noise and the alpha dither's pattern are of: the
       N64's at 1x; scaled, the scaled image's own, so that the game's
       noise (its static, the alpha compare's random threshold) is as fine
       as the picture, not a block of SCALE x SCALE) */
    "#if SCALE > 1\n"
    "    int PX = int(gl_FragCoord.x) - int(u_wide.x) * SCALE, PY = int(gl_FragCoord.y);\n"
    "#else\n"
    "    int PX = X, PY = Y;\n"
    "#endif\n"
    "#ifdef MSAA\n"
    "    g_z = gl_FragCoord.z;\n"
    "#endif\n"
    "#ifdef SAMPLE_MASK\n"
    "    gl_SampleMask[0] = -1;\n"
    "#endif\n"
    "    int omh = u_st[0].x, l = u_st[0].y, cyc = u_st[0].z, flags = u_st[0].w;\n"
    "    nstate = noise_start(PX, PY, uint(u_st[17].x));\n"
    "#ifdef FRAG_Z\n"
    "    gl_FragDepth = max(gl_FragCoord.z - v_dz, 0.0);\n"
    "#endif\n"
    /* the z image's clear: its depth */
    "    if (cyc == 4) {\n"
    "        int c = (X & 1) != 0 ? u_st[9].w & 0xFFFF : (u_st[9].w >> 16) & 0xFFFF;\n"
    "#ifdef FRAG_Z\n"
    "        gl_FragDepth = float(z_dec(c)) / 262143.0;\n"
    "#endif\n"
    "        OUT(vec3(0.0), 0.0, 0);\n"
    "        return;\n"
    "    }\n"
    "    if (cyc == 3) {\n"
    "        int c = (X & 1) != 0 ? u_st[9].w & 0xFFFF : (u_st[9].w >> 16) & 0xFFFF;\n"
    "        OUT(vec3(((c >> 11) & 31) << 3, ((c >> 6) & 31) << 3, ((c >> 1) & 31) << 3) / 255.0, 0.0,\n"
    "            (c & 1) != 0 ? 7 : 0);\n"
    "        return;\n"
    "    }\n"
    "    if (cyc == 2) {\n"
    "        ivec4 c = sample_tile(0, int(floor(v_stw.x + EPS)), int(floor(v_stw.y + EPS)), true);\n"
    "        if ((l & 1) != 0 && c.a == 0) discard;\n"
    "        OUT(vec3((c.rgb >> 3) << 3) / 255.0, 0.0, c.a != 0 ? 7 : 0);\n"
    "        return;\n"
    "    }\n"
    /* coverage (full) and alpha */
    "    int aa = (l >> 3) & 1, cvg = 8, nsamp = 8;\n"
    "    bool ex = false;\n"
    "    ivec4 shx = ivec4(0);\n"
    "    int exs = 0, ext = 0, exw = 0;\n"
    /* (a triangle's: the pixel's coverage from the RDP's edges, as the
       exact shader's.  Multisampled, the coverage the resolve replays the
       RDP's memory with, and the samples written those the RDP's are
       mapped to (the polygon drawn a little larger: SAMPLE_MASK), so that
       primitives share a pixel's samples as they share the RDP's; a
       FORCE_BL triangle drawn over its pixels' box writes every sample of
       a pixel it touches, as the RDP blends it whatever its coverage; not
       multisampled, where GL draws it, its centre covered) */
    "    if (v_e0.w != 0 && SCALE == 1) {\n"
    "        int yl = v_e0.x, ym = v_e0.y, yh = v_e0.z;\n"
    "        bool flip = (v_e0.w & 1) != 0;\n"
    "        int xl = v_e1.x, dxldy = v_e1.y, xh = v_e1.z, dxhdy = v_e1.w, xm = v_e2.x, dxmdy = v_e2.y;\n"
    "        int ylo = max(yh, u_st[10].z), yhi = min(yl, u_st[10].w), xlo = u_st[10].x, xhi = u_st[10].y;\n"
    "        int yhb = yh & ~3;\n"
    "        int cvgm = 0;\n"
    "        for (int j = 0; j < 4; j++) {\n"
    "            int ys = Y * 4 + j;\n"
    "            int xhs = xh + (ys - yhb) * dxhdy, xms = xm + (ys - yhb) * dxmdy;\n"
    "            int xls = ys < ym ? xms : xl + (ys - ym) * dxldy;\n"
    "            xls = sxt(xls, 27);\n"
    "            xhs = sxt(xhs, 27);\n"
    "            int qh = (xhs >> 12) | ((xhs & 0xFFF) != 0 ? 1 : 0), ql = (xls >> 12) | ((xls & 0xFFF) != 0 ? 1 : 0);\n"
    "            int lx = flip ? qh : ql, rx = flip ? ql : qh;\n"
    "            bool inval = (lx >> 1) > (rx >> 1) || ys < ylo || ys >= yhi;\n"
    "            lx = clamp(lx, xlo, xhi);\n"
    "            rx = clamp(rx, xlo, xhi);\n"
    "            if (!inval) {\n"
    "                int s0 = X * 8 + ((j & 1) != 0 ? 2 : 0), s1 = s0 + 4;\n"
    "                if (s0 >= lx && s0 < rx) cvgm |= 1 << (j * 2);\n"
    "                if (s1 >= lx && s1 < rx) cvgm |= 2 << (j * 2);\n"
    "            }\n"
    "        }\n"
    "        if (cvgm == 0 || (aa == 0 && (cvgm & 1) == 0)) discard;\n"
    "        cvg = 0;\n"
    "        for (int k = 0; k < 8; k++) cvg += (cvgm >> k) & 1;\n"
    "#ifdef MSAA\n"
    /* (the RDP's z at the pixel, as the exact shader's: the resolve's
       depth test) */
    "        {\n"
    "            bool full = cvgm == 0xFF;\n"
    "            int first = 0;\n"
    "            while (((cvgm >> first) & 1) == 0) first++;\n"
    "            int yoff = first >> 1, xoff = ((first & 1) << 1) + (yoff & 1);\n"
    "            bool offset = (v_e0.w & 16) != 0;\n"
    "            int dyr = Y - (yh >> 2);\n"
    "            int xr = xh + dyr * (dxhdy << 2);\n"
    "            if (offset) xr += 3 * dxhdy;\n"
    "            int base_x = xr >> 15, xfrac = (xr >> 7) & 0xFF, dxp = X - base_x;\n"
    "            ivec4 att[8] = ivec4[8](v_a0, v_a1, v_a2, v_a3, v_a4, v_a5, v_a6, v_a7);\n"
    "            int sp[8];\n"
    "            for (int k = 0; k < 8; k++) {\n"
    "                ivec4 a = att[k];\n"
    "                int deh = a.z & ~0x1FF, dyh = a.w & ~0x1FF;\n"
    "                int diff = offset ? deh - (deh >> 2) - dyh + (dyh >> 2) : 0;\n"
    "                sp[k] = (((a.x + dyr * a.z) & ~0x1FF) + diff - xfrac * ((a.y >> 8) & ~1)) & ~0x3FF;\n"
    "            }\n"
    /* (the shade, s, t and w too, as the RDP steps them: the GPU's
       interpolation at 1x is a pixel's fraction off where they change
       fast, a texture's line) */
    "            ex = true;\n"
    "            for (int k = 0; k < 4; k++) {\n"
    "                int cc = (sp[k] + (att[k].y & ~0x1F) * dxp) >> 14;\n"
    "                int cx = sxt((att[k].y & ~0x1F) >> 14, 13), cy = sxt(att[k].w >> 14, 13);\n"
    "                shx[k] = clamp9(full ? cc >> 2 : (cc * 4 + xoff * cx + yoff * cy) >> 4);\n"
    "            }\n"
    "            exs = (sp[4] + (att[4].y & ~0x1F) * dxp) >> 16;\n"
    "            ext = (sp[5] + (att[5].y & ~0x1F) * dxp) >> 16;\n"
    "            exw = (sp[6] + (att[6].y & ~0x1F) * dxp) >> 16;\n"
    "            ivec4 a = v_a7;\n"
    "            int zc = int((uint(sp[7] + a.y * dxp) >> 10) & 0x3FFFFFu);\n"
    "            int cx7 = sxt(a.y >> 10, 22), cy7 = sxt(a.w >> 10, 22);\n"
    "            zc = full ? zc >> 3 : (zc * 4 + xoff * cx7 + yoff * cy7) >> 5;\n"
    "            int zt = (zc & 0x60000) >> 17;\n"
    "            int zz = zt == 2 ? 0x3FFFF : zt == 3 ? 0 : zc & 0x3FFFF;\n"
    "            if (((l >> 2) & 1) != 0) zz = u_st[9].y;\n"
    "            g_z = float(zz) / 262143.0;\n"
    "        }\n"
    "#endif\n"
    "#ifdef SAMPLE_MASK\n"
    "        if ((v_e0.w & 4) == 0 && aa != 0) nsamp = cvg;\n"
    "        if ((v_e0.w & 4) == 0) {\n"
    "            int m = 0;\n"
    "            for (int i = 0; i < MSAA; i++) m |= ((aa == 0 ? 1 : cvgm >> u_map[i]) & 1) << i;\n"
    "            gl_SampleMask[0] = m;\n"
    "        }\n"
    "#endif\n"
    "    }\n"
    "    ivec4 sh;\n"
    "    for (int k = 0; k < 4; k++) sh[k] = clamp9(int(floor(v_col[k] + EPS)));\n"
    "    if (ex) sh = shx;\n"
    "    ivec4 t0 = ivec4(0), t1 = ivec4(0);\n"
    "    if (v_stw.w > 0.5) {\n"
    "        int ss = int(floor(v_stw.x + EPS)), st = int(floor(v_stw.y + EPS)), sw = int(floor(v_stw.z + EPS));\n"
    "        if (ex) { ss = exs; st = ext; sw = exw; }\n"
    "        ivec2 c = ((omh >> 19) & 1) != 0 ? persp_div(ss, st, sw) : ivec2(ss, st);\n"
    "        bool point = ((omh >> 12) & 3) == 0;\n"
    "        if ((flags & 2) != 0) t0 = sample_tile(0, c.x, c.y, point);\n"
    "        if ((flags & 4) != 0) t1 = sample_tile(1, c.x, c.y, point);\n"
    "    }\n"
    /* the combiner */
    "    bool two = cyc == 1;\n"
    "    ivec4 comb = ivec4(0);\n"
    "    int a0 = 0;\n"
    "    int nz = (flags & 8) != 0 ? noise8() : 0;\n"
    "    for (int c = 0; c < (two ? 2 : 1); c++) {\n"
    "        ivec4 cs = u_st[1 + 2 * c], as = u_st[2 + 2 * c];\n"
    "        ivec4 A = slotv(cs.x, comb, t0, t1, sh, nz), B = slotv(cs.y, comb, t0, t1, sh, nz);\n"
    "        ivec4 C = slotv(cs.z, comb, t0, t1, sh, nz), D = slotv(cs.w, comb, t0, t1, sh, nz);\n"
    "        ivec4 r;\n"
    "        for (int k = 0; k < 3; k++) r[k] = ccl(((A[k] - B[k]) * C[k] + (D[k] << 8) + 0x80) >> 8);\n"
    "        int aa_ = slotv(as.x, comb, t0, t1, sh, nz).a, ab = slotv(as.y, comb, t0, t1, sh, nz).a;\n"
    "        int ac = slotv(as.z, comb, t0, t1, sh, nz).a, ad_ = slotv(as.w, comb, t0, t1, sh, nz).a;\n"
    "        r.a = ccl(((aa_ - ab) * ac + (ad_ << 8) + 0x80) >> 8);\n"
    "        if (c == 0) a0 = r.a;\n"
    "        comb = r;\n"
    "    }\n"
    /* the dither */
    "    int rgbd = (omh >> 6) & 3, ald = (omh >> 4) & 3, di = (PY & 3) * 4 + (PX & 3);\n"
    "    int cd = rgbd == 0 ? dmagic[di] : rgbd == 1 ? dbayer[di] : rgbd == 2 ? (noise8() & 7) : -1;\n"
    "    int ad;\n"
    "    if (ald == 3) ad = 0;\n"
    "    else if (ald == 2) ad = noise8() & 7;\n"
    "    else { int m = rgbd < 2 ? cd : (rgbd & 1) != 0 ? dbayer[di] : dmagic[di]; ad = ald == 1 ? ~m & 7 : m; }\n"
    /* (scaled: no color dither, and the color kept whole, not cut to 5
       bits a channel: the RDP's dither is a pattern at the N64's pixel that
       the VI's filter takes out of what it shows, and a scaled image is
       shown without the VI; the readers' 1x image is dithered and cut as
       the RDP's when it is reduced, glf_reduce) */
    "#if SCALE > 1\n"
    "    cd = -1;\n"
    "#endif\n"
    "    int x_alpha = (l >> 12) & 1, cvg_sel = (l >> 13) & 1;\n"
    "    int alpha = comb.a == 255 ? 256 : comb.a, prod = 0;\n"
    "    if (x_alpha != 0) { prod = (alpha * cvg + 4) >> 3; cvg = (prod >> 5) & 15; }\n"
    "    if (cvg_sel != 0) { alpha = x_alpha != 0 ? prod : cvg << 5; if (alpha > 255) alpha = 255; }\n"
    "    else if (((alpha += ad) & 0x100) != 0) alpha = 255;\n"
    "    int shade_a = min(sh.a + ad, 255);\n"
    "    int cmp_a = alpha;\n"
    "    if (two) {\n"
    "        cmp_a = a0 == 255 ? 256 : a0;\n"
    "        if (cvg_sel != 0) cmp_a = x_alpha != 0 ? (cmp_a * cvg + 4) >> 3 : cvg << 5;\n"
    "        else cmp_a += ad;\n"
    "        if (cmp_a > 255) cmp_a = 255;\n"
    "    }\n"
    "    if ((l & 1) != 0 && cmp_a < ((l & 2) != 0 ? noise8() : u_st[7].a)) discard;\n"
    "    if (aa != 0 && cvg == 0) discard;\n"
    /* the blender, the memory's coverage full: the cycle that reads the
       memory the GL blend (src + dst * f), the others here */
    "    int force = (l >> 14) & 1, memcvg = 7;\n"
    "    bool wrap = ((cvg + memcvg) & 8) != 0;\n"
    "    bool blend = force != 0 || (!wrap && aa != 0);\n"
    "    ivec3 outi = comb.rgb;\n"
    "    vec3 srcf = vec3(0.0);\n"
    "    float dstf = 0.0;\n"
    "    bool glb = false;\n"
    "    for (int cy = 0; cy <= (two ? 1 : 0); cy++) {\n"
    "        int hi = cy != 0 ? 0 : 2;\n"
    "        int pm = (l >> (28 + hi)) & 3, am = (l >> (24 + hi)) & 3, mm = (l >> (20 + hi)) & 3, bm = (l >> (16 + hi)) & 3;\n"
    "        int a = am == 0 ? alpha : am == 1 ? u_st[8].a : am == 2 ? shade_a : 0;\n"
    "        int b = bm == 0 ? ~a & 0xFF : bm == 1 ? memcvg << 5 : bm == 2 ? 0xFF : 0;\n"
    "        bool last = cy == (two ? 1 : 0);\n"
    "        ivec3 P = pm == 0 ? outi : pm == 1 ? ivec3(0) : pm == 2 ? u_st[7].rgb : u_st[8].rgb;\n"
    "        ivec3 M = mm == 0 ? outi : mm == 1 ? ivec3(0) : mm == 2 ? u_st[7].rgb : u_st[8].rgb;\n"
    "        int a5 = a >> 3, b5 = b >> 3;\n"
    "        if (bm == 1) { a5 &= 0x3C; b5 |= 3; }\n"
    "        if (!last) {\n"
    "            outi = ((P * a5 + M * (b5 + 1)) >> 5) & 0xFF;\n"
    "            continue;\n"
    "        }\n"
    /* (with the memory's coverage full, only FORCE_BL blends: the GL
       blend where it takes the memory; a pixel left the memory's is
       discarded) */
    "        glb = force != 0 && (pm == 1 || mm == 1);\n"
    "#ifdef MSAA\n"
    "        g_fl = (pm == 0 && mm == 1 ? 1u << 11 : 0u) | (uint(bm) << 12) | (uint((a >> 3) & 31) << 16) |\n"
    "               (a >= 255 ? 1u << 23 : 0u);\n"
    "#endif\n"
    "        float wp, wm;\n"
    "        if ((l & 0x80) != 0 && !wrap) { wp = 0.0; wm = 1.0; P = M = ivec3(0); mm = 1; }\n"
    "        else if (!blend || (am == 0 && bm == 0 && alpha >= 255)) { wp = 1.0; wm = 0.0; }\n"
    "        else if (force == 0) {\n"
    "            float d = float(a5 + b5 + 1);\n"
    "            wp = float(a5) / d; wm = float(b5 + 1) / d;\n"
    "        } else { wp = float(a5) / 32.0; wm = float(b5 + 1) / 32.0; }\n"
    "        vec3 own = (pm == 1 ? vec3(0.0) : vec3(P) * wp) + (mm == 1 ? vec3(0.0) : vec3(M) * wm);\n"
    "        float memw = (pm == 1 ? wp : 0.0) + (mm == 1 ? wm : 0.0);\n"
    "        if (glb) {\n"
    "            srcf = own;\n"
    "            dstf = memw;\n"
    "            g_m1 = !(bm == 1 && mm == 1 && pm != 1);\n"
    "        } else {\n"
    "            if (memw > 0.5) discard;\n"
    "            outi = min(ivec3(own), ivec3(255));\n"
    "        }\n"
    "    }\n"
    "    int fcvg;\n"
    "    int cvd = (l >> 8) & 3;\n"
    "    if (cvd == 0) { fcvg = blend ? cvg + memcvg : cvg - 1; fcvg = (fcvg & 8) != 0 ? 7 : fcvg & 7; }\n"
    "    else if (cvd == 1) fcvg = (cvg + memcvg) & 7;\n"
    "    else if (cvd == 2) fcvg = 7;\n"
    "    else fcvg = memcvg;\n"
    "#ifdef MSAA\n"
    /* (for the resolve's replay of the RDP's coverage: the pixel's, the
       antialiasing, CVG_DEST, COLOR_ON_CVG, the z compare and update, a
       blend GL did) */
    /* (a primitive that keeps the samples' primitives, CVG_DST wrap or
       save: not a write the resolve counts; wrap's coverage added up over
       its samples, which the resolve adds to the pixel's) */
    "    if (cvd == 1 || cvd == 3) g_cnt = vec4(0.0, cvd == 1 ? float(cvg) / float(nsamp) : 0.0, 0.0, 1.0);\n"
    "    int dze = v_dz > 0.0 ? clamp(int(round(log2(v_dz * 262143.0 / 8.0))), 0, 15) : 0;\n"
    "    g_fl |= (uint(cvg) << 4) | (uint(aa) << 8) | (uint(cvd) << 9) | ((l & 0x80) != 0 ? 1u << 14 : 0u) |\n"
    "            ((l & 0x10) != 0 ? 1u << 15 : 0u) | (uint((l >> 10) & 3) << 21) | (uint(dze) << 24) | ((l & 0x20) != 0 ? 1u << 28 : 0u) |\n"
    "            (glb ? 1u << 29 : 0u);\n"
    "#endif\n"
    "    if (glb) {\n"
    /* (the dither's rounding: the reads of the image take the top 5 bits;
       less half a unit, as the image keeps the sum rounded where the RDP
       truncates it; scaled, the sum as it is, whole) */
    "#if SCALE == 1\n"
    "        srcf += vec3(float(cd >= 0 ? 7 - cd : 0) - 0.49);\n"
    "#endif\n"
    "        OUT(min(srcf, vec3(255.0)) / 255.0, dstf, fcvg);\n"
    "        return;\n"
    "    }\n"
    "    if (cd >= 0)\n"
    "        for (int k = 0; k < 3; k++)\n"
    "            if ((outi[k] & 7) > cd) outi[k] = outi[k] > 247 ? 255 : (outi[k] & 0xF8) + 8;\n"
    "#if SCALE > 1\n"
    "    OUT(vec3(outi) / 255.0, 0.0, fcvg);\n"
    "#else\n"
    "    OUT(vec3((outi >> 3) << 3) / 255.0, 0.0, fcvg);\n"
    "#endif\n"
    "}\n";

/* an image's texture into its multisampled copy: each sample the pixel's */
static const char *up_vs_src =
    "void main() {\n"
    "    gl_Position = vec4(float((gl_VertexID & 1) * 4 - 1), float((gl_VertexID >> 1) * 4 - 1), 0.0, 1.0);\n"
    "}\n";
static const char *up_fs_src =
    "uniform sampler2D u_src;\n"
    "uniform int u_z;\n"
    "uniform uint u_seq;\n"
    "uniform int u_off;\n"
    /* (interpolation's twin: from a scaled image, as large as the target) */
    "uniform int u_hi;\n"
    "layout(location = 0) out vec4 o_col;\n"
    "#ifndef MS_RB\n"
    "layout(location = 1) out uvec4 o_id;\n"
    "layout(location = 2) out vec4 o_cnt;\n"
    "#endif\n"
    "void main() {\n"
    "    vec4 t = u_hi != 0 ? texelFetch(u_src, ivec2(gl_FragCoord.xy), 0)\n"
    "                       : texelFetch(u_src, ivec2(gl_FragCoord.xy) / SCALE - ivec2(u_off, 0), 0);\n"
    "    gl_FragDepth = u_z != 0 ? t.r : 0.0;\n"
    "    o_col = vec4(t.rgb, (floor(t.a * 7.0 + 0.5) + 1.0) / 8.0);\n"
    "#ifndef MS_RB\n"
    "    uint cv = uint(t.a * 7.0 + 0.5);\n"
    "    o_id = uvec4(u_seq, 1u | (cv << 1) | (1u << 30), 0u, 0u);\n"
    "    o_cnt = vec4(0.0);\n"
    "#endif\n"
    "}\n";
static GLuint up_prog, up_fbo, up_vao;
static GLint up_u_z, up_u_seq, up_u_off, up_u_hi;

/* the multisampled color image resolved as the RDP would have left it: the
   primitives whose samples a pixel keeps, in the order they were drawn,
   replayed as the RDP's pixel pipeline takes them over its memory (the
   color and coverage, from the oldest: the image as uploaded, or taken as
   full under the first), each with the coverage it had there (its samples
   in the pixel when drawn, whatever was drawn over them since) and its
   samples' color: antialiased, it blends with the memory where the two
   coverages don't reach 8 and it isn't in front by more than the slopes
   (the depths' tolerance here), else it is drawn over it; and the coverage
   CVG_DEST gives.  So two triangles meeting inside a surface give their
   blend and full coverage, and a silhouette's pixel the front primitive's
   color and its coverage less one, which the VI's filter then blends with
   the pixels around as it does the RDP's */
#ifndef GL_MS_RB                        /* (WebGL 2: a blit, glf_resolve) */
static const char *rs_fs_src =
    "uniform sampler2DMS u_c;\n"
    "uniform usampler2DMS u_id;\n"
    "uniform sampler2DMS u_z;\n"
    "uniform sampler2DMS u_cnt;\n"
    "uniform int u_n;\n"
    "uniform float u_tol;\n"
    "out vec4 o_col;\n"
    "void main() {\n"
    "    ivec2 p = ivec2(gl_FragCoord.xy);\n"
    /* (scaled: the samples' average, as DozerEncore's, full) */
    "#if SCALE > 1\n"
    "    vec3 a = vec3(0.0);\n"
    "    for (int i = 0; i < u_n; i++) a += texelFetch(u_c, p, i).rgb;\n"
    "    o_col = vec4(a / float(u_n), 1.0);\n"
    "    return;\n"
    "#endif\n"
    "    uint ids[8], fl[8];\n"
    "    vec3 cs[8];\n"
    "    int nv[8];\n"
    "    float dp[8];\n"
    "    int np = 0;\n"
    "    for (int i = 0; i < u_n; i++) {\n"
    "        vec3 c = texelFetch(u_c, p, i).rgb;\n"
    "        uvec4 id = texelFetch(u_id, p, i);\n"
    "        float d = (id.y & (1u << 30)) != 0u ? texelFetch(u_z, p, i).r : uintBitsToFloat(id.z);\n"
    "        int j = 0;\n"
    "        while (j < np && ids[j] != id.x) j++;\n"
    "        if (j == np) { ids[j] = id.x; fl[j] = id.y; cs[j] = vec3(0.0); nv[j] = 0; dp[j] = d; np++; }\n"
    "        cs[j] += c; nv[j]++; dp[j] = min(dp[j], d);\n"
    "    }\n"
    /* (in the order drawn: the numbers wrap) */
    "    for (int i = 1; i < np; i++)\n"
    "        for (int j = i; j > 0 && int(ids[j - 1] - ids[j]) > 0; j--) {\n"
    "            uint t = ids[j]; ids[j] = ids[j - 1]; ids[j - 1] = t;\n"
    "            t = fl[j]; fl[j] = fl[j - 1]; fl[j - 1] = t;\n"
    "            vec3 tc = cs[j]; cs[j] = cs[j - 1]; cs[j - 1] = tc;\n"
    "            int tn = nv[j]; nv[j] = nv[j - 1]; nv[j - 1] = tn;\n"
    "            float td = dp[j]; dp[j] = dp[j - 1]; dp[j - 1] = td;\n"
    "        }\n"
    /* the memory: the image as uploaded, or under the first primitive its
       color, full */
    "    vec3 mc = floor(cs[0] / float(nv[0]) * 31.875 + 0.01) * 8.0;\n"
    "    int mcv = 7, k0 = 0;\n"
    "    float mz = 1.0;\n"
    "    int mze = 0;\n"
    "    if ((fl[0] & (1u << 30)) != 0u) { mcv = int((fl[0] >> 1) & 7u); k0 = 1; }\n"
    /* the writes the samples don't show (each sample's writes counted,
       less the one it shows): drawn before the primitives they show, one
       layer for each, an opaque antialiased primitive over the samples
       written more often than that, its color the memory's */
    "    int lost[8], ml = 0;\n"
    "    float wsum = 0.0;\n"
    "    for (int i = 0; i < u_n; i++) {\n"
    "        vec2 n = texelFetch(u_cnt, p, i).rg;\n"
    "        lost[i] = max(int(n.r + 0.5) - 1, 0);\n"
    "        wsum += n.g;\n"
    "        ml = max(ml, lost[i]);\n"
    "    }\n"
    "    for (int n = 1; n <= ml && n <= 8; n++) {\n"
    "        int c = 0;\n"
    "        for (int i = 0; i < u_n; i++) c += lost[i] >= n ? 1 : 0;\n"
    "        c = c * 8 / u_n;\n"
    "        int fc = ((c + mcv) & 8) != 0 ? c - 1 : c + mcv;\n"
    "        mcv = (fc & 8) != 0 ? 7 : fc & 7;\n"
    "    }\n"
    /* (their depth unknown: the next primitive's taken as theirs) */
    "    bool mzu = ml > 0;\n"
    "    for (int k = k0; k < np; k++) {\n"
    "        uint f = fl[k];\n"
    "        vec3 P = floor(cs[k] / float(nv[k]) * 31.875 + 0.01) * 8.0;\n"
    "        int cvg = int((f >> 4) & 15u), cvd = int((f >> 9) & 3u);\n"
    "        bool aa = (f & (1u << 8)) != 0u, glb = (f & (1u << 29)) != 0u, up = (f & (1u << 30)) != 0u;\n"
    "        bool zc = (f & (1u << 15)) != 0u, zu = (f & (1u << 28)) != 0u;\n"
    "        int dze = int((f >> 24) & 15u);\n"
    "        if (up) { mc = P; mcv = int((f >> 1) & 7u); mz = dp[k]; mze = 0; continue; }\n"
    "        bool wrap = ((cvg + mcv) & 8) != 0;\n"
    "        float dzn = float(8 << max(dze, mze)) / 262143.0;\n"
    "        bool farther = !zc || mzu || dp[k] + dzn >= mz;\n"
    /* (the RDP's depth test, at the pixel: GL's at each sample let the
       samples of a primitive behind through beside a nearer one's) */
    "        if (zc && !mzu) {\n"
    "            int zm = int((f >> 21) & 3u);\n"
    "            bool front = dp[k] < mz, nearer = dp[k] - dzn <= mz, mx = mz >= 1.0;\n"
    "            bool pass = zm == 2 ? front || mx : zm == 3 ? farther && nearer && !mx : mx || (wrap ? front : nearer);\n"
    "            if (!pass) continue;\n"
    "        }\n"
    "        bool blend = glb || (aa && !wrap && farther);\n"
    "        vec3 o = P;\n"
    "        if (!glb) {\n"
    "            if ((f & (1u << 14)) != 0u && !wrap) o = mc;\n"
    "            else if (blend && (f & (1u << 11)) != 0u) {\n"
    "                int a5 = int((f >> 16) & 31u), bm = int((f >> 12) & 3u);\n"
    "                int b5 = bm == 0 ? ~a5 & 31 : bm == 1 ? mcv << 2 : bm == 2 ? 31 : 0;\n"
    "                if (bm == 1) {\n"
    "                    int s0 = zc ? clamp(dze - mze, 0, 4) : 0, s1 = zc ? clamp(mze - dze, 0, 4) : dze < 11 ? 4 : 15 - dze;\n"
    "                    a5 = (a5 >> s0) & 0x3C; b5 = (b5 >> s1) | 3;\n"
    "                }\n"
    "                if (!(bm == 0 && (f & (1u << 23)) != 0u))\n"
    "                    o = floor((P * float(a5) + mc * float(b5 + 1)) / float(a5 + b5 + 1) / 8.0 + 0.5) * 8.0;\n"
    "            }\n"
    "        }\n"
    "        int fc;\n"
    "        if (cvd == 0) { fc = blend ? cvg + mcv : cvg - 1; fc = (fc & 8) != 0 ? 7 : fc & 7; }\n"
    "        else if (cvd == 1) fc = (cvg + mcv) & 7;\n"
    "        else if (cvd == 2) fc = 7;\n"
    "        else fc = mcv;\n"
    "        mc = o; mcv = fc;\n"
    "        if (zu) { mz = dp[k]; mze = dze; mzu = false; }\n"
    "    }\n"
    /* (the wrap primitives' coverage, after: the shadows over the scene) */
    "    mcv = (mcv + int(wsum + 0.5)) & 7;\n"
    "    o_col = vec4(min(mc, vec3(248.0)) / 255.0, float(mcv) / 7.0);\n"
    "}\n";
static GLuint rs_prog;
static GLint rs_u_n;
#endif

/* The fragment lists (gl_list: at 1x, OpenGL 4.3).  Each primitive is drawn
   over the pixels its coverage may touch (the exact path's box), and
   the shader, gfx_gl.c's exact one with LIST (the RDP's edges, attributes,
   texels, combiner, dither and alpha compare: nothing the memory changes),
   keeps what the RDP's memory stage takes of the pixel (its color, alpha,
   shade alpha, coverage, z, dz, the dither's threshold; a fill or copy
   rectangle's color and coverage, the z image's fill) as a record, in a list
   for each pixel (a head image, the records linked, in a buffer).  At the
   flush's end each pixel's records are sorted by their primitives' numbers
   and replayed in the commands' order over the memory as gfx_gl.c's rdp_mem
   (the blender, the z test, the coverage, from the images: the color
   image's color and coverage, the z image's halfword and hidden bits), and
   the images written: so the pixels are the RDP's, whatever order the GPU
   drew them in, with no barriers or layers.  The records a flush may make
   are bounded by its primitives' boxes; a flush that would pass the
   buffer's room is made before the primitive. */
#define LIST_CAP (1 << 22)
static long long list_bound;            /* the records the primitives since the flush may make, at most */
#ifndef PORT_GLES
static uint32_t list_seq0;              /* the number before the flush's first primitive */
static GLuint list_prog, lres_prog, list_fbo, list_head, list_buf[3];
static GLint list_u_st, lres_u_seq0;
static size_t list_stcap;
static unsigned long long st_lrec, st_lflush;

static const char *list_head_src =
    "#version 430 core\n"
    "#define LIST 1\n"
    "flat in ivec4 v_e0, v_e1, v_e2, v_a0, v_a1, v_a2, v_a3, v_a4, v_a5, v_a6, v_a7;\n"
    "flat in uint v_seq, v_st;\n"
    "layout(std430, binding = 0) buffer Recs { uvec4 recs[]; };\n"
    "layout(std430, binding = 1) buffer Cnt { uint rcount, rcap, rover, rpad; };\n"
    "layout(binding = 0, r32ui) uniform coherent uimage2D u_head;\n"
    /* (a record: the primitive's number, the next record, then w2: the
       color, the dither's threshold + 1 << 24, the kind << 28 (0 a
       triangle's pixel, 1 a color written, 2 the z image's); w3: alpha,
       shade alpha << 8, the coverage << 16, antialiasing << 20; w4: z (the
       z image's value for its fill); w5: dz; the draw state's number) */
    "void rec_put(uint w2, uint w3, uint w4, uint w5) {\n"
    "    uint i = atomicAdd(rcount, 1u);\n"
    "    if (i >= rcap) { atomicMax(rover, 1u); return; }\n"
    "    uint nx = imageAtomicExchange(u_head, ivec2(gl_FragCoord.xy), i);\n"
    "    recs[2u * i] = uvec4(v_seq, nx, w2, w3);\n"
    "    recs[2u * i + 1u] = uvec4(w4, w5, v_st, 0u);\n"
    "}\n";

static const char *lres_head_src =
    "#version 430 core\n";

/* each pixel's records replayed (the draw states: S_MODE, S_BLEND, S_FOG and
   what they write, the color, the coverage, the z image) */
static const char *lres_src =
    "layout(std430, binding = 0) readonly buffer Recs { uvec4 recs[]; };\n"
    "layout(std430, binding = 2) readonly buffer Sts { ivec4 sts[]; };\n"
    "layout(binding = 0, r32ui) uniform readonly uimage2D u_head;\n"
    "layout(binding = 1, rgba8) uniform image2D u_col;\n"
    "layout(binding = 2, r32ui) uniform uimage2D u_z;\n"
    "uniform uint u_seq0;\n"
    "#define NONE 0xFFFFFFFFu\n"
    "#define NL 64\n"
    "void replay(uint i, inout ivec3 c, inout int cv, inout int zr) {\n"
    "    uvec4 r0 = recs[2u * i], r1 = recs[2u * i + 1u];\n"
    "    int si = int(r1.z) * 4;\n"
    "    ivec4 md = sts[si], mk = sts[si + 3];\n"
    "    uint kind = (r0.z >> 28) & 3u;\n"
    "    if (kind == 2u) { if (mk.z != 0) zr = int(r1.x); return; }\n"
    "    ivec3 rgb = ivec3(r0.z & 255u, (r0.z >> 8) & 255u, (r0.z >> 16) & 255u);\n"
    "    int cvg = int((r0.w >> 16) & 15u);\n"
    "    if (kind == 1u) { if (mk.x != 0) c = rgb; if (mk.y != 0) cv = cvg; return; }\n"
    "    ivec3 oc;\n"
    "    int ocv, oz;\n"
    "    if (!rdp_mem(md.y, md.w, md.z == 1, rgb, int(r0.w & 255u), int((r0.w >> 8) & 255u), cvg, int((r0.w >> 20) & 1u),\n"
    "                 int(r1.x), int(r1.y), int((r0.z >> 24) & 15u) - 1, sts[si + 1], sts[si + 2], ivec4(c, cv), zr,\n"
    "                 oc, ocv, oz))\n"
    "        return;\n"
    "    if (mk.x != 0) c = (oc >> 3) << 3;\n"
    "    if (mk.y != 0) cv = ocv;\n"
    "    if (mk.z != 0) zr = oz;\n"
    "}\n"
    "void main() {\n"
    "    ivec2 p = ivec2(gl_FragCoord.xy);\n"
    "    uint h = imageLoad(u_head, p).r;\n"
    "    if (h == NONE) return;\n"
    "    vec4 m = imageLoad(u_col, p);\n"
    "    ivec3 c = ivec3(m.rgb * 255.0 + 0.5);\n"
    "    int cv = int(m.a * 7.0 + 0.5), zr = int(imageLoad(u_z, p).r);\n"
    /* (by number: up to NL sorted here, more chosen a smallest at a time;
       a primitive's record once) */
    "    uint ix[NL], ky[NL];\n"
    "    int n = 0;\n"
    "    bool more = false;\n"
    "    for (uint i = h; i != NONE; i = recs[2u * i].y) {\n"
    "        if (n == NL) { more = true; break; }\n"
    "        uint k = recs[2u * i].x - u_seq0;\n"
    "        int j = n++;\n"
    "        while (j > 0 && ky[j - 1] > k) { ky[j] = ky[j - 1]; ix[j] = ix[j - 1]; j--; }\n"
    "        ky[j] = k; ix[j] = i;\n"
    "    }\n"
    "    if (!more) {\n"
    "        for (int j = 0; j < n; j++)\n"
    "            if (j == 0 || ky[j] != ky[j - 1]) replay(ix[j], c, cv, zr);\n"
    "    } else {\n"
    "        uint last = 0u;\n"
    "        for (;;) {\n"
    "            uint best = NONE, bi = 0u;\n"
    "            for (uint i = h; i != NONE; i = recs[2u * i].y) {\n"
    "                uint k = recs[2u * i].x - u_seq0;\n"
    "                if (k > last && k < best) { best = k; bi = i; }\n"
    "            }\n"
    "            if (best == NONE) break;\n"
    "            replay(bi, c, cv, zr);\n"
    "            last = best;\n"
    "        }\n"
    "    }\n"
    "    imageStore(u_col, p, vec4(vec3(c) / 255.0, float(cv) / 7.0));\n"
    "    imageStore(u_z, p, uvec4(uint(zr)));\n"
    "}\n";

static void list_init(void) {
    const char *vsrc[2] = { "#version 430 core\n", vs_src };
    const char *fsrc[3] = { list_head_src, gl_fs_lib, gl_fs_main };
    list_prog = gl_link(gl_compile(GL_VERTEX_SHADER, 2, vsrc), gl_compile(GL_FRAGMENT_SHADER, 3, fsrc));
    list_u_st = glGetUniformLocation(list_prog, "u_st");
    glUseProgram(list_prog);
    glUniform1i(glGetUniformLocation(list_prog, "u_tex0"), 0);
    glUniform1i(glGetUniformLocation(list_prog, "u_tex1"), 1);
    const char *uv[2] = { "#version 430 core\n", up_vs_src }, *rf[3] = { lres_head_src, gl_fs_lib, lres_src };
    lres_prog = gl_link(gl_compile(GL_VERTEX_SHADER, 2, uv), gl_compile(GL_FRAGMENT_SHADER, 3, rf));
    lres_u_seq0 = glGetUniformLocation(lres_prog, "u_seq0");
    glGenVertexArrays(1, &up_vao);
    glGenBuffers(3, list_buf);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, list_buf[0]);
    glBufferData(GL_SHADER_STORAGE_BUFFER, (GLsizeiptr)LIST_CAP * 32, NULL, GL_DYNAMIC_COPY);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, list_buf[1]);
    glBufferData(GL_SHADER_STORAGE_BUFFER, 16, NULL, GL_DYNAMIC_DRAW);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
    glGenTextures(1, &list_head);
    glBindTexture(GL_TEXTURE_2D, list_head);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_R32UI, TW, TH);
    glBindTexture(GL_TEXTURE_2D, 0);
    glGenFramebuffers(1, &list_fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, list_fbo);
    glFramebufferParameteri(GL_FRAMEBUFFER, GL_FRAMEBUFFER_DEFAULT_WIDTH, TW);
    glFramebufferParameteri(GL_FRAMEBUFFER, GL_FRAMEBUFFER_DEFAULT_HEIGHT, TH);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        host_fatal("gl: the fragment lists' framebuffer is incomplete");
    glBindFramebuffer(GL_FRAMEBUFFER, gl_fbo);
}

/* PORT_GLF_PROBE=X,Y[,FROM] (the fragment lists): each flush (from retrace
   FROM) logs the pixel's records, in the order made (a debugging aid; it
   waits for the GPU) */
static void list_probe(void) {
    static int init, px = -1, py, from;
    if (!init) {
        init = 1;
        const char *e = getenv("PORT_GLF_PROBE");
        if (!e || sscanf(e, "%d,%d,%d", &px, &py, &from) < 2)
            px = -1;
    }
    if (px < 0 || (int)host_vi_count < from)
        return;
    glMemoryBarrier(GL_ALL_BARRIER_BITS);
    glFinish();
    static uint32_t head[TW * TH];
    glBindTexture(GL_TEXTURE_2D, list_head);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RED_INTEGER, GL_UNSIGNED_INT, head);
    glBindTexture(GL_TEXTURE_2D, 0);
    host_log("lprobe %u (%d,%d) seq0 %u:", host_vi_count, px, py, list_seq0);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, list_buf[0]);
    for (uint32_t i = head[py * TW + px], n = 0; i != 0xFFFFFFFFu && n < 200; n++) {
        uint32_t r[8];
        glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, (GLintptr)i * 32, 32, r);
        const FState *f = &fst[r[6]];
        host_log(" [#%u k%u rgb %u,%u,%u cd%d a%u sa%u cvg%u aa%u z%u dz%u l%08x c%d]", r[0] - list_seq0,
                 (r[2] >> 28) & 3, r[2] & 255, (r[2] >> 8) & 255, (r[2] >> 16) & 255, (int)((r[2] >> 24) & 15) - 1,
                 r[3] & 255, (r[3] >> 8) & 255, (r[3] >> 16) & 15, (r[3] >> 20) & 1, r[4], r[5],
                 (unsigned)f->st[S_MODE][1], f->st[S_MODE][2]);
        i = r[1];
    }
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
    host_log("\n");
}

/* the flush: the primitives' records made, then each pixel's replayed */
static void list_flush(void) {
    glBindFramebuffer(GL_FRAMEBUFFER, list_fbo);
    glViewport(0, 0, TW, TH);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)nv * (GLsizeiptr)sizeof(FVtx), vb, GL_STREAM_DRAW);
    /* the draw states (S_MODE, S_BLEND, S_FOG, the masks) */
    size_t stn = (size_t)nfst * 4 * sizeof(int32_t[4]);
    int32_t (*sts)[4] = malloc(stn);
    if (!sts)
        host_fatal("gl: no memory");
    for (int i = 0; i < nfst; i++) {
        memcpy(sts[4 * i], fst[i].st[S_MODE], sizeof sts[0]);
        memcpy(sts[4 * i + 1], fst[i].st[S_BLEND], sizeof sts[0]);
        memcpy(sts[4 * i + 2], fst[i].st[S_FOG], sizeof sts[0]);
        sts[4 * i + 3][0] = fst[i].cmask;
        sts[4 * i + 3][1] = fst[i].amask;
        sts[4 * i + 3][2] = fst[i].dmask;
        sts[4 * i + 3][3] = 0;
    }
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, list_buf[2]);
    if (stn > list_stcap) {
        list_stcap = stn * 2;
        glBufferData(GL_SHADER_STORAGE_BUFFER, (GLsizeiptr)list_stcap, NULL, GL_STREAM_DRAW);
    }
    glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, (GLsizeiptr)stn, sts);
    free(sts);
    uint32_t cnt[4] = { 0, LIST_CAP, 0, 0 };
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, list_buf[1]);
    glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, sizeof cnt, cnt);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
    for (GLuint k = 0; k < 3; k++)
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, k, list_buf[k]);
    static const uint32_t none = 0xFFFFFFFFu;
    glClearTexImage(list_head, 0, GL_RED_INTEGER, GL_UNSIGNED_INT, &none);
    glBindImageTexture(0, list_head, 0, GL_FALSE, 0, GL_READ_WRITE, GL_R32UI);
    glEnable(GL_SCISSOR_TEST);
    /* (the box's corners carry the depth's plane far past the primitive:
       not clipped) */
    glEnable(GL_DEPTH_CLAMP);
    glUseProgram(list_prog);
    const FState *last = NULL;
    for (int i = 0; i < nruns; i++) {
        const FState *f = &fst[runs[i].state];
        if (f != last) {
            if (!last || memcmp(last->st, f->st, sizeof f->st))
                glUniform4iv(list_u_st, S_N, &f->st[0][0]);
            for (int u = 0; u < 2; u++)
                if (!last || last->tex[u] != f->tex[u]) {
                    glActiveTexture(GL_TEXTURE0 + (GLenum)u);
                    glBindTexture(GL_TEXTURE_2D, f->tex[u]);
                }
            if (!last || memcmp(last->sc, f->sc, sizeof f->sc))
                glScissor(f->sc[0], f->sc[1], f->sc[2], f->sc[3]);
        }
        last = f;
        glDrawArrays(GL_TRIANGLES, runs[i].first, runs[i].count);
        st_draws++;
    }
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_CLAMP);
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT | GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
    list_probe();
    /* the replay, into the images */
    GLuint ct, zt;
    gl_list_images(&ct, &zt);
    glBindImageTexture(1, ct, 0, GL_FALSE, 0, GL_READ_WRITE, GL_RGBA8);
    glBindImageTexture(2, zt, 0, GL_FALSE, 0, GL_READ_WRITE, GL_R32UI);
    glUseProgram(lres_prog);
    glUniform1ui(lres_u_seq0, list_seq0);
    glBindVertexArray(up_vao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glMemoryBarrier(GL_ALL_BARRIER_BITS);
    for (GLuint k = 0; k < 3; k++) {
        glBindImageTexture(k, 0, 0, GL_FALSE, 0, GL_READ_ONLY, GL_R32UI);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, k, 0);
    }
    glActiveTexture(GL_TEXTURE0);
    glBindFramebuffer(GL_FRAMEBUFFER, gl_fbo);
    st_lflush++;
    st_lrec += (unsigned long long)list_bound;
    /* (-v: whether a flush ran out of room, which the bound should make
       impossible; reading it back waits for the GPU) */
    if (host_verbose && st_lflush % 1000 == 0) {
        uint32_t c[4];
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, list_buf[1]);
        glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, sizeof c, c);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
        host_log("gl-fast: %llu flushes of fragment lists, their bound %llu records; this one's %u records%s\n",
                 st_lflush, st_lrec, c[0], c[2] ? ", OUT OF ROOM" : "");
    }
    list_bound = 0;
}
#else
/* (WebGL 2: no fragment lists, no storage buffers or image load/store) */
static void list_init(void) {}
static void list_flush(void) {}
#endif

/* Multisampled, whether the shader picks the samples it writes (GL 4.0's
   gl_SampleMask, or ARB_sample_shading's): the RDP's eight samples mapped
   to the driver's (sample_map[i]: the RDP's sample, as the coverage mask's
   bit, that GL's sample i stands for), and the polygons drawn larger by
   `grow` pixels, so that GL draws every pixel the RDP's coverage touches,
   with its samples there */
static int sample_mask, sample_map[16];
static double grow;

static void map_samples(void) {
    sample_mask = 0;
    const char *e = getenv("PORT_GL_SAMPLE_MASK");
    if (gl_samples != 8 || (e && *e == '0') ||
        !(epoxy_gl_version() >= 40 || epoxy_has_gl_extension("GL_ARB_sample_shading")))
        return;
    double rx[8], ry[8], gx[8], gy[8];
    for (int k = 0; k < 8; k++) {
        int j = k >> 1;
        rx[k] = ((j & 1) ? 0.25 : 0.0) + ((k & 1) ? 0.5 : 0.0);
        ry[k] = j * 0.25;
    }
    for (int i = 0; i < 8; i++) {
        float p[2];
        glGetMultisamplefv(GL_SAMPLE_POSITION, (GLuint)i, p);
        gx[i] = p[0];
        gy[i] = p[1];
    }
    /* (the pairing with the least largest distance, of the 8! ways, the
       RDP's pattern's centre at the pixel's) */
    int perm[8] = { 0, 1, 2, 3, 4, 5, 6, 7 }, best[8];
    double bestd = 1e9;
    for (;;) {
        double d = 0;
        for (int i = 0; i < 8 && d < bestd; i++) {
            double dx = gx[i] - rx[perm[i]], dy = gy[i] - ry[perm[i]];
            double q = dx * dx + dy * dy;
            d = q > d ? q : d;
        }
        if (d < bestd) {
            bestd = d;
            memcpy(best, perm, sizeof best);
        }
        int i = 6;
        while (i >= 0 && perm[i] > perm[i + 1])
            i--;
        if (i < 0)
            break;
        int j = 7;
        while (perm[j] < perm[i])
            j--;
        int t = perm[i];
        perm[i] = perm[j];
        perm[j] = t;
        for (int a = i + 1, b = 7; a < b; a++, b--) {
            t = perm[a];
            perm[a] = perm[b];
            perm[b] = t;
        }
    }
    for (int i = 0; i < 8; i++)
        sample_map[i] = best[i];
    grow = sqrt(bestd) + 0.25;
    sample_mask = 1;
    host_log("gl-fast: the RDP's samples mapped to the driver's, at most %.3f pixels apart\n", sqrt(bestd));
}

#ifdef PORT_GLES
/* (WebGL 2) EXT_depth_clamp, where the browser has it (not Firefox):
   without it what is past the far plane is clipped */
static int dclamp;
#endif

void glf_init(void) {
#ifdef PORT_GLES
    emscripten_webgl_enable_extension(emscripten_webgl_get_current_context(), "EXT_depth_clamp");
    dclamp = gl_es_has_ext("GL_EXT_depth_clamp");
    if (!dclamp)
        host_log("gl: no EXT_depth_clamp: clipped at the far plane\n");
#endif
    if (gl_list)
        list_init();
#ifndef GL_MS_RB
    if (gl_samples)
        map_samples();
#endif
    for (int k = 0; k < (gl_list ? 0 : 2); k++) {
        const char *vsrc[1] = { vs_src };
        static char ms[160];
        snprintf(ms, sizeof ms, "%s%s#define MSAA %d\n#define SCALE %d\n",
                 sample_mask && gl_scale == 1 ? "#extension GL_ARB_sample_shading : enable\n#define SAMPLE_MASK 1\n" : "",
                 GL_MS_DEFINE, gl_samples, gl_scale);
        const char *fsrc[5] = { gl_samples ? ms : "#define SCALE 1\n", k ? "#define FRAG_Z 1\n" : "", fs_head,
                                gl_fs_lib, fs_main };
        prog[k] = gl_link(gl_compile(GL_VERTEX_SHADER, 1, vsrc), gl_compile(GL_FRAGMENT_SHADER, 5, fsrc));
        u_st[k] = glGetUniformLocation(prog[k], "u_st");
        glUseProgram(prog[k]);
        glUniform1i(glGetUniformLocation(prog[k], "u_tex0"), 0);
        glUniform1i(glGetUniformLocation(prog[k], "u_tex1"), 1);
        if (sample_mask)
            glUniform1iv(glGetUniformLocation(prog[k], "u_map"), gl_samples, sample_map);
    }
    if (gl_samples) {
        const char *uv[1] = { up_vs_src }, *uf[1] = { up_fs_src };
        static char sc[64];
        snprintf(sc, sizeof sc, "%s#define SCALE %d\n", GL_MS_DEFINE, gl_scale);
        const char *uf2[2] = { sc, up_fs_src };
        (void)uf;
        up_prog = gl_link(gl_compile(GL_VERTEX_SHADER, 1, uv), gl_compile(GL_FRAGMENT_SHADER, 2, uf2));
        glUseProgram(up_prog);
        glUniform1i(glGetUniformLocation(up_prog, "u_src"), 5);
        up_u_z = glGetUniformLocation(up_prog, "u_z");
        up_u_seq = glGetUniformLocation(up_prog, "u_seq");
        up_u_off = glGetUniformLocation(up_prog, "u_off");
        up_u_hi = glGetUniformLocation(up_prog, "u_hi");
        glGenFramebuffers(1, &up_fbo);
        glGenVertexArrays(1, &up_vao);
#ifndef GL_MS_RB                        /* (WebGL 2: the resolve a blit, glf_resolve) */
        const char *rf[2] = { sc, rs_fs_src };
        rs_prog = gl_link(gl_compile(GL_VERTEX_SHADER, 1, uv), gl_compile(GL_FRAGMENT_SHADER, 2, rf));
        glUseProgram(rs_prog);
        glUniform1i(glGetUniformLocation(rs_prog, "u_c"), 5);
        glUniform1i(glGetUniformLocation(rs_prog, "u_id"), 6);
        glUniform1i(glGetUniformLocation(rs_prog, "u_z"), 7);
        glUniform1i(glGetUniformLocation(rs_prog, "u_cnt"), 8);
        rs_u_n = glGetUniformLocation(rs_prog, "u_n");
        glUniform1i(rs_u_n, gl_samples);
        /* (the depths one surface's samples may differ by: about 400 of the
           RDP's z, a pixel across a steep slope) */
        glUniform1f(glGetUniformLocation(rs_prog, "u_tol"), 0.0015f);
#endif
    }
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    /* (the shader's inputs: a_pos, a_col, a_stw, a_e0-a_e2, a_seq, then
       a_a7 and a_a0-a_a6, the attributes' coefficients) */
    static const size_t fl[3] = { offsetof(FVtx, x), offsetof(FVtx, c), offsetof(FVtx, s) };
    for (GLuint i = 0; i < 16; i++)
        glEnableVertexAttribArray(i);
    for (GLuint i = 0; i < 3; i++)
        glVertexAttribPointer(i, 4, GL_FLOAT, GL_FALSE, sizeof(FVtx), (const void *)fl[i]);
    for (GLuint i = 0; i < 3; i++)
        glVertexAttribIPointer(3 + i, 4, GL_INT, sizeof(FVtx), (const void *)(offsetof(FVtx, e) + i * sizeof(int32_t[4])));
    glVertexAttribIPointer(6, 1, GL_UNSIGNED_INT, sizeof(FVtx), (const void *)offsetof(FVtx, seq));
    glVertexAttribIPointer(15, 1, GL_UNSIGNED_INT, sizeof(FVtx), (const void *)offsetof(FVtx, st));
    for (GLuint k = 0; k < 8; k++)
        glVertexAttribIPointer(k == 7 ? 7 : 8 + k, 4, GL_INT, sizeof(FVtx),
                               (const void *)(offsetof(FVtx, a) + k * sizeof(int32_t[4])));
    glBindVertexArray(0);
    host_log(gl_list ? "gl: the approximate path at 1x (the GPU's rasterizer, each pixel's fragments replayed)\n"
                     : "gl: the approximate path (the GPU's rasterizer, depth test and blending)\n");
    if (glGetError() != GL_NO_ERROR)
        host_fatal("gl: setting up the approximate path failed");
}

/* gl_off changed (or set first): the shaders' columns (gfx_gl.c's wide_set) */
void glf_wide(void) {
    gfx_hle_vtx_persp = wb_persp;
    for (int k = 0; k < 2; k++)
        if (prog[k]) {
            glUseProgram(prog[k]);
            glUniform2f(glGetUniformLocation(prog[k], "u_wide"), (float)gl_off, (float)GW / 2.0f);
        }
    if (up_prog) {
        glUseProgram(up_prog);
        glUniform1i(up_u_off, gl_off);
    }
}

static void ms_upload(GLuint tex, GLuint ms, GLuint ms_id, GLuint ms_cnt, int z, int hi);

void glf_ms_upload(GLuint tex, GLuint ms, GLuint ms_id, GLuint ms_cnt, int z) { ms_upload(tex, ms, ms_id, ms_cnt, z, 0); }

/* (interpolation's twin) a color image's scaled resolve into its
   multisampled copy, its whole width */
void glf_ms_upload_hi(GLuint hi, GLuint ms, GLuint ms_id, GLuint ms_cnt) { ms_upload(hi, ms, ms_id, ms_cnt, 0, 1); }

/* (widescreen) up_fbo's images' sides black, or far */
static void black_sides(int z) {
    static const GLfloat black[4] = { 0, 0, 0, 1 }, far_[1] = { 1 };
    static const GLuint id0[4] = { 0, 0, 0, 0 };
    glEnable(GL_SCISSOR_TEST);
    for (int k = 0; k < 2; k++) {
        glScissor(k ? (gl_off + TW) * gl_scale : 0, 0, gl_off * gl_scale, TH * gl_scale);
        if (z) {
            glDepthMask(GL_TRUE);
            glClearBufferfv(GL_DEPTH, 0, far_);
        } else {
            glClearBufferfv(GL_COLOR, 0, black);
#ifndef GL_MS_RB
            glClearBufferuiv(GL_COLOR, 1, id0);
            glClearBufferfv(GL_COLOR, 2, black);
#else
            (void)id0;
#endif
        }
    }
    glDisable(GL_SCISSOR_TEST);
}

/* (widescreen) a color image's multisampled sides black: a frame's start
   (gfx_gl.c's target) */
void glf_ms_black_sides(GLuint ms, GLuint ms_id, GLuint ms_cnt) {
    static const GLenum c012[3] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1, GL_COLOR_ATTACHMENT2 };
    glBindFramebuffer(GL_FRAMEBUFFER, up_fbo);
#ifdef GL_MS_RB
    (void)ms_id, (void)ms_cnt;
    GL_MS_ATTACH(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, ms);
    GL_MS_ATTACH(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, 0);
#else
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D_MULTISAMPLE, ms, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D_MULTISAMPLE, ms_id, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT2, GL_TEXTURE_2D_MULTISAMPLE, ms_cnt, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D_MULTISAMPLE, 0, 0);
#endif
    glDrawBuffers(GL_MS_BUFS, c012);
    black_sides(0);
    glBindFramebuffer(GL_FRAMEBUFFER, gl_fbo);
}

static void ms_upload(GLuint tex, GLuint ms, GLuint ms_id, GLuint ms_cnt, int z, int hi) {
    glBindFramebuffer(GL_FRAMEBUFFER, up_fbo);
#ifdef GL_MS_RB
    (void)ms_id, (void)ms_cnt;
    GL_MS_ATTACH(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, z ? 0 : ms);
    GL_MS_ATTACH(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, z ? ms : 0);
#else
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D_MULTISAMPLE, z ? 0 : ms, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D_MULTISAMPLE, z ? 0 : ms_id, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT2, GL_TEXTURE_2D_MULTISAMPLE, z ? 0 : ms_cnt, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D_MULTISAMPLE, z ? ms : 0, 0);
#endif
    static const GLenum c012[3] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1, GL_COLOR_ATTACHMENT2 },
                        none[1] = { GL_NONE };
    glDrawBuffers(z ? 1 : GL_MS_BUFS, z ? none : c012);
    /* (widescreen: the sides black, or far, and the image in the middle) */
    if (gl_off && !hi)
        black_sides(z);
    if (hi)
        glViewport(0, 0, GW * gl_scale, TH * gl_scale);
    else
        glViewport(gl_off * gl_scale, 0, TW * gl_scale, TH * gl_scale);
    glUseProgram(up_prog);
    glUniform1i(up_u_hi, hi);
    glUniform1i(up_u_z, z);
    glUniform1ui(up_u_seq, ++seq);
    glActiveTexture(GL_TEXTURE5);
    glBindTexture(GL_TEXTURE_2D, tex);
    if (z) {
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_ALWAYS);
        glDepthMask(GL_TRUE);
    }
    glBindVertexArray(up_vao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
    glDisable(GL_DEPTH_TEST);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindFramebuffer(GL_FRAMEBUFFER, gl_fbo);
}

#ifdef GL_MS_RB
/* (WebGL 2) the scaled resolve, the samples' average, as rs_fs_src's: the
   multisampled color image (fbo's) blitted into the framebuffer bound (the
   image's scaled texture), its alpha then made 1 */
void glf_resolve(GLuint ms, GLuint ms_id, GLuint ms_cnt, GLuint ms_z) {
    (void)ms, (void)ms_id, (void)ms_cnt, (void)ms_z;
    glBindFramebuffer(GL_READ_FRAMEBUFFER, gl_fbo);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glBlitFramebuffer(0, 0, GW * gl_scale, TH * gl_scale, 0, 0, GW * gl_scale, TH * gl_scale, GL_COLOR_BUFFER_BIT,
                      GL_NEAREST);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_TRUE);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
}
#else
/* PORT_GLF_PROBE=X,Y[,FROM]: each resolve (from retrace FROM) logs the
   pixel's samples, as the resolve reads them (a debugging aid: what the
   replay of a pixel that differs from soft's started from) */
static void probe(GLuint ms, GLuint ms_id, GLuint ms_z) {
    static int init, px = -1, py, from;
    static GLuint pprog, pfbo, ptex;
    static GLint pu;
    if (!init) {
        init = 1;
        const char *e = getenv("PORT_GLF_PROBE");
        if (!e || sscanf(e, "%d,%d,%d", &px, &py, &from) < 2)
            px = -1;
        if (px < 0)
            return;
        static const char *fs =
            "uniform sampler2DMS u_c;\n"
            "uniform usampler2DMS u_id;\n"
            "uniform sampler2DMS u_z;\n"
            "uniform ivec2 u_p;\n"
            "uniform sampler2DMS u_cnt;\n"
            "layout(location = 0) out uvec4 o;\n"
            "void main() {\n"
            "    int i = int(gl_FragCoord.x);\n"
            "    if (int(gl_FragCoord.y) == 0) { o = texelFetch(u_id, u_p, i); o.w = uint(texelFetch(u_cnt, u_p, i).r + 0.5) | uint(texelFetch(u_cnt, u_p, i).g * 8.0 + 0.5) << 8; }\n"
            "    else { o = uvec4(texelFetch(u_c, u_p, i) * 255.0 + 0.5); o.w = floatBitsToUint(texelFetch(u_z, u_p, i).r); }\n"
            "}\n";
        const char *uv[1] = { up_vs_src }, *uf[1] = { fs };
        pprog = gl_link(gl_compile(GL_VERTEX_SHADER, 1, uv), gl_compile(GL_FRAGMENT_SHADER, 1, uf));
        glUseProgram(pprog);
        glUniform1i(glGetUniformLocation(pprog, "u_c"), 5);
        glUniform1i(glGetUniformLocation(pprog, "u_id"), 6);
        glUniform1i(glGetUniformLocation(pprog, "u_z"), 7);
        glUniform1i(glGetUniformLocation(pprog, "u_cnt"), 8);
        pu =glGetUniformLocation(pprog, "u_p");
        glGenTextures(1, &ptex);
        glBindTexture(GL_TEXTURE_2D, ptex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32UI, 8, 2, 0, GL_RGBA_INTEGER, GL_UNSIGNED_INT, NULL);
        glBindTexture(GL_TEXTURE_2D, 0);
        glGenFramebuffers(1, &pfbo);
        glBindFramebuffer(GL_FRAMEBUFFER, pfbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, ptex, 0);
    }
    if (px < 0 || (int)host_vi_count < from)
        return;
    (void)ms; (void)ms_id; (void)ms_z;
    GLint fb;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &fb);
    glBindFramebuffer(GL_FRAMEBUFFER, pfbo);
    static const GLenum c0[1] = { GL_COLOR_ATTACHMENT0 };
    glDrawBuffers(1, c0);
    glViewport(0, 0, 8, 2);
    glUseProgram(pprog);
    glUniform2i(pu, px, py);
    glBindVertexArray(up_vao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    uint32_t o[2][8][4];
    glReadPixels(0, 0, 8, 2, GL_RGBA_INTEGER, GL_UNSIGNED_INT, o);
    host_log("probe %u (%d,%d):", host_vi_count, px, py);
    for (int i = 0; i < 8; i++) {
        float z0, z1;
        memcpy(&z0, &o[0][i][2], 4);
        memcpy(&z1, &o[1][i][3], 4);
        host_log(" [%u %08x n%u z%.6f c%u,%u,%u d%.6f]", o[0][i][0], o[0][i][1], o[0][i][3], z0, o[1][i][0] >> 3,
                 o[1][i][1] >> 3, o[1][i][2] >> 3, z1);
    }
    host_log("\n");
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)fb);
    glViewport(0, 0, TW, TH);
}

void glf_resolve(GLuint ms, GLuint ms_id, GLuint ms_cnt, GLuint ms_z) {
    GLuint t[4] = { ms, ms_id, ms_z, ms_cnt };
    for (int k = 0; k < 4; k++) {
        glActiveTexture(GL_TEXTURE5 + (GLenum)k);
        glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, t[k]);
    }
    probe(ms, ms_id, ms_z);
    glViewport(0, 0, GW * gl_scale, TH * gl_scale);
    glUseProgram(rs_prog);
    glBindVertexArray(up_vao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
    for (int k = 0; k < 4; k++) {
        glActiveTexture(GL_TEXTURE5 + (GLenum)k);
        glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, 0);
    }
    glActiveTexture(GL_TEXTURE0);
}
#endif

void glf_reset(void) {
    nv = nruns = nfst = 0;
    list_bound = 0;
    have_hash = 0;
}

/* the GL state of a draw state (last: the one before, NULL: unknown) */
static void apply(const FState *f, const FState *last) {
    if (!last || last->fragz != f->fragz)
        glUseProgram(prog[f->fragz]);
    if (!last || last->fragz != f->fragz || memcmp(last->st, f->st, sizeof f->st))
        glUniform4iv(u_st[f->fragz], S_N, &f->st[0][0]);
    for (int u = 0; u < 2; u++)
        if (!last || last->tex[u] != f->tex[u]) {
            glActiveTexture(GL_TEXTURE0 + (GLenum)u);
            glBindTexture(GL_TEXTURE_2D, f->tex[u]);
        }
    if (!last || last->blend != f->blend || last->akeep != f->akeep) {
        if (f->blend) {
            if (gl_samples)
                glEnablei(GL_BLEND, 0);
            else
                glEnable(GL_BLEND);
            if (gl_samples && f->blend == 2)
                glBlendFuncSeparate(GL_ONE, GL_DST_ALPHA, GL_ONE, GL_ZERO);
            else if (gl_samples)
                glBlendFunc(GL_ONE, GL_SRC_ALPHA);
            else
                glBlendFuncSeparate(GL_ONE, GL_SRC1_ALPHA, f->akeep ? GL_ZERO : GL_ONE, f->akeep ? GL_ONE : GL_ZERO);
        } else if (gl_samples)
            glDisablei(GL_BLEND, 0);
        else
            glDisable(GL_BLEND);
    }
    if (!last || last->cmask != f->cmask || last->akeep != f->akeep || last->blend != f->blend) {
        GLboolean c = f->cmask ? GL_TRUE : GL_FALSE;
        if (gl_samples) {
            /* (the coverage kept: the samples' primitive and coverage) */
            glColorMask(c, c, c, c);
            GLboolean i = f->cmask && !f->akeep ? GL_TRUE : GL_FALSE;
            glColorMaski(1, i, i, i, i);
        } else
            glColorMask(c, c, c, f->cmask && (!f->akeep || f->blend) ? GL_TRUE : GL_FALSE);
    }
    if (!last || last->depth != f->depth || last->dfunc != f->dfunc) {
        if (f->depth) {
            glEnable(GL_DEPTH_TEST);
            glDepthFunc((GLenum)f->dfunc);
        } else
            glDisable(GL_DEPTH_TEST);
    }
    if (!last || last->dmask != f->dmask)
        glDepthMask(f->dmask ? GL_TRUE : GL_FALSE);
    if (!last || memcmp(last->sc, f->sc, sizeof f->sc))
        glScissor((f->sc[0] + gl_off) * gl_scale, f->sc[1] * gl_scale, f->sc[2] * gl_scale, f->sc[3] * gl_scale);
}

void glf_flush(void) {
    if (!nruns)
        return;
    if (gl_list) {
        list_flush();
        st_verts += (unsigned long long)nv;
        nv = nruns = nfst = 0;
        have_hash = 0;
        st_flushes++;
        return;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, gl_fbo);
    glViewport(0, 0, GW * gl_scale, TH * gl_scale);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)nv * (GLsizeiptr)sizeof(FVtx), vb, GL_STREAM_DRAW);
    glEnable(GL_SCISSOR_TEST);
#ifdef PORT_GLES
    if (dclamp)
#endif
        glEnable(GL_DEPTH_CLAMP);
    if (gl_samples) {
        /* (the writes counted: ONE, SRC_ALPHA with alpha 1 adds) */
        glBlendFunc(GL_ONE, GL_SRC_ALPHA);
        glEnablei(GL_BLEND, 2);
    }
    const FState *last = NULL;
    for (int i = 0; i < nruns; i++) {
        const FState *f = &fst[runs[i].state];
        if (f != last)
            apply(f, last);
        last = f;
        glDrawArrays(GL_TRIANGLES, runs[i].first, runs[i].count);
        st_draws++;
    }
    /* (as the rest of gfx_gl.c and the VI expect it) */
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_SCISSOR_TEST);
#ifdef PORT_GLES
    if (dclamp)
#endif
        glDisable(GL_DEPTH_CLAMP);
    glDepthMask(GL_TRUE);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    if (gl_samples)
        gl_resolve();
    glBindVertexArray(0);
    st_verts += (unsigned long long)nv;
    nv = nruns = nfst = 0;
    have_hash = 0;
    st_flushes++;
    if (host_verbose && st_flushes % 1000 == 0)
        host_log("gl-fast: %llu flushes, %llu draws, %llu vertices\n", st_flushes, st_draws, st_verts);
    static int check = -1;
    if (check < 0) {
        const char *e = getenv("PORT_GL_CHECK");
        check = e && *e && *e != '0';
    }
    if (check) {
        GLenum err = glGetError();
        if (err != GL_NO_ERROR)
            host_fatal("gl: error %#x", err);
    }
}

/* the draw state for a primitive of this kind with gs's now, and room for
   n vertices in its run */
/* (widescreen) the texture and tile the after-image's sides sample
   instead of the tile's (glf_tex_rect) */
static GLuint ov_tex;
static int32_t ov_tile[3][4];

static FVtx *glf_begin(int kind, int tile, int n, int area) {
    /* (the fragment lists: the flush made first where the records could
       pass the room) */
    if (gl_list && nv && list_bound + area > LIST_CAP)
        glf_flush();
    uint64_t h;
    const DrawState *d = gl_state(kind, tile, &h);      /* (may flush) */
    if (!have_hash || h != last_hash || !nfst) {
        FState f;
        memset(&f, 0, sizeof f);
        memcpy(f.st, d->st, sizeof f.st);
        f.tex[0] = d->tex[0];
        f.tex[1] = d->tex[1];
        /* (widescreen: the after-image's sides, from the wide picture) */
        if (ov_tex) {
            f.tex[0] = ov_tex;
            memcpy(f.st[S_TILE0], ov_tile, sizeof ov_tile);
        }
        uint32_t l = gs.om_l;
        int cyc = (int)((gs.om_h >> 20) & 3), last = cyc == 1 ? 0 : 2;
        int pm = (int)(l >> (28 + last)) & 3, mm = (int)(l >> (20 + last)) & 3;
        int zmode = (int)(l >> 10) & 3;
        int zcmp = (d->st[S_MODE][3] & ST_ZCMP) != 0;
        f.blend = kind == K_TRI && (l >> 14 & 1) && (pm == 1 || mm == 1);
        /* (multisampled, the memory weighed by its coverage: by the
           color's alpha, the coverage written) */
        if (f.blend && gl_samples && mm == 1 && pm != 1 && ((l >> (16 + last)) & 3) == 1)
            f.blend = 2;
        f.akeep = kind == K_TRI && (((l >> 8) & 3) == 3 || (((l >> 8) & 3) == 1));
        f.cmask = d->cmask;
        f.amask = d->amask;
        f.dmask = d->zmask;
        f.depth = kind == K_ZFILL || zcmp || f.dmask;
        f.dfunc = kind == K_ZFILL || !zcmp ? GL_ALWAYS : zmode == 2 ? GL_LESS : GL_LEQUAL;
        f.fragz = kind == K_ZFILL || (zcmp && zmode == 3);
        /* (multisampled: it draws over what is there, its depth not
           compared or not kept: the resolve's front) */
        f.st[S_SEED][1] = kind != K_TRI || !zcmp || !f.dmask || !gl_z_attached();
        int x0 = gs.sc_xh >> 2, y0 = gs.sc_yh >> 2, x1 = (gs.sc_xl + 3) >> 2, y1 = (gs.sc_yl + 3) >> 2;
        if (kind == K_FILL || kind == K_ZFILL || kind == K_COPY) {
            x0 = 0; y0 = 0; x1 = TW; y1 = TH;    /* (their boxes are the scissor's already) */
        }
        /* (widescreen: the frame's scissor over the wide image) */
        if (gl_off && wide_scissor()) {
            x0 = -gl_off;
            x1 = TW + gl_off;
        }
        x0 = x0 < -gl_off ? -gl_off : x0 > TW + gl_off ? TW + gl_off : x0;
        y0 = y0 < 0 ? 0 : y0 > TH ? TH : y0;
        x1 = x1 < x0 ? x0 : x1 > TW + gl_off ? TW + gl_off : x1;
        y1 = y1 < y0 ? y0 : y1 > TH ? TH : y1;
        f.sc[0] = x0; f.sc[1] = y0; f.sc[2] = x1 - x0; f.sc[3] = y1 - y0;
        if (!nfst || memcmp(&fst[nfst - 1], &f, sizeof f)) {
            if (nfst == fcap) {
                fcap = fcap ? fcap * 2 : 256;
                fst = realloc(fst, (size_t)fcap * sizeof *fst);
                if (!fst)
                    host_fatal("gl: no memory");
            }
            fst[nfst++] = f;
        }
        last_hash = h;
        have_hash = 1;
    }
    if (!nruns || runs[nruns - 1].state != nfst - 1) {
        if (nruns == rcap) {
            rcap = rcap ? rcap * 2 : 1024;
            runs = realloc(runs, (size_t)rcap * sizeof *runs);
            if (!runs)
                host_fatal("gl: no memory");
        }
        runs[nruns].first = nv;
        runs[nruns].count = 0;
        runs[nruns].state = nfst - 1;
        nruns++;
    }
    if (nv + n > vcap) {
        vcap = vcap ? vcap * 2 : 65536;
        while (vcap < nv + n)
            vcap *= 2;
        vb = realloc(vb, (size_t)vcap * sizeof *vb);
        if (!vb)
            host_fatal("gl: no memory");
    }
    runs[nruns - 1].count += n;
    gl_drawn(fst[nfst - 1].cmask, fst[nfst - 1].dmask);
    FVtx *v = vb + nv;
#ifndef PORT_GLES
    if (!nv)
        list_seq0 = seq;
#endif
    nv += n;
    list_bound += area;
    seq++;
    for (int i = 0; i < n; i++)
        v[i].st = (uint32_t)(nfst - 1);
    return v;
}

static inline int32_t sxt(uint32_t v, int bits) { return (int32_t)(v << (32 - bits)) >> (32 - bits); }


static uint32_t top_bit(uint32_t v) {
    for (int k = 15; k >= 0; k--)
        if (v & (1u << k))
            return 1u << k;
    return 0;
}

/* a convex polygon's n corners (at most 6) moved out: each edge's line by
   d, the corners where the moved lines meet, then the polygon clipped to
   its box grown by d (a thin corner's point would reach far); gives the
   corners' count (at most 16) */
static int grow_poly(double *px, double *py, int n, double d) {
    double area = 0, lo[2] = { px[0], py[0] }, hi[2] = { px[0], py[0] };
    for (int i = 0; i < n; i++) {
        int j = (i + 1) % n;
        area += px[i] * py[j] - px[j] * py[i];
        lo[0] = px[i] < lo[0] ? px[i] : lo[0];
        lo[1] = py[i] < lo[1] ? py[i] : lo[1];
        hi[0] = px[i] > hi[0] ? px[i] : hi[0];
        hi[1] = py[i] > hi[1] ? py[i] : hi[1];
    }
    double sg = area < 0 ? -1.0 : 1.0;
    double nx[6], ny[6], qx[16], qy[16];
    for (int i = 0; i < n; i++) {
        int j = (i + 1) % n;
        double ex = px[j] - px[i], ey = py[j] - py[i], l = sqrt(ex * ex + ey * ey);
        /* (outward: to the right of the edge when the corners go round
           positively) */
        nx[i] = l > 0 ? sg * ey / l : 0;
        ny[i] = l > 0 ? -sg * ex / l : 0;
    }
    for (int i = 0; i < n; i++) {
        int h = (i + n - 1) % n;
        /* the moved lines of edges h and i meet at the corner plus
           (n_h + n_i) * d / (1 + n_h . n_i) */
        double c = nx[h] * nx[i] + ny[h] * ny[i];
        double sx = nx[h] + nx[i], sy = ny[h] + ny[i];
        double k = d / (1 + (c > -0.9999 ? c : -0.9999));
        qx[i] = px[i] + sx * k;
        qy[i] = py[i] + sy * k;
    }
    /* clipped to the box grown (x low, x high, y low, y high) */
    double bx[4] = { lo[0] - d, hi[0] + d, lo[1] - d, hi[1] + d };
    for (int e = 0; e < 4; e++) {
        double ox[16], oy[16];
        int m = 0;
        for (int i = 0; i < n && m < 15; i++) {
            int j = (i + 1) % n;
            double vi = e < 2 ? qx[i] : qy[i], vj = e < 2 ? qx[j] : qy[j];
            double lim = bx[e];
            int ini = (e & 1) ? vi <= lim : vi >= lim, inj = (e & 1) ? vj <= lim : vj >= lim;
            if (ini) {
                ox[m] = qx[i];
                oy[m++] = qy[i];
            }
            if (ini != inj) {
                double t = (lim - vi) / (vj - vi);
                ox[m] = qx[i] + (qx[j] - qx[i]) * t;
                oy[m++] = qy[i] + (qy[j] - qy[i]) * t;
            }
        }
        n = m;
        memcpy(qx, ox, sizeof qx);
        memcpy(qy, oy, sizeof qy);
    }
    for (int i = 0; i < n; i++) {
        px[i] = qx[i];
        py[i] = qy[i];
    }
    return n;
}

/* a triangle command: the polygon its edges bound, with its attributes'
   planes at the corners */
void glf_tri(const uint32_t *w) {
    if (!gl_target()) {
        if (!gl_twin)
            gfx_soft.tri(w);
        return;
    }
    int op = (w[0] >> 24) & 0x3F;
    int tile = (w[0] >> 16) & 7;
    int cyc = (gs.om_h >> 20) & 3;
    if (cyc >= 2)
        return;                         /* (copy and fill modes: no triangles in this game) */
    int32_t yl = sxt(w[0], 14), ym = sxt(w[1] >> 16, 14), yh = sxt(w[1], 14);
    int32_t xl = sxt(w[2], 28) >> 1, dxldy = sxt(w[3] >> 2, 28) >> 1;
    int32_t xh = sxt(w[4], 28) >> 1, dxhdy = sxt(w[5] >> 2, 28) >> 1;
    int32_t xm = sxt(w[6], 28) >> 1, dxmdy = sxt(w[7] >> 2, 28) >> 1;
    int32_t at[8] = { 0 }, ax[8] = { 0 }, ae[8] = { 0 }, ay[8] = { 0 };
    const uint32_t *p = w + 8;
    if (op & 4) {
        for (int k = 0; k < 2; k++) {
            at[k * 2] = (int32_t)((p[k] & 0xFFFF0000u) | (p[4 + k] >> 16));
            at[k * 2 + 1] = (int32_t)((p[k] << 16) | (p[4 + k] & 0xFFFF));
            ax[k * 2] = (int32_t)((p[2 + k] & 0xFFFF0000u) | (p[6 + k] >> 16));
            ax[k * 2 + 1] = (int32_t)((p[2 + k] << 16) | (p[6 + k] & 0xFFFF));
            ae[k * 2] = (int32_t)((p[8 + k] & 0xFFFF0000u) | (p[12 + k] >> 16));
            ae[k * 2 + 1] = (int32_t)((p[8 + k] << 16) | (p[12 + k] & 0xFFFF));
            ay[k * 2] = (int32_t)((p[10 + k] & 0xFFFF0000u) | (p[14 + k] >> 16));
            ay[k * 2 + 1] = (int32_t)((p[10 + k] << 16) | (p[14 + k] & 0xFFFF));
        }
        p += 16;
    }
    if (op & 2) {
        at[4] = (int32_t)((p[0] & 0xFFFF0000u) | (p[4] >> 16));
        at[5] = (int32_t)((p[0] << 16) | (p[4] & 0xFFFF));
        at[6] = (int32_t)((p[1] & 0xFFFF0000u) | (p[5] >> 16));
        ax[4] = (int32_t)((p[2] & 0xFFFF0000u) | (p[6] >> 16));
        ax[5] = (int32_t)((p[2] << 16) | (p[6] & 0xFFFF));
        ax[6] = (int32_t)((p[3] & 0xFFFF0000u) | (p[7] >> 16));
        ae[4] = (int32_t)((p[8] & 0xFFFF0000u) | (p[12] >> 16));
        ae[5] = (int32_t)((p[8] << 16) | (p[12] & 0xFFFF));
        ae[6] = (int32_t)((p[9] & 0xFFFF0000u) | (p[13] >> 16));
        ay[4] = (int32_t)((p[10] & 0xFFFF0000u) | (p[14] >> 16));
        ay[5] = (int32_t)((p[10] << 16) | (p[14] & 0xFFFF));
        ay[6] = (int32_t)((p[11] & 0xFFFF0000u) | (p[15] >> 16));
        p += 16;
    }
    if (op & 1) {
        at[7] = (int32_t)p[0];
        ax[7] = (int32_t)p[1];
        ae[7] = (int32_t)p[2];
        ay[7] = (int32_t)p[3];
    }
    if (yh >= yl || yh >= gs.sc_yl || yl <= gs.sc_yh)
        return;
    /* the corners: the major edge (H) at the top and bottom, the middle
       edge (M) above ym, the low one (L) below, in pixels */
    int32_t yhb = yh & ~3;
    int32_t ymc = ym < yh ? yh : ym > yl ? yl : ym;
#define EH(y) ((xh + ((y) * 4.0 - yhb) * dxhdy) / 32768.0)
#define EM(y) ((xm + ((y) * 4.0 - yhb) * dxmdy) / 32768.0)
#define EL(y) ((xl + ((y) * 4.0 - ym) * dxldy) / 32768.0)
    double yt = yh / 4.0, yc = ymc / 4.0, yb = yl / 4.0;
    double px[16], py[16];
    int n = 0;
    px[n] = EH(yt); py[n++] = yt;
    if (ymc > yh) {
        px[n] = EM(yt); py[n++] = yt;
        px[n] = EM(yc); py[n++] = yc;
    }
    if (yl > ymc) {
        px[n] = EL(yc); py[n++] = yc;
        px[n] = EL(yb); py[n++] = yb;
    }
    px[n] = EH(yb); py[n++] = yb;
#undef EH
#undef EM
#undef EL
    /* (the same corner twice, as a pointed top or bottom's) */
    int m = 0;
    for (int i = 0; i < n; i++) {
        double qx = m ? px[m - 1] : 1e30, qy = m ? py[m - 1] : 1e30;
        if (m && px[i] - qx < 1e-4 && qx - px[i] < 1e-4 && py[i] == qy)
            continue;
        px[m] = px[i];
        py[m++] = py[i];
    }
    if (m > 1 && px[m - 1] - px[0] < 1e-4 && px[0] - px[m - 1] < 1e-4 && py[m - 1] == py[0])
        m--;
    if (m < 3 && !gl_list)
        return;
    /* widescreen (docs/PORT.md, "Widescreen"): with the frame's scissor,
       2D (the same w at the three vertices: an orthographic projection's)
       that spans the scissor, to within a pixel, is widened to the wide
       image's edges, its corners at the scissor's edges moved out, its
       attributes continuing as their planes have them (the corners' are
       evaluated below); anything else reaching past the scissor's edges is
       the world in the sides */
    if (gl_off && wide_scissor()) {
        double lo = px[0], hi = px[0];
        double sx0 = gs.sc_xh / 4.0, sx1 = gs.sc_xl / 4.0;
        for (int i = 1; i < m; i++) {
            lo = px[i] < lo ? px[i] : lo;
            hi = px[i] > hi ? px[i] : hi;
        }
        if (gfx_hle_tri_flat_w && lo <= sx0 + 1.0 && hi >= sx1 - 1.0) {
            for (int i = 0; i < m; i++) {
                if (px[i] <= lo + 1e-3)
                    px[i] = -gl_off < px[i] ? -gl_off : px[i];
                else if (px[i] >= hi - 1e-3)
                    px[i] = TW + gl_off > px[i] ? TW + gl_off : px[i];
            }
            gl_wide_sides();
        } else if (lo < sx0 || hi > sx1)
            gl_wide_sides();
    }
    /* (the samples at the RDP's places: none; else a sixteenth, the
       driver's eight at odd sixteenths covered as the RDP's at quarters;
       0.125, the samples' centres together, gave more pixels off) */
    double shift = gl_rdp_samples || gl_scale > 1 ? 0.0 : 0.0625;
    /* (multisampled, a FORCE_BL triangle that blends with the memory: the
       box of the pixels it may touch, the shader taking their coverage
       from the edges and writing all their samples) */
    int last = cyc == 1 ? 0 : 2, box = 0;
    if (gl_samples && gl_scale == 1 && (gs.om_l >> 14 & 1) &&
        (((gs.om_l >> (28 + last)) & 3) == 1 || ((gs.om_l >> (20 + last)) & 3) == 1)) {
        double lo = px[0], hi = px[0];
        for (int i = 1; i < m; i++) {
            if (px[i] < lo) lo = px[i];
            if (px[i] > hi) hi = px[i];
        }
        lo = lo < -1 ? -1 : lo;
        hi = hi > TW + 1 ? TW + 1 : hi;
        int x0 = (int)floor(lo), x1 = (int)floor(hi) + 1, y0 = (int)floor(yt), y1 = (int)ceil(yb);
        x0 = x0 < 0 ? 0 : x0;
        y0 = y0 < 0 ? 0 : y0;
        x1 = x1 > TW ? TW : x1;
        y1 = y1 > TH ? TH : y1;
        if (x0 >= x1 || y0 >= y1)
            return;
        m = 4;
        px[0] = px[3] = x0;
        px[1] = px[2] = x1;
        py[0] = py[1] = y0;
        py[2] = py[3] = y1;
        shift = 0;
        box = 4;
    } else if (gl_list) {
        /* (the fragment lists: the pixels the exact path draws it over, its
           edges' extremes in its rows within the scissor, gfx_gl.c's
           gl_tri; a polygon of the edges' corners, grown, missed pixels
           where the edges cross, as the RDP draws them) */
        int ylo = yh > gs.sc_yh ? yh : gs.sc_yh, yhi = yl < gs.sc_yl ? yl : gs.sc_yl;
        if (ylo >= yhi)
            return;
        double xs[6];
        int ymr = ym < ylo ? ylo : ym > yhi ? yhi : ym;
        xs[0] = (double)xh + (double)(ylo - yhb) * dxhdy;
        xs[1] = (double)xh + (double)(yhi - yhb) * dxhdy;
        xs[2] = (double)xm + (double)(ylo - yhb) * dxmdy;
        xs[3] = (double)xm + (double)(ymr - yhb) * dxmdy;
        xs[4] = (double)xl + (double)(ymr - ym) * dxldy;
        xs[5] = (double)xl + (double)(yhi - ym) * dxldy;
        double lo = xs[0], hi = xs[0];
        for (int i = 1; i < 6; i++) {
            lo = xs[i] < lo ? xs[i] : lo;
            hi = xs[i] > hi ? xs[i] : hi;
        }
        lo /= 32768.0;
        hi /= 32768.0;
        int sx0 = gs.sc_xh >> 2, sx1 = (gs.sc_xl + 3) >> 2;
        int x0 = lo < -4096 ? sx0 : (int)lo - 1, x1 = hi > 4096 ? sx1 : (int)hi + 2;
        int y0 = ylo >> 2, y1 = (yhi + 3) >> 2;
        x0 = x0 < sx0 ? sx0 : x0;
        x0 = x0 < 0 ? 0 : x0 > TW ? TW : x0;
        x1 = x1 > sx1 ? sx1 : x1;
        x1 = x1 < 0 ? 0 : x1 > TW ? TW : x1;
        y0 = y0 < 0 ? 0 : y0 > TH ? TH : y0;
        y1 = y1 < 0 ? 0 : y1 > TH ? TH : y1;
        if (x0 >= x1 || y0 >= y1)
            return;
        m = 4;
        px[0] = px[3] = x0;
        px[1] = px[2] = x1;
        py[0] = py[1] = y0;
        py[2] = py[3] = y1;
        shift = 0;
    } else if (gl_samples && sample_mask && gl_scale == 1) {
        /* (the samples the shader picks: the polygon larger, each edge
           moved out by grow, its corners kept within its box as large) */
        m = grow_poly(px, py, m, grow);
        if (m < 3)
            return;
        shift = 0;
    }
    /* the depth's slope, as gfx_soft.c's dz (the decal's slack) */
    int dzx = (ax[7] >> 16) & 0xFFFF, dzy = (ay[7] >> 16) & 0xFFFF;
    uint32_t dz = gl_dz_pix((uint32_t)(((dzy & 0x8000) ? (~dzy & 0x7FFF) : dzy) +
                                       ((dzx & 0x8000) ? (~dzx & 0x7FFF) : dzx)) & 0xFFFF);
    int prim_z = (gs.om_l >> 2) & 1;
    if (prim_z)
        dz = gs.prim_dz;
    float slack = (float)(top_bit(dz & 0xFFFF) << 3) / 262143.0f;
    /* (the records it may make: its box's pixels) */
    double blo[2] = { px[0], py[0] }, bhi[2] = { px[0], py[0] };
    for (int i = 1; i < m; i++) {
        blo[0] = px[i] < blo[0] ? px[i] : blo[0];
        blo[1] = py[i] < blo[1] ? py[i] : blo[1];
        bhi[0] = px[i] > bhi[0] ? px[i] : bhi[0];
        bhi[1] = py[i] > bhi[1] ? py[i] : bhi[1];
    }
    double bw = fmin(ceil(bhi[0]), TW) - fmax(floor(blo[0]), 0), bh = fmin(ceil(bhi[1]), TH) - fmax(floor(blo[1]), 0);
    int area = bw > 0 && bh > 0 ? (int)(bw * bh) : 0;
    FVtx *v = glf_begin(K_TRI, tile, 3 * (m - 2), area);
    /* each corner's attributes: the RDP steps them from the major edge's
       start (the line yh is on) along the edge and across, a pixel's at
       its top left corner; GL's pixel is drawn where its centre is covered
       (the corners an eighth of a pixel down and right) and interpolates
       there */
    FVtx c[16];
    double y0 = (double)(yh >> 2);
    double shx = shift, shy = shift;
    for (int i = 0; i < m; i++) {
        FVtx *o = &c[i];
        o->x = (float)(px[i] + shx);
        o->y = (float)(py[i] + shy);
        double X = px[i] + shx - 0.5, Y = py[i] + shy - 0.5, dy = Y - y0;
        double dx = X - (xh + dy * 4.0 * dxhdy) / 32768.0;
        double a[8];
        for (int k = 0; k < 8; k++)
            a[k] = (double)at[k] + (double)ae[k] * dy + (double)ax[k] * dx;
        for (int k = 0; k < 4; k++)
            o->c[k] = (float)(a[k] / 65536.0);
        o->s = (float)(a[4] / 65536.0);
        o->t = (float)(a[5] / 65536.0);
        o->w = (float)(a[6] / 65536.0);
        o->tex = (op & 2) ? 1.0f : 0.0f;
        o->z = prim_z ? (float)(gs.prim_z & 0x3FFFF) / 262143.0f : (float)(a[7] / 8192.0 / 262143.0);
        o->dz = slack;
        o->e[0][0] = yl; o->e[0][1] = ym; o->e[0][2] = yh;
        /* (the fragment lists: the exact shader's flags, the texture's at
           4, and dz) */
        if (gl_list)
            o->e[0][3] = (int32_t)((w[0] >> 23) & 1) | (op & 7) << 1 | (((w[0] >> 23) & 1) == (w[5] >> 31)) << 4;
        else
            o->e[0][3] = (int32_t)((w[0] >> 23) & 1) | 2 | box | (((w[0] >> 23) & 1) == (w[5] >> 31)) << 4;
        o->e[1][0] = xl; o->e[1][1] = dxldy; o->e[1][2] = xh; o->e[1][3] = dxhdy;
        o->e[2][0] = xm; o->e[2][1] = dxmdy; o->e[2][2] = gl_list ? (int32_t)dz : 0; o->e[2][3] = 0;
        o->seq = seq;
        o->st = v[0].st;
        o->pad[0] = o->pad[1] = 0;
        for (int k = 0; k < 8; k++) {
            o->a[k][0] = at[k]; o->a[k][1] = ax[k]; o->a[k][2] = ae[k]; o->a[k][3] = ay[k];
        }
    }
    for (int i = 1; i + 1 < m; i++) {
        *v++ = c[0];
        *v++ = c[i];
        *v++ = c[i + 1];
    }
}

/* a rectangle in one or two cycles: the triangle command the RDP makes of
   it (gfx_soft.c's rect_tri; widescreen: xh may be negative, a wide
   fill's) */
static void rect_tri(uint32_t xl, uint32_t yl, uint32_t xh, uint32_t yh, int tile, const int *st) {
    int flat_w = gfx_hle_tri_flat_w;
    gfx_hle_tri_flat_w = 0;             /* (not the front end's triangle) */
    uint32_t w[24] = { 0 };
    w[0] = (uint32_t)(st ? 0x0A : 0x08) << 24 | 1u << 23 | (uint32_t)tile << 16 | yl;
    w[1] = yl << 16 | yh;
    w[2] = w[6] = (xl >> 2) << 16 | (xl & 3) << 14;
    w[4] = (xh >> 2) << 16 | (xh & 3) << 14;
    if (st) {
        uint32_t *p = w + 8;
        p[0] = (uint32_t)st[0] << 16 | ((uint32_t)st[1] & 0xFFFF);
        p[2] = (uint32_t)(st[2] >> 5) << 16 | ((uint32_t)(st[3] >> 5) & 0xFFFF);
        p[6] = (uint32_t)(st[2] & 31) << 27 | (uint32_t)(st[3] & 31) << 11;
        p[8] = p[10] = (uint32_t)(st[4] >> 5) << 16 | ((uint32_t)(st[5] >> 5) & 0xFFFF);
        p[12] = p[14] = (uint32_t)(st[4] & 31) << 27 | (uint32_t)(st[5] & 31) << 11;
    }
    glf_tri(w);
    gfx_hle_tri_flat_w = flat_w;
}

/* widescreen: a fill over the frame (b, whole pixels; with the frame's
   scissor) made the wide image's */
static void wide_box(int *b) {
    if (gl_off && wide_scissor() && b[0] <= WIDE_EDGE && b[2] >= TW - WIDE_EDGE) {
        b[0] = -gl_off;
        b[2] = TW + gl_off;
        gl_wide_sides();
    }
}

/* a quad over whole pixels (fill and copy modes), s and t at its corners */
static void quad(int kind, int tile, const int *b, const float *s, const float *t, const int32_t *a01) {
    FVtx *v = glf_begin(kind, tile, 6, (b[2] - b[0]) * (b[3] - b[1]));
    static const int ci[6] = { 0, 1, 2, 0, 2, 3 };
    uint32_t st = v[0].st;
    for (int i = 0; i < 6; i++) {
        int k = ci[i];
        FVtx *o = &v[i];
        memset(o, 0, sizeof *o);
        o->st = st;
        if (a01)
            memcpy(o->a, a01, sizeof(int32_t[2][4]));
        o->x = (float)(k == 1 || k == 2 ? b[2] : b[0]);
        o->y = (float)(k >= 2 ? b[3] : b[1]);
        o->s = s ? s[k] : 0.0f;
        o->t = t ? t[k] : 0.0f;
        o->seq = seq;
    }
}

void glf_fill_rect(uint32_t w0, uint32_t w1) {
    int cyc = (gs.om_h >> 20) & 3;
    int b[4];
    if (cyc == 3 && gl_z_target()) {
        if (gl_whole_box((w1 >> 12) & 0xFFF, w1 & 0xFFF, (w0 >> 12) & 0xFFF, w0 & 0xFFF, b)) {
            wide_box(b);
            quad(K_ZFILL, 0, b, NULL, NULL, NULL);
        }
        return;
    }
    if (!gl_target()) {
        if (!gl_twin)
            gfx_soft.fill_rect(w0, w1);
        return;
    }
    if (cyc < 2) {
        uint32_t xl = (w0 >> 12) & 0xFFF, xh = (w1 >> 12) & 0xFFF;
        /* (widescreen: over the frame, the wide image's: the fades) */
        if (gl_off && wide_scissor() && xh <= WIDE_EDGE << 2 && xl >= (TW - WIDE_EDGE - 1) << 2) {
            xh = (uint32_t)(-gl_off * 4);
            xl = (uint32_t)((TW + gl_off) * 4);
            gl_wide_sides();
        }
        rect_tri(xl, w0 & 0xFFF, xh, w1 & 0xFFF, 0, NULL);
        return;
    }
    if (cyc != 3 || !gl_whole_box((w1 >> 12) & 0xFFF, w1 & 0xFFF, (w0 >> 12) & 0xFFF, w0 & 0xFFF, b))
        return;
    wide_box(b);
    quad(K_FILL, 0, b, NULL, NULL, NULL);
}

/* widescreen: a texture rectangle over the frame (columns xh to xr, its
   last, which it then draws over; rows y0 to y1), a full-screen picture's strip:
   the sides beside it black, so that the picture is pillarboxed instead
   of framed by what was there (the legal screen's white fill) */
static void wide_band(int xh, int xr, int y0, int y1) {
    if (!gl_off || !wide_scissor() || xh > WIDE_EDGE || xr < TW - WIDE_EDGE)
        return;
    y0 = y0 < gs.sc_yh >> 2 ? gs.sc_yh >> 2 : y0;
    y1 = y1 > (gs.sc_yl + 3) >> 2 ? (gs.sc_yl + 3) >> 2 : y1;
    if (y0 >= y1)
        return;
    uint32_t fill = gs.fill;
    gs.fill = 0x00010001u;              /* (black, its coverage full) */
    int b[2][4] = { { -gl_off, y0, xh, y1 }, { xr, y0, TW + gl_off, y1 } };
    for (int k = 0; k < 2; k++)
        if (b[k][0] < b[k][2])
            quad(K_FILL, 0, b[k], NULL, NULL, NULL);
    gs.fill = fill;
}

/* widescreen: the backdrops' panoramas that wrap.  A panorama that
   scrolls with the camera is drawn as two pieces of one tile side by side,
   the left one ending at the tile's last texel and the right one starting
   at its first: the game's own evidence that the texture wraps there
   (wrap_see, from the frame's rectangles before the world, wrap_rects).
   Those tiles (their image and columns: wrap_known) are continued into
   the sides by wrapping, the panorama as the game would show it, instead
   of mirrored. */
typedef struct {
    const uint8_t *timg;
    int sl, sh;
} WrapKey;
typedef struct {
    WrapKey k;
    int xh, xl, yh, yl, s_first, s_end;
} WrapRect;
#define WRAP_N 32
static WrapKey wrap_known[16];
static int wrap_nknown, wrap_next;
static WrapRect wrap_rects[WRAP_N];
static int wrap_nrects;
static unsigned wrap_vi = ~0u;
static int wrap_is(const WrapKey *k) {
    for (int i = 0; i < wrap_nknown; i++)
        if (!memcmp(&wrap_known[i], k, sizeof *k))
            return 1;
    return 0;
}
static void wrap_see(const WrapKey *k, int xh, int xl, int yh, int yl, int s0, int dsdx) {
    if (wrap_vi != host_vi_count) {
        wrap_vi = host_vi_count;
        wrap_nrects = 0;
    }
    WrapRect r = { *k, xh, xl, yh, yl, s0, s0 + dsdx * (xl - xh) / 128 };
    int first = k->sl * 8, end = (k->sh + 4) * 8;
    for (int i = 0; i < wrap_nrects; i++) {
        const WrapRect *o = &wrap_rects[i];
        if (memcmp(&o->k, k, sizeof *k) || o->yh != yh || o->yl != yl)
            continue;
        const WrapRect *a = o->xl == xh ? o : xl == o->xh ? &r : NULL, *b = a == o ? &r : o;
        if (a && abs(a->s_end - end) <= 32 && abs(b->s_first - first) <= 32 && !wrap_is(k)) {
            if (host_verbose)
                host_log("gl: widescreen: a backdrop's panorama wraps (%d texels; retrace %u)\n",
                         (k->sh - k->sl) / 4 + 1, host_vi_count);
            wrap_known[wrap_next] = *k;
            wrap_next = (wrap_next + 1) % 16;
            wrap_nknown += wrap_nknown < 16;
        }
    }
    if (wrap_nrects < WRAP_N)
        wrap_rects[wrap_nrects++] = r;
}

/* widescreen: the last bosses' after-image (136 to 141) is the frame
   before blended over this one, after the world, in texture rectangles of
   two rows over the frame, each loaded from that frame's color image.
   TMEM holds only its 320 columns, so the sides take theirs from its wide
   picture (gl_image_hi): reduced to the N64's pixels (a sample a pixel, as
   the 4:3 reduction, but whole, not dithered and cut to five bits a
   channel as the readers' image is: the scaled picture's colors) into a
   texture GW x 240 (aft_wide, once a retrace), which the whole rectangle
   samples as the tile, its middle too (TMEM's texels are the readers'
   image's, dithered at the N64's pixel), through the same combiner and
   blender. */
static GLuint aft_prog, aft_fbo, aft_vao, aft_tex, aft_src;
static GLint aft_u_s;
static int aft_w, aft_twin;
static unsigned aft_vi = ~0u;
static GLuint aft_wide(GLuint hi) {
    if (hi == aft_src && aft_vi == host_vi_count && aft_w == GW && aft_twin == gl_twin)
        return aft_tex;
    if (!aft_prog) {
        static const char *fs =
            "uniform sampler2D u_hi;\n"
            "uniform int u_s;\n"
            "layout(location = 0) out uvec4 o;\n"
            "void main() {\n"
            "    uvec3 c = uvec3(texelFetch(u_hi, ivec2(gl_FragCoord.xy) * u_s + u_s / 2, 0).rgb * 255.0 + 0.5);\n"
            "    o = uvec4(c, 255u);\n"
            "}\n";
        const char *uv[1] = { up_vs_src }, *uf[1] = { fs };
        aft_prog = gl_link(gl_compile(GL_VERTEX_SHADER, 1, uv), gl_compile(GL_FRAGMENT_SHADER, 1, uf));
        glUseProgram(aft_prog);
        glUniform1i(glGetUniformLocation(aft_prog, "u_hi"), 5);
        aft_u_s = glGetUniformLocation(aft_prog, "u_s");
        glGenFramebuffers(1, &aft_fbo);
        glGenVertexArrays(1, &aft_vao);
        glGenTextures(1, &aft_tex);
    }
    GLint fb, rfb, vp[4], pr, va, at, tb;
    GLboolean sc = glIsEnabled(GL_SCISSOR_TEST), bl = glIsEnabled(GL_BLEND), dt = glIsEnabled(GL_DEPTH_TEST);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &fb);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &rfb);
    glGetIntegerv(GL_VIEWPORT, vp);
    glGetIntegerv(GL_CURRENT_PROGRAM, &pr);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &va);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &at);
    glActiveTexture(GL_TEXTURE5);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &tb);
    if (aft_w != GW) {
        glBindTexture(GL_TEXTURE_2D, aft_tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8UI, GW, TH, 0, GL_RGBA_INTEGER, GL_UNSIGNED_BYTE, NULL);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        aft_w = GW;
    }
    glBindTexture(GL_TEXTURE_2D, hi);
    glBindFramebuffer(GL_FRAMEBUFFER, aft_fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, aft_tex, 0);
    static const GLenum c0[1] = { GL_COLOR_ATTACHMENT0 };
    glDrawBuffers(1, c0);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glViewport(0, 0, GW, TH);
    glUseProgram(aft_prog);
    glUniform1i(aft_u_s, gl_scale);
    glBindVertexArray(aft_vao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindTexture(GL_TEXTURE_2D, (GLuint)tb);
    glActiveTexture((GLenum)at);
    glBindVertexArray((GLuint)va);
    glUseProgram((GLuint)pr);
    glViewport(vp[0], vp[1], vp[2], vp[3]);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)fb);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)rfb);
    if (sc)
        glEnable(GL_SCISSOR_TEST);
    if (bl)
        glEnable(GL_BLEND);
    if (dt)
        glEnable(GL_DEPTH_TEST);
    aft_src = hi;
    aft_vi = host_vi_count;
    aft_twin = gl_twin;
    return aft_tex;
}

/* (scaled) the image the readers read (RDRAM's syncs, the screen
   captures, the VI's picture: --hash, --screenshot) from the scaled
   resolve: its middle 320 columns reduced to the N64's pixels, a sample a
   pixel (the middle of the pixel's SCALE x SCALE, as the linear blit it
   replaces: two by two averaged at an even scale), then dithered and cut
   to 5 bits a channel as the RDP leaves its color image (the magic square,
   the game's only RGB dither), since the scaled images keep the color
   whole and undithered.  Into the draw framebuffer bound (the image's
   texture, TW x TH). */
static GLuint rd_prog, rd_vao;
static GLint rd_u_s, rd_u_off;
void glf_reduce(GLuint hi) {
    if (!rd_prog) {
        static const char *fs =
            "uniform sampler2D u_hi;\n"
            "uniform int u_s, u_off;\n"
            "layout(location = 0) out vec4 o;\n"
            "const int dmagic[16] = int[16](0, 6, 1, 7, 4, 2, 5, 3, 3, 5, 2, 4, 7, 1, 6, 0);\n"
            "void main() {\n"
            "    ivec2 p = ivec2(gl_FragCoord.xy), b = (p + ivec2(u_off, 0)) * u_s;\n"
            "    int s0 = (u_s - 1) / 2, s1 = u_s / 2;\n"
            "    vec4 c = (texelFetch(u_hi, b + ivec2(s0, s0), 0) + texelFetch(u_hi, b + ivec2(s1, s0), 0) +\n"
            "              texelFetch(u_hi, b + ivec2(s0, s1), 0) + texelFetch(u_hi, b + ivec2(s1, s1), 0)) * 0.25;\n"
            "    ivec3 v = ivec3(c.rgb * 255.0 + 0.5);\n"
            "    int cd = dmagic[(p.y & 3) * 4 + (p.x & 3)];\n"
            "    for (int k = 0; k < 3; k++)\n"
            "        if ((v[k] & 7) > cd) v[k] = v[k] > 247 ? 255 : (v[k] & 0xF8) + 8;\n"
            "    o = vec4(vec3((v >> 3) << 3) / 255.0, c.a);\n"
            "}\n";
        const char *uv[1] = { up_vs_src }, *uf[1] = { fs };
        rd_prog = gl_link(gl_compile(GL_VERTEX_SHADER, 1, uv), gl_compile(GL_FRAGMENT_SHADER, 1, uf));
        glUseProgram(rd_prog);
        glUniform1i(glGetUniformLocation(rd_prog, "u_hi"), 5);
        rd_u_s = glGetUniformLocation(rd_prog, "u_s");
        rd_u_off = glGetUniformLocation(rd_prog, "u_off");
        glGenVertexArrays(1, &rd_vao);
    }
    GLint vp[4], pr, va, at, tb;
    GLboolean sc = glIsEnabled(GL_SCISSOR_TEST), bl = glIsEnabled(GL_BLEND), dt = glIsEnabled(GL_DEPTH_TEST);
#ifdef PORT_GLES
    /* (WebGL 2: glf_resolve, just before, left the mask all on; WebGL's
       getParameter for it was 3% of the page's thread) */
    static const GLboolean cm[4] = { GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE };
#else
    GLboolean cm[4];
    glGetBooleani_v(GL_COLOR_WRITEMASK, 0, cm);
#endif
    glGetIntegerv(GL_VIEWPORT, vp);
    glGetIntegerv(GL_CURRENT_PROGRAM, &pr);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &va);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &at);
    glActiveTexture(GL_TEXTURE5);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &tb);
    glBindTexture(GL_TEXTURE_2D, hi);
    static const GLenum c0[1] = { GL_COLOR_ATTACHMENT0 };
    glDrawBuffers(1, c0);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glColorMaski(0, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glViewport(0, 0, TW, TH);
    glUseProgram(rd_prog);
    glUniform1i(rd_u_s, gl_scale);
    glUniform1i(rd_u_off, gl_off);
    glBindVertexArray(rd_vao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindTexture(GL_TEXTURE_2D, (GLuint)tb);
    glActiveTexture((GLenum)at);
    glBindVertexArray((GLuint)va);
    glUseProgram((GLuint)pr);
    glViewport(vp[0], vp[1], vp[2], vp[3]);
    glColorMaski(0, cm[0], cm[1], cm[2], cm[3]);
    if (sc)
        glEnable(GL_SCISSOR_TEST);
    if (bl)
        glEnable(GL_BLEND);
    if (dt)
        glEnable(GL_DEPTH_TEST);
}

void glf_tex_rect(uint32_t w0, uint32_t w1, uint32_t h1, uint32_t h2, int flip) {
    if (!gl_target()) {
        if (!gl_twin)
            gfx_soft.tex_rect(w0, w1, h1, h2, flip);
        return;
    }
    int xl = (w0 >> 12) & 0xFFF, yl = w0 & 0xFFF;
    int xh = (w1 >> 12) & 0xFFF, yh = w1 & 0xFFF;
    int tile = (w1 >> 24) & 7;
    int s0 = (int16_t)(h1 >> 16), t0 = (int16_t)(h1 & 0xFFFF);
    int dsdx = (int16_t)(h2 >> 16), dtdy = (int16_t)(h2 & 0xFFFF);
    int cyc = (gs.om_h >> 20) & 3;
    /* (widescreen: the HUD moved to its side) */
    if (cyc < 2) {
        int d = hud_shift(xh, yh, xl, yl, flip);
        if (d) {
            xh += d * 4;
            xl += d * 4;
            gl_wide_sides();
        }
    }
    int back = !flip && cyc <= 2 && wb_backdrop();
    WrapKey wk = { gs.timg, gs.tile[tile].sl, gs.tile[tile].sh };
    if (gl_off && !flip && cyc < 2 && wide_scissor() && !wb_world() && dsdx > 0)
        wrap_see(&wk, xh, xl, yh, yl, s0, dsdx);
    int wrap = back && cyc < 2 && dsdx > 0 && wrap_is(&wk);
    /* (the after-image: a rectangle over the frame after the world, its
       texels a pixel each from a color image the GPU drew; scaled, at 4:3
       too) */
    GLuint aft_hi = 0;
    int aft_row = 0, aft_col = -1;
    const GfxTile *tt = &gs.tile[tile];
    if (gl_scale > 1 && cyc < 2 && !flip && wide_scissor() && wb_world() && xh <= WIDE_EDGE * 4 &&
        xl >= (TW - WIDE_EDGE) * 4 && dsdx == 0x400 && dtdy == 0x400 && !tt->sl && !tt->tl && !tt->masks &&
        !tt->shifts && !tt->shiftt)
        aft_hi = gl_image_hi(gs.timg, &aft_row, &aft_col);
    if (back || (gl_off && wb_world()))
        ;
    else if (cyc < 2)
        wide_band(xh >> 2, xl >> 2, yh >> 2, (yl + 3) >> 2);
    else if (cyc == 2)
        wide_band(xh >> 2, xl >> 2, yh >> 2, (yl >> 2) + 1);
    if (cyc < 2) {
        int st[6] = { s0, t0, flip ? 0 : dsdx, flip ? dtdy : 0, flip ? dsdx : 0, flip ? 0 : dtdy };
        if (!aft_hi || aft_col)
            rect_tri((uint32_t)xl, (uint32_t)yl, (uint32_t)xh, (uint32_t)yh, tile, st);
        /* (a backdrop: what it draws in the frame's outer columns, as
           wide as a side, mirrored into the side beyond them, its s
           running back from the edge: the sky or the panorama continues
           without a seam, from the texels the rectangle loaded) */
        if (aft_hi && !aft_col) {
            ov_tex = aft_wide(aft_hi);
            memset(ov_tile, 0, sizeof ov_tile);
            ov_tile[1][0] = ov_tile[1][1] = 2;
            ov_tile[2][0] = (GW - 1) * 4;
            ov_tile[2][1] = (TH - 1) * 4;
            have_hash = 0;
            {
                int x = -gl_off * 4, x_end = (TW + gl_off) * 4;
                int as[6] = { s0 + (x - xh) * 8 + gl_off * 32, t0 + aft_row * 32, dsdx, 0, 0, dtdy };
                rect_tri((uint32_t)x_end, (uint32_t)yl, (uint32_t)x, (uint32_t)yh, tile, as);
            }
            ov_tex = 0;
            have_hash = 0;
            gl_wide_sides();
        }
        /* (a panorama that wraps: continued past the frame's edge it
           reaches, a piece a turn of the tile) */
        for (int k = 0; wrap && k < 2; k++) {
            if (k ? xl < (TW - WIDE_EDGE) * 4 : xh > WIDE_EDGE * 4)
                continue;
            int x = k ? xl : -gl_off * 4, x_end = k ? (TW + gl_off) * 4 : xh;
            int first = gs.tile[tile].sl * 8, period = (gs.tile[tile].sh - gs.tile[tile].sl + 4) * 8;
            while (x < x_end) {
                int sx = s0 + (int)floor((double)dsdx * (x - xh) / 128.0);
                sx = first + ((sx - first) % period + period) % period;
                int nx = x + (int)ceil((double)(first + period - sx) * 128.0 / dsdx);
                nx = nx <= x ? x + 1 : nx > x_end ? x_end : nx;
                int ws[6] = { sx, t0, dsdx, 0, 0, dtdy };
                rect_tri((uint32_t)nx, (uint32_t)yl, (uint32_t)x, (uint32_t)yh, tile, ws);
                x = nx;
            }
            gl_wide_sides();
        }
        for (int k = 0; back && !wrap && k < 2; k++) {
            int e = gl_off * 4, lo = k ? TW * 4 - e : 0, hi = k ? TW * 4 : e;
            int a = xh > lo ? xh : lo, c = xl < hi ? xl : hi;
            if (a >= c)
                continue;
            int m = k ? TW * 8 : 0;
            /* (s at the pixels' corners, as the RDP steps it: the pixel
               left of the mirrored edge takes the texel right of it) */
            int ms[6] = { s0 + dsdx * (c - xh) / 128 - dsdx / 32, t0, -dsdx, 0, 0, dtdy };
            rect_tri((uint32_t)(m - a), (uint32_t)yl, (uint32_t)(m - c), (uint32_t)yh, tile, ms);
            gl_wide_sides();
        }
        return;
    }
    int b[4];
    if (cyc != 2 || !gl_whole_box(xh, yh, xl, yl, b))
        return;
    /* (a backdrop in copy mode: mirrored as above, by whole pixels, a
       pixel's texel the one of the pixel it mirrors) */
    for (int k = 0; back && k < 2; k++) {
        int lo = k ? TW - gl_off : 0, hi = k ? TW : gl_off;
        int a = (xh >> 2) > lo ? xh >> 2 : lo, c = (xl >> 2) + 1 < hi ? (xl >> 2) + 1 : hi;
        if (a >= c)
            continue;
        int m = k ? 2 * TW : 0;
        int mb[4] = { m - c, b[1], m - a, b[3] };
        float s[4], t[4];
        for (int j = 0; j < 4; j++) {
            float x = (float)(m - (j == 1 || j == 2 ? mb[2] : mb[0])) - (float)(xh >> 2) - 0.5f;
            float dy = (float)((j >= 2 ? b[3] : b[1]) - (yh >> 2)) - 0.5f;
            s[j] = (float)s0 + (float)(dsdx >> 2) * x / 32.0f;
            t[j] = (float)t0 + (float)dtdy * dy / 32.0f;
        }
        int32_t a01[2][4] = { { xh >> 2, yh >> 2, s0, t0 }, { dsdx >> 2, dtdy, flip, 0 } };
        quad(K_COPY, tile, mb, s, t, &a01[0][0]);
        gl_wide_sides();
    }
    /* copy mode: a texel a pixel from (s0, t0) at the rectangle's corner
       (s10.5; dsdx four times its step) */
    float s[4], t[4];
    for (int k = 0; k < 4; k++) {
        float dx = (float)((k == 1 || k == 2 ? b[2] : b[0]) - (xh >> 2)) - 0.5f;
        float dy = (float)((k >= 2 ? b[3] : b[1]) - (yh >> 2)) - 0.5f;
        s[k] = (float)s0 + (float)(dsdx >> 2) * (flip ? dy : dx) / 32.0f;
        t[k] = (float)t0 + (float)dtdy * (flip ? dx : dy) / 32.0f;
    }
    /* (the exact shader's: the corner, s and t there, the steps, the flip) */
    int32_t a01[2][4] = { { xh >> 2, yh >> 2, s0, t0 }, { dsdx >> 2, dtdy, flip, 0 } };
    quad(K_COPY, tile, b, s, t, &a01[0][0]);
}

#endif
