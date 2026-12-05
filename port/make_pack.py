#!/usr/bin/env python3
"""Turn your ROM into a resource pack: its assets as editable files, zipped.

    port/make_pack.py ROM                 writes fuse64-<version>-pack.zip
    port/make_pack.py ROM -o FILE.zip
    port/make_pack.py ROM --dir DIR       the unpacked tree instead of a zip

Fuse64 plays from the pack instead of the ROM (`fuse64 PACK.zip`, or
`--pack PACK.zip`).  A pack from an unmodified ROM makes the same ROM image
byte for byte.  Edit the files (a picture's PNG, a model's texture or its
yaml, a stage map's grid, a table's records, a sound's WAVs) and zip them
up again, or point the port at the directory:
docs/ASSETS.md ("The pack") has the format and what can be edited how,
docs/PORT.md ("Resource packs") how the port reads it.

The tree: `bank18/` is tools/assets.py's extract of the asset archive
(make extract's assets/bank18/: pictures as PNGs, models as yaml and a PNG
per texture, stage maps and stored tables as yaml, the sound as yaml, WAVs
and sequences, the rest inflated or as stored), `rom/` what isn't an asset
(the code below 0x120000 and the overlay archives, as the ROM has them),
pack.yaml the list of it.  Everything in it comes from your ROM: don't
share it.

It needs PyYAML and pypng (the venv `make setup` makes: .env), and runs
itself again under .env's Python if they are missing.  With
build/tools/libhudson_lzss.so (make builds it; this script builds it if a
C compiler is there) the extract's recompression check takes seconds.
"""
import argparse
import hashlib
import os
import shutil
import subprocess
import sys
import tempfile
import zipfile
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
VENV_PY = ROOT / ".env" / "bin" / "python3"
FORMAT = 1
ASSET_BANK = 0x18

README = """\
A Bomberman 64 resource pack ({version}), made from your ROM by port/make_pack.py.

Everything here comes from the ROM: keep it to yourself.

  bank18/     the asset archive, an entry a file (or a few):
              NNN.img.yaml and NNN.png / NNN.F.png   a picture (indexed PNGs for CI4/CI8)
              NNN.mdl.yaml and NNN.tex_XXXX.png      a model and its textures
              NNN.map.yaml                           a stage map: a grid of characters per layer
              NNN.tbl.yaml                           a stored table's records (220, 221, 267)
              NNN.snd.yaml and NNN.snd/              the sound: instruments, sounds, WAVs, MIDI files, scripts
              NNN.fnt.yaml, NNN.png and NNN.pal.png  a text font: its glyph sheet (indexed, 0-15) and palettes
              NNN.bin                                an entry the tools don't convert, inflated
              NNN.raw                                a stored entry the tools don't convert
              archive.yaml                           the entries in order
  rom/        the code and the overlay archives, as the ROM has them (not editable)
  pack.yaml   what goes where in the ROM

Edit a file, zip the folder again (or point Fuse64 at the folder), and play it:
    fuse64 --pack mypack.zip
A CI4/CI8 PNG stays indexed (its palette is the picture's).  A WAV stays
16-bit mono; an edited one is encoded again with the wave's own book.  A
sequence is a MIDI file (its tracks the channels; loops are the meta events
FF 2E and FF 2D); the voice scripts (033.snd/scripts.txt) are text.  Beside a PNG,
NAME.hd.png (any PNG, 2, 3, 4... times as wide and high) is drawn instead by
the OpenGL renderer (gl-fast).  docs/ASSETS.md ("The pack") in the source has
the details.
"""


def rom_z64(data):
    magic = data[:4]
    if magic == b"\x37\x80\x40\x12":
        b = bytearray(data)
        b[0::2], b[1::2] = data[1::2], data[0::2]
        return bytes(b)
    if magic == b"\x40\x12\x37\x80":
        b = bytearray(data)
        for k in range(4):
            b[k::4] = data[3 - k::4]
        return bytes(b)
    if magic != b"\x80\x37\x12\x40":
        sys.exit("make_pack.py: that isn't an N64 ROM")
    return data


def versions():
    """{sha1: version} from bm64.<v>.sha1"""
    out = {}
    for v in ("us", "eu", "jp"):
        p = ROOT / f"bm64.{v}.sha1"
        if p.exists():
            out[p.read_text().split()[0]] = v
    return out


def lzss_lib():
    """build/tools/libhudson_lzss.so, built if it isn't there (the Python
    encoder alone takes minutes for the extract's check)"""
    lib = ROOT / "build" / "tools" / "libhudson_lzss.so"
    if lib.exists() or os.environ.get("HUDSON_LZSS_LIB"):
        return
    cc = shutil.which(os.environ.get("CC", "cc")) or shutil.which("clang") or shutil.which("gcc")
    if not cc:
        return
    lib.parent.mkdir(parents=True, exist_ok=True)
    subprocess.run([cc, "-O2", "-shared", "-fPIC", "-o", str(lib),
                    str(ROOT / "tools" / "src" / "hudson_lzss.c")], check=False)


def make_tree(rom, version, out):
    """the editable tree of `rom` in `out`"""
    sys.path.insert(0, str(ROOT / "tools"))
    import assets
    import layout
    out.mkdir(parents=True, exist_ok=True)
    (out / "rom").mkdir(exist_ok=True)
    pieces = [f"- {{at: 0x0, file: rom/head.bin}}"]
    crcs = []
    (out / "rom" / "head.bin").write_bytes(rom[:layout.FIRST_BANK])
    pos = layout.FIRST_BANK
    for num, base, slot_end in assets.banks(rom):
        if base != pos:
            sys.exit(f"make_pack.py: bank{num:02X} at 0x{base:X}, the one before ends at 0x{pos:X}")
        if num == ASSET_BANK:
            d = out / f"bank{num:02X}"
            assets.extract_bank(rom, num, base, slot_end, d)
            if assets.build_bank(d) != rom[base:slot_end]:
                sys.exit(f"make_pack.py: bank{num:02X} doesn't rebuild to the ROM's bytes")
            pieces.append(f"- {{at: 0x{base:X}, bank: bank{num:02X}}}")
            # each entry's CRC as the ROM has it: the port names the edited ones
            ents = [zlib.crc32(rom[a:a + n]) for a, n in layout.archive_entries(rom, base)[0]]
            rows = [", ".join(f"0x{c:08X}" for c in ents[i:i + 8]) for i in range(0, len(ents), 8)]
            crcs.append(f"  bank{num:02X}: [" + ",\n    ".join(rows) + "]")
        else:
            fn = f"rom/bank{num:02X}.bin"
            (out / fn).write_bytes(rom[base:slot_end])
            pieces.append(f"- {{at: 0x{base:X}, file: {fn}}}")
        pos = slot_end
    if pos != len(rom):
        sys.exit(f"make_pack.py: the banks end at 0x{pos:X}, the ROM at 0x{len(rom):X}")
    (out / "pack.yaml").write_text(
        "# a Bomberman 64 resource pack: the ROM's assets as editable files\n"
        "# (docs/ASSETS.md, \"The pack\"; made by port/make_pack.py)\n"
        f"format: {FORMAT}\n"
        f"version: {version}\n"
        f"rom_sha1: {hashlib.sha1(rom).hexdigest()}   # the ROM it was made from\n"
        f"rom_size: 0x{len(rom):X}\n"
        "# the ROM in order: a file as the ROM has it, or an archive built from its directory\n"
        "rom:\n" + "\n".join(pieces) + "\n"
        "# each archive entry's CRC-32 as the ROM has it (the port says which entries an edit changed)\n"
        "crc32:\n" + "\n".join(crcs) + "\n")
    (out / "README.txt").write_text(README.format(version=version))


def zip_tree(tree, path):
    """a zip of the tree, the same bytes every time (sorted, fixed dates)"""
    names = sorted(str(p.relative_to(tree)).replace(os.sep, "/") for p in tree.rglob("*") if p.is_file())
    with zipfile.ZipFile(path, "w") as z:
        for n in names:
            info = zipfile.ZipInfo(n, date_time=(1997, 9, 26, 0, 0, 0))
            info.external_attr = 0o644 << 16
            stored = n.endswith(".png")         # (PNGs don't deflate further)
            info.compress_type = zipfile.ZIP_STORED if stored else zipfile.ZIP_DEFLATED
            z.writestr(info, (tree / n).read_bytes(), compresslevel=None if stored else 9)
    return len(names)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("rom")
    ap.add_argument("-o", "--out", help="the zip (default fuse64-<version>-pack.zip)")
    ap.add_argument("--dir", help="write the unpacked tree here instead of a zip")
    args = ap.parse_args()
    try:
        import png  # noqa: F401
        import yaml  # noqa: F401
    except ImportError:
        if VENV_PY.exists() and not os.environ.get("MAKE_PACK_VENV"):
            os.environ["MAKE_PACK_VENV"] = "1"
            os.execv(str(VENV_PY), [str(VENV_PY), __file__] + sys.argv[1:])
        sys.exit("make_pack.py: needs PyYAML and pypng (the venv `make setup` makes: .env)")
    rom = rom_z64(Path(args.rom).read_bytes())
    version = versions().get(hashlib.sha1(rom).hexdigest())
    if not version:
        sys.exit("make_pack.py: not a Bomberman 64 ROM this project knows (us, eu, jp)")
    lzss_lib()
    if args.dir:
        out = Path(args.dir)
        if out.exists() and any(out.iterdir()):
            sys.exit(f"make_pack.py: {out} isn't empty")
        make_tree(rom, version, out)
        print(f"make_pack.py: {version}'s pack in {out}/")
        return
    zpath = Path(args.out or f"fuse64-{version}-pack.zip")
    with tempfile.TemporaryDirectory() as td:
        tree = Path(td) / "pack"
        make_tree(rom, version, tree)
        n = zip_tree(tree, zpath)
    print(f"make_pack.py: {version}'s pack, {n} files, {zpath.stat().st_size // 1024} KB: {zpath}")


if __name__ == "__main__":
    main()
