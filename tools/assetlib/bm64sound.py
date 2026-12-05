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
         table of the scripts' offsets, and the scripts' bytecode
         (scripts_parse; as text, scripts.txt)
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
- A sequence is a standard MIDI file (seq_NN.mid, seq_to_midi: format 1,
  an MTrk per track, a compact note-on with its duration a note-on and a
  note-off, the loop metas FF 2E [number] and FF 2D [count, number]),
  which carries the compact sequence (a `bm64` chunk: the sha1 of the
  file before it, then the bytes), so an unedited one packs back
  exactly; an edited one is written from its events (midi_to_cseq,
  cseq_write: the tracks are the channels, no back-references).  One
  that doesn't decode stays bytes (seq_NN.seq).
- The voice scripts are text (scripts.txt, scripts_text: a line per
  instruction, SCRIPT_OPS), packed back by scripts_pack; scripts that
  don't decode stay bytes (scripts.bin).
"""
import hashlib
import re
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
    if len(t["scripts"]) > 0x7FFF:
        raise ValueError(f"T2: the scripts are {len(t['scripts'])} bytes (a s16 counts them)")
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


# ---- sequences: libaudio's compact sequences as standard MIDI files ------

CSEQ_TRACKS = 16


class _CRead:
    """A compact sequence's track, read as libaudio's __getTrackByte and
    __readVarLen read it (src/libultra/audio/cseq.c): 0xFE, then two bytes
    of distance and one of length, repeats earlier bytes of the track; 0xFE
    0xFE is a 0xFE."""

    def __init__(self, data, at):
        self.d, self.p, self.bu, self.bl = data, at, 0, 0

    def byte(self):
        d = self.d
        if self.bl:
            b = d[self.bu]
            self.bu += 1
            self.bl -= 1
            return b
        b = d[self.p]
        self.p += 1
        if b == 0xFE:
            n = d[self.p]
            self.p += 1
            if n != 0xFE:
                back = n << 8 | d[self.p]
                self.bl = d[self.p + 1]
                self.p += 2
                self.bu = self.p - back - 4
                if not 0 <= self.bu < self.p or not self.bl:
                    raise ValueError(f"sequence: a back-reference at 0x{self.p - 4:X} out of the track")
                b = d[self.bu]
                self.bu += 1
                self.bl -= 1
        return b

    def var(self):
        v = self.byte()
        if v & 0x80:
            v &= 0x7F
            while True:
                c = self.byte()
                v = (v << 7) + (c & 0x7F)
                if not c & 0x80:
                    break
        return v


def _cseq_track(data, at):
    """A track's events (absolute ticks): ("midi", tick, bytes), ("note",
    tick, status, key, velocity, duration), ("tempo", tick, usec per
    quarter), ("loopstart", tick, number, byte), ("loopend", tick, count,
    current, number: the loop start's it goes back to, None if none),
    ("end", tick); and where the track's bytes end."""
    r = _CRead(data, at)
    t = r.var()
    last = 0
    ev = []
    starts = {}
    while True:
        st = r.byte()
        if st == 0xFF:
            ty = r.byte()
            last = 0
            if ty == 0x51:
                ev.append(("tempo", t, r.byte() << 16 | r.byte() << 8 | r.byte()))
            elif ty == 0x2F:
                ev.append(("end", t))
                return ev, r.p
            elif ty == 0x2E:
                num, b = r.byte(), r.byte()
                starts.setdefault(r.p, num)
                ev.append(("loopstart", t, num, b))
            elif ty == 0x2D:
                if r.bl:
                    raise ValueError("sequence: a loop end in a back-reference")
                cnt, cur = data[r.p], data[r.p + 1]
                (off,) = struct.unpack_from(">I", data, r.p + 2)
                r.p += 6
                ev.append(("loopend", t, cnt, cur, starts.get(r.p - off)))
            else:
                raise ValueError(f"sequence: meta event 0x{ty:02X}")
        else:
            if st & 0x80:
                status, b1 = st, r.byte()
                last = st
            elif last:
                status, b1 = last, st
            else:
                raise ValueError("sequence: running status after a meta event")
            hi = status & 0xF0
            if status >= 0xF0:
                raise ValueError(f"sequence: status 0x{status:02X}")
            if hi in (0xC0, 0xD0):
                ev.append(("midi", t, bytes((status, b1))))
            else:
                b2 = r.byte()
                if hi == 0x90:
                    ev.append(("note", t, status, b1, b2, r.var()))
                else:
                    ev.append(("midi", t, bytes((status, b1, b2))))
        t += r.var()


def cseq_parse(data):
    """A compact sequence as {"division", "tracks"}: 16 tracks, None for one
    the header has no offset for, else its events (_cseq_track)."""
    if len(data) < 0x44:
        raise ValueError("sequence: shorter than its header")
    offs = struct.unpack_from(f">{CSEQ_TRACKS}I", data, 0)
    (div,) = struct.unpack_from(">I", data, 0x40)
    tracks = []
    for o in offs:
        if not o:
            tracks.append(None)
            continue
        if not 0x44 <= o < len(data):
            raise ValueError(f"sequence: a track at 0x{o:X}")
        try:
            tracks.append(_cseq_track(data, o)[0])
        except IndexError:
            raise ValueError(f"sequence: the track at 0x{o:X} runs past the end") from None
    return {"division": div, "tracks": tracks}


def _var(v):
    out = [v & 0x7F]
    v >>= 7
    while v:
        out.append(0x80 | v & 0x7F)
        v >>= 7
    return bytes(reversed(out))


def _esc(bs):
    """Bytes the track reads through __getTrackByte: a 0xFE doubled."""
    return bytes(bs).replace(b"\xfe", b"\xfe\xfe")


def cseq_write(seq):
    """A compact sequence of {"division", "tracks"}, as libaudio's
    midicomp writes one but without back-references: per track the delta
    times, the events with running status (none after a meta event),
    note-ons with their durations, the loop end's distance back to its
    loop start (the most recent one before it with its number); the
    tracks in order after the header, zeros to 8."""
    out = bytearray(0x44)
    struct.pack_into(">I", out, 0x40, seq["division"])
    for i, ev in enumerate(seq["tracks"]):
        if ev is None:
            continue
        struct.pack_into(">I", out, 4 * i, len(out))
        t = 0
        last = 0
        starts = []
        ended = False
        for e in ev:
            if ended:
                raise ValueError(f"sequence track {i}: events after its end")
            if e[1] < t:
                raise ValueError(f"sequence track {i}: events out of order")
            out += _esc(_var(e[1] - t))
            t = e[1]
            k = e[0]
            if k == "midi":
                st = e[2][0]
                out += _esc(e[2][1:] if st == last else e[2])
                last = st
            elif k == "note":
                st = e[2]
                out += _esc(bytes((e[3], e[4])) if st == last else bytes((st, e[3], e[4])))
                out += _esc(_var(e[5]))
                last = st
            elif k == "tempo":
                out += b"\xff\x51" + _esc(e[2].to_bytes(3, "big"))
                last = 0
            elif k == "loopstart":
                out += b"\xff\x2e" + _esc(bytes((e[2], e[3])))
                starts.append((e[2], len(out)))
                last = 0
            elif k == "loopend":
                to = next((p for n, p in reversed(starts) if n == e[4]), None)
                if to is None:
                    raise ValueError(f"sequence track {i}: loop end at tick {t} without "
                                     f"a loop start {e[4]} before it")
                out += b"\xff\x2d" + bytes((e[2], e[3]))
                out += struct.pack(">I", len(out) + 4 - to)
                last = 0
            elif k == "end":
                out += b"\xff\x2f"
                ended = True
            else:
                raise ValueError(f"sequence: event {k}")
        if not ended:
            raise ValueError(f"sequence track {i}: no end")
    out += bytes(_align(len(out)) - len(out))
    return bytes(out)


def _smf_track(ev):
    """An MTrk's body of a compact track's events: a note-on with its
    duration becomes a note-on and a note-off (0x80, velocity 0x40) that
    many ticks later; at a tick, the note-offs of earlier notes first (in
    the order of their note-ons), then the events in order, a note of no
    duration followed by its off."""
    items = []
    for j, e in enumerate(ev):
        k, t = e[0], e[1]
        if k == "note":
            st, key, vel, dur = e[2:]
            items.append((t, 1, j, 0, bytes((st, key, vel))))
            off = bytes((0x80 | st & 15, key, 0x40))
            items.append((t + dur, 0, j, 0, off) if dur else (t, 1, j, 1, off))
        elif k == "midi":
            items.append((t, 1, j, 0, e[2]))
        elif k == "tempo":
            items.append((t, 1, j, 0, b"\xff\x51\x03" + e[2].to_bytes(3, "big")))
        elif k == "loopstart":
            d = bytes((e[2],)) if e[3] == 0xFF else bytes((e[2], e[3]))
            items.append((t, 1, j, 0, b"\xff\x2e" + bytes((len(d),)) + d))
        elif k == "loopend":
            d = bytes((e[2], 0 if e[4] is None else e[4]))
            if e[3] != e[2]:
                d += bytes((e[3],))
            items.append((t, 1, j, 0, b"\xff\x2d" + bytes((len(d),)) + d))
    end = max([e[1] for e in ev if e[0] == "end"] + [it[0] for it in items])
    items.sort(key=lambda it: it[:4])
    out = bytearray()
    t = 0
    for it in items:
        out += _var(it[0] - t) + it[4]
        t = it[0]
    return bytes(out + _var(end - t) + b"\xff\x2f\x00")


def seq_to_midi(data):
    """A standard MIDI file (format 1, a track per compact track there is,
    the division the sequence's) of a compact sequence, with the sequence
    itself in a chunk of its own (`bm64`: the sha1 of the file before it,
    then the bytes), so that it packs back to the same bytes until the
    MIDI is changed."""
    seq = cseq_parse(data)
    trks = [ev for ev in seq["tracks"] if ev is not None]
    out = bytearray(b"MThd" + struct.pack(">IHHH", 6, 1, len(trks), seq["division"]))
    for ev in trks:
        body = _smf_track(ev)
        out += b"MTrk" + struct.pack(">I", len(body)) + body
    chunk = hashlib.sha1(out).digest() + data
    return bytes(out + b"bm64" + struct.pack(">I", len(chunk)) + chunk)


def _smf_var(d, p, end):
    v = 0
    for _ in range(4):
        if p >= end:
            raise ValueError("MIDI: a track ends inside an event")
        c = d[p]
        p += 1
        v = v << 7 | c & 0x7F
        if not c & 0x80:
            return v, p
    raise ValueError("MIDI: a variable-length number of more than four bytes")


def midi_to_cseq(blob, name="MIDI"):
    """The compact sequence a standard MIDI file stands for: the bm64
    chunk's bytes when the file before it is still what they were written
    with, else the MIDI's events written as an uncompressed compact
    sequence (cseq_write).  The tracks are the MIDI channels: an MTrk's
    channel events go to the track of their channel, its tempo and loop
    events (and its end) to the track of its first channel event (track 0
    if it has none); note-ons and note-offs (or note-ons of velocity 0)
    of a key pair up first in, first out into note-ons with durations (a
    note never turned off lasts to its MTrk's end).  System exclusive and
    other meta events (names, time and key signatures) are dropped:
    libaudio's sequences have no place for them."""
    d = bytes(blob)
    if d[:4] != b"MThd":
        raise ValueError(f"{name}: not a standard MIDI file")
    p = 0
    trks = []
    hdr = None
    while p + 8 <= len(d):
        cid = d[p:p + 4]
        (n,) = struct.unpack_from(">I", d, p + 4)
        if p + 8 + n > len(d):
            raise ValueError(f"{name}: chunk {cid!r} runs past the end")
        body = d[p + 8:p + 8 + n]
        if cid == b"MThd":
            hdr = struct.unpack_from(">HHH", body)
        elif cid == b"MTrk":
            trks.append((p + 8, p + 8 + n))
        elif cid == b"bm64" and len(body) >= 20 and body[:20] == hashlib.sha1(d[:p]).digest():
            return body[20:]
        p += 8 + n
    fmt, _, div = hdr
    if fmt > 1:
        raise ValueError(f"{name}: format {fmt} (0 or 1)")
    if div & 0x8000 or not div:
        raise ValueError(f"{name}: SMPTE time (ticks per quarter note only)")
    tracks = [None] * CSEQ_TRACKS
    merged = [[] for _ in range(CSEQ_TRACKS)]   # (tick, MTrk, order, event)
    ends = [None] * CSEQ_TRACKS
    for m, (p, end) in enumerate(trks):
        t = 0
        run = 0
        ch_ev, metas = [], []   # (channel, event, its place in the MTrk)
        pend = {}
        first_ch = None
        tend = 0
        while p < end:
            dt, p = _smf_var(d, p, end)
            t += dt
            st = d[p]
            if st == 0xFF:
                ty = d[p + 1]
                ln, q = _smf_var(d, p + 2, end)
                data = d[q:q + ln]
                p = q + ln
                run = 0
                if ty == 0x2F:
                    tend = t
                    break
                if ty == 0x51 and ln == 3:
                    metas.append((["tempo", t, int.from_bytes(data, "big")], len(ch_ev) + len(metas)))
                elif ty == 0x2E and ln in (1, 2):
                    metas.append((["loopstart", t, data[0], data[1] if ln == 2 else 0xFF],
                                  len(ch_ev) + len(metas)))
                elif ty == 0x2D and ln in (2, 3):
                    metas.append((["loopend", t, data[0], data[2] if ln == 3 else data[0], data[1]],
                                  len(ch_ev) + len(metas)))
                elif ty in (0x51, 0x2E, 0x2D):
                    raise ValueError(f"{name}: meta event 0x{ty:02X} of {ln} bytes")
                continue
            if st in (0xF0, 0xF7):
                ln, q = _smf_var(d, p + 1, end)
                p = q + ln
                run = 0
                continue
            if st & 0x80:
                p += 1
                run = st
            elif not run:
                raise ValueError(f"{name}: running status with no status")
            else:
                st = run
            if st >= 0xF0:
                raise ValueError(f"{name}: status 0x{st:02X}")
            hi, ch = st & 0xF0, st & 15
            nb = 1 if hi in (0xC0, 0xD0) else 2
            b = d[p:p + nb]
            p += nb
            if first_ch is None:
                first_ch = ch
            if hi == 0x80 or (hi == 0x90 and b[1] == 0):
                q = pend.get((ch, b[0]))
                if q:
                    note = q.pop(0)
                    note[5] = t - note[1]
                continue
            if hi == 0x90:
                note = ["note", t, st, b[0], b[1], None]
                pend.setdefault((ch, b[0]), []).append(note)
                ch_ev.append((ch, note, len(ch_ev) + len(metas)))
            else:
                ch_ev.append((ch, ["midi", t, bytes((st,)) + b], len(ch_ev) + len(metas)))
        tend = max([tend, t])
        for q in pend.values():
            for note in q:
                note[5] = tend - note[1]
        home = 0 if first_ch is None else first_ch
        for ch, e, k in ch_ev:
            merged[ch].append((e[1], m, k, tuple(e)))
            ends[ch] = max(ends[ch] or 0, tend)
        for e, k in metas:
            merged[home].append((e[1], m, k, tuple(e)))
        if metas or not ch_ev:
            ends[home] = max(ends[home] or 0, tend)
    for i in range(CSEQ_TRACKS):
        if ends[i] is None:
            continue
        # a track's events in time, then by MTrk, each MTrk's in its order
        evs = sorted(merged[i], key=lambda x: (x[0], x[1], x[2]))
        tracks[i] = [e[3] for e in evs] + [("end", ends[i])]
    return cseq_write({"division": div, "tracks": tracks})


# ---- T2's voice scripts as text ------------------------------------------

# func_80267A18's instructions: the opcode, the wait (u16: frames until the
# next instruction runs), then the operands.  The ops by name, their
# opcodes and operands (b u8, c s8, h u16, s s16, L a label: an s16 from
# the instruction's start).  "wait" is 0x82, whose only operand is the
# wait itself.
SCRIPT_OPS = {
    "end": (0x80, ""),           # the voice and its children stop
    "stop": (0x81, ""),          # the script stops, the sound plays on
    "wait": (0x82, ""),          # nothing: the wait
    "child": (0x83, "h"),        # start T2 entry N on another voice (3 at most)
    "loop": (0x84, "bL"),        # back to the label N more times (0: none)
    "jump": (0x85, "L"),
    "vibrato_set": (0x88, "bbb"),  # unk1D (1: vibrato), unk1F (rate), unk1E (depth)
    "vol": (0x90, "b"),          # unk10, the volume (0-127)
    "vol_add": (0x91, "c"),
    "pan": (0x98, "b"),          # unk12, the pan (0-127)
    "pan_add": (0x99, "c"),
    "pan_ramp": (0x9A, "bh"),    # bit 0: to 127 (1) or to 0; over N frames (unk30)
    "pitch": (0xA0, "s"),        # unkE, the pitch in cents (at most 1200)
    "pitch_add": (0xA1, "s"),
    "vibrato": (0xA2, "b"),      # on (not 0) or off
    "pitch_slide": (0xA3, "bss"),  # unk26 (1: on), by unk28 cents over unk2C frames
    "fxmix": (0xA8, "b"),        # the voice's FX mix (Voice.unk1E)
}
_SCRIPT_NAMES = {op: name for name, (op, _) in SCRIPT_OPS.items()}
_ARG_SIZE = {"b": 1, "c": 1, "h": 2, "s": 2, "L": 2}
_ARG_RANGE = {"b": (0, 255), "c": (-128, 127), "h": (0, 65535), "s": (-32768, 32767)}


def scripts_parse(data):
    """T2's scripts as (head bytes, [table offsets], [(offset, op, wait,
    [operands])]), the instructions decoded one after another from the
    end of the table to the end of the data; None if they don't decode
    that way (then they stay bytes)."""
    if len(data) < 4:
        return None
    (toff,) = struct.unpack_from(">I", data, 0)
    if toff < 4 or toff > len(data):
        return None
    tab = []
    p = toff
    code = []
    # the table runs to the first script, which follows it
    first = None
    while first is None or p < first:
        if p + 2 > len(data):
            return None
        (o,) = struct.unpack_from(">H", data, p)
        tab.append(o)
        p += 2
        first = o if first is None else min(first, o)
    if p != first:
        return None
    while p < len(data):
        op = data[p]
        if op not in _SCRIPT_NAMES or p + 3 > len(data):
            return None
        wait = data[p + 1] << 8 | data[p + 2]
        q = p + 3
        args = []
        for k in SCRIPT_OPS[_SCRIPT_NAMES[op]][1]:
            n = _ARG_SIZE[k]
            if q + n > len(data):
                return None
            v = int.from_bytes(data[q:q + n], "big", signed=k in "csL")
            args.append(p + v if k == "L" else v)
            q += n
        code.append((p, op, wait, args))
        p = q
    starts = {c[0] for c in code}
    if not all(o in starts for o in tab):
        return None
    for c in code:
        if any(a not in starts for k, a in zip(SCRIPT_OPS[_SCRIPT_NAMES[c[1]]][1], c[3]) if k == "L"):
            return None
    return data[4:toff], tab, code


def scripts_text(data):
    """The scripts as text, or None if they don't decode (scripts_parse)
    or the text doesn't pack back to them."""
    sp = scripts_parse(data)
    if sp is None:
        return None
    head, tab, code = sp
    targets = sorted({a for c in code for k, a in zip(SCRIPT_OPS[_SCRIPT_NAMES[c[1]]][1], c[3]) if k == "L"})
    label = {o: f"L{k}" for k, o in enumerate(targets)}
    entry = {}
    for n, o in enumerate(tab):
        entry.setdefault(o, []).append(n)
    out = ["# T2's voice scripts, run by func_80267A18 (src/80580.c); see tools/assetlib/bm64sound.py\n",
           "# a line per instruction: the op, its operands, and `wait N` (the frames until the next\n",
           "# one) when N is not 0; `script N:` is where T2's table points script N, `NAME:` a label\n",
           f"head: {head.hex()}\n"]
    for p, op, wait, args in code:
        for n in entry.get(p, []):
            out.append(f"script {n}:\n")
        if p in label:
            out.append(f"{label[p]}:\n")
        name = _SCRIPT_NAMES[op]
        if name == "wait":
            out.append(f"    wait {wait}\n")
            continue
        ops = [label[a] if k == "L" else str(a) for k, a in zip(SCRIPT_OPS[name][1], args)]
        line = f"    {name}" + (" " + ", ".join(ops) if ops else "")
        out.append(line + (f" wait {wait}" if wait else "") + "\n")
    text = "".join(out)
    return text if scripts_pack(text) == data else None


def scripts_pack(text, name="scripts"):
    """The bytes of the scripts' text (scripts_text)."""
    head = None
    entries = {}
    labels = {}
    code = []   # (line number, op, wait, [operand words])
    pos = None

    def err(ln, msg):
        raise ValueError(f"{name}:{ln}: {msg}")

    for ln, line in enumerate(text.splitlines(), 1):
        line = line.split("#", 1)[0].strip()
        if not line:
            continue
        if line.startswith("head:"):
            try:
                head = bytes.fromhex(line[5:].strip())
            except ValueError:
                err(ln, "head: hex bytes")
            continue
        if line.endswith(":"):
            lab = line[:-1].strip()
            w = lab.split()
            if len(w) == 2 and w[0] == "script":
                try:
                    n = int(w[1], 0)
                except ValueError:
                    err(ln, f"script {w[1]}: a number")
                if not 0 <= n < 0x8000:
                    err(ln, f"script {n}: 0-32767")
                if n in entries:
                    err(ln, f"script {n} twice")
                entries[n] = len(code)
            elif len(w) == 1 and (w[0][0].isalpha() or w[0][0] in "_.") and \
                    all(c.isalnum() or c in "_." for c in w[0]):
                if w[0] in labels:
                    err(ln, f"label {w[0]} twice")
                labels[w[0]] = len(code)
            else:
                err(ln, f"{lab!r}: `script N:` or a label")
            continue
        w = line.split(None, 1)
        op = w[0]
        rest = w[1] if len(w) > 1 else ""
        if op not in SCRIPT_OPS:
            err(ln, f"{op}: not an instruction ({', '.join(SCRIPT_OPS)})")
        kinds = SCRIPT_OPS[op][1]
        wait = 0
        if op == "wait":
            vals, wait_s = [], rest
            if not rest or " " in rest:
                err(ln, "wait N")
        else:
            m = re.fullmatch(r"(.*?)(?:(?:^|\s+)wait\s+(\S+))?", rest)
            rest, wait_s = m.group(1), m.group(2)
            vals = [a.strip() for a in rest.split(",")] if rest.strip() else []
            if len(vals) != len(kinds):
                err(ln, f"{op} takes {len(kinds)} operand(s)")
        if wait_s is not None:
            try:
                wait = int(wait_s, 0)
            except ValueError:
                err(ln, f"wait {wait_s}: a number")
            if not 0 <= wait <= 0xFFFF:
                err(ln, f"wait {wait}: 0-65535")
        words = []
        for k, a in zip(kinds, vals):
            if k == "L":
                words.append(("L", a))
                continue
            try:
                v = int(a, 0)
            except ValueError:
                err(ln, f"{op}: {a}: a number")
            lo, hi = _ARG_RANGE[k]
            if not lo <= v <= hi:
                err(ln, f"{op}: {v}: {lo}-{hi}")
            words.append((k, v))
        code.append((ln, SCRIPT_OPS[op][0], wait, words))
    if head is None:
        head = bytes(4)
    if not entries:
        raise ValueError(f"{name}: no scripts")
    n = max(entries) + 1
    missing = [k for k in range(n) if k not in entries]
    if missing:
        raise ValueError(f"{name}: script {missing[0]} is missing (they run 0-{n - 1})")
    toff = 4 + len(head)
    at = []
    p = toff + 2 * n
    for c in code:
        at.append(p)
        p += 3 + sum(_ARG_SIZE[k] for k, _ in c[3])
    at.append(p)
    if p > 0xFFFF + 1:
        raise ValueError(f"{name}: {p} bytes; T2's table holds 16-bit offsets")
    out = bytearray(struct.pack(">I", toff) + head)
    for k in range(n):
        if entries[k] >= len(code):
            raise ValueError(f"{name}: script {k} has no instructions")
        out += struct.pack(">H", at[entries[k]])
    for i, (ln, op, wait, words) in enumerate(code):
        out += bytes((op, wait >> 8, wait & 0xFF))
        for k, v in words:
            if k == "L":
                if v not in labels or labels[v] >= len(code):
                    err(ln, f"label {v}: not defined" if v not in labels else f"label {v}: at the end")
                v = at[labels[v]] - at[i]
                if not -0x8000 <= v < 0x8000:
                    err(ln, f"label too far ({v} bytes)")
                k = "s"
            out += v.to_bytes(_ARG_SIZE[k], "big", signed=k in "cs")
    return bytes(out)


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
            try:
                mid = seq_to_midi(s["data"])
            except (ValueError, IndexError, struct.error):
                mid = None   # not a sequence libaudio reads: kept as bytes
            name = f"{sub}/seq_{k:02d}." + ("seq" if mid is None else "mid")
            (Path(out_dir) / name).write_bytes(s["data"] if mid is None else mid)
            seqs.append({"file": name, "bank": s["bank"], "vol": s["vol"]})
        y.update(pad=t["pad"], sequences=seqs, layout=t["layout"],
                 bankfile={k: v for k, v in dict(t["bankfile"], **extra).items()
                           if k != "unused" or v})
    else:
        text = scripts_text(t["scripts"])
        name = f"{sub}/scripts." + ("bin" if text is None else "txt")
        if text is None:   # they don't decode: kept as bytes
            (Path(out_dir) / name).write_bytes(t["scripts"])
        else:
            (Path(out_dir) / name).write_text(text)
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
                               "data": _load_seq(Path(src_dir) / s["file"])}
                              for s in y["sequences"]],
                "bankfile": b}
    return {"kind": "T2", "table": y["table"], "unk18": y["unk18"],
            "scripts": _load_scripts(Path(src_dir) / y["scripts"]),
            "sounds": y["sounds"], "envelopes": y["envelopes"],
            "waves": _load_waves(y["waves"], src_dir), "unused": _unused(y, src_dir)}


def _load_seq(path):
    """A sequence's file: a .mid (midi_to_cseq), anything else as bytes."""
    if path.suffix.lower() in (".mid", ".midi"):
        return midi_to_cseq(path.read_bytes(), str(path))
    return path.read_bytes()


def _load_scripts(path):
    """The scripts' file: a .txt (scripts_pack), anything else as bytes."""
    if path.suffix.lower() == ".txt":
        return scripts_pack(path.read_text(), str(path))
    return path.read_bytes()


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
        out.append("sequences:  # SeqData and SeqInfo: the sequence (a MIDI file), the bank's index, the volume\n")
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
        out.append(f"scripts: {y['scripts']}  # the voice scripts"
                   + (" (text)" if y["scripts"].endswith(".txt") else ", as bytes") + "\n")
        _bank_text(y, out)
    return "".join(out)


def from_yaml(text):
    return yaml.safe_load(text)
