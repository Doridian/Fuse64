#!/usr/bin/env python3
"""Random play from a recorded route's states (docs/PORT.md, "Off the route").

  route.py points ROUTE [--every N]                 # the branch points
  route.py run BUILD OUT ROUTE [-v V] [-j N] [--seeds 1,2] [--every N]
               [--only P,...] [--after N] [--flee 1] [--timeout S] [--draw] [--rom R]

PORT_WARP's runs (stages.py, rooms.py) enter each room as a warp leaves
it: its entry, with nothing its earlier rooms or its own progress would
have done (switches, doors, the bosses' later phases).  A route plays
the game through them: ROUTE is a digest the port replays (--replay),
4908M's route from 56:16 (rooms.py's `tas` target: OUT/56_16_seg541.emu.txt,
the emulator's, or the port's own digest of that replay), every stage and
boss of the any% route to the ending, or 2350M's from 56:16 too
(OUT/56_16_seg537_2350M.emu.txt: the 100% route, Rainbow Palace).  `run` replays it on BUILD up to a
branch point and hands controller 1 to the monkey there (PORT_REPLAY_END,
PORT_MONKEY: port/host/input.c), for `--after` retraces (4000), once per
seed (`--flee 1`: one that runs from each bomb it drops; runs named
<point>_f<seed> rather than _s<seed>).

The branch points (`points`) are the route's room entries: each read
whose scene or sub-mode changes to a stage's room (40-153, the scenes
with a stage overlay), the frame of that read; and with `--every N`
also every N frames inside a room (the boss fights' later phases), at
least N/2 before the room's end.  A point is named for the room and the
frame (`72:16+0`, `86:16+1500`: 1500 frames after its entry; a room the
route enters again is `72:16#2+0`, its second visit).  `--only`
takes point names (or a prefix: `86:` for every point of scene 86).

Each run is headless and deterministic (PORT_SEED 0x1997, as rooms.py's;
the route's `# set` line sets its generator), without the pictures
(PORT_NO_DRAW, unless `--draw`), from story.<v>.eep and PORT_WARP=56:16
(the route's own warp).  It leaves OUT/<run>.err (stderr), OUT/<run>.res
(one line: exit code, the branch's retrace, the last scenes asked for,
the sanitizers' reports, the scattered check's reports) and, for a
coverage build, OUT/prof/<run>-%p.profraw (port/tools/coverage.py
report); a scattered check build writes OUT/<run>.scat
(port/tools/scatter_list.py).  The first run is the route alone
(`route`), its digest OUT/route.port.txt, which gives each point's
retrace.
"""
import argparse
import concurrent.futures as cf
import os
import re
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from rooms import OVL  # noqa: E402

WARP = "56:16"          # where 4908M's and 2350M's routes start (rooms.py's TAS_ROUTE)


def reads(path):
    """(vi, scene, sub, frame) for every read of a digest"""
    with open(path) as f:
        for line in f:
            if line[:1].isdigit():
                p = line.split(None, 6)
                if len(p) >= 6:
                    yield int(p[1]), int(p[2]), int(p[3]), int(p[4])


def points(path, every=0):
    """[(name, frame, vi)]: each room entry of the route, then every
    `every` frames inside the room"""
    rooms = []                  # [scene, sub, frame, vi, last frame]
    cur = None
    for vi, sc, sub, fr in reads(path):
        if (sc, sub) != cur:
            cur = (sc, sub)
            rooms.append([sc, sub, fr, vi, fr])
        rooms[-1][4] = fr
    out = []
    visits = {}                 # a room the route enters again (2350M's) is `N:S#2`
    for sc, sub, f0, vi0, f1 in rooms:
        if sc not in OVL:
            continue
        visits[sc, sub] = visits.get((sc, sub), 0) + 1
        room = "%d:%d" % (sc, sub) + ("#%d" % visits[sc, sub] if visits[sc, sub] > 1 else "")
        out.append(("%s+0" % room, f0, vi0))
        if every:
            f = f0 + every
            while f + every // 2 <= f1:
                out.append(("%s+%d" % (room, f - f0), f, vi0 + (f - f0)))
                f += every
    return out


def env_for(a, name):
    env = dict(os.environ, PORT_SEED="0x1997", PORT_SCENE_LOG="1",
               LLVM_PROFILE_FILE=os.path.join(a.out, "prof", "%s-%%p.profraw" % name),
               PORT_SCATTER_OUT=os.path.join(a.out, "%s.scat" % name),
               ASAN_OPTIONS="detect_leaks=0:detect_stack_use_after_return=0:halt_on_error=0",
               UBSAN_OPTIONS="print_stacktrace=1", PORT_WARP=WARP)
    if not a.draw:
        env["PORT_NO_DRAW"] = "1"
    for k in ("PORT_MONKEY", "PORT_REPLAY_END", "PORT_REPLAY_PART", "PORT_DIGEST"):
        env.pop(k, None)
    return env


def play(a, name, frames, env):
    """one run: (exit code or "timeout", stderr)"""
    save = os.path.join(a.out, "save-" + name)
    shutil.rmtree(save, ignore_errors=True)
    os.makedirs(save)
    shutil.copy(os.path.join(ROOT, "port/tools/inputs/story.%s.eep" % a.ver), os.path.join(save, "fuse64.%s.eep" % a.ver))
    ep = os.path.join(a.out, name + ".err")
    cmd = ["nice", "-n", "10", os.path.join(a.build, "fuse64"), "--headless", "--frames", str(frames),
           "--save-dir", save, "--replay", a.route, a.rom or os.path.join(ROOT, "baserom.%s.z64" % a.ver)]
    with open(ep, "w") as eo:
        try:
            rc = subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=eo, env=env, timeout=a.timeout).returncode
        except subprocess.TimeoutExpired:
            rc = "timeout"
    shutil.rmtree(save, ignore_errors=True)
    return rc, open(ep, errors="replace").read()


def one(a, name, frame, vi, seed):
    run = "%s_%s%s" % (name.replace(":", "_").replace("+", "_").replace("#", "v"), "f" if a.flee else "s", seed)
    env = env_for(a, run)
    env["PORT_REPLAY_END"] = str(frame)
    env["PORT_MONKEY"] = "%s:0:0:%d" % (seed, a.flee)
    rc, err = play(a, run, vi + a.after, env)
    reps = sorted(set(re.findall(r"(?:runtime error: .*|ERROR: AddressSanitizer: \S+.*)", err)))
    seen = []
    for m in re.finditer(r"scene \d+: (\d+) sub (\d+)", err):
        s = "%s:%s" % m.groups()
        if not seen or seen[-1] != s:
            seen.append(s)
    scat = os.path.join(a.out, run + ".scat")
    nscat = sum(1 for _ in open(scat)) if os.path.exists(scat) else 0
    line = "%s rc=%s branch=%d to=%d scenes=%s reports=%d scatter=%d" % (
        run, rc, vi, vi + a.after, ",".join(seen[-8:]), len(reps), nscat)
    with open(os.path.join(a.out, run + ".res"), "w") as f:
        f.write(line + "\n" + "\n".join(reps) + "\n")
    return line


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("cmd", choices=["points", "run"])
    p.add_argument("args", nargs="*")
    p.add_argument("-v", "--ver", default="us")
    p.add_argument("-j", type=int, default=8)
    p.add_argument("--seeds", default="1")
    p.add_argument("--every", type=int, default=0, help="a point every N frames inside a room too")
    p.add_argument("--only", help="points (or prefixes), comma-separated")
    p.add_argument("--after", type=int, default=4000, help="retraces of random play after the branch")
    p.add_argument("--frames", type=int, default=80000, help="retraces for the route alone")
    p.add_argument("--timeout", type=int, default=900, help="seconds for a run")
    p.add_argument("--flee", type=int, default=0, help="1: the monkey runs from each bomb it drops (PORT_MONKEY's FLEE)")
    p.add_argument("--rom", help="the ROM (baserom.<v>.z64)")
    p.add_argument("--draw", action="store_true", help="run the RDP's tasks (PORT_NO_DRAW off)")
    a = p.parse_args()
    if a.cmd == "points":
        for name, fr, vi in points(a.args[0], a.every):
            print("%-14s frame %6d retrace %6d" % (name, fr, vi))
        return
    a.build, a.out, a.route = (os.path.abspath(x) for x in a.args)
    os.makedirs(os.path.join(a.out, "prof"), exist_ok=True)
    # the route alone: its digest gives the port's retrace of each frame
    rd = os.path.join(a.out, "route.port.txt")
    if not os.path.exists(rd) or os.path.getsize(rd) == 0:
        env = env_for(a, "route")
        env["PORT_DIGEST"] = rd
        rc, err = play(a, "route", a.frames, env)
        reps = sorted(set(re.findall(r"(?:runtime error: .*|ERROR: AddressSanitizer: \S+.*)", err)))
        scat = os.path.join(a.out, "route.scat")
        nscat = sum(1 for _ in open(scat)) if os.path.exists(scat) else 0
        print("route rc=%s reports=%d scatter=%d" % (rc, len(reps), nscat), flush=True)
    pts = points(rd, a.every)
    if a.only:
        want = a.only.split(",")
        pts = [x for x in pts if any(x[0] == w or (w.endswith(":") and x[0].startswith(w)) for w in want)]
    jobs = [(n, f, vi, s) for n, f, vi in pts for s in a.seeds.split(",")]
    # the longest first
    jobs.sort(key=lambda j: -j[2])
    with cf.ThreadPoolExecutor(a.j) as ex:
        for line in ex.map(lambda j: one(a, *j), jobs):
            print(line, flush=True)


if __name__ == "__main__":
    main()
