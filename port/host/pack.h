/*
 * Resource packs (docs/PORT.md, "Resource packs"; the format in
 * docs/ASSETS.md, "The pack"): a zip of the ROM's assets as editable files,
 * which the port rebuilds the ROM's image from at startup (pack.c), with
 * the zip reader (pack_zip.c), the YAML it reads (pack_yaml.c) and the
 * Hudson LZSS encoder (pack_lzss.c: tools/src/hudson_lzss.c).
 *
 * From DozerEncore's port/host/pack.h (the same author's, AGPL-3.0).
 */
#ifndef PORT_PACK_H
#define PORT_PACK_H

#include <stddef.h>
#include <stdint.h>

/* ---- pack.c ---------------------------------------------------------------- */

int pack_is_pack(const char *path);         /* a zip, or a directory with pack.yaml */
int pack_is_ours(const char *path);         /* and this build's version's (format 1) */
/* the ROM image the pack makes (malloc'd); *edited: 1 if it isn't the ROM
   the pack was made from */
uint8_t *pack_build_rom(const char *path, uint32_t *size, int *edited);
/* (gl-fast scaled) a pack's higher-resolution picture (NAME.hd.png) of the
   texture a tile of w x h shows, whose texels the renderer decoded to rgba
   (w x h x 4, as gfx_texel gives them), or NULL: it is (*tw * *k) x (*th *
   *k), RGBA8, for the tile's first *tw x *th texels; *id: its number */
const uint8_t *pack_hd_texture(const uint8_t *rgba, int w, int h, int *k, int *id, int *tw, int *th);
int pack_hd_count(void);                    /* how many the pack has (0: none, or --no-hd-textures) */
extern int pack_hd_enabled;                 /* --hd-textures 1, --no-hd-textures 0 */

/* ---- pack_lzss.c ----------------------------------------------------------- */

/* Hudson's LZSS stream of in[0..len) (its size word first) into out, which
   holds 4 + len * 9 / 8 + 16 bytes; the stream's length */
size_t hudson_lzss_encode(const uint8_t *in, size_t len, uint8_t *out);

/* ---- pack_zip.c ------------------------------------------------------------ */

typedef struct pack_files pack_files;
pack_files *pack_open(const char *path, char *err, size_t errlen);   /* zip or directory */
/* a file's contents (malloc'd, NUL-terminated past *len), or NULL if absent */
uint8_t *pack_read(pack_files *f, const char *name, size_t *len);
int pack_has(pack_files *f, const char *name);
void pack_close(pack_files *f);
uint32_t pack_crc32(const uint8_t *p, size_t n);

/* ---- pack_yaml.c ----------------------------------------------------------- */

enum { Y_NULL, Y_SCALAR, Y_SEQ, Y_MAP };
typedef struct ynode ynode;
struct ynode {
    int type;
    int line;
    int quoted;         /* a scalar written in quotes (never a number or null) */
    char *str;          /* Y_SCALAR */
    int n;              /* Y_SEQ, Y_MAP: items */
    ynode **items;
    char **keys;        /* Y_MAP */
    void *arena;        /* the root's: everything the document allocated */
};
/* the document in text[0..len); NULL with a message in err */
ynode *yaml_parse(const char *text, size_t len, char *err, size_t errlen);
void yaml_free(ynode *n);
ynode *ymap(const ynode *m, const char *key);   /* NULL if m isn't a map or lacks it */
int yint(const ynode *n, long long *out);       /* YAML 1.1's integers; 0 if it isn't one */
int ynull(const ynode *n);                      /* absent, or ~/null/empty */

#endif
