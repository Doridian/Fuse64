/*
 * What the OpenGL back end's two paths share (gfx_gl.c; docs/PORT.md, "The
 * OpenGL renderer"): the exact one (--renderer gl, gfx_gl.c's shader) and
 * the approximate one (--renderer gl-fast, gfx_glfast.c: the GPU's own
 * rasterizer, depth test and blending).  Both keep the game's images as
 * gfx_gl.c's textures (read back where something reads RDRAM), decode the
 * tiles with its texture cache, take their uniforms from its draw state,
 * and make the VI's picture with its shaders.
 */
#ifndef GFX_GL_INT_H
#define GFX_GL_INT_H

#include <stdint.h>

#ifdef __EMSCRIPTEN__
/* WebGL 2 (the page: docs/PORT.md, "WebGL 2"): OpenGL ES 3.0 through
   emscripten, the SDL window's context, GLSL ES 3.00 (gl_compile's
   prologue).  Only the approximate path scaled runs there (gfx.c's
   host_gfx_webgl: ES 3.0 has no multisampled textures, image load/store,
   storage buffers, framebuffer fetch or texture barriers): its
   multisampled images are renderbuffers, resolved by a blit (GL_MS_RB),
   and what reads the images back reads them at once (no mapped buffers).
   What the exact path calls that ES 3.0 lacks stops the program if it is
   reached anyway. */
#define PORT_GLES 1
#include <GLES3/gl3.h>
void gl_es_missing(const char *what, ...);
int gl_es_has_ext(const char *name);
#define epoxy_gl_version() 30
#define epoxy_has_gl_extension(n) gl_es_has_ext(n)
/* (index 0 only: the multisampled images have no second attachment here) */
#define glColorMaski(i, r, g, b, a) ((i) == 0 ? glColorMask(r, g, b, a) : (void)0)
#define glEnablei(cap, i) ((i) == 0 ? glEnable(cap) : (void)0)
#define glDisablei(cap, i) ((i) == 0 ? glDisable(cap) : (void)0)
#define glGetBooleani_v(p, i, v) glGetBooleanv(p, v)
#define GL_DEPTH_CLAMP 0x864F           /* EXT_depth_clamp, where the browser has it */
#define GL_SRC1_ALPHA 0x8589
#define GL_TEXTURE_2D_MULTISAMPLE 0x9100
#define GL_SAMPLE_POSITION 0x8E50
#define GL_FRAMEBUFFER_PROGRAMMABLE_SAMPLE_LOCATIONS_ARB 0x9342
#define glTexImage2DMultisample(...) gl_es_missing("glTexImage2DMultisample", __VA_ARGS__)
#define glGetMultisamplefv(...) gl_es_missing("glGetMultisamplefv", __VA_ARGS__)
#define glTextureBarrier() gl_es_missing("glTextureBarrier")
#define glDrawArraysInstancedBaseInstance(...) gl_es_missing("glDrawArraysInstancedBaseInstance", __VA_ARGS__)
#define glFramebufferParameteri(...) gl_es_missing("glFramebufferParameteri", __VA_ARGS__)
#define glFramebufferSampleLocationsfvARB(...) gl_es_missing("glFramebufferSampleLocationsfvARB", __VA_ARGS__)
/* the multisampled images: renderbuffers, and their color only (no
   primitives' or writes' attachments: the scaled resolve is the samples'
   average, a blit); the shaders told (MS_RB) */
#define GL_MS_RB 1
#define GL_MS_DEFINE "#define MS_RB 1\n"
#define GL_MS_BUFS 1
#define GL_MS_ATTACH(tgt, att, t) glFramebufferRenderbuffer(tgt, att, GL_RENDERBUFFER, t)
#else
#include <epoxy/gl.h>

/* epoxy's gl.h brings windows.h on Windows, whose DrawState is a macro
 * (DrawStateA) */
#undef DrawState
#define GL_MS_DEFINE ""
#define GL_MS_BUFS 3
#define GL_MS_ATTACH(tgt, att, t) glFramebufferTexture2D(tgt, att, GL_TEXTURE_2D_MULTISAMPLE, t, 0)
#endif

#define TW 320
#define TH 240

/* widescreen (docs/PORT.md, "Widescreen"; the approximate path scaled):
   the images' columns each side of the game's 320 (0: 4:3), and the
   width they are drawn at, in the N64's pixels */
extern int gl_off;
#define GW (TW + 2 * gl_off)

/* the draw state's uniforms (u_st) */
enum {
    S_MODE,                     /* om_h, om_l, cycle type, flags (ST_*) */
    S_COL0, S_ALP0, S_COL1, S_ALP1, /* the combiner's slots (gfx.h's CC_*) */
    S_PRIM, S_ENV, S_BLEND, S_FOG,
    S_MISC,                     /* prim LOD, prim z, prim dz, fill */
    S_SCISSOR,                  /* x low and high in eighths, y low and high in quarters */
    S_TILE0,                    /* shift s t, mask s t; cm s t, sl tl; sh th */
    S_TILE1 = S_TILE0 + 3,
    S_SEED = S_TILE1 + 3,
    S_HD,                       /* a resource pack's higher-resolution textures: each tile's k (0: none) */
    S_N
};
/* S_MODE's flags: the memory read (the images' copies), the tiles
   sampled, the noise, the z compared */
enum { ST_MEM = 1, ST_TEX0 = 2, ST_TEX1 = 4, ST_NOISE = 8, ST_ZCMP = 16 };
/* the primitives' kinds */
enum { K_TRI, K_FILL, K_COPY, K_ZFILL };

typedef struct {
    int32_t st[S_N][4];
    GLuint tex[2];
    int cmask, amask, zmask;    /* what it writes: the color, the coverage, the z image */
    int mem;                    /* it reads the memory (the images as the batches before it left them) */
} DrawState;

/* ---- gfx_gl.c -------------------------------------------------------------------------------- */

extern int gl_fast;             /* the approximate path's run (the z image a depth texture) */
extern int gl_list;             /* (at 1x: each pixel's fragments kept, the z image the exact path's) */
extern const char *gl_fs_main;  /* GLSL: the exact path's pixel (with LIST: its fragment, kept) */
extern const char *gl_fs_lib;   /* GLSL: the tiles' sampling, the combiner's inputs, the noise */
GLuint gl_compile(GLenum type, int n, const char *const *src);
GLuint gl_link(GLuint vs, GLuint fs);
/* is the color image the GPU's? (attached to gl_fbo, with the z image if
   there is one; else the software back end draws); the z image's clear */
int gl_target(void);
int gl_z_target(void);
int gl_z_attached(void);
extern GLuint gl_fbo;
/* the approximate path's samples a pixel (0: not multisampled); the
   images drawn to resolved into their textures (at a flush's end) */
extern int gl_samples;
extern int gl_scale;            /* (the approximate path: its images' scale; 1, the N64's) */
extern int gl_rdp_samples;      /* (the samples at the RDP's places: ARB_sample_locations) */
void gl_resolve(void);
void gl_list_images(GLuint *c, GLuint *z);
/* the draw state of a primitive of this kind with gs's state now (its
   hash in *hash) */
const DrawState *gl_state(int kind, int tile, uint64_t *hash);
/* a primitive drawn to the color image and/or the z image */
void gl_drawn(int color, int z);
int gl_whole_box(int xh, int yh, int xl, int yl, int *b);
uint32_t gl_dz_pix(uint32_t sum);

/* ---- gfx_glfast.c --------------------------------------------------------------------------- */

void glf_init(void);
void glf_flush(void);
void glf_reset(void);
/* an image's texture (uploaded from RDRAM) into its multisampled copy (and
   its primitives' ids); the multisampled color image resolved into the
   framebuffer bound (its texture), the coverage as the RDP leaves it */
void glf_ms_upload(GLuint tex, GLuint ms, GLuint ms_id, GLuint ms_cnt, int z);
void glf_resolve(GLuint ms, GLuint ms_id, GLuint ms_cnt, GLuint ms_z);
void glf_ms_upload_hi(GLuint hi, GLuint ms, GLuint ms_id, GLuint ms_cnt);
void glf_tri(const uint32_t *w);
void glf_fill_rect(uint32_t w0, uint32_t w1);
void glf_tex_rect(uint32_t w0, uint32_t w1, uint32_t h1, uint32_t h2, int flip);
void glf_wide(void);            /* (gl_off changed: the shaders told) */
void glf_wide_twin(void);       /* (an in-between pass begins: its backdrops' frame) */
void glf_ms_black_sides(GLuint ms, GLuint ms_id, GLuint ms_cnt);     /* (widescreen: a frame's start) */
/* (widescreen) the color image drawn to has had its sides drawn in this
   retrace (else they are made black at the task's end: gfx_gl.c) */
void gl_wide_sides(void);
GLuint gl_image_hi(const uint8_t *p, int *row, int *col);  /* (scaled: the after-image) */
void glf_reduce(GLuint hi);     /* (scaled: the readers' image from the resolve, dithered as the RDP's) */
/* interpolation (gfx_gl.c; docs/PORT.md, "Interpolation"): an in-between
   pass is drawing (the primitives to the frame's color image go to the
   twin, the others are dropped) */
extern int gl_twin;

#endif
