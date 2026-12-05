#!/usr/bin/env python3
"""pack.c's builder against the Python tools (docs/PORT.md, "Resource packs").

  pack_check.py PACK [--rom ROM] [--keep DIR]

Compiles port/host/pack*.c alone for the pack's version (with
port/tools/pack_build.c as its main: no port build needed, so eu and jp
are checked too) and checks:

1. the image it makes from PACK (port/make_pack.py's, a zip or its tree) is
   the ROM byte for byte (pack.yaml's sha1, and --rom's bytes if given);
2. from a copy of PACK with edits of every kind the pack converts (EDITS
   below: a picture's palette, a stage map's cells, a legend line and a
   layer grown, the three stored tables' fields and records, waves replaced
   by other PCM in both sound entries, one with a loop, one re-encoded from
   its own samples, one made raw16, every sequence's MIDI file without
   its bm64 chunk and one transposed, the voice scripts' text an
   instruction longer and a value changed, a glyph of each font, a
   palette row more in font 72), the asset archive is
   tools/assets.py's build_bank of the same files, byte for byte, and
   every edited entry is changed.

Needs PyYAML and pypng (as make_pack.py does) and a C compiler (CC, else
cc).  --keep DIR keeps the edited tree and both images.
"""
import argparse
import hashlib
import math
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import wave
import zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
PORT = HERE.parent
ROOT = PORT.parent
sys.path.insert(0, str(ROOT / "tools"))

HOST_C = ["pack.c", "pack_yaml.c", "pack_zip.c", "pack_lzss.c", "pack_stb.c"]


def build_tool(version, out):
    cc = os.environ.get("CC", "cc")
    src = [str(HERE / "pack_build.c")] + [str(PORT / "host" / f) for f in HOST_C]
    out.parent.mkdir(parents=True, exist_ok=True)
    subprocess.run([cc, "-O2", "-I", str(PORT / "include"), f"-DVERSION_{version.upper()}",
                    "-o", str(out)] + src + ["-lm"], check=True)


def run_tool(tool, pack, img):
    r = subprocess.run([str(tool), str(pack), str(img)], capture_output=True, text=True, timeout=600)
    if r.returncode:
        sys.exit(f"pack_check: pack.c failed on {pack}:\n{r.stderr}")
    return Path(img).read_bytes(), r.stderr


def pack_info(tree):
    """(version, sha1, bank18's ROM range) from pack.yaml"""
    import yaml
    y = yaml.safe_load((tree / "pack.yaml").read_text())
    rom = y["rom"]
    for i, p in enumerate(rom):
        if p.get("bank") == "bank18":
            end = rom[i + 1]["at"] if i + 1 < len(rom) else y["rom_size"]
            return y["version"], y["rom_sha1"], (p["at"], end)
    sys.exit("pack_check: no bank18 in pack.yaml")


# ---- the edits ---------------------------------------------------------------

def sub1(path, old, new, count=1):
    """replace the first `count` matches of the regex `old` in a file"""
    t = path.read_text()
    t2, n = re.subn(old, new, t, count=count, flags=re.M)
    if n != count:
        sys.exit(f"pack_check: {path.name}: {old!r} not found")
    path.write_text(t2)


def plain_wav(path, pcm, rate=22050):
    """a 16-bit mono WAV without the bm64 chunk: an edited wave"""
    with wave.open(str(path), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(struct.pack(f"<{len(pcm)}h", *pcm))


def sine(n, period, amp=12000):
    return [int(amp * math.sin(2 * math.pi * i / period)) for i in range(n)]


def wave_entries(text):
    """[(index, file, has loop, has state, the entry's text span)] of a
    snd.yaml's waves list"""
    out = []
    m = re.search(r"^ *waves:.*$", text, flags=re.M)
    for e in re.finditer(r"^( *)- file: (\S+)  # (\d+)\n((?:\1  \S.*\n)*)", text[m.end():], flags=re.M):
        body = e.group(4)
        out.append((int(e.group(3)), e.group(2), "loop:" in body, "state:" in body,
                    (m.end() + e.start(), m.end() + e.end())))
    return out


def samples(path):
    import assetlib.bm64sound as snd
    return snd.read_wav(path)[0]


def edit(tree):
    """the edits (each a description and the entry numbers it changes)"""
    b = tree / "bank18"
    done = []
    # a picture: entry 37's palette made magenta (test.py pack's edit)
    import test as port_test
    port_test.paint_png(str(b / "037.png"))
    done.append(("picture 37: its palette painted", [37]))
    # a stage map: a cell, a legend line used, the first layer 8 rows longer
    m = b / "544.map.yaml"
    sub1(m, r"^legend:.*\n", lambda g: g.group(0) + "  'X': 0x0031  # added\n")
    t = m.read_text()
    g = t.index("  grid: |\n") + len("  grid: |\n")
    rows = []
    p = g
    while t.startswith("    ", p):
        q = t.index("\n", p) + 1
        rows.append(t[p:q])
        p = q
    rows[9] = "    " + rows[9][4:].replace(".", "X", 3)
    rows += rows[-8:]
    m.write_text(t[:g] + "".join(rows) + t[p:])
    done.append(("map 544: three cells, a legend line, its first layer a block row longer", [544]))
    # a map whose cells only change: a grid's first cell another of its legend's
    m = b / "307.map.yaml"
    t = m.read_text()
    chars = re.findall(r"^  '(.)': ", t, flags=re.M)
    g = t.index("  grid: |\n") + len("  grid: |\n") + 4
    t = t[:g] + next(c for c in chars if c != t[g]) + t[g + 1:]
    m.write_text(t)
    done.append(("map 307: a cell", [307]))
    # the stored tables
    sub1(b / "221.tbl.yaml", r"unk2C: 140", "unk2C: -300")
    sub1(b / "221.tbl.yaml", r"unk24: 0x00000047", "unk24: 0x12345678")
    done.append(("table 221: two fields", [221]))
    sub1(b / "220.tbl.yaml", r"mode0: \[\]", "mode0: [[1, 2, 3, 4]]\n  mode1: []")
    sub1(b / "220.tbl.yaml", r"\{row: 1, mode1: \[80, 0, 0\]", "{row: 2, mode1: [81, 0, 0]")
    done.append(("table 220: an item and an empty mode1 more, a row changed", [220]))
    t = (b / "267.tbl.yaml").read_text().splitlines(True)
    last = max(i for i, l in enumerate(t) if l.startswith("- {unk0"))
    (b / "267.tbl.yaml").write_text("".join(t[:last] + t[last + 1:]))
    sub1(b / "267.tbl.yaml", r"pos: \[(-?\d+),", r"pos: [-1234,")
    done.append(("table 267: a record less, a position", [267]))
    # sound: S2, a looped wave (no state in the yaml) replaced by a sine
    s2 = b / "032.snd.yaml"
    ws = wave_entries(s2.read_text())
    k, f, _, _, _ = min((w for w in ws if w[2] and not w[3]),
                        key=lambda w: (b / w[1]).stat().st_size)
    n = len(samples(b / f))
    plain_wav(b / f, sine(n, 37.3))
    done.append((f"032 (S2): wave {k} ({n} samples, a loop) a sine", [32]))
    # T2: a wave a sine of another length, one re-encoded from its own
    # samples, one made raw16 and shortened
    t2 = b / "033.snd.yaml"
    text = t2.read_text()
    ws = sorted(wave_entries(text), key=lambda w: (b / w[1]).stat().st_size)
    plain = [w for w in ws if not w[2]]
    k1, f1 = plain[0][0], plain[0][1]
    n1 = len(samples(b / f1))
    plain_wav(b / f1, sine(n1 * 3 // 2 + 5, 11.1, 9000))
    loop = [w for w in ws if w[2] and not w[3]][0]
    k2, f2 = loop[0], loop[1]
    plain_wav(b / f2, samples(b / f2))
    k3, f3, span = plain[1][0], plain[1][1], plain[1][4]
    pcm3 = samples(b / f3)
    plain_wav(b / f3, [v // 2 for v in pcm3[:len(pcm3) // 2]])
    entry = text[span[0]:span[1]]
    entry = re.sub(r"^( *)book: .*$", r"\1type: raw16", entry, count=1, flags=re.M)
    t2.write_text(text[:span[0]] + entry + text[span[1]:])
    done.append((f"033 (T2): wave {k1} a longer sine, wave {k2} (a loop) re-encoded "
                 f"from its samples, wave {k3} raw16 and half as long", [33]))
    # S2's sequences: every MIDI file saved again without its bm64 chunk
    # (each written from its events as a compact sequence), one transposed
    import test_assets
    mids = sorted((b / "032.snd").glob("seq_*.mid"))
    for f in mids:
        f.write_bytes(test_assets.midi_strip(f.read_bytes()))
    mids[1].write_bytes(test_assets.midi_transpose(mids[1].read_bytes(), 2))
    done.append((f"032 (S2): the {len(mids)} sequences from their MIDI events, "
                 f"{mids[1].stem} two semitones up", [32]))
    # T2's scripts: an instruction more in script 1 (what follows moves), a value
    sc = b / "033.snd/scripts.txt"
    sub1(sc, r"^script 1:\n", "script 1:\n    pitch 100 wait 2\n")
    sub1(sc, r"^    vol 100$", "    vol 90")
    done.append(("033 (T2): scripts: script 1 an instruction more, a volume", [33]))
    # the fonts: 71's `E` (0x1E) a pattern that isn't the same upside down,
    # 72's palettes a row more (the glyphs' offset moves) and its `e` the same
    import png
    for num, c in ((71, 0x1E), (72, 0x1E)):
        f = b / f"{num:03d}.png"
        fy = (b / f"{num:03d}.fnt.yaml").read_text()
        w = int(re.search(r"^w: (\d+)", fy, flags=re.M).group(1))
        h = int(re.search(r"^h: (\d+)", fy, flags=re.M).group(1))
        pw, ph, rows, info = png.Reader(filename=str(f)).read()
        rows = [list(r) for r in rows]
        x0, y0 = (c % 16) * w, (c // 16) * h
        for y in range(h):
            for x in range(w):
                rows[y0 + y][x0 + x] = (x + 2 * y) % 16 if y < h // 3 else ((x ^ y) & 1) * 15
        with open(f, "wb") as fh:
            png.Writer(pw, ph, palette=info["palette"], bitdepth=4).write(fh, rows)
    pal = b / "072.pal.png"
    _, _, rows, _ = png.Reader(filename=str(pal)).asRGBA8()
    rows = [list(r) for r in rows]
    rows.append([v for i in range(16) for v in (i * 16, 255 - i * 16, 0x5A, 255 if i else 0)])
    with open(pal, "wb") as fh:
        png.Writer(16, len(rows), greyscale=False, alpha=True, bitdepth=8).write(fh, rows)
    sub1(b / "072.fnt.yaml", r"^palettes: (\d+)", lambda g: f"palettes: {int(g.group(1)) + 1}")
    done.append(("font 71: a glyph's pixels; font 72: a glyph and a palette row more", [71, 72]))
    return done


def entries(bank):
    """(offset, size) of an archive's entries"""
    out = []
    p = 8
    while True:
        off, size = struct.unpack_from(">II", bank, p)
        if off == 0xFFFFFFFF:
            return out
        out.append((0x2008 + off, size))
        p += 8


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("pack")
    ap.add_argument("--rom", help="the ROM the pack was made from (checked byte for byte)")
    ap.add_argument("--keep", help="keep the edited tree and both images here")
    a = ap.parse_args()
    try:
        import png  # noqa: F401
        import yaml  # noqa: F401
    except ImportError:
        sys.exit("pack_check: needs PyYAML and pypng (make_pack.py's)")
    import assets
    tmp = Path(a.keep) if a.keep else Path(tempfile.mkdtemp(prefix="pack-check-"))
    tmp.mkdir(parents=True, exist_ok=True)
    fails = 0
    try:
        tree = tmp / "edited"
        if tree.exists():
            shutil.rmtree(tree)
        if os.path.isdir(a.pack):
            shutil.copytree(a.pack, tree)
        else:
            zipfile.ZipFile(a.pack).extractall(tree)
        version, sha, (lo, hi) = pack_info(tree)
        tool = ROOT / "build" / "tools" / f"pack_build_{version}"
        build_tool(version, tool)
        img, _ = run_tool(tool, a.pack, tmp / "pack.z64")
        ok = hashlib.sha1(img).hexdigest() == sha
        if a.rom:
            ok &= img == Path(a.rom).read_bytes()
        print(f"{version}: the image from the pack is {'the ROM, byte for byte' if ok else 'NOT the ROM'}")
        fails += not ok
        base = entries(img[lo:hi])
        sys.path.insert(0, str(HERE))
        done = edit(tree)
        img2, log = run_tool(tool, tree, tmp / "edited.z64")
        want = assets.build_bank(tree / "bank18")
        got = img2[lo:hi]
        same = got == want
        print(f"{version}: the edited pack's archive is build_bank's: {'yes' if same else 'NO'}")
        fails += not same
        if not same:
            ge, we = entries(got), entries(want)
            for i, (x, y) in enumerate(zip(ge, we)):
                if got[x[0]:x[0] + x[1]] != want[y[0]:y[0] + y[1]]:
                    print(f"  entry {i} differs ({x[1]} bytes against {y[1]})")
        old = img[lo:hi]
        new = entries(got)
        for what, nums in done:
            changed = all(old[base[i][0]:base[i][0] + base[i][1]] != got[new[i][0]:new[i][0] + new[i][1]]
                          for i in nums)
            print(f"  {what}: {'changed' if changed else 'NOT CHANGED'}")
            fails += not changed
        rest = [i for i in range(len(base)) if i not in {n for _, ns in done for n in ns}
                and old[base[i][0]:base[i][0] + base[i][1]] != got[new[i][0]:new[i][0] + new[i][1]]]
        print(f"  the other {len(base) - sum(len(n) for _, n in done)} entries: "
              f"{'the same' if not rest else 'CHANGED: %s' % rest[:10]}")
        fails += bool(rest)
    finally:
        if not a.keep:
            shutil.rmtree(tmp, ignore_errors=True)
    sys.exit(1 if fails else 0)


if __name__ == "__main__":
    main()
