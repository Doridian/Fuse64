#!/usr/bin/env python3
"""Bomberman 64's archives ("banks") as editable files, and back.

  assets.py extract <version>               ROM -> assets/bankNN/, checked,
                                            and the code image assets/code.bin
  assets.py build <version> --out DIR       assets/bankNN/ -> DIR/bankNN.bin

Every archive (docs/LAYOUT.md) becomes a directory `assets/bankNN/`:

- `archive.yaml`: the entries in order, each `{file, lzss}`, the bank's slot
  size (up to the next bank, or the ROM's end), and the non-zero start of
  its tail (the stray halfword some tails carry, as hex);
- one file per entry: `NN.bin` holds an LZSS entry inflated, `NN.raw` a
  stored one byte for byte;
- bank 0x18's 129 picture entries are `NNN.img.yaml` and PNGs instead
  (tools/assetlib/bm64image.py: CI4/CI8 as indexed PNGs with their
  palettes, RGBA32 as RGBA, and what a PNG can't carry as pads in the
  yaml), rebuilt byte for byte and recompressed;
- its 641 model entries are `NNN.mdl.yaml` (records, display lists as
  F3DEX text, vertex tables, the node table, poses, animations) and a PNG
  per texture (tools/assetlib/bm64model.py), rebuilt the same way;
- its 96 stage maps are `NNN.map.yaml` (each layer a grid of one
  character per cell, and a legend of the cells' values;
  tools/assetlib/bm64stage.py), rebuilt the same way;
- its three stored tables (220, 221, 267) are `NNN.tbl.yaml` (records
  as the code reads them; tools/assetlib/bm64table.py), rebuilt and
  stored;
- its two sound entries (32 "S2", the music; 33 "T2", the effects) are
  `NNN.snd.yaml` (the bank file's instruments, sounds, envelopes, the
  sound table) with the waves as WAVs, the sequences as MIDI files and
  the voice scripts as text in `NNN.snd/` (tools/assetlib/bm64sound.py), rebuilt and stored;
- its two text fonts (71, 72) are `NNN.fnt.yaml` with the glyphs as one
  indexed PNG sheet and the palettes as `NNN.pal.png`
  (tools/assetlib/bm64font.py), rebuilt and stored;
- in an overlay bank, entry 0 is the bank's index (a count, then one
  `(u16 file id, u8 entry)` per overlay) and is written as `index.yaml`
  when it rebuilds to the same bytes.  bank0B's count (9) is more than
  the 7 records it has; `count` keeps such a count.

`extract` also writes the code image (tools/layout.py): what splat splits
and the code link rebuilds.  tools/rom.py builds the ROM from the rebuilt
image and these archives, taking the overlays from the image (`build_bank`'s
`override`).

`build` recompresses every LZSS entry (tools/hudson_lzss.py reproduces
Hudson's encoder exactly, docs/COMPRESSION.md) and packs the bank: the
0x2008-byte table, the entries back to back (each compressed one padded to
an even size), the tail, and zeros to the slot's end. A bank that outgrows
its slot is an error: code finds banks by number (ROM >> 17) and the asset
archive by address, so a bank can't move until stage 2 makes those
references symbols.

`extract` writes the files, builds them back and fails unless every bank
comes out as the ROM's bytes.
"""
import argparse
import struct
import sys
from pathlib import Path

import yaml

sys.path.insert(0, str(Path(__file__).resolve().parent))
import hudson_lzss  # noqa: E402
import layout  # noqa: E402
from assetlib import bm64font, bm64image, bm64model, bm64sound, bm64stage, bm64table  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
TABLE_SIZE = 0x2008
CAPACITY = 0x400


def banks(rom):
    """(bank number, ROM start, slot end) for every archive."""
    segs, end = layout.layout(rom)
    starts = [s for s, name, _ in segs if layout.is_bank(name)]
    for i, base in enumerate(starts):
        yield base >> 17, base, starts[i + 1] if i + 1 < len(starts) else end


def try_lzss(blob):
    """blob inflated, if it is exactly one padded LZSS stream, else None."""
    if len(blob) < 4:
        return None
    try:
        data, used = hudson_lzss.decode(blob)
    except IndexError:
        return None
    if used + (used & 1) != len(blob) or not data:
        return None
    return data


def compress(data):
    s = hudson_lzss.encode(data)
    return s + b"\0" * (len(s) & 1)


def parse_index(blob):
    """An overlay bank's entry 0, as YAML-able data, or None if it doesn't
    rebuild exactly."""
    if not blob:
        return None
    n = min(blob[0], (len(blob) - 1) // 3)
    ents = [{"file": struct.unpack_from(">H", blob, 1 + 3 * i)[0],
             "entry": blob[3 + 3 * i]} for i in range(n)]
    idx = {"overlays": ents, "size": len(blob)}
    if blob[0] != n:
        idx["count"] = blob[0]
    return idx if pack_index(idx) == blob else None


def pack_index(idx):
    out = bytearray([idx.get("count", len(idx["overlays"]))])
    for e in idx["overlays"]:
        out += struct.pack(">HB", e["file"], e["entry"])
    return bytes(out.ljust(idx["size"], b"\0"))


def pack_bank(entries, tail, slot):
    """entries: the entries' ROM bytes in order."""
    table = bytearray(struct.pack(">II", TABLE_SIZE, CAPACITY))
    off = 0
    for e in entries:
        table += struct.pack(">II", off, len(e))
        off += len(e)
    table += b"\xff\xff\xff\xff"
    if len(table) > TABLE_SIZE:
        raise ValueError(f"{len(entries)} entries: more than the table holds")
    out = bytes(table.ljust(TABLE_SIZE, b"\xff")) + b"".join(entries) + tail
    if len(out) > slot:
        raise ValueError(f"0x{len(out):X} bytes, slot is 0x{slot:X}")
    return out.ljust(slot, b"\0")


def extract_bank(rom, num, base, slot_end, out_dir):
    entries, _ = layout.archive_entries(rom, base)
    width = 3 if len(entries) > 100 else 2
    out_dir.mkdir(parents=True, exist_ok=True)
    manifest = []
    end = base + TABLE_SIZE
    for i, (at, size) in enumerate(entries):
        blob = rom[at:at + size]
        end = at + size
        data = try_lzss(blob)
        if data is not None and compress(data) != blob:
            sys.exit(f"bank{num:02X} entry {i}: inflates but doesn't recompress "
                     "to the ROM's bytes")
        if i == 0 and base != layout.ASSET_BANK and data is None:
            idx = parse_index(blob)
            if idx is not None:
                (out_dir / "index.yaml").write_text(yaml.safe_dump(idx, sort_keys=False))
                manifest.append({"file": "index.yaml", "lzss": False})
                continue
        stem = f"{i:0{width}d}"
        if data is None and base == layout.ASSET_BANK and i in bm64table.ENTRIES:
            # a stored table: its records (assetlib/bm64table.py)
            try:
                table = bm64table.parse(blob, bm64table.ENTRIES[i])
            except ValueError as err:
                print(f"bank{num:02X} entry {i}: kept as .raw ({err})")
            else:
                (out_dir / f"{stem}.tbl.yaml").write_text(bm64table.to_yaml(
                    table, f"# {stem}: stored table, see tools/assetlib/bm64table.py\n"))
                manifest.append({"file": f"{stem}.tbl.yaml", "lzss": False})
                continue
        if data is None and base == layout.ASSET_BANK and i in bm64sound.ENTRIES:
            # a sound entry: yaml, WAVs and sequences (assetlib/bm64sound.py)
            try:
                snd = bm64sound.parse(blob)
            except ValueError as err:
                print(f"bank{num:02X} entry {i}: kept as .raw ({err})")
            else:
                y = bm64sound.dump(snd, stem, out_dir)
                (out_dir / f"{stem}.snd.yaml").write_text(bm64sound.to_yaml(
                    y, f"# {stem}: sound, see tools/assetlib/bm64sound.py\n"))
                manifest.append({"file": f"{stem}.snd.yaml", "lzss": False})
                continue
        if data is None and base == layout.ASSET_BANK and i in bm64font.ENTRIES:
            # a text font: a PNG sheet of its glyphs (assetlib/bm64font.py)
            try:
                font = bm64font.parse(blob, *bm64font.ENTRIES[i])
            except ValueError as err:
                print(f"bank{num:02X} entry {i}: kept as .raw ({err})")
            else:
                y = bm64font.dump(font, stem, out_dir)
                (out_dir / f"{stem}.fnt.yaml").write_text(bm64font.to_yaml(
                    y, f"# {stem}: text font, see tools/assetlib/bm64font.py\n"
                    + bm64font.chart(i, y["glyphs"])))
                manifest.append({"file": f"{stem}.fnt.yaml", "lzss": False})
                continue
        model = picture = stage = None
        if data is not None and base == layout.ASSET_BANK:
            # a model (with or without pictures in front), else a picture
            if bm64model.is_model(data):
                try:
                    model = bm64model.parse(data)
                except ValueError as err:
                    print(f"bank{num:02X} entry {i}: not converted as a model ({err})")
            if model is None and bm64image.is_image(data):
                try:
                    picture = bm64image.parse(data)
                except ValueError as err:
                    print(f"bank{num:02X} entry {i}: kept as .bin ({err})")
            elif model is None and bm64model.is_model(data):
                print(f"bank{num:02X} entry {i}: kept as .bin")
            elif model is None and picture is None and bm64stage.is_stage(data):
                stage = bm64stage.parse(data)
        if stage is not None:
            # a stage map: its layers as text grids (assetlib/bm64stage.py)
            (out_dir / f"{stem}.map.yaml").write_text(bm64stage.to_yaml(
                stage, f"# {stem}: stage map, see tools/assetlib/bm64stage.py\n"))
            manifest.append({"file": f"{stem}.map.yaml", "lzss": True})
            continue
        if model is not None:
            # a model: yaml (display lists, vertices, nodes, animations) and
            # its textures as PNGs (assetlib/bm64model.py)
            y = bm64model.dump(model, stem, out_dir)
            (out_dir / f"{stem}.mdl.yaml").write_text(bm64model.to_yaml(
                y, f"# {stem}: model, see tools/assetlib/bm64model.py\n"))
            manifest.append({"file": f"{stem}.mdl.yaml", "lzss": True})
            continue
        if picture is not None:
            # a picture: PNGs and a yaml (assetlib/bm64image.py)
            y = bm64image.dump(picture, stem, out_dir)
            (out_dir / f"{stem}.img.yaml").write_text(
                f"# {stem}: picture file, see tools/assetlib/bm64image.py\n"
                + yaml.safe_dump(y, sort_keys=False, default_flow_style=None))
            manifest.append({"file": f"{stem}.img.yaml", "lzss": True})
            continue
        name = f"{i:0{width}d}.{'bin' if data is not None else 'raw'}"
        (out_dir / name).write_bytes(data if data is not None else blob)
        manifest.append({"file": name, "lzss": data is not None})
    tail = rom[end:slot_end].rstrip(b"\0")
    info = {
        "bank": f"0x{num:02X}",
        "rom": f"0x{base:X}",
        "slot": f"0x{slot_end - base:X}",
        "tail": tail.hex(),
        "entries": manifest,
    }
    (out_dir / "archive.yaml").write_text(
        f"# bank{num:02X}: written by tools/assets.py extract\n"
        + yaml.safe_dump(info, sort_keys=False))


def build_bank(src_dir, override=None):
    """The bank's bytes.  override: {entry number: inflated bytes} used in
    place of the files (the overlays from the rebuilt code image)."""
    info = yaml.safe_load((src_dir / "archive.yaml").read_text())
    blobs = []
    for i, e in enumerate(info["entries"]):
        path = src_dir / e["file"]
        if override and i in override:
            assert e["lzss"], (src_dir, i)
            blobs.append(compress(override[i]))
        elif path.name.endswith(".img.yaml"):
            y = yaml.safe_load(path.read_text())
            blobs.append(compress(bm64image.pack(bm64image.load(y, path.name[:-9], src_dir))))
        elif path.name.endswith(".mdl.yaml"):
            y = bm64model.from_yaml(path.read_text())
            blobs.append(compress(bm64model.pack(bm64model.load(y, path.name[:-9], src_dir))))
        elif path.name.endswith(".map.yaml"):
            blobs.append(compress(bm64stage.pack(bm64stage.from_yaml(path.read_text()))))
        elif path.name.endswith(".tbl.yaml"):
            try:
                t = bm64table.pack(bm64table.from_yaml(path.read_text()))
            except ValueError as err:
                sys.exit(f"{path}: {err}")
            blobs.append(compress(t) if e["lzss"] else t)
        elif path.name.endswith(".snd.yaml"):
            try:
                s = bm64sound.pack(bm64sound.load(bm64sound.from_yaml(path.read_text()), src_dir))
            except ValueError as err:
                sys.exit(f"{path}: {err}")
            blobs.append(compress(s) if e["lzss"] else s)
        elif path.name.endswith(".fnt.yaml"):
            try:
                f = bm64font.pack(bm64font.load(yaml.safe_load(path.read_text()),
                                                path.name[:-9], src_dir))
            except ValueError as err:
                sys.exit(f"{path}: {err}")
            blobs.append(compress(f) if e["lzss"] else f)
        elif path.suffix == ".yaml":
            blobs.append(pack_index(yaml.safe_load(path.read_text())))
        elif e["lzss"]:
            blobs.append(compress(path.read_bytes()))
        else:
            blobs.append(path.read_bytes())
    try:
        return pack_bank(blobs, bytes.fromhex(info["tail"]), int(info["slot"], 0))
    except ValueError as err:
        sys.exit(f"{src_dir.name}: {err}")


def bank_dirs(assets):
    return sorted(p.parent for p in assets.glob("bank*/archive.yaml"))


def cmd_extract(version, assets):
    rom = (ROOT / f"baserom.{version}.z64").read_bytes()
    n = 0
    for num, base, slot_end in banks(rom):
        d = assets / f"bank{num:02X}"
        extract_bank(rom, num, base, slot_end, d)
        if build_bank(d) != rom[base:slot_end]:
            sys.exit(f"{d}: doesn't rebuild to the ROM's bytes")
        n += 1
    (assets / "code.bin").write_bytes(layout.image(rom))
    print(f"{n} banks extracted to {assets}/, all rebuild exactly; "
          f"code image in {assets}/code.bin")


def cmd_build(assets, out):
    out.mkdir(parents=True, exist_ok=True)
    for d in bank_dirs(assets):
        (out / f"{d.name}.bin").write_bytes(build_bank(d))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("cmd", choices=("extract", "build"))
    ap.add_argument("version", choices=layout.VERSIONS)
    ap.add_argument("--assets", type=Path, default=ROOT / "assets")
    ap.add_argument("--out", type=Path)
    a = ap.parse_args()
    if a.cmd == "extract":
        cmd_extract(a.version, a.assets)
    else:
        if a.out is None:
            ap.error("build needs --out")
        cmd_build(a.assets, a.out)


if __name__ == "__main__":
    main()
