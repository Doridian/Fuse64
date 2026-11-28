#!/usr/bin/env python3
"""main_code's microcode for the port (docs/PORT.md, "The data still asm"):
the only data the game's C names that isn't C.

  asm2c.py [--snapshot DIR] OUT.c

All of the game's data is C; what is left is main_code's RSP microcode,
src/ucode/*.s (rspboot, F3DEX.NoN's text and data, aspMain's text and
data), each part one label before an .incbin of the ROM's bytes
(assets/ucode/, placed by bm64.<v>.yaml: ucode_parts()).  OUT.c defines
each label as an array of bytes of its size, an ordinary global, zero in
the executable: the bytes are the ROM's (docs/PORT.md, "The ROM's data").
OUT's _fill.c says where each one's bytes come from in the code image
(port_asmfill, which host_rom_fill, port/host/romfill.c, copies from the
player's ROM at startup), with an FNV-1a checksum of those bytes, and
lists the arrays for port/src/memory.c (port_asm_objs: each one's place,
size and N64 address).  OUT's _snapshot.json is what this reads, without
the ROM's bytes (the labels, their places and sizes; port/tools/
snapshot.py keeps it in port/snapshot/<v>/asm_data.json); --snapshot DIR
reads that instead of the extract (the ROM-free build: docs/PORT.md, "The
snapshot"), the same C out.

The name is the generator's from when main_code's data was still asm
(asm/data), which it laid out as typed C; that data is all C now.
"""
import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

# the fill's kinds (port/host/romfill.c): (code, the image's bytes per
# datum); the microcode is bytes
FILL_KINDS = {"B": (0, 1)}


def ucode_parts():
    """main_code's microcode (tools/layout.py's UCODE): [(file, labels,
    section)], one file per part, `ucode/<object>.<part>.s` with its one
    label [name, vram, rom, items], items one (offset, "B", 1, None) per
    byte.  Each part is a splat `textbin` or `rodatabin` subsegment of
    bm64.<v>.yaml (its place in the image), its label the one before the
    .incbin of assets/ucode/<object>.<part>.bin in src/ucode/<object>.s."""
    # (the config's lines as tools/layout.py writes them: no YAML parser
    # needed)
    version = open(".version").read().strip()
    cfg = open("bm64.%s.yaml" % version).read()
    m = re.search(r"^  - name: main_code\b.*\n    type: code\n    start: (0x[0-9A-F]+)\n    vram: (0x[0-9A-F]+)",
                  cfg, re.M)
    if not m:
        sys.exit("asm2c.py: no main_code in bm64.%s.yaml" % version)
    main = {"start": int(m.group(1), 16), "vram": int(m.group(2), 16)}
    starts = {}
    for m in re.finditer(r"\{start: (0x[0-9A-F]+), type: (textbin|rodatabin), name: ([\w/]+)", cfg):
        starts[(m.group(3), m.group(2))] = int(m.group(1), 16)
    if not starts:
        sys.exit("asm2c.py: no microcode in bm64.%s.yaml" % version)
    out = []
    for (name, part), rom in sorted(starts.items(), key=lambda x: x[1]):
        src = open(os.path.join("src", name + ".s")).read()
        binf = "assets/%s.%s.bin" % (name, part)
        m = re.search(r"^(\w+):\s*\n\s*\.incbin\s+\"%s\"" % re.escape(binf), src, re.M)
        if not m:
            sys.exit("asm2c.py: src/%s.s has no label for %s" % (name, binf))
        size = os.path.getsize(binf)
        vram = main["vram"] + rom - main["start"]
        items = [(o_, "B", 1, None) for o_ in range(size)]
        out.append(("%s.%s.s" % (name, part), [[m.group(1), vram, rom, items]],
                    "text" if part == "textbin" else "rodata"))
    return out


def snapshot_json(parsed, img):
    """What the C is made from, without the ROM's bytes: each label's
    bytes as runs ([offset, "B", 1, count]).  (The format is the one from
    when asm/data was read: a list of files, each a list of labels, and
    each label's last field 1, "all its numeric words 0", which nothing
    reads any more.)"""
    files = []
    for f, labels, sect in parsed:
        ls = []
        for name, vram, rom, items in labels:
            rle = []
            for o_, k, s, a in items:
                last = rle[-1] if rle else None
                if last and last[1] == k and last[2] == s and last[0] + last[2] * last[3] == o_:
                    last[3] += 1
                else:
                    rle.append([o_, k, s, 1])
            ls.append([name, vram, rom, rle, 1])
        files.append([f, sect, ls])
    return {"image_size": len(img), "files": files}


def load_snapshot(path):
    snap = json.load(open(path))
    parsed = []
    for f, sect, ls in snap["files"]:
        labels = []
        for name, vram, rom, rle, _ in ls:
            items = []
            for o_, k, s, c in rle:
                if k not in FILL_KINDS:
                    sys.exit("asm2c.py: %s's %s has a datum of kind %s (only the microcode's bytes are left)"
                             % (path, name, k))
                items += [(o_ + s * i, k, s, None) for i in range(c)]
            labels.append([name, vram, rom, items])
        parsed.append((f, labels, sect))
    return parsed, snap


def main():
    args = sys.argv[1:]
    snapdir = None
    if "--snapshot" in args:
        i = args.index("--snapshot")
        snapdir = os.path.abspath(args[i + 1])
        del args[i:i + 2]
    if len(args) != 1:
        sys.exit(__doc__.split("\n\n")[1])
    out = os.path.abspath(args[0])
    os.chdir(ROOT)
    if snapdir:
        parsed, snap = load_snapshot(os.path.join(snapdir, "asm_data.json"))
        img = None
        image_size = snap["image_size"]
    else:
        parsed, snap = ucode_parts(), None
        img = open("assets/code.bin", "rb").read()
        image_size = len(img)
    o = ["/* Generated by port/tools/asm2c.py: main_code's microcode (docs/PORT.md, \"The data still asm\"),",
         "   its bytes the ROM's (gen/asm_data_fill.c). */",
         "#include <stdint.h>", ""]
    fills, objtab = [], []
    # (the fill's runs in the order of their files' names, as the checksum
    # has always taken them: the snapshot keeps it)
    for f, labels, sect in sorted(parsed, key=lambda p: p[0]):
        for name, vram, rom, items in labels:
            size = max(o_ + s for o_, k, s, a in items)
            o.append("/* %s */" % f)
            o.append("uint8_t %s[0x%X] __attribute__((aligned(16)));" % (name, size))
            objtab.append((vram, "    { %s, 0x%X, 0x%X, 0xFFFFFFFF }," % (name, size, vram)))
            run = None
            for o_, k, s, a in items:
                if run and run[3] == k and run[1] + run[4] * s == o_ and run[2] + run[4] * s == rom + o_:
                    run[4] += 1
                else:
                    run = [name, o_, rom + o_, k, 1]
                    fills.append(run)
    tmp = out + ".tmp"
    open(tmp, "w").write("\n".join(o) + "\n")
    os.replace(tmp, out)
    write_fill(out[:-2] + "_fill.c", fills, image_size, img, snap, [t for _, t in sorted(objtab)])
    if not snapdir:
        js = snapshot_json(parsed, img)
        open(out[:-2] + "_snapshot.json", "w").write(json.dumps(js, separators=(",", ":")) + "\n")


def write_fill(path, ents, image_size, img, snap, objtab):
    """port_asmfill: the runs of the ROM's bytes, and the FNV-1a of the
    image's bytes they read (the snapshot's, without the image; the same
    for both pointer sizes, which the snapshot has a field each for);
    port_asm_objs: the arrays (OBJTAB's lines)."""
    if img is not None:
        sumv = 0xCBF29CE484222325
        for base, h, src, kind, count in ents:
            for b in img[src:src + count * FILL_KINDS[kind][1]]:
                sumv = ((sumv ^ b) * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    else:
        sums = set(snap["sums"].values())
        if len(sums) != 1:
            sys.exit("asm2c.py: the snapshot's checksums differ (port/tools/snapshot.py)")
        sumv = int(sums.pop(), 16)
    o = ["/* Generated by port/tools/asm2c.py: where the microcode's bytes come from in the code image",
         "   (docs/PORT.md, \"The ROM's data\"; port/host/romfill.c copies them). */",
         "#include <stdint.h>", "",
         "struct PortAsmFill { uint8_t *dst; uint32_t src, count, kind; };"]
    o += ["extern uint8_t %s[];" % b for b in sorted({e[0] for e in ents})]
    # (the arrays, for port/src/memory.c: outside the N64 layout's image)
    o.append("typedef struct { uint8_t *p; uint32_t size, n64, img; } PortObj;")
    o.append("const PortObj port_asm_objs[] = {")
    o += list(objtab)
    o.append("};")
    o.append("const unsigned port_asm_nobjs = %d;" % len(objtab))
    o.append("const struct PortAsmFill port_asmfill[] = {")
    o += ["    {%s + 0x%X, 0x%X, %d, %d}," % (base, h, src, count, FILL_KINDS[kind][0])
          for base, h, src, kind, count in ents]
    o += ["};",
          "const uint32_t port_asmfill_count = %d;" % len(ents),
          "const uint32_t port_asmfill_image_size = 0x%X;" % image_size,
          "const uint64_t port_asmfill_sum = 0x%016XULL;" % sumv, ""]
    tmp = path + ".tmp"
    open(tmp, "w").write("\n".join(o))
    os.replace(tmp, path)


if __name__ == "__main__":
    main()
