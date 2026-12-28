"""Offline checks for the Windows vanilla_line runner and its entry point."""
from __future__ import annotations

import hashlib
import importlib.util
import json
import os
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]


def load(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


runner = load("vanilla_line_runner_test", ROOT / "scripts" / "windows" / "vanilla_line_runner.py")
ryzen_win = load("ryzen_win_vanilla_line_test", ROOT / "scripts" / "ryzen_win.py")


def server_log(values: dict[str, str], *, started=True, summary=(12, 0), givens=None):
    lines = []
    if started:
        lines.append("20:44:08 I gothic_ai: scenario vanilla_line: checks started")
    for key, value in values.items():
        lines.append(f"20:46:33 I gothic_ai.scenarios: {key:<15} {value}")
    if givens is None:
        givens = {"model_off": "done", "givens_used": "done"}
    for key, value in givens.items():
        lines.append(f"20:46:33 I gothic_ai: scenario vanilla_line: {key}: {value}")
    if summary is not None:
        lines.append(f"20:46:33 I gothic_ai: scenario vanilla_line: "
                     f"{summary[0]} checks, {summary[1]} failed")
    return "\n".join(lines) + "\n"


def valid_values():
    values = {key: "done" for key in runner.REQUIRED_CHECKS}
    values.update({"passage_quest_1": "done (DIR_Q1 «Дрянь на дороге»)"})
    return values


def test_verify_real_server_log_format_and_failure_cases():
    values = valid_values()
    result = runner.verify_server_log(server_log(values, summary=(12, 0)))
    assert result["passed"] is True
    assert result["summary"] == {"checks": 12, "failed": 0}
    assert result["givens"] == {"model_off": "done", "givens_used": "done"}
    assert "passage_quest_1" in result["results"]
    assert "after_load" not in result["results"]

    # The real first log has exactly two failed checks and 12 result lines;
    # strict parsing keeps the two failures instead of silently accepting it.
    real_failed = dict(values)
    real_failed["vanilla_taken"] = "failed ({'fact': 'occasion', 'vanilla': {'from': 'open', 'to': 'running'}})"
    real_failed["vanilla_success"] = "failed ({'fact': 'occasion', 'vanilla': {'from': 'running', 'to': 'success'}})"
    first = runner.verify_server_log(server_log(real_failed, summary=(12, 2)))
    assert first["passed"] is False
    assert first["summary"] == {"checks": 12, "failed": 2}
    assert len(first["results"]) == 12
    assert first["results"]["passage_quest_1"].startswith("done")
    assert any("reported 2 failed checks" in item for item in first["failures"])
    assert not any("summary count" in item for item in first["failures"])

    # after_load is emitted by the scenario only when saving is refused.
    with_after_load = dict(values)
    with_after_load["after_load"] = "failed (the game refused the scenario's save)"
    refused = runner.verify_server_log(server_log(with_after_load, summary=(13, 1)))
    assert refused["passed"] is False
    assert any("after_load" in item for item in refused["failures"])
    unexpected = dict(values)
    unexpected["after_load"] = "done"
    assert runner.verify_server_log(server_log(unexpected, summary=(13, 0)))["passed"] is False

    missing = dict(values)
    missing.pop("line_after_load")
    failed = runner.verify_server_log(server_log(missing, summary=(len(missing), 0)))
    assert failed["passed"] is False and any("missing check line_after_load" in x for x in failed["failures"])

    bad = {**values, "book_after_load": "failed (lost)"}
    failed = runner.verify_server_log(server_log(bad, summary=(len(bad), 1)))
    assert failed["passed"] is False
    assert any("book_after_load" in x for x in failed["failures"])
    assert any("1 failed" in x for x in failed["failures"])

    mismatch = runner.verify_server_log(server_log(values, summary=(len(values) + 1, 0)))
    assert mismatch["passed"] is False and any("summary count" in x for x in mismatch["failures"])
    wrong_failed = runner.verify_server_log(server_log(values, summary=(len(values), 1)))
    assert wrong_failed["passed"] is False and any("!= parsed failed checks" in x for x in wrong_failed["failures"])
    no_started = runner.verify_server_log(server_log(values, started=False, summary=(len(values), 0)))
    assert no_started["passed"] is False
    no_given = runner.verify_server_log(server_log(values, summary=(len(values), 0),
                                                   givens={"model_off": "done"}))
    assert no_given["passed"] is False and any("givens_used" in x for x in no_given["failures"])
    model_failed = runner.verify_server_log(server_log(values, summary=(len(values), 0),
                                                      givens={"model_off": "failed ['call']",
                                                              "givens_used": "done"}))
    assert model_failed["passed"] is False
    duplicate = server_log(values, summary=(13, 0)).replace(
        "20:46:33 I gothic_ai: scenario vanilla_line: 13 checks",
        "20:46:33 I gothic_ai.scenarios: prepared        done\n"
        "20:46:33 I gothic_ai: scenario vanilla_line: 13 checks")
    assert runner.verify_server_log(duplicate)["passed"] is False
    earlier_failure = "20:46:30 I gothic_ai: scenario vanilla_line: model_off: failed\n"
    assert not runner.verify_server_log(earlier_failure + server_log(values))["passed"]

    # Non-real logger names or unanchored lines are not accepted as results.
    bogus = server_log(values, summary=None).replace("gothic_ai.scenarios:", "some.other.module:")
    parsed = runner.verify_server_log(bogus)
    assert parsed["results"] == {}


def test_base_problem_checks_format_manifest_and_native_catalog(tmp_path):
    base = tmp_path / "base"
    base.mkdir()
    formats = {"base": "a" * 64, "script_base": "native", "catalog_version": 10}
    meta = {"format": "gothic-base", "format_sha256": "a" * 64,
            "native_script_base": {"version": 3, "catalog_version": 10}}
    (base / "base.json").write_text(json.dumps(meta), encoding="utf-8")
    (base / "base-files.json").write_text("{}", encoding="utf-8")
    assert runner.base_problem(base, formats) is None

    meta["format_sha256"] = "b" * 64
    (base / "base.json").write_text(json.dumps(meta), encoding="utf-8")
    assert "does not match engine" in runner.base_problem(base, formats)

    meta["format_sha256"] = "a" * 64
    meta.pop("native_script_base")
    (base / "base.json").write_text(json.dumps(meta), encoding="utf-8")
    assert "native script catalog" in runner.base_problem(base, formats)

    meta["native_script_base"] = {"version": 3, "catalog_version": 9}
    (base / "base.json").write_text(json.dumps(meta), encoding="utf-8")
    assert "catalog 9" in runner.base_problem(base, formats)


def test_discover_base_uses_current_pointer_not_mtime(tmp_path, monkeypatch):
    cache = tmp_path / "cache"
    game = tmp_path / "Gothic II"
    game.mkdir()
    old = cache / ("1" * 64)
    new = cache / ("2" * 64)
    for path in (old, new):
        path.mkdir(parents=True)
        (path / "base-files.json").write_text("{}", encoding="utf-8")
    formats = {"base": "a" * 64, "script_base": "native", "catalog_version": 10}
    (old / "base.json").write_text(json.dumps({
        "format": "gothic-base", "format_sha256": "a" * 64, "fingerprint": "1" * 64,
        "native_script_base": {"version": 3, "catalog_version": 10}}), encoding="utf-8")
    (new / "base.json").write_text(json.dumps({
        "format": "gothic-base", "format_sha256": "a" * 64, "fingerprint": "2" * 64,
        "native_script_base": {"version": 3, "catalog_version": 10}}), encoding="utf-8")
    # Newer mtime on the non-pointed directory must not win.
    os.utime(old, (1, 1))
    os.utime(new, (2, 2))
    pointer_dir = cache / "current"
    pointer_dir.mkdir()
    pointer = pointer_dir / f"{hashlib.sha256(str(game.resolve()).encode()).hexdigest()}.json"
    pointer.write_text(json.dumps({
        "version": 1, "gothic": str(game.resolve()),
        "base": {"path": str(old), "fingerprint": "1" * 64},
        "native_base": {"path": str(new), "fingerprint": "2" * 64},
    }), encoding="utf-8")
    monkeypatch.delenv("JIVAT_BASE", raising=False)
    found, errors = runner.discover_base(None, formats, game, cache)
    assert not errors and found == new.resolve()

    formats["import_sha256"] = "9" * 64
    found, errors = runner.discover_base(None, formats, game, cache)
    assert found is None and any("different importer" in item for item in errors)

    # A foreign pointer must fail instead of scanning sibling directories.
    pointer.write_text(json.dumps({
        "version": 1, "gothic": str(tmp_path / "Other"),
        "native_base": {"path": str(old), "fingerprint": "1" * 64},
    }), encoding="utf-8")
    found, errors = runner.discover_base(None, formats, game, cache)
    assert found is None and any("pointer" in item for item in errors)

    # Explicit base remains valid even when the pointer is absent.
    pointer.unlink()
    found, errors = runner.discover_base(str(old), formats, game, cache)
    assert not errors and found == old.resolve()


def test_raw_log_hashes_cover_exact_bytes_and_result_dirs_never_overwrite(tmp_path):
    log = tmp_path / "log.txt"
    raw = b"line\r\n\xff\xfe invalid utf-8 bytes\r\n[ai] connected\r\n"
    log.write_bytes(raw)
    loaded = runner.read_log_bytes(log)
    assert loaded == raw
    assert hashlib.sha256(loaded).hexdigest() == hashlib.sha256(raw).hexdigest()
    assert runner.read_log_bytes(tmp_path / "missing.log") is None

    empty = tmp_path / "empty"
    runner.ensure_empty_dir(empty, "run")
    assert empty.is_dir()
    runner.ensure_empty_dir(empty, "run")  # still empty is allowed
    existing = empty / "result.json"
    existing.write_text("{\"other\": true}\n", encoding="utf-8")
    with pytest.raises(ValueError, match="must be empty"):
        runner.ensure_empty_dir(empty, "run")
    assert existing.read_text(encoding="utf-8") == "{\"other\": true}\n"
    with pytest.raises(ValueError, match="must be empty"):
        runner.run_scenario(
            type("Args", (), {"run_dir": str(empty), "timeout": 1, "port": 0,
                              "revision": None, "dirty": False, "diff_sha": None,
                              "manifest_sha": None})(),
            {"game_dir": str(tmp_path), "source_root": str(tmp_path)})


def test_run_scenario_reads_raw_logs_after_processes_close(tmp_path, monkeypatch):
    run_dir = tmp_path / "run"
    monkeypatch.setenv("JIVAT_BASE_CACHE", str(tmp_path / "shared-cache"))
    game_install = tmp_path / "game-install"
    (game_install / "Data").mkdir(parents=True)
    raw_server = server_log(valid_values(), summary=(12, 0)).encode("utf-8")
    raw_game_log = b"launcher\r\n"
    raw_engine_log = b"\xff\xfe engine bytes\r\n[ai] connected\r\n"
    raw_save = b"save-bytes"

    class FakeJob:
        def __init__(self, action):
            self.action = action
            self.done = False

        def terminate(self, code=1):
            if not self.done:
                self.done = True
                self.action()

        def close(self):
            pass

    class FakeProc:
        def __init__(self, code=None):
            self.returncode = code
            self.stopped = False

        def poll(self):
            return self.returncode

        def terminate(self):
            self.stopped = True
            self.returncode = 0

        def wait(self, timeout=None):
            self.stopped = True
            if self.returncode is None:
                self.returncode = 0
            return self.returncode

    game_proc = FakeProc(None)
    game_proc.poll = lambda: None if not game_proc.stopped else 0

    def write_game_outputs():
        (run_dir / "game").mkdir(parents=True, exist_ok=True)
        (run_dir / "game.log").write_bytes(raw_game_log)
        (run_dir / "game" / "log.txt").write_bytes(raw_engine_log)
        (run_dir / "game" / "world-components" / "save_slot_7.sav").write_bytes(raw_save)

    def start_child(command, cwd, env, log_path):
        assert env["JIVAT_BASE"] == info["base"]
        assert Path(env["JIVAT_BASE_CACHE"]) == run_dir.resolve() / "base-cache"
        if "serve" in command:
            return FakeProc(0), FakeJob(lambda: (run_dir / "server.log").write_bytes(raw_server))
        return game_proc, FakeJob(write_game_outputs)

    monkeypatch.setattr(runner, "_start_child", start_child)
    monkeypatch.setattr(runner, "_wait_port", lambda *a, **k: True)
    monkeypatch.setattr(runner, "_free_port", lambda: 55555)
    args = type("Args", (), {
        "run_dir": str(run_dir), "timeout": 10.0, "port": 0,
        "revision": "abc", "dirty": False, "diff_sha": "d" * 64,
        "manifest_sha": "m" * 64,
    })()
    info = {
        "game_dir": str(game_install), "source_root": str(tmp_path),
        "base": str(tmp_path / "base"), "storygraph_tool": str(tmp_path / "storygraph.exe"),
        "server_exe": str(tmp_path / "gothic-ai.exe"), "engine": str(tmp_path / "Gothic2Notr.exe"),
        "save": None, "save_sha256": None, "base_fingerprint": "b" * 64,
        "base_format": {"base": "a" * 64}, "engine_sha256": "e" * 64,
    }
    result, code = runner.run_scenario(args, info)
    assert code == 0, result["failures"]
    assert result["passed"] is True
    assert result["log_sha256"]["server.log"] == hashlib.sha256(raw_server).hexdigest()
    assert result["log_sha256"]["game.log"] == hashlib.sha256(raw_game_log).hexdigest()
    assert result["log_sha256"]["engine_log.txt"] == hashlib.sha256(raw_engine_log).hexdigest()
    assert result["log_bytes"] == {
        "server.log": len(raw_server),
        "game.log": len(raw_game_log),
        "engine_log.txt": len(raw_engine_log),
    }
    assert result["engine_log_has_ai_connected"] is True
    assert result["save_written"]["sha256"] == hashlib.sha256(raw_save).hexdigest()


def test_queue_timing_summary_reads_shared_journal(tmp_path):
    journal = tmp_path / "journal.jsonl"
    journal.write_text(
        json.dumps({"event": "finished", "owner": "other", "name": "e2e vanilla_line",
                    "time": 100.0, "wait": 1, "duration": 2}) + "\n"
        + json.dumps({"event": "finished", "owner": "wt", "name": "build",
                      "time": 101.0, "wait": 1, "duration": 2}) + "\n"
        + json.dumps({"event": "finished", "owner": "wt", "name": "e2e vanilla_line",
                      "id": "abc123", "time": 114.25, "wait": 3.5, "duration": 12.25,
                      "reason": "done", "code": 0, "submitted": 98.5, "start": 102.0,
                      "end": 114.25}) + "\n",
        encoding="utf-8",
    )
    timing = ryzen_win.queue_timing(tmp_path, "wt", 99.0)
    assert timing == {
        "id": "abc123", "wait_seconds": 3.5, "run_seconds": 12.25,
        "reason": "done", "code": 0, "submitted": 98.5, "start": 102.0, "end": 114.25,
    }
    assert ryzen_win.queue_timing(tmp_path, "wt", 200.0) is None
    env = ryzen_win.windows_gq_env("wt")
    assert env["GQ_OWNER"] == "wt" and env["GQ_PROFILE"] == "ryzen-win"
    assert "GQ_HOME" not in env or env["GQ_HOME"] == os.environ.get("GQ_HOME")


def test_vanilla_line_main_refuses_existing_run_directory(tmp_path):
    run_dir = tmp_path / "existing"
    run_dir.mkdir()
    marker = run_dir / "result.json"
    marker.write_text("{\"mine\": true}\n", encoding="utf-8")
    code = runner.main([
        "--source-root", str(tmp_path), "--engine", str(tmp_path / "none.exe"),
        "--game-dir", str(tmp_path / "game"), "--server-exe", str(tmp_path / "server.exe"),
        "--run-dir", str(run_dir),
    ])
    assert code == 2
    assert marker.read_text(encoding="utf-8") == "{\"mine\": true}\n"


def test_vanilla_line_cli_rejects_revision_override():
    with pytest.raises(SystemExit) as error:
        ryzen_win.main(["vanilla-line", "--revision", "deadbeef"])
    assert error.value.code == 2
    with pytest.raises(SystemExit):
        ryzen_win.main(["vanilla-line", "--host", "ryzen-win"])
    with pytest.raises(SystemExit):
        ryzen_win.main(["vanilla-line", "--new-game", "--save-file", "slot.sav"])


def test_runner_arguments_for_new_game_omit_save_and_include_revision():
    class Args:
        timeout = 420.0

    revision = {"revision": "abc123", "dirty": True, "diff_sha256": "d" * 64,
                "manifest_sha256": "m" * 64}
    argv = ryzen_win.runner_arguments(
        Args(), source_root="src", run_dir="run", game_dir="game", base=None, engine="engine.exe",
        server_exe="server.exe", converter="convert.exe", storygraph_tool="story.exe",
        save=None, revision=revision)
    assert "--save" not in argv and "--dirty" in argv and argv[argv.index("--dirty") + 1] == "1"
    assert argv[argv.index("--revision") + 1] == "abc123"
    assert argv[argv.index("--run-dir") + 1] == "run"
    saved = ryzen_win.runner_arguments(
        Args(), source_root="src", run_dir="run", game_dir="game", base="base", engine="engine.exe",
        server_exe="server.exe", converter=None, storygraph_tool=None,
        save="slot.sav", revision=revision)
    assert saved[saved.index("--save") + 1] == "slot.sav"
    assert saved[saved.index("--base") + 1] == "base"


def test_sender_save_explicit_empty_is_new_game_and_missing_file_errors(tmp_path, monkeypatch):
    monkeypatch.setenv("SAVE", "")
    assert ryzen_win.sender_save(tmp_path) == (None, None)
    missing = tmp_path / "absent.sav"
    monkeypatch.setenv("SAVE", str(missing))
    with pytest.raises(RuntimeError, match="Missing SAVE"):
        ryzen_win.sender_save(tmp_path)
    save = tmp_path / "save_slot_1.sav"
    save.write_bytes(b"data")
    import hashlib
    monkeypatch.setenv("SAVE", str(save))
    assert ryzen_win.sender_save(tmp_path) == (str(save.resolve()), hashlib.sha256(b"data").hexdigest())


def test_runner_preflight_checks_game_data_and_writes_no_game_run(tmp_path, capsys):
    # Missing resources must fail preflight with exit 2 and never launch anything.
    corrupt = tmp_path / "corrupt.sav"
    corrupt.write_bytes(b"PK\x05\x06" + b"\0" * 6 + b"\x01\x00" + b"\xff" * 8 + b"\0\0")
    code = runner.main([
        "--preflight", "--source-root", str(tmp_path), "--engine", str(tmp_path / "none.exe"),
        "--game-dir", str(tmp_path / "game"), "--server-exe", str(tmp_path / "server.exe"),
        "--save", str(corrupt),
    ])
    assert code == 2
    payload = json.loads(capsys.readouterr().out)
    assert payload["ok"] is False and payload["errors"]
    assert any("cannot read Gothic save archive" in error for error in payload["errors"])


def test_cmd_vanilla_line_refuses_non_windows_before_creating_output(tmp_path, monkeypatch, capsys):
    import argparse
    # Simulate the POSIX branch on every host: the refusal happens before
    # worktree/output/preflight setup and creates neither artifacts nor a queue.
    monkeypatch.setattr(ryzen_win, "os", type("FakeOS", (), {"name": "posix"})())
    out = tmp_path / "out"
    args = argparse.Namespace(
        root=str(ROOT), local=True, host="ryzen-win", win_root=str(tmp_path / "winroot"),
        out=str(out), worktree="wt", game_dir=str(tmp_path / "game"), new_game=True,
        save_file=None, base=None, engine=str(tmp_path / "missing.exe"), converter=None,
        server_exe=str(tmp_path / "missing-server.exe"), storygraph_tool=None,
        timeout=10.0, wait_max=10.0, revision=None,
    )
    monkeypatch.delenv("SAVE", raising=False)
    assert ryzen_win.cmd_vanilla_line(args) == 2
    captured = capsys.readouterr()
    assert "only supported on local Windows" in captured.err
    assert not out.exists()
    assert not (out / "preflight.log").exists()
    assert not (tmp_path / "winroot" / "queue").exists()


@pytest.mark.skipif(os.name != "nt", reason="Windows preflight path")
def test_cmd_vanilla_line_new_game_stops_before_queue_on_missing_resources(tmp_path, monkeypatch):
    import argparse
    out = tmp_path / "out"
    args = argparse.Namespace(
        root=str(ROOT), local=True, host="ryzen-win", win_root=str(tmp_path / "winroot"),
        out=str(out), worktree="wt", game_dir=str(tmp_path / "game"), new_game=True,
        save_file=None, base=None, engine=str(tmp_path / "missing.exe"), converter=None,
        server_exe=str(tmp_path / "missing-server.exe"), storygraph_tool=None,
        timeout=10.0, wait_max=10.0, revision=None,
    )
    monkeypatch.delenv("SAVE", raising=False)
    assert ryzen_win.cmd_vanilla_line(args) == 2
    assert (out / "preflight.log").is_file()
    assert not (tmp_path / "winroot" / "queue").exists(), "no queue job may be submitted after failed preflight"
