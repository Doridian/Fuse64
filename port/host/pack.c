/*
 * Resource packs (docs/PORT.md, "Resource packs"; the format in
 * docs/ASSETS.md, "The pack"): the port takes a zip of the ROM's assets as
 * editable files (port/make_pack.py makes one from a ROM) and builds the
 * ROM's image from it at startup, as tools/rom.py and tools/assets.py build
 * do, so the rest of the port reads the image as it reads a ROM.  A pack
 * from an unmodified ROM gives back the ROM byte for byte: the asset
 * archive's pictures and models packed from their yaml and PNGs as
 * tools/assetlib/bm64image.py and bm64model.py pack them, the stage maps,
 * the stored tables and the sound from their yaml (and WAVs) as
 * bm64stage.py, bm64table.py and bm64sound.py do (an edited WAV encoded
 * again to VADPCM bit for bit as bm64sound.py's encode does), every LZSS
 * entry compressed again by Hudson's own encoder (pack_lzss.c, which is
 * tools/src/hudson_lzss.c), the archive laid out as assets.py's pack_bank
 * does.  Hudson's compression is lossless and the encoder exact, so an
 * edited entry is simply packed and compressed like the others: the game
 * inflates the edited bytes (only the archive's table of offsets moves
 * with a size that changed).  port/tools/pack_check.py checks this builder
 * against the Python tools.
 *
 * The model of it is DozerEncore's port/host/pack.c (the same author's,
 * AGPL-3.0); the formats are this game's.
 */
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "host.h"
#include "pack.h"

#include "../third_party/stb/stb_image.h"

#if defined(VERSION_JP)
#define PACK_VERSION "jp"
#elif defined(VERSION_EU)
#define PACK_VERSION "eu"
#else
#define PACK_VERSION "us"
#endif

/* ---- errors and buffers ---------------------------------------------------- */

static const char *pack_path;

static void __attribute__((noreturn, format(printf, 1, 2))) die(const char *fmt, ...) {
    char msg[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    host_fatal("pack %s: %s", pack_path, msg);
}

typedef struct {
    uint8_t *p;
    size_t n, cap;
} buf;

static void bput(buf *b, const void *p, size_t n) {
    if (b->n + n > b->cap) {
        b->cap = (b->n + n) * 2 + 256;
        b->p = realloc(b->p, b->cap);
        if (!b->p)
            die("out of memory");
    }
    if (n)
        memcpy(b->p + b->n, p, n);
    b->n += n;
}

static void bzeros(buf *b, size_t n) {
    static const uint8_t z[64];
    while (n) {
        size_t k = n < sizeof z ? n : sizeof z;
        bput(b, z, k);
        n -= k;
    }
}

static void bbe16(buf *b, uint32_t v) {
    uint8_t p[2] = { (uint8_t)(v >> 8), (uint8_t)v };
    bput(b, p, 2);
}

static void bbe32(buf *b, uint32_t v) {
    uint8_t p[4] = { (uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v };
    bput(b, p, 4);
}

static void be32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static uint32_t rbe32(const uint8_t *p) {
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static size_t align8(size_t x) { return (x + 7) & ~(size_t)7; }

/* ---- the pack's files and their YAML --------------------------------------- */

static pack_files *files;
static const char *cur_file;            /* the file being built, for messages */

static uint8_t *must_read(const char *name, size_t *len) {
    uint8_t *b = pack_read(files, name, len);
    if (!b)
        die("%s is missing (or the zip is damaged there)", name);
    return b;
}

static ynode *read_yaml(const char *name) {
    size_t len;
    char err[256];
    uint8_t *t = must_read(name, &len);
    ynode *y = yaml_parse((const char *)t, len, err, sizeof err);
    free(t);
    if (!y)
        die("%s: %s", name, err);
    return y;
}

static const char *str_of(const ynode *n, const char *what) {
    if (!n || n->type != Y_SCALAR)
        die("%s: %s isn't a scalar", cur_file, what);
    return n->str;
}

/* a number as Python's int(x, 0) reads the tools' strings ('0x3F800000'),
   or YAML's integers */
static long long int_of(const ynode *n, const char *what) {
    long long v;
    if (n && n->type == Y_SCALAR && !n->quoted && yint(n, &v))
        return v;
    const char *s = str_of(n, what);
    char *end;
    v = strtoll(s, &end, 0);
    if (!*s || *end)
        die("%s: %s isn't a number (%s)", cur_file, what, s);
    return v;
}

static int bool_of(const ynode *n) {
    const char *s = n && n->type == Y_SCALAR ? n->str : "";
    return !strcmp(s, "true") || !strcmp(s, "True") || !strcmp(s, "TRUE") || !strcmp(s, "yes") ||
           !strcmp(s, "Yes") || !strcmp(s, "on") || !strcmp(s, "On");
}

/* a float's bits as bm64model.py's y2f(): a quoted string is the bits,
   anything else a number, rounded to single precision */
static uint32_t float_of(const ynode *n, const char *what) {
    const char *s = str_of(n, what);
    if (n->quoted)
        return (uint32_t)int_of(n, what);
    float f;
    const char *t = s + (*s == '-' || *s == '+');
    if (!strcmp(t, ".inf") || !strcmp(t, ".Inf") || !strcmp(t, ".INF"))
        f = *s == '-' ? -INFINITY : INFINITY;
    else if (!strcmp(s, ".nan") || !strcmp(s, ".NaN") || !strcmp(s, ".NAN"))
        f = NAN;
    else {
        char *end;
        double d = strtod(s, &end);
        if (!*s || *end)
            die("%s: %s isn't a number (%s)", cur_file, what, s);
        f = (float)d;
    }
    uint32_t bits;
    memcpy(&bits, &f, 4);
    return bits;
}

static uint8_t *hex_of(const char *s, size_t *len, const char *what) {
    size_t n = strlen(s);
    if (n & 1)
        die("%s: %s: an odd number of hex digits", cur_file, what);
    uint8_t *b = malloc(n / 2 + 1);
    for (size_t i = 0; i < n / 2; i++) {
        int v = 0;
        for (int k = 0; k < 2; k++) {
            char c = s[2 * i + k];
            int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10
                    : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (d < 0)
                die("%s: %s: not hex", cur_file, what);
            v = v << 4 | d;
        }
        b[i] = (uint8_t)v;
    }
    *len = n / 2;
    return b;
}

static const ynode *seq_of(const ynode *n, const char *what) {
    if (!n || n->type != Y_SEQ)
        die("%s: %s isn't a list", cur_file, what);
    return n;
}

static char *join(const char *dir, const char *name) {
    size_t a = strlen(dir), b = strlen(name);
    char *s = malloc(a + b + 2);
    memcpy(s, dir, a);
    if (a && dir[a - 1] != '/')
        s[a++] = '/';
    memcpy(s + a, name, b + 1);
    return s;
}

static void sha1_raw(const uint8_t *d, size_t n, uint8_t out[20]);

/* ---- PNGs ----------------------------------------------------------------- */

/* an indexed PNG's indices and palette (bm64image.py's read_png takes pypng's
   palette, the tRNS's alpha in it): 1, or 0 if the PNG isn't indexed */
typedef struct {
    int w, h, npal;
    uint8_t *idx;
    uint8_t pal[256][4];
} ipng;

static int png_indexed(const char *name, const uint8_t *d, size_t n, ipng *out) {
    static const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', 13, 10, 26, 10 };
    if (n < 8 || memcmp(d, sig, 8))
        die("%s isn't a PNG", name);
    size_t p = 8;
    int w = 0, h = 0, depth = 0, ctype = -1, interlace = 0;
    buf idat = {0};
    memset(out, 0, sizeof *out);
    while (p + 12 <= n) {
        uint32_t len = rbe32(d + p);
        const uint8_t *type = d + p + 4, *c = d + p + 8;
        if (p + 12 + (size_t)len > n)
            die("%s: a chunk runs past the end", name);
        if (!memcmp(type, "IHDR", 4) && len >= 13) {
            w = (int)rbe32(c);
            h = (int)rbe32(c + 4);
            depth = c[8];
            ctype = c[9];
            interlace = c[12];
        } else if (!memcmp(type, "PLTE", 4)) {
            out->npal = (int)(len / 3 > 256 ? 256 : len / 3);
            for (int i = 0; i < out->npal; i++) {
                out->pal[i][0] = c[3 * i];
                out->pal[i][1] = c[3 * i + 1];
                out->pal[i][2] = c[3 * i + 2];
                out->pal[i][3] = 255;
            }
        } else if (!memcmp(type, "tRNS", 4) && ctype == 3) {
            for (uint32_t i = 0; i < len && i < 256; i++)
                out->pal[i][3] = c[i];
        } else if (!memcmp(type, "IDAT", 4)) {
            bput(&idat, c, len);
        } else if (!memcmp(type, "IEND", 4)) {
            break;
        }
        p += 12 + (size_t)len;
    }
    if (ctype != 3) {
        free(idat.p);
        return 0;
    }
    if (w <= 0 || h <= 0 || w > 8192 || h > 8192 || (depth != 1 && depth != 2 && depth != 4 && depth != 8))
        die("%s: a PNG of %dx%d, %d bits", name, w, h, depth);
    if (interlace)
        die("%s: an interlaced PNG (save it without interlacing)", name);
    size_t row = ((size_t)w * (size_t)depth + 7) / 8, want = (row + 1) * (size_t)h;
    int got = 0;
    uint8_t *raw = (uint8_t *)stbi_zlib_decode_malloc_guesssize_headerflag((const char *)idat.p, (int)idat.n,
                                                                            (int)want, &got, 1);
    free(idat.p);
    if (!raw || (size_t)got < want)
        die("%s: its image data is damaged", name);
    /* the filters (one byte a pixel, or less: bpp 1) */
    uint8_t *prev = calloc(row, 1), *cur;
    out->idx = malloc((size_t)w * (size_t)h);
    for (int y = 0; y < h; y++) {
        int f = raw[(row + 1) * (size_t)y];
        cur = raw + (row + 1) * (size_t)y + 1;
        for (size_t x = 0; x < row; x++) {
            int a = x ? cur[x - 1] : 0, b = prev[x], cc = x ? prev[x - 1] : 0, v = cur[x];
            switch (f) {
            case 0: break;
            case 1: v += a; break;
            case 2: v += b; break;
            case 3: v += (a + b) >> 1; break;
            case 4: {
                int pp = a + b - cc, pa = abs(pp - a), pb = abs(pp - b), pc = abs(pp - cc);
                v += pa <= pb && pa <= pc ? a : pb <= pc ? b : cc;
                break;
            }
            default: die("%s: a bad filter", name);
            }
            cur[x] = (uint8_t)v;
        }
        for (int x = 0; x < w; x++) {
            int bit = x * depth;
            out->idx[(size_t)y * (size_t)w + (size_t)x] =
                (uint8_t)((cur[bit >> 3] >> (8 - depth - (bit & 7))) & ((1 << depth) - 1));
        }
        memcpy(prev, cur, row);
    }
    free(prev);
    free(raw);
    out->w = w;
    out->h = h;
    return 1;
}

enum { F_CI4, F_CI8, F_RGBA16, F_RGBA32 };

static int fmt_named(const char *s) {
    if (!strcmp(s, "ci4")) return F_CI4;
    if (!strcmp(s, "ci8")) return F_CI8;
    if (!strcmp(s, "rgba16")) return F_RGBA16;
    if (!strcmp(s, "rgba32")) return F_RGBA32;
    die("%s: no picture format %s", cur_file, s);
}

static uint16_t rgba16(const uint8_t *c) {
    return (uint16_t)((c[0] >> 3) << 11 | (c[1] >> 3) << 6 | (c[2] >> 3) << 1 | (c[3] >= 128));
}

/* a picture's texels from its PNG, as bm64image.py's read_png(): CI from an
   indexed PNG (the palette its PLTE's, *npal colours), RGBA from any PNG */
typedef struct {
    int w, h, npal;
    uint8_t *pixels;
    size_t len;
    uint16_t pal[256];
} texels;

static void png_texels(const char *name, int fmt, texels *t) {
    size_t n;
    uint8_t *d = must_read(name, &n);
    memset(t, 0, sizeof *t);
    if (fmt == F_CI4 || fmt == F_CI8) {
        ipng p;
        int max = fmt == F_CI4 ? 16 : 256;
        if (!png_indexed(name, d, n, &p))
            die("%s: not an indexed PNG (a %s picture needs one)", name, fmt == F_CI4 ? "ci4" : "ci8");
        size_t np = (size_t)p.w * (size_t)p.h;
        for (size_t i = 0; i < np; i++)
            if (p.idx[i] >= max)
                die("%s: more colours than a %s palette holds", name, fmt == F_CI4 ? "ci4" : "ci8");
        if (p.npal > max)
            die("%s: more colours than a %s palette holds", name, fmt == F_CI4 ? "ci4" : "ci8");
        t->w = p.w;
        t->h = p.h;
        t->npal = p.npal;
        for (int i = 0; i < p.npal; i++)
            t->pal[i] = rgba16(p.pal[i]);
        if (fmt == F_CI8) {
            t->len = np;
            t->pixels = p.idx;
        } else {
            t->len = (np + 1) / 2;
            t->pixels = calloc(t->len, 1);
            for (size_t i = 0; i < np; i++)
                t->pixels[i / 2] |= (uint8_t)(p.idx[i] << (i & 1 ? 0 : 4));
            free(p.idx);
        }
    } else {
        int w, h, c;
        uint8_t *px = stbi_load_from_memory(d, (int)n, &w, &h, &c, 4);
        if (!px)
            die("%s: not a PNG stb_image reads", name);
        t->w = w;
        t->h = h;
        size_t np = (size_t)w * (size_t)h;
        if (fmt == F_RGBA32) {
            t->len = np * 4;
            t->pixels = px;
        } else {
            t->len = np * 2;
            t->pixels = malloc(t->len);
            for (size_t i = 0; i < np; i++) {
                uint16_t v = rgba16(px + 4 * i);
                t->pixels[2 * i] = (uint8_t)(v >> 8);
                t->pixels[2 * i + 1] = (uint8_t)v;
            }
            free(px);
        }
    }
    free(d);
}

/* (the higher-resolution textures, at the end) */
int pack_hd_enabled = 1;
typedef struct {
    uint64_t hash;                      /* of the texture's RGBA as the renderer decodes it */
    int w, h, k;
    uint8_t *rgba;                      /* (w k) x (h k) */
} hdtex;
static hdtex *hd;
static int nhd, hd_cap;
static int hd_sizes[256][2], nhd_sizes;
static void hd_register(const char *png, int fmt, const texels *t);

/* ---- pictures: NNN.img.yaml and its PNGs (bm64image.py's load and pack) ----- */

#define IMG_MAGIC 0x36340038u
static const uint32_t img_type[] = { 0x12, 0x15, 0x16, 0x19 };

static size_t pixel_bytes(int fmt, int w, int h) {
    size_t n = (size_t)w * (size_t)h;
    return fmt == F_CI4 ? (n + 1) / 2 : fmt == F_CI8 ? n : fmt == F_RGBA16 ? 2 * n : 4 * n;
}

/* a pad: the yaml's hex, or NULL for the default (zeros to the next 8) */
static uint8_t *pad_of(const ynode *m, const char *key, size_t *len) {
    const ynode *v = ymap(m, key);
    if (ynull(v))
        return NULL;
    return hex_of(str_of(v, key), len, key);
}

static void build_picture(const char *dir, const char *stem, buf *out) {
    char *yname = malloc(strlen(dir) + strlen(stem) + 16);
    sprintf(yname, "%s/%s.img.yaml", dir, stem);
    cur_file = yname;
    ynode *y = read_yaml(yname);
    const ynode *frames = seq_of(ymap(y, "frames"), "frames");
    int nf = frames->n;
    if (!nf)
        die("%s: no frames", yname);
    /* the fallback for a picture with a model behind it (NNN.rest.bin) */
    const ynode *model = ymap(y, "model");
    const ynode *mrecs = NULL, *rel = NULL;
    if (model && !ynull(model)) {
        mrecs = seq_of(ymap(model, "recs"), "model.recs");
        rel = seq_of(ymap(model, "rel"), "model.rel");
    }
    /* the records and their blocks, in order */
    size_t maxrec = (size_t)nf * 2 + (mrecs ? (size_t)mrecs->n : 0) + 1;
    uint32_t (*recs)[3] = calloc(maxrec, sizeof *recs);
    uint32_t *types = calloc(maxrec, sizeof *types);
    typedef struct {
        int rec;
        uint8_t *bytes;
        size_t len;
        uint8_t *gap;                   /* the pad before it (NULL: zeros to 8) */
        size_t gaplen;
    } blk;
    blk *blocks = calloc((size_t)nf * 2 + 1, sizeof *blocks);
    int nrec = 0, nblk = 0;
    size_t hgaplen = 0, gaplen = 0;
    uint8_t *gap = pad_of(y, "hpad", &hgaplen);
    gaplen = hgaplen;
    for (int k = 0; k < nf; k++) {
        const ynode *d = frames->items[k];
        int fmt = fmt_named(str_of(ymap(d, "fmt"), "fmt"));
        char *png = malloc(strlen(dir) + strlen(stem) + 32);
        if (nf == 1)
            sprintf(png, "%s/%s.png", dir, stem);
        else
            sprintf(png, "%s/%s.%d.png", dir, stem, k);
        texels t;
        png_texels(png, fmt, &t);
        hd_register(png, fmt, &t);
        free(png);
        if (ymap(d, "tailnib") && t.len) {
            long long tn = int_of(ymap(d, "tailnib"), "tailnib");
            if (tn)
                t.pixels[t.len - 1] |= (uint8_t)tn;
        }
        if (t.len != pixel_bytes(fmt, t.w, t.h))
            die("%s: the pixel count doesn't match the size", yname);
        size_t padlen = 0, palpadlen = 0;
        uint8_t *pad = pad_of(d, "pad", &padlen), *palpad = pad_of(d, "palpad", &palpadlen);
        types[nrec] = img_type[fmt];
        recs[nrec][0] = (uint32_t)t.w << 16 | (uint32_t)t.h;
        blocks[nblk++] = (blk){ nrec, t.pixels, t.len, gap, gaplen };
        nrec++;
        gap = pad;
        gaplen = padlen;
        if (fmt == F_CI4 || fmt == F_CI8) {
            int max = fmt == F_CI4 ? 16 : 256, nc = t.npal;
            if (ymap(d, "colours")) {
                long long c = int_of(ymap(d, "colours"), "colours");
                if (c < nc)
                    nc = (int)c;
            }
            if (nc > max)
                die("%s: %d colours in a %s palette", yname, nc, fmt == F_CI4 ? "ci4" : "ci8");
            size_t xlen = 0;
            uint8_t *extra = pad_of(d, "palextra", &xlen);
            buf pb = {0};
            for (int i = 0; i < nc; i++)
                bbe16(&pb, t.pal[i]);
            bput(&pb, extra, xlen);
            free(extra);
            types[nrec] = 0x1A;
            recs[nrec][0] = (uint32_t)(nc + (int)(xlen / 2));
            blocks[nblk++] = (blk){ nrec, pb.p, pb.n, gap, gaplen };
            nrec++;
            gap = palpad;
            gaplen = palpadlen;
        } else {
            free(palpad);
        }
    }
    int nimg = nrec;
    uint8_t *rest = NULL;
    size_t restlen = 0;
    if (mrecs) {
        char *rp = malloc(strlen(dir) + strlen(stem) + 16);
        sprintf(rp, "%s/%s.rest.bin", dir, stem);
        rest = must_read(rp, &restlen);
        free(rp);
    }
    int n = nimg + (mrecs ? mrecs->n : 0);
    for (int i = 0; i + 1 < nimg; i++)
        recs[i][2] = types[i + 1];
    if (mrecs)
        recs[nimg - 1][2] = (uint32_t)int_of(ymap(model, "link"), "model.link");
    size_t start = align8(0x10 + 12 * (size_t)n - 4), pos = start;
    buf body = {0};
    for (int i = 0; i < nblk; i++) {
        blk *b = &blocks[i];
        if (b->gap)
            bput(&body, b->gap, b->gaplen);
        else
            bzeros(&body, align8(pos) - pos);
        pos = start + body.n;
        recs[b->rec][1] = (uint32_t)pos;
        bput(&body, b->bytes, b->len);
        pos += b->len;
        free(b->gap);
        free(b->bytes);
    }
    buf head = {0};
    if (mrecs) {
        size_t base = align8(pos);
        bzeros(&body, base - pos);
        for (int k = 0; k < mrecs->n; k++) {
            const ynode *r = seq_of(mrecs->items[k], "model.recs[]");
            if (r->n != 3)
                die("%s: a model record isn't three numbers", yname);
            int is_rel = 0;
            for (int j = 0; j < rel->n; j++)
                is_rel |= int_of(rel->items[j], "model.rel[]") == k;
            uint32_t off = (uint32_t)int_of(r->items[1], "model.recs[]");
            recs[nimg + k][0] = (uint32_t)int_of(r->items[0], "model.recs[]");
            recs[nimg + k][1] = is_rel ? off + (uint32_t)base : off;
            recs[nimg + k][2] = (uint32_t)int_of(r->items[2], "model.recs[]");
        }
        bput(&body, rest, restlen);
        free(rest);
    } else if (gap) {
        bput(&body, gap, gaplen);
        free(gap);
    }
    bbe32(&head, IMG_MAGIC);
    bbe32(&head, (uint32_t)n);
    size_t hlen = 0;
    uint8_t *hdr = pad_of(y, "hdr", &hlen);
    if (hdr && hlen == 4)
        bput(&head, hdr, 4);
    else
        bbe32(&head, 0x02020202);
    free(hdr);
    bbe32(&head, types[0]);
    for (int i = 0; i < n; i++)
        for (int k = 0; k < 3; k++)
            bbe32(&head, recs[i][k]);
    if (n % 2)
        head.n -= 4;
    if (head.n < start)
        bzeros(&head, start - head.n);
    bput(out, head.p, head.n);
    bput(out, body.p, body.n);
    free(head.p);
    free(body.p);
    free(blocks);
    free(recs);
    free(types);
    yaml_free(y);
    free(yname);
}

/* ---- models: NNN.mdl.yaml and its textures (bm64model.py's load and pack) --- */

/* the display list commands (bm64model.py's CMDS): kind d decimal, x hex,
   f a format's name, s a size's name, 1 stored minus 1, 2 a vertex index
   stored doubled */
typedef struct {
    const char *name;
    int w, sh, wd;
    char kind;
} cfield;
typedef struct {
    int op;
    const char *name;
    int addr;
    cfield f[12];
} ccmd;

#define TILE_F { "tile", 1, 24, 3, 'd' }
static const ccmd cmds[] = {
    { 0x01, "mtx", 1, { { "params", 0, 16, 8, 'x' }, { "len", 0, 0, 16, 'd' } } },
    { 0x03, "movemem", 1, { { "index", 0, 16, 8, 'x' }, { "len", 0, 0, 16, 'd' } } },
    { 0x04, "vtx", 1, { { "v0", 0, 16, 8, '2' }, { "n", 0, 10, 6, 'd' }, { "size", 0, 0, 10, '1' } } },
    { 0x06, "dl", 1, { { "branch", 0, 16, 8, 'd' } } },
    { 0xB1, "tri2", 0, { { "a", 0, 16, 8, '2' }, { "b", 0, 8, 8, '2' }, { "c", 0, 0, 8, '2' },
                         { "d", 1, 16, 8, '2' }, { "e", 1, 8, 8, '2' }, { "f", 1, 0, 8, '2' } } },
    { 0xB3, "rdphalf_2", 0, { { "data", 1, 0, 32, 'x' } } },
    { 0xB4, "rdphalf_1", 0, { { "data", 1, 0, 32, 'x' } } },
    { 0xB6, "cleargeometrymode", 0, { { "mode", 1, 0, 32, 'x' } } },
    { 0xB7, "setgeometrymode", 0, { { "mode", 1, 0, 32, 'x' } } },
    { 0xB8, "enddl", 0, { { 0 } } },
    { 0xB9, "setothermode_l", 0, { { "shift", 0, 8, 8, 'd' }, { "len", 0, 0, 8, 'd' }, { "data", 1, 0, 32, 'x' } } },
    { 0xBA, "setothermode_h", 0, { { "shift", 0, 8, 8, 'd' }, { "len", 0, 0, 8, 'd' }, { "data", 1, 0, 32, 'x' } } },
    { 0xBB, "texture", 0, { { "level", 0, 11, 3, 'd' }, { "tile", 0, 8, 3, 'd' }, { "on", 0, 0, 8, 'd' },
                            { "s", 1, 16, 16, 'x' }, { "t", 1, 0, 16, 'x' } } },
    { 0xBC, "moveword", 0, { { "offset", 0, 8, 16, 'x' }, { "index", 0, 0, 8, 'd' }, { "data", 1, 0, 32, 'x' } } },
    { 0xBD, "popmtx", 0, { { "param", 1, 0, 32, 'd' } } },
    { 0xBE, "culldl", 0, { { "first", 0, 0, 16, '2' }, { "last", 1, 0, 32, '2' } } },
    { 0xBF, "tri1", 0, { { "flag", 1, 24, 8, 'd' }, { "a", 1, 16, 8, '2' }, { "b", 1, 8, 8, '2' },
                         { "c", 1, 0, 8, '2' } } },
    { 0xE4, "texrect", 0, { { "xh", 0, 12, 12, 'd' }, { "yh", 0, 0, 12, 'd' }, TILE_F,
                            { "xl", 1, 12, 12, 'd' }, { "yl", 1, 0, 12, 'd' } } },
    { 0xE6, "loadsync", 0, { { 0 } } },
    { 0xE7, "pipesync", 0, { { 0 } } },
    { 0xE8, "tilesync", 0, { { 0 } } },
    { 0xE9, "fullsync", 0, { { 0 } } },
    { 0xF0, "loadtlut", 0, { TILE_F, { "colours", 1, 14, 10, '1' } } },
    { 0xF2, "settilesize", 0, { { "uls", 0, 12, 12, 'd' }, { "ult", 0, 0, 12, 'd' }, TILE_F,
                                { "lrs", 1, 12, 12, 'd' }, { "lrt", 1, 0, 12, 'd' } } },
    { 0xF3, "loadblock", 0, { { "uls", 0, 12, 12, 'd' }, { "ult", 0, 0, 12, 'd' }, TILE_F,
                              { "lrs", 1, 12, 12, 'd' }, { "dxt", 1, 0, 12, 'd' } } },
    { 0xF4, "loadtile", 0, { { "uls", 0, 12, 12, 'd' }, { "ult", 0, 0, 12, 'd' }, TILE_F,
                             { "lrs", 1, 12, 12, 'd' }, { "lrt", 1, 0, 12, 'd' } } },
    { 0xF5, "settile", 0, { { "fmt", 0, 21, 3, 'f' }, { "siz", 0, 19, 2, 's' }, { "line", 0, 9, 9, 'd' },
                            { "tmem", 0, 0, 9, 'x' }, TILE_F, { "pal", 1, 20, 4, 'd' },
                            { "cmt", 1, 18, 2, 'd' }, { "maskt", 1, 14, 4, 'd' }, { "shiftt", 1, 10, 4, 'd' },
                            { "cms", 1, 8, 2, 'd' }, { "masks", 1, 4, 4, 'd' }, { "shifts", 1, 0, 4, 'd' } } },
    { 0xF6, "fillrect", 0, { { "xl", 0, 12, 12, 'd' }, { "yl", 0, 0, 12, 'd' },
                             { "xh", 1, 12, 12, 'd' }, { "yh", 1, 0, 12, 'd' } } },
    { 0xF7, "fillcolor", 0, { { "color", 1, 0, 32, 'x' } } },
    { 0xF8, "fogcolor", 0, { { "color", 1, 0, 32, 'x' } } },
    { 0xF9, "blendcolor", 0, { { "color", 1, 0, 32, 'x' } } },
    { 0xFA, "primcolor", 0, { { "minlevel", 0, 8, 8, 'd' }, { "lodfrac", 0, 0, 8, 'd' }, { "color", 1, 0, 32, 'x' } } },
    { 0xFB, "envcolor", 0, { { "color", 1, 0, 32, 'x' } } },
    { 0xFC, "setcombine", 0, { { "mux0", 0, 0, 24, 'x' }, { "mux1", 1, 0, 32, 'x' } } },
    { 0xFD, "settimg", 1, { { "fmt", 0, 21, 3, 'f' }, { "siz", 0, 19, 2, 's' }, { "width", 0, 0, 12, '1' } } },
    { 0xFE, "setzimg", 1, { { 0 } } },
    { 0xFF, "setcimg", 1, { { "fmt", 0, 21, 3, 'f' }, { "siz", 0, 19, 2, 's' }, { "width", 0, 0, 12, '1' } } },
};
static const char *const fmt_names[] = { "rgba", "yuv", "ci", "ia", "i", "fmt5", "fmt6", "fmt7" };
static const char *const siz_names[] = { "4b", "8b", "16b", "32b" };

/* a model's labels and where pack() put them */
typedef struct {
    const char **name;
    uint32_t *at;
    int n, cap;
} labels;

static unsigned lhash(const char *s, size_t n) {
    unsigned h = 2166136261u;
    for (size_t i = 0; i < n; i++)
        h = (h ^ (uint8_t)s[i]) * 16777619u;
    return h;
}

static int label_find(const labels *l, const char *s, size_t n) {
    for (unsigned i = lhash(s, n) & (unsigned)(l->cap - 1);; i = (i + 1) & (unsigned)(l->cap - 1)) {
        if (!l->name[i])
            return -1;
        if (strlen(l->name[i]) == n && !memcmp(l->name[i], s, n))
            return (int)i;
    }
}

static void label_add(labels *l, const char *s, uint32_t at) {
    size_t n = strlen(s);
    if (label_find(l, s, n) >= 0)
        die("%s: two blocks are called %s", cur_file, s);
    unsigned i = lhash(s, n) & (unsigned)(l->cap - 1);
    while (l->name[i])
        i = (i + 1) & (unsigned)(l->cap - 1);
    l->name[i] = s;
    l->at[i] = at;
}

/* `label`, `label+0xN` or a number (bm64model.py's _resolve) */
static uint32_t resolve(const labels *l, const char *s) {
    if (*s >= '0' && *s <= '9') {
        char *end;
        unsigned long long v = strtoull(s, &end, 0);
        if (*end)
            die("%s: %s isn't a number", cur_file, s);
        return (uint32_t)v;
    }
    const char *plus = strchr(s, '+');
    size_t n = plus ? (size_t)(plus - s) : strlen(s);
    int i = label_find(l, s, n);
    if (i < 0)
        die("%s: no block %.*s", cur_file, (int)n, s);
    uint32_t v = l->at[i];
    if (plus) {
        char *end;
        unsigned long long d = strtoull(plus + 1, &end, 0);
        if (*end || end == plus + 1)
            die("%s: %s", cur_file, s);
        v += (uint32_t)d;
    }
    return v;
}

/* one display list command's words (bm64model.py's cmd_words) */
static void cmd_words(const char *text, const labels *l, uint32_t *w) {
    char tmp[512];
    snprintf(tmp, sizeof tmp, "%s", text);
    char *tok[32];
    int nt = 0;
    for (char *s = strtok(tmp, " \t"); s && nt < 32; s = strtok(NULL, " \t"))
        tok[nt++] = s;
    if (!nt)
        die("%s: an empty command", cur_file);
    if (!strcmp(tok[0], "raw")) {
        if (nt != 3)
            die("%s: %s", cur_file, text);
        w[0] = (uint32_t)strtoull(tok[1], NULL, 0);
        w[1] = (uint32_t)strtoull(tok[2], NULL, 0);
        return;
    }
    const ccmd *c = NULL;
    for (size_t i = 0; i < sizeof cmds / sizeof cmds[0]; i++)
        if (!strcmp(cmds[i].name, tok[0]))
            c = &cmds[i];
    if (!c)
        die("%s: unknown command %s", cur_file, tok[0]);
    /* key=value pairs */
    const char *key[32], *val[32];
    int used[32] = {0};
    for (int i = 1; i < nt; i++) {
        char *eq = strchr(tok[i], '=');
        if (!eq)
            die("%s: %s: %s isn't key=value", cur_file, text, tok[i]);
        *eq = 0;
        key[i] = tok[i];
        val[i] = eq + 1;
    }
    w[0] = (uint32_t)c->op << 24;
    w[1] = 0;
    char sizebuf[16];
    for (int k = 0; k < 12 && c->f[k].name; k++) {
        const cfield *f = &c->f[k];
        const char *v = NULL;
        for (int i = 1; i < nt; i++)
            if (!strcmp(key[i], f->name)) {
                v = val[i];
                used[i] = 1;
            }
        if (!v && c->op == 0x04 && !strcmp(f->name, "size")) {
            /* the byte count, when it is the usual 16 n */
            long long n = -1;
            for (int i = 1; i < nt; i++)
                if (!strcmp(key[i], "n"))
                    n = strtoll(val[i], NULL, 0);
            snprintf(sizebuf, sizeof sizebuf, "%lld", 16 * n);
            v = sizebuf;
        }
        if (!v)
            die("%s: %s: no %s", cur_file, text, f->name);
        long long raw = -1;
        if (f->kind == 'f' || f->kind == 's') {
            const char *const *names = f->kind == 'f' ? fmt_names : siz_names;
            int nn = f->kind == 'f' ? 8 : 4;
            for (int j = 0; j < nn; j++)
                if (!strcmp(names[j], v))
                    raw = j;
            if (raw < 0)
                die("%s: %s: %s=%s", cur_file, text, f->name, v);
        } else {
            char *end;
            long long x = strtoll(v, &end, 0);
            if (!*v || *end)
                die("%s: %s: %s isn't a number", cur_file, text, f->name);
            raw = f->kind == '1' ? x - 1 : f->kind == '2' ? x * 2 : x;
        }
        if (raw < 0 || (f->wd < 32 && raw >= 1ll << f->wd) || raw > 0xFFFFFFFFll)
            die("%s: %s: %s out of range", cur_file, text, f->name);
        w[f->w] |= (uint32_t)raw << f->sh;
    }
    int have_addr = 0;
    for (int i = 1; i < nt; i++) {
        if (used[i])
            continue;
        if (c->addr && !strcmp(key[i], "addr")) {
            const char *a = val[i];
            /* (bm64model.py's _seg2: a label is in segment 2) */
            w[1] = (*a >= '0' && *a <= '9') ? resolve(l, a) : 0x02000000u | resolve(l, a);
            used[i] = 1;
            have_addr = 1;
            continue;
        }
        die("%s: %s: unknown field %s", cur_file, text, key[i]);
    }
    if (c->addr && !have_addr)
        die("%s: %s: no addr", cur_file, text);
}

enum { K_DL, K_TEX, K_PAL, K_VTX, K_NODES, K_POSES, K_ANIMS, K_WORDS, K_RAW };

typedef struct {
    const char *label;
    int align, kind;
    const ynode *e, *list;
    buf bytes;                          /* everything but a display list */
    size_t size;
} mblock;

static void put_floats(buf *b, const ynode *v, int n, const char *what) {
    v = seq_of(v, what);
    if (v->n != n)
        die("%s: %s: %d numbers, not %d", cur_file, what, v->n, n);
    for (int i = 0; i < n; i++)
        bbe32(b, float_of(v->items[i], what));
}

/* m[key], or m[old]: the yaml's name before the field's meaning was known
   (a pose's `words`, a track's `x`, `y`, `z`; bm64model.py's _key) */
static const ynode *ymap_or(const ynode *m, const char *key, const char *old) {
    const ynode *v = ymap(m, key);
    return v ? v : ymap(m, old);
}

static void build_model(const char *dir, const char *stem, buf *out) {
    char *yname = malloc(strlen(dir) + strlen(stem) + 16);
    sprintf(yname, "%s/%s.mdl.yaml", dir, stem);
    cur_file = yname;
    ynode *y = read_yaml(yname);
    const ynode *recs = seq_of(ymap(y, "records"), "records");
    const ynode *blocks = seq_of(ymap(y, "blocks"), "blocks");
    int n = recs->n, nb = blocks->n;
    if (!n)
        die("%s: no records", yname);
    mblock *bl = calloc((size_t)nb + 1, sizeof *bl);
    /* the textures' PNGs, and the palettes their owners give */
    texels *tex = calloc((size_t)nb + 1, sizeof *tex);
    for (int i = 0; i < nb; i++) {
        const ynode *e = blocks->items[i];
        if (!ymap(e, "fmt"))
            continue;
        const char *label = str_of(ymap(e, "label"), "label");
        char *png = malloc(strlen(dir) + strlen(stem) + strlen(label) + 16);
        sprintf(png, "%s/%s.%s.png", dir, stem, label);
        int fmt = fmt_named(str_of(ymap(e, "fmt"), "fmt"));
        png_texels(png, fmt, &tex[i]);
        hd_register(png, fmt, &tex[i]);
        free(png);
    }
    for (int i = 0; i < nb; i++) {
        const ynode *e = blocks->items[i];
        mblock *b = &bl[i];
        b->e = e;
        b->label = str_of(ymap(e, "label"), "label");
        b->align = ymap(e, "align") ? (int)int_of(ymap(e, "align"), "align") : 8;
        if (b->align < 1)
            b->align = 1;
        cur_file = yname;
        if (ymap(e, "fmt")) {
            b->kind = K_TEX;
            bput(&b->bytes, tex[i].pixels, tex[i].len);
        } else if (ymap(e, "colours")) {
            const ynode *c = ymap(e, "colours");
            b->kind = K_PAL;
            if (c->type == Y_SEQ) {
                for (int k = 0; k < c->n; k++)
                    bbe16(&b->bytes, (uint32_t)strtoul(str_of(c->items[k], "colours"), NULL, 16));
            } else {
                long long nc = int_of(c, "colours");
                /* the owner's PNG: the texture whose pal is this one */
                int owner = -1;
                for (int k = 0; k < nb; k++) {
                    const ynode *o = blocks->items[k];
                    if (ymap(o, "fmt") && bool_of(ymap(o, "owner")) && ymap(o, "pal") &&
                        !strcmp(str_of(ymap(o, "pal"), "pal"), b->label))
                        owner = k;
                }
                if (owner < 0)
                    die("%s: no texture owns the palette %s", yname, b->label);
                if (tex[owner].npal < nc)
                    die("%s %s: the PNG has %d colours, the palette %lld", stem, b->label, tex[owner].npal, nc);
                for (int k = 0; k < nc; k++)
                    bbe16(&b->bytes, tex[owner].pal[k]);
            }
        } else if ((b->list = ymap(e, "dl"))) {
            b->kind = K_DL;
            seq_of(b->list, "dl");
            b->size = 8 * (size_t)b->list->n;
        } else if ((b->list = ymap(e, "vtx"))) {
            b->kind = K_VTX;
            seq_of(b->list, "vtx");
            for (int k = 0; k < b->list->n; k++) {
                const ynode *r = seq_of(b->list->items[k], "vtx[]");
                static const int lo[10] = { -32768, -32768, -32768, 0, -32768, -32768, 0, 0, 0, 0 };
                static const int hi[10] = { 32767, 32767, 32767, 65535, 32767, 32767, 255, 255, 255, 255 };
                if (r->n != 10)
                    die("%s: %s: a vertex of %d numbers, not 10", yname, b->label, r->n);
                for (int j = 0; j < 10; j++) {
                    long long v = int_of(r->items[j], "vtx");
                    if (v < lo[j] || v > hi[j])
                        die("%s: %s: vertex %d's value %lld out of range", yname, b->label, k, v);
                    if (j < 6)
                        bbe16(&b->bytes, (uint32_t)v & 0xFFFF);
                    else {
                        uint8_t c = (uint8_t)v;
                        bput(&b->bytes, &c, 1);
                    }
                }
            }
        } else if ((b->list = ymap(e, "nodes"))) {
            b->kind = K_NODES;
            seq_of(b->list, "nodes");
            for (int k = 0; k < b->list->n; k++) {
                const ynode *nd = b->list->items[k];
                bbe32(&b->bytes, (uint32_t)int_of(ymap(nd, "draw"), "draw"));
                put_floats(&b->bytes, ymap(nd, "pos"), 3, "pos");
                put_floats(&b->bytes, ymap(nd, "rot"), 3, "rot");
                put_floats(&b->bytes, ymap(nd, "scale"), 3, "scale");
                bbe32(&b->bytes, (uint32_t)int_of(ymap(nd, "next"), "next"));
                bbe32(&b->bytes, (uint32_t)int_of(ymap(nd, "child"), "child"));
            }
        } else if ((b->list = ymap(e, "poses"))) {
            b->kind = K_POSES;
            seq_of(b->list, "poses");
            for (int k = 0; k < b->list->n; k++) {
                const ynode *g = b->list->items[k];
                const ynode *parts = seq_of(ymap(g, "parts"), "parts");
                bbe32(&b->bytes, (uint32_t)int_of(ymap(g, "id"), "id"));
                bbe32(&b->bytes, (uint32_t)parts->n);
                for (int j = 0; j < parts->n; j++) {
                    const ynode *pt = parts->items[j];
                    const ynode *wd = seq_of(ymap_or(pt, "path", "words"), "path");
                    bbe32(&b->bytes, (uint32_t)wd->n);
                    for (int m = 0; m < wd->n; m++)
                        bbe32(&b->bytes, (uint32_t)int_of(wd->items[m], "path"));
                    put_floats(&b->bytes, ymap(pt, "pos"), 3, "pos");
                    put_floats(&b->bytes, ymap(pt, "rot"), 3, "rot");
                    put_floats(&b->bytes, ymap(pt, "scale"), 3, "scale");
                }
            }
        } else if ((b->list = ymap(e, "anims"))) {
            b->kind = K_ANIMS;
            seq_of(b->list, "anims");
            for (int k = 0; k < b->list->n; k++) {
                const ynode *a = b->list->items[k];
                const ynode *tracks = seq_of(ymap(a, "tracks"), "tracks");
                bbe32(&b->bytes, (uint32_t)int_of(ymap(a, "id"), "id"));
                bbe32(&b->bytes, (uint32_t)tracks->n);
                bbe32(&b->bytes, (uint32_t)int_of(ymap(a, "length"), "length"));
                for (int j = 0; j < tracks->n; j++) {
                    const ynode *t = tracks->items[j];
                    const ynode *keys = seq_of(ymap(t, "keys"), "keys");
                    int tag47 = int_of(ymap(t, "tag"), "tag") == 0x2F;
                    if (tag47) {
                        bbe32(&b->bytes, 0x2F);
                        bbe32(&b->bytes, (uint32_t)keys->n);
                        bbe32(&b->bytes, (uint32_t)int_of(ymap_or(t, "start", "x"), "start"));
                    } else {
                        bbe32(&b->bytes, 0x30);
                        bbe32(&b->bytes, (uint32_t)int_of(ymap_or(t, "start", "x"), "start"));
                        bbe32(&b->bytes, (uint32_t)int_of(ymap_or(t, "length", "y"), "length"));
                        bbe32(&b->bytes, (uint32_t)keys->n);
                        bbe32(&b->bytes, (uint32_t)int_of(ymap_or(t, "pose", "z"), "pose"));
                    }
                    for (int m = 0; m < keys->n; m++) {
                        const ynode *kk = seq_of(keys->items[m], "keys[]");
                        if (kk->n != 2)
                            die("%s: %s: a key of %d numbers", yname, b->label, kk->n);
                        bbe32(&b->bytes, (uint32_t)int_of(kk->items[0], "key"));
                        bbe32(&b->bytes, tag47 ? (uint32_t)int_of(kk->items[1], "key")
                                               : float_of(kk->items[1], "key"));
                    }
                }
            }
        } else if ((b->list = ymap(e, "words"))) {
            b->kind = K_WORDS;
            seq_of(b->list, "words");
            if (b->list->n != 6)
                die("%s: %s: %d words, not 6", yname, b->label, b->list->n);
            for (int k = 0; k < 6; k++)
                bbe32(&b->bytes, (uint32_t)int_of(b->list->items[k], "words"));
        } else if (ymap(e, "raw")) {
            size_t len;
            uint8_t *r = hex_of(str_of(ymap(e, "raw"), "raw"), &len, "raw");
            b->kind = K_RAW;
            bput(&b->bytes, r, len);
            free(r);
        } else if (ymap(e, "zeros")) {
            b->kind = K_RAW;
            bzeros(&b->bytes, (size_t)int_of(ymap(e, "zeros"), "zeros"));
        } else {
            die("%s: block %s has nothing in it", yname, b->label);
        }
        if (b->kind != K_DL)
            b->size = b->bytes.n;
    }
    /* the layout, then the references */
    size_t hdr_end = 0x10 + 12 * (size_t)n - (n % 2 ? 4 : 0);
    labels lb = {0};
    lb.cap = 64;
    while (lb.cap < 2 * nb + 2)
        lb.cap *= 2;
    lb.name = calloc((size_t)lb.cap, sizeof *lb.name);
    lb.at = calloc((size_t)lb.cap, sizeof *lb.at);
    size_t pos = hdr_end;
    for (int i = 0; i < nb; i++) {
        if (bl[i].align > 1)
            pos = (pos + (size_t)bl[i].align - 1) / (size_t)bl[i].align * (size_t)bl[i].align;
        label_add(&lb, bl[i].label, (uint32_t)pos);
        pos += bl[i].size;
    }
    buf o = {0};
    bbe32(&o, IMG_MAGIC);
    bbe32(&o, (uint32_t)n);
    size_t hlen = 0;
    uint8_t *hdr = pad_of(y, "hdr", &hlen);
    if (hdr && hlen == 4)
        bput(&o, hdr, 4);
    else
        bbe32(&o, 0x02020202);
    free(hdr);
    uint32_t last = ymap(y, "last") ? (uint32_t)int_of(ymap(y, "last"), "last") : 0;
    for (int i = 0; i < n; i++) {
        const ynode *r = recs->items[i];
        if (i == 0)
            bbe32(&o, (uint32_t)int_of(ymap(r, "type"), "type"));
        bbe32(&o, (uint32_t)int_of(ymap(r, "a"), "a"));
        bbe32(&o, resolve(&lb, str_of(ymap(r, "at"), "at")));
        bbe32(&o, i + 1 < n ? (uint32_t)int_of(ymap(recs->items[i + 1], "type"), "type") : last);
    }
    o.n = hdr_end;
    for (int i = 0; i < nb; i++) {
        uint32_t at = lb.at[label_find(&lb, bl[i].label, strlen(bl[i].label))];
        bzeros(&o, at - o.n);
        if (bl[i].kind == K_DL) {
            for (int k = 0; k < bl[i].list->n; k++) {
                uint32_t w[2];
                cmd_words(str_of(bl[i].list->items[k], "dl"), &lb, w);
                bbe32(&o, w[0]);
                bbe32(&o, w[1]);
            }
        } else {
            bput(&o, bl[i].bytes.p, bl[i].bytes.n);
        }
        free(bl[i].bytes.p);
    }
    bput(out, o.p, o.n);
    free(o.p);
    for (int i = 0; i < nb; i++)
        free(tex[i].pixels);
    free(tex);
    free(bl);
    free(lb.name);
    free(lb.at);
    yaml_free(y);
    free(yname);
}

/* ---- the stored formats' small helpers ------------------------------------ */

/* a number in lo..hi (struct.pack's range for its field), else an error */
static long long num_in(const ynode *n, long long lo, long long hi, const char *what) {
    long long v = int_of(n, what);
    if (v < lo || v > hi)
        die("%s: %s is %lld (%lld to %lld)", cur_file, what, v, lo, hi);
    return v;
}

static long long key_in(const ynode *m, const char *key, long long lo, long long hi) {
    return num_in(ymap(m, key), lo, hi, key);
}

static void bbyte(buf *b, long long v) {
    uint8_t c = (uint8_t)v;
    bput(b, &c, 1);
}

static void be16(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

/* a list of exactly n items */
static const ynode *seq_n(const ynode *n, int k, const char *what) {
    seq_of(n, what);
    if (n->n != k)
        die("%s: %s has %d items, not %d", cur_file, what, n->n, k);
    return n;
}

/* a file in the bank's directory, named by the yaml (relative to it) */
static uint8_t *read_rel(const char *dir, const ynode *name, const char *what, size_t *len) {
    char *p = join(dir, str_of(name, what));
    uint8_t *d = must_read(p, len);
    free(p);
    return d;
}

/* ---- stage maps: NNN.map.yaml (bm64stage.py's from_yaml and pack) -------- */

/* the next UTF-8 code point of s[*i..n) (a stray byte as itself) */
static uint32_t utf8_next(const char *s, size_t n, size_t *i) {
    const uint8_t *u = (const uint8_t *)s;
    uint32_t c = u[*i];
    int k = c >= 0xF0 && c < 0xF8 ? 3 : c >= 0xE0 && c < 0xF0 ? 2 : c >= 0xC0 && c < 0xE0 ? 1 : 0;
    if (k && *i + k < n) {
        uint32_t v = c & (0x3Fu >> k);
        int j;
        for (j = 1; j <= k && (u[*i + j] & 0xC0) == 0x80; j++)
            v = v << 6 | (u[*i + j] & 0x3F);
        if (j == k + 1) {
            *i += (size_t)j;
            return v;
        }
    }
    (*i)++;
    return c;
}

/* text's lines as Python's str.splitlines() makes them, as code points;
   *all: the one allocation they point into (free it and the array) */
typedef struct {
    uint32_t *cp;
    int len;
} cline;

static int is_linebreak(uint32_t c) {
    return c == '\n' || c == '\r' || c == 0x0B || c == 0x0C || c == 0x1C || c == 0x1D || c == 0x1E ||
           c == 0x85 || c == 0x2028 || c == 0x2029;
}

static cline *split_lines(const char *s, int *count, uint32_t **all_out) {
    size_t n = strlen(s), i = 0, m = 0;
    uint32_t *all = malloc((n + 1) * sizeof *all);
    while (i < n)
        all[m++] = utf8_next(s, n, &i);
    cline *out = calloc(m + 1, sizeof *out);
    int k = 0;
    size_t start = 0;
    for (size_t j = 0; j < m; j++) {
        if (!is_linebreak(all[j]))
            continue;
        out[k].cp = all + start;
        out[k++].len = (int)(j - start);
        if (all[j] == '\r' && j + 1 < m && all[j + 1] == '\n')
            j++;
        start = j + 1;
    }
    if (start < m) {
        out[k].cp = all + start;
        out[k++].len = (int)(m - start);
    }
    *count = k;
    *all_out = all;
    return out;
}

typedef struct {
    uint32_t *ch;
    uint16_t *val;
    int n;
} legend;

static uint16_t legend_value(const legend *lg, uint32_t c, const char *where) {
    for (int i = lg->n - 1; i >= 0; i--)
        if (lg->ch[i] == c)
            return lg->val[i];
    char u[16] = {0};
    if (c < 0x80)
        u[0] = (char)c;
    else
        snprintf(u, sizeof u, "U+%04X", c);
    die("%s: %s: '%s' isn't in the legend", cur_file, where, u);
}

/* a grid's text as w x h blocks of 64 cells (bm64stage.py's _cells) */
static uint16_t *grid_cells(const char *text, int w, int h, const legend *lg, const char *where) {
    int nr;
    uint32_t *all;
    cline *rows = split_lines(text, &nr, &all);
    int ok = nr == 8 * h;
    for (int r = 0; ok && r < nr; r++)
        ok = rows[r].len == 8 * w;
    if (!ok)
        die("%s: %s: the grid isn't %d x %d", cur_file, where, 8 * w, 8 * h);
    uint16_t *cells = malloc((size_t)w * h * 64 * sizeof *cells + 1);
    for (int bz = 0; bz < h; bz++)
        for (int bx = 0; bx < w; bx++)
            for (int j = 0; j < 64; j++)
                cells[(bz * w + bx) * 64 + j] = legend_value(lg, rows[8 * bz + j / 8].cp[8 * bx + j % 8], where);
    free(all);
    free(rows);
    return cells;
}

static void build_map(const char *dir, const char *stem, buf *out) {
    char *yname = malloc(strlen(dir) + strlen(stem) + 16);
    sprintf(yname, "%s/%s.map.yaml", dir, stem);
    cur_file = yname;
    ynode *y = read_yaml(yname);
    const ynode *lmap = ymap(y, "legend");
    if (!lmap || lmap->type != Y_MAP)
        die("%s: legend isn't a mapping", yname);
    legend lg = { malloc((size_t)lmap->n * sizeof(uint32_t) + 4), malloc((size_t)lmap->n * 2 + 2), 0 };
    for (int i = 0; i < lmap->n; i++) {
        const char *k = lmap->keys[i];
        size_t kn = strlen(k), at = 0;
        uint32_t c = kn ? utf8_next(k, kn, &at) : 0;
        if (!kn || at != kn)
            die("%s: legend entry '%s': one character", yname, k);
        lg.ch[lg.n] = c;
        lg.val[lg.n++] = (uint16_t)num_in(lmap->items[i], 0, 0xFFFF, "a legend value");
    }
    const ynode *layers = seq_of(ymap(y, "layers"), "layers");
    const ynode *origin = seq_of(ymap(y, "origin"), "origin");
    if (layers->n > 255)
        die("%s: %d layers", yname, layers->n);
    bbyte(out, layers->n);
    for (int i = 0; i < origin->n; i++)
        bbyte(out, num_in(origin->items[i], 0, 255, "origin"));
    bbyte(out, key_in(y, "depth", 0, 255));
    for (int n = 0; n < layers->n; n++) {
        const ynode *ly = layers->items[n];
        char where[32];
        snprintf(where, sizeof where, "layer %d", n);
        long long w, h, nb;
        uint16_t *cells;
        uint8_t (*at)[2];
        if (ymap(ly, "blocks")) {
            const ynode *size = seq_n(ymap(ly, "size"), 2, "size");
            w = int_of(size->items[0], "size");
            h = int_of(size->items[1], "size");
            const ynode *bl = seq_of(ymap(ly, "blocks"), "blocks");
            nb = bl->n;
            cells = malloc((size_t)nb * 64 * sizeof *cells + 1);
            at = malloc((size_t)nb * sizeof *at + 1);
            for (int b = 0; b < bl->n; b++) {
                const ynode *a = seq_n(ymap(bl->items[b], "at"), 2, "at");
                at[b][0] = (uint8_t)num_in(a->items[0], 0, 255, "at");
                at[b][1] = (uint8_t)num_in(a->items[1], 0, 255, "at");
                uint16_t *c = grid_cells(str_of(ymap(bl->items[b], "grid"), "grid"), 1, 1, &lg, where);
                memcpy(cells + 64 * b, c, 64 * sizeof *c);
                free(c);
            }
        } else {
            const char *text = str_of(ymap(ly, "grid"), "grid");
            int nr;
            uint32_t *all;
            cline *rows = split_lines(text, &nr, &all);
            if (!nr || nr % 8 || rows[0].len % 8)
                die("%s: %s: the grid's size isn't a multiple of 8", yname, where);
            w = rows[0].len / 8;
            h = nr / 8;
            free(all);
            free(rows);
            long long bx = 0, bz = 0;
            const ynode *a = ymap(ly, "at");
            if (a) {
                seq_n(a, 2, "at");
                bx = int_of(a->items[0], "at");
                bz = int_of(a->items[1], "at");
            }
            cells = grid_cells(text, (int)w, (int)h, &lg, where);
            nb = w * h;
            at = malloc((size_t)nb * sizeof *at + 1);
            for (long long i = 0; i < nb; i++) {
                long long x = bx + i % w, z = bz + i / w;
                if (x < 0 || x > 255 || z < 0 || z > 255)
                    die("%s: %s: block (%lld, %lld) doesn't fit a byte", yname, where, x, z);
                at[i][0] = (uint8_t)x;
                at[i][1] = (uint8_t)z;
            }
        }
        long long unit = int_of(ymap(ly, "unit"), "unit");
        long long k3[3] = { w, h, unit };
        for (int k = 0; k < 3; k++)
            if (k3[k] < 0 || k3[k] > 255)
                die("%s: %s: %lld doesn't fit a byte", yname, where, k3[k]);
        if (nb != w * h)
            die("%s: %s: %lld blocks for %lld x %lld", yname, where, nb, w, h);
        bbyte(out, w);
        bbyte(out, h);
        bbyte(out, unit);
        for (long long b = 0; b < nb; b++) {
            bput(out, at[b], 2);
            for (int j = 0; j < 64; j++)
                bbe16(out, cells[64 * b + j]);
        }
        free(cells);
        free(at);
    }
    free(lg.ch);
    free(lg.val);
    yaml_free(y);
    free(yname);
}

/* ---- stored tables: NNN.tbl.yaml (bm64table.py's from_yaml and pack) ----- */

/* an item of n bytes, none of them in stops (nstops of them) */
static void table_bytes(buf *b, const ynode *it, int n, const uint8_t *stops, int nstops, const char *what) {
    seq_n(it, n, what);
    for (int i = 0; i < n; i++) {
        long long v = num_in(it->items[i], 0, 255, what);
        for (int s = 0; s < nstops; s++)
            if (v == stops[s])
                die("%s: %s: a byte 0x%02X, which its reader takes for the end", cur_file, what, stops[s]);
        bbyte(b, v);
    }
}

static void table_220(const ynode *recs, buf *out) {
    static const uint8_t stop0[] = { 0x88, 0xF8 }, stop1[] = { 0x88 };
    buf dir = {0}, body = {0};
    for (int n = 0; recs && n < recs->n; n++) {
        const ynode *r = recs->items[n];
        char what[64];
        const ynode *key = seq_of(ymap(r, "key"), "key");
        if (key->n != 3 || int_of(key->items[0], "key") == 0x80)
            die("%s: record %d: a key is 3 bytes, the first not 0x80", cur_file, n);
        buf d = {0};
        const ynode *m0 = ymap(r, "mode0"), *m1 = ymap(r, "mode1");
        if (!ynull(m0)) {
            seq_of(m0, "mode0");
            snprintf(what, sizeof what, "record %d: a mode0 item", n);
            for (int i = 0; i < m0->n; i++)
                table_bytes(&d, m0->items[i], 4, stop0, 2, what);
        }
        if (!ynull(m1)) {
            bbyte(&d, 0xF8);
            seq_of(m1, "mode1");
            snprintf(what, sizeof what, "record %d: a mode1 item", n);
            for (int i = 0; i < m1->n; i++)
                table_bytes(&d, m1->items[i], 4, stop1, 1, what);
        }
        bbyte(&d, 0x88);
        const ynode *rows = seq_of(ymap(r, "rows"), "rows");
        for (int i = 0; i < rows->n; i++) {
            const ynode *row = rows->items[i];
            long long k = int_of(ymap(row, "row"), "row");
            if (k < 0 || k > 9)
                die("%s: record %d: row %lld (0 to 9)", cur_file, n, k);
            bbyte(&d, k);
            snprintf(what, sizeof what, "record %d: row %lld", n, k);
            table_bytes(&d, ymap(row, "mode1"), 3, NULL, 0, what);
            table_bytes(&d, ymap(row, "mode0"), 3, NULL, 0, what);
        }
        bbyte(&d, 0xF0);
        if (body.n > 0xFFFF || d.n > 0xFFFF)
            die("%s: record %d: past a u16 offset", cur_file, n);
        for (int i = 0; i < 3; i++)
            bbyte(&dir, num_in(key->items[i], 0, 255, "key"));
        bbe16(&dir, (uint32_t)body.n);
        bbe16(&dir, (uint32_t)d.n);
        bput(&body, d.p, d.n);
        free(d.p);
    }
    bput(out, dir.p, dir.n);
    bbyte(out, 0x80);
    bput(out, body.p, body.n);
    free(dir.p);
    free(body.p);
}

static const struct {
    const char *name;
    char fmt;       /* B, I, h */
} rec221[] = {
    { "unk1F", 'B' }, { "unk3E", 'B' }, { "unk3C", 'B' }, { "unk3D", 'B' },
    { "unk50_b0", 'B' }, { "unk1E", 'B' }, { "unk24", 'I' }, { "unk2C", 'h' },
    { "unk1D", 'B' }, { "unk44", 'B' }, { "unk6C", 'B' }, { "unk6D", 'B' },
    { "unk70", 'B' }, { "unk74", 'B' }, { "unk7C", 'B' }, { "unk7E", 'B' },
};
#define NREC221 ((int)(sizeof rec221 / sizeof rec221[0]))

static void table_221(const ynode *recs, buf *out) {
    for (int n = 0; recs && n < recs->n; n++) {
        const ynode *r = recs->items[n];
        int ok = r->type == Y_MAP && r->n == NREC221;
        for (int k = 0; ok && k < NREC221; k++)
            ok = ymap(r, rec221[k].name) != NULL;
        if (!ok) {
            char names[256] = "";
            for (int k = 0; k < NREC221; k++) {
                size_t l = strlen(names);
                snprintf(names + l, sizeof names - l, "%s%s", k ? ", " : "", rec221[k].name);
            }
            die("%s: record %d: the fields are %s", cur_file, n, names);
        }
        for (int k = 0; k < NREC221; k++) {
            const ynode *v = ymap(r, rec221[k].name);
            if (rec221[k].fmt == 'B')
                bbyte(out, num_in(v, 0, 255, rec221[k].name));
            else if (rec221[k].fmt == 'I')
                bbe32(out, (uint32_t)num_in(v, 0, 0xFFFFFFFFll, rec221[k].name));
            else
                bbe16(out, (uint32_t)num_in(v, -32768, 32767, rec221[k].name));
        }
    }
}

static void table_267(const ynode *recs, buf *out) {
    int n = recs ? recs->n : 0;
    if (n > 16)
        die("%s: %d records, D_800BC9F0 holds 16", cur_file, n);
    bbyte(out, n);
    for (int i = 0; i < n; i++) {
        const ynode *r = recs->items[i];
        bbyte(out, key_in(r, "unk0", 0, 255));
        bbyte(out, key_in(r, "unk1", 0, 255));
        const ynode *pos = seq_n(ymap(r, "pos"), 3, "pos");
        for (int k = 0; k < 3; k++)
            bbe16(out, (uint32_t)num_in(pos->items[k], -32768, 32767, "pos"));
        bbyte(out, key_in(r, "unk2", 0, 255));
    }
}

static void build_table(const char *dir, const char *stem, buf *out) {
    char *yname = malloc(strlen(dir) + strlen(stem) + 16);
    sprintf(yname, "%s/%s.tbl.yaml", dir, stem);
    cur_file = yname;
    ynode *y = read_yaml(yname);
    const char *reader = ymap(y, "reader") && ymap(y, "reader")->type == Y_SCALAR ? ymap(y, "reader")->str : "";
    const ynode *recs = ymap(y, "records");
    if (ynull(recs))
        recs = NULL;
    else
        seq_of(recs, "records");
    size_t start = out->n;
    if (!strcmp(reader, "func_8027A640"))
        table_220(recs, out);
    else if (!strcmp(reader, "func_80285A8C"))
        table_221(recs, out);
    else if (!strcmp(reader, "func_802883B0"))
        table_267(recs, out);
    else
        die("%s: reader '%s': one of func_8027A640, func_80285A8C, func_802883B0", yname, reader);
    /* an even size with a zero, or the tail as it is */
    const ynode *t = ymap(y, "tail");
    if (ynull(t)) {
        if ((out->n - start) & 1)
            bzeros(out, 1);
    } else {
        size_t tl;
        uint8_t *tail = hex_of(str_of(t, "tail"), &tl, "tail");
        bput(out, tail, tl);
        free(tail);
    }
    if (!strcmp(reader, "func_802883B0") && out->n - start > 200)
        die("%s: %zu bytes, func_802883B0's buffer is 200", yname, out->n - start);
    yaml_free(y);
    free(yname);
}

/* ---- sound: NNN.snd.yaml, its WAVs and files (bm64sound.py's load and pack) */

typedef struct {
    int type;                   /* 0 VADPCM, 1 raw 16-bit */
    int order, npred, ncoefs;
    int16_t *coefs;
    int has_loop, has_state;
    uint32_t start, end;
    int32_t count;
    int16_t state[16];
    uint8_t *data;
    size_t len;
} swave;

/* libultra's codebook expansion (bm64sound.py's _tables): per predictor, 8
   rows of order + 8 coefficients */
static int32_t *vadpcm_tables(const swave *w) {
    int o = w->order, rl = o + 8;
    int32_t *tb = calloc((size_t)w->npred * 8 * rl + 1, sizeof *tb);
    for (int p = 0; p < w->npred; p++) {
        int32_t *t = tb + (size_t)p * 8 * rl;
        for (int j = 0; j < o; j++)
            for (int k = 0; k < 8; k++)
                t[k * rl + j] = w->coefs[(p * o + j) * 8 + k];
        for (int k = 1; k < 8; k++)
            t[k * rl + o] = t[(k - 1) * rl + o - 1];
        t[o] = 2048;
        for (int k = 1; k < 8; k++)
            for (int j = k; j < 8; j++)
                t[j * rl + k + o] = t[(j - k) * rl + o];
    }
    return tb;
}

static int32_t clamp16(int64_t v) { return v < -32768 ? -32768 : v > 32767 ? 32767 : (int32_t)v; }

/* floor(a / 2048), as Python's >> */
static int64_t shr11(int64_t a) { return a >= 0 ? a >> 11 : -((-a + 2047) >> 11); }

/* the samples of the first nf frames of the wave's VADPCM (decode()) */
static int16_t *vadpcm_decode(const swave *w, size_t nf, const char *what) {
    int o = w->order, rl = o + 8;
    int32_t *tb = vadpcm_tables(w);
    int16_t *out = malloc(nf * 16 * sizeof *out + 2);
    int32_t state[16] = {0};
    for (size_t f = 0; f < nf; f++) {
        const uint8_t *d = w->data + 9 * f;
        int sh = d[0] >> 4, p = d[0] & 15;
        if (p >= w->npred)
            die("%s: %s: frame %zu uses predictor %d of %d", cur_file, what, f, p, w->npred);
        const int32_t *t = tb + (size_t)p * 8 * rl;
        int32_t ix[16];
        for (int i = 0; i < 8; i++) {
            int hi = d[1 + i] >> 4, lo = d[1 + i] & 15;
            ix[2 * i] = (hi > 7 ? hi - 16 : hi) * (1 << sh);
            ix[2 * i + 1] = (lo > 7 ? lo - 16 : lo) * (1 << sh);
        }
        for (int j = 0; j < 16; j += 8) {
            int32_t vec[24];
            for (int m = 0; m < o; m++)
                vec[m] = state[(j == 0 ? 16 : 8) - o + m];
            for (int m = 0; m < 8; m++)
                vec[o + m] = ix[j + m];
            for (int i = 0; i < 8; i++) {
                int64_t acc = 0;
                for (int m = 0; m < o + i; m++)
                    acc += (int64_t)t[i * rl + m] * vec[m];
                state[j + i] = clamp16(shr11(acc) + ix[j + i]);
            }
        }
        for (int i = 0; i < 16; i++)
            out[16 * f + i] = (int16_t)state[i];
    }
    free(tb);
    return out;
}

/* round(a / 2^e) with ties to even, as Python's round() of the quotient */
static int64_t div_round(int64_t a, int e) {
    int64_t s = (int64_t)1 << e;
    int64_t q = a >= 0 ? a >> e : -((-a) >> e);     /* toward zero */
    int64_t r = a - q * s;                           /* same sign as a */
    int64_t r2 = 2 * (r < 0 ? -r : r);
    if (r2 > s || (r2 == s && (q & 1)))
        q += a >= 0 ? 1 : -1;
    return q;
}

/* VADPCM of pcm with the wave's book (bm64sound.py's encode, bit for bit):
   per frame the predictor and scale whose decoded samples are nearest */
static uint8_t *vadpcm_encode(const swave *w, const int16_t *pcm, size_t n, size_t *len, const char *what) {
    if (w->order < 1 || w->order > 16 || w->npred < 1)
        die("%s: %s: a book of order %d with %d predictors can't encode", cur_file, what, w->order, w->npred);
    int o = w->order, rl = o + 8;
    int32_t *tb = vadpcm_tables(w);
    size_t nf = (n + 15) / 16;
    uint8_t *out = malloc(nf * 9 + 2);
    size_t ol = 0;
    int32_t state[16] = {0};
    for (size_t f = 0; f < nf; f++) {
        int32_t x[16];
        for (int i = 0; i < 16; i++)
            x[i] = 16 * f + i < n ? pcm[16 * f + i] : 0;
        int have = 0, bp = 0, be = 0;
        int64_t best = 0;
        int bnib[16];
        int32_t bst[16];
        for (int p = 0; p < w->npred; p++) {
            const int32_t *t = tb + (size_t)p * 8 * rl;
            int64_t err = 0;
            for (int e = 0; e < 13; e++) {
                int32_t st[16], vec[24];
                int nib[16];
                memcpy(st, state, sizeof st);
                err = 0;
                for (int j = 0; j < 16; j += 8) {
                    for (int m = 0; m < o; m++)
                        vec[m] = st[(j == 0 ? 16 : 8) - o + m];
                    for (int i = 0; i < 8; i++) {
                        int64_t acc = 0;
                        for (int m = 0; m < o + i; m++)
                            acc += (int64_t)t[i * rl + m] * vec[m];
                        int64_t pred = shr11(acc);
                        int64_t q = div_round(x[j + i] - pred, e);
                        q = q < -8 ? -8 : q > 7 ? 7 : q;
                        int32_t v = clamp16(pred + q * (1 << e));
                        vec[o + i] = (int32_t)q * (1 << e);
                        st[j + i] = v;
                        nib[j + i] = (int)(q & 15);
                        err += (int64_t)(x[j + i] - v) * (x[j + i] - v);
                    }
                    if (have && err >= best)
                        break;
                }
                if (!have || err < best) {
                    have = 1;
                    best = err;
                    bp = p;
                    be = e;
                    memcpy(bnib, nib, sizeof bnib);
                    memcpy(bst, st, sizeof bst);
                }
                if (err == 0)
                    break;
            }
            if (best == 0)
                break;
        }
        memcpy(state, bst, sizeof state);
        out[ol++] = (uint8_t)(be << 4 | bp);
        for (int i = 0; i < 16; i += 2)
            out[ol++] = (uint8_t)(bnib[i] << 4 | bnib[i + 1]);
    }
    if (ol & 1)
        out[ol++] = 0;
    free(tb);
    *len = ol;
    return out;
}

/* a WAV's samples, and the VADPCM they were decoded from if its bm64 chunk
   is there and its sha1 is still the samples' (read_wav); *orig NULL if not */
static int16_t *read_wav(const char *path, size_t *n, uint8_t **orig, size_t *olen) {
    size_t len;
    uint8_t *b = must_read(path, &len);
    if (len < 12 || memcmp(b, "RIFF", 4) || memcmp(b + 8, "WAVE", 4))
        die("%s: not a WAV file", path);
    const uint8_t *fmt = NULL, *data = NULL, *own = NULL;
    size_t fl = 0, dl = 0, ol = 0;
    for (size_t p = 12; p + 8 <= len;) {
        size_t k = (size_t)b[p + 4] | (size_t)b[p + 5] << 8 | (size_t)b[p + 6] << 16 | (size_t)b[p + 7] << 24;
        size_t avail = p + 8 + k <= len ? k : len - p - 8;
        if (!fmt && !memcmp(b + p, "fmt ", 4))
            fmt = b + p + 8, fl = avail;
        else if (!data && !memcmp(b + p, "data", 4))
            data = b + p + 8, dl = avail;
        else if (!own && !memcmp(b + p, "bm64", 4))
            own = b + p + 8, ol = avail;
        p += 8 + k + (k & 1);
    }
    if (!fmt || !data)
        die("%s: no fmt or data chunk", path);
    if (fl < 16)
        die("%s: a short fmt chunk", path);
    int tag = fmt[0] | fmt[1] << 8, nch = fmt[2] | fmt[3] << 8, bits = fmt[14] | fmt[15] << 8;
    if ((tag != 1 && tag != 0xFFFE) || nch != 1 || bits != 16)
        die("%s: must be 16-bit mono PCM (is format %d, %d channels, %d bits)", path, tag, nch, bits);
    dl &= ~(size_t)1;
    int16_t *pcm = malloc(dl + 2);
    for (size_t i = 0; i < dl / 2; i++)
        pcm[i] = (int16_t)(data[2 * i] | data[2 * i + 1] << 8);
    *n = dl / 2;
    *orig = NULL;
    *olen = 0;
    if (own && ol >= 20) {
        uint8_t h[20];
        sha1_raw(data, dl, h);
        if (!memcmp(h, own, 20)) {
            *olen = ol - 20;
            *orig = malloc(*olen + 1);
            memcpy(*orig, own + 20, *olen);
        }
    }
    free(b);
    return pcm;
}

/* the waves of a yaml list (bm64sound.py's _load_waves); an edited WAV is
   encoded again, its loop's state then derived from the new data */
static swave *load_waves(const char *dir, const ynode *ys, int *count) {
    seq_of(ys, "waves");
    swave *ws = calloc((size_t)ys->n + 1, sizeof *ws);
    for (int k = 0; k < ys->n; k++) {
        const ynode *y = ys->items[k];
        swave *w = &ws[k];
        char what[32];
        snprintf(what, sizeof what, "wave %d", k);
        const ynode *t = ymap(y, "type");
        w->type = t && t->type == Y_SCALAR && !strcmp(t->str, "raw16") ? 1 : 0;
        if (w->type == 0) {
            const ynode *book = ymap(y, "book");
            w->order = (int)num_in(ymap(book, "order"), -0x80000000ll, 0x7FFFFFFF, "order");
            const ynode *c = seq_of(ymap(book, "coefs"), "coefs");
            w->ncoefs = c->n;
            w->coefs = malloc((size_t)c->n * 2 + 2);
            for (int i = 0; i < c->n; i++)
                w->coefs[i] = (int16_t)num_in(c->items[i], -32768, 32767, "coefs");
            if (w->order < 1)
                die("%s: %s: order %d", cur_file, what, w->order);
            w->npred = w->ncoefs / (8 * w->order);
        }
        const ynode *lp = ymap(y, "loop");
        if (!ynull(lp)) {
            w->has_loop = 1;
            w->start = (uint32_t)key_in(lp, "start", 0, 0xFFFFFFFFll);
            w->end = (uint32_t)key_in(lp, "end", 0, 0xFFFFFFFFll);
            w->count = (int32_t)key_in(lp, "count", -0x80000000ll, 0x7FFFFFFF);
            const ynode *st = ymap(lp, "state");
            if (!ynull(st)) {
                seq_n(st, 16, "state");
                w->has_state = 1;
                for (int i = 0; i < 16; i++)
                    w->state[i] = (int16_t)num_in(st->items[i], -32768, 32767, "state");
            }
        }
        char *path = join(dir, str_of(ymap(y, "file"), "file"));
        size_t n;
        int16_t *pcm = read_wav(path, &n, &w->data, &w->len);
        if (!w->data) {
            if (w->type == 0) {
                w->data = vadpcm_encode(w, pcm, n, &w->len, what);
            } else {
                w->data = malloc(2 * n + 1);
                for (size_t i = 0; i < n; i++)
                    be16(w->data + 2 * i, (uint16_t)pcm[i]);
                w->len = 2 * n;
            }
            w->has_state = 0;
            if (host_verbose)
                host_log("pack %s: %s: edited, encoded again (%zu bytes)\n", pack_path, path, w->len);
        }
        free(pcm);
        free(path);
    }
    *count = ys->n;
    return ws;
}

static void free_waves(swave *ws, int n) {
    for (int i = 0; i < n; i++) {
        free(ws[i].coefs);
        free(ws[i].data);
    }
    free(ws);
}

/* each wave's loop state: the yaml's, else the decoded frame that holds
   the loop's start (_states and loop_state) */
static void wave_states(swave *ws, int n) {
    for (int k = 0; k < n; k++) {
        swave *w = &ws[k];
        size_t ns = w->type == 0 ? w->len / 9 * 16 : w->len / 2;
        if (w->has_loop && !(w->start <= w->end && w->end <= ns))
            die("%s: wave %d: loop %u-%u outside its %zu samples", cur_file, k, w->start, w->end, ns);
        if (!w->has_loop || w->type != 0 || w->has_state)
            continue;
        size_t f = w->start / 16;
        size_t nf = f + 1 <= w->len / 9 ? f + 1 : w->len / 9;
        char what[32];
        snprintf(what, sizeof what, "wave %d", k);
        int16_t *pcm = vadpcm_decode(w, nf, what);
        for (int i = 0; i < 16; i++)
            w->state[i] = 16 * f + i < ns ? pcm[16 * f + i] : 0;
        free(pcm);
    }
}

/* the wave data: `unused` first, then each wave 8-aligned (_waves_data) */
static uint32_t *waves_data(const swave *ws, int n, const uint8_t *unused, size_t ulen, buf *tbl) {
    uint32_t *bases = malloc((size_t)n * 4 + 4);
    bput(tbl, unused, ulen);
    for (int k = 0; k < n; k++) {
        bzeros(tbl, align8(tbl->n) - tbl->n);
        bases[k] = (uint32_t)tbl->n;
        bput(tbl, ws[k].data, ws[k].len);
    }
    return bases;
}

/* records placed one after another, 8-aligned (_Out) */
static uint32_t place(buf *b, size_t size) {
    size_t at = align8(b->n);
    bzeros(b, at + size - b->n);
    return (uint32_t)at;
}

static int idx_of(const ynode *n, int count, const char *what) {
    return (int)num_in(n, 0, count - 1, what);
}

static uint32_t put_envelope(buf *b, const ynode *e) {
    seq_n(e, 5, "an envelope");
    uint32_t at = place(b, 16);
    for (int i = 0; i < 3; i++)
        be32(b->p + at + 4 * i, (uint32_t)num_in(e->items[i], -0x80000000ll, 0x7FFFFFFF, "an envelope"));
    b->p[at + 12] = (uint8_t)num_in(e->items[3], 0, 255, "an envelope");
    b->p[at + 13] = (uint8_t)num_in(e->items[4], 0, 255, "an envelope");
    return at;
}

static uint32_t put_book(buf *b, const swave *w) {
    uint32_t at = place(b, 8 + 2 * (size_t)w->ncoefs);
    be32(b->p + at, (uint32_t)w->order);
    be32(b->p + at + 4, (uint32_t)w->npred);
    for (int i = 0; i < w->ncoefs; i++)
        be16(b->p + at + 8 + 2 * i, (uint16_t)w->coefs[i]);
    return at;
}

static uint32_t put_loop(buf *b, const swave *w) {
    uint32_t at = place(b, w->type == 0 ? 44 : 12);
    be32(b->p + at, w->start);
    be32(b->p + at + 4, w->end);
    be32(b->p + at + 8, (uint32_t)w->count);
    if (w->type == 0)
        for (int i = 0; i < 16; i++)
            be16(b->p + at + 12 + 2 * i, (uint16_t)w->state[i]);
    return at;
}

static uint32_t put_wavetable(buf *b, const swave *w, uint32_t base, uint32_t loop, uint32_t book) {
    uint32_t at = place(b, 20);
    be32(b->p + at, base);
    be32(b->p + at + 4, (uint32_t)w->len);
    b->p[at + 8] = (uint8_t)w->type;
    be32(b->p + at + 12, loop);
    be32(b->p + at + 16, w->type == 0 ? book : 0);
    return at;
}

static void put_sound(uint8_t *p, const ynode *s, uint32_t env, uint32_t km, uint32_t wave) {
    be32(p, env);
    be32(p + 4, km);
    be32(p + 8, wave);
    p[12] = (uint8_t)key_in(s, "pan", 0, 255);
    p[13] = (uint8_t)key_in(s, "volume", 0, 255);
    p[14] = (uint8_t)key_in(s, "flags", 0, 255);
    p[15] = 0;
}

/* the bank file's .ctl and .tbl, in ic's layout (pack_ctl) */
static void pack_ctl(const char *dir, const ynode *bf, buf *ctl, buf *tbl) {
    const ynode *banks = seq_of(ymap(bf, "banks"), "banks");
    const ynode *insts = seq_of(ymap(bf, "instruments"), "instruments");
    const ynode *sounds = seq_of(ymap(bf, "sounds"), "sounds");
    const ynode *envs = seq_of(ymap(bf, "envelopes"), "envelopes");
    int nw;
    swave *ws = load_waves(dir, ymap(bf, "waves"), &nw);
    size_t ulen = 0;
    uint8_t *unused = ynull(ymap(bf, "unused")) ? NULL : read_rel(dir, ymap(bf, "unused"), "unused", &ulen);
    uint32_t *bases = waves_data(ws, nw, unused, ulen, tbl);
    wave_states(ws, nw);
    int64_t *env_at = malloc(((size_t)envs->n + 1) * sizeof *env_at);
    int64_t *snd_at = malloc(((size_t)sounds->n + 1) * sizeof *snd_at);
    int64_t *wave_at = malloc(((size_t)nw + 1) * sizeof *wave_at);
    int64_t *inst_at = malloc(((size_t)insts->n + 1) * sizeof *inst_at);
    for (int i = 0; i < envs->n; i++) env_at[i] = -1;
    for (int i = 0; i < sounds->n; i++) snd_at[i] = -1;
    for (int i = 0; i < nw; i++) wave_at[i] = -1;
    for (int i = 0; i < insts->n; i++) inst_at[i] = -1;
    int nb = banks->n;
    place(ctl, 4 + 4 * (size_t)nb);
    for (int i = 0; i < insts->n; i++) {
        const ynode *ins = insts->items[i];
        const ynode *ss = seq_of(ymap(ins, "sounds"), "sounds");
        /* its sounds not yet written, in the order of their indices */
        int *ks = malloc((size_t)ss->n * sizeof *ks + 4);
        for (int j = 0; j < ss->n; j++)
            ks[j] = idx_of(ss->items[j], sounds->n, "a sound");
        for (int a = 0; a < ss->n; a++)
            for (int c = a + 1; c < ss->n; c++)
                if (ks[c] < ks[a]) {
                    int t = ks[a];
                    ks[a] = ks[c];
                    ks[c] = t;
                }
        for (int j = 0; j < ss->n; j++) {
            int k = ks[j];
            if (snd_at[k] >= 0)
                continue;
            const ynode *s = sounds->items[k];
            uint32_t km = 0;
            const ynode *kmap = ymap(s, "keymap");
            if (!ynull(kmap)) {
                seq_n(kmap, 6, "keymap");
                km = place(ctl, 6);
                for (int m = 0; m < 5; m++)
                    ctl->p[km + m] = (uint8_t)num_in(kmap->items[m], 0, 255, "keymap");
                ctl->p[km + 5] = (uint8_t)num_in(kmap->items[5], -128, 127, "keymap");
            }
            int e = idx_of(ymap(s, "envelope"), envs->n, "envelope");
            if (env_at[e] < 0)
                env_at[e] = put_envelope(ctl, envs->items[e]);
            int w = idx_of(ymap(s, "wave"), nw, "wave");
            if (wave_at[w] < 0) {
                uint32_t book = 0, lp = 0;
                if (ws[w].type == 0)
                    book = put_book(ctl, &ws[w]);
                if (ws[w].has_loop)
                    lp = put_loop(ctl, &ws[w]);
                wave_at[w] = put_wavetable(ctl, &ws[w], bases[w], lp, book);
            }
            snd_at[k] = place(ctl, 16);
            put_sound(ctl->p + snd_at[k], s, (uint32_t)env_at[e], km, (uint32_t)wave_at[w]);
        }
        free(ks);
        uint32_t at = place(ctl, 16 + 4 * (size_t)ss->n);
        inst_at[i] = at;
        static const char *const f4[] = { "volume", "pan", "priority", "flags" };
        for (int m = 0; m < 4; m++)
            ctl->p[at + m] = (uint8_t)key_in(ins, f4[m], 0, 255);
        const ynode *trem = seq_n(ymap(ins, "trem"), 4, "trem"), *vib = seq_n(ymap(ins, "vib"), 4, "vib");
        for (int m = 0; m < 4; m++) {
            ctl->p[at + 4 + m] = (uint8_t)num_in(trem->items[m], 0, 255, "trem");
            ctl->p[at + 8 + m] = (uint8_t)num_in(vib->items[m], 0, 255, "vib");
        }
        be16(ctl->p + at + 12, (uint16_t)key_in(ins, "bendRange", -32768, 32767));
        if (ss->n > 0xFFFF)
            die("%s: instrument %d: %d sounds", cur_file, i, ss->n);
        be16(ctl->p + at + 14, (uint16_t)ss->n);
        for (int j = 0; j < ss->n; j++)
            be32(ctl->p + at + 16 + 4 * j, (uint32_t)snd_at[idx_of(ss->items[j], sounds->n, "a sound")]);
    }
    uint32_t *bank_at = malloc((size_t)nb * 4 + 4);
    for (int i = 0; i < nb; i++) {
        const ynode *b = banks->items[i];
        const ynode *bi = seq_of(ymap(b, "instruments"), "instruments");
        if (bi->n > 32767)
            die("%s: bank %d: %d instruments", cur_file, i, bi->n);
        uint32_t at = place(ctl, 12 + 4 * (size_t)bi->n);
        bank_at[i] = at;
        be16(ctl->p + at, (uint16_t)bi->n);
        ctl->p[at + 2] = (uint8_t)key_in(b, "flags", 0, 255);
        be32(ctl->p + at + 4, (uint32_t)key_in(b, "sampleRate", -0x80000000ll, 0x7FFFFFFF));
        const ynode *perc = ymap(b, "percussion");
        be32(ctl->p + at + 8, ynull(perc) ? 0 : (uint32_t)inst_at[idx_of(perc, insts->n, "percussion")]);
        for (int j = 0; j < bi->n; j++)
            be32(ctl->p + at + 12 + 4 * j,
                 ynull(bi->items[j]) ? 0 : (uint32_t)inst_at[idx_of(bi->items[j], insts->n, "an instrument")]);
    }
    if (nb > 32767)
        die("%s: %d banks", cur_file, nb);
    be16(ctl->p, 0x4231);
    be16(ctl->p + 2, (uint16_t)nb);
    for (int i = 0; i < nb; i++)
        be32(ctl->p + 4 + 4 * i, bank_at[i]);
    bzeros(ctl, align8(ctl->n) - ctl->n);
    free(bank_at);
    free(env_at);
    free(snd_at);
    free(wave_at);
    free(inst_at);
    free(bases);
    free(unused);
    free_waves(ws, nw);
}

/* T2's sounds' block and wave data, in Hudson's layout (pack_sounds) */
static void pack_sounds(const char *dir, const ynode *y, buf *blk, buf *tbl) {
    const ynode *sounds = seq_of(ymap(y, "sounds"), "sounds");
    const ynode *envs = seq_of(ymap(y, "envelopes"), "envelopes");
    int nw;
    swave *ws = load_waves(dir, ymap(y, "waves"), &nw);
    size_t ulen = 0;
    uint8_t *unused = ynull(ymap(y, "unused")) ? NULL : read_rel(dir, ymap(y, "unused"), "unused", &ulen);
    uint32_t *bases = waves_data(ws, nw, unused, ulen, tbl);
    wave_states(ws, nw);
    int64_t *env_at = malloc(((size_t)envs->n + 1) * sizeof *env_at);
    int64_t *wave_at = malloc(((size_t)nw + 1) * sizeof *wave_at);
    for (int i = 0; i < envs->n; i++) env_at[i] = -1;
    for (int i = 0; i < nw; i++) wave_at[i] = -1;
    place(blk, 16 * (size_t)sounds->n);
    for (int k = 0; k < sounds->n; k++) {
        const ynode *s = sounds->items[k];
        int e = idx_of(ymap(s, "envelope"), envs->n, "envelope");
        if (env_at[e] < 0)
            env_at[e] = put_envelope(blk, envs->items[e]);
        int w = idx_of(ymap(s, "wave"), nw, "wave");
        if (wave_at[w] < 0) {
            uint32_t book = 0, lp = 0;
            if (ws[w].has_loop)
                lp = put_loop(blk, &ws[w]);
            if (ws[w].type == 0)
                book = put_book(blk, &ws[w]);
            wave_at[w] = put_wavetable(blk, &ws[w], bases[w], lp, book);
        }
        put_sound(blk->p + 16 * k, s, (uint32_t)env_at[e], 0, (uint32_t)wave_at[w]);
    }
    bzeros(blk, align8(blk->n) - blk->n);
    free(env_at);
    free(wave_at);
    free(bases);
    free(unused);
    free_waves(ws, nw);
}

/* ---- sequences: MIDI files to libaudio's compact sequences (bm64sound.py's
   midi_to_cseq and cseq_write) -------------------------------------------- */

#define CSEQ_TRACKS 16

enum { EV_MIDI, EV_NOTE, EV_TEMPO, EV_LOOPSTART, EV_LOOPEND };

typedef struct {
    uint32_t tick, mtrk, order;     /* the sort key: in time, by MTrk, in its order */
    int kind;
    uint8_t b[3];                   /* MIDI: the status and data; NOTE: status, key, velocity;
                                       LOOPSTART: number, byte; LOOPEND: count, current, number */
    int nb;                         /* MIDI: how many of b */
    uint32_t v;                     /* NOTE: the duration; TEMPO: the tempo */
    int open;                       /* NOTE: not turned off yet */
} sev;

typedef struct {
    sev *e;
    size_t n, cap;
    int present;
    uint32_t end;
} strack;

static sev *sev_add(strack *t) {
    if (t->n == t->cap) {
        t->cap = t->cap * 2 + 64;
        t->e = realloc(t->e, t->cap * sizeof *t->e);
        if (!t->e)
            die("out of memory");
    }
    sev *e = &t->e[t->n++];
    memset(e, 0, sizeof *e);
    return e;
}

static int sev_cmp(const void *a, const void *b) {
    const sev *x = a, *y = b;
    if (x->tick != y->tick)
        return x->tick < y->tick ? -1 : 1;
    if (x->mtrk != y->mtrk)
        return x->mtrk < y->mtrk ? -1 : 1;
    return x->order < y->order ? -1 : x->order > y->order;
}

static void put_var(buf *b, uint32_t v, int esc) {
    uint8_t t[5];
    int n = 0;
    t[n++] = v & 0x7F;
    for (v >>= 7; v; v >>= 7)
        t[n++] = 0x80 | (v & 0x7F);
    while (n--) {
        bput(b, &t[n], 1);
        if (esc && t[n] == 0xFE)
            bput(b, &t[n], 1);
    }
}

/* bytes the track reads through __getTrackByte: a 0xFE doubled */
static void put_esc(buf *b, const uint8_t *p, size_t n) {
    for (size_t i = 0; i < n; i++) {
        bput(b, &p[i], 1);
        if (p[i] == 0xFE)
            bput(b, &p[i], 1);
    }
}

/* cseq_write: per track the delta times, the events with running status
   (none after a meta event), note-ons with their durations, a loop end's
   distance back to the most recent loop start of its number; zeros to 8 */
static void cseq_write(const strack *tr, uint32_t div, const char *name, buf *out) {
    size_t base = out->n;
    bzeros(out, 0x44);
    be32(out->p + base + 0x40, div);
    for (int i = 0; i < CSEQ_TRACKS; i++) {
        const strack *t = &tr[i];
        if (!t->present)
            continue;
        be32(out->p + base + 4 * i, (uint32_t)(out->n - base));
        uint32_t at = 0;
        int last = 0;
        size_t *starts = malloc((t->n + 1) * sizeof *starts);
        uint8_t *snum = malloc(t->n + 1);
        size_t ns = 0;
        for (size_t k = 0; k < t->n; k++) {
            const sev *e = &t->e[k];
            put_var(out, e->tick - at, 1);
            at = e->tick;
            switch (e->kind) {
            case EV_MIDI:
            case EV_NOTE: {
                int n = e->kind == EV_NOTE ? 3 : e->nb;
                if (e->b[0] == last)
                    put_esc(out, e->b + 1, (size_t)n - 1);
                else
                    put_esc(out, e->b, (size_t)n);
                last = e->b[0];
                if (e->kind == EV_NOTE)
                    put_var(out, e->v, 1);
                break;
            }
            case EV_TEMPO: {
                uint8_t m[3] = { (uint8_t)(e->v >> 16), (uint8_t)(e->v >> 8), (uint8_t)e->v };
                bput(out, "\xff\x51", 2);
                put_esc(out, m, 3);
                last = 0;
                break;
            }
            case EV_LOOPSTART:
                bput(out, "\xff\x2e", 2);
                put_esc(out, e->b, 2);
                snum[ns] = e->b[0];
                starts[ns++] = out->n - base;
                last = 0;
                break;
            case EV_LOOPEND: {
                size_t j = ns;
                while (j > 0 && snum[j - 1] != e->b[2])
                    j--;
                if (!j)
                    die("%s: track %d: a loop end at tick %u without a loop start %d before it",
                        name, i, e->tick, e->b[2]);
                bput(out, "\xff\x2d", 2);
                bput(out, e->b, 2);
                bbe32(out, (uint32_t)(out->n - base + 4 - starts[j - 1]));
                last = 0;
                break;
            }
            }
        }
        put_var(out, t->end - at, 1);
        bput(out, "\xff\x2f", 2);
        free(starts);
        free(snum);
    }
    bzeros(out, align8(out->n - base) - (out->n - base));
}

static uint32_t smf_var(const uint8_t *d, size_t *p, size_t end, const char *name) {
    uint32_t v = 0;
    for (int i = 0; i < 4; i++) {
        if (*p >= end)
            die("%s: a track ends inside an event", name);
        uint8_t c = d[(*p)++];
        v = v << 7 | (c & 0x7F);
        if (!(c & 0x80))
            return v;
    }
    die("%s: a variable-length number of more than four bytes", name);
}

/* midi_to_cseq: the bm64 chunk's bytes while the file before it is what
   they were written with, else the MIDI's events as a compact sequence (the
   tracks the channels; an MTrk's tempo and loop events and its end with its
   first channel's track, 0 without one; note-offs paired first in, first
   out; system exclusive and other meta events dropped) */
static void midi_to_cseq(const uint8_t *d, size_t len, const char *name, buf *out) {
    if (len < 4 || memcmp(d, "MThd", 4))
        die("%s: not a standard MIDI file", name);
    size_t p = 0;
    size_t (*trk)[2] = NULL;
    int ntrk = 0, have_hdr = 0;
    uint32_t fmt = 0, div = 0;
    while (p + 8 <= len) {
        uint32_t n = rbe32(d + p + 4);
        if (p + 8 + n > len)
            die("%s: chunk %.4s runs past the end", name, (const char *)d + p);
        const uint8_t *body = d + p + 8;
        if (!memcmp(d + p, "MThd", 4)) {
            if (n < 6)
                die("%s: a short MThd", name);
            fmt = (uint32_t)body[0] << 8 | body[1];
            div = (uint32_t)body[4] << 8 | body[5];
            have_hdr = 1;
        } else if (!memcmp(d + p, "MTrk", 4)) {
            trk = realloc(trk, (size_t)(ntrk + 1) * sizeof *trk);
            trk[ntrk][0] = p + 8;
            trk[ntrk][1] = p + 8 + n;
            ntrk++;
        } else if (!memcmp(d + p, "bm64", 4) && n >= 20) {
            uint8_t h[20];
            sha1_raw(d, p, h);
            if (!memcmp(h, body, 20)) {
                bput(out, body + 20, n - 20);
                free(trk);
                return;
            }
        }
        p += 8 + n;
    }
    if (!have_hdr)
        die("%s: no MThd", name);
    if (fmt > 1)
        die("%s: format %u (0 or 1)", name, fmt);
    if ((div & 0x8000) || !div)
        die("%s: SMPTE time (ticks per quarter note only)", name);
    strack tr[CSEQ_TRACKS];
    memset(tr, 0, sizeof tr);
    for (int m = 0; m < ntrk; m++) {
        size_t q = trk[m][0], end = trk[m][1];
        uint32_t t = 0, tend = 0, order = 0;
        int run = 0, first_ch = -1, has_ch = 0, has_meta = 0;
        strack own[CSEQ_TRACKS + 1];    /* this MTrk's events: per channel, and its metas */
        memset(own, 0, sizeof own);
        while (q < end) {
            t += smf_var(d, &q, end, name);
            if (q >= end)
                die("%s: a track ends inside an event", name);
            uint8_t st = d[q];
            if (st == 0xFF) {
                if (q + 2 > end)
                    die("%s: a track ends inside an event", name);
                uint8_t ty = d[q + 1];
                size_t r = q + 2;
                uint32_t ln = smf_var(d, &r, end, name);
                if (r + ln > end)
                    die("%s: a meta event runs past its track", name);
                const uint8_t *md = d + r;
                q = r + ln;
                run = 0;
                if (ty == 0x2F) {
                    tend = t;
                    break;
                }
                sev *e = NULL;
                if (ty == 0x51 && ln == 3) {
                    e = sev_add(&own[CSEQ_TRACKS]);
                    e->kind = EV_TEMPO;
                    e->v = (uint32_t)md[0] << 16 | (uint32_t)md[1] << 8 | md[2];
                } else if (ty == 0x2E && (ln == 1 || ln == 2)) {
                    e = sev_add(&own[CSEQ_TRACKS]);
                    e->kind = EV_LOOPSTART;
                    e->b[0] = md[0];
                    e->b[1] = ln == 2 ? md[1] : 0xFF;
                } else if (ty == 0x2D && (ln == 2 || ln == 3)) {
                    e = sev_add(&own[CSEQ_TRACKS]);
                    e->kind = EV_LOOPEND;
                    e->b[0] = md[0];
                    e->b[1] = ln == 3 ? md[2] : md[0];
                    e->b[2] = md[1];
                } else if (ty == 0x51 || ty == 0x2E || ty == 0x2D)
                    die("%s: meta event 0x%02X of %u bytes", name, ty, ln);
                if (e) {
                    e->tick = t;
                    e->mtrk = (uint32_t)m;
                    e->order = order++;
                    has_meta = 1;
                }
                continue;
            }
            if (st == 0xF0 || st == 0xF7) {
                size_t r = q + 1;
                uint32_t ln = smf_var(d, &r, end, name);
                q = r + ln;
                run = 0;
                continue;
            }
            if (st & 0x80) {
                q++;
                run = st;
            } else if (!run)
                die("%s: running status with no status", name);
            else
                st = (uint8_t)run;
            if (st >= 0xF0)
                die("%s: status 0x%02X", name, st);
            int hi = st & 0xF0, ch = st & 15, nb = hi == 0xC0 || hi == 0xD0 ? 1 : 2;
            if (q + (size_t)nb > end)
                die("%s: a track ends inside an event", name);
            const uint8_t *b = d + q;
            q += (size_t)nb;
            if (first_ch < 0)
                first_ch = ch;
            if (hi == 0x80 || (hi == 0x90 && b[1] == 0)) {
                /* the first note of the key still on */
                strack *o = &own[ch];
                for (size_t k = 0; k < o->n; k++)
                    if (o->e[k].kind == EV_NOTE && o->e[k].open && o->e[k].b[1] == b[0]) {
                        o->e[k].open = 0;
                        o->e[k].v = t - o->e[k].tick;
                        break;
                    }
                continue;
            }
            sev *e = sev_add(&own[ch]);
            e->tick = t;
            e->mtrk = (uint32_t)m;
            e->order = order++;
            e->b[0] = st;
            e->b[1] = b[0];
            if (nb == 2)
                e->b[2] = b[1];
            e->nb = nb + 1;
            if (hi == 0x90) {
                e->kind = EV_NOTE;
                e->open = 1;
            } else
                e->kind = EV_MIDI;
            has_ch = 1;
        }
        if (t > tend)
            tend = t;
        int home = first_ch < 0 ? 0 : first_ch;
        for (int ch = 0; ch <= CSEQ_TRACKS; ch++) {
            strack *o = &own[ch];
            int to = ch == CSEQ_TRACKS ? home : ch;
            for (size_t k = 0; k < o->n; k++) {
                sev e = o->e[k];
                if (e.kind == EV_NOTE && e.open)
                    e.v = tend - e.tick;
                e.open = 0;
                *sev_add(&tr[to]) = e;
            }
            if (o->n && ch < CSEQ_TRACKS) {
                if (!tr[to].present || tend > tr[to].end)
                    tr[to].end = tend;
                tr[to].present = 1;
            }
            free(o->e);
        }
        if (has_meta || !has_ch) {
            if (!tr[home].present || tend > tr[home].end)
                tr[home].end = tend;
            tr[home].present = 1;
        }
    }
    free(trk);
    for (int i = 0; i < CSEQ_TRACKS; i++)
        if (tr[i].n)
            qsort(tr[i].e, tr[i].n, sizeof *tr[i].e, sev_cmp);
    cseq_write(tr, div, name, out);
    for (int i = 0; i < CSEQ_TRACKS; i++)
        free(tr[i].e);
}

static int ends_with(const char *s, const char *suf) {
    size_t a = strlen(s), b = strlen(suf);
    if (a < b)
        return 0;
    for (size_t i = 0; i < b; i++) {
        char c = s[a - b + i];
        if (c >= 'A' && c <= 'Z')
            c = (char)(c - 'A' + 'a');
        if (c != suf[i])
            return 0;
    }
    return 1;
}

/* a sequence's file: a .mid as midi_to_cseq, anything else as bytes */
static uint8_t *read_seq(const char *dir, const ynode *file, size_t *len) {
    const char *f = str_of(file, "file");
    uint8_t *d = read_rel(dir, file, "file", len);
    if (!ends_with(f, ".mid") && !ends_with(f, ".midi"))
        return d;
    buf b = {0};
    midi_to_cseq(d, *len, f, &b);
    free(d);
    *len = b.n;
    return b.p ? b.p : calloc(1, 1);
}

/* ---- T2's voice scripts from their text (bm64sound.py's scripts_pack) ---- */

static const struct {
    const char *name;
    uint8_t op;
    const char *args;   /* b u8, c s8, h u16, s s16, L a label */
} script_ops[] = {
    { "end", 0x80, "" },       { "stop", 0x81, "" },     { "wait", 0x82, "" },
    { "child", 0x83, "h" },    { "loop", 0x84, "bL" },   { "jump", 0x85, "L" },
    { "vibrato_set", 0x88, "bbb" },
    { "vol", 0x90, "b" },      { "vol_add", 0x91, "c" }, { "pan", 0x98, "b" },
    { "pan_add", 0x99, "c" },  { "pan_ramp", 0x9A, "bh" },
    { "pitch", 0xA0, "s" },    { "pitch_add", 0xA1, "s" }, { "vibrato", 0xA2, "b" },
    { "pitch_slide", 0xA3, "bss" }, { "fxmix", 0xA8, "b" },
};

static int is_ws(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f'; }

/* s[a..b) without the whitespace around it */
static void trim(const char *s, size_t *a, size_t *b) {
    while (*a < *b && is_ws(s[*a]))
        (*a)++;
    while (*b > *a && is_ws(s[*b - 1]))
        (*b)--;
}

/* Python's int(x, 0) of s[a..b): 1 and *v, or 0 */
static int py_int(const char *s, size_t a, size_t b, long long *v) {
    trim(s, &a, &b);
    int neg = 0;
    if (a < b && (s[a] == '+' || s[a] == '-'))
        neg = s[a++] == '-';
    int base = 10;
    if (b - a > 2 && s[a] == '0') {
        char x = s[a + 1] | 0x20;
        base = x == 'x' ? 16 : x == 'o' ? 8 : x == 'b' ? 2 : 10;
        if (base != 10)
            a += 2;
    }
    if (a >= b)
        return 0;
    if (base == 10 && s[a] == '0')     /* "0", "00": no other leading zeros */
        for (size_t i = a; i < b; i++)
            if (s[i] != '0' && s[i] != '_')
                return 0;
    long long r = 0;
    int digits = 0, under = 1;
    for (size_t i = a; i < b; i++) {
        char c = s[i];
        if (c == '_') {
            if (under)
                return 0;
            under = 1;
            continue;
        }
        int d = c >= '0' && c <= '9' ? c - '0' : (c | 0x20) >= 'a' && (c | 0x20) <= 'z' ? (c | 0x20) - 'a' + 10 : 99;
        if (d >= base)
            return 0;
        if (r > (1LL << 40))
            return 0;
        r = r * base + d;
        digits++;
        under = 0;
    }
    if (!digits || under)
        return 0;
    *v = neg ? -r : r;
    return 1;
}

typedef struct {
    int line;
    uint8_t op;
    uint32_t wait;
    int nargs;
    char kind[3];
    long long val[3];
    char *label[3];
} sinst;

typedef struct {
    char *name;
    size_t at;          /* the instruction it is before */
} slabel;

static void scripts_pack(const char *text, size_t tlen, const char *name, buf *out) {
    uint8_t *head = NULL;
    size_t hlen = 0;
    int have_head = 0;
    long long *entry = NULL;    /* script n: the instruction it is at, -1 if none */
    long long nentry = 0;
    slabel *labels = NULL;
    size_t nlab = 0;
    sinst *code = NULL;
    size_t ncode = 0, capcode = 0;
    int ln = 0;
    for (size_t p = 0; p < tlen;) {
        size_t e = p;
        while (e < tlen && text[e] != '\n')
            e++;
        size_t next = e + 1;
        ln++;
        for (size_t i = p; i < e; i++)
            if (text[i] == '#') {
                e = i;
                break;
            }
        size_t a = p, b = e;
        trim(text, &a, &b);
        p = next;
        if (a == b)
            continue;
        const char *s = text + a;
        size_t n = b - a;
        if (n >= 5 && !memcmp(s, "head:", 5)) {
            size_t ha = a + 5, hb = b;
            trim(text, &ha, &hb);
            char *h = malloc(hb - ha + 1);
            size_t k = 0;
            for (size_t i = ha; i < hb; i++)
                if (!is_ws(text[i]))
                    h[k++] = text[i];
            h[k] = 0;
            free(head);
            head = hex_of(h, &hlen, "head");
            free(h);
            have_head = 1;
            continue;
        }
        if (s[n - 1] == ':') {
            size_t la = a, lb = b - 1;
            trim(text, &la, &lb);
            if (lb - la > 7 && !memcmp(text + la, "script", 6) && is_ws(text[la + 6])) {
                long long v;
                if (!py_int(text, la + 6, lb, &v))
                    die("%s:%d: script %.*s: a number", name, ln, (int)(lb - la - 6), text + la + 6);
                if (v < 0 || v >= 0x8000)
                    die("%s:%d: script %lld: 0-32767", name, ln, v);
                if (v >= nentry) {
                    entry = realloc(entry, (size_t)(v + 1) * sizeof *entry);
                    for (long long k = nentry; k <= v; k++)
                        entry[k] = -1;
                    nentry = v + 1;
                }
                if (entry[v] >= 0)
                    die("%s:%d: script %lld twice", name, ln, v);
                entry[v] = (long long)ncode;
                continue;
            }
            int ok = lb > la && (((text[la] | 0x20) >= 'a' && (text[la] | 0x20) <= 'z') ||
                                 text[la] == '_' || text[la] == '.');
            for (size_t i = la; ok && i < lb; i++) {
                char c = text[i];
                ok = (c >= '0' && c <= '9') || ((c | 0x20) >= 'a' && (c | 0x20) <= 'z') || c == '_' || c == '.';
            }
            if (!ok)
                die("%s:%d: '%.*s': `script N:` or a label", name, ln, (int)(lb - la), text + la);
            for (size_t i = 0; i < nlab; i++)
                if (strlen(labels[i].name) == lb - la && !memcmp(labels[i].name, text + la, lb - la))
                    die("%s:%d: label %.*s twice", name, ln, (int)(lb - la), text + la);
            labels = realloc(labels, (nlab + 1) * sizeof *labels);
            labels[nlab].name = malloc(lb - la + 1);
            memcpy(labels[nlab].name, text + la, lb - la);
            labels[nlab].name[lb - la] = 0;
            labels[nlab++].at = ncode;
            continue;
        }
        /* the op, then its operands and `wait N` */
        size_t oa = a, ob = a;
        while (ob < b && !is_ws(text[ob]))
            ob++;
        int k = -1;
        for (size_t i = 0; i < sizeof script_ops / sizeof script_ops[0]; i++)
            if (strlen(script_ops[i].name) == ob - oa && !memcmp(script_ops[i].name, text + oa, ob - oa))
                k = (int)i;
        if (k < 0)
            die("%s:%d: %.*s: not an instruction", name, ln, (int)(ob - oa), text + oa);
        size_t ra = ob, rb = b;
        trim(text, &ra, &rb);
        if (ncode == capcode) {
            capcode = capcode * 2 + 256;
            code = realloc(code, capcode * sizeof *code);
        }
        sinst *in = &code[ncode];
        memset(in, 0, sizeof *in);
        in->line = ln;
        in->op = script_ops[k].op;
        const char *kinds = script_ops[k].args;
        long long w = 0;
        int have_wait = 0;
        size_t wa = 0, wb = 0;
        if (script_ops[k].op == 0x82) {
            for (size_t i = ra; i < rb; i++)
                if (text[i] == ' ')
                    die("%s:%d: wait N", name, ln);
            if (ra == rb)
                die("%s:%d: wait N", name, ln);
            have_wait = 1;
            wa = ra;
            wb = rb;
            rb = ra;
        } else {
            /* a trailing `wait N` (after whitespace, or all of it) */
            size_t q = rb;
            while (q > ra && !is_ws(text[q - 1]))
                q--;
            if (q < rb && q > ra) {
                size_t r = q;
                while (r > ra && is_ws(text[r - 1]))
                    r--;
                if (r >= ra + 4 && !memcmp(text + r - 4, "wait", 4) &&
                    (r == ra + 4 || is_ws(text[r - 5]))) {
                    have_wait = 1;
                    wa = q;
                    wb = rb;
                    rb = r - 4;
                    while (rb > ra && is_ws(text[rb - 1]))
                        rb--;
                }
            }
        }
        if (have_wait) {
            if (!py_int(text, wa, wb, &w))
                die("%s:%d: wait %.*s: a number", name, ln, (int)(wb - wa), text + wa);
            if (w < 0 || w > 0xFFFF)
                die("%s:%d: wait %lld: 0-65535", name, ln, w);
        }
        in->wait = (uint32_t)w;
        int nk = (int)strlen(kinds), nv = 0;
        size_t va = ra;
        if (ra < rb) {
            for (size_t i = ra; i <= rb; i++) {
                if (i < rb && text[i] != ',')
                    continue;
                if (nv >= nk)
                    die("%s:%d: %s takes %d operand(s)", name, ln, script_ops[k].name, nk);
                size_t xa = va, xb = i;
                trim(text, &xa, &xb);
                char kd = kinds[nv];
                in->kind[nv] = kd;
                if (kd == 'L') {
                    in->label[nv] = malloc(xb - xa + 1);
                    memcpy(in->label[nv], text + xa, xb - xa);
                    in->label[nv][xb - xa] = 0;
                } else {
                    long long v;
                    if (!py_int(text, xa, xb, &v))
                        die("%s:%d: %s: %.*s: a number", name, ln, script_ops[k].name, (int)(xb - xa), text + xa);
                    long long lo = kd == 'c' ? -128 : kd == 's' ? -32768 : 0;
                    long long hi = kd == 'b' ? 255 : kd == 'c' ? 127 : kd == 'h' ? 65535 : 32767;
                    if (v < lo || v > hi)
                        die("%s:%d: %s: %lld: %lld-%lld", name, ln, script_ops[k].name, v, lo, hi);
                    in->val[nv] = v;
                }
                nv++;
                va = i + 1;
            }
        }
        if (nv != nk)
            die("%s:%d: %s takes %d operand(s)", name, ln, script_ops[k].name, nk);
        in->nargs = nv;
        ncode++;
    }
    if (!have_head) {
        hlen = 4;
        head = calloc(1, 4);
    }
    if (!nentry)
        die("%s: no scripts", name);
    for (long long k = 0; k < nentry; k++)
        if (entry[k] < 0)
            die("%s: script %lld is missing (they run 0-%lld)", name, k, nentry - 1);
    size_t toff = 4 + hlen;
    size_t *at = malloc((ncode + 1) * sizeof *at);
    size_t p = toff + 2 * (size_t)nentry;
    for (size_t i = 0; i < ncode; i++) {
        at[i] = p;
        p += 3;
        for (int j = 0; j < code[i].nargs; j++)
            p += code[i].kind[j] == 'b' || code[i].kind[j] == 'c' ? 1 : 2;
    }
    at[ncode] = p;
    if (p > 0x10000)
        die("%s: %zu bytes; T2's table holds 16-bit offsets", name, p);
    size_t start = out->n;
    bbe32(out, (uint32_t)toff);
    bput(out, head, hlen);
    for (long long k = 0; k < nentry; k++) {
        if ((size_t)entry[k] >= ncode)
            die("%s: script %lld has no instructions", name, k);
        bbe16(out, (uint32_t)at[entry[k]]);
    }
    for (size_t i = 0; i < ncode; i++) {
        sinst *in = &code[i];
        bbyte(out, in->op);
        bbe16(out, in->wait);
        for (int j = 0; j < in->nargs; j++) {
            long long v = in->val[j];
            if (in->kind[j] == 'L') {
                size_t li = 0;
                while (li < nlab && strcmp(labels[li].name, in->label[j]))
                    li++;
                if (li == nlab)
                    die("%s:%d: label %s: not defined", name, in->line, in->label[j]);
                if (labels[li].at >= ncode)
                    die("%s:%d: label %s: at the end", name, in->line, in->label[j]);
                v = (long long)at[labels[li].at] - (long long)at[i];
                if (v < -0x8000 || v >= 0x8000)
                    die("%s:%d: label too far (%lld bytes)", name, in->line, v);
                free(in->label[j]);
            }
            if (in->kind[j] == 'b' || in->kind[j] == 'c')
                bbyte(out, v);
            else
                bbe16(out, (uint32_t)v & 0xFFFF);
        }
    }
    (void)start;
    for (size_t i = 0; i < nlab; i++)
        free(labels[i].name);
    free(labels);
    free(code);
    free(at);
    free(entry);
    free(head);
}

/* the scripts' file: a .txt as scripts_pack, anything else as bytes */
static uint8_t *read_scripts(const char *dir, const ynode *file, size_t *len) {
    const char *f = str_of(file, "scripts");
    uint8_t *d = read_rel(dir, file, "scripts", len);
    if (!ends_with(f, ".txt"))
        return d;
    buf b = {0};
    scripts_pack((const char *)d, *len, f, &b);
    free(d);
    *len = b.n;
    return b.p;
}

static void pack_s2(const char *dir, const ynode *y, buf *out) {
    const ynode *seqs = seq_of(ymap(y, "sequences"), "sequences");
    int n = seqs->n;
    if (n > 32767)
        die("%s: %d sequences", cur_file, n);
    buf ctl = {0}, body = {0};
    pack_ctl(dir, ymap(y, "bankfile"), &ctl, &body);
    size_t hdr = 4 + 24 * (size_t)n, ctl_at = (hdr + 15) & ~(size_t)15, tbl_at = ctl_at + ctl.n;
    uint8_t **data = calloc((size_t)n + 1, sizeof *data);
    size_t *dlen = calloc((size_t)n + 1, sizeof *dlen), *where = calloc((size_t)n + 1, sizeof *where);
    for (int i = 0; i < n; i++)
        data[i] = read_seq(dir, ymap(seqs->items[i], "file"), &dlen[i]);
    /* the layout's order (those it has, in it), then the rest */
    const ynode *lay = ymap(y, "layout");
    if (!ynull(lay))
        seq_of(lay, "layout");
    else
        lay = NULL;
    int *order = malloc(((size_t)n + (lay ? (size_t)lay->n : 0) + 1) * sizeof *order), no = 0;
    char *in = calloc((size_t)n + 1, 1);
    if (lay) {
        for (int i = 0; i < lay->n; i++) {
            long long v = int_of(lay->items[i], "layout");
            if (v < 0)
                die("%s: layout: %lld", cur_file, v);
            if (v < n) {
                order[no++] = (int)v;
                in[v] = 1;
            }
        }
    }
    for (int i = 0; i < n; i++)
        if (!in[i])
            order[no++] = i;
    for (int k = 0; k < no; k++) {
        int i = order[k];
        bzeros(&body, align8(tbl_at + body.n) - tbl_at - body.n);
        where[i] = tbl_at + body.n;
        bput(&body, data[i], dlen[i]);
    }
    bput(out, "S2", 2);
    bbe16(out, (uint32_t)n);
    for (int i = 0; i < n; i++) {
        if (dlen[i] > 0x7FFFFFFF)
            die("%s: sequence %d: too long", cur_file, i);
        bbe32(out, (uint32_t)where[i]);
        bbe32(out, (uint32_t)dlen[i]);
    }
    long long pad = key_in(y, "pad", 0, 0xFFFF);
    for (int i = 0; i < n; i++) {
        const ynode *s = seqs->items[i];
        bbyte(out, key_in(s, "bank", 0, 255));
        bbyte(out, key_in(s, "vol", -128, 127));
        bbe16(out, (uint32_t)pad);
        bbe32(out, (uint32_t)ctl_at);
        bbe32(out, (uint32_t)ctl.n);
        bbe32(out, (uint32_t)tbl_at);
    }
    for (size_t i = hdr; i < ctl_at; i++)
        bbyte(out, 0xFF);
    bput(out, ctl.p, ctl.n);
    bput(out, body.p, body.n);
    for (int i = 0; i < n; i++)
        free(data[i]);
    free(data);
    free(dlen);
    free(where);
    free(order);
    free(in);
    free(ctl.p);
    free(body.p);
}

/* Python's truth of a yaml value that is a bool or a number */
static int truthy(const ynode *f, const char *what) {
    if (ynull(f))
        return 0;
    if (bool_of(f))
        return 1;
    static const char *const no[] = { "false", "False", "FALSE", "no", "No", "NO", "off", "Off", "OFF" };
    for (size_t i = 0; i < sizeof no / sizeof no[0]; i++)
        if (f->type == Y_SCALAR && !strcmp(f->str, no[i]))
            return 0;
    return int_of(f, what) != 0;
}

static void pack_t2(const char *dir, const ynode *y, buf *out) {
    const ynode *table = seq_of(ymap(y, "table"), "table");
    int n = table->n;
    if (n > 32767)
        die("%s: %d table entries", cur_file, n);
    size_t start = out->n;
    bput(out, "T2", 2);
    bbe16(out, (uint32_t)n);
    for (int i = 0; i < n; i++) {
        const ynode *r = table->items[i];
        long long b0, b1;
        if (ymap(r, "script")) {
            long long sc = int_of(ymap(r, "script"), "script");
            if (sc < 0 || sc >= 0x8000)
                die("%s: T2 script %lld: more than 15 bits", cur_file, sc);
            b0 = 0x80 | sc >> 8;
            b1 = sc & 0xFF;
        } else {
            b0 = int_of(ymap(r, "pan"), "pan");
            b1 = key_in(r, "vol", 0, 255);
            if (b0 < 0 || b0 >= 0x80)
                die("%s: T2 pan %lld: 0-127 (a negative byte is a script)", cur_file, b0);
        }
        long long snd = int_of(ymap(r, "sound"), "sound");
        if (snd < 0 || snd >= 0x8000)
            die("%s: T2 sound %lld: 0-32767", cur_file, snd);
        const ynode *f = ymap(r, "unkF");
        int unkf = truthy(f, "unkF");
        bbyte(out, b0);
        bbyte(out, b1);
        bbyte(out, key_in(r, "unkE", -128, 127));
        bbyte(out, key_in(r, "prio", 0, 255));
        bbe16(out, (uint32_t)(snd | (unkf ? 0x8000 : 0)));
        bbe16(out, (uint32_t)key_in(r, "rate", 0, 0xFFFF));
    }
    size_t l = out->n - start, h = l + l % 8;
    buf blk = {0}, tbl = {0};
    pack_sounds(dir, y, &blk, &tbl);
    size_t scl;
    uint8_t *scripts = read_scripts(dir, ymap(y, "scripts"), &scl);
    if (scl > 32767)
        die("%s: the scripts are %zu bytes (a s16 counts them)", cur_file, scl);
    size_t rom = align8(h + 0x1C), tablen = align8(tbl.n), srom = rom + blk.n + tablen;
    const ynode *sounds = ymap(y, "sounds");
    bzeros(out, h - l);
    bbe32(out, (uint32_t)sounds->n);
    bbe32(out, (uint32_t)rom);
    bbe32(out, (uint32_t)blk.n);
    bbe32(out, (uint32_t)(rom + blk.n));
    bbe32(out, (uint32_t)tablen);
    bbe32(out, (uint32_t)srom);
    bbe16(out, (uint32_t)key_in(y, "unk18", -32768, 32767));
    bbe16(out, (uint32_t)scl);
    bzeros(out, rom - (out->n - start));
    bput(out, blk.p, blk.n);
    bput(out, tbl.p, tbl.n);
    bzeros(out, tablen - tbl.n);
    bput(out, scripts, scl);
    l = out->n - start;
    bzeros(out, align8(l) - l);
    free(scripts);
    free(blk.p);
    free(tbl.p);
}

static void build_sound(const char *dir, const char *stem, buf *out) {
    char *yname = malloc(strlen(dir) + strlen(stem) + 16);
    sprintf(yname, "%s/%s.snd.yaml", dir, stem);
    cur_file = yname;
    ynode *y = read_yaml(yname);
    const char *kind = str_of(ymap(y, "kind"), "kind");
    if (!strcmp(kind, "S2"))
        pack_s2(dir, y, out);
    else if (!strcmp(kind, "T2"))
        pack_t2(dir, y, out);
    else
        die("%s: kind %s: S2 or T2", yname, kind);
    yaml_free(y);
    free(yname);
}

/* ---- text fonts: NNN.fnt.yaml, NNN.png, NNN.pal.png (bm64font.py's load and pack) */

#define FONT_COLS 16
#define FONT_MAX_GLYPHS 256

static void build_font(const char *dir, const char *stem, buf *out) {
    char *yname = malloc(strlen(dir) + strlen(stem) + 16);
    sprintf(yname, "%s/%s.fnt.yaml", dir, stem);
    cur_file = yname;
    ynode *y = read_yaml(yname);
    long long w = int_of(ymap(y, "w"), "w"), h = int_of(ymap(y, "h"), "h");
    if (w % 2 || w <= 0 || h <= 0 || w > 1024 || h > 1024)
        die("%s: %lldx%lld: glyphs are an even width (two pixels a byte)", yname, w, h);
    long long n = int_of(ymap(y, "glyphs"), "glyphs");
    long long npal = ynull(ymap(y, "palettes")) ? 0 : int_of(ymap(y, "palettes"), "palettes");
    if (n < 0 || npal < 0)
        die("%s: a negative count", yname);
    if (n > FONT_MAX_GLYPHS)
        die("%s: %lld glyphs: a text byte reaches %d", yname, n, FONT_MAX_GLYPHS);
    uint32_t head = ynull(ymap(y, "head")) ? 0 : (uint32_t)int_of(ymap(y, "head"), "head");
    size_t tail_len = 0;
    uint8_t *tail = ynull(ymap(y, "tail")) ? NULL : hex_of(str_of(ymap(y, "tail"), "tail"), &tail_len, "tail");
    /* the palettes: NNN.pal.png's rows, any PNG widened to RGBA8 (pypng's asRGBA8) */
    long long got = 0;
    uint16_t *pals = NULL;
    if (npal) {
        char *pname = malloc(strlen(dir) + strlen(stem) + 16);
        sprintf(pname, "%s/%s.pal.png", dir, stem);
        size_t len;
        uint8_t *d = must_read(pname, &len);
        int pw, ph, c;
        uint8_t *px = stbi_load_from_memory(d, (int)len, &pw, &ph, &c, 4);
        if (!px)
            die("%s: not a PNG stb_image reads", pname);
        if (pw != 16)
            die("%s: %d wide, a palette is 16 colours", pname, pw);
        got = ph;
        if (got != npal)
            die("%s: %lld palettes, the yaml says %lld", pname, got, npal);
        pals = malloc((size_t)ph * 16 * sizeof *pals);
        for (int i = 0; i < ph * 16; i++)
            pals[i] = rgba16(px + 4 * i);
        free(px);
        free(d);
        free(pname);
    }
    /* the sheet: an indexed PNG, 16 glyphs a row, rows upright */
    char *sname = malloc(strlen(dir) + strlen(stem) + 16);
    sprintf(sname, "%s/%s.png", dir, stem);
    size_t slen;
    uint8_t *sd = must_read(sname, &slen);
    ipng p;
    if (!png_indexed(sname, sd, slen, &p))
        die("%s: not an indexed PNG (the glyphs are CI4)", sname);
    free(sd);
    if (p.w != FONT_COLS * w || p.h % h || n > p.h / h * FONT_COLS)
        die("%s: %dx%d, the sheet is %d glyphs of %lldx%lld a row (%lld wide) and holds %lld", sname, p.w,
            p.h, FONT_COLS, w, h, FONT_COLS * w, n);
    for (size_t i = 0; i < (size_t)p.w * (size_t)p.h; i++)
        if (p.idx[i] > 15)
            die("%s: an index past 15 (CI4)", sname);
    /* pack: head, the glyphs' offset, the palettes, the glyphs (rows bottom up), the tail */
    bbe32(out, head);
    bbe32(out, (uint32_t)(8 + 32 * npal));
    for (long long i = 0; i < npal * 16; i++)
        bbe16(out, pals[i]);
    for (long long c = 0; c < n; c++) {
        int x0 = (int)(c % FONT_COLS * w), y0 = (int)(c / FONT_COLS * h);
        for (long long r = h - 1; r >= 0; r--) {
            const uint8_t *row = p.idx + (size_t)(y0 + r) * (size_t)p.w + (size_t)x0;
            for (long long x = 0; x < w; x += 2) {
                uint8_t b = (uint8_t)(row[x] << 4 | row[x + 1]);
                bput(out, &b, 1);
            }
        }
    }
    if (tail_len)
        bput(out, tail, tail_len);
    free(p.idx);
    free(sname);
    free(pals);
    free(tail);
    yaml_free(y);
    free(yname);
}

/* ---- the archive (assets.py's build_bank and pack_bank) -------------------- */

static void lzss(const uint8_t *data, size_t len, buf *out) {
    uint8_t *s = malloc(4 + len * 9 / 8 + 16);
    size_t n = hudson_lzss_encode(data, len, s);
    bput(out, s, n);
    if (n & 1)
        bzeros(out, 1);
    free(s);
}

/* the archive's bytes, slot long; *changed: the entries whose bytes aren't
   the ROM's (by pack.yaml's CRCs, if it has them) */
static void build_bank(const char *dir, uint32_t slot, const ynode *crcs, uint8_t *dst, int *changed) {
    char *aname = join(dir, "archive.yaml");
    cur_file = aname;
    ynode *y = read_yaml(aname);
    const ynode *ents = seq_of(ymap(y, "entries"), "entries");
    int n = ents->n;
    buf blob = {0};
    uint32_t (*tab)[2] = calloc((size_t)n + 1, sizeof *tab);
    int nchanged = 0;
    char list[256] = "";
    for (int i = 0; i < n; i++) {
        const ynode *e = ents->items[i];
        cur_file = aname;
        const char *file = str_of(ymap(e, "file"), "file");
        size_t fl = strlen(file), start = blob.n;
        char *stem = malloc(fl + 1);
        memcpy(stem, file, fl + 1);
        buf raw = {0};
        int z = bool_of(ymap(e, "lzss"));
        if (fl > 9 && !strcmp(file + fl - 9, ".img.yaml")) {
            stem[fl - 9] = 0;
            build_picture(dir, stem, &raw);
            z = 1;
        } else if (fl > 9 && !strcmp(file + fl - 9, ".mdl.yaml")) {
            stem[fl - 9] = 0;
            build_model(dir, stem, &raw);
            z = 1;
        } else if (fl > 9 && !strcmp(file + fl - 9, ".map.yaml")) {
            stem[fl - 9] = 0;
            build_map(dir, stem, &raw);
            z = 1;
        } else if (fl > 9 && !strcmp(file + fl - 9, ".tbl.yaml")) {
            stem[fl - 9] = 0;
            build_table(dir, stem, &raw);
        } else if (fl > 9 && !strcmp(file + fl - 9, ".snd.yaml")) {
            stem[fl - 9] = 0;
            build_sound(dir, stem, &raw);
        } else if (fl > 9 && !strcmp(file + fl - 9, ".fnt.yaml")) {
            stem[fl - 9] = 0;
            build_font(dir, stem, &raw);
        } else if (fl > 5 && !strcmp(file + fl - 5, ".yaml")) {
            die("%s/%s: an archive's index isn't something a pack holds", dir, file);
        } else {
            char *p = join(dir, file);
            size_t len;
            uint8_t *d = must_read(p, &len);
            bput(&raw, d, len);
            free(d);
            free(p);
        }
        if (z)
            lzss(raw.p, raw.n, &blob);
        else
            bput(&blob, raw.p, raw.n);
        free(raw.p);
        tab[i][0] = (uint32_t)start;
        tab[i][1] = (uint32_t)(blob.n - start);
        if (crcs && i < crcs->n &&
            pack_crc32(blob.p + start, blob.n - start) != (uint32_t)int_of(crcs->items[i], "crc32")) {
            if (nchanged < 12) {
                size_t l = strlen(list);
                snprintf(list + l, sizeof list - l, "%s%s", nchanged ? ", " : "", stem);
            }
            nchanged++;
        }
        free(stem);
    }
    if (nchanged > 12) {
        size_t l = strlen(list);
        snprintf(list + l, sizeof list - l, " and %d more", nchanged - 12);
    }
    if (nchanged)
        host_log("pack %s: %s: %d entr%s not the ROM's: %s\n", pack_path, dir, nchanged,
                 nchanged == 1 ? "y" : "ies", list);
    *changed += nchanged;
    /* the table: 0x2008, 0x400, (offset, size) pairs, 0xFFFFFFFF, 0xFF */
    const size_t table = 0x2008;
    if (8 + 8 * (size_t)n + 4 > table)
        die("%s: %d entries, more than the table holds", dir, n);
    size_t len = 0;
    size_t tail_len = 0;
    uint8_t *tail = NULL;
    const ynode *t = ymap(y, "tail");
    if (!ynull(t))
        tail = hex_of(str_of(t, "tail"), &tail_len, "tail");
    len = table + blob.n + tail_len;
    if (len > slot)
        die("%s: 0x%llX bytes, its slot is 0x%X (the edits made it 0x%llX bytes too big)", dir,
            (unsigned long long)len, slot, (unsigned long long)(len - slot));
    memset(dst, 0xFF, table);
    be32(dst, (uint32_t)table);
    be32(dst + 4, 0x400);
    for (int i = 0; i < n; i++) {
        be32(dst + 8 + 8 * i, tab[i][0]);
        be32(dst + 12 + 8 * i, tab[i][1]);
    }
    be32(dst + 8 + 8 * n, 0xFFFFFFFFu);
    memcpy(dst + table, blob.p, blob.n);
    if (tail_len)
        memcpy(dst + table + blob.n, tail, tail_len);
    memset(dst + len, 0, slot - len);
    free(tail);
    free(tab);
    free(blob.p);
    yaml_free(y);
    free(aname);
}

/* ---- SHA-1 (FIPS 180-1), to say whether the image is the ROM --------------- */

static void sha1_raw(const uint8_t *d, size_t n, uint8_t out[20]) {
    uint32_t h[5] = { 0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0 };
    uint64_t bits = (uint64_t)n * 8;
    size_t total = (n + 9 + 63) / 64 * 64;
    for (size_t off = 0; off < total; off += 64) {
        uint8_t blk[64];
        for (int i = 0; i < 64; i++) {
            size_t k = off + (size_t)i;
            blk[i] = k < n ? d[k] : k == n ? 0x80 : 0;
        }
        if (off + 64 == total)
            for (int i = 0; i < 8; i++)
                blk[56 + i] = (uint8_t)(bits >> (56 - 8 * i));
        uint32_t w[80];
        for (int i = 0; i < 16; i++)
            w[i] = rbe32(blk + 4 * i);
        for (int i = 16; i < 80; i++) {
            uint32_t x = w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16];
            w[i] = x << 1 | x >> 31;
        }
        uint32_t a = h[0], b = h[1], c = h[2], dd = h[3], e = h[4];
        for (int i = 0; i < 80; i++) {
            uint32_t f, k;
            if (i < 20) f = (b & c) | (~b & dd), k = 0x5A827999;
            else if (i < 40) f = b ^ c ^ dd, k = 0x6ED9EBA1;
            else if (i < 60) f = (b & c) | (b & dd) | (c & dd), k = 0x8F1BBCDC;
            else f = b ^ c ^ dd, k = 0xCA62C1D6;
            uint32_t t = (a << 5 | a >> 27) + f + e + k + w[i];
            e = dd;
            dd = c;
            c = b << 30 | b >> 2;
            b = a;
            a = t;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += dd; h[4] += e;
    }
    for (int i = 0; i < 5; i++)
        be32(out + 4 * i, h[i]);
}

static void sha1(const uint8_t *d, size_t n, char hex[41]) {
    uint8_t r[20];
    sha1_raw(d, n, r);
    for (int i = 0; i < 20; i++)
        snprintf(hex + 2 * i, 3, "%02x", r[i]);
}

/* ---- the image --------------------------------------------------------------- */

uint8_t *pack_build_rom(const char *path, uint32_t *size_out, int *edited) {
    char err[512];
    pack_path = path;
    files = pack_open(path, err, sizeof err);
    if (!files)
        host_fatal("%s", err);
    cur_file = "pack.yaml";
    ynode *pk = read_yaml("pack.yaml");
    long long format = int_of(ymap(pk, "format"), "format");
    if (format != 1)
        die("format %lld: this build reads format 1 (make the pack again with this version's port/make_pack.py)",
            format);
    const char *ver = str_of(ymap(pk, "version"), "version");
    if (strcmp(ver, PACK_VERSION))
        die("a pack of %s, and this build is %s's", ver, PACK_VERSION);
    long long size = int_of(ymap(pk, "rom_size"), "rom_size");
    if (size < 0x200000 || size > 64 * 1024 * 1024)
        die("rom_size 0x%llX", size);
    uint8_t *rom = calloc((size_t)size, 1);
    const ynode *pieces = seq_of(ymap(pk, "rom"), "rom");
    const ynode *crc = ymap(pk, "crc32");
    int changed = 0;
    for (int i = 0; i < pieces->n; i++) {
        const ynode *p = pieces->items[i];
        cur_file = "pack.yaml";
        long long at = int_of(ymap(p, "at"), "at");
        long long end = i + 1 < pieces->n ? int_of(ymap(pieces->items[i + 1], "at"), "at") : size;
        if (at < 0 || end > size || end < at)
            die("pack.yaml: a piece at 0x%llX", at);
        if (ymap(p, "file")) {
            const char *f = str_of(ymap(p, "file"), "file");
            size_t len;
            uint8_t *d = must_read(f, &len);
            if ((long long)len > end - at)
                die("%s: 0x%llX bytes, its place has 0x%llX", f, (unsigned long long)len, end - at);
            memcpy(rom + at, d, len);
            free(d);
        } else {
            const char *dir = str_of(ymap(p, "bank"), "bank");
            build_bank(dir, (uint32_t)(end - at), crc ? ymap(crc, dir) : NULL, rom + at, &changed);
        }
    }
    char got[41];
    sha1(rom, (size_t)size, got);
    const char *want = ymap(pk, "rom_sha1") ? str_of(ymap(pk, "rom_sha1"), "rom_sha1") : "";
    *edited = strcmp(got, want) != 0;
    if (*edited && !changed)
        host_log("pack %s: the image isn't the ROM the pack was made from (sha1 %s)\n", path, got);
    else if (!*edited && host_verbose)
        host_log("pack %s: the image is the ROM's, byte for byte (sha1 %s)\n", path, got);
    const char *dump = getenv("PORT_PACK_DUMP");
    if (dump) {
        FILE *f = fopen(dump, "wb");
        if (f) {
            fwrite(rom, 1, (size_t)size, f);
            fclose(f);
        }
    }
    yaml_free(pk);
    pack_close(files);
    files = NULL;
    *size_out = (uint32_t)size;
    return rom;
}

int pack_is_pack(const char *path) {
    FILE *f = fopen(path, "rb");
    if (f) {
        uint8_t m[4] = {0};
        size_t n = fread(m, 1, 4, f);
        fclose(f);
        if (n == 4 && m[0] == 'P' && m[1] == 'K' && m[2] == 3 && m[3] == 4)
            return 1;
    }
    char *y = join(path, "pack.yaml");
    f = fopen(y, "rb");
    free(y);
    if (f)
        fclose(f);
    return f != NULL;
}

/* a pack this build reads (romfind.c, before taking it): its pack.yaml's
   format and version, nothing built and nothing fatal */
int pack_is_ours(const char *path) {
    char err[512];
    if (!pack_is_pack(path))
        return 0;
    pack_files *pf = pack_open(path, err, sizeof err);
    if (!pf)
        return 0;
    size_t len = 0;
    uint8_t *text = pack_read(pf, "pack.yaml", &len);
    pack_close(pf);
    if (!text)
        return 0;
    ynode *y = yaml_parse((const char *)text, len, err, sizeof err);
    free(text);
    if (!y)
        return 0;
    long long format = 0;
    const ynode *v = ymap(y, "version");
    int ok = yint(ymap(y, "format"), &format) && format == 1 && v && v->type == Y_SCALAR &&
             !strcmp(v->str, PACK_VERSION);
    yaml_free(y);
    return ok;
}

/* ---- higher-resolution textures (gl-fast) ----------------------------------- */

/* hd_register's: each NAME.hd.png beside a picture's or a texture's PNG,
   found by the texels the renderer decodes for that texture (its RGBA,
   hashed): the game and every other renderer never see it */

int pack_hd_count(void) { return pack_hd_enabled ? nhd : 0; }

static uint64_t rgba_hash(const uint8_t *rgba, int stride, int w, int h) {
    uint64_t x = 0xCBF29CE484222325ull ^ (uint64_t)w << 32 ^ (uint64_t)h;
    for (int y = 0; y < h; y++) {
        const uint8_t *p = rgba + 4 * (size_t)y * (size_t)stride;
        for (int i = 0; i < 4 * w; i++)
            x = (x ^ p[i]) * 0x100000001B3ull;
    }
    return x;
}

const uint8_t *pack_hd_texture(const uint8_t *rgba, int w, int h, int *k, int *id, int *tw, int *th) {
    if (!pack_hd_count())
        return NULL;
    /* the tile's texels are the texture's, or with a clamped tile's one
       more texel each way */
    for (int s = 0; s < nhd_sizes; s++) {
        int sw = hd_sizes[s][0], sh = hd_sizes[s][1];
        if ((w != sw && w != sw + 1) || (h != sh && h != sh + 1))
            continue;
        uint64_t x = rgba_hash(rgba, w, sw, sh);
        for (int i = 0; i < nhd; i++)
            if (hd[i].hash == x && hd[i].w == sw && hd[i].h == sh) {
                *k = hd[i].k;
                *id = i;
                *tw = sw;
                *th = sh;
                return hd[i].rgba;
            }
    }
    return NULL;
}

static void hd_register(const char *png, int fmt, const texels *t) {
    if (!pack_hd_enabled || !t->w || !t->h)
        return;
    size_t n = strlen(png);
    char *name = malloc(n + 4);
    memcpy(name, png, n - 4);
    strcpy(name + n - 4, ".hd.png");
    if (!pack_has(files, name)) {
        free(name);
        return;
    }
    size_t len;
    uint8_t *d = must_read(name, &len);
    int w, h, c;
    uint8_t *img = stbi_load_from_memory(d, (int)len, &w, &h, &c, 4);
    free(d);
    int k = w / t->w;
    if (!img || k < 2 || k > 16 || w != k * t->w || h != k * t->h) {
        host_log("pack %s: %s isn't 2, 3, 4 ... times %dx%d: not used\n", pack_path, name, t->w, t->h);
        stbi_image_free(img);
        free(name);
        return;
    }
    /* the texels as the RDP decodes them (gfx_rdp.c's gfx_texel, a CI
       texture through an RGBA16 palette) */
    size_t np = (size_t)t->w * (size_t)t->h;
    uint8_t *rgba = malloc(np * 4);
    for (size_t i = 0; i < np; i++) {
        uint16_t v;
        if (fmt == F_RGBA32) {
            memcpy(rgba + 4 * i, t->pixels + 4 * i, 4);
            continue;
        }
        if (fmt == F_RGBA16)
            v = (uint16_t)(t->pixels[2 * i] << 8 | t->pixels[2 * i + 1]);
        else {
            int ix = fmt == F_CI8 ? t->pixels[i] : (t->pixels[i / 2] >> (i & 1 ? 0 : 4)) & 15;
            v = ix < t->npal ? t->pal[ix] : 0;
        }
        int r = (v >> 11) & 31, g = (v >> 6) & 31, b = (v >> 1) & 31;
        rgba[4 * i] = (uint8_t)(r << 3 | r >> 2);
        rgba[4 * i + 1] = (uint8_t)(g << 3 | g >> 2);
        rgba[4 * i + 2] = (uint8_t)(b << 3 | b >> 2);
        rgba[4 * i + 3] = v & 1 ? 255 : 0;
    }
    if (nhd == hd_cap) {
        hd_cap = hd_cap ? 2 * hd_cap : 64;
        hd = realloc(hd, (size_t)hd_cap * sizeof *hd);
    }
    hd[nhd++] = (hdtex){ rgba_hash(rgba, t->w, t->w, t->h), t->w, t->h, k, img };
    free(rgba);
    int s;
    for (s = 0; s < nhd_sizes; s++)
        if (hd_sizes[s][0] == t->w && hd_sizes[s][1] == t->h)
            break;
    if (s == nhd_sizes && nhd_sizes < (int)(sizeof hd_sizes / sizeof hd_sizes[0])) {
        hd_sizes[nhd_sizes][0] = t->w;
        hd_sizes[nhd_sizes++][1] = t->h;
    }
    if (host_verbose)
        host_log("pack %s: %s, %d times as large\n", pack_path, name, k);
    free(name);
}
