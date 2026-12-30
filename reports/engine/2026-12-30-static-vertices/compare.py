"""Compare paired GPU readbacks. RGB errors are in steps of 1/255."""
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw


size = 512
layers = ("depth", "shadow", "shaded", "ray")
strides = (36, 28)
preview = Image.new("RGB", (4 * size, 2 * (size + 24)))
draw = ImageDraw.Draw(preview)
changed = np.zeros((2, 4), dtype=np.int64)
hist = np.zeros((2, 2, 511), dtype=np.int64)
min_content = np.full((2, 4), size * size)
previous = None


def read(stride, frame):
    path = Path(f"f{stride}-{frame}.raw")
    data = path.read_bytes()
    if len(data) != 4 * size * size * 4:
        raise ValueError(f"{path}: invalid byte count {len(data)}")
    return np.frombuffer(data, dtype="<u4").reshape(4, size, size)


for frame in range(16):
    pair = np.stack([read(s, frame) for s in strides])
    current = []
    for layer, name in enumerate(layers):
        words = pair[:, layer]
        changed[0, layer] += np.count_nonzero(words[0] != words[1])
        if layer < 2:
            depth = words.view("<f4")
            if not np.all((depth >= 0) & (depth <= 1)):
                raise ValueError(f"frame {frame} {name}: invalid depth")
            values = depth.astype(np.float64)
            content = words
        else:
            rgba = words.view(np.uint8).reshape(2, size, size, 4)
            values = rgba.astype(np.int16)
            content = words & 0x00ffffff
            if frame in (0, 8):
                for i, stride in enumerate(strides):
                    x = (2 * (layer - 2) + i) * size
                    y = (frame // 8) * (size + 24)
                    draw.text((x + 6, y + 4), f"frame {frame}   {name}   {stride} B", fill="white")
                    preview.paste(Image.fromarray(rgba[i, :, :, :3]), (x, y + 24))

        for i, stride in enumerate(strides):
            different = np.count_nonzero(content[i] != content[i, 0, 0])
            if not different:
                raise ValueError(f"frame {frame} {name} {stride} B: uniform layer")
            min_content[i, layer] = min(min_content[i, layer], different)

        error = values[1] - values[0]
        if previous is not None:
            # (B[t]-B[t-1]) - (A[t]-A[t-1]), with signed arithmetic.
            temporal = error - previous[layer]
            changed[1, layer] += np.count_nonzero(
                temporal if layer < 2 else np.any(temporal != 0, axis=-1))
        if layer >= 2:
            for mode, diff in enumerate([error] if previous is None else [error, temporal]):
                rgb = np.abs(diff[:, :, :3]).max(axis=-1)
                hist[mode, layer - 2] += np.bincount(rgb.ravel(), minlength=511)
                violations = np.count_nonzero(rgb > 1)
                if violations:
                    y, x = np.unravel_index(rgb.argmax(), rgb.shape)
                    span = f"{frame-1}->{frame}" if mode else str(frame)
                    print(f"{name} frame={span} pixels_gt_1={violations} "
                          f"worst_xy=({x},{y}) delta_rgb={diff[y,x,:3].tolist()}")
        current.append(error)
    previous = current

preview.save("paired.png")
for i, stride in enumerate(strides):
    print(f"{stride} B min pixels differing from top left:", dict(zip(layers, min_content[i].tolist())))
for mode, label in enumerate(("paired", "between_frames")):
    print(f"{label} changed pixels / {(16-mode)*size**2}:", dict(zip(layers, changed[mode].tolist())))
    for name, counts in zip(layers[2:], hist[mode]):
        p9999 = np.searchsorted(counts.cumsum(), (counts.sum() * 9999 + 9999) // 10000)
        print(f"{label} {name} max_rgb={np.flatnonzero(counts)[-1]} p99.99={p9999} "
              f"pixels_gt_1={counts[2:].sum()} (units 1/255)")
if changed[0, :2].any() or hist[0, :, 2:].any():
    raise SystemExit("Layout comparison exceeded the image error budget")
print("Exact depth/shadow and max RGB <= 1/255")
