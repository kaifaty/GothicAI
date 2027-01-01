"""Windows gq backend integration: shared queue, wait/cancel/timeout, exit codes, safety.

These tests run only on Windows and exercise real processes, real Job Objects,
real file locks and the Windows CLI (`scripts/gq.py`).  They never touch a
machine-wide queue: every queue uses a temporary GQ_HOME.
"""
from __future__ import annotations

import importlib.machinery
import importlib.util
import json
import os
import subprocess
import sys
import time
from pathlib import Path

import pytest

pytestmark = pytest.mark.skipif(os.name != "nt", reason="Windows backend integration")

ROOT = Path(__file__).resolve().parents[2]
GQ = ROOT / "scripts" / "gq.py"
WRAPPER = ROOT / "scripts" / "gq"
sys.path.insert(0, str(ROOT / "scripts"))
import winproc


def load_path(name, path):
    loader = importlib.machinery.SourceFileLoader(name, str(path))
    spec = importlib.util.spec_from_loader(name, loader)
    module = importlib.util.module_from_spec(spec)
    loader.exec_module(module)
    return module


def wait_for(predicate, timeout=15.0, interval=0.05, message="condition"):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        value = predicate()
        if value:
            return value
        time.sleep(interval)
    raise AssertionError(f"timed out waiting for {message}")


def read_state(home: Path) -> list[dict]:
    path = home / "state.json"
    if not path.exists():
        return []
    return json.loads(path.read_text(encoding="utf-8")).get("jobs", [])


def job_by_id(home: Path, ident: str) -> dict:
    for job in read_state(home):
        if job["id"] == ident:
            return job
    raise AssertionError(f"job {ident} not found")


def read_journal(home: Path) -> list[dict]:
    path = home / "journal.jsonl"
    if not path.exists():
        return []
    return [json.loads(line) for line in path.read_text(encoding="utf-8").splitlines() if line.strip()]


def windows_config(home):
    path = home / ".config/gothic-ai/gq.json"
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps({"profiles": {"ryzen-win": dict(
        threads=8, mem="12G", display=1, gpu_mem="5G", quiet=True, min_disk="1G")}}))


@pytest.fixture(autouse=True)
def private_config(tmp_path, monkeypatch):
    windows_config(tmp_path)
    monkeypatch.setenv("USERPROFILE", str(tmp_path))


@pytest.fixture
def env(tmp_path):
    home = tmp_path / "queue"
    value = {
        **os.environ,
        "GQ_HOME": str(home),
        "GQ_LEGACY_LOCK": str(tmp_path / "legacy.lock"),
        "GQ_PROFILE": "ryzen-win",
        "GQ_OWNER": "test-owner",
        "GOTHIC_LOCAL_ROOT": str(tmp_path),
        "PYTHONUTF8": "1",
    }
    yield value
    # Never leave a test job or worker alive in the temporary queue.
    for job in read_state(home):
        if job.get("status") in {"queued", "starting", "running"}:
            subprocess.run([sys.executable, str(GQ), "cancel", "--force", job["id"]],
                           env=value, stdin=subprocess.DEVNULL, capture_output=True, timeout=20,
                           check=False)
    deadline = time.monotonic() + 8
    while time.monotonic() < deadline:
        active = [j for j in read_state(home) if j.get("status") in {"queued", "starting", "running"}]
        if not active:
            break
        time.sleep(0.1)
    for job in read_state(home):
        worker = job.get("worker") or {}
        if worker.get("pid") and winproc.process_alive(worker.get("pid"), worker.get("start")):
            winproc.terminate_process(worker.get("pid"), worker.get("start"))


def gq_cli(env, *args, timeout=30, input_text=None):
    return subprocess.run([sys.executable, str(GQ), *args], env=env, capture_output=True,
                          text=True, encoding="utf-8", errors="replace", check=False,
                          stdin=subprocess.PIPE if input_text is not None else subprocess.DEVNULL,
                          input=input_text, timeout=timeout)


def gq_run(env, *args, timeout=40):
    """Run with a private stdin pipe held open, matching scripts/gq remote run."""
    proc = subprocess.Popen([sys.executable, str(GQ), "run", *args], env=env,
                            stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                            stderr=subprocess.PIPE, text=True, encoding="utf-8", errors="replace")
    try:
        code = proc.wait(timeout=timeout)
        out = proc.stdout.read() if proc.stdout else ""
        err = proc.stderr.read() if proc.stderr else ""
    finally:
        if proc.poll() is None:
            proc.kill()
            proc.wait(timeout=5)
        if proc.stdin:
            proc.stdin.close()
    return subprocess.CompletedProcess([], code, out, err)


def script_file(tmp_path: Path, name: str, body: str) -> Path:
    path = tmp_path / name
    path.write_text(body, encoding="utf-8")
    return path


JOB_SCRIPT = r"""
import os, pathlib, subprocess, sys, time
marker = pathlib.Path(sys.argv[1])
seconds = float(sys.argv[2])
child_file = pathlib.Path(sys.argv[3]) if len(sys.argv) > 3 else None
child = None
if child_file is not None:
    child = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(120)"])
    child_file.write_text(str(child.pid), encoding="utf-8")
marker.write_text(str(os.getpid()), encoding="utf-8")
print("job-started", flush=True)
try:
    time.sleep(seconds)
finally:
    if child is not None and child.poll() is None:
        child.terminate()
print("job-finished", flush=True)
"""


def submit_job(env, tmp_path, script, *command_args, queue_args=(), class_="quick",
               threads="1", mem="1G", gpu_mem="0G", maximum="30", name="test", timeout=20):
    args = ["submit", "--class", class_, "--threads", threads, "--mem", mem,
            "--gpu-mem", gpu_mem, "--max", maximum, "--name", name]
    args += list(queue_args)
    args += ["--", sys.executable, str(script), *command_args]
    result = gq_cli(env, *args, timeout=timeout)
    assert result.returncode == 0, result.stderr
    ident = result.stdout.strip().splitlines()[-1]
    assert len(ident) == 12, result.stdout + result.stderr
    return ident


def test_shared_queue_wait_cancel_and_resource_release(env, tmp_path):
    script = script_file(tmp_path, "job.py", JOB_SCRIPT)
    marker_a = tmp_path / "a.marker"
    marker_b = tmp_path / "b.marker"
    hold_args = ("--display", "--display-shared", "--display-layout", "2")
    a = submit_job(env, tmp_path, script, str(marker_a), "60",
                   queue_args=hold_args, name="hold")
    wait_for(marker_a.exists, message="job A start")
    b = submit_job(env, tmp_path, script, str(marker_b), "0.1",
                   queue_args=hold_args, name="waiter")
    wait_for(lambda: job_by_id(tmp_path / "queue", b)["status"] == "queued", message="job B queued")
    time.sleep(0.5)
    assert not marker_b.exists(), "second window job must wait for the single display slot"
    cancelled = gq_cli(env, "cancel", a)
    assert cancelled.returncode == 0, cancelled.stderr
    waited_a = gq_cli(env, "wait", a, timeout=20)
    assert waited_a.returncode == 143, (waited_a.returncode, waited_a.stderr)
    waited_b = gq_cli(env, "wait", b, timeout=20)
    assert waited_b.returncode == 0, (waited_b.returncode, waited_b.stderr)
    wait_for(marker_b.exists, message="job B start")
    journal = read_journal(tmp_path / "queue")
    finished = {entry["id"]: entry for entry in journal if entry.get("event") == "finished"}
    assert finished[a]["reason"] == "cancelled" and finished[a]["code"] == 143
    assert finished[b]["reason"] == "done" and finished[b]["code"] == 0
    assert job_by_id(tmp_path / "queue", a)["status"] == "cancelled"
    assert job_by_id(tmp_path / "queue", b)["status"] == "done"


def test_failed_and_successful_exit_codes_are_not_confused(env, tmp_path):
    ok = script_file(tmp_path, "ok.py", "print('ok-output')\n")
    bad = script_file(tmp_path, "bad.py", "print('bad-output')\nraise SystemExit(7)\n")
    okay = gq_run(env, "--class", "quick", "--threads", "1", "--mem", "1G",
                  "--max", "20", "--name", "ok", "--", sys.executable, str(ok),
                  timeout=30)
    assert okay.returncode == 0, okay.stderr
    assert "ok-output" in okay.stdout
    failed = gq_run(env, "--class", "quick", "--threads", "1", "--mem", "1G",
                    "--max", "20", "--name", "bad", "--", sys.executable, str(bad),
                    timeout=30)
    assert failed.returncode == 7, (failed.returncode, failed.stderr)
    assert "bad-output" in failed.stdout
    jobs = {job["name"]: job for job in read_state(tmp_path / "queue")}
    assert (jobs["ok"]["status"], jobs["ok"]["code"]) == ("done", 0)
    assert (jobs["bad"]["status"], jobs["bad"]["code"]) == ("failed", 7)


def test_timeout_kills_own_tree_but_not_foreign_process(env, tmp_path):
    foreign = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(60)"])
    try:
        script = script_file(tmp_path, "tree.py", JOB_SCRIPT)
        marker = tmp_path / "timeout.marker"
        child_pid_file = tmp_path / "child.pid"
        ident = submit_job(env, tmp_path, script, str(marker), "60", str(child_pid_file),
                           maximum="1s", name="timeout-test")
        wait_for(child_pid_file.exists, message="job child pid")
        wait_for(marker.exists, message="job marker")
        child_pid = int(child_pid_file.read_text(encoding="utf-8"))
        token = wait_for(lambda: winproc.process_creation_token(child_pid), message="child token")
        result = gq_cli(env, "wait", ident, timeout=20)
        assert result.returncode == 124, (result.returncode, result.stderr)
        # A grandchild spawned by the job must have been killed by the Job Object.
        wait_for(lambda: not winproc.process_alive(child_pid, token),
                 message="job grandchild terminated")
        assert foreign.poll() is None, "foreign process must be left alone"
        finished = next(e for e in read_journal(tmp_path / "queue")
                        if e.get("event") == "finished" and e.get("id") == ident)
        assert finished["reason"] == "timeout" and finished["code"] == 124
    finally:
        foreign.terminate()
        foreign.wait(timeout=10)


def test_cancel_kills_tree_and_foreign_process_survives(env, tmp_path):
    foreign = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(60)"])
    try:
        script = script_file(tmp_path, "tree.py", JOB_SCRIPT)
        marker = tmp_path / "cancel.marker"
        child_pid_file = tmp_path / "child.pid"
        ident = submit_job(env, tmp_path, script, str(marker), "60", str(child_pid_file),
                           name="cancel-tree")
        wait_for(child_pid_file.exists, message="job child pid")
        wait_for(marker.exists, message="job marker")
        child_pid = int(child_pid_file.read_text(encoding="utf-8"))
        token = wait_for(lambda: winproc.process_creation_token(child_pid), message="child token")
        other = {**env, "GQ_OWNER": "other-owner"}
        denied = gq_cli(other, "cancel", ident)
        assert denied.returncode == 2 and "чужая" in denied.stderr
        assert job_by_id(tmp_path / "queue", ident)["status"] == "running"
        forced = gq_cli(other, "cancel", "--force", ident)
        assert forced.returncode == 0, forced.stderr
        waited = gq_cli(env, "wait", ident, timeout=20)
        assert waited.returncode == 143, (waited.returncode, waited.stderr)
        wait_for(lambda: not winproc.process_alive(child_pid, token), message="job tree dead")
        assert foreign.poll() is None, "cancelling one job must not kill unrelated processes"
        finished = next(e for e in read_journal(tmp_path / "queue")
                        if e.get("event") == "finished" and e.get("id") == ident)
        assert finished["reason"] == "cancelled" and finished["code"] == 143
    finally:
        foreign.terminate()
        foreign.wait(timeout=10)


def test_wait_max_returns_75_and_queued_command_never_runs(env, tmp_path):
    script = script_file(tmp_path, "job.py", JOB_SCRIPT)
    marker_a = tmp_path / "hold.marker"
    marker_b = tmp_path / "never.marker"
    hold_args = ("--display", "--display-shared", "--display-layout", "2")
    hold = submit_job(env, tmp_path, script, str(marker_a), "60",
                      queue_args=hold_args, name="hold-waitmax")
    wait_for(marker_a.exists, message="hold start")
    result = gq_run(env, "--class", "quick", "--threads", "1", "--mem", "1G",
                    "--max", "20", "--wait-max", "0.5", "--name", "waitmax",
                    *hold_args, "--", sys.executable, str(script), str(marker_b), "0.1",
                    timeout=20)
    assert result.returncode == 75, (result.returncode, result.stderr)
    time.sleep(0.4)
    assert not marker_b.exists(), "cancelled queued job must never execute"
    jobs = {job["name"]: job for job in read_state(tmp_path / "queue")}
    assert jobs["waitmax"]["status"] == "cancelled" and jobs["waitmax"]["code"] == 143
    cleanup = gq_cli(env, "cancel", hold)
    assert cleanup.returncode == 0
    assert gq_cli(env, "wait", hold, timeout=20).returncode == 143


def test_wrong_creation_token_cannot_terminate_process(env, tmp_path):
    foreign = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(60)"])
    try:
        real = winproc.process_creation_token(foreign.pid)
        assert real is not None
        assert winproc.terminate_process(foreign.pid, "0" * len(real)) is False
        assert winproc.process_alive(foreign.pid, real)
        assert foreign.poll() is None
    finally:
        foreign.terminate()
        foreign.wait(timeout=10)


def test_worker_crash_is_failed_not_success_and_releases_resources(env, tmp_path):
    script = script_file(tmp_path, "job.py", JOB_SCRIPT)
    marker = tmp_path / "crash.marker"
    ident = submit_job(env, tmp_path, script, str(marker), "60", name="crash")
    wait_for(marker.exists, message="crash job start")
    def recorded_worker():
        current = job_by_id(tmp_path / "queue", ident)
        return current if current.get("worker") else None
    job = wait_for(recorded_worker, message="worker recorded")
    worker = job["worker"]
    assert winproc.process_alive(worker["pid"], worker["start"])
    assert winproc.terminate_process(worker["pid"], worker["start"])
    result = gq_cli(env, "wait", ident, timeout=20)
    assert result.returncode != 0, "a crashed worker must never be reported as success"
    final = job_by_id(tmp_path / "queue", ident)
    assert final["status"] == "failed" and final["code"] != 0
    # The resource is released: a fresh job can now run.
    following = gq_run(env, "--class", "quick", "--threads", "1", "--mem", "1G",
                       "--max", "20", "--name", "after-crash", "--",
                       sys.executable, "-c", "print('after-crash')", timeout=20)
    assert following.returncode == 0, following.stderr


def test_queued_cancel_never_executes_and_logs_are_available(env, tmp_path):
    script = script_file(tmp_path, "job.py", JOB_SCRIPT)
    marker_a = tmp_path / "hold.marker"
    marker_b = tmp_path / "queued.marker"
    hold = submit_job(env, tmp_path, script, str(marker_a), "60", name="hold-cancel",
                      queue_args=("--display",))
    wait_for(marker_a.exists, message="hold start")
    queued = submit_job(env, tmp_path, script, str(marker_b), "1", name="queued-cancel",
                        queue_args=("--display",))
    wait_for(lambda: job_by_id(tmp_path / "queue", queued)["status"] == "queued", message="queued state")
    assert gq_cli(env, "cancel", queued).returncode == 0
    time.sleep(0.4)
    assert not marker_b.exists()
    assert job_by_id(tmp_path / "queue", queued)["status"] == "cancelled"
    gq_cli(env, "cancel", hold)
    assert gq_cli(env, "wait", hold, timeout=20).returncode == 143
    logs = gq_cli(env, "logs", hold)
    assert logs.returncode == 0
    assert "job-started" in logs.stdout


def test_local_wrapper_runs_job_through_queue(env, tmp_path):
    proc = subprocess.Popen(
        [sys.executable, str(WRAPPER), "run", "--class", "quick",
         "--threads", "1", "--mem", "1G", "--max", "20", "--name", "wrapper-local",
         "--", sys.executable, "-c", "import sys; print(*sys.argv[1:])", "--host", "wrapper-ok"],
        env=env, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
        text=True, encoding="utf-8", errors="replace",
    )
    try:
        code = proc.wait(timeout=30)
        out = proc.stdout.read()
        err = proc.stderr.read()
    finally:
        if proc.poll() is None:
            proc.kill()
            proc.wait(timeout=5)
        if proc.stdin:
            proc.stdin.close()
    assert code == 0, (code, err)
    assert "--host wrapper-ok" in out
    job = next(j for j in read_state(tmp_path / "queue") if j["name"] == "wrapper-local")
    assert (job["status"], job["code"]) == ("done", 0)


def test_local_wrapper_devnull_stdin_runs_with_own_pipe(env, tmp_path):
    """Caller stdin=DEVNULL must not look like the run parent dying (code 143)."""
    proc = subprocess.run(
        [sys.executable, str(WRAPPER), "--local", "run", "--class", "quick",
         "--threads", "1", "--mem", "1G", "--max", "10", "--name", "test",
         "--", sys.executable, "-c", "print(321)"],
        env=env, stdin=subprocess.DEVNULL, capture_output=True, text=True,
        encoding="utf-8", errors="replace", timeout=30, check=False,
    )
    assert proc.returncode == 0, (proc.returncode, proc.stderr)
    assert "321" in proc.stdout
    job = next(j for j in read_state(tmp_path / "queue") if j["name"] == "test")
    assert (job["status"], job["code"]) == ("done", 0)


def test_local_wrapper_parent_death_cancels_own_job(env, tmp_path):
    script = script_file(tmp_path, "long.py", JOB_SCRIPT)
    marker = tmp_path / "parent-death.marker"
    wrapper = subprocess.Popen(
        [sys.executable, str(WRAPPER), "--local", "run", "--class", "quick",
         "--threads", "1", "--mem", "1G", "--max", "120", "--name", "parent-death",
         "--", sys.executable, str(script), str(marker), "120"],
        env=env, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    )
    job = None
    try:
        wait_for(marker.exists, message="parent-death job start")
        jobs = [j for j in read_state(tmp_path / "queue") if j["name"] == "parent-death"]
        assert jobs, "job was not recorded in the shared queue"
        job = jobs[0]
        assert job["status"] == "running"
        wrapper.kill()
        wrapper.wait(timeout=10)
        def finished():
            current = job_by_id(tmp_path / "queue", job["id"])
            return current if current["status"] in {"cancelled", "failed", "timeout"} else None
        final = wait_for(finished, timeout=20, message="job cancel after parent death")
        assert final["status"] == "cancelled", final
        assert final["code"] == 143
        wait_for(lambda: not winproc.process_alive((final.get("worker") or {}).get("pid"),
                                                   (final.get("worker") or {}).get("start")),
                 message="worker exits after parent death")
    finally:
        if wrapper.poll() is None:
            wrapper.kill()
            wrapper.wait(timeout=5)
        if job is not None:
            current = job_by_id(tmp_path / "queue", job["id"])
            if current["status"] in {"queued", "starting", "running"}:
                gq_cli(env, "cancel", "--force", job["id"])


DESKTOP_CLIENT = r"""
import ctypes, json, os, sys
from ctypes import wintypes
sys.path.insert(0, sys.argv[1])
import gq, winproc
os.environ.update(json.loads(open(sys.argv[2], encoding="utf-8").read()))
gq.RECONCILE_INTERVAL = 0
pid = int(sys.argv[3])
handle = winproc._k32.OpenProcess(winproc.PROCESS_QUERY_LIMITED_INFORMATION, False, pid)
refused = not handle and ctypes.get_last_error() == winproc.ERROR_ACCESS_DENIED
queue = gq.Queue()
queue.reconcile()
print(json.dumps({"refused": refused, "token": winproc.process_creation_token(pid)}), flush=True)
"""


def desktop_client(tmp_path, env, pid):
    """Reconcile the queue as a client on the desktop: another logon without the administrators' rights."""
    import ctypes
    import msvcrt
    from ctypes import wintypes

    class SidAndAttributes(ctypes.Structure):
        _fields_ = [("sid", ctypes.c_void_p), ("attributes", wintypes.DWORD)]

    advapi = ctypes.WinDLL("advapi32", use_last_error=True)
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel.GetCurrentProcess.restype = wintypes.HANDLE
    kernel.WaitForSingleObject.argtypes = [wintypes.HANDLE, wintypes.DWORD]
    kernel.CloseHandle.argtypes = [wintypes.HANDLE]
    own, limited = wintypes.HANDLE(), wintypes.HANDLE()
    assert advapi.OpenProcessToken(wintypes.HANDLE(kernel.GetCurrentProcess()), 0xF01FF, ctypes.byref(own))
    size = wintypes.DWORD()
    advapi.GetTokenInformation(own, 2, None, 0, ctypes.byref(size))  # TokenGroups
    buffer = ctypes.create_string_buffer(size.value)
    assert advapi.GetTokenInformation(own, 2, buffer, size, ctypes.byref(size))
    count = wintypes.DWORD.from_buffer(buffer).value
    groups = (SidAndAttributes * count).from_buffer(buffer, ctypes.sizeof(ctypes.c_void_p))
    logon = [SidAndAttributes(g.sid, 0) for g in groups if g.attributes & 0xC0000000 == 0xC0000000]
    # LUA_TOKEN drops the administrators, the disabled SID the access of the same logon
    assert advapi.CreateRestrictedToken(own, 4, len(logon), (SidAndAttributes * len(logon))(*logon),
                                        0, None, 0, None, ctypes.byref(limited))

    script = script_file(tmp_path, "desktop_client.py", DESKTOP_CLIENT)
    variables = tmp_path / "desktop_env.json"
    variables.write_text(json.dumps({k: v for k, v in env.items() if k.startswith(("GQ_", "GOTHIC_"))}
                                    | {"USERPROFILE": str(tmp_path), "GQ_OWNER": "desktop"}), encoding="utf-8")
    output = tmp_path / "desktop_client.out"
    with output.open("wb") as stream:
        handle = msvcrt.get_osfhandle(stream.fileno())
        os.set_handle_inheritable(handle, True)
        startup = (ctypes.c_byte * 104)()  # STARTUPINFOW, 64 bit
        ctypes.c_uint32.from_buffer(startup, 0).value = 104
        ctypes.c_uint32.from_buffer(startup, 60).value = 0x100  # STARTF_USESTDHANDLES
        ctypes.c_uint64.from_buffer(startup, 88).value = handle
        ctypes.c_uint64.from_buffer(startup, 96).value = handle
        info = (ctypes.c_byte * 24)()  # PROCESS_INFORMATION
        command = ctypes.create_unicode_buffer(subprocess.list2cmdline(
            [sys.executable, str(script), str(ROOT / "scripts"), str(variables), str(pid)]))
        # DETACHED_PROCESS: a restricted token may not attach to the console of this logon
        assert advapi.CreateProcessAsUserW(limited, None, command, None, None, True, 0x8, None, None,
                                           startup, info), ctypes.get_last_error()
        process, thread = (ctypes.c_uint64.from_buffer(info, offset).value for offset in (0, 8))
        done = kernel.WaitForSingleObject(process, 30000)
        kernel.CloseHandle(process)
        kernel.CloseHandle(thread)
    kernel.CloseHandle(limited)
    kernel.CloseHandle(own)
    text = output.read_text(encoding="utf-8", errors="replace")
    assert done == 0 and text.strip(), text
    return json.loads(text.strip().splitlines()[-1])


def test_client_without_rights_leaves_jobs_of_live_clients_alone(env, tmp_path):
    import ctypes
    if not ctypes.windll.shell32.IsUserAnAdmin():
        pytest.skip("needs an elevated session, as over SSH")
    script = script_file(tmp_path, "job.py", JOB_SCRIPT)
    marker = tmp_path / "active.marker"
    display = ("--display", "--display-exclusive")
    clients = []

    def run(name, path):
        clients.append(subprocess.Popen(
            [sys.executable, str(GQ), "run", "--class", "quick", "--threads", "1", "--mem", "1G",
             "--max", "60", "--name", name, *display, "--", sys.executable, str(script), str(path), "60"],
            env=env, stdin=subprocess.PIPE, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL))
        return clients[-1]

    def named(name):
        return next((j for j in read_state(tmp_path / "queue") if j["name"] == name), None)

    try:
        active = run("active", marker)
        wait_for(marker.exists, message="active job start")
        run("waiting", tmp_path / "waiting.marker")
        wait_for(lambda: named("waiting"), message="waiting job")
        seen = desktop_client(tmp_path, env, named("active")["waiter"]["pid"])
        assert seen["refused"], "the client must not be allowed to open the owner's process"
        assert seen["token"] == named("active")["waiter"]["start"]
        assert named("active")["status"] == "running" and not named("active").get("cancel_reason")
        assert named("waiting")["status"] == "queued"
        # an owner that is really gone still loses its job
        active.kill()
        active.wait(timeout=10)
        desktop_client(tmp_path, env, os.getpid())
        final = wait_for(lambda: named("active")["status"] == "cancelled" and named("active"),
                         message="cancel after the owner's death")
        assert final["code"] == 143 and final["cancel_by"]["why"] == "client gone"
        record = next(r for r in read_journal(tmp_path / "queue")
                      if r["event"] == "finished" and r["id"] == final["id"])
        assert record["cancel_by"] == final["cancel_by"]
    finally:
        for client in clients:
            if client.poll() is None:
                client.kill()
            client.wait(timeout=10)
            client.stdin.close()


def test_spawn_suspended_assign_failure_runs_no_code_and_leaks_no_process(tmp_path, monkeypatch):
    script = script_file(tmp_path, "marker.py", (
        "import pathlib, sys\n"
        "pathlib.Path(sys.argv[1]).write_text('ran', encoding='utf-8')\n"
    ))
    marker = tmp_path / "suspended.marker"
    proc = winproc.spawn_suspended(
        [sys.executable, str(script), str(marker)],
        stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
    )
    try:
        time.sleep(0.5)
        assert not marker.exists(), "suspended process must not execute user code"
        assert proc.poll() is None
        winproc.resume_process(proc._handle)
        assert proc.wait(timeout=10) == 0
        wait_for(marker.exists, message="marker written after resume")
    finally:
        if proc.poll() is None:
            proc.kill()
            proc.wait(timeout=5)

    failed_marker = tmp_path / "failed.marker"
    created = []
    real_spawn = winproc.spawn_suspended

    def tracking_spawn(*args, **kwargs):
        child = real_spawn(*args, **kwargs)
        created.append(child)
        return child

    class FailingJob:
        def assign(self, handle):
            raise OSError("assign failed")

    monkeypatch.setattr(winproc, "spawn_suspended", tracking_spawn)
    with pytest.raises(OSError, match="assign failed"):
        winproc.spawn_in_job(
            FailingJob(), [sys.executable, str(script), str(failed_marker)],
            stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
        )
    assert created and created[0].poll() is not None, "failed assign must reap the suspended process"
    assert not failed_marker.exists(), "user code must not run after assign failure"


def test_worker_is_recorded_before_worker_started(tmp_path, monkeypatch):
    gq = load_path("gq_windows_record_order", GQ)
    home = tmp_path / "queue"
    queue = gq.Queue(home=str(home), profile="ryzen-win",
                     legacy_lock=str(tmp_path / "legacy.lock"))
    job_id = queue.submit({
        "class": "quick", "threads": 1, "mem": gq.GIB, "max": 20,
        "name": "record-order", "owner": "test-owner",
        "command": [sys.executable, "-c", "print('record-order-ok')"],
        "cwd": str(tmp_path), "env": dict(os.environ),
    }, waiter={"pid": os.getpid(), "start": gq.process_token(os.getpid())})
    # Older pollers only recognize the deferred flag, not waiter ownership.
    assert job_by_id(home, job_id)["retry_pending"] is True
    # A status poll from another SSH session cannot own this run's worker.
    other = subprocess.run([sys.executable, str(GQ), "status"],
                           env=dict(os.environ, GQ_HOME=str(home), GQ_PROFILE="ryzen-win",
                                    GQ_LEGACY_LOCK=str(tmp_path / "legacy.lock")),
                           capture_output=True, timeout=10)
    assert other.returncode == 0, other.stderr
    assert queue.get(job_id)["status"] == "queued"
    seen = {}
    real_launch = queue.launch
    real_resume = winproc.resume_process

    def delayed_launch(job):
        # Another pump checks the reservation while its launcher is busy with earlier jobs.
        with monkeypatch.context() as clock:
            clock.setattr(queue, "now", lambda: job["reserved"] + 11)
            queue.reconcile()
            assert queue.get(job_id)["status"] == "starting"
        real_launch(job)

    def check_before_resume(handle):
        snapshot = queue.get(job_id)
        assert "retry_pending" not in snapshot
        seen["status"] = snapshot["status"]
        seen["worker"] = snapshot.get("worker")
        seen["log_exists"] = (home / "logs" / f"{job_id}.log").exists()
        return real_resume(handle)

    monkeypatch.setattr(queue, "launch", delayed_launch)
    monkeypatch.setattr(winproc, "resume_process", check_before_resume)
    try:
        queue.tick()
        wait_for(lambda: queue.get(job_id)["status"] in {"done", "failed", "cancelled", "timeout"},
                 message="record-order job finish")
        assert seen.get("status") == "starting"
        assert seen.get("worker") and seen["worker"]["pid"]
        assert seen["worker"]["start"]
        assert not seen.get("log_exists"), "worker command must not run before resume"
        final = queue.get(job_id)
        assert (final["status"], final["code"]) == ("done", 0)
    finally:
        current = queue.get(job_id)
        if current["status"] in {"queued", "starting", "running"}:
            gq_cli({**os.environ, "GQ_HOME": str(home), "GQ_PROFILE": "ryzen-win", "GQ_OWNER": "test-owner"},
                   "cancel", "--force", job_id)


def test_default_queue_is_shared_between_checkouts(tmp_path):
    home = tmp_path / "home"
    windows_config(home)
    (home / "gothic-ai" / "bin").mkdir(parents=True)
    # A stale POSIX profile file must not change the local Windows profile.
    (home / "gothic-ai" / "bin" / "gq.profile").write_text("ryzen\n", encoding="utf-8")
    checkout_a = tmp_path / "checkout-a"
    checkout_b = tmp_path / "checkout-b"
    checkout_a.mkdir()
    checkout_b.mkdir()
    base_env = {key: value for key, value in os.environ.items()
                if key not in {"GQ_HOME", "GQ_PROFILE", "GQ_OWNER", "GQ_LEGACY_LOCK", "RYZEN_WIN_ROOT",
                               "GQ_BACKEND", "GOTHIC_LOCAL_ROOT"}}
    base_env.update({
        "USERPROFILE": str(home), "HOME": str(home), "PYTHONUTF8": "1",
        "GOTHIC_LOCAL_ROOT": str(home / "gothic-ai"),
    })
    marker = tmp_path / "shared.marker"
    script = script_file(tmp_path, "wait.py", JOB_SCRIPT)
    try:
        submitted = subprocess.run(
            [sys.executable, str(WRAPPER), "--local", "submit", "--class", "quick",
             "--threads", "1", "--mem", "1G", "--max", "60", "--name", "shared-default",
             "--", sys.executable, str(script), str(marker), "60"],
            cwd=checkout_a, env=base_env, stdin=subprocess.DEVNULL,
            capture_output=True, text=True, encoding="utf-8", errors="replace",
            timeout=30, check=False,
        )
        assert submitted.returncode == 0, submitted.stderr
        ident = submitted.stdout.strip().splitlines()[-1]
        wait_for(marker.exists, message="shared job start")
        queue_dir = home / "gothic-ai" / "queue"
        assert (queue_dir / "state.json").is_file()
        assert not (checkout_a / ".bench-out").exists()
        status = subprocess.run(
            [sys.executable, str(WRAPPER), "status"], cwd=checkout_b, env=base_env,
            stdin=subprocess.DEVNULL, capture_output=True, text=True,
            encoding="utf-8", errors="replace", timeout=30, check=False,
        )
        assert status.returncode == 0, status.stderr
        assert ident in status.stdout
        cancel = subprocess.run(
            [sys.executable, str(WRAPPER), "cancel", "--force", ident], cwd=checkout_b,
            env=base_env, stdin=subprocess.DEVNULL, capture_output=True, text=True,
            encoding="utf-8", errors="replace", timeout=30, check=False,
        )
        assert cancel.returncode == 0, cancel.stderr
        waited = subprocess.run(
            [sys.executable, str(WRAPPER), "wait", ident], cwd=checkout_b, env=base_env,
            stdin=subprocess.DEVNULL, capture_output=True, text=True,
            encoding="utf-8", errors="replace", timeout=30, check=False,
        )
        assert waited.returncode == 143, (waited.returncode, waited.stderr)
    finally:
        state = home / "gothic-ai" / "queue" / "state.json"
        if state.is_file():
            for job in json.loads(state.read_text(encoding="utf-8")).get("jobs", []):
                if job.get("status") in {"queued", "starting", "running"}:
                    subprocess.run(
                        [sys.executable, str(WRAPPER), "cancel", "--force", job["id"]],
                        env=base_env, stdin=subprocess.DEVNULL, capture_output=True, timeout=20,
                        check=False,
                    )


def test_wrapper_local_parse_and_remote_rejection(env):
    wrapper = load_path("gq_wrapper_windows_test", WRAPPER)
    assert wrapper.parse_host(["--local", "status"]) == (None, ["status"])
    for args in (["--local", "--host=ryzen"], ["--host", "ryzen", "--local"]):
        with pytest.raises(ValueError, match="conflicts"):
            wrapper.parse_host([*args, "status"])
    assert wrapper.parse_host(["--host", "ryzen", "status"]) == ("ryzen", ["status"])
    quota = gq_cli(env, "submit", "--class", "quick", "--threads", "1", "--mem", "1G",
                   "--cpu-quota", "50%", "--max", "10", "--name", "quota", "--", sys.executable, "-V")
    assert quota.returncode == 2 and "--cpu-quota" in quota.stderr
    assert not hasattr(wrapper, "windows_command")
    assert not hasattr(wrapper, "install_windows")
    result = subprocess.run(
        [sys.executable, str(WRAPPER), "--host", "ryzen-win", "status"],
        env=env, stdin=subprocess.DEVNULL, capture_output=True, text=True,
        encoding="utf-8", errors="replace", timeout=20, check=False,
    )
    assert result.returncode == 2
    assert "remote SSH" in result.stderr or "not supported" in result.stderr
