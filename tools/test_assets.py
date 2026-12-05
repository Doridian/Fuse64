#!/usr/bin/env python3
"""Self-test for the picture, model, stage map, table, sound and font
converters (tools/assetlib/bm64image.py, bm64model.py, bm64stage.py,
bm64table.py, bm64sound.py, bm64font.py).

Without a ROM (CI runs this): synthetic CI4, CI8 and RGBA32 files go to PNGs
and back byte for byte, and editing a pixel of a PNG changes the built
entry, through the same path `make` uses (assets.build_bank on a directory),
LZSS included.  Adding a colour or resizing moves what follows.  A synthetic
model (texture, palette, vertices, display list, nodes, pose, animation)
goes to its yaml and PNG and back; a vertex and a texel edit change only
those bytes, and a vertex more moves the rest and the references to it.

With baserom.<v>.z64 present (or --rom): every picture entry of bank 0x18
(129 in us and eu, 126 in jp) is converted to PNGs and rebuilt to the ROM's own bytes,
and one pixel of a real entry is edited; the same for the 652 models (641, and
the 11 pictures with a model behind them), with
a vertex and a texel edited; and the same for the 96 stage maps, with a
cell of a grid edited.  A synthetic map goes to its yaml and back, a cell
and a legend edit change only that cell, and a wider layer grows the file.
The three stored tables (220, 221, 267) rebuild to the ROM's bytes and a
field edit changes only that field; synthetic tables of each kind go to
yaml and back, and an item or record more moves what follows.
The two sound entries (32 "S2", 33 "T2") rebuild to the ROM's bytes
through their yaml, WAVs and sequences, and a WAV given another wave's
samples is encoded again with its book; a synthetic S2 and T2 go to files
and back, an envelope edit changes those bytes, an edited WAV is encoded
again (its loop state following), and a longer sequence moves the next.
A sequence's MIDI file packs back through its chunk, and without it its
events give the sequence's (every ROM sequence's, but for what a MIDI
file can't say); a transposed MIDI moves the keys; the voice scripts'
text packs back, and an instruction more moves the scripts after it;
bad MIDI files and scripts are refused.
The two text fonts (71, 72) rebuild to the ROM's bytes through their PNG
sheets, and a pixel of a glyph changes that nibble; a synthetic font goes
to files and back, and a palette more moves the glyphs.

  test_assets.py [--rom us|eu|jp ...]
"""
import argparse
import random
import struct
import sys
import tempfile
from pathlib import Path

import png
import yaml

sys.path.insert(0, str(Path(__file__).resolve().parent))
import assets  # noqa: E402
import hudson_lzss  # noqa: E402
from assetlib import bm64font as F  # noqa: E402
from assetlib import bm64image as B  # noqa: E402
from assetlib import bm64sound as S  # noqa: E402
from assetlib import bm64model as M  # noqa: E402
from assetlib import bm64stage as G  # noqa: E402
from assetlib import bm64table as T  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
VERSIONS = ("us", "eu", "jp")
# picture entries per version (jp's archive lacks us's last three, all pictures)
PICTURES = {"us": 129, "eu": 129, "jp": 126}
MODELS = 652
STAGES = 96


def synthetic(rng):
    """A CI4 (odd size, with a pad nibble and a pad), a CI8 and an RGBA32
    frame, in a file with the 02 02 02 02 header."""
    ci4 = {"fmt": "ci4", "w": 5, "h": 3, "pad": None, "palpad": None,
           "palette": [rng.randrange(65536) for _ in range(7)], "palextra": b""}
    ci4["pixels"] = B.ci_pack("ci4", [rng.randrange(7) for _ in range(15)])[:-1] + b"\x07"
    ci4["pad"] = b"junk!"
    ci8 = {"fmt": "ci8", "w": 4, "h": 4, "pad": None, "palpad": None,
           "palette": [rng.randrange(65536) for _ in range(40)], "palextra": b""}
    ci8["pixels"] = bytes(rng.randrange(40) for _ in range(16))
    rgba = {"fmt": "rgba32", "w": 2, "h": 2, "pad": None, "palpad": None,
            "pixels": bytes(rng.randrange(256) for _ in range(16))}
    return {"hdr": None, "hpad": None, "frames": [ci4, ci8, rgba], "model": None}


def to_dir(data, name, d):
    """parse + dump `data` into directory d the way assets.py does."""
    m = B.parse(data)
    y = B.dump(m, name, d)
    (d / f"{name}.img.yaml").write_text(yaml.safe_dump(y, sort_keys=False, default_flow_style=None))


def build_entry(d, name, kind="img"):
    """The entry's bytes as `make` builds them: build_bank, then the entry
    back out of the archive and inflated."""
    (d / "archive.yaml").write_text(yaml.safe_dump({
        "bank": "0x18", "rom": "0x0", "slot": "0x100000", "tail": "",
        "entries": [{"file": f"{name}.{kind}.yaml", "lzss": True}]}))
    bank = assets.build_bank(d)
    off, size = struct.unpack_from(">II", bank, 8)
    data, used = hudson_lzss.decode(bank[assets.TABLE_SIZE + off:assets.TABLE_SIZE + off + size])
    return data


def edit_pixel(path, x, y, value):
    """Set pixel (x, y) of an indexed PNG (or one RGBA texel) to value."""
    w, h, rows, info = png.Reader(filename=str(path)).read()
    rows = [list(r) for r in rows]
    rows[y][x if "palette" in info else 4 * x] = value
    with open(path, "wb") as f:
        kw = {"palette": info["palette"]} if "palette" in info else {"greyscale": False, "alpha": True}
        png.Writer(w, h, bitdepth=info["bitdepth"], **kw).write(f, rows)


def test_synthetic():
    rng = random.Random(64)
    data = B.pack(synthetic(rng))
    assert B.parse(data) is not None, "synthetic file doesn't parse back"
    with tempfile.TemporaryDirectory() as t:
        d = Path(t)
        to_dir(data, "000", d)
        assert build_entry(d, "000") == data, "round trip"

        # a changed pixel changes the entry, and only that pixel
        edit_pixel(d / "000.0.png", 1, 1, 3)
        edit_pixel(d / "000.1.png", 2, 3, 39)
        edit_pixel(d / "000.2.png", 1, 0, 0x5A)
        new = build_entry(d, "000")
        assert len(new) == len(data) and new != data
        a, b = B.parse(data)["frames"], B.parse(new)["frames"]
        assert a[0]["pad"] == b[0]["pad"] and a[0]["pixels"][-1] == b[0]["pixels"][-1]
        assert B.ci_indices("ci4", b[0]["pixels"], 5, 3)[6] == 3
        assert B.ci_indices("ci8", b[1]["pixels"], 4, 4)[14] == 39
        assert b[2]["pixels"][4] == 0x5A
        diff = [i for i in range(len(data)) if data[i] != new[i]]
        assert len(diff) == 3, diff

        # a new colour (a longer palette) grows the entry, the rest follows
        w, h, rows, info = png.Reader(filename=str(d / "000.1.png")).read()
        pal = list(info["palette"]) + [(255, 0, 255, 255)]
        with open(d / "000.1.png", "wb") as f:
            png.Writer(w, h, palette=pal, bitdepth=8).write(f, [list(r) for r in rows])
        bigger = build_entry(d, "000")
        bf = B.parse(bigger)["frames"]
        assert len(bf[1]["palette"]) == 41 and bf[2]["pixels"] == b[2]["pixels"]
        assert bf[1]["palette"][:40] == b[1]["palette"]
    print("synthetic: round trip, pixel edit, palette growth")


def test_rom(version):
    rom = (ROOT / f"baserom.{version}.z64").read_bytes()
    entries, _ = assets.layout.archive_entries(rom, assets.layout.ASSET_BANK)
    n = 0
    first = None
    with tempfile.TemporaryDirectory() as t:
        d = Path(t)
        for i, (at, size) in enumerate(entries):
            data = assets.try_lzss(rom[at:at + size])
            if data is None or not B.is_image(data):
                continue
            name = f"{i:03d}"
            to_dir(data, name, d)
            assert build_entry(d, name) == data, f"entry {i}: round trip"
            assert assets.compress(data) == rom[at:at + size]
            first = first or (i, name, data)
            n += 1
        assert n == PICTURES[version], f"{n} pictures"
        i, name, data = first
        edit_pixel(d / f"{name}.png" if (d / f"{name}.png").exists() else d / f"{name}.0.png", 0, 0, 1)
        new = build_entry(d, name)
        assert new != data and len(new) == len(data)
    print(f"{version}: {n} pictures rebuild byte for byte; an edit of entry {i} changes the entry")


# ---- models (tools/assetlib/bm64model.py) ----

def synthetic_model(rng):
    """A model with a 16x16 CI4 texture, its palette, four vertices, a
    display list that draws them, a node table, a pose, an animation and
    the type 7 words, as bytes (pack() of a hand-made model)."""
    tile = "cmt=0 maskt=4 shiftt=0 cms=0 masks=4 shifts=0"
    dl = ["settimg fmt=rgba siz=16b width=1 addr=pal_0", "tilesync",
          "settile fmt=rgba siz=4b line=0 tmem=0x100 tile=7 pal=0 " + tile, "loadsync",
          "loadtlut tile=7 colours=16", "pipesync",
          "settimg fmt=ci siz=16b width=1 addr=tex_0",
          "settile fmt=ci siz=16b line=0 tmem=0x0 tile=7 pal=0 " + tile, "loadsync",
          "loadblock uls=0 ult=0 tile=7 lrs=63 dxt=2048", "pipesync",
          "settile fmt=ci siz=4b line=1 tmem=0x0 tile=0 pal=0 " + tile,
          "settilesize uls=0 ult=0 tile=0 lrs=60 lrt=60",
          "vtx v0=0 n=4 addr=vtx_0", "tri2 a=0 b=1 c=2 d=2 e=3 f=0", "enddl"]
    vtx = [[x, y, 0, 0, 32 * x, 32 * y, 255, 255, 255, 255] for x, y in ((0, 0), (16, 0), (16, 16), (0, 16))]
    node = {"draw": 0, "pos": [0.0, 1.5, 0.0], "rot": [0.0, 90.0, 0.0], "scale": [1.0, 1.0, 1.0],
            "next": 0, "child": 0}
    m = {"hdr": M.DEFAULT_HDR, "last": 0,
         "recs": [[0, 0x3F800000, "dl_0"], [1, 0, "nodes_0"], [4, 0, 0], [2, 1, "poses_0"],
                  [3, 1, "anims_0"], [7, 4, "words_0"]],
         "blocks": [
             {"label": "tex_0", "kind": "tex", "align": 8, "bytes": bytes(rng.randrange(256) for _ in range(128))},
             {"label": "pal_0", "kind": "pal", "align": 8, "colours": [rng.randrange(65536) for _ in range(13)]},
             {"label": "vtx_0", "kind": "vtx", "align": 8, "vtx": vtx},
             {"label": "dl_0", "kind": "dl", "align": 8, "cmds": dl},
             {"label": "nodes_0", "kind": "nodes", "align": 8, "nodes": [node]},
             {"label": "poses_0", "kind": "poses", "align": 8, "poses": [
                 {"id": 0, "parts": [{"path": [0], "pos": [0.0] * 3, "rot": [0.0, -60.0, 0.0],
                                      "scale": [1.0] * 3}]}]},
             {"label": "anims_0", "kind": "anims", "align": 8, "anims": [
                 {"id": 0, "length": 60, "tracks": [
                     {"tag": 0x30, "start": 0, "length": 60, "pose": 0, "keys": [[0, 0.0], [60, 6.0]]},
                     {"tag": 0x2F, "start": 0, "keys": [[0, 30], [0, 0]]}]}]},
             {"label": "words_0", "kind": "words", "align": 8, "words": [0x11, 0x13, 0x15, 0x35, 0x33, 0x34]}]}
    return M.pack(m)


def model_dir(data, name, d):
    """parse + dump `data` into directory d the way assets.py does."""
    y = M.dump(M.parse(data), name, d)
    (d / f"{name}.mdl.yaml").write_text(M.to_yaml(y))


def model_yaml(d, name):
    return M.from_yaml((d / f"{name}.mdl.yaml").read_text())


def first_vtx(y):
    return next(e for e in y["blocks"] if "vtx" in e)


def test_model_synthetic():
    rng = random.Random(64)
    data = synthetic_model(rng)
    m = M.parse(data)
    kinds = [b["kind"] for b in m["blocks"]]
    assert kinds == ["tex", "pal", "vtx", "dl", "nodes", "poses", "anims", "words"], kinds
    # the yaml's older names (a pose's `words`, a track's `x`, `y`, `z`) still read
    old = {"start": "x", "length": "y", "pose": "z", "path": "words"}
    for b in m["blocks"]:
        for g in b.get("poses", []):
            g["parts"] = [{old.get(k, k): v for k, v in p.items()} for p in g["parts"]]
        for a in b.get("anims", []):
            a["tracks"] = [{old.get(k, k): v for k, v in t.items()} for t in a["tracks"]]
    assert M.pack(m) == data, "the older key names"
    m = M.parse(data)
    with tempfile.TemporaryDirectory() as t:
        d = Path(t)
        model_dir(data, "000", d)
        assert build_entry(d, "000", "mdl") == data, "model round trip"

        # a vertex coordinate and a texel change the entry, and only them
        y = model_yaml(d, "000")
        first_vtx(y)["vtx"][1][0] = 17
        (d / "000.mdl.yaml").write_text(M.to_yaml(y))
        tex = next(e["label"] for e in y["blocks"] if "fmt" in e)
        edit_pixel(d / M.tex_png("000", tex), 3, 0, 9)
        new = build_entry(d, "000", "mdl")
        assert len(new) == len(data)
        diff = [i for i in range(len(data)) if data[i] != new[i]]
        assert len(diff) == 2, diff
        nm = M.parse(new)
        assert nm["blocks"][2]["vtx"][1][0] == 17
        assert nm["blocks"][0]["bytes"][1] & 15 == 9

        # one more vertex moves what follows, and the references with it
        first_vtx(y)["vtx"].append([8, 8, 8, 0, 0, 0, 255, 255, 255, 255])
        (d / "000.mdl.yaml").write_text(M.to_yaml(y))
        grown = build_entry(d, "000", "mdl")
        assert len(grown) == len(data) + 16
        gm = M.parse(grown)
        # the display list loads four, so a fresh parse sees the fifth as raw
        assert [b["kind"] for b in gm["blocks"]] == kinds[:3] + ["raw"] + kinds[3:]
        assert gm["blocks"][3]["bytes"] == struct.pack(">hhhHhhBBBB", 8, 8, 8, 0, 0, 0, 255, 255, 255, 255)
        assert struct.unpack_from(">I", grown, 0x14)[0] == struct.unpack_from(">I", data, 0x14)[0] + 16
        assert gm["blocks"][4]["cmds"] == nm["blocks"][3]["cmds"]
        assert gm["blocks"][6]["poses"] == m["blocks"][5]["poses"]
    print("synthetic model: round trip, vertex and texel edit, a table that grows")


def test_model_rom(version):
    rom = (ROOT / f"baserom.{version}.z64").read_bytes()
    entries, _ = assets.layout.archive_entries(rom, assets.layout.ASSET_BANK)
    n = 0
    sample = None
    with tempfile.TemporaryDirectory() as t:
        d = Path(t)
        for i, (at, size) in enumerate(entries):
            data = assets.try_lzss(rom[at:at + size])
            if data is None or not M.is_model(data):
                continue
            name = f"{i:03d}"
            model_dir(data, name, d)
            assert build_entry(d, name, "mdl") == data, f"entry {i}: model round trip"
            y = model_yaml(d, name)
            if sample is None and any("fmt" in e for e in y["blocks"]) and any("vtx" in e for e in y["blocks"]):
                sample = (i, name, data)
            n += 1
        assert n == MODELS, f"{n} models"
        i, name, data = sample
        y = model_yaml(d, name)
        first_vtx(y)["vtx"][0][1] += 1
        (d / f"{name}.mdl.yaml").write_text(M.to_yaml(y))
        tex = next(e["label"] for e in y["blocks"] if "fmt" in e)
        edit_pixel(d / M.tex_png(name, tex), 0, 0, 1)
        new = build_entry(d, name, "mdl")
        assert new != data and len(new) == len(data)
    print(f"{version}: {n} models rebuild byte for byte; a vertex and a texel edit of entry {i} change it")


# ---- stage maps (tools/assetlib/bm64stage.py) ----

def synthetic_stage(rng):
    """Two layers: 2 x 1 blocks from (0, 0), and 1 x 1 from (1, 0)."""
    vals = [0x0010, 0x0011, 0x001F, 0x2010, 0x8019, 0x1410]
    def block(bx, bz):
        return {"at": [bx, bz], "cells": [rng.choice(vals) for _ in range(64)]}
    return G.pack({"origin": [0, 0, 0], "depth": 0x8A, "layers": [
        {"w": 2, "h": 1, "unit": 2, "blocks": [block(0, 0), block(1, 0)]},
        {"w": 1, "h": 1, "unit": 255, "blocks": [block(1, 0)]}]})


def stage_dir(data, name, d):
    """parse + to_yaml `data` into directory d the way assets.py does."""
    (d / f"{name}.map.yaml").write_text(G.to_yaml(G.parse(data)))


def edit_cell(d, name, layer, x, z, ch, legend=None):
    """Set cell (x, z) of a layer's grid to character ch (and add a legend
    line `'ch': value` first if given)."""
    path = d / f"{name}.map.yaml"
    lines = path.read_text().splitlines(keepends=True)
    if legend is not None:
        at = lines.index("legend:  # character: cell value\n") + 1
        lines.insert(at, f"  '{ch}': 0x{legend:04X}\n")
    grids = [i for i, ln in enumerate(lines) if ln.strip().startswith("grid:")]
    row = grids[layer] + 1 + z
    lead = len(lines[row]) - len(lines[row].lstrip())
    lines[row] = lines[row][:lead + x] + ch + lines[row][lead + x + 1:]
    path.write_text("".join(lines))


def cell_offset(m, layer, x, z):
    """The byte offset of a cell in the packed map (row-order blocks)."""
    p = 5
    for n, l in enumerate(m["layers"]):
        p += 3
        if n == layer:
            i = (z // 8) * l["w"] + x // 8
            return p + 130 * i + 2 + 2 * ((z % 8) * 8 + x % 8)
        p += 130 * len(l["blocks"])


def test_stage_synthetic():
    rng = random.Random(64)
    data = synthetic_stage(rng)
    m = G.parse(data)
    with tempfile.TemporaryDirectory() as t:
        d = Path(t)
        stage_dir(data, "000", d)
        assert "at: [1, 0]" in (d / "000.map.yaml").read_text()
        assert build_entry(d, "000", "map") == data, "stage round trip"

        # a cell set to another value, and one to a new legend entry
        edit_cell(d, "000", 0, 9, 3, "#")
        edit_cell(d, "000", 1, 7, 7, "Z", 0x0123)
        new = build_entry(d, "000", "map")
        assert len(new) == len(data)
        diff = [i for i in range(len(data)) if data[i] != new[i]]
        a, b = cell_offset(m, 0, 9, 3), cell_offset(m, 1, 7, 7)
        assert set(diff) <= {a, a + 1, b, b + 1} and new[b:b + 2] == b"\x01\x23", diff
        assert new[a:a + 2] == b"\x00\x1f"

        # a layer 8 cells wider is a block more; the next layer follows
        y = yaml.safe_load((d / "000.map.yaml").read_text())
        rows = y["layers"][0]["grid"].splitlines()
        y["layers"][0]["grid"] = "".join(r + "-" * 8 + "\n" for r in rows)
        (d / "000.map.yaml").write_text(yaml.safe_dump(y))
        grown = G.parse(build_entry(d, "000", "map"))
        assert grown["layers"][0]["w"] == 3 and grown["layers"][0]["blocks"][2]["at"] == [2, 0]
        assert grown["layers"][0]["blocks"][2]["cells"] == [0x0011] * 64
        assert grown["layers"][1] == G.parse(new)["layers"][1]
    print("synthetic stage map: round trip, cell and legend edit, a wider layer")


def test_stage_rom(version):
    rom = (ROOT / f"baserom.{version}.z64").read_bytes()
    entries, _ = assets.layout.archive_entries(rom, assets.layout.ASSET_BANK)
    n = 0
    sample = None
    with tempfile.TemporaryDirectory() as t:
        d = Path(t)
        for i, (at, size) in enumerate(entries):
            data = assets.try_lzss(rom[at:at + size])
            if data is None or M.is_model(data) or B.is_image(data) or not G.is_stage(data):
                continue
            name = f"{i:03d}"
            stage_dir(data, name, d)
            assert build_entry(d, name, "map") == data, f"entry {i}: stage round trip"
            assert assets.compress(data) == rom[at:at + size]
            sample = sample or (i, name, data)
            n += 1
        assert n == STAGES, f"{n} stage maps"
        i, name, data = sample
        m = G.parse(data)
        old = m["layers"][0]["blocks"][0]["cells"][0]
        ch = next(c for c, v in yaml.safe_load((d / f"{name}.map.yaml").read_text())["legend"].items()
                  if v != old)
        edit_cell(d, name, 0, 0, 0, ch)
        new = build_entry(d, name, "map")
        off = cell_offset(m, 0, 0, 0)
        diff = [k for k in range(len(data)) if data[k] != new[k]]
        assert len(new) == len(data) and diff and set(diff) <= {off, off + 1}, diff
    print(f"{version}: {n} stage maps rebuild byte for byte; a cell edit of entry {i} changes that cell")


# ---- stored tables (tools/assetlib/bm64table.py) ----

def build_stored(d, name, text):
    """The stored entry's bytes as `make` builds them from `text`."""
    (d / f"{name}.tbl.yaml").write_text(text)
    (d / "archive.yaml").write_text(yaml.safe_dump({
        "bank": "0x18", "rom": "0x0", "slot": "0x100000", "tail": "",
        "entries": [{"file": f"{name}.tbl.yaml", "lzss": False}]}))
    bank = assets.build_bank(d)
    off, size = struct.unpack_from(">II", bank, 8)
    return bank[assets.TABLE_SIZE + off:assets.TABLE_SIZE + off + size]


def byte_diff(a, b):
    return [i for i in range(min(len(a), len(b))) if a[i] != b[i]]


def must_fail(t, what):
    try:
        T.pack(t)
    except ValueError:
        return
    raise AssertionError(f"packed {what}")


def test_table_synthetic():
    t220 = {"reader": "func_8027A640", "tail": None, "records": [
        {"key": [1, 3, 2], "mode0": [[9, 2, 5, 1]], "mode1": [],
         "rows": [{"row": 0, "mode1": [10, 20, 30], "mode0": [40, 50, 60]}]},
        {"key": [10, 1, 1], "mode0": [], "rows": []}]}
    t221 = {"reader": "func_80285A8C", "tail": None, "records": [
        {k: (0x12345678 if k == "unk24" else -5 if k == "unk2C" else n)
         for n, (k, _) in enumerate(T.REC221)} for _ in range(3)]}
    t267 = {"reader": "func_802883B0", "tail": None, "records": [
        {"unk0": 3, "unk1": 114, "pos": [-9, 55, 90], "unk2": 160},
        {"unk0": 8, "unk1": 45, "pos": [-16, 33, 74], "unk2": 120}]}
    with tempfile.TemporaryDirectory() as t:
        d = Path(t)
        for tab in (t220, t221, t267):
            data = T.pack(tab)
            assert len(data) % 2 == 0
            assert T.parse(data, tab["reader"]) == tab, tab["reader"]
            assert build_stored(d, "000", T.to_yaml(tab)) == data, tab["reader"]

        # 220: the directory; a row value; an item more moves record 1's data
        data = T.pack(t220)
        # record 0: 4 + F8 + 88 + 7 + F0 = 14 bytes; record 1: 88 F0
        assert data[:15] == bytes([1, 3, 2, 0, 0, 0, 14, 10, 1, 1, 0, 14, 0, 2, 0x80]), data[:15].hex()
        y = T.to_yaml(t220).replace("mode0: [40, 50, 60]", "mode0: [40, 51, 60]")
        new = build_stored(d, "000", y)
        assert byte_diff(data, new) == [15 + 6 + 5] and len(new) == len(data)
        y = T.to_yaml(t220).replace("mode0: [[9, 2, 5, 1]]", "mode0: [[9, 2, 5, 1], [4, 4, 4, 4]]")
        new = build_stored(d, "000", y)
        grown = T.parse(new, "func_8027A640")
        assert grown["records"][0]["mode0"][1] == [4, 4, 4, 4]
        assert grown["records"][1] == t220["records"][1] and new[11] == 18
        for bad in ([9, 0x88, 5, 1], [0xF8, 2, 5, 1]):
            r = dict(t220["records"][0], mode0=[bad])
            must_fail(dict(t220, records=[r]), f"220 with {bad}")
        must_fail(dict(t220, records=[dict(t220["records"][1], rows=[
            {"row": 10, "mode1": [0, 0, 0], "mode0": [0, 0, 0]}])]), "220 row 10")

        # 221: one field, as signed bytes 30-31
        data = T.pack(t221)
        recs = [dict(r) for r in t221["records"]]
        recs[1]["unk2C"] = 300
        assert byte_diff(data, build_stored(d, "000", T.to_yaml(dict(t221, records=recs)))) == [30, 31]

        # 267: a position, then the count and the 16-record limit
        data = T.pack(t267)
        assert len(data) == 20 and data[0] == 2 and data[-1] == 0
        y = T.to_yaml(t267).replace("pos: [-16, 33, 74]", "pos: [-16, 33, -2]")
        assert byte_diff(data, build_stored(d, "000", y)) == [16, 17]
        assert T.pack(dict(t267, records=t267["records"] * 8))[0] == 16
        must_fail(dict(t267, records=t267["records"] * 9), "267 with 18 records")
    print("synthetic tables: 220, 221, 267 round trip, a field edit each, an item and a record more")


def test_table_rom(version):
    rom = (ROOT / f"baserom.{version}.z64").read_bytes()
    entries, _ = assets.layout.archive_entries(rom, assets.layout.ASSET_BANK)
    with tempfile.TemporaryDirectory() as t:
        d = Path(t)
        for i, reader in T.ENTRIES.items():
            at, size = entries[i]
            data = rom[at:at + size]
            assert assets.try_lzss(data) is None, f"entry {i} is stored"
            y = T.to_yaml(T.parse(data, reader))
            assert build_stored(d, f"{i:03d}", y) == data, f"entry {i}: table round trip"
        # entry 221, record 0's unk2C (bytes 10-11)
        at, size = entries[221]
        data = rom[at:at + size]
        tab = T.parse(data, "func_80285A8C")
        tab["records"][0]["unk2C"] += 1
        new = build_stored(d, "221", T.to_yaml(tab))
        dif = byte_diff(data, new)
        assert len(new) == len(data) and dif and set(dif) <= {10, 11}, dif
    print(f"{version}: tables 220, 221, 267 rebuild byte for byte; an edit of 221 changes that field")


# ---- sound (tools/assetlib/bm64sound.py) ----

def synthetic_book():
    """An order-2 book: predictor 0 predicts nothing, 1 is x[n] = 1.8 x[n-1]
    - 0.9 x[n-2], expanded over the 8 samples of a half frame."""
    coefs = [0] * 16
    c1, c2 = 1.8, -0.9
    hist = [(1.0, 0.0), (0.0, 1.0)]  # x[-2], x[-1] as (from x[-2], from x[-1])
    rows = []
    for _ in range(8):
        a, b = hist[-1], hist[-2]
        x = (c1 * a[0] + c2 * b[0], c1 * a[1] + c2 * b[1])
        hist.append(x)
        rows.append(x)
    coefs += [round(r[0] * 2048) for r in rows] + [round(r[1] * 2048) for r in rows]
    return {"order": 2, "coefs": coefs}


def sine(n, period, amp, phase=0.0):
    import math
    return [round(amp * math.sin(2 * math.pi * (i + phase) / period)) for i in range(n)]


def snr(a, b):
    import math
    sig = sum(x * x for x in a) or 1
    err = sum((x - y) ** 2 for x, y in zip(a, b)) or 1
    return 10 * math.log10(sig / err)


def synthetic_sound():
    book = synthetic_book()
    w0 = {"type": 0, "book": book, "data": S.encode(sine(300, 37, 9000), book),
          "loop": {"start": 40, "end": 290, "count": -1}}
    w1 = {"type": 0, "book": book, "data": S.encode(sine(100, 11, 3000), book)}
    snds = [{"envelope": 0, "wave": 0, "pan": 64, "volume": 127, "flags": 0},
            {"envelope": 1, "wave": 1, "pan": 30, "volume": 100, "flags": 0},
            {"envelope": 0, "wave": 1, "pan": 64, "volume": 90, "flags": 0}]
    envs = [[0, 100000, 1000, 127, 80], [5, 2000000, 300, 120, 0]]
    t2 = {"kind": "T2", "unk18": 0, "scripts": bytes([0, 0, 0, 4, 0, 6, 0x80, 0, 0]),
          "table": [{"pan": 64, "vol": 127, "unkE": 0, "prio": 0x61, "sound": 0, "unkF": 0, "rate": 16000},
                    {"script": 3, "unkE": -18, "prio": 0x83, "sound": 2, "unkF": 1, "rate": 22050}],
          "sounds": snds, "envelopes": envs, "waves": [w0, w1], "unused": b""}
    km = [[0, 127, 0, 60, 48, 0], [0, 127, 61, 127, 72, -5], [1, 127, 36, 36, 36, 0]]
    inst = {"volume": 127, "pan": 64, "priority": 5, "flags": 0, "trem": [0, 0, 0, 0],
            "vib": [0, 0, 0, 0], "bendRange": 200}
    bank = {"banks": [{"sampleRate": 22050, "flags": 0, "percussion": 2, "instruments": [1, None, 2]}],
            # instrument 0 is in no bank (ic writes it all the same; us has one)
            "instruments": [dict(inst, sounds=[0]), dict(inst, sounds=[2, 1]), dict(inst, sounds=[3])],
            "sounds": [dict(snds[0], keymap=km[0]), dict(snds[1], keymap=km[0]),
                       dict(snds[2], keymap=km[1]), dict(snds[1], envelope=2, keymap=km[2])],
            "envelopes": envs + [[0, 0, 0, 0, 0]], "waves": [w0, w1], "unused": b""}
    s2 = {"kind": "S2", "pad": 0xFFFF, "layout": [1, 0],
          "sequences": [{"bank": 0, "vol": 127, "data": bytes(range(13))},
                        {"bank": 0, "vol": 100, "data": S.cseq_write(synthetic_seq())}],
          "bankfile": bank}
    t2["scripts"] = S.scripts_pack(SYNTH_SCRIPTS)
    return s2, t2


def synthetic_seq():
    """A compact sequence's events: two channels, a tempo, a loop, a
    program change and a bend, a duration whose varint has a 0xFE byte
    (escaped), a note of no duration, notes overlapping on other keys."""
    t0 = [("tempo", 0, 500000), ("midi", 0, bytes((0xC0, 5))), ("loopstart", 0, 0, 0xFF),
          ("note", 0, 0x90, 60, 100, 240), ("note", 120, 0x90, 64, 90, 16128),
          ("note", 240, 0x90, 67, 80, 0), ("midi", 300, bytes((0xE0, 0, 0x50))),
          ("note", 480, 0x90, 60, 127, 480), ("loopend", 960, 3, 3, 0), ("end", 17000)]
    t3 = [("midi", 0, bytes((0xB3, 7, 100))), ("note", 10, 0x93, 36, 1, 20),
          ("note", 10, 0x93, 38, 2, 30), ("end", 50)]
    return {"division": 480, "tracks": [t0, None, None, t3] + [None] * 12}


SYNTH_SCRIPTS = """head: 00000000
script 1:
    vol 100
    pan 64 wait 3
top:
    vol_add -5 wait 1
    loop 4, top
    child 7
    pitch_slide 1, -300, 12 wait 12
    stop
script 0:
    pitch -1200
    vibrato_set 1, 200, 30
    vibrato 1 wait 2
again:
    wait 6
    pan_ramp 1, 40
    jump again
"""


def sound_dir(t, name, d):
    y = S.dump(t, name, d)
    (d / f"{name}.snd.yaml").write_text(S.to_yaml(y))


def build_sound(d, name):
    (d / "archive.yaml").write_text(yaml.safe_dump({
        "bank": "0x18", "rom": "0x0", "slot": "0x400000", "tail": "",
        "entries": [{"file": f"{name}.snd.yaml", "lzss": False}]}))
    bank = assets.build_bank(d)
    off, size = struct.unpack_from(">II", bank, 8)
    return bank[assets.TABLE_SIZE + off:assets.TABLE_SIZE + off + size]


def edit_wav(path, pcm):
    """Write `pcm` over a WAV as an editor would: no bm64 chunk."""
    import wave
    with wave.open(str(path), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(22050)
        w.writeframes(struct.pack(f"<{len(pcm)}h", *pcm))


def midi_strip(blob):
    """A MIDI file without its bm64 chunk, as an editor saves it."""
    out = bytearray()
    p = 0
    while p + 8 <= len(blob):
        (n,) = struct.unpack_from(">I", blob, p + 4)
        if blob[p:p + 4] != b"bm64":
            out += blob[p:p + 8 + n]
        p += 8 + n
    return bytes(out)


def midi_transpose(blob, semis, channel=None):
    """The MIDI file's notes `semis` higher (of one channel, or all), its
    bm64 chunk dropped."""
    d = bytearray(midi_strip(blob))
    p = 14
    while p < len(d):
        end = p + 8 + struct.unpack_from(">I", d, p + 4)[0]
        q, run = p + 8, 0
        while d[p:p + 4] == b"MTrk" and q < end:
            while d[q] & 0x80:
                q += 1
            q += 1
            st = d[q]
            if st in (0xFF, 0xF0, 0xF7):
                q += 2 if st == 0xFF else 1
                n = 0
                while True:
                    n = n << 7 | d[q] & 0x7F
                    q += 1
                    if not d[q - 1] & 0x80:
                        break
                q += n
                continue
            if st & 0x80:
                run = st
                q += 1
            if run & 0xE0 == 0x80 and channel in (None, run & 15):
                d[q] = min(127, max(0, d[q] + semis))
            q += 1 if run & 0xF0 in (0xC0, 0xD0) else 2
        p = end
    return bytes(d)


def test_sound_synthetic():
    book = synthetic_book()
    x = sine(800, 50, 12000)
    y = S.decode(S.encode(x, book), book)
    assert len(y) == 800 and snr(x, y) > 25, snr(x, y)
    s2, t2 = synthetic_sound()
    with tempfile.TemporaryDirectory() as t:
        d = Path(t)
        for snd in (s2, t2):
            data = S.pack(snd)
            assert S.parse(data) == snd, snd["kind"]
            sound_dir(snd, "000", d)
            assert build_sound(d, "000") == data, snd["kind"]
        # T2: an envelope's decay time is those four bytes
        data = S.pack(t2)
        txt = (d / "000.snd.yaml").read_text()
        assert txt.count("[0, 100000, 1000, 127, 80]") == 1
        (d / "000.snd.yaml").write_text(txt.replace("[0, 100000, 1000, 127, 80]", "[0, 100001, 1000, 127, 80]"))
        dif = byte_diff(data, build_sound(d, "000"))
        assert len(dif) == 1 and dif[0] % 4 == 3, dif
        # T2: a wave edited in a WAV editor is encoded again with its book;
        # the loop's state follows; the waves after it move
        sound_dir(t2, "000", d)
        new_pcm = sine(500, 23, 7000)
        edit_wav(d / "000.snd/wave_000.wav", new_pcm)
        new = S.parse(build_sound(d, "000"))
        assert new["waves"][1] == t2["waves"][1]
        w = new["waves"][0]
        assert w["data"] != t2["waves"][0]["data"] and "state" not in w["loop"]
        assert snr(new_pcm, S.decode(w["data"], book)[:500]) > 25
        assert new["table"] == t2["table"] and new["sounds"] == t2["sounds"]
        # a loop past the samples is refused
        edit_wav(d / "000.snd/wave_000.wav", new_pcm[:200])
        try:
            build_sound(d, "000")
        except SystemExit:
            pass
        else:
            raise AssertionError("a loop past the wave's end was packed")
        # S2: a sequence longer moves the one stored after it, the bank file stays
        sound_dir(s2, "000", d)
        (d / "000.snd/seq_00.seq").write_bytes(bytes(range(40)))
        new = S.parse(build_sound(d, "000"))
        assert new["sequences"][0]["data"] == bytes(range(40)) and new["bankfile"] == s2["bankfile"]
        for bad in ({"pan": -3, "vol": 1}, {"script": 0x8000}):
            r = dict(t2["table"][0])
            r.pop("pan")
            r.pop("vol")
            r.update(bad)
            try:
                S.pack(dict(t2, table=[r]))
            except ValueError:
                continue
            raise AssertionError(f"packed {bad}")
    test_seq_synthetic(s2)
    test_scripts_synthetic(t2)
    print("synthetic sound: S2 and T2 round trip, an envelope edit, a WAV re-encoded, a sequence longer")


def seq_events_equal(a, b, durations=True):
    """Two compact sequences' events, the same (with the notes' durations
    and the tracks' ends, or without)."""
    def strip(seq):
        out = []
        for tr in seq["tracks"]:
            if tr is None or durations:
                out.append(tr)
            else:
                out.append([e[:5] if e[0] == "note" else ("end",) if e[0] == "end"
                            else e[:4] if e[0] == "loopend" else e for e in tr])
        return out
    return strip(S.cseq_parse(a)) == strip(S.cseq_parse(b))


def test_seq_synthetic(s2):
    """A sequence as MIDI: back to the same bytes through its chunk; the
    MIDI's events alone give the same events; transposed, the keys move."""
    data = s2["sequences"][1]["data"]
    seq = synthetic_seq()
    assert S.cseq_parse(data) == seq and b"\xfe\xfe" in data
    mid = S.seq_to_midi(data)
    assert mid[:4] == b"MThd" and S.midi_to_cseq(mid) == data
    plain = midi_strip(mid)
    assert b"bm64" not in plain and S.midi_to_cseq(plain) == data
    up = S.cseq_parse(S.midi_to_cseq(midi_transpose(mid, 3)))
    assert [[e[:3] + (e[3] + 3,) + e[4:] if e[0] == "note" else e for e in tr] if tr else tr
            for tr in seq["tracks"]] == up["tracks"]
    with tempfile.TemporaryDirectory() as t:
        d = Path(t)
        sound_dir(s2, "000", d)
        f = d / "000.snd/seq_01.mid"
        assert f.exists() and not (d / "000.snd/seq_00.mid").exists()
        f.write_bytes(midi_transpose(f.read_bytes(), -2, channel=3))
        new = S.parse(build_sound(d, "000"))
        tr = S.cseq_parse(new["sequences"][1]["data"])["tracks"]
        assert tr[0] == seq["tracks"][0] and [e[3] for e in tr[3] if e[0] == "note"] == [34, 36]
    # what libaudio's sequences can't hold is refused
    for bad, why in ((plain.replace(b"\xff\x2e\x01\x00", b"\xff\x2e\x01\x05"), "loop start"),
                     (plain[:8] + b"\x00\x02" + plain[10:], "format"),
                     (plain[:12] + b"\xe7\x28" + plain[14:], "SMPTE")):
        try:
            S.midi_to_cseq(bad)
        except ValueError as e:
            assert why in str(e), (why, e)
            continue
        raise AssertionError(f"packed a MIDI file with a bad {why}")


def test_scripts_synthetic(t2):
    """The voice scripts as text: back to the same bytes; an instruction
    more moves what follows and the table; what doesn't parse is refused."""
    data = t2["scripts"]
    text = S.scripts_text(data)
    assert text is not None and S.scripts_pack(text) == data
    head, tab, code = S.scripts_parse(data)
    assert len(tab) == 2 and tab[1] == 12 and [c[1] for c in code][:3] == [0x90, 0x98, 0x91]
    with tempfile.TemporaryDirectory() as t:
        d = Path(t)
        sound_dir(t2, "000", d)
        f = d / "000.snd/scripts.txt"
        assert f.read_text() == text
        f.write_text(text.replace("    pan 64 wait 3\n", "    pan 64 wait 3\n    fxmix 9\n"))
        new = S.parse(build_sound(d, "000"))["scripts"]
        h2, tab2, code2 = S.scripts_parse(new)
        assert len(new) == len(data) + 4 and tab2[1] == tab[1] and tab2[0] == tab[0] + 4
        assert code2[2][1:] == (0xA8, 0, [9]) and [c[1:3] for c in code2[3:]] == [c[1:3] for c in code[2:]]
    for bad, new_line, why in (("    loop 4, top\n", "    loop 4, nowhere\n", "nowhere"),
                     ("script 0:\n", "script 2:\n", "script 0 is missing"),
                     ("    vol 100\n", "    vol 300\n", "0-255"),
                     ("    stop\n", "    halt\n", "not an instruction")):
        assert bad in SYNTH_SCRIPTS
        try:
            S.scripts_pack(SYNTH_SCRIPTS.replace(bad, new_line), "s")
        except ValueError as e:
            assert why in str(e), (why, e)
            continue
        raise AssertionError(f"packed scripts with {new_line.strip()!r}")


def test_sound_rom(version):
    rom = (ROOT / f"baserom.{version}.z64").read_bytes()
    entries, _ = assets.layout.archive_entries(rom, assets.layout.ASSET_BANK)
    with tempfile.TemporaryDirectory() as t:
        d = Path(t)
        for i in S.ENTRIES:
            at, size = entries[i]
            data = rom[at:at + size]
            assert assets.try_lzss(data) is None, f"entry {i} is stored"
            sound_dir(S.parse(data), f"{i:03d}", d)
            assert build_sound(d, f"{i:03d}") == data, f"entry {i}: sound round trip"
        # a sample swapped: T2's first wave without a loop gets the next
        # wave's sound, encoded with its own book
        at, size = entries[33]
        old = S.parse(rom[at:at + size])
        k = next(k for k, w in enumerate(old["waves"]) if not w.get("loop"))
        pcm = S.read_wav(d / f"033.snd/wave_{k + 1:03d}.wav")[0]
        edit_wav(d / f"033.snd/wave_{k:03d}.wav", pcm)
        new = S.parse(build_sound(d, "033"))
        w = new["waves"][k]
        assert w["data"] != old["waves"][k]["data"]
        assert snr(pcm, S.decode(w["data"], w["book"])[:len(pcm)]) > 10
        assert new["waves"][k + 1:] == old["waves"][k + 1:] and new["table"] == old["table"]
        # the sequences: each MIDI file's events alone (its bm64 chunk
        # dropped) give the sequence's events, but for what a MIDI file
        # can't say (which of two notes of a key that overlap ends first,
        # a track ending before its last note does)
        at, size = entries[32]
        s2 = S.parse(rom[at:at + size])
        same = 0
        for k, s in enumerate(s2["sequences"]):
            again = S.midi_to_cseq(midi_strip((d / f"032.snd/seq_{k:02d}.mid").read_bytes()))
            assert seq_events_equal(s["data"], again, durations=False), f"sequence {k}"
            same += seq_events_equal(s["data"], again)
        assert same >= len(s2["sequences"]) - 8, same
        # a MIDI edit: sequence 1's notes two semitones up
        f = d / "032.snd/seq_01.mid"
        plain = S.cseq_parse(S.midi_to_cseq(midi_strip(f.read_bytes())))
        f.write_bytes(midi_transpose(f.read_bytes(), 2))
        new = S.parse(build_sound(d, "032"))
        assert [s["data"] for i, s in enumerate(new["sequences"]) if i != 1] == \
            [s["data"] for i, s in enumerate(s2["sequences"]) if i != 1]
        assert S.cseq_parse(new["sequences"][1]["data"])["tracks"] == \
            [[e[:3] + (e[3] + 2,) + e[4:] if e[0] == "note" else e for e in tr] if tr else tr
             for tr in plain["tracks"]]
        # a script edit: an instruction more at script 1's start moves the
        # scripts after it
        f = d / "033.snd/scripts.txt"
        text = f.read_text()
        f.write_text(text.replace("script 1:\n", "script 1:\n    pitch 100 wait 2\n", 1))
        _, tab, code = S.scripts_parse(old["scripts"])
        new = S.parse(build_sound(d, "033"))
        _, tab2, code2 = S.scripts_parse(new["scripts"])
        assert len(new["scripts"]) == len(old["scripts"]) + 5
        assert tab2 == [o + 5 if o > tab[1] else o for o in tab]
        i = next(i for i, c in enumerate(code) if c[0] == tab[1])
        assert len(code2) == len(code) + 1 and code2[i][1:] == (0xA0, 2, [100])
    print(f"{version}: sound entries 32 and 33 rebuild byte for byte; a swapped sample is encoded "
          f"again; {same} of {len(s2['sequences'])} sequences the same from their MIDI events "
          f"alone, the rest but for what MIDI can't say; a MIDI and a script edit")


# ---- fonts (tools/assetlib/bm64font.py) ----

def build_font(d, name, entry):
    """The stored font's bytes as `make` builds them from d's files."""
    (d / "archive.yaml").write_text(yaml.safe_dump({
        "bank": "0x18", "rom": "0x0", "slot": "0x100000", "tail": "",
        "entries": [{"file": f"{name}.fnt.yaml", "lzss": False}]}))
    bank = assets.build_bank(d)
    off, size = struct.unpack_from(">II", bank, 8)
    return bank[assets.TABLE_SIZE + off:assets.TABLE_SIZE + off + size]


def font_dir(f, name, entry, d):
    y = F.dump(f, name, d)
    (d / f"{name}.fnt.yaml").write_text(F.to_yaml(y, F.chart(entry, y["glyphs"])))


def edit_glyph_pixel(path, x, y, value):
    w, h, rows, info = png.Reader(filename=str(path)).read()
    rows = [list(r) for r in rows]
    rows[y][x] = value
    with open(path, "wb") as fh:
        png.Writer(w, h, palette=info["palette"], bitdepth=4).write(fh, rows)


def test_font_synthetic():
    rng = random.Random(72)
    f = {"w": 4, "h": 2, "head": 0, "tail": b"",
         "palettes": [[rng.randrange(65536) for _ in range(16)] for _ in range(2)],
         "glyphs": [bytes(rng.randrange(256) for _ in range(4)) for _ in range(20)]}
    data = F.pack(f)
    assert F.parse(data, 4, 2) == f
    with tempfile.TemporaryDirectory() as t:
        d = Path(t)
        font_dir(f, "071", 71, d)
        assert build_font(d, "071", 71) == data, "round trip"
        # glyph 17's top-left pixel: the file's last row (rows are bottom up),
        # its first byte's high nibble
        edit_glyph_pixel(d / "071.png", 1 * 4, 1 * 2, 9)
        new = build_font(d, "071", 71)
        at = 8 + 32 * 2 + 17 * 4 + 2
        assert byte_diff(data, new) in ([], [at]) and new[at] >> 4 == 9 and len(new) == len(data)
        # a palette more moves the glyphs and the offset follows
        w, h, rows, _ = png.Reader(filename=str(d / "071.pal.png")).asRGBA8()
        rows = [list(r) for r in rows]
        with open(d / "071.pal.png", "wb") as fh:
            png.Writer(w, h + 1, greyscale=False, alpha=True).write(fh, rows + [rows[0]])
        y = yaml.safe_load((d / "071.fnt.yaml").read_text())
        y["palettes"] = 3
        (d / "071.fnt.yaml").write_text(yaml.safe_dump(y))
        g = F.parse(build_font(d, "071", 71), 4, 2)
        assert g["palettes"] == f["palettes"] + [f["palettes"][0]]
        assert g["glyphs"][:17] == f["glyphs"][:17] and g["glyphs"][18:] == f["glyphs"][18:]
    print("synthetic font: round trip, a glyph pixel edit, a palette more")


def test_font_rom(version):
    rom = (ROOT / f"baserom.{version}.z64").read_bytes()
    entries, _ = assets.layout.archive_entries(rom, assets.layout.ASSET_BANK)
    with tempfile.TemporaryDirectory() as t:
        d = Path(t)
        for i, (w, h) in F.ENTRIES.items():
            at, size = entries[i]
            data = rom[at:at + size]
            assert assets.try_lzss(data) is None, f"entry {i} is stored"
            f = F.parse(data, w, h)
            assert len(f["glyphs"]) == 256 and not f["tail"], f"entry {i}"
            name = f"{i:03d}"
            font_dir(f, name, i, d)
            assert build_font(d, name, i) == data, f"entry {i}: font round trip"
        # 71's glyph 0x1A ("A"): its top-left pixel is the glyph's last row
        at, size = entries[71]
        data = rom[at:at + size]
        f = F.parse(data, 24, 24)
        edit_glyph_pixel(d / "071.png", (0x1A % 16) * 24, (0x1A // 16) * 24, 7)
        new = build_font(d, "071", 71)
        at = 8 + 32 * len(f["palettes"]) + 0x1A * 288 + 23 * 12
        assert byte_diff(data, new) == [at] and new[at] >> 4 == 7, byte_diff(data, new)
    print(f"{version}: fonts 71 and 72 rebuild byte for byte; a pixel of 71's \"A\" changes that nibble")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--rom", nargs="*", choices=VERSIONS, help="versions to check (default: those present)")
    a = ap.parse_args()
    test_synthetic()
    test_model_synthetic()
    test_stage_synthetic()
    test_table_synthetic()
    test_sound_synthetic()
    test_font_synthetic()
    for v in a.rom if a.rom is not None else [v for v in VERSIONS if (ROOT / f"baserom.{v}.z64").exists()]:
        test_rom(v)
        test_model_rom(v)
        test_stage_rom(v)
        test_table_rom(v)
        test_sound_rom(v)
        test_font_rom(v)


if __name__ == "__main__":
    main()
