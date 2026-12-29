"""Black-box acceptance and unit tests for scripts/nanite_phase0_telemetry.py
and scripts/windows/run_perf_1440p.ps1 (Phase 0 telemetry & 1440p launcher).
"""
from __future__ import annotations

import csv
import json
import re
import subprocess
import sys
from pathlib import Path

import pytest

REPO_ROOT = Path(__file__).resolve().parents[2]
SCRIPT_PATH = REPO_ROOT / "scripts" / "nanite_phase0_telemetry.py"
PS1_PATH = REPO_ROOT / "scripts" / "windows" / "run_perf_1440p.ps1"

sys.path.insert(0, str(SCRIPT_PATH.parent))
import nanite_phase0_telemetry as npt


PROFILE_HEADER = [
    "attempt",
    "cmd_id",
    "dt",
    "segment",
    "frame",
    "begin_ns",
    "observer_ns",
    "end_ns",
    "outcome",
    "flags",
    "overflow",
    "gpu_ns",
    "gpu_done",
    "gpu_buffers",
    "triangles",
    "geometry_done",
    "main_clusters",
    "main_meshlets",
    "rt_tlas_builds",
    "rt_dirty_slots",
    "gi_probes_live",
    "gi_probes_traced",
]

GPU_HEADER = ["attempt", "cmd_id", "segment", "frame", "encoder", "labels", "gpu_ns", "valid"]


def _write_csv(path: Path, header: list[str], rows: list[list]) -> None:
    with path.open("w", newline="", encoding="utf-8") as stream:
        writer = csv.writer(stream)
        writer.writerow(header)
        writer.writerows(rows)


def _make_profile_rows(
    segment: str,
    count: int,
    *,
    start_attempt: int = 1,
    start_ns: int = 1_000_000_000,
    step_ns: int = 10_000_000,
    gpu_ns: int = 5_000_000,
    overflow: int = 0,
) -> list[list]:
    rows = []
    for i in range(count):
        att = start_attempt + i
        begin = start_ns + i * step_ns
        end = begin + 2_000_000
        rows.append([
            att,
            0,
            16_666_667,
            segment,
            att,
            begin,
            begin + 500_000,
            end,
            1,
            0,
            overflow,
            gpu_ns,
            1,
            1,
            1_200_000,
            1,
            4200,
            18000,
            1 if i % 2 == 0 else 0,
            3 if i % 2 == 0 else 0,
            512,
            16,
        ])
    return rows


def _make_base_run(
    run_dir: Path,
    *,
    drawable: str = "2560x1440",
    segment: str = "perf-highpoly/view-1-closeup",
    vis0_ns: int = 600_000,
    vis1_ns: int = 900_000,
    gbuf_ns: int = 2_000_000,
    overflow: int = 0,
    with_nvidia_smi: bool = True,
    with_streaming: bool = True,
) -> None:
    run_dir.mkdir(parents=True, exist_ok=True)
    # 4 submitted frames -> 3 complete intervals, 4 GPU-profiled attempts
    prof_rows = _make_profile_rows(segment, 4, overflow=overflow)
    _write_csv(run_dir / "frameprofile.csv", PROFILE_HEADER, prof_rows)

    gpu_rows = []
    for i in range(4):
        att = i + 1
        # Intentional out-of-row-order encoders to verify sorting by (encoder, row_index)
        gpu_rows.append([att, 0, segment, att, 5, "GBuffer", gbuf_ns // 2, 1])
        gpu_rows.append([att, 0, segment, att, 1, "Visibility", vis0_ns, 1])
        gpu_rows.append([att, 0, segment, att, 3, "Visibility", vis1_ns, 1])
        gpu_rows.append([att, 0, segment, att, 2, "HiZ-mip", 150_000, 1])
        gpu_rows.append([att, 0, segment, att, 4, "VSM-pages", 250_000, 1])
        gpu_rows.append([att, 0, segment, att, 6, "GBuffer", gbuf_ns // 2, 1])
        gpu_rows.append([att, 0, segment, att, 7, "VSM-rendering", 350_000, 1])
        if i % 2 == 0:
            gpu_rows.append([att, 0, segment, att, 8, "RT-TLAS", 400_000, 1])
        gpu_rows.append([att, 0, segment, att, 9, "GI-Trace", 500_000, 1])
        gpu_rows.append([att, 0, segment, att, 10, "GI-Lighting", 300_000, 1])
        gpu_rows.append([att, 0, segment, att, 11, "Tonemapping", 100_000, 1])
    _write_csv(run_dir / "frameprofile.csv.gpu.csv", GPU_HEADER, gpu_rows)

    log_lines = [
        "[bench] drawable 800x600",
        f"[bench] drawable {drawable}",
        "[loadprobe] stage=world_loaded gpu_mb=3456.5 rss_mb=2100.0",
        "render: rt scene reason=update instances=120 blas=45 triangles=84000000 tlas_bytes=4194304 blas_bytes=536870912",
        "render: rt landscape slots=16 triangles=7560000 blas_bytes=67108864",
        "[cluster-lod] live_geom_bytes=134217728 reserved_geom_bytes=268435456 live_meshlets=65536",
        "[bench] done",
    ]
    (run_dir / "log.txt").write_text("\n".join(log_lines) + "\n", encoding="utf-8")

    # Note: no streaming_end row for perf-highpoly/* (matching testbench_exec.cpp)
    (run_dir / "events.jsonl").write_text(
        json.dumps({"kind": "perf_segment", "segment": segment}) + "\n",
        encoding="utf-8",
    )

    if with_streaming:
        _write_csv(
            run_dir / "streaming.csv",
            ["live_geom_bytes", "reserved_geom_bytes", "live_meshlets", "tile_meshlets", "gpu_bytes"],
            [
                [100_000_000, 268_435_456, 40000, 1200, 3_200_000_000],
                [134_217_728, 268_435_456, 65536, 1400, 3_624_419_328],
            ],
        )

    if with_nvidia_smi:
        (run_dir / "nvidia-smi.csv").write_text(
            "\n".join([
                "timestamp, memory.used [MiB], memory.free [MiB], temperature.gpu, clocks.current.sm [MHz], utilization.gpu [%]",
                "2026/12/06 16:00:00.000, 4100, 6140, 62, 1890, 95",
                "2026/12/06 16:00:00.250, 4620, 5620, [N/A], [Not Supported], 99",
                "2026/12/06 16:00:00.500, , 5600, 64, 1920, NaN",
            ]) + "\n",
            encoding="utf-8",
        )


def test_visibility_split_per_attempt_summation_and_invalid_rows(tmp_path):
    run_dir = tmp_path / "run_split"
    run_dir.mkdir()
    seg = "perf-highpoly/view-1-closeup"
    _write_csv(run_dir / "frameprofile.csv", PROFILE_HEADER, _make_profile_rows(seg, 4))

    # Attempt 1: Visibility#0 valid (0.4 ms), Visibility#1 valid (0.8 ms), 2x GBuffer (1.0 + 2.0 = 3.0 ms)
    # Attempt 2: Visibility#0 INVALID (valid=0), Visibility#1 valid (1.2 ms), 2x GBuffer (2.0 + 3.0 = 5.0 ms)
    # Attempt 3: Visibility#0 valid (0.6 ms), Visibility#1 valid (1.0 ms), 1x GBuffer (4.0 ms)
    # Attempt 4: Visibility#0 valid (0.8 ms), Visibility#1 INVALID (valid=0), 1x GBuffer (1.0 ms)
    gpu_rows = [
        [1, 0, seg, 1, 0, "Visibility", 400_000, 1],
        [1, 0, seg, 1, 1, "Visibility", 800_000, 1],
        [1, 0, seg, 1, 2, "GBuffer", 1_000_000, 1],
        [1, 0, seg, 1, 3, "GBuffer", 2_000_000, 1],
        [1, 0, seg, 1, 4, "RT-TLAS", 500_000, 1],

        [2, 0, seg, 2, 0, "Visibility", 9_999_000, 0],  # invalid Visibility#0 must NOT promote Visibility#1 to #0
        [2, 0, seg, 2, 1, "Visibility", 1_200_000, 1],
        [2, 0, seg, 2, 2, "GBuffer-Objects", 2_000_000, 1],
        [2, 0, seg, 2, 3, "GBuffer-Landscape", 3_000_000, 1],

        [3, 0, seg, 3, 0, "Visibility", 600_000, 1],
        [3, 0, seg, 3, 1, "Visibility", 1_000_000, 1],
        [3, 0, seg, 3, 2, "GBuffer", 4_000_000, 1],

        [4, 0, seg, 4, 0, "Visibility", 800_000, 1],
        [4, 0, seg, 4, 1, "Visibility", 7_777_000, 0],
        [4, 0, seg, 4, 2, "GBuffer-Impostors", 1_000_000, 1],
    ]
    _write_csv(run_dir / "frameprofile.csv.gpu.csv", GPU_HEADER, gpu_rows)
    (run_dir / "log.txt").write_text("[bench] drawable 2560x1440\n[bench] done\n", encoding="utf-8")

    summary = npt.summarize_run(run_dir)
    assert summary["gpu_passes_summary"]["valid_rows"] == 13
    assert summary["gpu_passes_summary"]["invalid_rows"] == 2
    assert summary["overall"]["invalid_gpu_rows"] == 2

    cats = summary["segments"][seg]["categories"]
    # Visibility#0 active values: [0.4, 0.6, 0.8] -> mean 0.6, p50 0.6, max 0.8
    assert cats["Visibility#0"]["active_frames"] == 3
    assert cats["Visibility#0"]["stats"]["mean"] == pytest.approx(0.6)
    assert cats["Visibility#0"]["stats"]["p50"] == pytest.approx(0.6)
    assert cats["Visibility#0"]["stats"]["max"] == pytest.approx(0.8)

    # Visibility#1 active values: [0.8, 1.2, 1.0] -> mean 1.0, p50 1.0, max 1.2
    assert cats["Visibility#1"]["active_frames"] == 3
    assert cats["Visibility#1"]["stats"]["mean"] == pytest.approx(1.0)
    assert cats["Visibility#1"]["stats"]["p50"] == pytest.approx(1.0)
    assert cats["Visibility#1"]["stats"]["max"] == pytest.approx(1.2)

    # GBuffer per-attempt sums: [3.0, 5.0, 4.0, 1.0] -> sorted [1.0, 3.0, 4.0, 5.0]
    # mean = 3.25, p50 = 3.5, max = 5.0 (NOT split dispatches [1, 1, 2, 2, 3, 4]!)
    assert cats["GBuffer"]["active_frames"] == 4
    assert cats["GBuffer"]["stats"]["mean"] == pytest.approx(3.25)
    assert cats["GBuffer"]["stats"]["p50"] == pytest.approx(3.5)
    assert cats["GBuffer"]["stats"]["max"] == pytest.approx(5.0)

    # RT-TLAS conditional vs unconditional: [0.5] out of 4 frames
    rt = cats["RT-TLAS"]
    assert rt["present"] is True
    assert rt["active_frames"] == 1
    assert rt["total_frames"] == 4
    assert rt["occurrence_rate"] == pytest.approx(0.25)
    assert rt["conditional"]["mean"] == pytest.approx(0.5)
    assert rt["unconditional"]["mean"] == pytest.approx(0.125)
    assert rt["unconditional"]["p50"] == pytest.approx(0.0)

    # Missing categories (HiZ, VSM, GI) handled gracefully
    assert cats["HiZ"]["present"] is False
    assert cats["HiZ"]["stats"] is None
    assert cats["VSM"]["present"] is False
    assert cats["GI"]["present"] is False

    md = npt.render_markdown(summary)
    assert "1/4 (25.0%), 0.500 / 0.500" in md
    assert "invalid=`2`" in md


def test_resolution_zero_valid_rows_and_overflow_errors(tmp_path):
    # 1. Wrong resolution: 800x600 fails
    bad_res = tmp_path / "bad_res"
    _make_base_run(bad_res, drawable="800x600")
    with pytest.raises(ValueError, match="2560x1440.*800x600"):
        npt.summarize_run(bad_res)

    # 2. Zero valid == 1 rows in .gpu.csv fails cleanly
    zero_valid = tmp_path / "zero_valid"
    _make_base_run(zero_valid)
    _write_csv(
        zero_valid / "frameprofile.csv.gpu.csv",
        GPU_HEADER,
        [[1, 0, "perf-highpoly/view-1-closeup", 1, 0, "Visibility", 500_000, 0]],
    )
    with pytest.raises(ValueError, match="zero valid == 1"):
        npt.summarize_run(zero_valid)

    # 3. overflow != 0 fails cleanly
    overflow_dir = tmp_path / "overflow"
    _make_base_run(overflow_dir, overflow=3)
    with pytest.raises(ValueError, match="overflow 3"):
        npt.summarize_run(overflow_dir)

    # 4. Missing .gpu.csv fails cleanly
    no_gpu = tmp_path / "no_gpu"
    _make_base_run(no_gpu)
    (no_gpu / "frameprofile.csv.gpu.csv").unlink()
    with pytest.raises(ValueError, match="missing frameprofile.csv.gpu.csv"):
        npt.summarize_run(no_gpu)


def test_nvidia_smi_na_and_vram_extraction_without_streaming_end(tmp_path):
    run_dir = tmp_path / "vram_run"
    _make_base_run(run_dir, with_nvidia_smi=True, with_streaming=True)
    summary = npt.summarize_run(run_dir)

    assert summary["drawable_verified"] is True
    assert summary["bench_done"] is True
    vram = summary["vram"]
    smi = vram["nvidia_smi"]
    assert smi["samples"] == 3
    assert smi["memory_used_mib"]["valid_samples"] == 2
    assert smi["memory_used_mib"]["peak"] == pytest.approx(4620.0)
    assert smi["memory_used_mib"]["mean"] == pytest.approx(4360.0)
    assert smi["memory_free_mib"]["min"] == pytest.approx(5600.0)
    assert smi["temperature_c"]["valid_samples"] == 2
    assert smi["temperature_c"]["max"] == pytest.approx(64.0)
    assert smi["clocks_sm_mhz"]["valid_samples"] == 2
    assert smi["clocks_sm_mhz"]["mean"] == pytest.approx(1905.0)
    assert smi["utilization_gpu_pct"]["valid_samples"] == 2

    assert vram["loadprobe"]["gpu_mb"]["peak"] == pytest.approx(3456.5)
    assert vram["rt_scene"]["blas_bytes"]["peak"] == 536870912
    assert vram["rt_scene"]["tlas_bytes"]["peak"] == 4194304
    assert vram["rt_scene"]["triangles"]["peak"] == 84_000_000
    assert vram["rt_scene"]["landscape"]["blas_bytes"]["peak"] == 67108864
    assert vram["cluster_lod"]["live_meshlets"]["peak"] == 65536
    assert vram["streaming"]["streaming_csv"]["tile_meshlets"]["peak"] == 1400.0


def test_cli_paired_lod_off_ablation_and_confound_note(tmp_path):
    lod_on_dir = tmp_path / "lod_on"
    lod_off_dir = tmp_path / "lod_off"
    _make_base_run(lod_on_dir, vis0_ns=750_000, vis1_ns=900_000, gbuf_ns=1_800_000)
    _make_base_run(lod_off_dir, vis0_ns=500_000, vis1_ns=950_000, gbuf_ns=3_400_000)

    json_out = tmp_path / "out" / "telemetry.json"
    md_out = tmp_path / "out" / "telemetry.md"
    proc = subprocess.run(
        [
            sys.executable,
            str(SCRIPT_PATH),
            "summarize",
            str(lod_on_dir),
            "--lod-off-dir",
            str(lod_off_dir),
            "--json",
            str(json_out),
            "--md",
            str(md_out),
        ],
        capture_output=True,
        text=True,
        check=False,
    )
    assert proc.returncode == 0, f"stderr={proc.stderr}"

    payload = json.loads(json_out.read_text(encoding="utf-8"))
    ab = payload["lod_ablation"]
    assert "V_HiZ" in ab["confound_note"]
    assert "readHierarchy=false" in ab["confound_note"]
    assert ab["overall"]["delta_visibility0_ms"]["mean"] == pytest.approx(0.25)
    assert ab["overall"]["delta_visibility1_ms"]["mean"] == pytest.approx(-0.05)
    assert ab["overall"]["delta_gbuffer_ms"]["mean"] == pytest.approx(-1.6)

    md_text = md_out.read_text(encoding="utf-8")
    assert "Paired Visibility / Hierarchy Ablation" in md_text
    assert "V_HiZ" in md_text
    assert "+0.250 / +0.250" in md_text


def test_compare_lod_runs_rejects_mismatched_and_empty_segments(tmp_path):
    market_dir = tmp_path / "market_lod1"
    forest_dir = tmp_path / "forest_lod0"
    _make_base_run(market_dir, segment="perf-market/view-1")
    _make_base_run(forest_dir, segment="perf-forest/view-1")

    market_sum = npt.summarize_run(market_dir)
    forest_sum = npt.summarize_run(forest_dir)

    with pytest.raises(ValueError, match="mismatched or empty LOD ablation segments"):
        npt.compare_lod_runs(market_sum, forest_sum)

    empty_on = dict(market_sum, segments={})
    empty_off = dict(forest_sum, segments={})
    with pytest.raises(ValueError, match="mismatched or empty LOD ablation segments"):
        npt.compare_lod_runs(empty_on, forest_sum)
    with pytest.raises(ValueError, match="mismatched or empty LOD ablation segments"):
        npt.compare_lod_runs(market_sum, empty_off)

    proc = subprocess.run(
        [
            sys.executable,
            str(SCRIPT_PATH),
            "summarize",
            str(market_dir),
            "--lod-off-dir",
            str(forest_dir),
        ],
        capture_output=True,
        text=True,
        check=False,
    )
    assert proc.returncode != 0
    assert "mismatched or empty LOD ablation segments" in proc.stderr


def test_run_perf_1440p_ps1_contracts():
    assert PS1_PATH.is_file()
    text = PS1_PATH.read_text(encoding="utf-8")

    # Pure ASCII & PowerShell 5.1 compatibility (no PS7 ?? operator)
    assert text.isascii(), "run_perf_1440p.ps1 must be pure ASCII"
    assert not re.search(r"\?\?", text), "PS7 ?? null-coalescing operator is forbidden in PS 5.1"

    # Never sets empty JIVAT_CONTENT="" or '' (PowerShell deletes env var!)
    assert not re.search(r"JIVAT_CONTENT[^\n]*=\s*(?:''|\"\")", text)
    assert "IsNullOrWhiteSpace($ContentDir)" in text

    # Required env vars & nvidia-smi 250 ms polling
    for required_token in (
        "ALSOFT_DRIVERS",
        "JIVAT_GPU_PASSES",
        "JIVAT_LOADPROBE",
        "JIVAT_FRAME_PROFILE",
        "JIVAT_BENCH_OUT",
        "JIVAT_BASE",
        "JIVAT_CONTENT",
        "JIVAT_CLUSTER_LOD",
        "JIVAT_FAR_TILES",
        "'-lms'",
        "[int]$PollMs = 250",
        "WS_POPUP",
        "SetWindowPos",
        "GetClientRect",
        "SetThreadDpiAwarenessContext([IntPtr](-4))",
        "SetThreadDpiAwarenessContext($previousDpiContext)",
        "zMaxFps=0",
        "vidResIndex=0",
        "[bench] drawable",
        "[int[]]$AllowedPostBenchExitCodes = @()",
        "post_bench_exit_allowed = [bool]$postBenchExitAllowed",
    ):
        assert required_token in text, f"missing contract token in run_perf_1440p.ps1: {required_token}"

    # AllowedPostBenchExitCodes contract: must verify bench completion, 1440p drawable,
    # no OOM/ragdoll_error/timeout, and non-empty frameprofile.csv + frameprofile.csv.gpu.csv.
    post_bench_block = re.search(
        r"\$postBenchExitAllowed\s*=\s*\((.*?)\r?\n[ \t]*\)",
        text,
        flags=re.DOTALL,
    )
    assert post_bench_block is not None, "missing $postBenchExitAllowed guard expression"
    guard_expr = post_bench_block.group(1)
    for guard_token in (
        "$AllowedPostBenchExitCodes -contains $exitCode",
        "$benchDone",
        "$drawableVerified",
        "-not $oomDetected",
        "-not $ragdollErrorDetected",
        "-not $timedOut",
        "$frameProfileReady",
        "$gpuProfileReady",
    ):
        assert guard_token in guard_expr, f"missing $postBenchExitAllowed guard condition: {guard_token}"
    assert "ragdoll_error_detected" in text
    assert "ragdoll arena failed:" in text
    assert "frameprofile.csv.gpu.csv" in text
    assert re.search(r"\$frameProfileReady\s*=.*\$frameProfilePath.*Length\s*-gt\s*0", text)
    assert re.search(r"\$gpuProfileReady\s*=.*\$gpuProfilePath.*Length\s*-gt\s*0", text)
    assert "($exitCode -ne 0 -and -not $postBenchExitAllowed) -or -not $benchDone" in text

    # Pre-run stale cleanup removes streaming, perf, events, and cadence sidecars.
    stale_block = re.search(
        r"foreach\s*\(\$stale\s+in\s+@\((.*?)\)\)",
        text,
        flags=re.DOTALL,
    )
    assert stale_block is not None, "missing $stale cleanup block"
    stale_list = stale_block.group(1)
    for artifact in (
        "streaming.csv",
        "perf.csv",
        "events.jsonl",
        "frameprofile.csv.cadence.csv",
    ):
        assert f"'{artifact}'" in stale_list, f"missing {artifact} in $stale cleanup list"
