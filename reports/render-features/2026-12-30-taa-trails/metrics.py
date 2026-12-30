"""What the temporal history leaves behind in taa-trails.bench, by the frames since a pixel was uncovered.

    uv run --no-project --with numpy python -I metrics.py <JIVAT_TAA=0 out> <out> [<out> ...]

All runs record the same moments (a bench step is 1/30 s). Frames come from the clips as gray levels.

Clips run, halt, blade (the camera stands). END is the mean of the last 10 frames. In the run without a history a
pixel is covered while it differs from END by more than T levels. It is uncovered at frame k if it was covered at k-1
and stays clear for AGES frames. Then for age a:
  old   = the share of the old colour left: (F(k+a) - END) / (off(k-1) - off END), median and 90th percentile;
  seen  = the share of those pixels that still differ from their own END by more than SEEN levels.
The other way round, a pixel is newly covered at frame k if it was clear at k-1 and stays covered for HOLD frames:
  shown = the share of the new colour there: (F(k+a) - END) / (off(k+a) - off END), median and 10th percentile.
A shadow that the history does not let through has a low 10th percentile, while its pixels never count as old.
Clips turn-*: the camera jerks aside and back. For every frame after a stop, against the settled picture of the same run:
  diff  = mean |F - settled|; sharp = mean |gradient| over the settled one's.
"""
import json
import pathlib
import subprocess
import sys

import numpy as np

T = 24.0
SEEN = 8.0
AGES = 12
HOLD = 4


def frames(path):
    probe = subprocess.run(["ffprobe", "-v", "error", "-select_streams", "v:0", "-show_entries", "stream=width,height",
                            "-of", "json", str(path)], capture_output=True, check=True).stdout
    s = json.loads(probe)["streams"][0]
    raw = subprocess.run(["ffmpeg", "-v", "error", "-i", str(path), "-f", "rawvideo", "-pix_fmt", "gray", "-"],
                         capture_output=True, check=True).stdout
    return np.frombuffer(raw, np.uint8).reshape(-1, s["height"], s["width"]).astype(np.float32)


def grad(f):
    return np.abs(np.diff(f, axis=1)).mean() + np.abs(np.diff(f, axis=0)).mean()


def uncovered(off):
    end = off[-10:].mean(0)
    cover = np.abs(off - end) > T
    out = []
    for k in range(1, len(off) - AGES - 10):
        m = cover[k - 1] & ~cover[k:k + AGES].any(0)
        if m.any():
            out.append((k, m, off[k - 1][m] - end[m]))
    return out


def covered(off):
    end = off[-10:].mean(0)
    cover = np.abs(off - end) > T
    out = []
    for k in range(1, len(off) - HOLD - 10):
        m = ~cover[k - 1] & cover[k:k + HOLD].all(0)
        if m.any():
            out.append((k, m, off[k:k + HOLD, m] - end[m]))
    return out


def trail(clip, runs):
    off = frames(runs[0] / f"{clip}.mp4")
    spots = uncovered(off)
    news = covered(off)
    count = lambda v: sum(int(m.sum()) for _, m, _ in v)
    print(f"\n{clip}: {len(off)} frames, {count(spots)} uncovered pixels, {count(news)} newly covered")
    for run in runs:
        f = off if run == runs[0] else frames(run / f"{clip}.mp4")
        end = f[-10:].mean(0)
        med, p90, seen = [], [], []
        for a in range(AGES):
            d = [(f[k + a][m] - end[m], step) for k, m, step in spots if k + a < len(f)]
            left = np.concatenate([x / s for x, s in d])
            far = np.concatenate([np.abs(x) for x, _ in d])
            med.append(float(np.median(left)))
            p90.append(float(np.percentile(left, 90)))
            seen.append(float((far > SEEN).mean()))
        row = lambda v: " ".join(f"{100 * x:4.0f}" for x in v)
        print(f"  {run.name:6} old median % {row(med)}\n         old p90 %    {row(p90)}\n         seen %       {row(seen)}")
        new = [np.concatenate([(f[k + a][m] - end[m]) / d[a] for k, m, d in news]) for a in range(HOLD)]
        print(f"         shown median % {row([np.median(v) for v in new])}\n"
              f"         shown p10 %    {row([np.percentile(v, 10) for v in new])}")


def turns(clip, runs):
    print(f"\n{clip}")
    off = frames(runs[0] / f"{clip}.mp4")
    step = np.abs(np.diff(off, axis=0)).mean((1, 2))
    moving = np.flatnonzero(step > max(1.0, 0.25 * step.max()))
    split = int(np.argmax(np.diff(moving))) if len(moving) > 1 else 0
    stops = [("aside", int(moving[split]) + 1, int(moving[split + 1])), ("back", int(moving[-1]) + 1, len(off) - 1)]
    print(f"  camera stops at {stops}")
    for run in runs:
        f = off if run == runs[0] else frames(run / f"{clip}.mp4")
        for name, k0, k1 in stops:
            settled = f[max(k0 + 1, k1 - 3):k1 + 1].mean(0)
            g = grad(settled)
            n = min(AGES, k1 - k0)
            diff = " ".join(f"{np.abs(f[k0 + a] - settled).mean():5.2f}" for a in range(n))
            sharp = " ".join(f"{grad(f[k0 + a]) / g:5.2f}" for a in range(n))
            print(f"  {run.name:6} {name:5} diff  {diff}\n               sharp {sharp}")


def main():
    runs = [pathlib.Path(p) for p in sys.argv[1:]]
    for clip in ("run", "halt", "blade"):
        trail(clip, runs)
    for clip in ("turn-town", "turn-forest"):
        turns(clip, runs)


if __name__ == "__main__":
    main()
