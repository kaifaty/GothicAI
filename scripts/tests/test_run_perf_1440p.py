"""Acceptance and regression tests for scripts/windows/run_perf_1440p.ps1."""

from __future__ import annotations

import json
import os
import re
import shutil
import subprocess
from pathlib import Path

import pytest

REPO_ROOT = Path(__file__).resolve().parents[2]
PS1_PATH = REPO_ROOT / "scripts" / "windows" / "run_perf_1440p.ps1"

_PWSH_HARNESS = r"""
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version 2.0

$ps1Path = $env:TEST_PS1_PATH
$tokens = $null
$errors = $null
$ast = [System.Management.Automation.Language.Parser]::ParseFile($ps1Path, [ref]$tokens, [ref]$errors)
if ($errors -and $errors.Count -gt 0) {
    $msg = ($errors | ForEach-Object { "$($_.Extent.StartLineNumber): $($_.Message)" }) -join '; '
    throw "PowerShell parse errors in ${ps1Path}: $msg"
}

$fnAsts = $ast.FindAll(
    { param($node) $node -is [System.Management.Automation.Language.FunctionDefinitionAst] },
    $false
)
foreach ($fnAst in $fnAsts) {
    Invoke-Expression $fnAst.Extent.Text
}

foreach ($requiredFn in @('Write-Utf8NoBom', 'Parse-OptionalDouble', 'Find-NvidiaSmi', 'Get-PerfRunInspection', 'Complete-PerfRun')) {
    if (-not (Get-Command $requiredFn -ErrorAction SilentlyContinue)) {
        throw "Missing expected top-level function: $requiredFn"
    }
}

[int[]]$allowedCodes = @()
if (-not [string]::IsNullOrWhiteSpace($env:TEST_ALLOWED_EXIT_CODES)) {
    $allowedCodes = [int[]]@($env:TEST_ALLOWED_EXIT_CODES -split ',' | ForEach-Object { [int]$_.Trim() })
}
[int]$exitCodeArg = [int]$env:TEST_EXIT_CODE
[bool]$timedOutArg = ($env:TEST_TIMED_OUT -eq '1')

$inspection = Get-PerfRunInspection `
    -OutDir $env:TEST_OUT_DIR `
    -RunDir $env:TEST_RUN_DIR `
    -Width 2560 `
    -Height 1440 `
    -ExitCode $exitCodeArg `
    -TimedOut $timedOutArg `
    -AllowedPostBenchExitCodes $allowedCodes

Complete-PerfRun `
    -Inspection $inspection `
    -OutDir $env:TEST_OUT_DIR `
    -ExePath 'C:\fake\Gothic2Notr.exe' `
    -GothicDir 'C:\fake\GothicII' `
    -BaseDir 'C:\fake\base' `
    -ContentDir 'C:\fake\content' `
    -BenchPath 'C:\fake\perf.bench' `
    -ExitCode $exitCodeArg `
    -TimedOut $timedOutArg
"""


def _write_synthetic_run(
    tmp_path: Path,
    *,
    log_text: str | None = "[bench] drawable 2560x1440\n",
    log_in_run_dir: bool = False,
    bench_log: str | None = "done\n",
    events_lines: list[dict | str] | None = None,
    with_profiles: bool = True,
) -> tuple[Path, Path]:
    out_dir = tmp_path / "out"
    run_dir = out_dir / "run"
    out_dir.mkdir(parents=True, exist_ok=True)
    run_dir.mkdir(parents=True, exist_ok=True)

    if log_text is not None:
        target = (run_dir / "log.txt") if log_in_run_dir else (out_dir / "log.txt")
        target.write_text(log_text, encoding="utf-8")

    if bench_log is not None:
        (out_dir / "bench.log").write_text(bench_log, encoding="utf-8")

    if events_lines is not None:
        serialized = [
            item if isinstance(item, str) else json.dumps(item)
            for item in events_lines
        ]
        (out_dir / "events.jsonl").write_text("\n".join(serialized) + "\n", encoding="utf-8")

    if with_profiles:
        (out_dir / "frameprofile.csv").write_text("attempt,frame\n1,1\n", encoding="utf-8")
        (out_dir / "frameprofile.csv.gpu.csv").write_text("attempt,encoder,gpu_ns,valid\n1,0,1000,1\n", encoding="utf-8")

    return out_dir, run_dir


def _run_pwsh_completion(
    out_dir: Path,
    run_dir: Path,
    *,
    exit_code: int = 0,
    allowed_exit_codes: tuple[int, ...] = (),
    timed_out: bool = False,
) -> tuple[subprocess.CompletedProcess[str], dict]:
    env = dict(
        os.environ,
        TEST_PS1_PATH=str(PS1_PATH),
        TEST_OUT_DIR=str(out_dir),
        TEST_RUN_DIR=str(run_dir),
        TEST_EXIT_CODE=str(exit_code),
        TEST_ALLOWED_EXIT_CODES=",".join(str(c) for c in allowed_exit_codes),
        TEST_TIMED_OUT="1" if timed_out else "0",
    )
    proc = subprocess.run(
        ["pwsh", "-NoProfile", "-NonInteractive", "-Command", _PWSH_HARNESS],
        env=env,
        capture_output=True,
        text=True,
        timeout=30,
        check=False,
    )
    meta_path = out_dir / "run_meta.json"
    assert meta_path.is_file(), f"run_meta.json missing; stdout={proc.stdout!r} stderr={proc.stderr!r}"
    meta = json.loads(meta_path.read_text(encoding="utf-8"))
    for list_field in ("drawable_history", "oom_reasons", "ragdoll_error_reasons"):
        assert isinstance(meta[list_field], list), (
            f"{list_field} must serialize as a JSON array, got {type(meta[list_field]).__name__}: {meta[list_field]!r}"
        )
    return proc, meta


def test_run_perf_1440p_static_ragdoll_error_contracts():
    assert PS1_PATH.is_file()
    text = PS1_PATH.read_text(encoding="utf-8")

    assert text.isascii(), "run_perf_1440p.ps1 must stay pure ASCII for PowerShell 5.1"
    assert not re.search(r"\?\?", text), "PS7 ?? null-coalescing operator is forbidden in PowerShell 5.1"

    for token in (
        "function Write-Utf8NoBom",
        "function Parse-OptionalDouble",
        "function Find-NvidiaSmi",
        "function Get-PerfRunInspection",
        "function Complete-PerfRun",
        "ragdoll arena failed:",
        "ragdoll_error",
        "ragdoll_error_detected = $ragdollErrorDetected",
        "ragdoll_error_reasons = $ragdollErrorReasonsArr",
        "-not $ragdollErrorDetected",
        "ragdoll_error=$ragdollErrorDetected",
    ):
        assert token in text, f"missing contract token in run_perf_1440p.ps1: {token}"

    # $ragdollErrorDetected gate must run before $drawableVerified and $benchDone gates.
    ragdoll_gate = text.index("if ($ragdollErrorDetected)")
    drawable_gate = text.index("if (-not $drawableVerified)")
    bench_gate = text.index("if (($exitCode -ne 0 -and -not $postBenchExitAllowed) -or -not $benchDone)")
    assert ragdoll_gate < drawable_gate < bench_gate


@pytest.mark.skipif(not shutil.which("pwsh"), reason="requires PowerShell")
def test_clean_scenario_succeeds(tmp_path):
    out_dir, run_dir = _write_synthetic_run(
        tmp_path,
        log_in_run_dir=True,
        events_lines=[
            {"t": 10, "seg": "perf-entry/view-1", "frame": 1, "kind": "perf_segment"},
            {"t": 20, "seg": "perf-entry/view-1", "frame": 2, "kind": "route_end"},
        ],
    )
    proc, meta = _run_pwsh_completion(out_dir, run_dir, exit_code=0)
    assert proc.returncode == 0, proc.stdout + proc.stderr
    assert (out_dir / "log.txt").is_file()
    assert meta["bench_done"] is True
    assert meta["drawable_verified"] is True
    assert meta["drawable_history"] == ["2560x1440"]
    assert meta["oom_reasons"] == []
    assert meta["ragdoll_error_detected"] is False
    assert meta["ragdoll_error_reasons"] == []
    assert meta["post_bench_exit_allowed"] is False


@pytest.mark.skipif(not shutil.which("pwsh"), reason="requires PowerShell")
def test_clean_scenario_with_allowed_post_bench_exit_code(tmp_path):
    out_dir, run_dir = _write_synthetic_run(
        tmp_path,
        events_lines=[{"t": 10, "seg": "perf-entry/view-1", "frame": 1, "kind": "perf_segment"}],
    )
    proc, meta = _run_pwsh_completion(
        out_dir,
        run_dir,
        exit_code=3,
        allowed_exit_codes=(3,),
    )
    assert proc.returncode == 0, proc.stdout + proc.stderr
    assert meta["exit_code"] == 3
    assert meta["bench_done"] is True
    assert meta["ragdoll_error_detected"] is False
    assert meta["post_bench_exit_allowed"] is True


@pytest.mark.skipif(not shutil.which("pwsh"), reason="requires PowerShell")
def test_clean_scenario_with_disallowed_nonzero_exit_code_fails(tmp_path):
    out_dir, run_dir = _write_synthetic_run(tmp_path)
    proc, meta = _run_pwsh_completion(
        out_dir,
        run_dir,
        exit_code=3,
        allowed_exit_codes=(),
    )
    assert proc.returncode != 0
    assert meta["exit_code"] == 3
    assert meta["post_bench_exit_allowed"] is False
    assert meta["ragdoll_error_detected"] is False


@pytest.mark.skipif(not shutil.which("pwsh"), reason="requires PowerShell")
def test_arena_abort_with_done_and_exit_zero_fails(tmp_path):
    reason = "perf sample could not arm app cadence"
    out_dir, run_dir = _write_synthetic_run(
        tmp_path,
        bench_log=f"ragdoll arena failed: {reason}\ndone\n",
        events_lines=[{"t": 100, "seg": "", "frame": 12, "kind": "ragdoll_error", "reason": reason}],
    )
    proc, meta = _run_pwsh_completion(out_dir, run_dir, exit_code=0)
    assert proc.returncode != 0
    assert "ragdoll_error" in proc.stderr
    assert reason in proc.stderr
    assert meta["bench_done"] is True
    assert meta["ragdoll_error_detected"] is True
    assert meta["post_bench_exit_allowed"] is False
    assert any(reason in entry for entry in meta["ragdoll_error_reasons"])


@pytest.mark.skipif(not shutil.which("pwsh"), reason="requires PowerShell")
def test_bench_log_only_ragdoll_arena_failed_with_done_fails(tmp_path):
    reason = "perf sample could not arm app cadence"
    out_dir, run_dir = _write_synthetic_run(
        tmp_path,
        bench_log=f"ragdoll arena failed: {reason}\ndone\n",
        events_lines=None,
    )
    proc, meta = _run_pwsh_completion(out_dir, run_dir, exit_code=0)
    assert proc.returncode != 0
    assert reason in proc.stderr
    assert meta["bench_done"] is True
    assert meta["ragdoll_error_detected"] is True
    assert isinstance(meta["ragdoll_error_reasons"], list)
    assert len(meta["ragdoll_error_reasons"]) == 1
    assert reason in meta["ragdoll_error_reasons"][0]


@pytest.mark.skipif(not shutil.which("pwsh"), reason="requires PowerShell")
@pytest.mark.parametrize(
    ("event_payload", "expected_text"),
    [
        (
            {"t": 100, "seg": "perf-entry/view-1", "frame": 12, "kind": "ragdoll_error", "reason": "actor missing"},
            "actor missing",
        ),
        (
            {"t": 101, "seg": "perf-entry/view-1", "frame": 13, "kind": "ragdoll_error", "command": "perf sample view-1"},
            "perf sample view-1",
        ),
    ],
)
def test_events_jsonl_only_ragdoll_error_reason_and_command(tmp_path, event_payload, expected_text):
    out_dir, run_dir = _write_synthetic_run(
        tmp_path,
        bench_log="done\n",
        events_lines=[event_payload],
    )
    proc, meta = _run_pwsh_completion(out_dir, run_dir, exit_code=0)
    assert proc.returncode != 0
    assert expected_text in proc.stderr
    assert meta["bench_done"] is True
    assert meta["ragdoll_error_detected"] is True
    assert isinstance(meta["ragdoll_error_reasons"], list)
    assert len(meta["ragdoll_error_reasons"]) == 1
    assert expected_text in meta["ragdoll_error_reasons"][0]


@pytest.mark.skipif(not shutil.which("pwsh"), reason="requires PowerShell")
def test_ragdoll_error_not_masked_by_allowed_post_bench_exit_code(tmp_path):
    reason = "perf sample could not arm app cadence"
    out_dir, run_dir = _write_synthetic_run(
        tmp_path,
        bench_log=f"ragdoll arena failed: {reason}\ndone\n",
        events_lines=[{"t": 100, "seg": "", "frame": 12, "kind": "ragdoll_error", "reason": reason}],
        with_profiles=True,
    )
    proc, meta = _run_pwsh_completion(
        out_dir,
        run_dir,
        exit_code=3,
        allowed_exit_codes=(3,),
    )
    assert proc.returncode != 0
    assert reason in proc.stderr
    assert meta["exit_code"] == 3
    assert meta["post_bench_exit_allowed"] is False
    assert meta["ragdoll_error_detected"] is True


@pytest.mark.skipif(not shutil.which("pwsh"), reason="requires PowerShell")
def test_benign_note_mentioning_ragdoll_error_does_not_fail(tmp_path):
    out_dir, run_dir = _write_synthetic_run(
        tmp_path,
        bench_log="done\n",
        events_lines=[
            {"t": 50, "seg": "", "frame": 1, "kind": "note", "text": "verifying ragdoll_error guard"},
        ],
    )
    proc, meta = _run_pwsh_completion(out_dir, run_dir, exit_code=0)
    assert proc.returncode == 0, proc.stdout + proc.stderr
    assert meta["bench_done"] is True
    assert meta["ragdoll_error_detected"] is False
    assert meta["ragdoll_error_reasons"] == []
