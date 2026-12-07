"""Recipe schema and loader for `flora.json` (both `grass_pack` and standalone `vob` targets)."""
from __future__ import annotations

import json
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

VALID_TARGETS = ("grass_pack", "vob")
VALID_ROUTES = ("trellis2", "lacy_photo")
VALID_REFINERS = ("none", "direct3d_v3")


@dataclass
class SpeciesSpec:
    name: str
    route: str = "trellis2"
    refiner: str = "none"
    refiner_resolution: int = 1024
    refiner_max_tokens: int = 100_000
    concept: Path | None = None
    strip_shadow: bool = False
    is_flower: bool = False
    bury_frac: float = 0.04
    height_m: float = 0.65
    lod0_faces: int = 5400
    lod1_faces: int = 2200
    # Standalone vob metadata (used when target == "vob")
    visual: str = ""
    slug: str = ""
    two_sided: bool = True
    min_y_m: float | None = None
    clean_shards: bool = False
    vob_tex_size: int = 1024


@dataclass
class FloraRecipe:
    target: str  # "grass_pack" | "vob"
    name: str
    recipe_dir: Path
    species: list[SpeciesSpec] = field(default_factory=list)
    scans_dir: Path | None = None
    gpu_host: str = "dev-ubuntu"
    remote_dir: str = "~/gothic-ai/mesh3d/tmp/flora_pipeline"
    likeness_url: str | None = None
    trellis_seed: int = 42
    trellis_resolution: str = "1024_cascade"


def _resolve_opt_path(base: Path, raw: str | None) -> Path | None:
    if not raw:
        return None
    p = Path(raw).expanduser()
    return p if p.is_absolute() else (base / p).resolve()


def load_recipe(path: Path) -> FloraRecipe:
    recipe_path = Path(path).expanduser().resolve()
    data: dict[str, Any] = json.loads(recipe_path.read_text(encoding="utf-8"))
    target = str(data.get("target", "vob")).strip().lower()
    if target not in VALID_TARGETS:
        raise ValueError(f"flora.json target must be one of {VALID_TARGETS}, got {target!r}")
    rdir = recipe_path.parent
    raw_species = data.get("species")
    if target == "vob" and not raw_species:
        # Shorthand single-vob recipe at top level
        raw_species = [data]
    if not isinstance(raw_species, list) or not raw_species:
        raise ValueError("flora.json must define a non-empty 'species' list (or top-level vob fields)")

    specs: list[SpeciesSpec] = []
    for item in raw_species:
        route = str(item.get("route", "trellis2")).strip().lower()
        if route not in VALID_ROUTES:
            raise ValueError(f"Unsupported species route {route!r}; expected {VALID_ROUTES}")
        refiner = str(item.get("refiner", data.get("refiner", "none"))).strip().lower()
        if refiner not in VALID_REFINERS:
            raise ValueError(f"Unsupported species refiner {refiner!r}; expected {VALID_REFINERS}")
        sp_name = str(item["name"]).strip()
        slug = str(item.get("slug") or f"flora-{sp_name.lower().replace('_', '-')}")
        visual = str(item.get("visual") or sp_name.upper())
        specs.append(SpeciesSpec(
            name=sp_name,
            route=route,
            refiner=refiner,
            refiner_resolution=int(item.get("refiner_resolution", data.get("refiner_resolution", 1024))),
            refiner_max_tokens=int(item.get("refiner_max_tokens", data.get("refiner_max_tokens", 100_000))),
            concept=_resolve_opt_path(rdir, item.get("concept")),
            strip_shadow=bool(item.get("strip_shadow", False)),
            is_flower=bool(item.get("is_flower", False)),
            bury_frac=float(item.get("bury_frac", 0.04)),
            height_m=float(item.get("height_m", 0.65)),
            lod0_faces=int(item.get("lod0_faces", 5400)),
            lod1_faces=int(item.get("lod1_faces", 2200)),
            visual=visual,
            slug=slug,
            two_sided=bool(item.get("two_sided", True)),
            min_y_m=(float(item["min_y_m"]) if item.get("min_y_m") is not None else None),
            clean_shards=bool(item.get("clean_shards", data.get("clean_shards", False))),
            vob_tex_size=int(item.get("vob_tex_size", data.get("vob_tex_size", 1024))),
        ))

    return FloraRecipe(
        target=target,
        name=str(data.get("name") or recipe_path.stem),
        recipe_dir=rdir,
        species=specs,
        scans_dir=_resolve_opt_path(rdir, data.get("scans_dir")),
        gpu_host=str(data.get("gpu_host", "dev-ubuntu")),
        remote_dir=str(data.get("remote_dir", "~/gothic-ai/mesh3d/tmp/flora_pipeline")),
        likeness_url=data.get("likeness_url"),
        trellis_seed=int(data.get("trellis_seed", 42)),
        trellis_resolution=str(data.get("trellis_resolution", "1024_cascade")),
    )
