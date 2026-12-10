#!/usr/bin/env python3
"""The port's deterministic headless tests (docs/PORT.md, "Testing").

  test.py run BUILD [--scenario NAME ...] [--qemu ARCH] [--renderer R] [--audio A] [--keep DIR] [--pack PACK] [--save]
  test.py same BUILD_A BUILD_B [--scenario NAME ...] [--renderer R]
  test.py tas BUILD [--movie 4908M ...] [--emu DIGEST] [--save]
  test.py pack BUILD --pack PACK [--scenario NAME ...]
  test.py netplay BUILD [BUILD ...] [--rtc BUILD[,BUILD...]] [--save]

`pack` runs the scenarios from a resource pack (port/make_pack.py's, made
from the build's version's ROM), which must give the ROM's references, then
from a copy of it with two pictures' palettes painted (PACK_EDIT), which
must change the pictures and nothing else, then from a copy with a wave of
the music replaced by a sine (PACK_SOUND_EDIT: the port encodes it to
VADPCM), which must change the sound and nothing else (docs/PORT.md,
"Resource packs"; port/tools/pack_check.py checks the builder itself
against the Python tools, every format).

Each scenario runs the build headless and deterministic (a virtual clock,
the same run every time and on every host) from a blank save, with a
scripted controller (tools/inputs, the shift check's scripts), and hashes
what it gives: the framebuffer the VI shows at every retrace (one digest
of them all, and checkpoints every 300 retraces, so that a difference
says when it began), the sound (--wav), the EEPROM file and the gameplay
digest (PORT_DIGEST, port/host/digest.c: "digest" hashes the fields every
host writes, "digest_pools" all of them, with the object pools, which
only hosts where pointers are 4 bytes write; each is compared where both
runs have it).  `run`
compares them with port/tools/test_refs.json (--save writes them), `same`
compares two builds' runs with each other (a big-endian build under qemu
against the native one, say).  --renderer runs the build with another
renderer (its --renderer; the references are soft's, which hle-sw gives
the same: docs/PORT.md, "The HLE front end"), --audio with another audio
path (its --audio; the references are hle's: docs/PORT.md, "Audio"), and
--keep DIR keeps each run's sound as DIR/<version>-<scenario>.wav, and
--pack PACK plays a resource pack instead of the ROM (docs/PORT.md,
"Resource packs": a pack made from the ROM gives the ROM's references).

`tas` replays a TAS movie's run in mupen64plus on a jp build (docs/PORT.md,
"The TAS"): the emulator's gameplay digest along the movie
(port/tools/emu_digest.py --movie, made once into build/tas/ unless --emu
gives it), replayed with --replay in one run through the movie's soft
resets (the port's reset button: docs/PORT.md, "The reset button"), each
part between resets compared with the emulator's frame by frame
(digest_cmp.py), and the port's digest's hashes and save with the
references.

`netplay` runs the netplay harness (docs/NETPLAY.md, "The loopback
harness"): two and then four games in one process over a simulated link
that delays, reorders and loses packets, battle.<v>.txt's menus into
battle mode with the other players made up, every game's state hash
compared at every frame and their whole states at the end; the same with
a pad changed on one peer at one frame, which must be found; rollback
(phase 4: no input delay, the pads that haven't come predicted, frames
played again on a misprediction) over the same links, whose confirmed
frames' hashes must be the lockstep runs', and its own fault check; the
rollback smoke test (every 7 frames, 8 frames restored and played again: the hashes
and the whole state the same); and the four players' recorded pads played
again with --pads on each BUILD (the first one's and the others', a
WebAssembly build under node, say), whose state hashes must be the
harness's at every frame, and the references' (--save writes them).
With a build that has the WebRTC transport (docs/PORT.md, "Netplay"),
also matches between separate processes of the first BUILD over WebRTC
through port/tools/signal_server.py on this machine: two players, then
four (player=auto, 20% of the packets dropped), each peer's hash at every
frame the same as the loopback harness's for the same pads; one paced in
real time; rollback over WebRTC, two peers unpaced with 20 ms of latency
and the four players paced in real time with 50 ms (their hashes the
loopback harness's, their rollbacks a second and the worst one's time in
the note); and two peers whose hellos differ (the input delay), which must
both refuse the match.  Then the lobby (phase 5, docs/NETPLAY.md "The
lobby"): three players joining one after another and a spectator, the
host starting the match once three are in (every hash the three-player
loopback harness's, the spectator's too); a spectator joining a paced
match 4 s in, which catches up from the first frame (its hashes the
players'), and a player coming after the start, who is refused; a player
killed at frame 1500, handed to the CPU at a frame the others agree on
(the other players' and a spectator's hashes the same, "the CPU's now"
logged), in lockstep and with rollback.  Then the lobby screen
(port/host/netscreen.c): a host in a window of SDL's dummy driver
(nothing shown) chooses player 2, ready and the start with scripted keys
and a game controller's buttons, a headless player joins; the host must
be player 2, both hashes the same (skipped where there is no window);
and its form (no room= given): two peers in windows type the room's
code, the host its name with keys, the other on the on-screen keyboard
with a controller's buttons, Host and Join, the second Leaves the lobby
back to the form and Joins again; the names in the roster, both hashes
the same, the form's choices kept in --save-dir's netplay.txt.
--rtc names the builds whose
processes play the WebRTC and lobby matches instead, peer k of each match
the k-th of them round robin, the references still the first BUILD's
loopback runs: Windows builds under wine against a Linux one, say
(port/tools/win_rtc.sh: docs/NETPLAY.md, "WebRTC on Windows").

A cross build (port/tools/cross-*.cmake) runs under the emulator its
CMake cache names, or --qemu's; the WebAssembly build under node.
"""
import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
REFS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "test_refs.json")

# name: (frames, input script or None[, PORT_WARP scene, save to start from])
SCENARIOS = {
    "legal": (300, None),
    "menus": (3000, "tools/inputs/menus.txt"),
    "battle": (6000, "tools/inputs/battle.{v}.txt"),
    # (not by default: the opening, the world select and the first stage)
    "story": (12000, "tools/inputs/menus.txt"),
    # (not by default: a stage reached through PORT_WARP, docs/PORT.md
    # "Every stage": a story scene from a save past the opening, the
    # story's own at retrace 12000; a battle stage from a blank save)
    "warp-stage": (5000, "port/tools/inputs/warp.{v}.txt", 80, "port/tools/inputs/story.{v}.eep"),
    "warp-boss": (5000, "port/tools/inputs/warp.{v}.txt", 141, "port/tools/inputs/story.{v}.eep"),
    "warp-battle": (6000, "tools/inputs/battle.{v}.txt", 151, None),
}
DEFAULT = ["legal", "menus", "battle"]


def cache_value(build, key):
    try:
        for line in open(os.path.join(build, "CMakeCache.txt")):
            m = re.match(r"%s:\w+=(.*)$" % re.escape(key), line.strip())
            if m:
                return m.group(1)
    except OSError:
        pass
    return None


AUDIO = None    # --audio
KEEP = None     # --keep
PACK = None     # --pack


def run(build, name, qemu=None, timeout=7200, renderer=None):
    ver = cache_value(build, "PORT_VERSION") or "us"
    frames, script = SCENARIOS[name][:2]
    warp, save = (SCENARIOS[name][2:] + (None, None))[:2]
    env = dict(os.environ)
    env.pop("PORT_WARP", None)
    env.pop("PORT_MONKEY", None)
    if warp is not None:
        env["PORT_WARP"] = str(warp)
    exe = os.path.join(build, "fuse64")
    emu = qemu or cache_value(build, "CMAKE_CROSSCOMPILING_EMULATOR")
    if os.path.exists(exe + ".js"):     # the WebAssembly build: under node
        exe, emu = exe + ".js", "node"
    elif os.path.exists(exe + ".exe"):  # Windows: under its emulator (wine)
        exe = exe + ".exe"
        os.environ.setdefault("WINEDEBUG", "-all")
    tmp = tempfile.mkdtemp(prefix="fuse64-test-")
    try:
        wav = os.path.join(tmp, "out.wav")
        if save:
            shutil.copy(os.path.join(ROOT, save.format(v=ver)), os.path.join(tmp, "fuse64.%s.eep" % ver))
        cmd = ([emu] if emu else []) + [exe, "--headless", "--deterministic", "--hash", "--frames", str(frames),
                                        "--save-dir", tmp, "--wav", wav]
        if renderer:
            cmd += ["--renderer", renderer]
        if AUDIO:
            cmd += ["--audio", AUDIO]
        if script:
            script = script.format(v=ver)
            # the port's own timing of a script, where the N64's doesn't fit
            # it (port/tools/inputs: the port loads without the N64's waits)
            own = os.path.join(ROOT, "port", script)
            cmd += ["--input", own if os.path.exists(own) else os.path.join(ROOT, script)]
        cmd.append(os.path.abspath(PACK) if PACK else os.path.join(ROOT, "baserom.%s.z64" % ver))
        env["PORT_DIGEST"] = os.path.join(tmp, "digest.txt")
        r = subprocess.run(cmd, capture_output=True, text=True, timeout=timeout, env=env)
        if r.returncode != 0:
            sys.exit("%s: %s exited with %d:\n%s" % (name, exe, r.returncode, r.stderr[-2000:]))
        hashes = [l.split()[1] for l in r.stdout.splitlines() if re.match(r"\d+ [0-9a-f]{8}$", l)]
        if len(hashes) != frames:
            sys.exit("%s: %d retraces' hashes, not %d" % (name, len(hashes), frames))
        out = {
            "frames": hashlib.sha1(" ".join(hashes).encode()).hexdigest(),
            "checkpoints": {str(i + 1): hashes[i] for i in range(299, frames, 300)},
            "wav": hashlib.sha1(open(wav, "rb").read()).hexdigest() if os.path.exists(wav) else None,
        }
        out.update(digest_hashes(os.path.join(tmp, "digest.txt")))
        if KEEP and os.path.exists(wav):
            os.makedirs(KEEP, exist_ok=True)
            shutil.copy(wav, os.path.join(KEEP, "%s-%s.wav" % (ver, name)))
        eep = os.path.join(tmp, "fuse64.%s.eep" % ver)
        out["eeprom"] = hashlib.sha1(open(eep, "rb").read()).hexdigest() if os.path.exists(eep) else None
        return ver, out
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


# the digest's fields every host writes (digest.c: the pools only where
# pointers are 4 bytes)
BASE_KEYS = re.compile(r"(fl|rng|st|bt|e\d|p\d)=")


def digest_hashes(path):
    """{"digest": the hash of the fields every host writes, "digest_pools":
    of all of them}; nothing from a build that wrote no digest"""
    if not os.path.exists(path):
        return {}
    base, full = hashlib.sha1(), hashlib.sha1()
    pools = False
    with open(path, "rb") as f:
        for line in f:
            full.update(line)
            toks = line.decode().split()
            keep = [t for t in toks if "=" not in t or BASE_KEYS.match(t)]
            pools |= len(keep) != len(toks)
            base.update((" ".join(keep) + "\n").encode())
    out = {"digest": base.hexdigest()}
    if pools:
        out["digest_pools"] = full.hexdigest()
    return out


def diff(name, a, b):
    bad = []
    for k in ("frames", "wav", "eeprom"):
        if a.get(k) != b.get(k):
            bad.append(k)
    for k in ("digest", "digest_pools"):
        if k in a and k in b and a[k] != b[k]:
            bad.append(k)
    if "frames" in bad:
        for c in sorted(a["checkpoints"], key=int):
            if a["checkpoints"].get(c) != b["checkpoints"].get(c):
                bad.append("the framebuffer from retrace %s at the latest" % c)
                break
    return bad


# `pack`'s edit (docs/PORT.md, "Resource packs"): these PNGs' palettes
# painted magenta, the title's PUSH START banner (a picture) and a model's
# texture the menus draw; the game's state and sound stay, the pictures change
PACK_EDIT = ["bank18/037.png", "bank18/830.tex_0070.png"]


def paint_png(path):
    """an indexed PNG's palette made magenta (its PLTE chunk; tRNS's alpha
    stays)"""
    import struct
    import zlib
    d = bytearray(open(path, "rb").read())
    p = 8
    while p + 12 <= len(d):
        n, = struct.unpack_from(">I", d, p)
        if d[p + 4:p + 8] == b"PLTE":
            d[p + 8:p + 8 + n] = b"\xff\x00\xff" * (n // 3)
            struct.pack_into(">I", d, p + 8 + n, zlib.crc32(bytes(d[p + 4:p + 8 + n])))
            open(path, "wb").write(bytes(d))
            return
        p += 12 + n
    sys.exit("%s: no palette to paint" % path)


# `pack`'s sound edit: wave 2 of the music (S2's instrument 2, program 0,
# which the menus' music plays) a sine of the same length, as a plain WAV
# (no bm64 chunk: the port encodes it with the wave's book); the pictures,
# the game's state and the save stay, the sound changes
PACK_SOUND_EDIT = "bank18/032.snd/wave_002.wav"


def sine_wav(path):
    """a 16-bit mono WAV's samples replaced by a sine of the same length"""
    import math
    import wave
    with wave.open(path, "rb") as w:
        n, rate = w.getnframes(), w.getframerate()
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(b"".join(int(12000 * math.sin(2 * math.pi * i / 64)).to_bytes(2, "little", signed=True)
                               for i in range(n)))


def pack_check(build, pack, names, refs):
    """the scenarios from the pack (the ROM's references), then from a copy
    with PACK_EDIT painted (the pictures differ, nothing else), then from one
    with PACK_SOUND_EDIT (the sound differs, nothing else); the number of
    failures"""
    import zipfile
    global PACK
    fails = 0
    PACK = pack
    for name in names:
        ver, got = run(build, name)
        key = "%s/%s" % (ver, name)
        bad = diff(name, refs[key], got) if key in refs else ["no reference"]
        print("%s from the pack: %s" % (key, "ok" if not bad else "DIFFERS: " + ", ".join(bad)))
        fails += bool(bad)
    # (what is edited, how, what must change, what must stay)
    edits = [("pictures", lambda d: [paint_png(os.path.join(d, f)) for f in PACK_EDIT],
              "frames", ("wav", "eeprom", "digest", "digest_pools")),
             ("sound", lambda d: sine_wav(os.path.join(d, PACK_SOUND_EDIT)),
              "wav", ("frames", "eeprom", "digest", "digest_pools"))]
    for what, apply, must, keep in edits:
        tmp = tempfile.mkdtemp(prefix="fuse64-pack-")
        try:
            edited = os.path.join(tmp, "pack")
            if os.path.isdir(pack):
                shutil.copytree(pack, edited)
            else:
                zipfile.ZipFile(pack).extractall(edited)
            apply(edited)
            PACK = edited
            changed = False
            for name in names:
                ver, got = run(build, name)
                key = "%s/%s" % (ver, name)
                bad = [b for b in diff(name, refs[key], got) if b in keep]
                changed |= got[must] != refs[key][must]
                print("%s from the pack with its %s edited: %s" % (key, what, "the same game" if not bad
                                                                  else "DIFFERS: " + ", ".join(bad)))
                fails += bool(bad)
            print("the edited pack's %s: %s" % (what, "changed" if changed else "NOT CHANGED"))
            fails += not changed
        finally:
            PACK = None
            shutil.rmtree(tmp, ignore_errors=True)
    return fails


TAS_SEED = "0x1997"     # emu_digest.py's pinned seed (tools/shift_check.py)
TAS_BIZHAWK = {"4908M", "2053M", "2350M"}  # the movies emu_digest.py plays on BizHawk's core


def exe_of(build, qemu=None):
    """the build's program and what runs it (an emulator, node), as run() does"""
    exe = os.path.join(build, "fuse64")
    emu = qemu or cache_value(build, "CMAKE_CROSSCOMPILING_EMULATOR")
    if os.path.exists(exe + ".js"):
        exe, emu = exe + ".js", "node"
    elif os.path.exists(exe + ".exe"):
        exe = exe + ".exe"
        os.environ.setdefault("WINEDEBUG", "-all")
    return ([emu] if emu else []) + [exe]


def netplay(builds, qemu=None, timeout=900, rtc=None):
    """the loopback harness, the rollback test and the cross-host replay
    (docs/NETPLAY.md); a list of (what, ok, note), and the hashes' sha1"""
    ver = cache_value(builds[0], "PORT_VERSION") or "us"
    rom = os.path.join(ROOT, "baserom.%s.z64" % ver)
    script = os.path.join(ROOT, "tools/inputs/battle.%s.txt" % ver)
    own = os.path.join(ROOT, "port/tools/inputs/battle.%s.txt" % ver)
    script = own if os.path.exists(own) else script
    env = dict(os.environ)
    for k in ("PORT_WARP", "PORT_MONKEY", "PORT_DIGEST", "PORT_NO_DRAW", "PORT_SEED", "PORT_STATE_SKIP"):
        env.pop(k, None)
    out = []
    tmp = tempfile.mkdtemp(prefix="fuse64-netplay-")
    try:
        def go(name, args, want_fail=False, build=builds[0], extra_env=None):
            save = os.path.join(tmp, "save-" + name)
            os.makedirs(save, exist_ok=True)
            cmd = exe_of(build, qemu if build == builds[0] else None) + ["--headless", "--save-dir", save] + args + [rom]
            e = dict(env)
            e.update(extra_env or {})
            try:
                r = subprocess.run(cmd, capture_output=True, text=True, timeout=timeout, env=e)
            except subprocess.TimeoutExpired:
                out.append((name, False, "timed out after %d s" % timeout))
                return None
            lines = [l for l in r.stderr.splitlines() if l.startswith("netplay:")]
            if want_fail:
                ok = r.returncode == 1 and any("DESYNC" in l for l in lines)
                note = "found" if ok else "NOT FOUND (exit %d)" % r.returncode
            else:
                ok = r.returncode == 0
                note = (lines[-2] if len(lines) >= 2 else "") if ok else "exit %d: %s" % (
                    r.returncode, r.stderr[-1500:])
            out.append((name, ok, note))
            return r

        lb = "frames=2000,record=%s,hashes=%s" % (os.path.join(tmp, "pads4.txt"), os.path.join(tmp, "hashes4.txt"))
        go("loopback 2", ["--input", script, "--loopback", "players=2,frames=2000,delay=3,loss=10,lat=2,jitter=2,"
                          "hashes=" + os.path.join(tmp, "hashes2.txt")])
        go("loopback 3", ["--input", script, "--loopback", "players=3,frames=2000,delay=2,loss=15,lat=2,jitter=3,seed=2,"
                          "hashes=" + os.path.join(tmp, "hashes3.txt")])
        go("loopback 4", ["--input", script, "--loopback", "players=4,delay=2,loss=20,lat=3,jitter=4,seed=2," + lb])
        go("loopback fault", ["--input", script, "--loopback", "players=2,frames=1450,fault=1:1400"], want_fail=True)

        def same_hashes(name, got, want):
            """the confirmed frames' hashes of a rollback run against a lockstep run's"""
            if not out or out[-1][0] != name or not out[-1][1]:
                return
            g = open(got).read().split("\n") if os.path.exists(got) else []
            w = open(want).read().split("\n") if os.path.exists(want) else []
            if g != w or not w:
                bad = next((k for k in range(min(len(g), len(w))) if g[k] != w[k]), min(len(g), len(w)))
                out[-1] = (name, False, "line %d of its hashes differs from the lockstep run's" % bad)
            else:
                out[-1] = (name, True, "every confirmed frame's hash the lockstep run's; " + out[-1][2])

        rb = lambda r: [l.split(": ", 2)[2] for l in r.stderr.splitlines() if ": rollback " in l][:1] if r else []
        r = go("loopback rollback 2", ["--input", script, "--loopback", "players=2,frames=2000,delay=0,rollback=8,"
                                       "loss=10,lat=2,jitter=2,hashes=" + os.path.join(tmp, "rb2.txt")])
        if r is not None and out[-1][1]:
            out[-1] = (out[-1][0], True, "; ".join(rb(r)))
        same_hashes("loopback rollback 2", os.path.join(tmp, "rb2.txt"), os.path.join(tmp, "hashes2.txt"))
        r = go("loopback rollback 4", ["--input", script, "--loopback", "players=4,frames=2000,delay=0,rollback=8,"
                                       "loss=20,lat=3,jitter=4,seed=2,hashes=" + os.path.join(tmp, "rb4.txt")])
        if r is not None and out[-1][1]:
            out[-1] = (out[-1][0], True, "; ".join(rb(r)))
        same_hashes("loopback rollback 4", os.path.join(tmp, "rb4.txt"), os.path.join(tmp, "hashes4.txt"))
        go("loopback rollback 3", ["--input", script, "--loopback", "players=3,frames=2000,delay=1,rollback=4,loss=15,"
                                   "lat=4,jitter=6,seed=3"])
        go("loopback rollback fault", ["--input", script, "--loopback", "players=2,frames=1450,delay=0,rollback=8,"
                                       "fault=1:1400"], want_fail=True)
        # (the paced WebRTC match's reference: the generated players from retrace 300)
        go("loopback 4 short", ["--input", script, "--loopback", "players=4,frames=600,delay=2,seed=2,from=300,"
                                "hashes=" + os.path.join(tmp, "hashes4s.txt")])
        go("rollback", ["--input", script, "--players", "4", "--rollback-test", "depth=8,every=7,from=1,frames=2000"])
        want = open(os.path.join(tmp, "hashes4.txt")).read().split("\n") if os.path.exists(
            os.path.join(tmp, "hashes4.txt")) else []
        want = [l for l in want if l]
        for i, b in enumerate(builds):
            name = "replay %s" % os.path.basename(os.path.normpath(b))
            got = os.path.join(tmp, "replay%d.txt" % i)
            r = go(name, ["--pads", os.path.join(tmp, "pads4.txt"), "--players", "4", "--frames", str(2000 + 1),
                          "--state-hash", got], build=b, extra_env={"PORT_NO_DRAW": "1"})
            if r is None or r.returncode != 0 or not want:
                continue
            g = [l for l in open(got).read().split("\n") if l and not l.startswith("0 ")]
            bad = next((k for k in range(min(len(g), len(want))) if g[k] != want[k]), None)
            out[-1] = (name, bad is None and len(g) == len(want),
                       "every frame's hash the harness's" if bad is None and len(g) == len(want) else
                       "frame %s differs: %s, the harness's %s" % (bad, g[bad] if bad is not None else len(g),
                                                                  want[bad] if bad is not None else len(want)))
        digest = hashlib.sha1("\n".join(want).encode()).hexdigest() if want else None
        rtc = rtc or [builds[0]]
        lack = [b for b in rtc if cache_value(b, "FUSE64_NETPLAY_RTC") != "ON"]
        if not lack:
            out += webrtc(rtc, rom, script, env, tmp, qemu if rtc[0] == builds[0] else None)
        elif rtc == [builds[0]]:
            out.append(("webrtc", True, "skipped: the build has no WebRTC transport"))
        else:
            out.append(("webrtc", False, "--rtc: %s has no WebRTC transport" % ", ".join(lack)))
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    return ver, out, digest


def webrtc(builds, rom, script, env, tmp, qemu=None, timeout=300):
    """netplay's matches between processes over WebRTC (docs/NETPLAY.md,
    phase 3), through a signaling server of our own on this machine: a list
    of (what, ok, note); the loopback checks' hash files in tmp first.
    Peer k of a match is builds[k % len(builds)] (--rtc: a Windows build
    under wine against a Linux one, say); qemu runs the first"""
    out = []
    peer_exe = lambda k: exe_of(builds[k % len(builds)], qemu if k % len(builds) == 0 else None)
    srv = subprocess.Popen([sys.executable, os.path.join(ROOT, "port/tools/signal_server.py"), "--port", "0"],
                           stdout=subprocess.PIPE, text=True)
    try:
        port = int(srv.stdout.readline().split()[-1])

        def match(name, n, spec, peer_spec=None, want=None, want_status=0, min_s=0):
            procs, files = [], []
            import time
            t0 = time.time()
            for k in range(n):
                save = os.path.join(tmp, "save-%s-%d" % (name.replace(" ", "-"), k))
                os.makedirs(save, exist_ok=True)
                hashes = os.path.join(tmp, "rtc-%s-%d.txt" % (name.replace(" ", "-"), k))
                files.append(hashes)
                sp = "room=%s,server=ws://127.0.0.1:%d,ice=none,wait=60,hashes=%s,%s" % (
                    name.replace(" ", "-"), port, hashes, peer_spec(k) if peer_spec else spec)
                cmd = peer_exe(k) + ["--headless", "--save-dir", save, "--input", script, "--netplay", sp, rom]
                procs.append(subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True,
                                              env=env))
            errs, codes = [], []
            for p in procs:
                try:
                    _, e = p.communicate(timeout=timeout)
                except subprocess.TimeoutExpired:
                    p.kill()
                    _, e = p.communicate()
                    e += "\n(timed out)"
                errs.append(e)
                codes.append(p.returncode)
            took = time.time() - t0
            lines = [l for e in errs for l in e.splitlines() if l.startswith("netplay:")]
            if want_status:
                ok = all(c == want_status for c in codes) and any("can't play" in l for l in lines)
                out.append((name, ok, "every peer refused it" if ok else "exits %s: %s" % (codes, errs[0][-800:])))
                return
            if any(codes):
                out.append((name, False, "exits %s: %s" % (codes, "\n".join(e[-800:] for e in errs))))
                return
            got = [[l for l in open(f).read().split("\n") if l] for f in files]
            ref = [l for l in open(want).read().split("\n") if l] if want and os.path.exists(want) else got[0]
            bad = [k for k in range(n) if got[k] != ref]
            if bad:
                k = bad[0]
                first = next((i for i in range(min(len(got[k]), len(ref))) if got[k][i] != ref[i]), None)
                out.append((name, False, "peer %d's hashes differ from %s at line %s (%d lines, %d wanted)" % (
                    k, "the loopback harness's" if want else "peer 0's", first, len(got[k]), len(ref))))
            elif took < min_s:
                out.append((name, False, "%.1f s: not paced (%.1f s at least)" % (took, min_s)))
            else:
                stats = [l for l in lines if "frames in" in l]
                rbs = [l for l in lines if ": rollback " in l]
                worst = max((float(l.split(" ms at most")[0].split()[-1]) for l in rbs), default=0)
                out.append((name, True, "%d frames, every peer's hash %s at every frame (%.1f s)%s%s" % (
                    len(ref), "the loopback harness's" if want else "the same", took,
                    "; " + stats[0].split(": ", 1)[1] if stats else "",
                    "; " + rbs[0].split(": ", 2)[2] + " (the worst of every peer's: %.3f ms)" % worst if rbs else "")))

        match("webrtc 2", 2, None,
              peer_spec=lambda k: "players=2,player=%d,delay=3,rollback=0,loss=10,pace=0,frames=2000" % (k + 1),
              want=os.path.join(tmp, "hashes2.txt"))
        match("webrtc 4", 4, "players=4,player=auto,delay=2,rollback=0,loss=20,pace=0,frames=2000,seed=2",
              want=os.path.join(tmp, "hashes4.txt"))
        match("webrtc paced", 2, None, peer_spec=lambda k: "players=2,player=%d,delay=2,frames=240" % (k + 1),
              min_s=3.9)
        match("webrtc rollback 2", 2, None,
              peer_spec=lambda k: "players=2,player=%d,delay=0,rollback=8,lag=20,loss=10,pace=0,frames=2000" % (k + 1),
              want=os.path.join(tmp, "hashes2.txt"))
        match("webrtc rollback 4 paced", 4,
              "players=4,player=auto,delay=0,rollback=8,lag=50,frames=600,seed=2,from=300",
              want=os.path.join(tmp, "hashes4s.txt"), min_s=9.9)
        match("webrtc refused", 2, None, peer_spec=lambda k: "players=2,player=%d,delay=%d,frames=100" % (k + 1, 2 + k),
              want_status=3)

        def lobby(name, peers, want=None, cpu=False, rounds=0, need=None):
            """a lobby (phase 5): peers is (seconds after the one before, SPEC, what it is: "play",
            "watch", "late" (refused: exit 3) or "die" (killed: exit 9)); every player's and
            spectator's hashes the same (want's: a loopback run's); rounds=N: every peer that stays
            plays N rounds in the arena after the first die= frame (PORT_SCENE_LOG's scenes 0x90-0x99);
            need: a line every peer that stays logs"""
            import time
            procs, files, kinds = [], [], []
            t0 = time.time()
            for k, (after, spec, kind) in enumerate(peers):
                time.sleep(after)
                save = os.path.join(tmp, "save-%s-%d" % (name.replace(" ", "-"), k))
                os.makedirs(save, exist_ok=True)
                hashes = os.path.join(tmp, "lobby-%s-%d.txt" % (name.replace(" ", "-"), k))
                files.append(hashes)
                kinds.append(kind)
                sp = "room=%s,server=ws://127.0.0.1:%d,ice=none,wait=60,hashes=%s,%s" % (
                    name.replace(" ", "-"), port, hashes, spec)
                cmd = peer_exe(k) + ["--headless", "--save-dir", save, "--input", script, "--netplay", sp, rom]
                procs.append(subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True,
                                              env=dict(env, PORT_SCENE_LOG="1") if rounds else env,
                                              stdin=subprocess.DEVNULL))
            errs, codes = [], []
            for p in procs:
                try:
                    _, e = p.communicate(timeout=timeout)
                except subprocess.TimeoutExpired:
                    p.kill()
                    _, e = p.communicate()
                    e += "\n(timed out)"
                errs.append(e)
                codes.append(p.returncode)
            took = time.time() - t0
            wanted = [{"play": 0, "watch": 0, "late": 3, "die": 9}[k] for k in kinds]
            if codes != wanted:
                out.append((name, False, "exits %s, wanted %s: %s" % (codes, wanted, "\n".join(
                    e[-600:] for e in errs))))
                return
            keep = [k for k in range(len(peers)) if kinds[k] in ("play", "watch")]
            got = {k: [l for l in open(files[k]).read().split("\n") if l] if os.path.exists(files[k]) else []
                   for k in keep}
            ref = [l for l in open(want).read().split("\n") if l] if want and os.path.exists(want) else got[keep[0]]
            bad = [k for k in keep if got[k] != ref or not ref]
            if bad:
                k = bad[0]
                first = next((i for i in range(min(len(got[k]), len(ref))) if got[k][i] != ref[i]), None)
                out.append((name, False, "peer %d's (%s) hashes differ from %s at line %s (%d lines, %d wanted)" % (
                    k, kinds[k], "the loopback harness's" if want else "peer %d's" % keep[0], first, len(got[k]),
                    len(ref))))
                return
            notes = []
            if need:
                miss = [k for k in keep if need not in errs[k]]
                if miss:
                    out.append((name, False, "peers %s didn't log \"%s\"" % (miss, need)))
                    return
                notes.append(next(l.split(": ", 1)[1] for l in errs[keep[0]].splitlines() if need in l))
            if rounds:
                # (a frame is the retrace after it: the scenes requested from the die= frame on)
                died = min(int(sp.split("die=")[1].split(",")[0]) for _, sp, _ in peers if "die=" in sp)
                seen = []
                for k in keep:
                    sc = [l.split() for l in errs[k].splitlines() if l.startswith("scene ")]
                    sc = [(int(w[1].rstrip(":")), int(w[2])) for w in sc]
                    seen.append((sum(0x90 <= c < 0x9A for v, c in sc if v > died),
                                 sum(c == 34 for v, c in sc if v > died)))
                if any(a < rounds for a, _ in seen):
                    out.append((name, False, "rounds in the arena after frame %d (and result screens), each peer: %s; "
                                "%d wanted" % (died, seen, rounds)))
                    return
                notes.append("%d rounds and %d result screens after frame %d" % (seen[0][0], seen[0][1], died))
            if cpu:
                taken = [k for k in keep if "is the CPU's now" in errs[k]]
                if taken != keep:
                    out.append((name, False, "the player wasn't handed to the CPU on peers %s" % [
                        k for k in keep if k not in taken]))
                    return
                notes.append(next((l.split(": ", 1)[1] for l in errs[keep[0]].splitlines()
                                   if "the CPU's from frame" in l), ""))
            watch = [l.split(": ", 1)[1] for k in keep if kinds[k] == "watch" for l in errs[k].splitlines()
                     if l.startswith("netplay: spectator:")]
            out.append((name, True, "%d frames, %d players' and %d spectators' hashes %s (%.1f s)%s%s" % (
                len(ref), sum(kinds[k] == "play" for k in keep), sum(kinds[k] == "watch" for k in keep),
                "the loopback harness's" if want else "the same", took, "; " + "; ".join(notes) if notes else "",
                "; " + watch[0] if watch else "")))

        unpaced = "pace=0,frames=2000,rollback=0,seed=2"
        lobby("lobby 3", [(0, "host=1,start=3,delay=2," + unpaced, "play"), (0.3, "watch=1,pace=0,frames=2000", "watch"),
                          (0.7, unpaced, "play"), (0.7, unpaced, "play")], want=os.path.join(tmp, "hashes3.txt"))
        lobby("lobby late", [(0, "host=1,start=2,delay=2,frames=600,seed=2,from=300", "play"),
                             (0.3, "frames=600,seed=2,from=300", "play"), (4, "watch=1,frames=600", "watch"),
                             (1, "frames=600", "late")])
        lobby("lobby cpu", [(0, "host=1,start=3,delay=2," + unpaced, "play"),
                            (0.3, "watch=1,pace=0,frames=2000", "watch"), (0.3, unpaced, "play"),
                            (0.3, unpaced + ",die=1500", "die")], cpu=True)
        rb = "pace=0,frames=2000,rollback=8,lag=20,seed=2"
        lobby("lobby cpu rollback", [(0, "host=1,start=3,delay=0," + rb, "play"),
                                     (0.3, "watch=1,pace=0,frames=2000", "watch"), (0.3, rb, "play"),
                                     (0.3, rb + ",die=1500", "die")], cpu=True)

        def screen():
            """the lobby screen (port/host/netscreen.c): a host in a window (SDL's dummy driver,
            nothing shown) driven by scripted keys and a game controller's buttons: play as 2,
            ready, start; a headless player joins; the host must be player 2, both hashes the
            same, and the screen's pictures written"""
            import time
            name = "lobby screen"
            save = [os.path.join(tmp, "save-screen-%d" % k) for k in range(2)]
            hashes = [os.path.join(tmp, "screen-%d.txt" % k) for k in range(2)]
            shots = os.path.join(tmp, "screen-shot")
            for d in save:
                os.makedirs(d, exist_ok=True)
            sp = "room=SCRN2,server=ws://127.0.0.1:%d,ice=none,wait=30,pace=0,frames=300,seed=2" % port
            wenv = dict(env, SDL_VIDEODRIVER="dummy", SDL_AUDIODRIVER="dummy",
                        PORT_LOBBY_KEYS="@2 pad-right right ok pad-down pad-a down ok", PORT_LOBBY_SHOT=shots)
            host = subprocess.Popen(peer_exe(0) + ["--renderer", "soft", "--save-dir", save[0], "--netplay",
                                    sp + ",host=1,ready=0,name=Host,hashes=" + hashes[0], rom],
                                    stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True, env=wenv,
                                    stdin=subprocess.DEVNULL)
            time.sleep(0.5)
            peer = subprocess.Popen(peer_exe(0) + ["--headless", "--save-dir", save[1], "--input", script,
                                    "--netplay", sp + ",hashes=" + hashes[1], rom], stdout=subprocess.DEVNULL,
                                    stderr=subprocess.PIPE, text=True, env=env, stdin=subprocess.DEVNULL)
            errs, codes = [], []
            for p in (host, peer):
                try:
                    _, e = p.communicate(timeout=timeout)
                except subprocess.TimeoutExpired:
                    p.kill()
                    _, e = p.communicate()
                    e += "\n(timed out)"
                errs.append(e)
                codes.append(p.returncode)
            if "the lobby screen (" not in errs[0]:
                out.append((name, True, "skipped: no window here (%s)" % next(
                    (l for l in errs[0].splitlines() if l.startswith("SDL")), "a build without SDL")))
                return
            n = len([l for l in errs[0].splitlines() if l.startswith("netplay: the lobby screen: ")])
            got = [open(h).read() if os.path.exists(h) else "" for h in hashes]
            if codes != [0, 0]:
                out.append((name, False, "exits %s: %s" % (codes, "\n".join(e[-600:] for e in errs))))
            elif "the match is starting: player 2 of 2" not in errs[0]:
                out.append((name, False, "the host isn't player 2: " + errs[0][-600:]))
            elif not got[0] or got[0] != got[1]:
                out.append((name, False, "the hashes differ"))
            elif n < 5:
                out.append((name, False, "%d pictures of the screen" % n))
            else:
                out.append((name, True, "the keys and buttons chose player 2, ready and the start; %d frames, "
                            "the hashes the same; %d pictures of the screen" % (got[0].count("\n"), n)))

        screen()

        def form():
            """the lobby screen's form (netscreen.c), no room= given: two peers in windows (SDL's
            dummy driver) type the room's code; the host its name with keys and Host, the other
            its name on the on-screen keyboard with a game controller's buttons and Join, then
            Leave from the lobby, back to the form, Join again; ready, the host's start=2; both
            hashes the same, the names in the roster and the form's choices kept in --save-dir"""
            import time
            name = "lobby form"
            save = [os.path.join(tmp, "save-form-%d" % k) for k in range(2)]
            hashes = [os.path.join(tmp, "form-%d.txt" % k) for k in range(2)]
            for d in save:
                os.makedirs(d, exist_ok=True)
            sp = "server=ws://127.0.0.1:%d,ice=none,wait=30,pace=0,frames=300,seed=2" % port
            keys = ["text:FORM2 tab tab tab text:Hosty ok left ok @2 ready",
                    "text:FORM2 pad-down pad-down pad-down pad-a pad-down pad-right pad-right pad-a pad-down "
                    "pad-down pad-right pad-a pad-b pad-a pad-start pad-start @2 down down down ok +300 pad-start "
                    "@2 pad-y"]
            procs = []
            for k in range(2):
                if k:
                    time.sleep(0.5)
                wenv = dict(env, SDL_VIDEODRIVER="dummy", SDL_AUDIODRIVER="dummy", PORT_LOBBY_KEYS=keys[k])
                procs.append(subprocess.Popen(peer_exe(0) + ["--renderer", "soft", "--save-dir", save[k]] +
                                              (["--input", script] if k else []) +
                                              ["--netplay", sp + (",start=2" if not k else "") + ",hashes=" +
                                               hashes[k], rom], stdout=subprocess.DEVNULL, stderr=subprocess.PIPE,
                                              text=True, env=wenv, stdin=subprocess.DEVNULL))
            errs, codes = [], []
            for p in procs:
                try:
                    _, e = p.communicate(timeout=timeout)
                except subprocess.TimeoutExpired:
                    p.kill()
                    _, e = p.communicate()
                    e += "\n(timed out)"
                errs.append(e)
                codes.append(p.returncode)
            if "the lobby screen's form (" not in errs[0]:
                out.append((name, True, "skipped: no window here (%s)" % next(
                    (l for l in errs[0].splitlines() if l.startswith("SDL")), "a build without SDL")))
                return
            got = [open(h).read() if os.path.exists(h) else "" for h in hashes]
            kept = open(os.path.join(save[1], "netplay.txt")).read() if os.path.exists(
                os.path.join(save[1], "netplay.txt")) else ""
            if codes != [0, 0]:
                out.append((name, False, "exits %s: %s" % (codes, "\n".join(e[-600:] for e in errs))))
            elif "player 1 Hosty" not in errs[1] or "player 2 Pq" not in errs[0]:
                out.append((name, False, "the names aren't in the roster: " + errs[0][-600:]))
            elif errs[1].count("netplay: the form: room FORM2, server ws://127.0.0.1:%d, joining as Pq" % port) != 2:
                out.append((name, False, "the peer didn't join, leave and join again: " + errs[1][-600:]))
            elif not got[0] or got[0] != got[1]:
                out.append((name, False, "the hashes differ"))
            elif "room=FORM2\nserver=ws://127.0.0.1:%d\nname=Pq\n" % port not in kept:
                out.append((name, False, "the form's choices weren't kept: %r" % kept))
            else:
                out.append((name, True, "the keys, the on-screen keyboard and the buttons chose the room, the names, "
                            "Host and Join (and Join again after Leave); %d frames, the hashes the same" %
                            got[0].count("\n")))

        form()
        # player 1 (the host's slot) leaving: battle's screens between rounds take every
        # controller, so the others press through them; outside battle (the mode menu)
        # controller 1 is the lowest-numbered player's still in (port/src/netcpu.c)
        long = "pace=0,frames=9000,rollback=0,seed=2"
        lobby("lobby cpu rounds", [(0, "host=1,start=3,delay=2,die=1500," + long, "die"),
                                   (0.3, "watch=1,pace=0,frames=9000", "watch"), (0.3, long, "play"),
                                   (0.3, long, "play")], cpu=True, rounds=3)
        menus = "pace=0,frames=3000,rollback=0,seed=2"
        lobby("lobby cpu menus", [(0, "host=1,start=3,delay=2,die=650," + menus, "die"),
                                  (0.3, menus + ",script=1", "play"), (0.3, menus, "play")], rounds=1)
        # two players leaving a frame apart (one report round), lockstep and rollback, 20% of
        # the packets lost; and the decider (player 1) leaving with its decision for another
        # leaver sent to one player only (diedecide=1): every peer must take the same F
        two = "pace=0,frames=2500,rollback=0,seed=2,loss=20"
        lobby("lobby two leave", [(0, "host=1,start=4,delay=2," + two, "play"),
                                  (0.3, "watch=1,pace=0,frames=2500", "watch"), (0.3, two, "play"),
                                  (0.3, two + ",die=1500", "die"), (0.3, two + ",die=1501", "die")], cpu=True)
        two = "pace=0,frames=2500,rollback=8,lag=20,seed=2,loss=20"
        lobby("lobby two leave rollback", [(0, "host=1,start=4,delay=0," + two, "play"),
                                           (0.3, "watch=1,pace=0,frames=2500", "watch"), (0.3, two, "play"),
                                           (0.3, two + ",die=1500", "die"), (0.3, two + ",die=1501", "die")],
              cpu=True)
        two = "pace=0,frames=2500,rollback=0,seed=2,loss=20"
        lobby("lobby decider leaves", [(0, "host=1,start=4,delay=2,diedecide=1," + two, "die"),
                                       (0.3, "watch=1,pace=0,frames=2500", "watch"), (0.3, two, "play"),
                                       (0.3, two, "play"), (0.3, two + ",die=1500", "die")], cpu=True)
        # the host leaving the lobby before the start: the lowest id of the rest takes it over
        # and starts it (start=2: the new host's own key, a spectator's too)
        ho = "pace=0,frames=1500,rollback=0,seed=2,from=300"
        lobby("lobby host leaves", [(0, "host=1,dielobby=1500," + ho, "die"),
                                    (0.3, "watch=1,pace=0,frames=1500,start=2", "watch"), (0.3, ho + ",start=2", "play"),
                                    (0.3, ho + ",start=2", "play")], need="hosts the lobby now")
    finally:
        srv.kill()
        srv.wait()
    return out


def tas(build, movie, emu_digest=None, qemu=None, draw=False, timeout=7200):
    """Replay a movie's emulator digest in one run, through its soft resets
    (a digest with power cycles, `# power VI`: the .m64 movies' resets, one
    run per part, PORT_REPLAY_PART, on the save the part before wrote):
    (ver, hashes, [(part, frames the same before the first difference, the
    emulator's frames, the first frame that differs or None)])"""
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import digest_cmp
    ver = cache_value(build, "PORT_VERSION") or "us"
    if ver != "jp":
        sys.exit("tas: the movies are jp's; %s is a %s build" % (build, ver))
    emu_digest = emu_digest or os.path.join(ROOT, "build/tas/%s.digest.txt" % movie)
    if not os.path.exists(emu_digest):
        os.makedirs(os.path.dirname(emu_digest), exist_ok=True)
        print("tas: %s: the emulator's run (a few minutes)" % emu_digest, file=sys.stderr)
        cmd = [sys.executable, os.path.join(ROOT, "port/tools/emu_digest.py"), "jp", emu_digest + ".tmp",
               "--movie", movie]
        # BizHawk's movies on BizHawk's own core (tools/bizhawk_core.sh),
        # where they sync, with the clock's seeds (the .m64 movies with
        # their own core's, tools/tas.py's MOVIES "seeds"; docs/TAS.md)
        if movie in TAS_BIZHAWK:
            dist = os.path.join(ROOT, "build/tas/bizhawk/dist")
            if not os.path.exists(os.path.join(dist, "libmupen64plus.so.2")):
                sys.exit("tas: %s plays on BizHawk's core: tools/bizhawk_core.sh first" % movie)
            cmd += ["--bizhawk", dist]
        subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL)
        os.rename(emu_digest + ".tmp", emu_digest)
    parts = 1 + sum(1 for line in open(emu_digest) if line.startswith("# reset"))
    exe = os.path.join(build, "fuse64")
    emu = qemu or cache_value(build, "CMAKE_CROSSCOMPILING_EMULATOR")
    if os.path.exists(exe + ".js"):
        exe, emu = exe + ".js", "node"
    elif os.path.exists(exe + ".exe"):
        exe = exe + ".exe"
        os.environ.setdefault("WINEDEBUG", "-all")
    tmp = tempfile.mkdtemp(prefix="fuse64-tas-")
    results = []
    try:
        rows = [digest_cmp.read(emu_digest, k) for k in range(parts)]
        retraces = max(r[-1][2] for r in rows if r) + 1000   # (the port runs no slower than the N64)
        # (the game's logic never reads what the RDP draws: the same
        # digest, 200 times faster)
        digest = os.path.join(tmp, "digest.txt")
        env = dict(os.environ, PORT_SEED=TAS_SEED, PORT_NO_DRAW="0" if draw else "1", PORT_DIGEST=digest)
        if any(line.startswith("# seed") for line in open(emu_digest)):
            del env["PORT_SEED"]    # the digest's own seeds (`# seed N`, input.c)
        for k in ("PORT_WARP", "PORT_REPLAY_PART", "PORT_RESET"):
            env.pop(k, None)
        def replay(env, frames):
            cmd = ([emu] if emu else []) + [exe, "--headless", "--frames", str(frames), "--save-dir", tmp,
                                            "--replay", emu_digest, os.path.join(ROOT, "baserom.jp.z64")]
            r = subprocess.run(cmd, capture_output=True, text=True, timeout=timeout, env=env)
            if r.returncode != 0:
                sys.exit("tas %s: %s exited with %d:\n%s" % (movie, exe, r.returncode, r.stderr[-2000:]))
        power = any(line.startswith("# power") for line in open(emu_digest))
        if power:
            # (the port has no power switch within a run: a part per run, a
            # power-on with the save the part before wrote)
            for k in range(parts):
                start = rows[k][0][2] if rows[k] and k else 0
                replay(dict(env, PORT_REPLAY_PART=str(k), PORT_DIGEST="%s.%d" % (digest, k)),
                       (rows[k][-1][2] - start if rows[k] else 0) + 1000)
        else:
            replay(env, retraces)
        port_parts = parts if power else 1 + sum(1 for line in open(digest) if line.startswith("# reset"))
        for k in range(parts):
            emu_state = {row[0]: row[6] for row in rows[k]}
            port = [(row[0], row[6]) for row in (digest_cmp.read("%s.%d" % (digest, k)) if power
                                                 else digest_cmp.read(digest, k)) if row[0] in emu_state] \
                if k < port_parts else []
            # (the fields the port writes: a 64-bit host writes no pools)
            first = next((f for f, st in port if {x: emu_state[f].get(x) for x in st} != st), None)
            same = sum(1 for f, _ in port if first is None or f < first)
            results.append((k, same, len(rows[k]), first))
        eep = os.path.join(tmp, "fuse64.jp.eep")
        if power:
            with open(digest, "w") as f:
                for k in range(parts):
                    f.write("# reset\n" if k else "")
                    f.write(open("%s.%d" % (digest, k)).read())
        hashes = digest_hashes(digest)
        hashes["eeprom"] = hashlib.sha1(open(eep, "rb").read()).hexdigest() if os.path.exists(eep) else None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    return ver, hashes, results


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("cmd", choices=["run", "same", "tas", "pack", "netplay"])
    ap.add_argument("builds", nargs="+")
    ap.add_argument("--scenario", action="append", choices=sorted(SCENARIOS))
    ap.add_argument("--qemu", help="the emulator to run the (first) build under")
    ap.add_argument("--save", action="store_true", help="run, tas: write the results as the references")
    ap.add_argument("--renderer", help="run, same: the builds' --renderer (soft's references)")
    ap.add_argument("--audio", help="run, same: the builds' --audio (hle's references)")
    ap.add_argument("--keep", help="run: keep each run's sound as KEEP/<version>-<scenario>.wav")
    ap.add_argument("--pack", help="run, same: the builds play this resource pack (port/make_pack.py's) "
                                   "instead of the ROM; the references are the ROM's")
    ap.add_argument("--rtc", action="append", help="netplay: the builds whose processes play the WebRTC and "
                                                 "lobby matches, peer k the k-th (round robin; default the first BUILD)")
    ap.add_argument("--movie", action="append", help="tas: the movies (default 4908M)")
    ap.add_argument("--emu", help="tas: the emulator's digest of the (one) movie")
    ap.add_argument("--draw", action="store_true", help="tas: draw every picture (PORT_NO_DRAW off)")
    a = ap.parse_args()
    global AUDIO, KEEP, PACK
    AUDIO, KEEP, PACK = a.audio, a.keep, a.pack
    names = a.scenario or DEFAULT
    refs = json.load(open(REFS)) if os.path.exists(REFS) else {}
    fails = 0
    if a.cmd == "netplay":
        rtc = [b for r in a.rtc or [] for b in r.split(",") if b]
        ver, results, digest = netplay(a.builds, a.qemu, rtc=rtc)
        for name, ok, note in results:
            print("%s/netplay %s: %s%s" % (ver, name, "ok" if ok else "FAILED", ": " + note if note else ""))
            fails += not ok
        key = "%s/netplay" % ver
        if a.save and digest:
            refs[key] = {"hashes": digest}
            json.dump(refs, open(REFS, "w"), indent=1, sort_keys=True)
            open(REFS, "a").write("\n")
            print("%s: saved" % key)
        elif key in refs:
            same = digest == refs[key]["hashes"]
            print("%s hashes: %s" % (key, "ok" if same else "DIFFER from the references"))
            fails += not same
        sys.exit(1 if fails else 0)
    if a.cmd == "tas":
        for movie in a.movie or ["4908M"]:
            ver, hashes, results = tas(a.builds[0], movie, a.emu, a.qemu, a.draw)
            key = "%s/tas-%s" % (ver, movie)
            for k, same, total, first in results:
                print("%s part %d: %d of the emulator's %d frames the same%s" % (
                    key, k, same, total, "" if first is None else "; frame %d differs" % first))
                fails += first is not None or same != total
            if a.save:
                refs[key] = hashes
                print("%s: saved" % key)
            elif key in refs:
                bad = [k for k in hashes if k in refs[key] and refs[key][k] != hashes[k]]
                print("%s: %s" % (key, "ok" if not bad else "DIFFERS: " + ", ".join(bad)))
                fails += bool(bad)
        if a.save:
            json.dump(refs, open(REFS, "w"), indent=1, sort_keys=True)
            open(REFS, "a").write("\n")
        sys.exit(1 if fails else 0)
    if a.cmd == "pack":
        if not a.pack:
            sys.exit("pack: --pack PACK (port/make_pack.py's, from the build's version's ROM)")
        sys.exit(1 if pack_check(a.builds[0], a.pack, names, refs) else 0)
    if a.cmd == "run":
        for name in names:
            ver, got = run(a.builds[0], name, a.qemu, renderer=a.renderer)
            key = "%s/%s" % (ver, name)
            if a.save:
                refs[key] = got
                print("%s: saved" % key)
                continue
            if key not in refs:
                print("%s: no reference (--save)" % key)
                fails += 1
                continue
            bad = diff(name, refs[key], got)
            print("%s: %s" % (key, "ok" if not bad else "DIFFERS: " + ", ".join(bad)))
            fails += bool(bad)
        if a.save:
            json.dump(refs, open(REFS, "w"), indent=1, sort_keys=True)
            open(REFS, "a").write("\n")
    else:
        if len(a.builds) != 2:
            sys.exit("same: two builds")
        for name in names:
            _, x = run(a.builds[0], name, a.qemu, renderer=a.renderer)
            _, y = run(a.builds[1], name, renderer=a.renderer)
            bad = diff(name, x, y)
            print("%s: %s" % (name, "the same" if not bad else "DIFFERS: " + ", ".join(bad)))
            fails += bool(bad)
    sys.exit(1 if fails else 0)


if __name__ == "__main__":
    main()
