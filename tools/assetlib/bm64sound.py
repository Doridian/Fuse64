"""The sound entries of asset bank 0x18 (32 "S2" and 33 "T2"), as yaml, WAVs
and sequences.

Both are stored (not LZSS): the sound init func_8026C77C (src/86680.c)
opens them, takes their ROM addresses and hands them to Hudson's sound
manager (src/80580.c), which DMAs what it needs from the ROM itself.
Every offset below is from the start of the entry; all values are
big-endian.

Entry 32, "S2", the music (func_802690DC's file, read by func_8026A164,
the setup, and func_802691A0, a sequence and its bank):

    s16 'S2', s16 count                       SeqFile
    count x {u32 offset, s32 len}             SeqData: the sequences
    count x {u8 bank, s8 vol, u16 pad,        SeqInfo: per sequence the bank
             u32 bankRom, u32 bankLen,        (bankArray index) of the
             u32 table}                       ALBankFile at bankRom, its
                                              length and its .tbl; vol is
                                              the sequence's volume
    0xFF up to a multiple of 16
    the ALBankFile (libultra's .ctl, "B1")    every SeqInfo points at it
    its .tbl: the wave data                   ALWaveTable.base is from here
    the sequences                             libaudio's compact sequences
                                              (ALCSeq: 16 track offsets, the
                                              division, the compressed MIDI)

The .ctl is laid out the way libultra's instrument compiler (ic) writes
one: the header, then per instrument in the order of its source (by
offset: that includes one no bank points at, us's instrument 0), its
sounds not yet written in the order of theirs, each its keymap, its
envelope (the first time), the wave's book, loop and ALWaveTable (the
first time the wave is used) and the ALSound, then the instrument; the
ALBank records last.  Every record is 8-aligned with zeros.  The .tbl
holds the waves in the order of their offsets, each 8-aligned.

Entry 33, "T2", the sound effects (func_80267730's file, read by
func_80269AFC):

    s16 'T2', s16 count
    count x 8 bytes: the sound table          func_8026706C's SndEntry:
         s8  b0      >= 0: pan (and b1 & 0x7F the volume, 0x7F scaled
                     to 0x7FFF); < 0: (b0 & 0x7F) << 8 | b1 is a script
         u8  b1
         s8  unkE    to SndDef.unkE
         u8  prio    the voice's priority (high nibble) and slot (low)
         s16 sound   & 0x7FFF: the ALSound; the top bit sets SndDef.unkF
         u16 rate    the pitch, in Hz (SndDef.pitch = rate / outputRate)
    0 to 7 zeros: the header is at 4 + 8 * count, plus that modulo 8
    SndHeader (0x1C bytes): s32 count (of ALSounds), s32 rom, s32 len (the
         sounds' block), s32 table, s32 tableLen (the wave data), s32
         scriptRom, s16 unk18, s16 scriptLen (the scripts)
    zeros to 8
    the sounds' block: count ALSounds, then their envelopes and waves
         (libultra's structures; pointers are offsets from the block's
         start, as func_80269A84 relocates them).  After the ALSounds,
         per sound, the first time each is used: its envelope, then the
         wave's loop, book and ALWaveTable; each 8-aligned
    the wave data (ALWaveTable.base is from here), each 8-aligned, the
         block zero-padded to tableLen
    the scripts (func_80268430, func_80267A18): a u32 offset of a u16
         table of the scripts' offsets, and the scripts' bytecode;
         kept as bytes (scripts.bin)
    zeros to 8

The yaml (NNN.snd.yaml, with its files in NNN.snd/):

- S2: `sequences:` one line per sequence in SeqFile order, `{file, bank,
  vol}`; `layout:` the order the sequences are stored in (they are
  stored after one another in that order, 8-aligned; one missing from
  the list goes at the end); `bankfile:` the ALBankFile (`banks`,
  `instruments`, `sounds`, `envelopes`, `waves`, below).
- T2: `table:` a line per SndEntry (`{pan, vol}` or `{script}`, then
  `unkE, prio, sound, unkF, rate`), `sounds`, `envelopes`, `waves`
  (below), `scripts:` the file of the scripts, `unk18`.
- `banks`: `{sampleRate, flags, percussion, instruments}`, instruments by
  index (null for an empty slot); `instruments`: libultra's ALInstrument
  (`volume, pan, priority, flags, trem: [type, rate, depth, delay], vib:
  [...], bendRange, sounds`); `sounds`: ALSound (`envelope, keymap, wave`
  and `pan, volume, flags`), the keymap inline as `[velocityMin,
  velocityMax, keyMin, keyMax, keyBase, detune]`; `envelopes`: `[attack,
  decay, release, attackVolume, decayVolume]`; `waves`: `{file, book:
  {order, coefs}, loop: {start, end, count}}`.  Instruments, sounds and
  envelopes are listed in the order the layout writes them, waves in
  the .tbl's; indices are into the lists.
- A wave is a 16-bit mono WAV of the decoded samples (its rate is only a
  hint for players: the bank's sampleRate or the first T2 entry's rate;
  the game's pitch comes from the yaml).  It also carries the VADPCM
  data it was decoded from (a `bm64` chunk: the data chunk's sha1 and the
  encoded bytes), so an unedited WAV packs back to the same bytes.  An
  edited WAV (its samples no longer match the sha1, or no chunk) is
  encoded with the wave's own book (`encode`: per frame the predictor and
  scale with the least error); its loop's state is then the decoded
  frame that holds the loop's start, as Hudson's encoder writes it (the
  yaml's `state` is there only for loops whose state is not that).
"""
import hashlib
import struct
from pathlib import Path

import yaml

ENTRIES = {32: "S2", 33: "T2"}


def _align(n, a=8):
    return (n + a - 1) & -a


# ---- VADPCM -------------------------------------------------------------

def _tables(coefs, order, npred):
    """Per predictor, the 8 rows of (order + 8) coefficients the decoder
    takes inner products with (libultra's vadpcm codebook expansion)."""
    out = []
    for p in range(npred):
        t = [[0] * (order + 8) for _ in range(8)]
        for j in range(order):
            for k in range(8):
                t[k][j] = coefs[(p * order + j) * 8 + k]
        for k in range(1, 8):
            t[k][order] = t[k - 1][order - 1]
        t[0][order] = 2048
        for k in range(1, 8):
            for j in range(k, 8):
                t[j][k + order] = t[j - k][order]
        out.append(t)
    return out


def _clamp(v):
    return -32768 if v < -32768 else 32767 if v > 32767 else v


def decode(data, book):
    """The samples of VADPCM `data` (9-byte frames of 16 samples; a byte
    left over is ignored)."""
    order = book["order"]
    tb = _tables(book["coefs"], order, len(book["coefs"]) // (8 * order))
    state = [0] * 16
    out = []
    for f in range(0, len(data) - 8, 9):
        h = data[f]
        scale = 1 << (h >> 4)
        t = tb[h & 15]
        ix = []
        for b in data[f + 1:f + 9]:
            hi, lo = b >> 4, b & 15
            ix.append((hi - 16 if hi > 7 else hi) * scale)
            ix.append((lo - 16 if lo > 7 else lo) * scale)
        for j in (0, 8):
            vec = state[16 - order:16] if j == 0 else state[8 - order:8]
            vec = vec + ix[j:j + 8]
            for i in range(8):
                row = t[i]
                acc = 0
                for m in range(order + i):
                    acc += row[m] * vec[m]
                state[j + i] = _clamp((acc >> 11) + ix[j + i])
        out.extend(state)
    return out


def encode(pcm, book):
    """VADPCM of `pcm` with `book`: each frame takes the predictor and the
    scale whose decoded samples are nearest to it.  Padded with zero
    samples to a frame, and with a zero byte to an even length."""
    order = book["order"]
    tb = _tables(book["coefs"], order, len(book["coefs"]) // (8 * order))
    pcm = list(pcm) + [0] * (-len(pcm) % 16)
    state = [0] * 16
    out = bytearray()
    for f in range(0, len(pcm), 16):
        x = pcm[f:f + 16]
        best = None
        for p, t in enumerate(tb):
            for e in range(13):
                scale = 1 << e
                st = list(state)
                nib = []
                err = 0
                for j in (0, 8):
                    vec = st[16 - order:16] if j == 0 else st[8 - order:8]
                    for i in range(8):
                        row = t[i]
                        acc = 0
                        for m in range(order + i):
                            acc += row[m] * vec[m]
                        pred = acc >> 11
                        n = round((x[j + i] - pred) / scale)
                        n = -8 if n < -8 else 7 if n > 7 else n
                        v = _clamp(pred + n * scale)
                        vec.append(n * scale)
                        st[j + i] = v
                        nib.append(n & 15)
                        err += (x[j + i] - v) ** 2
                    if best is not None and err >= best[0]:
                        break
                if best is None or err < best[0]:
                    best = (err, p, e, nib, st)
                if err == 0:
                    break
            if best[0] == 0:
                break
        _, p, e, nib, state = best
        out.append(e << 4 | p)
        out += bytes(nib[i] << 4 | nib[i + 1] for i in range(0, 16, 2))
    if len(out) & 1:
        out.append(0)
    return bytes(out)


def loop_state(pcm, start):
    """The loop state Hudson's encoder writes: the decoded frame that holds
    the loop's start."""
    f = start // 16 * 16
    s = list(pcm[f:f + 16])
    return s + [0] * (16 - len(s))


# ---- WAV ----------------------------------------------------------------

def _pcm_bytes(pcm):
    return struct.pack(f"<{len(pcm)}h", *pcm)


def write_wav(path, rate, pcm, data):
    """A 16-bit mono WAV of `pcm`, with the bytes it came from (`data`)."""
    body = _pcm_bytes(pcm)
    chunk = hashlib.sha1(body).digest() + data
    fmt = struct.pack("<HHIIHH", 1, 1, rate, rate * 2, 2, 16)
    riff = b"WAVE" + b"fmt " + struct.pack("<I", 16) + fmt
    riff += b"data" + struct.pack("<I", len(body)) + body
    riff += b"bm64" + struct.pack("<I", len(chunk)) + chunk + bytes(len(chunk) & 1)
    Path(path).write_bytes(b"RIFF" + struct.pack("<I", len(riff)) + riff)


def read_wav(path):
    """(pcm, the bytes the samples were decoded from, or None if they
    have been changed or are not there)."""
    blob = Path(path).read_bytes()
    if blob[:4] != b"RIFF" or blob[8:12] != b"WAVE":
        raise ValueError(f"{path}: not a WAV file")
    chunks = {}
    p = 12
    while p + 8 <= len(blob):
        cid, n = blob[p:p + 4], struct.unpack_from("<I", blob, p + 4)[0]
        chunks.setdefault(cid, blob[p + 8:p + 8 + n])
        p += 8 + n + (n & 1)
    fmt = chunks.get(b"fmt ")
    if fmt is None or b"data" not in chunks:
        raise ValueError(f"{path}: no fmt or data chunk")
    tag, nch, _, _, _, bits = struct.unpack_from("<HHIIHH", fmt)
    if tag not in (1, 0xFFFE) or nch != 1 or bits != 16:
        raise ValueError(f"{path}: must be 16-bit mono PCM (is format {tag}, "
                         f"{nch} channels, {bits} bits)")
    body = chunks[b"data"]
    body = body[:len(body) & ~1]
    pcm = list(struct.unpack(f"<{len(body) // 2}h", body))
    own = chunks.get(b"bm64")
    if own is not None and len(own) >= 20 and own[:20] == hashlib.sha1(body).digest():
        return pcm, own[20:]
    return pcm, None


# ---- the bank structures (libultra's libaudio.h) ------------------------

def _get_env(c, off):
    a, d, r, av, dv, pad = struct.unpack_from(">iiiBBH", c, off)
    if pad:
        raise ValueError(f"envelope 0x{off:X}: pad 0x{pad:04X}")
    return [a, d, r, av, dv]


def _get_wave(c, off):
    base, ln, typ, flags, pad, loop, book = struct.unpack_from(">iiBBHII", c, off)
    if pad or flags:
        raise ValueError(f"wavetable 0x{off:X}: flags/pad {flags} {pad}")
    w = {"base": base, "len": ln, "type": typ, "_loop": loop, "_book": book}
    if typ == 0:
        order, npred = struct.unpack_from(">ii", c, book)
        w["book"] = {"order": order,
                     "coefs": list(struct.unpack_from(f">{order * npred * 8}h", c, book + 8))}
        if loop:
            s, e, n = struct.unpack_from(">IIi", c, loop)
            w["loop"] = {"start": s, "end": e, "count": n,
                         "state": list(struct.unpack_from(">16h", c, loop + 12))}
    elif typ == 1:
        if book:
            raise ValueError(f"wavetable 0x{off:X}: raw with a second word")
        if loop:
            s, e, n = struct.unpack_from(">IIi", c, loop)
            w["loop"] = {"start": s, "end": e, "count": n}
    else:
        raise ValueError(f"wavetable 0x{off:X}: type {typ}")
    return w


def _get_sound(c, off):
    env, km, wv, pan, vol, flags, pad = struct.unpack_from(">IIIBBBB", c, off)
    if pad:
        raise ValueError(f"sound 0x{off:X}: pad")
    s = {"_env": env, "_wave": wv, "pan": pan, "volume": vol, "flags": flags}
    s["keymap"] = None
    if km:
        k = list(struct.unpack_from(">BBBBBb", c, km))
        if c[km + 6:km + 8] != b"\0\0":
            raise ValueError(f"keymap 0x{km:X}: pad")
        s["keymap"] = k
        s["_km"] = km
    return s


def _book_size(b):
    return 8 + 2 * len(b["coefs"])


def _put_book(b):
    order = b["order"]
    return struct.pack(">ii", order, len(b["coefs"]) // (8 * order)) + \
        struct.pack(f">{len(b['coefs'])}h", *b["coefs"])


def _put_loop(w, state):
    lp = w["loop"]
    out = struct.pack(">IIi", lp["start"], lp["end"], lp["count"])
    if w["type"] == 0:
        out += struct.pack(">16h", *state)
    return out


class _Out:
    """Records placed one after another, 8-aligned."""

    def __init__(self, start=0):
        self.buf = bytearray(start)
        self.fix = []   # (position, key): a pointer filled in at the end

    def place(self, size):
        at = _align(len(self.buf))
        self.buf += bytes(at + size - len(self.buf))
        return at

    def put(self, at, data):
        self.buf[at:at + len(data)] = data


def _waves_data(waves, unused=b""):
    """The wave data block: `unused` (bytes no wave points at), then each
    wave 8-aligned, in order; their bases."""
    tbl = bytearray(unused)
    bases = []
    for w in waves:
        tbl += bytes(_align(len(tbl)) - len(tbl))
        bases.append(len(tbl))
        tbl += w["data"]
    return bytes(tbl), bases


def _wave_rec(w, base, loop_at, book_at):
    if w["type"] == 0:
        return struct.pack(">iiBBHII", base, len(w["data"]), 0, 0, 0, loop_at, book_at)
    return struct.pack(">iiBBHII", base, len(w["data"]), 1, 0, 0, loop_at, 0)


def _sound_rec(s, env_at, km_at, wave_at):
    return struct.pack(">IIIBBBB", env_at, km_at, wave_at, s["pan"], s["volume"], s["flags"], 0)


def _states(waves):
    """Each wave's loop state: the yaml's if it has one, else the decoded
    frame at the loop's start."""
    out = []
    for k, w in enumerate(waves):
        lp = w.get("loop")
        n = len(w["data"]) // 9 * 16 if w["type"] == 0 else len(w["data"]) // 2
        if lp is not None and not lp["start"] <= lp["end"] <= n:
            raise ValueError(f"wave {k}: loop {lp['start']}-{lp['end']} outside its {n} samples")
        if lp is None or w["type"] != 0:
            out.append(None)
        elif lp.get("state") is not None:
            out.append(lp["state"])
        else:
            out.append(loop_state(decode(w["data"], w["book"]), lp["start"]))
    return out


def _check_waves(raw, tbl):
    """Turn the parsed wavetables (keyed by their offset) into the list in
    data order, with their data; the data block must be exactly what
    _waves_data makes of them."""
    order = sorted(raw, key=lambda o: (raw[o]["base"], o))
    waves = []
    for o in order:
        w = raw[o]
        w["data"] = tbl[w["base"]:w["base"] + w["len"]]
        waves.append(w)
    unused = tbl[:waves[0]["base"]] if waves else b""
    built, bases = _waves_data(waves, unused)
    if bases != [w["base"] for w in waves] or built != tbl[:len(built)]:
        raise ValueError("the wave data is not the waves 8-aligned in order")
    if any(tbl[len(built):]):
        raise ValueError("bytes after the wave data")
    index = {o: i for i, o in enumerate(order)}
    for w in waves:
        for k in ("base", "len", "_loop", "_book"):
            w.pop(k)
    return waves, index, unused


# ---- the ALBankFile (.ctl) and its .tbl, in ic's layout -----------------

def _get_inst(c, i):
    f = struct.unpack_from(">12BhH", c, i)
    return {"volume": f[0], "pan": f[1], "priority": f[2], "flags": f[3],
            "trem": list(f[4:8]), "vib": list(f[8:12]), "bendRange": f[12],
            "_sounds": list(struct.unpack_from(f">{f[13]}I", c, i + 16))}


def _orphan(c, lo, spans):
    """An instrument no bank points at, after a gap of the .ctl at `lo`:
    the first 8-aligned place no known record is at that reads as an
    instrument whose sounds are all between `lo` and it (ic writes an
    instrument after its sounds), or None.  The parse checks it by
    packing it all again."""
    starts = {at for at, _ in spans}
    for at in range(lo, len(c) - 15, 8):
        if at in starts:
            continue
        n = struct.unpack_from(">h", c, at + 14)[0]
        if not 0 < n <= 128 or at + 16 + 4 * n > len(c):
            continue
        snd = struct.unpack_from(f">{n}I", c, at + 16)
        if all(lo <= x < at and x % 8 == 0 for x in snd):
            return at
    return None


def parse_ctl(c, tbl):
    """An ALBankFile and its .tbl.  Instruments are in the order ic wrote
    them (by offset; that includes any no bank points at, found in the
    gaps they leave), sounds and envelopes in the order they are first
    written, waves in the .tbl's order."""
    rev, nbanks = struct.unpack_from(">hh", c, 0)
    if rev != 0x4231:
        raise ValueError("not an ALBankFile")
    banks, insts = [], {}
    used = [(0, 4 + 4 * nbanks)]
    for b in struct.unpack_from(f">{nbanks}I", c, 4):
        ninst, flags, pad, rate, perc = struct.unpack_from(">hBBiI", c, b)
        if pad:
            raise ValueError(f"bank 0x{b:X}: pad")
        slots = list(struct.unpack_from(f">{ninst}I", c, b + 12))
        banks.append({"sampleRate": rate, "flags": flags, "_perc": perc, "_slots": slots})
        used.append((b, 12 + 4 * ninst))
        for i in [x for x in slots if x] + ([perc] if perc else []):
            insts.setdefault(i, None)

    def walk(order):
        sounds, envs, rawwaves = {}, {}, {}
        ws, we, spans = [], [], []
        for i in order:
            insts[i] = ins = insts[i] or _get_inst(c, i)
            spans.append((i, 16 + 4 * len(ins["_sounds"])))
            for so in ins["_sounds"]:
                if so in sounds:
                    continue
                sounds[so] = snd = _get_sound(c, so)
                ws.append(so)
                spans.append((so, 16))
                if snd.get("_km"):
                    spans.append((snd["_km"], 6))
                if snd["_env"] not in envs:
                    envs[snd["_env"]] = _get_env(c, snd["_env"])
                    we.append(snd["_env"])
                    spans.append((snd["_env"], 16))
                wo = snd["_wave"]
                if wo not in rawwaves:
                    rawwaves[wo] = w = _get_wave(c, wo)
                    spans.append((wo, 20))
                    if w["_book"]:
                        spans.append((w["_book"], _book_size(w["book"])))
                    if w["_loop"]:
                        spans.append((w["_loop"], 44 if w["type"] == 0 else 12))
        return sounds, envs, rawwaves, ws, we, spans

    while True:
        order = sorted(insts)
        sounds, envs, rawwaves, ws, we, spans = walk(order)
        pos, found = 0, None
        for at, size in sorted(used + spans):
            if at - pos >= 8:
                found = _orphan(c, pos, used + spans)
                if found is None:
                    raise ValueError(f".ctl 0x{pos:X}-0x{at:X}: bytes nothing points at")
                break
            pos = max(pos, at + size)
        if found is None:
            break
        insts[found] = None
    waves, windex, unused = _check_waves(rawwaves, tbl)
    ws, we = sorted(ws), sorted(we)
    iindex = {o: k for k, o in enumerate(order)}
    sindex = {o: k for k, o in enumerate(ws)}
    eindex = {o: k for k, o in enumerate(we)}
    for b in banks:
        b["percussion"] = iindex[b.pop("_perc")] if b["_perc"] else None
        b["instruments"] = [iindex[x] if x else None for x in b.pop("_slots")]
    out_insts = []
    for o in order:
        i = insts[o]
        i["sounds"] = [sindex[x] for x in i.pop("_sounds")]
        out_insts.append(i)
    out_sounds = []
    for o in ws:
        snd = sounds[o]
        snd["envelope"] = eindex[snd.pop("_env")]
        snd["wave"] = windex[snd.pop("_wave")]
        snd.pop("_km", None)
        out_sounds.append(snd)
    t = {"banks": banks, "instruments": out_insts, "sounds": out_sounds,
         "envelopes": [envs[o] for o in we], "waves": waves, "unused": unused}
    _drop_states(t["waves"])
    ctl, _ = pack_ctl(t)
    if ctl != c[:len(ctl)] or any(c[len(ctl):]):
        raise ValueError("the .ctl is not in ic's layout")
    return t


def _drop_states(waves):
    """Leave a loop's state in only where it is not the derived one."""
    for w, st in zip(waves, _states([dict(w, loop=dict(w["loop"], state=None))
                                     if w.get("loop") else w for w in waves])):
        if st is not None and w["loop"]["state"] == st:
            del w["loop"]["state"]


def pack_ctl(t):
    """(.ctl, .tbl) of a bank file."""
    tbl, bases = _waves_data(t["waves"], t.get("unused") or b"")
    states = _states(t["waves"])
    out = _Out()
    nb = len(t["banks"])
    out.place(4 + 4 * nb)
    env_at, snd_at, wave_at, inst_at = {}, {}, {}, {}

    def sound(k):
        s = t["sounds"][k]
        km = 0
        if s.get("keymap") is not None:
            km = out.place(6)
            out.put(km, struct.pack(">BBBBBb", *s["keymap"]))
        e = s["envelope"]
        if e not in env_at:
            env_at[e] = out.place(16)
            out.put(env_at[e], struct.pack(">iiiBBH", *t["envelopes"][e], 0))
        w = s["wave"]
        if w not in wave_at:
            wv = t["waves"][w]
            book = lp = 0
            if wv["type"] == 0:
                book = out.place(_book_size(wv["book"]))
                out.put(book, _put_book(wv["book"]))
            if wv.get("loop"):
                lp = out.place(44 if wv["type"] == 0 else 12)
                out.put(lp, _put_loop(wv, states[w]))
            wave_at[w] = out.place(20)
            out.put(wave_at[w], _wave_rec(wv, bases[w], lp, book))
        snd_at[k] = out.place(16)
        out.put(snd_at[k], _sound_rec(s, env_at[e], km, wave_at[w]))

    for i, ins in enumerate(t["instruments"]):
        for k in sorted(set(ins["sounds"])):
            if k not in snd_at:
                sound(k)
        inst_at[i] = out.place(16 + 4 * len(ins["sounds"]))
        out.put(inst_at[i], struct.pack(">12BhH", ins["volume"], ins["pan"], ins["priority"],
                                        ins["flags"], *ins["trem"], *ins["vib"], ins["bendRange"],
                                        len(ins["sounds"]))
                + b"".join(struct.pack(">I", snd_at[k]) for k in ins["sounds"]))
    bank_at = []
    for b in t["banks"]:
        at = out.place(12 + 4 * len(b["instruments"]))
        bank_at.append(at)
        perc = b.get("percussion")
        out.put(at, struct.pack(">hBBiI", len(b["instruments"]), b["flags"], 0, b["sampleRate"],
                                0 if perc is None else inst_at[perc])
                + b"".join(struct.pack(">I", 0 if x is None else inst_at[x]) for x in b["instruments"]))
    out.put(0, struct.pack(">hh", 0x4231, nb) + b"".join(struct.pack(">I", a) for a in bank_at))
    out.buf += bytes(_align(len(out.buf)) - len(out.buf))
    return bytes(out.buf), tbl


# ---- T2's sounds' block, in Hudson's layout -----------------------------

def parse_sounds(c, count, tbl):
    sounds, envs, rawwaves = [], {}, {}
    walk_envs = []
    for k in range(count):
        s = _get_sound(c, 16 * k)
        if s["keymap"] is not None:
            raise ValueError(f"T2 sound {k}: a keymap")
        if s["_env"] not in envs:
            envs[s["_env"]] = _get_env(c, s["_env"])
            walk_envs.append(s["_env"])
        if s["_wave"] not in rawwaves:
            rawwaves[s["_wave"]] = _get_wave(c, s["_wave"])
        sounds.append(s)
    waves, windex, unused = _check_waves(rawwaves, tbl)
    eindex = {o: k for k, o in enumerate(walk_envs)}
    for s in sounds:
        s["envelope"] = eindex[s.pop("_env")]
        s["wave"] = windex[s.pop("_wave")]
        s.pop("keymap")
    t = {"sounds": sounds, "envelopes": [envs[o] for o in walk_envs], "waves": waves,
         "unused": unused}
    _drop_states(t["waves"])
    blk, _ = pack_sounds(t)
    if blk != c[:len(blk)] or any(c[len(blk):]):
        raise ValueError("T2's sounds are not in Hudson's layout")
    return t


def pack_sounds(t):
    """(the sounds' block, the wave data) of T2's sounds."""
    tbl, bases = _waves_data(t["waves"], t.get("unused") or b"")
    states = _states(t["waves"])
    out = _Out()
    out.place(16 * len(t["sounds"]))
    env_at, wave_at = {}, {}
    for k, s in enumerate(t["sounds"]):
        e = s["envelope"]
        if e not in env_at:
            env_at[e] = out.place(16)
            out.put(env_at[e], struct.pack(">iiiBBH", *t["envelopes"][e], 0))
        w = s["wave"]
        if w not in wave_at:
            wv = t["waves"][w]
            lp = book = 0
            if wv.get("loop"):
                lp = out.place(44 if wv["type"] == 0 else 12)
                out.put(lp, _put_loop(wv, states[w]))
            if wv["type"] == 0:
                book = out.place(_book_size(wv["book"]))
                out.put(book, _put_book(wv["book"]))
            wave_at[w] = out.place(20)
            out.put(wave_at[w], _wave_rec(wv, bases[w], lp, book))
        out.put(16 * k, _sound_rec(s, env_at[e], 0, wave_at[w]))
    out.buf += bytes(_align(len(out.buf)) - len(out.buf))
    return bytes(out.buf), tbl


# ---- the entries ------------------------------------------------------------

def parse(data):
    """The entry as a dict (`kind` "S2" or "T2")."""
    magic = data[:2]
    if magic == b"S2":
        return _parse_s2(data)
    if magic == b"T2":
        return _parse_t2(data)
    raise ValueError("not an S2 or T2 file")


def pack(t):
    return _pack_s2(t) if t["kind"] == "S2" else _pack_t2(t)


def _parse_s2(data):
    (n,) = struct.unpack_from(">h", data, 2)
    sd = [struct.unpack_from(">Ii", data, 4 + 8 * i) for i in range(n)]
    info = [struct.unpack_from(">BbHIII", data, 4 + 8 * n + 16 * i) for i in range(n)]
    ctl_at, ctl_len, tbl_at = info[0][3:]
    pad = info[0][2]
    if any(x[2:] != (pad, ctl_at, ctl_len, tbl_at) for x in info):
        raise ValueError("S2: the sequences don't all have the same bank file")
    hdr = 4 + 24 * n
    if ctl_at != _align(hdr, 16) or data[hdr:ctl_at] != b"\xff" * (ctl_at - hdr):
        raise ValueError("S2: the bank file doesn't follow the header")
    if tbl_at != ctl_at + ctl_len:
        raise ValueError("S2: the .tbl doesn't follow the .ctl")
    if any(ln < 0 for _, ln in sd):
        raise ValueError("S2: a sequence without data")
    seq_start = min(o for o, _ in sd)
    bank = parse_ctl(data[ctl_at:tbl_at], data[tbl_at:seq_start])
    layout = sorted(range(n), key=lambda i: sd[i][0])
    t = {"kind": "S2", "pad": pad,
         "sequences": [{"bank": info[i][0], "vol": info[i][1], "data": data[o:o + ln]}
                       for i, (o, ln) in enumerate(sd)],
         "layout": layout, "bankfile": bank}
    if _pack_s2(t) != data:
        raise ValueError("S2 doesn't rebuild")
    return t


def _pack_s2(t):
    seqs = t["sequences"]
    n = len(seqs)
    ctl, tbl = pack_ctl(t["bankfile"])
    hdr = 4 + 24 * n
    ctl_at = _align(hdr, 16)
    tbl_at = ctl_at + len(ctl)
    body = bytearray(tbl)
    order = [i for i in t.get("layout") or [] if i < n]
    order += [i for i in range(n) if i not in order]
    where = {}
    for i in order:
        body += bytes(_align(tbl_at + len(body)) - tbl_at - len(body))
        where[i] = tbl_at + len(body)
        body += seqs[i]["data"]
    out = bytearray(struct.pack(">2sh", b"S2", n))
    for i in range(n):
        out += struct.pack(">Ii", where[i], len(seqs[i]["data"]))
    for s in seqs:
        out += struct.pack(">BbHIII", s["bank"], s["vol"], t["pad"], ctl_at, len(ctl), tbl_at)
    out += b"\xff" * (ctl_at - hdr)
    return bytes(out + ctl + body)


def _parse_t2(data):
    (n,) = struct.unpack_from(">h", data, 2)
    table = []
    for i in range(n):
        b0, b1, e, prio, snd, rate = struct.unpack_from(">bBbBhH", data, 4 + 8 * i)
        r = {"script": (b0 & 0x7F) << 8 | b1} if b0 < 0 else {"pan": b0, "vol": b1}
        r.update(unkE=e, prio=prio, sound=snd & 0x7FFF, unkF=1 if snd < 0 else 0, rate=rate)
        table.append(r)
    size = 4 + 8 * n
    h = size + size % 8
    count, rom, ln, tab, tablen, srom, unk18, slen = struct.unpack_from(">iiiiiihh", data, h)
    if rom != _align(h + 0x1C) or tab != rom + ln or srom != tab + tablen:
        raise ValueError("T2: the blocks are not one after another")
    t = {"kind": "T2", "table": table, "unk18": unk18,
         "scripts": data[srom:srom + slen]}
    t.update(parse_sounds(data[rom:tab], count, data[tab:srom]))
    if _pack_t2(t) != data:
        raise ValueError("T2 doesn't rebuild")
    return t


def _pack_t2(t):
    n = len(t["table"])
    out = bytearray(struct.pack(">2sh", b"T2", n))
    for r in t["table"]:
        if "script" in r:
            b0, b1 = 0x80 | r["script"] >> 8, r["script"] & 0xFF
            if r["script"] >= 0x8000:
                raise ValueError(f"T2 script {r['script']}: more than 15 bits")
        else:
            b0, b1 = r["pan"], r["vol"]
            if not 0 <= b0 < 0x80:
                raise ValueError(f"T2 pan {b0}: 0-127 (a negative byte is a script)")
        if not 0 <= r["sound"] < 0x8000:
            raise ValueError(f"T2 sound {r['sound']}: 0-32767")
        out += struct.pack(">BBbBHH", b0, b1, r["unkE"], r["prio"],
                           r["sound"] | (0x8000 if r.get("unkF") else 0), r["rate"])
    h = len(out) + len(out) % 8
    blk, tbl = pack_sounds(t)
    rom = _align(h + 0x1C)
    tablen = _align(len(tbl))
    srom = rom + len(blk) + tablen
    out += bytes(h - len(out))
    out += struct.pack(">iiiiiihh", len(t["sounds"]), rom, len(blk), rom + len(blk), tablen,
                       srom, t["unk18"], len(t["scripts"]))
    out += bytes(rom - len(out))
    out += blk + tbl + bytes(tablen - len(tbl)) + t["scripts"]
    return bytes(out + bytes(_align(len(out)) - len(out)))


# ---- files --------------------------------------------------------------

def _wave_rates(t):
    """A WAV rate per wave: the bank's sampleRate, or T2's first entry's."""
    rates = {}
    if t["kind"] == "S2":
        b = t["bankfile"]
        for bank in b["banks"]:
            for i in [x for x in bank["instruments"] if x is not None] + \
                    ([bank["percussion"]] if bank.get("percussion") is not None else []):
                for s in b["instruments"][i]["sounds"]:
                    rates.setdefault(b["sounds"][s]["wave"], bank["sampleRate"])
    else:
        for r in t["table"]:
            if r["sound"] < len(t["sounds"]):
                rates.setdefault(t["sounds"][r["sound"]]["wave"], r["rate"])
    return rates


def dump(t, stem, out_dir):
    """Write the WAVs, sequences and scripts to out_dir/<stem>.snd/; the
    yaml's dict, with the files relative to out_dir."""
    sub = f"{stem}.snd"
    d = Path(out_dir) / sub
    d.mkdir(parents=True, exist_ok=True)
    bank = t["bankfile"] if t["kind"] == "S2" else t
    rates = _wave_rates(t)
    waves = []
    for k, w in enumerate(bank["waves"]):
        name = f"{sub}/wave_{k:03d}.wav"
        pcm = decode(w["data"], w["book"]) if w["type"] == 0 else \
            list(struct.unpack(f">{len(w['data']) // 2}h", w["data"][:len(w["data"]) & ~1]))
        write_wav(Path(out_dir) / name, rates.get(k, 22050), pcm, w["data"])
        y = {"file": name}
        if w["type"] != 0:
            y["type"] = "raw16"
        else:
            y["book"] = w["book"]
        if w.get("loop"):
            y["loop"] = w["loop"]
        waves.append(y)
    extra = {"waves": waves}
    if bank.get("unused"):
        # wave data no wavetable points at, in front of the waves
        name = f"{sub}/unused.bin"
        (Path(out_dir) / name).write_bytes(bank["unused"])
        extra["unused"] = name
    y = {"kind": t["kind"]}
    if t["kind"] == "S2":
        seqs = []
        for k, s in enumerate(t["sequences"]):
            name = f"{sub}/seq_{k:02d}.seq"
            (Path(out_dir) / name).write_bytes(s["data"])
            seqs.append({"file": name, "bank": s["bank"], "vol": s["vol"]})
        y.update(pad=t["pad"], sequences=seqs, layout=t["layout"],
                 bankfile={k: v for k, v in dict(t["bankfile"], **extra).items()
                           if k != "unused" or v})
    else:
        name = f"{sub}/scripts.bin"
        (Path(out_dir) / name).write_bytes(t["scripts"])
        y.update(table=t["table"], unk18=t["unk18"], scripts=name,
                 sounds=t["sounds"], envelopes=t["envelopes"], **extra)
    return y


def _load_waves(ys, src_dir):
    out = []
    for y in ys:
        pcm, data = read_wav(Path(src_dir) / y["file"])
        typ = 1 if y.get("type") == "raw16" else 0
        w = {"type": typ}
        if typ == 0:
            w["book"] = {"order": y["book"]["order"], "coefs": list(y["book"]["coefs"])}
        if y.get("loop"):
            w["loop"] = dict(y["loop"])
        if data is None:
            # edited: encode it again; a loop's state follows the new data
            data = encode(pcm, w["book"]) if typ == 0 else struct.pack(f">{len(pcm)}h", *pcm)
            if w.get("loop"):
                w["loop"].pop("state", None)
        w["data"] = data
        out.append(w)
    return out


def load(y, src_dir):
    """The parsed form of a yaml dict from `dump` (or from_yaml)."""
    if y["kind"] == "S2":
        b = dict(y["bankfile"])
        b["waves"] = _load_waves(b["waves"], src_dir)
        b["unused"] = _unused(b, src_dir)
        return {"kind": "S2", "pad": y["pad"], "layout": y.get("layout"),
                "sequences": [{"bank": s["bank"], "vol": s["vol"],
                               "data": (Path(src_dir) / s["file"]).read_bytes()}
                              for s in y["sequences"]],
                "bankfile": b}
    return {"kind": "T2", "table": y["table"], "unk18": y["unk18"],
            "scripts": (Path(src_dir) / y["scripts"]).read_bytes(),
            "sounds": y["sounds"], "envelopes": y["envelopes"],
            "waves": _load_waves(y["waves"], src_dir), "unused": _unused(y, src_dir)}


def _unused(y, src_dir):
    return (Path(src_dir) / y["unused"]).read_bytes() if y.get("unused") else b""


# ---- yaml text --------------------------------------------------------------

def _flow(d):
    if d is None:
        return "null"
    if isinstance(d, int):
        return str(d)
    return yaml.safe_dump(d, default_flow_style=True, sort_keys=False, width=1 << 16).strip()


def _sound_line(s):
    d = {"envelope": s["envelope"], "wave": s["wave"]}
    if s.get("keymap") is not None:
        d["keymap"] = s["keymap"]
    d.update(pan=s["pan"], volume=s["volume"], flags=s["flags"])
    return _flow(d)


def _bank_text(y, out, ind=""):
    if "banks" in y:
        out.append(f"{ind}banks:  # ALBank; instruments by index, null for an empty slot\n")
        for b in y["banks"]:
            out.append(f"{ind}- sampleRate: {b['sampleRate']}\n{ind}  flags: {b['flags']}\n"
                       f"{ind}  percussion: {_flow(b.get('percussion'))}\n"
                       f"{ind}  instruments: {_flow(b['instruments'])}\n")
        out.append(f"{ind}instruments:  # ALInstrument; sounds by index\n")
        for k, i in enumerate(y["instruments"]):
            out.append(f"{ind}- {_flow(i)}  # {k}\n")
    out.append(f"{ind}sounds:  # ALSound; keymap [velocityMin, velocityMax, keyMin, keyMax, keyBase, detune]\n")
    for k, s in enumerate(y["sounds"]):
        out.append(f"{ind}- {_sound_line(s)}  # {k}\n")
    out.append(f"{ind}envelopes:  # ALEnvelope [attackTime, decayTime, releaseTime, attackVolume, decayVolume]\n")
    for k, e in enumerate(y["envelopes"]):
        out.append(f"{ind}- {_flow(e)}  # {k}\n")
    if y.get("unused"):
        out.append(f"{ind}unused: {y['unused']}  # wave data nothing points at, before the waves\n")
    out.append(f"{ind}waves:  # ALWaveTable: the samples, the VADPCM book, the loop (in samples)\n")
    for k, w in enumerate(y["waves"]):
        out.append(f"{ind}- file: {w['file']}  # {k}\n")
        if w.get("type"):
            out.append(f"{ind}  type: {w['type']}\n")
        if w.get("book"):
            out.append(f"{ind}  book: {{order: {w['book']['order']}, coefs: {_flow(w['book']['coefs'])}}}\n")
        if w.get("loop"):
            out.append(f"{ind}  loop: {_flow(w['loop'])}\n")


def to_yaml(y, comment=""):
    out = [comment] if comment else []
    out.append(f"kind: {y['kind']}  # see tools/assetlib/bm64sound.py\n")
    if y["kind"] == "S2":
        out.append(f"pad: 0x{y['pad']:04X}  # SeqInfo's halfword after vol\n")
        out.append("sequences:  # SeqData and SeqInfo: libaudio compact sequences, the bank's index, the volume\n")
        for k, s in enumerate(y["sequences"]):
            out.append(f"- {_flow(s)}  # {k}\n")
        out.append(f"layout: {_flow(y['layout'])}  # the order they are stored in\n")
        out.append("bankfile:  # the ALBankFile (.ctl) and its .tbl\n")
        _bank_text(y["bankfile"], out, "  ")
    else:
        out.append("table:  # SndEntry: {pan, vol} or {script}; unkE, prio, the ALSound, unkF, the rate (Hz)\n")
        for k, r in enumerate(y["table"]):
            out.append(f"- {_flow(r)}  # {k}\n")
        out.append(f"unk18: {y['unk18']}\n")
        out.append(f"scripts: {y['scripts']}  # the voice scripts, as bytes\n")
        _bank_text(y, out)
    return "".join(out)


def from_yaml(text):
    return yaml.safe_load(text)
