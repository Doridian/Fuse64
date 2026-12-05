/*
 * Resource packs (docs/PORT.md, "Resource packs"; the format in
 * docs/ASSETS.md, "The pack"): the port takes a zip of the ROM's assets as
 * editable files (port/make_pack.py makes one from a ROM) and builds the
 * ROM's image from it at startup, as tools/rom.py and tools/assets.py build
 * do, so the rest of the port reads the image as it reads a ROM.  A pack
 * from an unmodified ROM gives back the ROM byte for byte: the asset
 * archive's pictures and models packed from their yaml and PNGs as
 * tools/assetlib/bm64image.py and bm64model.py pack them, every entry
 * compressed again by Hudson's own LZSS encoder (pack_lzss.c, which is
 * tools/src/hudson_lzss.c), the archive laid out as assets.py's pack_bank
 * does.  Hudson's compression is lossless and the encoder exact, so an
 * edited entry is simply packed and compressed like the others: the game
 * inflates the edited bytes (only the archive's table of offsets moves
 * with a size that changed).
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
                    const ynode *wd = seq_of(ymap(pt, "words"), "words");
                    bbe32(&b->bytes, (uint32_t)wd->n);
                    for (int m = 0; m < wd->n; m++)
                        bbe32(&b->bytes, (uint32_t)int_of(wd->items[m], "words"));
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
                        bbe32(&b->bytes, (uint32_t)int_of(ymap(t, "x"), "x"));
                    } else {
                        bbe32(&b->bytes, 0x30);
                        bbe32(&b->bytes, (uint32_t)int_of(ymap(t, "x"), "x"));
                        bbe32(&b->bytes, (uint32_t)int_of(ymap(t, "y"), "y"));
                        bbe32(&b->bytes, (uint32_t)keys->n);
                        bbe32(&b->bytes, (uint32_t)int_of(ymap(t, "z"), "z"));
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

static void sha1(const uint8_t *d, size_t n, char hex[41]) {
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
        snprintf(hex + 8 * i, 9, "%08x", h[i]);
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
