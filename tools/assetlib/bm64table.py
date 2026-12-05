"""The three stored tables of asset bank 0x18 (entries 220, 221, 267), as yaml.

They are the bank's only stored entries besides sound (docs/ASSETS.md):
main_code opens each with func_80226604 and reads its bytes as they are
(func_8022616C), not through the asset cache, so they are not compressed.
They are identical in us, eu and jp.  Each is described by its reader; all values are big-endian, and the
field names are the members of the code's structs they end up in.

Entry 220, read by func_8027A640 (src/949A0.c) whole into a malloc'd copy,
and its selected record by func_8027D398 (src/97610.c):

  a directory of 7-byte records, ended by a byte 0x80:
        u8 key[3]     compared with the low halves of func_8023A840()'s
                      unk4, unk8 and unkC, each plus one; the first
                      record that matches is the one used.  54E40's
                      func_8023D0F8 sets them from the room (D_802AC5D4):
                      in the story the world (0-5), its stage (0-3; the
                      rooms D_802A04C8[world]) and the room in the stage
                      (0 in stages 1 and 3, one room each), in battle 9,
                      0 and the battle stage (rooms 0x90-0x99).  So the
                      keys are [world, stage, room] from 1: the story's
                      multi-room stages 1 and 3, and [10, 1, 1-10]
                      battle's ten stages
        u16 offset    of the record's data, from just after the 0x80
        u16 length    of the record's data (no code reads it)
  then the records' data, each:
        items {u8 c, u8 x, u8 y, u8 z} up to a byte 0xF8 or 0x88: `mode0`
        and, after a 0xF8, more items up to the 0x88: `mode1`
              func_8027D398 takes mode0 when func_8023A840()->unk10 (the
              "mode" here: the save's setting, func_8028A060(3), 0 in
              battle) is 0, mode1 otherwise.  When a block is destroyed
              (97610), the one whose cell (x, layer, z) is the item's
              makes item c there (func_8027B828 -> func_8027AA74(c)).  It looks for
              the 0xF8 and 0x88 byte by byte, and func_8027A640 for the
              0x88, so no byte of the lists can be 0x88 (nor 0xF8 in mode0)
        0x88
        items {u8 row, u8 mode1[3], u8 mode0[3]} up to a byte 0xF0:
              func_8027A640 copies mode0's three into D_802AFE88[row] when
              the mode is 0, mode1's when it is 1 (rows 0-9; all rows
              start at 0) and, for each column whose sum is at most 100,
              sets row 9 to 100 minus the sum.  An object func_8027D398
              finds in no list calls func_8027B8D4(x, y, z, column), the
              column 0, 1, 2 from its unk1A & 0x60 (0x20 or 0, 0x40,
              0x60), which picks a row with that column's values as
              percentages (func_80234248(100) against their running sum)
              and calls func_8027AA74(row, ...) at the cell, except for
              rows 6 and 9, which make nothing; the column is the block's
              class (a stage map cell's 0x60 bits: 0x20, 0x40, 0x60)
        0xF0

  An item kind (func_8027AA74, what a player who takes it gets, 93850's
  func_802797BC): 0 the bomb's range +1 (D_800AEDF0[i].unk20, up to 4, 7
  with flags 1 or 4), 1 a bomb more (unk1C, up to 8), 2 and 3 the
  player's flags 1 and 2, 4 func_8024512C(i, 2), 5 one of six effects
  for 1200 frames (func_80279628), 6 one of seven (func_80279560), 7 and
  8 one and five of func_8023A840()->unk1C, which at 50 adds one to
  unk18 (the count 54E40 starts at 3 and takes one off when the player
  is lost); 9-80 the ones kept in the save, made once
  (func_802791C4 gives the save flag; one taken is never made again):
  9-44 the story's stage flags 0-2 (flag 0x2C + 20 world + 5 stage + i;
  6 a world, 3 per stage 0 and 2), 45-56 flag 3 of the same stages
  (9CAB0 drops them at the 30th, 60th and 90th enemy beaten, D_802A1AF0),
  57-62, 63-68, 69-74 and 75-80 the flags 2-7, 13-18, 24-29 and 35-40.
  The models are entries 18-24, 30, 31 for kinds 0-8, and 25-29 for the
  five groups from 9 (func_8027A4E8).

  The yaml writes the records in directory order with their data; the
  offsets and lengths are regenerated (each record's data follows the
  previous one's).  A record without a 0xF8 has no `mode1`; one with an
  empty list after it has `mode1: []`.

Entry 221, read by func_80285A8C (src/9CAB0.c, and the same code inlined in
src/A1EA0.c): 20-byte records, an enemy's parameters, record i for the
enemy made from D_800BA8E8[n] whose unk0 is i (func_80225CCC seeks to
20 * i), no count.  A room's overlay fills D_800BA8E8's six entries
(ZeroJump 0x2A00, func_80287008(n, record, model)); a stage map cell's
0x380 start (2-7) makes enemy n = start - 2 there (func_80286CA8).  The
model is an entry id, mostly record + 0xDE (222-262), not always:

   0 u8  unk1F       1 u8 unk3E        2 u8 unk3C      3 u8 unk3D
   4 u8  unk50.b[0]  5 u8 unk1E        6 u32 unk24     10 s16 unk2C (the
   struct gets 2 * v * 0.01, a float)  12 u8 unk1D     13 u8 unk44
  14 u8  unk6C      15 u8 unk6D       16 u8 unk70 (to a float)
  17 u8  unk74 (to a float)           18 u8 unk7C     19 u8 unk7E

  When func_8023A840()->unk10 is 0 the code then halves unk2C, doubles
  unk3E and takes one off unk6D if it is 2 or more.  What 9CAB0 and A2840
  do with them:
    unk1F  its movement (func_80283D9C: below 20, 20-39, 40 and up are
           three kinds; 40 doesn't move while its state is 0; A2840 keeps
           it aside and sets 0 for its actions)
    unk3E  frames between the actions unk3D (func_8028456C: with unk40
           counting up)
    unk3C, unk3D  indexes into A2840's action tables (D_802A1B8C,
           D_802A1BB0, D_802A1BD4; D_802A1B74), unk3D 0 for none
    unk50.b[0]  the kind of moving object it throws (A8DE0's
           func_8028E8A4)
    unk24  where it can go (func_8028556C, a mask of cell shapes:
           1 nothing (0), 2 floor (1), 4 the floors 2, 9, 0xA, 0xB, 8 the
           slopes, 0x10 blocks (0x60), 0x20 solid (0xF); 0x40 tests the
           shape against 0x1C00, which never matches); 0x2000 cells are
           never allowed
    unk2C  its speed (2 * v / 100 a frame, func_80291944)
    unk1D  0-5: func_802836F0's mode unk1D % 3, and 0-2 vs 3-5 for
           func_80283F28
    unk44  0-8: its model's size (func_80230CB4: 0x60 for 0-3, then 0x50,
           0x40, 0x30, 0x20, 0xC0) and its collision flags
           (func_802824B4)
    unk6C  flags: the low 4 bits pick what func_80284CAC does when it
           touches an object whose flags have 0x2000 and 0x400 (0: returns
           4; 1: func_8028304C(.., 0)); 0x10 lets func_8028304C act;
           0x20 makes it call the trigger handlers and stop on shape 9
           (func_8028456C)
    unk6D  its hit points: func_80284CAC takes one off a hit (two or
           three for the hits with flags 0x2000, 0x4000) and returns 2
           at 0
    unk70, unk74  its model's radius and height, in tens (unk34, unk38)
    unk7C, unk7E  the chance in percent that it leaves an item, and the
           item's kind (func_8027AA74), when beaten

Entry 267, read by func_802883B0 (src/A2840.c) whole into a 200-byte
buffer on the stack, so the entry can't be longer than that:

  u8 count            D_802A1B70; at most 16 (D_800BC9F0)
  count records of 9 bytes, to D_800BC9F0[i]:
        u8 unk0       a model: func_80288C40 uses the first record whose
                      unk0 + 0xDE is the enemy's model entry
                      (D_800BA8E8[...].unk2) ...
        u8 unk1       ... and throws when its counter (unk4C, a frame
                      of the attack) is unk1
        s16 x, y, z   pos: where the thrown object (221's unk50.b[0],
                      A8DE0's func_8028E8A4) starts, an offset from the
                      enemy turned by its direction (unk50.b[1], eight
                      steps of 45 degrees)
        u8 unk2       the attack's length: when the counter reaches it,
                      func_80288C40 returns 0 (done)
  An enemy whose model has no record throws from its own position on
  the attack's first frame and ends it with func_80288C08.

Every table is padded to an even size with a zero (267 has one); other
bytes after the data are kept as `tail` (none in the ROM).
"""
import struct

import yaml

ENTRIES = {220: "func_8027A640", 221: "func_80285A8C", 267: "func_802883B0"}

REC221 = (("unk1F", "B"), ("unk3E", "B"), ("unk3C", "B"), ("unk3D", "B"),
          ("unk50_b0", "B"), ("unk1E", "B"), ("unk24", "I"), ("unk2C", "h"),
          ("unk1D", "B"), ("unk44", "B"), ("unk6C", "B"), ("unk6D", "B"),
          ("unk70", "B"), ("unk74", "B"), ("unk7C", "B"), ("unk7E", "B"))
FMT221 = ">" + "".join(f for _, f in REC221)
MAX267 = 16
BUF267 = 200


def _even(out, tail):
    out = bytes(out)
    if tail is None:
        return out + b"\0" * (len(out) & 1)
    return out + tail


def _tail(data, p):
    """The table's tail as stored in the dict: None for the even pad."""
    rest = data[p:]
    return None if rest == b"\0" * (p & 1) else rest


# ---- 220 ----

def _items(data, p, stops, size, what):
    items = []
    while data[p] not in stops:
        if p + size > len(data):
            raise ValueError(f"{what}: runs off the end")
        items.append(list(data[p:p + size]))
        p += size
    return items, p


def _parse220(data):
    recs = []
    p = 0
    while data[p] != 0x80:
        recs.append(struct.unpack_from(">3BHH", data, p))
        p += 7
    base = p + 1
    out = []
    end = base
    for k0, k1, k2, off, length in recs:
        q = base + off
        if q != end:
            raise ValueError("record data out of order")
        m = {"key": [k0, k1, k2]}
        m["mode0"], q = _items(data, q, (0xF8, 0x88), 4, "mode0")
        if data[q] == 0xF8:
            m["mode1"], q = _items(data, q + 1, (0x88,), 4, "mode1")
        q += 1
        m["rows"] = []
        while data[q] != 0xF0:
            m["rows"].append({"row": data[q], "mode1": list(data[q + 1:q + 4]),
                              "mode0": list(data[q + 4:q + 7])})
            q += 7
        end = q + 1
        if end - (base + off) != length:
            raise ValueError("record length doesn't match its data")
        out.append(m)
    return {"records": out, "tail": _tail(data, end)}, end


def _pack220(t):
    dir_ = bytearray()
    body = bytearray()
    for n, r in enumerate(t["records"]):
        where = f"record {n}"
        key = list(r["key"])
        if len(key) != 3 or key[0] == 0x80:
            raise ValueError(f"{where}: a key is 3 bytes, the first not 0x80")
        d = bytearray()
        for name, stops in (("mode0", (0x88, 0xF8)), ("mode1", (0x88,))):
            for it in r.get(name) or []:
                if len(it) != 4 or any(b in stops for b in it):
                    raise ValueError(f"{where}: {name} item {it}: 4 bytes, "
                                     f"none of {', '.join(f'0x{s:X}' for s in stops)}")
                d += bytes(it)
            if name == "mode0" and r.get("mode1") is not None:
                d.append(0xF8)
        d.append(0x88)
        for row in r["rows"]:
            if not 0 <= row["row"] <= 9:
                raise ValueError(f"{where}: row {row['row']} (0 to 9)")
            if len(row["mode1"]) != 3 or len(row["mode0"]) != 3:
                raise ValueError(f"{where}: row {row['row']}: three values a mode")
            d += bytes([row["row"]] + list(row["mode1"]) + list(row["mode0"]))
        d.append(0xF0)
        if len(body) > 0xFFFF or len(d) > 0xFFFF:
            raise ValueError(f"{where}: past a u16 offset")
        dir_ += struct.pack(">3BHH", *key, len(body), len(d))
        body += d
    return _even(dir_ + b"\x80" + body, t.get("tail"))


def _yaml220(t):
    def items(l):
        return "[" + ", ".join("[" + ", ".join(f"0x{b:02X}" if b > 9 else str(b) for b in it) + "]"
                               for it in l) + "]"
    out = ["records:  # in directory order; the first whose key matches is used\n",
           "# key: [world, stage, room] from 1 (func_8023A840()'s unk4, unk8, unkC\n",
           "# plus one), 10 for battle; mode0/mode1: [item, x, layer, z]; rows: an\n",
           "# item kind's percentage per block class (0x20, 0x40, 0x60)\n"]
    for r in t["records"]:
        k = r["key"]
        where = (f"battle stage {k[2]}" if k[0] == 10 and k[1] == 1
                 else f"world {k[0]}, stage {k[1]}, room {k[2]}")
        out.append(f"- key: [{k[0]}, {k[1]}, {k[2]}]  # {where}\n")
        out.append(f"  mode0: {items(r['mode0'])}\n")
        if "mode1" in r:
            out.append(f"  mode1: {items(r['mode1'])}\n")
        out.append("  rows:\n" if r["rows"] else "  rows: []\n")
        for row in r["rows"]:
            out.append(f"  - {{row: {row['row']}, mode1: {list(row['mode1'])}, "
                       f"mode0: {list(row['mode0'])}}}\n")
    return out


# ---- 221 ----

def _parse221(data):
    n = len(data) // 20
    recs = [dict(zip((k for k, _ in REC221), struct.unpack_from(FMT221, data, 20 * i)))
            for i in range(n)]
    return {"records": recs, "tail": _tail(data, 20 * n)}, 20 * n


def _pack221(t):
    out = bytearray()
    for n, r in enumerate(t["records"]):
        if set(r) != {k for k, _ in REC221}:
            raise ValueError(f"record {n}: the fields are {', '.join(k for k, _ in REC221)}")
        try:
            out += struct.pack(FMT221, *(r[k] for k, _ in REC221))
        except struct.error as err:
            raise ValueError(f"record {n}: {err}") from None
    return _even(out, t.get("tail"))


def _yaml221(t):
    out = ["records:  # an enemy's; record i for D_800BA8E8[...].unk0 == i\n"]
    for i, r in enumerate(t["records"]):
        f = ", ".join(f"{k}: 0x{r[k]:08X}" if k == "unk24" else f"{k}: {r[k]}" for k, _ in REC221)
        out.append(f"- {{{f}}}  # {i}\n")
    return out


# ---- 267 ----

def _parse267(data):
    n = data[0]
    if n > MAX267 or 1 + 9 * n > len(data):
        raise ValueError("count")
    recs = []
    for i in range(n):
        u0, u1, x, y, z, u2 = struct.unpack_from(">BBhhhB", data, 1 + 9 * i)
        recs.append({"unk0": u0, "unk1": u1, "pos": [x, y, z], "unk2": u2})
    return {"records": recs, "tail": _tail(data, 1 + 9 * n)}, 1 + 9 * n


def _pack267(t):
    recs = t["records"]
    if len(recs) > MAX267:
        raise ValueError(f"{len(recs)} records, D_800BC9F0 holds {MAX267}")
    out = bytearray([len(recs)])
    for n, r in enumerate(recs):
        try:
            out += struct.pack(">BBhhhB", r["unk0"], r["unk1"], *r["pos"], r["unk2"])
        except (struct.error, KeyError, TypeError) as err:
            raise ValueError(f"record {n}: {err}") from None
    out = _even(out, t.get("tail"))
    if len(out) > BUF267:
        raise ValueError(f"{len(out)} bytes, func_802883B0's buffer is {BUF267}")
    return out


def _yaml267(t):
    out = [f"records:  # at most {MAX267}; unk0: model - 0xDE, unk1: the frame it throws at,\n",
           "# pos: from where (x, y, z), unk2: the attack's length in frames\n"]
    for r in t["records"]:
        out.append(f"- {{unk0: {r['unk0']}, unk1: {r['unk1']}, pos: {list(r['pos'])}, "
                   f"unk2: {r['unk2']}}}\n")
    return out


FORMATS = {
    "func_8027A640": (_parse220, _pack220, _yaml220),
    "func_80285A8C": (_parse221, _pack221, _yaml221),
    "func_802883B0": (_parse267, _pack267, _yaml267),
}


def parse(data, reader):
    """The table as a dict ({reader, records, tail}), or ValueError if
    `data` isn't one that packs back to the same bytes."""
    data = bytes(data)
    try:
        t, _ = FORMATS[reader][0](data)
    except (IndexError, struct.error) as err:
        raise ValueError(f"not a {reader} table ({err})") from None
    t["reader"] = reader
    if pack(t) != data:
        raise ValueError("doesn't pack back")
    return t


def pack(t):
    """The table's bytes; ValueError for what its reader can't take."""
    try:
        return FORMATS[t["reader"]][1](t)
    except (struct.error, KeyError, TypeError) as err:
        raise ValueError(f"{t['reader']} table: {err!r}") from None


def to_yaml(t, comment=""):
    out = [comment] if comment else []
    out.append(f"reader: {t['reader']}  # see tools/assetlib/bm64table.py\n")
    out += FORMATS[t["reader"]][2](t)
    if t.get("tail") is not None:
        out.append(f"tail: '{t['tail'].hex()}'  # bytes after the data\n")
    return "".join(out)


def from_yaml(text):
    y = yaml.safe_load(text)
    if y.get("reader") not in FORMATS:
        raise ValueError(f"reader {y.get('reader')!r}: one of {', '.join(FORMATS)}")
    tail = y.get("tail")
    return {"reader": y["reader"], "records": y.get("records") or [],
            "tail": None if tail is None else bytes.fromhex(str(tail))}
