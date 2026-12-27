"""Compare the six final 4K captures of upscale-4k.bench (seed 73013).

python scripts/bench/upscale_quality.py ROOT  (NumPy, Pillow, ffmpeg and ffprobe)
Read ROOT/vtaa/ship.mp4 etc. Keep the 1:1 motion grids and measurements in
ROOT/quality. All coordinates and frame indices are zero-based. Measurements
use decoded luma (Pillow L, 0..255) before encoding the comparison videos.
"""

import argparse
import csv
import json
import subprocess
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

from upscale_timing import check_run


MODES = ("vtaa", "vdlaa", "vtaau", "vdlss", "vhalf", "vperf")
ORIGINS = {"ship": (2540, 160), "forest": (1680, 280), "market": (1504, 750), "torch": (1620, 650)}
W, H = 832, 296
FRAMES = range(26, 136)
# Template (x, y, width, height) in TAA frame 70, estimated travel in camera turn.
ANCHORS = {"forest": (1960, 360, 128, 112, 520),
           "market": (1860, 870, 112, 96, 0),
           "torch": (1976, 732, 100, 88, 350)}


def decode(path, origin):
    info = subprocess.check_output([
        "ffprobe", "-v", "error", "-select_streams", "v:0", "-of", "json",
        "-show_entries", "stream=width,height,avg_frame_rate,nb_frames", path])
    stream = json.loads(info)["streams"][0]
    format_ok = (stream["width"], stream["height"], stream["avg_frame_rate"]) == (3840, 2160, "30/1")
    if not format_ok or int(stream["nb_frames"]) < 165:
        raise ValueError(f"{path}: expected at least 165 frames of 3840x2160 at 30 fps, got {stream}")
    x, y = origin
    data = subprocess.check_output([
        "ffmpeg", "-v", "error", "-xerror", "-threads", "2", "-i", path, "-filter_threads", "1",
        "-vf", f"trim=start_frame={FRAMES.start}:end_frame={FRAMES.stop},crop={W}:{H}:{x}:{y}",
        "-fps_mode", "passthrough", "-pix_fmt", "rgb24", "-f", "rawvideo", "-"])
    return np.frombuffer(data, np.uint8).reshape(len(FRAMES), H, W, 3)


def rope(a):
    # Follow the same 201 scanlines as the historical 4K ship measurement.
    y = np.arange(156, 357)
    ox, oy = ORIGINS["ship"]
    rows = a[y + 58 - oy]
    base = y + 1904 + 705 - ox
    scan = np.take_along_axis(rows, base[:, None] + np.arange(233), axis=1)
    center = int(np.median(scan.argmin(axis=1)))
    if not 12 <= center <= 220:
        return None
    peak = base + center - 12 + scan[:, center-12:center+13].argmin(axis=1)
    window = np.take_along_axis(rows, peak[:, None] + np.arange(-15, 16), axis=1)
    sky = (np.median(window[:, :6], axis=1) + np.median(window[:, -6:], axis=1)) / 2
    contrast = sky - window[:, 15]
    weight = np.maximum(0, sky[:, None] - window[:, 9:22])
    x = peak + (weight * np.arange(-6, 7)).sum(axis=1) / np.maximum(weight.sum(axis=1), 1)
    residual = x - np.polyval(np.polyfit(y, x, 1), y)
    if np.median(contrast) < 8 or np.percentile(abs(residual), 95) > 3:
        return None
    return x, residual, contrast


def correlation(a, b):
    a = a - a.mean(axis=(-2, -1), keepdims=True)
    b = b - b.mean()
    return (a*b).sum(axis=(-2, -1)) / np.maximum(np.sqrt((a*a).sum(axis=(-2, -1)) * (b*b).sum()), 1e-6)


def turn(frame):
    t = (frame - 21) / 120
    return t*t*(3 - 2*t)


def track(scene, images, frame, template):
    # Fit once on TAA, then require the other modes to match at the same pixels.
    x, y, w, h, travel = ANCHORS[scene]
    x += round(travel * (turn(frame) - turn(70))) - ORIGINS[scene][0]
    y -= ORIGINS[scene][1]
    search = images[0, y-24:y+h+24, x-40:x+w+40]
    windows = np.lib.stride_tricks.sliding_window_view(search, (h, w))
    scores = correlation(windows[:, :, ::6, ::6], template[::6, ::6])
    j, i = np.unravel_index(scores.argmax(), scores.shape)
    if i in (0, 80) or j in (0, 48) or scores[j, i] < 0.55:
        return None
    x, y = x + i - 40, y + j - 24
    patches = images[:, y:y+h, x:x+w]
    return int(x), int(y), patches, correlation(patches, patches[0])


def shoulder(patch):
    # Vertical profiles through the sloping right shoulder against the market.
    x = np.arange(90, 112)
    y = np.rint(33 + 0.65*(x-90)).astype(int)
    band = patch[y[:, None] + np.arange(-16, 17), x[:, None]]
    rise = band[:, 3:] - band[:, :-3]
    middle = 1 + np.argmax(np.median(rise, axis=0))
    if not 7 <= middle <= 24:
        return None
    edge = middle - 4 + rise[:, middle-5:middle+4].argmax(axis=1)
    profile = np.take_along_axis(band, edge[:, None] + np.arange(-3, 5), axis=1)
    low, high = profile[:, :2].mean(axis=1), profile[:, -2:].mean(axis=1)
    norm = (profile - low[:, None]) / np.maximum(high - low, 1)[:, None]
    valid = (high - low >= 20) & (np.abs(edge - middle) <= 3)

    def crossing(level):
        above = norm >= level
        hi = np.clip(above.argmax(axis=1), 1, 7)
        lo = hi - 1
        row = np.arange(len(x))
        frac = (level - norm[row, lo]) / np.maximum(norm[row, hi] - norm[row, lo], 1e-6)
        return lo + np.clip(frac, 0, 1)

    pos = y + edge - 19 + crossing(0.5)
    width = crossing(0.8) - crossing(0.2)
    valid &= (norm[:, 0] < 0.2) & (norm[:, -1] > 0.8) & (width > 0)
    return pos, width, valid


def detail(patch):
    # Fine contrast with the local four-neighbour mean removed.
    return patch[1:-1, 1:-1] - (patch[1:-1, :-2] + patch[1:-1, 2:] +
                               patch[:-2, 1:-1] + patch[2:, 1:-1]) / 4


def measure(scene, frame, images, template, previous, draw):
    rows = [dict(scene=scene, frame=frame, mode=m, status="ok") for m in MODES]
    if scene == "ship":
        lines = [rope(a) for a in images]
        for row, line in zip(rows, lines):
            if line is None:
                row.update(status="rope lost")
            elif lines[0] is None or np.median(abs(line[0] - lines[0][0])) > 3:
                row.update(status="rope mismatch")
        if all(r["status"] == "ok" for r in rows):
            draw.point([(round(x), y+54) for y, x in enumerate(lines[0][0])], fill="cyan")
            for i, (_, residual, contrast) in enumerate(lines):
                rows[i].update(contrast=np.median(contrast))
                if previous is not None:
                    rows[i].update(jitter_px=abs(residual - previous[i][1]).mean())
            return rows, lines
        return rows, None

    result = track(scene, images, frame, template)
    if result is None:
        for row in rows:
            row.update(status="anchor lost")
        return rows, None
    x, y, patches, scores = result
    _, h, w = patches.shape
    draw.rectangle((x, y, x+w-1, y+h-1), outline="yellow")
    if scene == "torch":
        draw.rectangle((x+74, y+38, x+93, y+59), outline="cyan")
    for row, score in zip(rows, scores):
        row.update(anchor_x=x+ORIGINS[scene][0], anchor_y=y+ORIGINS[scene][1], match=score)
        if score < 0.8:
            row.update(status="patch mismatch")
    if any(r["status"] != "ok" for r in rows):
        return rows, None
    if scene == "market":
        edges = [shoulder(p) for p in patches]
        for row, edge in zip(rows, edges):
            if edge is None:
                row.update(status="shoulder lost")
        if all(e is not None for e in edges):
            valid = np.logical_and.reduce([e[2] for e in edges])
            valid &= np.ptp([e[0] for e in edges], axis=0) <= 3
            triples = valid[:-2] & valid[1:-1] & valid[2:]
            if valid.any():
                draw.point([(x+90+int(k), y+round(edges[0][0][k])) for k in np.flatnonzero(valid)], fill="cyan")
            for row, (pos, width, _) in zip(rows, edges):
                if triples.sum() < 10:
                    row.update(status="too few common columns")
                else:
                    row.update(step_px=abs(np.diff(pos, n=2)[triples]).mean()/2,
                               width_px=np.median(width[valid]))
    else:
        fine = [detail(p[38:60, 74:94] if scene == "torch" else p) for p in patches]
        for row, signal in zip(rows, fine):
            row.update(detail_rms=np.sqrt(np.mean(signal**2)), detail_ncc=correlation(signal, fine[0]))
    return rows, None


def analyze(root, out, scene, origin):
    clips = [decode(root / mode / f"{scene}.mp4", origin) for mode in MODES]
    template = None
    if scene in ANCHORS:
        x, y, w, h, _ = ANCHORS[scene]
        x, y = x - origin[0], y - origin[1]
        ref = Image.fromarray(clips[0][FRAMES.index(70)]).convert("L")
        template = np.asarray(ref.crop((x, y, x+w, y+h)), np.float32)
    grid = Image.new("RGB", (W*2, (H+24)*3), "#142333")
    rows, previous = [], None
    diagnostic = Image.new("RGB", (W, H*3))
    best = [float("inf")]*3
    with subprocess.Popen([
        "ffmpeg", "-v", "error", "-y", "-f", "rawvideo", "-pix_fmt", "rgb24",
        "-s", f"{grid.width}x{grid.height}", "-r", "30", "-i", "-", "-c:v", "libx264",
        "-crf", "10", "-preset", "veryfast", "-threads", "4", "-pix_fmt", "yuv420p",
        out / f"{scene}.mp4"], stdin=subprocess.PIPE) as encoder:
        for n, frame in enumerate(FRAMES):
            tiles = [Image.fromarray(clip[n]) for clip in clips]
            images = np.array([np.asarray(tile.convert("L")) for tile in tiles], np.float32)
            marked = tiles[0].copy()
            overlay = ImageDraw.Draw(marked)
            batch, previous = measure(scene, frame, images, template, previous, overlay)
            used = all(r["status"] == "ok" for r in batch)
            slot = min(n//37, 2)
            cost = abs(frame - (35, 70, 125)[slot]) + (0 if used else 100)
            if cost < best[slot]:
                best[slot] = cost
                label = "used" if used else "lost"
                overlay.text((8, 8), f"TAA  {scene}  {frame}  {label}", fill="white")
                diagnostic.paste(marked, (0, H*slot))
            draw = ImageDraw.Draw(grid)
            for i, (row, tile) in enumerate(zip(batch, tiles)):
                row.update(used=int(used))
                x, y = i%2*W, i//2*(H+24)
                grid.paste(tile, (x, y+24))
                draw.rectangle((x, y, x+W-1, y+23), fill="#142333")
                draw.text((x+8, y+5), f"{scene}  {frame:03}  {MODES[i]}  {row['status']}",
                          fill="#9df5e0" if used else "#ffba88")
            rows.extend(batch)
            encoder.stdin.write(grid.tobytes())
    if encoder.returncode:
        raise RuntimeError(f"Failed to encode {scene}")
    diagnostic.save(out / f"{scene}.png")
    return rows


def save(path, rows):
    with path.open("w", newline="", encoding="utf-8") as file:
        writer = csv.DictWriter(file, fieldnames=dict.fromkeys(k for row in rows for k in row))
        writer.writeheader()
        writer.writerows(rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    root = parser.parse_args().root
    for mode in MODES:
        check_run(root / mode, mode[1:])
    out = root / "quality"
    out.mkdir(exist_ok=True)
    frames, summary = [], []
    for scene, origin in ORIGINS.items():
        rows = analyze(root, out, scene, origin)
        frames.extend(rows)
        for mode in MODES:
            samples = [r for r in rows if r["mode"] == mode and r["used"]]
            stats = dict(scene=scene, mode=mode, used=len(samples), lost=len(FRAMES)-len(samples))
            for key in ("contrast", "jitter_px", "step_px", "width_px", "detail_rms", "detail_ncc"):
                values = [r[key] for r in samples if key in r]
                if values:
                    stats[key] = round(float((np.mean if key == "jitter_px" else np.median)(values)), 5)
                    if key == "jitter_px":
                        stats["pairs"] = len(values)
            summary.append(stats)
            print(stats, flush=True)
    save(out / "frames.csv", frames)
    save(out / "summary.csv", summary)
    if any(not s["used"] or (s["scene"] == "ship" and not s.get("pairs")) for s in summary):
        raise SystemExit("No common samples for at least one measurement. Inspect frames.csv.")


if __name__ == "__main__":
    main()
