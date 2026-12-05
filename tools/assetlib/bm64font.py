"""The text fonts of asset bank 0x18 (entries 71 and 72), as PNG sheets.

They are stored entries (not LZSS) that 9A5F0's text drawing reads straight
out of the ROM (src/9A5F0.c, docs/ASSETS.md "The text fonts"):

  0x00  u32  0                    (no code reads it; kept as `head` if not 0)
  0x04  u32  offset of the glyphs (func_80280358 / jp func_802800B4_jp)
  0x08  palettes, 16 RGBA16 colours (32 bytes) each, up to the glyphs:
        func_802807A8 reads number n at 8 + 32 n (its caller's arg5)
  then  the glyphs, (w * h) / 2 bytes each, glyph c at offset + c * that
        (func_80280274): CI4, two pixels to a byte, high nibble first, rows
        from the BOTTOM up (func_80280028 copies source row h - 1 - y to
        the texture's row y)

The glyph size is not in the file: the code sets it with the entry
(func_8028124C(w, h, entry, flags)): entry 71 is 24x24 (the default,
D_802A1A38/D_802A1A3C), entry 72 8x12 (func_80281270's small text).  A
glyph's number is the text's byte (the game's encoding: docs/ASSETS.md,
"Text and fonts"), so there are at most 256.  us and eu draw a few codes
with another glyph (func_80280274): 0x55-0xF4 as 0xF9 in 71, 0x42-0x94 as
0x3B in 72; jp draws every code with its own glyph.  The proportional
mode of us and eu (func_802811F0, func_80280BD0) takes each glyph's left
edge and right extent in pixels from D_802A1630 in src/9A5F0.c: code
data, not this file.

As files:

  NNN.fnt.yaml   {w, h, glyphs (the count), palettes (the count), and
                 `head`/`tail` when not the default}
  NNN.png        the glyphs as one indexed (4-bit) sheet, 16 to a row, glyph
                 c at column c % 16, row c // 16, upright (the file's rows
                 turned back over); its PLTE is palette 0, for viewing only
  NNN.pal.png    the palettes: an RGBA PNG 16 pixels wide, one row a
                 palette (RGBA16 widened as in bm64image.py, and back)

Editing a glyph is editing the sheet's indices; the colours that matter are
NNN.pal.png's (which one a text uses is the drawing call's arg5).  A palette
row more moves the glyphs (the offset is regenerated); a sheet row more adds
glyphs up to 256.
"""
import struct

import png

from .bm64image import rgba16_to_rgba, rgba_to_rgba16

ENTRIES = {71: (24, 24), 72: (8, 12)}   # entry: (w, h), as func_8028124C sets them
COLS = 16
MAX_GLYPHS = 256


def _gsize(w, h):
    return w * h // 2


def parse(data, w, h):
    """The font as {w, h, head, palettes: [[16 RGBA16]], glyphs: [bytes], tail};
    ValueError if it isn't one that packs back to the same bytes."""
    data = bytes(data)
    if len(data) < 8:
        raise ValueError("shorter than the header")
    head, off = struct.unpack_from(">II", data, 0)
    if off < 8 or (off - 8) % 32 or off > len(data):
        raise ValueError(f"glyph offset 0x{off:X}: not 8 + 32 n inside the file")
    pals = [list(struct.unpack_from(">16H", data, 8 + 32 * k)) for k in range((off - 8) // 32)]
    gs = _gsize(w, h)
    n = min((len(data) - off) // gs, MAX_GLYPHS)
    glyphs = [data[off + gs * c:off + gs * (c + 1)] for c in range(n)]
    f = {"w": w, "h": h, "head": head, "palettes": pals, "glyphs": glyphs,
         "tail": data[off + gs * n:]}
    if pack(f) != data:
        raise ValueError("doesn't pack back")
    return f


def pack(f):
    w, h = f["w"], f["h"]
    gs = _gsize(w, h)
    if len(f["glyphs"]) > MAX_GLYPHS:
        raise ValueError(f"{len(f['glyphs'])} glyphs: a text byte reaches {MAX_GLYPHS}")
    out = bytearray(struct.pack(">II", f["head"], 8 + 32 * len(f["palettes"])))
    for p in f["palettes"]:
        if len(p) != 16:
            raise ValueError("a palette is 16 colours")
        out += struct.pack(">16H", *p)
    for c, g in enumerate(f["glyphs"]):
        if len(g) != gs:
            raise ValueError(f"glyph {c}: {len(g)} bytes, {w}x{h} is {gs}")
        out += g
    return bytes(out + f["tail"])


# ---- pixels ----

def glyph_rows(g, w, h):
    """A glyph's bytes -> h rows of w indices, top row first."""
    rows = []
    for r in range(h):
        b = g[r * w // 2:(r + 1) * w // 2]
        rows.append([n for x in b for n in (x >> 4, x & 15)])
    return rows[::-1]


def glyph_bytes(rows):
    out = bytearray()
    for row in rows[::-1]:
        out += bytes(row[i] << 4 | row[i + 1] for i in range(0, len(row), 2))
    return bytes(out)


def write_sheet(path, f):
    w, h, glyphs = f["w"], f["h"], f["glyphs"]
    nrows = (len(glyphs) + COLS - 1) // COLS
    sheet = [[0] * (COLS * w) for _ in range(nrows * h)]
    for c, g in enumerate(glyphs):
        for y, row in enumerate(glyph_rows(g, w, h)):
            sheet[(c // COLS) * h + y][(c % COLS) * w:(c % COLS + 1) * w] = row
    pal = [rgba16_to_rgba(v) for v in (f["palettes"][0] if f["palettes"] else [0] * 16)]
    with open(path, "wb") as fh:
        png.Writer(COLS * w, nrows * h, palette=pal, bitdepth=4).write(fh, sheet)


def read_sheet(path, w, h, n):
    pw, ph, rows, info = png.Reader(filename=str(path)).read()
    if "palette" not in info:
        raise ValueError(f"{path}: not an indexed PNG (the glyphs are CI4)")
    rows = [list(r) for r in rows]
    if pw != COLS * w or ph % h or n > ph // h * COLS:
        raise ValueError(f"{path}: {pw}x{ph}, the sheet is {COLS} glyphs of {w}x{h} "
                         f"a row ({COLS * w} wide) and holds {n}")
    if any(v > 15 for r in rows for v in r):
        raise ValueError(f"{path}: an index past 15 (CI4)")
    return [glyph_bytes([r[(c % COLS) * w:(c % COLS + 1) * w]
                         for r in rows[(c // COLS) * h:(c // COLS + 1) * h]]) for c in range(n)]


def write_palettes(path, pals):
    with open(path, "wb") as fh:
        png.Writer(16, len(pals), greyscale=False, alpha=True, bitdepth=8).write(
            fh, [[x for v in p for x in rgba16_to_rgba(v)] for p in pals])


def read_palettes(path):
    pw, ph, rows, _ = png.Reader(filename=str(path)).asRGBA8()
    if pw != 16:
        raise ValueError(f"{path}: {pw} wide, a palette is 16 colours")
    return [[rgba_to_rgba16(*r[i:i + 4]) for i in range(0, 64, 4)] for r in (list(x) for x in rows)]


# ---- files ----

def dump(f, name, out_dir):
    """Write the sheet and the palettes; returns the yaml-able dict."""
    write_sheet(out_dir / f"{name}.png", f)
    y = {"w": f["w"], "h": f["h"], "glyphs": len(f["glyphs"])}
    if f["palettes"]:
        write_palettes(out_dir / f"{name}.pal.png", f["palettes"])
    y["palettes"] = len(f["palettes"])
    if f["head"]:
        y["head"] = f"0x{f['head']:08X}"
    if f["tail"]:
        y["tail"] = f["tail"].hex()
    return y


def load(y, name, src_dir):
    w, h = y["w"], y["h"]
    if w % 2 or w <= 0 or h <= 0:
        raise ValueError(f"{w}x{h}: glyphs are an even width (two pixels a byte)")
    pals = read_palettes(src_dir / f"{name}.pal.png") if y.get("palettes") else []
    if y.get("palettes", 0) != len(pals):
        raise ValueError(f"{name}.pal.png: {len(pals)} palettes, the yaml says {y['palettes']}")
    return {"w": w, "h": h, "head": int(str(y.get("head", 0)), 0), "palettes": pals,
            "glyphs": read_sheet(src_dir / f"{name}.png", w, h, y["glyphs"]),
            "tail": bytes.fromhex(y.get("tail", ""))}


def to_yaml(y, comment=""):
    out = [comment] if comment else []
    out.append(f"w: {y['w']}  # glyph size, as the code sets it (func_8028124C)\n")
    out.append(f"h: {y['h']}\n")
    out.append(f"glyphs: {y['glyphs']}  # in the sheet, 16 a row; glyph c is the text byte c\n")
    out.append(f"palettes: {y['palettes']}  # rows of the .pal.png; the sheet's PLTE is only for viewing\n")
    for k in ("head", "tail"):
        if k in y:
            out.append(f"{k}: '{y[k]}'\n" if k == "tail" else f"{k}: {y[k]}\n")
    return "".join(out)


# What each glyph shows, as text (" " for an empty glyph), for the yaml's
# comments only: the build reads the sheet, not these.
_KATA = ("アイウエオカキクケコサシスセソタ" "チツテトナニヌネノハヒフヘホマミ"
         "ムメモヤユヨラリルレロワガギグゲ" "ゴザジズゼゾダヂヅデドバビブベボ" "パピプペポ")
_HIRA = ("あいうえおかきくけこさしすせそた" "ちつてとなにぬねのはひふへほまみ"
         "むめもやゆよらりるれろわがぎぐげ" "ござじずぜぞだぢづでどばびぶべぼ" "ぱぴぷぺぽ")
_DIGITS_AZ = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ"
CHARS = {
    71: (" " * 16 + _DIGITS_AZ + " " * 6 + "abcdefghijklmnopqrstuvwxyz" + " "
         + "ァィゥェォッャュョヲン" + _KATA + "ぁぃぅぇぉっゃゅょをん" + _HIRA
         + " !?.ー♥/'" + " " * 3),
    72: (" " * 16 + _DIGITS_AZ + "!\"#'*+,-./:=?@" + "。゛゜" + "ァィゥェォッャュョヲン"
         + _KATA + " " * 11 + "abcdefghijklmnopqrstuvwxyz" + " " * 70),
}


def chart(entry, n):
    """Comment lines for the yaml: each sheet row's glyphs as text."""
    s = CHARS.get(entry)
    if s is None or len(s) != MAX_GLYPHS:
        return ""
    out = ["# the sheet's rows, glyph = text byte (us and eu draw every kana as\n"
           "# 71's 0xF9 or 72's 0x3B):\n"]
    for r in range(0, min(n, MAX_GLYPHS), COLS):
        out.append(f"#   0x{r:02X}: |{s[r:r + COLS]}|\n")
    return "".join(out)
