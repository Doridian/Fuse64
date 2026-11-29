#!/usr/bin/env python3
"""Frame pacing with --interpolation (docs/PORT.md, "Interpolation").

  interp_pacing.py LOG [--hz 60] [--from N]

LOG is PORT_INTERP_LOG's (port/host/video.c): a line for each present,
"NS VI KIND T", KIND R (a retrace's: the frame, without the display
clock), B (an in-between image at T of the way to the next frame) or F (the
display clock's with none to make: the frame again).  It says how evenly the presents came (their
intervals) and how evenly what they showed moved: the game time shown,
in retraces (VI + T for an in-between image, VI otherwise), against the
host's time, with the in-between images and as the same presents would
have shown without them (each the frame, VI).  Smooth motion is a shown
time that keeps up with the host's at every present: its error (the
shown time less a straight line fitted through it, in retraces) small
and its step from one present to the next as long as the host's.
"""
import argparse
import statistics


def fit(xs, ys):
    """the least-squares line y = a + b x"""
    mx, my = statistics.fmean(xs), statistics.fmean(ys)
    sxx = sum((x - mx) ** 2 for x in xs)
    b = sum((x - mx) * (y - my) for x, y in zip(xs, ys)) / sxx
    return my - b * mx, b


def report(name, ts, shown, hz):
    xs = [t / 1e9 * hz for t in ts]                     # the host's time, in retraces
    a, b = fit(xs, shown)
    err = [y - (a + b * x) for x, y in zip(xs, shown)]
    steps = [(shown[i + 1] - shown[i]) - (xs[i + 1] - xs[i]) for i in range(len(xs) - 1)]
    stalls = sum(1 for i in range(len(xs) - 1) if shown[i + 1] == shown[i])
    print("  %-28s error from a straight line: rms %.3f, max %.3f retraces; step less the host's: rms %.3f; "
          "presents showing what the one before did: %d of %d (%.1f%%)"
          % (name, (sum(e * e for e in err) / len(err)) ** 0.5, max(abs(e) for e in err),
             (sum(s * s for s in steps) / len(steps)) ** 0.5, stalls, len(xs) - 1, 100.0 * stalls / (len(xs) - 1)))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("log")
    ap.add_argument("--hz", type=float, default=60.0, help="the retraces' rate (60; eu 50)")
    ap.add_argument("--from", dest="start", type=int, default=0, help="from retrace N")
    a = ap.parse_args()
    rows = []
    for line in open(a.log):
        ns, vi, kind, t = line.split()
        if int(vi) >= a.start:
            rows.append((int(ns), int(vi), kind, float(t)))
    if len(rows) < 3:
        raise SystemExit("too few presents")
    ts = [r[0] for r in rows]
    iv = [(ts[i + 1] - ts[i]) / 1e6 for i in range(len(ts) - 1)]
    span = (ts[-1] - ts[0]) / 1e9
    kinds = {k: sum(1 for r in rows if r[2] == k) for k in "RBF"}
    print("%d presents over %.2f s (%.1f a second): %d retraces', %d in-between images, %d the frame again"
          % (len(rows), span, len(rows) / span, kinds["R"], kinds["B"], kinds["F"]))
    q = sorted(iv)
    print("  intervals (ms): mean %.2f, sd %.2f, min %.2f, median %.2f, 99%% %.2f, max %.2f"
          % (statistics.fmean(iv), statistics.pstdev(iv), q[0], q[len(q) // 2], q[int(len(q) * 0.99)], q[-1]))
    report("with the in-between images:", ts, [r[1] + (r[3] if r[2] == "B" else 0.0) for r in rows], a.hz)
    report("without (each the frame):", ts, [float(r[1]) for r in rows], a.hz)


if __name__ == "__main__":
    main()
