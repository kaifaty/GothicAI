#!/usr/bin/env python3
"""Generate open-licensed assets/engine-core/ package (UTF-8 font atlas + UI & sky PNGs).

Outputs deterministic, compact PNG + JSON files under assets/engine-core/ (all well under 3 MB,
zero Gothic II files, SIL OFL 1.1 font glyphs + CC0 procedural UI/sky textures).
"""
from __future__ import annotations

import argparse
import json
import math
from collections.abc import Iterable
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

FONT_CANDIDATES = (
    "/System/Library/Fonts/Supplemental/PTSerif.ttc",
    "/usr/share/fonts/truetype/paratype/PTSerif-Regular.ttf",
    "/usr/share/fonts/truetype/dejavu/DejaVuSerif.ttf",
    "/usr/share/fonts/TTF/DejaVuSerif.ttf",
)

EXTRA_CODEPOINTS = (
    0x2013, 0x2014, 0x2018, 0x2019, 0x201C, 0x201D,
    0x2022, 0x2026, 0x2116,
    0x2190, 0x2191, 0x2192, 0x2193,
    0x25B2, 0x25B6, 0x25BC, 0x25C0,
    0x2713, 0x2715,
)


def codepoints() -> list[int]:
    cps: list[int] = []
    cps.extend(range(0x0020, 0x007F))  # Basic Latin
    cps.extend(range(0x00A0, 0x0100))  # Latin-1 Supplement
    cps.extend(range(0x0400, 0x0460))  # Cyrillic (incl. Yo/yo and East/South Slavic)
    cps.extend(EXTRA_CODEPOINTS)
    return sorted(set(cps))


def find_font_path(explicit: str | None) -> Path:
    if explicit:
        p = Path(explicit)
        if not p.is_file():
            raise FileNotFoundError(f"Font not found: {p}")
        return p
    for candidate in FONT_CANDIDATES:
        p = Path(candidate)
        if p.is_file():
            return p
    raise FileNotFoundError(
        "No open TTF/TTC font found; pass --font /path/to/PTSerif.ttc or DejaVuSerif.ttf"
    )


def build_font_atlas(out_dir: Path, font_path: Path, px_size: int = 18) -> None:
    fonts_dir = out_dir / "fonts"
    fonts_dir.mkdir(parents=True, exist_ok=True)

    font = ImageFont.truetype(str(font_path), px_size)
    ascent, descent = font.getmetrics()
    line_height = ascent + descent + 4
    atlas_w, atlas_h = 512, 512
    atlas = Image.new("RGBA", (atlas_w, atlas_h), (255, 255, 255, 0))
    draw = ImageDraw.Draw(atlas)

    pad = 2
    x = pad
    y = pad
    glyphs: dict[str, dict[str, float | int]] = {}

    for cp in codepoints():
        ch = chr(cp)
        adv = max(1, round(font.getlength(ch)))
        bbox = draw.textbbox((0, 0), ch, font=font)
        gw = max(adv, bbox[2] - min(0, bbox[0])) + 2
        if x + gw + pad >= atlas_w:
            x = pad
            y += line_height + pad
            if y + line_height + pad > atlas_h:
                raise RuntimeError("Font atlas overflow; increase atlas_h")

        # Draw crisp white antialiased glyph into alpha channel so GthFont tinting works cleanly.
        mask_img = Image.new("L", (gw, line_height), 0)
        mask_draw = ImageDraw.Draw(mask_img)
        offset_x = max(0, -bbox[0])
        mask_draw.text((offset_x, 2), ch, fill=255, font=font)
        white = Image.new("RGBA", (gw, line_height), (255, 255, 255, 255))
        atlas.paste(white, (x, y), mask_img)

        glyphs[str(cp)] = {
            "w": min(255, max(1, adv)),
            "u0": round(x / atlas_w, 6),
            "v0": round(y / atlas_h, 6),
            "u1": round((x + adv) / atlas_w, 6),
            "v1": round((y + line_height) / atlas_h, 6),
        }
        x += gw + pad

    png_path = fonts_dir / "engine_font.png"
    atlas.save(png_path, optimize=True)

    meta = {
        "format": 1,
        "name": f"EngineCore-{font_path.stem}-{px_size}",
        "license": "SIL Open Font License 1.1",
        "texture": "engine_font.png",
        "height": line_height,
        "glyphs": glyphs,
    }
    (fonts_dir / "engine_font.json").write_text(
        json.dumps(meta, separators=(",", ":"), sort_keys=False) + "\n",
        encoding="utf-8",
    )


def _hash2(x: int, y: int, seed: int) -> float:
    n = (x * 374761393 + y * 668265263 + seed * 1442695041) & 0xFFFFFFFF
    n = ((n ^ (n >> 13)) * 1274126177) & 0xFFFFFFFF
    return ((n ^ (n >> 16)) & 0xFFFF) / 65535.0


def _tile_noise(u: float, v: float, freq: int, seed: int) -> float:
    fx = u * freq
    fy = v * freq
    ix = math.floor(fx)
    iy = math.floor(fy)
    tx = fx - ix
    ty = fy - iy
    sx = tx * tx * (3.0 - 2.0 * tx)
    sy = ty * ty * (3.0 - 2.0 * ty)
    x0 = ix % freq
    x1 = (ix + 1) % freq
    y0 = iy % freq
    y1 = (iy + 1) % freq
    a = _hash2(x0, y0, seed)
    b = _hash2(x1, y0, seed)
    c = _hash2(x0, y1, seed)
    d = _hash2(x1, y1, seed)
    return (a + (b - a) * sx) * (1.0 - sy) + (c + (d - c) * sx) * sy


def _fbm(u: float, v: float, base_freq: int, octaves: int, seed: int) -> float:
    total = 0.0
    amp = 0.5
    norm = 0.0
    freq = base_freq
    for o in range(octaves):
        total += amp * _tile_noise(u, v, freq, seed + o * 97)
        norm += amp
        amp *= 0.5
        freq *= 2
    return total / max(norm, 1e-6)


def build_ui_textures(tex_dir: Path) -> None:
    tex_dir.mkdir(parents=True, exist_ok=True)

    # 1. MENU_INGAME.PNG — dark slate-stone RPG panel with warm bronze rim.
    w, h = 256, 256
    panel = Image.new("RGBA", (w, h), (18, 20, 24, 242))
    px = panel.load()
    for y in range(h):
        ny = y / (h - 1)
        for x in range(w):
            nx = x / (w - 1)
            grain = (_fbm(nx, ny, 8, 3, 11) - 0.5) * 14.0
            vign = 1.0 - 0.25 * ((nx - 0.5) ** 2 + (ny - 0.5) ** 2) * 4.0
            r = int(max(0, min(255, (24 + grain) * vign)))
            g = int(max(0, min(255, (26 + grain) * vign)))
            b = int(max(0, min(255, (30 + grain) * vign)))
            px[x, y] = (r, g, b, 242)
    draw = ImageDraw.Draw(panel)
    draw.rectangle([0, 0, w - 1, h - 1], outline=(112, 88, 48, 255), width=2)
    draw.rectangle([3, 3, w - 4, h - 4], outline=(62, 50, 32, 220), width=1)
    panel.save(tex_dir / "MENU_INGAME.PNG", optimize=True)

    # 2. INV_SLOT.PNG — beveled dark slot frame.
    sw = 64
    slot = Image.new("RGBA", (sw, sw), (22, 24, 28, 220))
    sdraw = ImageDraw.Draw(slot)
    sdraw.rectangle([0, 0, sw - 1, sw - 1], outline=(98, 78, 46, 235), width=2)
    sdraw.rectangle([2, 2, sw - 3, sw - 3], outline=(38, 34, 30, 200), width=1)
    slot.save(tex_dir / "INV_SLOT.PNG", optimize=True)

    # 3. STARTSCREEN.PNG — moody dark-fantasy twilight landscape vignette.
    bw, bh = 960, 540
    bg = Image.new("RGBA", (bw, bh), (10, 12, 18, 255))
    bpx = bg.load()
    for y in range(bh):
        ny = y / (bh - 1)
        for x in range(bw):
            nx = x / (bw - 1)
            horizon = math.exp(-((ny - 0.62) / 0.22) ** 2)
            glow = math.exp(-((nx - 0.5) ** 2 / 0.18 + (ny - 0.58) ** 2 / 0.08))
            ridge = 0.64 + 0.07 * math.sin(nx * 5.2 + 0.6) + 0.03 * math.sin(nx * 14.0)
            if ny > ridge:
                # Ground silhouette
                r = int(12 + 10 * (1.0 - ny))
                g = int(13 + 9 * (1.0 - ny))
                b = int(16 + 8 * (1.0 - ny))
            else:
                r = int(min(255, 14 + 42 * horizon + 72 * glow))
                g = int(min(255, 18 + 30 * horizon + 44 * glow))
                b = int(min(255, 28 + 34 * horizon + 26 * glow))
            vign = 1.0 - 0.38 * ((nx - 0.5) ** 2 + (ny - 0.5) ** 2) * 2.2
            bpx[x, y] = (
                max(0, int(r * vign)),
                max(0, int(g * vign)),
                max(0, int(b * vign)),
                255,
            )
    bg.save(tex_dir / "STARTSCREEN.PNG", optimize=True)

    # 4. Loading progress & HUD bars.
    def make_bar(name: str, width: int, height: int, fill: tuple[int, int, int, int],
                 border: tuple[int, int, int, int] | None = None) -> None:
        img = Image.new("RGBA", (width, height), fill)
        d = ImageDraw.Draw(img)
        if border:
            d.rectangle([0, 0, width - 1, height - 1], outline=border, width=2)
        img.save(tex_dir / name, optimize=True)

    make_bar("PROGRESS.PNG", 512, 32, (20, 22, 26, 235), (124, 98, 52, 255))
    make_bar("PROGRESS_BAR.PNG", 512, 24, (196, 134, 42, 255))
    make_bar("BAR_BACK.PNG", 256, 24, (18, 20, 24, 220), (110, 88, 48, 255))
    make_bar("BAR_HEALTH.PNG", 256, 16, (178, 38, 34, 255))
    make_bar("BAR_MANA.PNG", 256, 16, (44, 96, 186, 255))
    make_bar("BAR_MISC.PNG", 256, 16, (186, 142, 44, 255))

    # 5. Additional standard UI frames & neutral material fallback (zero missing textures in standalone mode).
    def make_panel_tex(name: str, pw: int, ph: int, fill: tuple[int, int, int, int],
                       rim: tuple[int, int, int, int], inner: tuple[int, int, int, int]) -> None:
        img = Image.new("RGBA", (pw, ph), fill)
        d = ImageDraw.Draw(img)
        d.rectangle([0, 0, pw - 1, ph - 1], outline=rim, width=2)
        if pw > 8 and ph > 8:
            d.rectangle([3, 3, pw - 4, ph - 4], outline=inner, width=1)
        img.save(tex_dir / name, optimize=True)

    make_panel_tex("DLG_CHOICE.PNG", 512, 192, (16, 18, 22, 228), (138, 108, 56, 255), (68, 54, 34, 210))
    make_panel_tex("DLG_AMBIENT.PNG", 512, 112, (14, 16, 20, 212), (120, 94, 48, 245), (56, 46, 30, 190))
    make_panel_tex("INV_BACK.PNG", 256, 256, (16, 18, 22, 232), (114, 90, 50, 255), (56, 46, 32, 200))
    make_panel_tex("INV_SLOT_HIGHLIGHTED.PNG", 64, 64, (44, 36, 24, 230), (212, 164, 72, 255), (144, 110, 48, 220))
    make_panel_tex("INV_SLOT_EQUIPPED.PNG", 64, 64, (28, 40, 30, 230), (116, 178, 96, 255), (64, 104, 54, 210))
    make_panel_tex("CONSOLE.PNG", 256, 128, (12, 14, 18, 224), (92, 76, 46, 235), (42, 36, 26, 180))
    make_panel_tex("FOCUS_HIGHLIGHT.PNG", 128, 32, (20, 22, 26, 185), (196, 152, 68, 235), (96, 74, 36, 160))
    make_panel_tex("U.PNG", 64, 64, (24, 26, 30, 210), (108, 86, 48, 225), (50, 42, 28, 180))

    # LOADING.PNG — reuse the twilight startscreen backdrop with a warm horizon glow.
    bg.save(tex_dir / "LOADING.PNG", optimize=True)

    # DEFAULT.PNG — subtle neutral stone-plaster fallback (never ugly checkerboard).
    dn = 64
    dimg = Image.new("RGBA", (dn, dn), (168, 164, 156, 255))
    dpx = dimg.load()
    for y in range(dn):
        for x in range(dn):
            n = (_fbm(x / dn, y / dn, 4, 3, 55) - 0.5) * 26.0
            r = int(max(0, min(255, 166 + n)))
            g = int(max(0, min(255, 162 + n)))
            b = int(max(0, min(255, 154 + n)))
            dpx[x, y] = (r, g, b, 255)
    dimg.save(tex_dir / "DEFAULT.PNG", optimize=True)


def build_sky_textures(tex_dir: Path) -> None:
    tex_dir.mkdir(parents=True, exist_ok=True)
    n = 128

    def make_clouds(name: str, seed: int, thresh: float, alpha_scale: float) -> None:
        img = Image.new("RGBA", (n, n), (255, 255, 255, 0))
        px = img.load()
        for y in range(n):
            v = y / n
            for x in range(n):
                u = x / n
                val = _fbm(u, v, 4, 4, seed)
                a = max(0.0, min(1.0, (val - thresh) / max(1e-3, 1.0 - thresh)))
                shade = int(225 + 30 * a)
                px[x, y] = (shade, shade, min(255, shade + 4), int(a * alpha_scale * 255))
        img.save(tex_dir / name, optimize=True)

    make_clouds("SKYDAY_LAYER0_A0.PNG", 101, 0.42, 0.85)
    make_clouds("SKYDAY_LAYER1_A0.PNG", 202, 0.50, 0.55)
    make_clouds("SKYNIGHT_LAYER1_A0.PNG", 303, 0.48, 0.45)

    # Starfield layer for night sky.
    stars = Image.new("RGBA", (n, n), (12, 16, 28, 255))
    spx = stars.load()
    for y in range(n):
        for x in range(n):
            h = _hash2(x, y, 777)
            if h > 0.992:
                b = int(170 + (h - 0.992) / 0.008 * 85)
                spx[x, y] = (b, b, min(255, b + 12), 255)
    stars.save(tex_dir / "SKYNIGHT_LAYER0_A0.PNG", optimize=True)

    # Soft radial discs for sun and moon.
    for name, tint in (("UNSUN5.PNG", (255, 244, 210)), ("MOON.PNG", (222, 230, 246))):
        sz = 64
        disc = Image.new("RGBA", (sz, sz), (*tint, 0))
        dpx = disc.load()
        for y in range(sz):
            dy = (y - sz * 0.5) / (sz * 0.45)
            for x in range(sz):
                dx = (x - sz * 0.5) / (sz * 0.45)
                r2 = dx * dx + dy * dy
                if r2 < 1.0:
                    a = int(max(0.0, min(1.0, (1.0 - r2) ** 1.6)) * 255)
                    dpx[x, y] = (*tint, a)
        disc.save(tex_dir / name, optimize=True)


def main(argv: Iterable[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Build assets/engine-core open asset package.")
    parser.add_argument("--out", default="assets/engine-core", help="Output directory")
    parser.add_argument("--font", default=None, help="Explicit TTF/TTC font path")
    args = parser.parse_args(list(argv) if argv is not None else None)

    out_dir = Path(args.out)
    font_path = find_font_path(args.font)
    build_font_atlas(out_dir, font_path)
    build_ui_textures(out_dir / "textures")
    build_sky_textures(out_dir / "textures")

    total = sum(p.stat().st_size for p in out_dir.rglob("*") if p.is_file())
    print(f"Built engine-core in {out_dir} using {font_path.name} ({total / 1024:.1f} KiB total)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
