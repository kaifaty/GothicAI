#!/usr/bin/env python3
"""End-to-end single-command flora pipeline (mirrors character_tool/head/ict/build_ict_head.py).

Supports BOTH targets declared in `flora.json`:
  - `target: "grass_pack"` : 10-species GrassField GFLM pack + 4K PBR DDS atlas (`materials/grass_flora_mesh/`)
  - `target: "vob"`        : standalone Gothic world plants/herbs/bushes (`meshes/<slug>/model.glb` + `materials/<slug>/*.dds`)

Stages:
  1. cutout    : Clean studio RGBA cutout + optional floor-shadow strip (`cutout_ref.py`)
  2. generate  : Route A -> TRELLIS.2-4B on dev-ubuntu (`generate_trellis.py`)
                 Route B -> True-3D lacy geometry + real photo macro scans (`build_lacy_species.py`)
  3. simplify  : 2-stage Garland-Heckbert QEM (CuMesh 40k on dev-ubuntu -> Blender sequential QEM `simplify_qem.py`)
  4. bake      : GPU cuBVH zero-miss PBR bake + 4K/1K DDS compression (`build_flora_mesh_pack.py` or `export_vob.py`)
  5. critic    : 3-Layer Automated Flora Critic (`verify_flora.py` + `flora_render_sheet.py` + DINOv2 + optional VLM)
  6. install   : Safe idempotent install into `<content_root>` (`flora_install.py`), gated on critic PASS/WARN

Usage:
  python3 build_flora.py <flora.json> <work_dir> <content_root> \
      [--skip-gen] [--skip-qem] [--skip-bake] [--skip-verify] \
      [--render-sheet] [--vlm] [--install] [--strict] [--force]
"""
from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path
from typing import Any

_HERE = Path(__file__).resolve().parent
_REPO_ROOT = _HERE.parents[2]
if str(_HERE) not in sys.path:
    sys.path.insert(0, str(_HERE))

import cutout_ref  # noqa: E402
import export_vob  # noqa: E402
import flora_install  # noqa: E402
import flora_recipe  # noqa: E402
import verify_flora  # noqa: E402


def _run(cmd: list[str]) -> None:
    print("RUN:", " ".join(cmd), flush=True)
    subprocess.run(cmd, check=True)


def _gpu_host(recipe):
    if recipe.gpu_host != "dev-ubuntu":
        return recipe.gpu_host
    return subprocess.check_output([_REPO_ROOT / "scripts/gq", "resolve", recipe.gpu_host], text=True).strip()


def _blender_bin() -> str:
    return os.environ.get("BLENDER", shutil.which("blender") or "/opt/homebrew/bin/blender")


def _stage_cutout(recipe: flora_recipe.FloraRecipe, work_dir: Path) -> dict[str, Path]:
    rgba_dir = work_dir / "rgba"
    rgba_dir.mkdir(parents=True, exist_ok=True)
    out: dict[str, Path] = {}
    for sp in recipe.species:
        if sp.route != "trellis2" or sp.concept is None:
            continue
        dst = rgba_dir / f"{sp.name}.png"
        if not dst.is_file():
            cutout_ref.cutout_reference(sp.concept, dst, strip_shadow=sp.strip_shadow)
        out[sp.name] = dst
    return out


def _stage_generate_remote(recipe: flora_recipe.FloraRecipe, work_dir: Path, rgba_map: dict[str, Path]) -> None:
    """Run Route A (TRELLIS.2 on dev-ubuntu) and/or Route B (lacy_photo) into work_dir."""
    trellis_species = [sp for sp in recipe.species if sp.route == "trellis2"]
    lacy_species = [sp for sp in recipe.species if sp.route == "lacy_photo"]

    if trellis_species:
        host = _gpu_host(recipe)
        rdir = recipe.remote_dir
        _run(["ssh", host, f"mkdir -p {rdir}/rgba {rdir}/raw {rdir}/refined"])
        needs_d3d = any(sp.refiner == "direct3d_v3" for sp in trellis_species)
        if needs_d3d:
            _run(["scp", "-q", str(_HERE / "refine_direct3d_v3.py"), f"{host}:~/gothic-ai/mesh3d/refine_direct3d_v3.py"])
        for sp in trellis_species:
            local_raw = work_dir / "raw" / sp.name / "raw.npz"
            if not local_raw.is_file():
                rgba_p = rgba_map.get(sp.name)
                if rgba_p is None or not rgba_p.is_file():
                    raise FileNotFoundError(f"Missing RGBA cutout for trellis2 species {sp.name!r}")
                _run(["scp", "-q", str(rgba_p), f"{host}:{rdir}/rgba/{sp.name}.png"])
                _run([
                    "ssh", host,
                    f"cd ~/gothic-ai/mesh3d && source .venv-trellis2/bin/activate && "
                    f"python generate_trellis.py --root ~/gothic-ai/mesh3d --model trellis2 "
                    f"--image {rdir}/rgba/{sp.name}.png "
                    f"--output {rdir}/raw/{sp.name} --seed {recipe.trellis_seed} "
                    f"--pipeline-type {recipe.trellis_resolution}",
                ])
            if sp.refiner == "direct3d_v3":
                # Stage 2b: latent-free SDF geometry refinement via Direct3D-V3 (MIT, ~5.6-6.1 GB peak VRAM)
                _run([
                    "ssh", host,
                    f"export PYTORCH_CUDA_ALLOC_CONF=expandable_segments:True && "
                    f"export PYTHONPATH=$HOME/gothic-ai/mesh3d/repos/Direct3D-V3 && "
                    f"$HOME/gothic-ai/mesh3d/.venv-direct3d-v3/bin/python $HOME/gothic-ai/mesh3d/refine_direct3d_v3.py "
                    f"--model $HOME/gothic-ai/mesh3d/models/Direct3D-V3 "
                    f"--raw-npz {rdir}/raw/{sp.name}/raw.npz "
                    f"--image {rdir}/rgba/{sp.name}.png --background-removed "
                    f"--out-dir {rdir}/refined/{sp.name} "
                    f"--resolution {sp.refiner_resolution} --max-tokens {sp.refiner_max_tokens} && "
                    f"cp -f {rdir}/refined/{sp.name}/raw.npz {rdir}/raw/{sp.name}/raw.npz",
                ])

    if lacy_species:
        if recipe.scans_dir is None or not recipe.scans_dir.is_dir():
            raise FileNotFoundError(f"Route 'lacy_photo' requires valid scans_dir in flora.json, got {recipe.scans_dir}")
        lacy_script = _REPO_ROOT / "scripts" / "content" / "grass" / "build_lacy_species.py"
        _run([
            sys.executable, str(lacy_script),
            "--out-dir", str(work_dir / "lacy_overrides"),
            "--scans-dir", str(recipe.scans_dir),
        ])


def _stage_qem(recipe: flora_recipe.FloraRecipe, work_dir: Path) -> None:
    """Two-stage QEM: GPU CuMesh 40k on dev-ubuntu -> local Blender sequential QEM LOD0/LOD1."""
    trellis_species = [sp for sp in recipe.species if sp.route == "trellis2"]
    if not trellis_species:
        return
    rdir = recipe.remote_dir
    mid_dir = work_dir / "mid40k"
    qem_dir = work_dir / "qem_lods"
    mid_dir.mkdir(parents=True, exist_ok=True)
    qem_dir.mkdir(parents=True, exist_ok=True)

    for sp in trellis_species:
        lod0_p = qem_dir / f"{sp.name}_lod0.npz"
        lod1_p = qem_dir / f"{sp.name}_lod1.npz"
        if lod0_p.is_file() and lod1_p.is_file():
            continue
        mid_p = mid_dir / f"{sp.name}_40k.npz"
        if not mid_p.is_file():
            host = _gpu_host(recipe)
            # Stage 3A: GPU CuMesh 40k + repair on dev-ubuntu (convert TRELLIS Z-up -> OpenGothic Y-up)
            _run([
                "ssh", host,
                f"mkdir -p {rdir}/mid40k && cd ~/gothic-ai/mesh3d && source .venv-trellis2/bin/activate && python - <<'PY'\n"
                f"import numpy as np, torch, cumesh\n"
                f"d = np.load('{rdir}/raw/{sp.name}/raw.npz')\n"
                f"vi = d['vertices'].astype(np.float32) if 'vertices' in d else d['v'].astype(np.float32)\n"
                f"fi = d['faces'].astype(np.int32) if 'faces' in d else d['f'].astype(np.int32)\n"
                f"vy = np.empty_like(vi); vy[:, 0] = vi[:, 0]; vy[:, 1] = vi[:, 2]; vy[:, 2] = -vi[:, 1]\n"
                f"m = cumesh.CuMesh()\n"
                f"m.init(torch.from_numpy(vy).cuda(), torch.from_numpy(fi).cuda())\n"
                f"m.remove_duplicate_faces(); m.repair_non_manifold_edges(); m.simplify(40000); m.repair_non_manifold_edges()\n"
                f"v, f = m.read()\n"
                f"np.savez('{rdir}/mid40k/{sp.name}_40k.npz', vertices=v.cpu().numpy(), faces=f.cpu().numpy())\n"
                f"PY",
            ])
            _run(["scp", "-q", f"{host}:{rdir}/mid40k/{sp.name}_40k.npz", str(mid_p)])

        # Stage 3B: Blender sequential Garland-Heckbert QEM
        _run([
            _blender_bin(), "-b", "--python-exit-code", "1", "-P", str(_HERE / "simplify_qem.py"), "--",
            "--in-npz", str(mid_p),
            "--out-lod0", str(lod0_p),
            "--out-lod1", str(lod1_p),
            "--lod0-faces", str(sp.lod0_faces),
            "--lod1-faces", str(sp.lod1_faces),
        ])


def _stage_bake_and_export(recipe: flora_recipe.FloraRecipe, work_dir: Path, staged_root: Path) -> None:
    if recipe.target == "grass_pack":
        host = _gpu_host(recipe)
        rdir = recipe.remote_dir
        pack_script = _REPO_ROOT / "scripts" / "content" / "grass" / "build_flora_mesh_pack.py"
        _run(["scp", "-q", str(pack_script), f"{host}:~/gothic-ai/mesh3d/build_flora_mesh_pack.py"])
        override_flag = ""
        if (work_dir / "lacy_overrides").is_dir():
            _run(["rsync", "-az", f"{work_dir / 'lacy_overrides'}/", f"{host}:{rdir}/lacy_overrides/"])
            override_flag = f"--override-dir {rdir}/lacy_overrides"
        if (work_dir / "qem_lods").is_dir():
            _run(["rsync", "-az", f"{work_dir / 'qem_lods'}/", f"{host}:{rdir}/qem_lods/"])
        _run([
            "ssh", host,
            f"cd ~/gothic-ai/mesh3d && source .venv-trellis2/bin/activate && "
            f"python build_flora_mesh_pack.py --raw-dir {rdir}/raw "
            f"--pre-simplified-dir {rdir}/qem_lods {override_flag} --out-dir {rdir}/pack",
        ])
        out_mat = staged_root / "materials" / "grass_flora_mesh"
        out_mat.mkdir(parents=True, exist_ok=True)
        _run(["rsync", "-az", f"{host}:{rdir}/pack/", f"{out_mat}/"])
        # Ensure 4K DDS maps are compressed locally if remote lacked character_tool.body.dds
        if not (out_mat / "albedo.dds").is_file() and (out_mat / "albedo.png").is_file():
            write_dds = export_vob._load_dds_writer()
            from PIL import Image
            import numpy as np
            for name, mode, lin_a in (("albedo", "RGB", False), ("normal", "RGB", False), ("orm", "RGBA", True)):
                arr = np.asarray(Image.open(out_mat / f"{name}.png").convert(mode), dtype=np.float32) / 255.0
                write_dds(out_mat / f"{name}.dds", arr, normal=False, linear_alpha=lin_a)
    else:
        # Standalone vob GPU cuBVH bake on dev-ubuntu for trellis2 species lacking local baked NPZ
        trellis_vobs = [
            sp for sp in recipe.species
            if sp.route == "trellis2" and not (work_dir / "baked" / f"{sp.name}_baked.npz").is_file()
        ]
        if trellis_vobs and (work_dir / "qem_lods").is_dir():
            host = _gpu_host(recipe)
            rdir = recipe.remote_dir
            pack_script = _REPO_ROOT / "scripts" / "content" / "grass" / "build_flora_mesh_pack.py"
            _run(["scp", "-q", str(pack_script), f"{host}:~/gothic-ai/mesh3d/build_flora_mesh_pack.py"])
            _run(["scp", "-q", str(_HERE / "bake_vob_pbr.py"), f"{host}:~/gothic-ai/mesh3d/bake_vob_pbr.py"])
            _run(["ssh", host, f"mkdir -p {rdir}/qem_lods {rdir}/baked"])
            _run(["rsync", "-az", f"{work_dir / 'qem_lods'}/", f"{host}:{rdir}/qem_lods/"])
            sp_names = " ".join(sp.name for sp in trellis_vobs)
            tex_sz = max(sp.vob_tex_size for sp in trellis_vobs)
            _run([
                "ssh", host,
                f"cd ~/gothic-ai/mesh3d && source .venv-trellis2/bin/activate && "
                f"python bake_vob_pbr.py --raw-dir {rdir}/raw --qem-dir {rdir}/qem_lods "
                f"--out-dir {rdir}/baked --tex-size {tex_sz} --species {sp_names}",
            ])
            (work_dir / "baked").mkdir(parents=True, exist_ok=True)
            _run(["rsync", "-az", f"{host}:{rdir}/baked/", f"{work_dir / 'baked'}/"])

        # Standalone vob export for each species in recipe
        for sp in recipe.species:
            npz_candidates = [
                work_dir / "lacy_overrides" / f"{sp.name}_lod0" / "override.npz",
                work_dir / "baked" / f"{sp.name}_baked.npz",
                work_dir / "baked" / f"{sp.name}_lod0.npz",
                work_dir / "qem_lods" / f"{sp.name}_lod0.npz",
            ]
            npz_p = next((p for p in npz_candidates if p.is_file()), None)
            if npz_p is None:
                raise FileNotFoundError(f"No baked NPZ found for vob species {sp.name!r} in {work_dir}")
            export_vob.export_vob_bundle(
                npz_p,
                staged_root,
                visual=sp.visual,
                slug=sp.slug,
                height_m=sp.height_m,
                bury_frac=sp.bury_frac,
                min_y_m=sp.min_y_m,
                two_sided=sp.two_sided,
                clean_shards=sp.clean_shards,
                albedo_path=work_dir / "baked" / f"{sp.name}_albedo.png",
                normal_path=work_dir / "baked" / f"{sp.name}_normal.png",
                orm_path=work_dir / "baked" / f"{sp.name}_orm.png",
            )


def _stage_verify(
    recipe: flora_recipe.FloraRecipe,
    work_dir: Path,
    staged_root: Path,
    *,
    render_sheet: bool,
    vlm: bool,
    no_neural: bool,
) -> dict[str, Any]:
    reports: list[dict[str, Any]] = []
    audit_root = work_dir / "audit"
    audit_root.mkdir(parents=True, exist_ok=True)

    for sp in recipe.species:
        sp_out = audit_root / sp.name
        v_argv: list[str] = ["--out", str(sp_out), "--label", f"{recipe.target}:{sp.name}"]
        if recipe.target == "grass_pack":
            gflm_p = staged_root / "materials" / "grass_flora_mesh"
            v_argv += ["--gflm", str(gflm_p / "meshes.bin"), "--species", sp.name]
            for m in ("albedo", "normal", "orm"):
                mp = gflm_p / f"{m}.png"
                if mp.is_file():
                    v_argv += [f"--{m}", str(mp)]
        else:
            v_argv += ["--glb", str(staged_root / "meshes" / sp.slug / "model.glb")]
            lod1_glb = staged_root / "meshes" / sp.slug / "model.lod1.glb"
            if lod1_glb.is_file():
                v_argv += ["--lod1-glb", str(lod1_glb)]
            mat_dir = staged_root / "materials" / sp.slug
            for m in ("albedo", "normal", "orm"):
                mp = mat_dir / f"{m}.png"
                if mp.is_file():
                    v_argv += [f"--{m}", str(mp)]
        if sp.concept is not None and sp.concept.is_file():
            v_argv += ["--concept", str(sp.concept)]
        if sp.is_flower:
            v_argv.append("--is-flower")
        if render_sheet:
            v_argv.append("--render-sheet")
        if vlm:
            v_argv.append("--vlm")
        if no_neural:
            v_argv.append("--no-neural")
        if recipe.likeness_url:
            v_argv += ["--likeness-url", recipe.likeness_url]

        rep = verify_flora.run_verify(verify_flora.parse_args(v_argv))
        reports.append(rep)

    overall = "PASS"
    if any(r["verdict"] == "FAIL" for r in reports):
        overall = "FAIL"
    elif any(r["verdict"] == "WARN" for r in reports):
        overall = "WARN"

    summary = {
        "recipe": recipe.name,
        "target": recipe.target,
        "verdict": overall,
        "species_reports": [
            {"subject": r["subject"], "verdict": r["verdict"], "counts": r["counts"], "diagnoses": r["diagnoses"]}
            for r in reports
        ],
    }
    (audit_root / "build_summary.json").write_text(json.dumps(summary, indent=2, ensure_ascii=False) + "\n")
    md_lines = [
        f"# Flora Build Audit Summary — `{recipe.name}` (`{recipe.target}`)",
        "",
        f"**Overall verdict:** `{overall}`",
        "",
        "| Species | Verdict | PASS | WARN | FAIL | Top Diagnosis |",
        "|---|---|---|---|---|---|",
    ]
    for r in reports:
        diag = r["diagnoses"][0]["code"] if r["diagnoses"] else "-"
        md_lines.append(
            f"| `{r['subject']}` | **{r['verdict']}** | {r['counts']['PASS']} | {r['counts']['WARN']} | {r['counts']['FAIL']} | `{diag}` |"
        )
    (audit_root / "build_summary.md").write_text("\n".join(md_lines) + "\n")
    return summary


def main(argv: list[str] | None = None) -> int:
    p = argparse.ArgumentParser(description="Unified GothicAI Flora Pipeline (GrassField pack + standalone vob)")
    p.add_argument("recipe", type=Path, help="Path to flora.json recipe")
    p.add_argument("work_dir", type=Path, help="Working directory for intermediate build/audit files")
    p.add_argument("content_root", type=Path, help="Target OPENGOTHIC_CONTENT directory (for --install)")
    p.add_argument("--skip-gen", action="store_true")
    p.add_argument("--skip-qem", action="store_true")
    p.add_argument("--skip-bake", action="store_true")
    p.add_argument("--skip-verify", action="store_true")
    p.add_argument("--render-sheet", action="store_true", help="Render 6-panel Blender audit sheets during verify")
    p.add_argument("--vlm", action="store_true", help="Enable Layer-3 VLM critic")
    p.add_argument("--no-neural", action="store_true", help="Skip Layer-2 remote DINOv2 critic")
    p.add_argument("--install", action="store_true", help="Install staged outputs into content_root when critic passes")
    p.add_argument("--strict", action="store_true", help="Treat critic WARN as blocking failure")
    p.add_argument("--force", action="store_true", help="Install even if critic reports FAIL")
    args = p.parse_args(argv)

    recipe = flora_recipe.load_recipe(args.recipe)
    work_dir = args.work_dir.expanduser().resolve()
    staged_root = work_dir / "staged"
    work_dir.mkdir(parents=True, exist_ok=True)
    staged_root.mkdir(parents=True, exist_ok=True)

    if not args.skip_gen:
        rgba_map = _stage_cutout(recipe, work_dir)
        _stage_generate_remote(recipe, work_dir, rgba_map)
    if not args.skip_qem:
        _stage_qem(recipe, work_dir)
    if not args.skip_bake:
        _stage_bake_and_export(recipe, work_dir, staged_root)

    verdict = "PASS"
    if not args.skip_verify:
        summary = _stage_verify(
            recipe, work_dir, staged_root,
            render_sheet=args.render_sheet, vlm=args.vlm, no_neural=args.no_neural,
        )
        verdict = summary["verdict"]
        print(f"[build_flora] critic overall verdict: {verdict} ({work_dir / 'audit' / 'build_summary.md'})", flush=True)

    blocked = (verdict == "FAIL") or (args.strict and verdict == "WARN")
    if blocked and not args.force:
        print(f"[build_flora] BLOCKED by flora critic ({verdict}); pass --force to override.", file=sys.stderr)
        return 1

    if args.install:
        res = flora_install.install_flora(staged_root, args.content_root)
        print(f"[build_flora] installed {len(res['actions'])} items -> {res['target']}", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
