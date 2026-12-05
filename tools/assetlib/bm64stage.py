"""The stage maps of asset bank 0x18 (96 entries), as yaml with a text grid.

The format is what main_code reads: func_8026FC08 (src/87D80.c) loads a
map into D_800B15D8 through the asset cache, and func_8027FC78
(src/99F40.c) reads the first layer of another one into a side block
(D_800B5F20) that func_8027F9E4/func_8027FB18 copy into the map.  All
big-endian:

  0x00  u8 n          the number of layers
  0x01  u8 x0         origin of the map in cells (x, layer, z): every
  0x02  u8 y0         cell's position is offset by it, and the size the
  0x03  u8 z0         code allows (D_800B15D8->unk4/unk8) includes it
  0x04  u8 depth      low 7 bits: func_8026E8B8's height, -100 * depth,
                      the floor below every layer (func_8026E938); bit 7
                      (func_8026E8C8): 20000.0 there instead
  then n layers, each
        u8 w, u8 h    the layer's size in blocks of 8 x 8 cells
        u8 unit       the layer's height in 100s (func_8026DC74; the debug
                      dump calls it "Layer Unit"); most maps' last
                      layer has 255
        w * h blocks  {u8 bx, u8 bz, u16 cells[64]}: the block's place in
                      blocks and its 8 x 8 cells, row by row (cell j is at
                      x = x0 + 8 bx + j % 8, z = z0 + 8 bz + j / 8)

The blocks of a layer are in row order (bx = i % w, bz = i / w) in every
map but 599, whose layers 1 and 2 start one block in (bx from 1); cells no
block covers keep 0x2010, which the loader fills each layer with first.

A cell is a u16 of attributes.  What the code does with each part (87D80
loads the map; the others read cells through func_8026D7D8, ZeroJump
0x0D0B; docs/ASSETS.md, "Stage maps", has the readers):
  0x000F  the shape: 0 nothing (func_8026E938 and func_8026E3AC go down a
          layer), 1 floor, 3-6 a slope (func_8026E278; func_8026E6E4
          turns 3/4/5/6 into 180/0/270/90 degrees), 7, 8, 0xC, 0xD a wall
          on two sides (AA580's func_80290498: +x/+z, +x/-z, -x/+z,
          -x/-z), 0xF solid (and what a cell below the map reads as);
          2, 0xA, 0xB floors that queue a player event (5E3F0:
          func_80243824(0x50, 0x52, 0x53)); 9 a floor that takes a
          player's life (func_80248148(id, 4)), sets off a bomb
          (8A7A0's func_80275948), and ends the step of an enemy whose
          flags (221's unk6C) have 0x20 (9CAB0's func_8028456C returns 5)
  0x0010  no random block: func_8026F8B0 at load and 97610's refill put
          class 0x20 blocks (func_8027DF9C() of them) only where the
          cells they take have none of 0x70
  0x0060  a block of class 0x20, 0x40 or 0x60 (the room's D_802B0190[0-2]
          gives each class its size, func_8027DF40: 1 cell, 2 high, 2 x 2
          or 2 x 2 x 2): func_8026F5E8 makes it at load and sets the bits
          in the cells it takes; set and cleared while playing
          (func_8026EEF0); the class is the column of entry 220's rows
          the item it leaves comes from (97610's func_8027D398)
  0x0380  a start, made at load (func_8026F5E8): 1 player 1's
          (func_802511EC(0)); 2-4 players 2-4's in battle (and when
          func_8023A840()->unk0 & 6), else enemy entries 0-2; 5-7 enemy
          entries 3-5 (func_80286CA8(n): D_800BA8E8[n], set by the room's
          overlay with ZeroJump 0x2A00); 0D_02 reads it for its own objects
  0x1C00  a trigger, 1-7: a player (5E3F0, and 54E40's func_8023FAA0), a
          bomb (8A7A0) or an enemy (9CAB0, flags 0x20) on the cell calls
          the room's handler n (func_8027F858; the overlay registers it
          with ZeroJump 0x0E02)
  0x2000  enemies can't enter (9CAB0's func_8028556C)
  0x4000  no bombs: 8A7A0's func_80273A5C refuses the cell, to a bomb
          placed there (func_80273AD4) and to the two cells in front that
          func_80274994 tests; a player on it doesn't call func_80274994
          (5E3F0)
  0x8000  players can't enter (5E3F0's func_80245150, a living player's
          wall test; 6BBE0's func_80251AC8)

The yaml writes each layer as a grid of one character per cell, a row per
z and a column per x, with a `legend` from characters to cell values.
The characters are arbitrary (a few common values get fixed ones, the
rest letters by frequency); an edit can use any character the legend
defines and add entries to it.  A layer's size is its grid's (a multiple
of 8 in both directions); `at` gives the first block's place when it isn't
(0, 0).  A layer whose blocks aren't in row order (none in the ROM) is
written block by block instead (`size` and `blocks: [{at, grid}]`).
"""
import struct
from collections import Counter

import yaml

# characters with fixed values, then the pool the others take in order
FIXED = {0x0000: "_", 0x0010: ".", 0x0011: "-", 0x001F: "#"}
POOL = ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"
        "+*=%&@$!?~^<>/()[]{}:;,`|")
EMPTY = 0x2010  # what the loader fills a layer with before its blocks


def parse(data):
    """The map as {origin, depth, layers: [{w, h, unit, blocks: [{at,
    cells}]}]}, or ValueError if `data` isn't exactly one."""
    data = bytes(data)
    if len(data) < 5 or not 1 <= data[0] <= 8:
        raise ValueError("not a stage map")
    n = data[0]
    m = {"origin": list(data[1:4]), "depth": data[4], "layers": []}
    p = 5
    for _ in range(n):
        if p + 3 > len(data):
            raise ValueError("short layer header")
        w, h, unit = data[p:p + 3]
        p += 3
        if w * h == 0 or p + w * h * 130 > len(data):
            raise ValueError("short layer")
        blocks = []
        for _ in range(w * h):
            blocks.append({"at": [data[p], data[p + 1]],
                           "cells": list(struct.unpack_from(">64H", data, p + 2))})
            p += 130
        m["layers"].append({"w": w, "h": h, "unit": unit, "blocks": blocks})
    if p != len(data):
        raise ValueError(f"{len(data) - p} bytes after the layers")
    if pack(m) != data:
        raise ValueError("doesn't pack back")
    return m


def is_stage(data):
    try:
        parse(data)
    except ValueError:
        return False
    return True


def pack(m):
    out = bytearray([len(m["layers"])] + list(m["origin"]) + [m["depth"]])
    for l in m["layers"]:
        if len(l["blocks"]) != l["w"] * l["h"]:
            raise ValueError(f"{len(l['blocks'])} blocks for {l['w']} x {l['h']}")
        out += bytes([l["w"], l["h"], l["unit"]])
        for b in l["blocks"]:
            out += bytes(b["at"]) + struct.pack(">64H", *b["cells"])
    return bytes(out)


def _rowmajor(l):
    """The first block's place if the layer's blocks are in row order from
    it, else None."""
    bx, bz = l["blocks"][0]["at"]
    for i, b in enumerate(l["blocks"]):
        if b["at"] != [bx + i % l["w"], bz + i // l["w"]]:
            return None
    return [bx, bz]


def legend(m):
    """{value: character} for the map's cell values: the fixed ones, then
    the pool by frequency (ties by value)."""
    count = Counter(v for l in m["layers"] for b in l["blocks"] for v in b["cells"])
    leg = {v: c for v, c in FIXED.items() if v in count}
    pool = [c for c in POOL if c not in leg.values()]
    for v, _ in sorted(count.items(), key=lambda t: (-t[1], t[0])):
        if v not in leg:
            if not pool:
                raise ValueError("more cell values than characters")
            leg[v] = pool.pop(0)
    return leg


SHAPES = {0: "nothing", 1: "floor", 2: "floor, event 0x50", 3: "slope 180",
          4: "slope 0", 5: "slope 270", 6: "slope 90", 7: "wall +x+z",
          8: "wall +x-z", 9: "deadly floor", 0xA: "floor, event 0x52",
          0xB: "floor, event 0x53", 0xC: "wall -x+z", 0xD: "wall -x-z",
          0xF: "solid"}


def describe(v):
    """What the code does with a cell value, for the legend's comments
    (the module's docstring has the details)."""
    parts = [f"low {v & 0xF:X} {SHAPES.get(v & 0xF, '?')}"]
    if not v & 0x10:
        parts.append("random block ok")
    if v & 0x60:
        parts.append(f"block 0x{v & 0x60:02X}")
    n = (v >> 7) & 7
    if n == 1:
        parts.append("start: player 1")
    elif n:
        parts.append(f"start: {'player ' + str(n) + ' or ' if n <= 4 else ''}enemy {n - 2}")
    if v & 0x1C00:
        parts.append(f"trigger {(v >> 10) & 7}")
    for bit, what in ((0x2000, "no enemies"), (0x4000, "no bombs"), (0x8000, "no players")):
        if v & bit:
            parts.append(what)
    return ", ".join(parts)


def _grid_rows(blocks, w, h, sym):
    rows = []
    for r in range(8 * h):
        rows.append("".join(sym[blocks[(r // 8) * w + c // 8]["cells"][(r % 8) * 8 + c % 8]]
                            for c in range(8 * w)))
    return rows


def _block(text, indent):
    return "|\n" + "".join(indent + r + "\n" for r in text)


def to_yaml(m, comment=""):
    """The map as yaml text (written by hand: grids as literal blocks,
    values in hex)."""
    sym = legend(m)
    out = [comment] if comment else []
    out.append(f"origin: [{m['origin'][0]}, {m['origin'][1]}, {m['origin'][2]}]  # x, layer, z (cells)\n")
    out.append(f"depth: 0x{m['depth']:02X}  # low 7 bits: floor at -100 * that; bit 7: at 20000 instead\n")
    out.append("legend:  # character: cell value\n")
    for v, c in sym.items():
        out.append(f"  '{c}': 0x{v:04X}  # {describe(v)}\n")
    out.append("layers:\n")
    for l in m["layers"]:
        out.append(f"- unit: {l['unit']}  # height in 100s\n")
        at = _rowmajor(l)
        if at is not None:
            if at != [0, 0]:
                out.append(f"  at: [{at[0]}, {at[1]}]  # first block (bx, bz)\n")
            out.append("  grid: " + _block(_grid_rows(l["blocks"], l["w"], l["h"], sym), "    "))
        else:
            out.append(f"  size: [{l['w']}, {l['h']}]\n  blocks:\n")
            for b in l["blocks"]:
                out.append(f"  - at: [{b['at'][0]}, {b['at'][1]}]\n")
                out.append("    grid: " + _block(_grid_rows([b], 1, 1, sym), "      "))
    return "".join(out)


def _cells(text, w, h, leg, where):
    rows = text.splitlines()
    if len(rows) != 8 * h or any(len(r) != 8 * w for r in rows):
        raise ValueError(f"{where}: the grid isn't {8 * w} x {8 * h}")
    try:
        vals = [[leg[ch] for ch in r] for r in rows]
    except KeyError as err:
        raise ValueError(f"{where}: {err.args[0]!r} isn't in the legend") from None
    return [[vals[8 * bz + j // 8][8 * bx + j % 8] for j in range(64)]
            for bz in range(h) for bx in range(w)]


def from_yaml(text):
    """The map from its yaml text: the inverse of to_yaml."""
    y = yaml.safe_load(text)
    leg = {}
    for c, v in y["legend"].items():
        c = str(c)
        if len(c) != 1 or not 0 <= v <= 0xFFFF:
            raise ValueError(f"legend entry {c!r}: {v}")
        leg[c] = v
    layers = []
    for n, ly in enumerate(y["layers"]):
        where = f"layer {n}"
        if "blocks" in ly:
            w, h = ly["size"]
            blocks = [{"at": list(b["at"]), "cells": _cells(b["grid"], 1, 1, leg, where)[0]}
                      for b in ly["blocks"]]
        else:
            rows = ly["grid"].splitlines()
            if not rows or len(rows) % 8 or len(rows[0]) % 8:
                raise ValueError(f"{where}: the grid's size isn't a multiple of 8")
            w, h = len(rows[0]) // 8, len(rows) // 8
            bx, bz = ly.get("at", [0, 0])
            blocks = [{"at": [bx + i % w, bz + i // w], "cells": c}
                      for i, c in enumerate(_cells(ly["grid"], w, h, leg, where))]
        for k in (w, h, ly["unit"]):
            if not 0 <= k <= 255:
                raise ValueError(f"{where}: {k} doesn't fit a byte")
        layers.append({"w": w, "h": h, "unit": ly["unit"], "blocks": blocks})
    return {"origin": list(y["origin"]), "depth": y["depth"], "layers": layers}
