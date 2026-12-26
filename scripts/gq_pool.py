"""Shared POSIX client queue. The selected machine's gq owns final admission."""
import argparse
import base64
import contextlib
import fcntl
import json
import math
import os
from pathlib import Path
import signal
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor

import gq
from ryzen_game import gpu_required_mib

# Read the installed queue under its own lock. Never transmit commands or environments.
PROBE = """
import json, runpy
from pathlib import Path
backend = runpy.run_path(str(Path.home() / 'gothic-ai/bin' / FILENAME))
q = backend['Queue']()
q.reconcile()
jobs = [dict((k, j[k]) for k in ('id','owner','name','class','status','threads','mem','gpu_mem'))
        for j in q.jobs() if j['status'] not in backend['TERMINAL']]
print(json.dumps(dict(profile=q.profile_name, jobs=jobs, disk=q.disk_free(),
                      gpu=backend['gpu_memory_free']() if q.profile_name=='dev-ubuntu' else None)))
"""


def remote(host, code):
    # A single encoded argument works through both cmd.exe and POSIX shells,
    # including when the job has quotes, shell operators or non-ASCII arguments.
    python = (r'"%LOCALAPPDATA%\Programs\Python\Python312\python.exe"'
              if host == "ryzen-win" else "python3")
    data = base64.b64encode(code.encode()).decode()
    return f"""{python} -c "import base64;exec(base64.b64decode('{data}'))" """


def probe(host):
    filename = "gq.py" if host == "ryzen-win" else "gq"
    command = remote(host, PROBE.replace("FILENAME", repr(filename)))
    try:
        result = subprocess.run(["ssh", "-T", "-oBatchMode=yes", "-oConnectTimeout=2", "--", host, command],
                                capture_output=True, timeout=5, check=True)
        state = json.loads(result.stdout)
        expected = host if host in ("ryzen", "ryzen-win") else "dev-ubuntu"
        if state["profile"] == expected:
            return state
    except (OSError, ValueError, KeyError, subprocess.SubprocessError):
        pass
    return None


def hosts():
    ubuntu = os.environ.get("DEV_UBUNTU_HOST", "dev-ubuntu")
    if ubuntu in ("ryzen", "ryzen-win") or not ubuntu:
        raise ValueError("Invalid DEV_UBUNTU_HOST")
    names = ["ryzen", "ryzen-win", ubuntu]
    if "DEV_UBUNTU_HOST" not in os.environ:
        names.append("dev-ubuntu-ts")
    with ThreadPoolExecutor(max_workers=len(names)) as pool:
        states = dict(zip(names, pool.map(probe, names)))
    if states[ubuntu] and "DEV_UBUNTU_HOST" not in os.environ:
        del states["dev-ubuntu-ts"]
    if states["ryzen"] and states["ryzen-win"]:
        raise ValueError("Both Ryzen operating systems responded. Check SSH aliases.")
    return {key: value for key, value in states.items() if value}


@contextlib.contextmanager
def locked(root):
    with (root / "lock").open("a") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        yield


def tickets(root, own=None):
    # Each client holds a lease until exit. A crash releases it in the kernel.
    result = []
    for path in root.glob("*.job"):
        if path == own:
            continue
        with path.open() as stream:
            try:
                fcntl.flock(stream, fcntl.LOCK_EX | fcntl.LOCK_NB)
            except BlockingIOError:
                result.append(json.load(stream))
            else:
                path.unlink()
    return result


def priority(job):
    return job["class"] != "quiet", job["order"]


def choose(request, states, others):
    options = []
    for host, state in states.items():
        profile = state["profile"]
        if profile not in request["profiles"]:
            continue
        limits = gq.PROFILES[profile]
        if state["disk"] < limits["min_disk"]:
            continue
        # Both Ryzen aliases refer to one physical machine.
        machine = "ryzen" if profile == "ryzen-win" else profile
        reserved = [j for j in others if j.get("machine") == machine]
        pending = [j for j in others if "machine" not in j and profile in j["profiles"]]
        if any(priority(j) < priority(request) for j in pending):
            continue
        jobs = state["jobs"]
        if request["class"] == "quiet":
            # Queue the barrier immediately so the native scheduler drains existing work.
            return host
        if any(j["class"] == "quiet" for j in jobs + reserved):
            continue
        # A forwarded job is normally visible in both snapshots. The host checks
        # exact resources again under its queue lock, including unrelated clients.
        used = {k: max(sum(j[k] for j in group) for group in (jobs, reserved))
                for k in ("threads", "mem", "gpu_mem")}
        if any(used[k] + request[k] > limits[k] for k in ("threads", "mem")):
            continue
        if request["gpu_mem"]:
            if profile == "dev-ubuntu":
                required = max(gpu_required_mib(starting=True) * 1024**2,
                               gq.GIB + used["gpu_mem"] + request["gpu_mem"])
                if (state["gpu"] or 0) < required:
                    continue
            elif used["gpu_mem"] + request["gpu_mem"] > limits["gpu_mem"]:
                continue
        load = max(used[k] / limits[k] for k in ("threads", "mem"))
        options.append((load, profile != "dev-ubuntu", host))
    return min(options)[2] if options else None


def dispatch(request, wait, launch):
    if not math.isfinite(wait) or wait < 0:
        raise ValueError("Invalid wait limit")
    root = Path.home() / ".local/share/gothic-ai/dispatch"
    root.mkdir(mode=0o700, parents=True, exist_ok=True)
    deadline = time.monotonic() + wait
    with locked(root):
        if request is None:
            current = tickets(root)
        else:
            stream = tempfile.NamedTemporaryFile(mode="w+", dir=root, suffix=".job", delete=False)
            fcntl.flock(stream, fcntl.LOCK_EX)
            request["order"] = time.time_ns()
            json.dump(request, stream)
            stream.flush()
    if request is None:
        states = hosts()
        print(json.dumps({"clients": current, "hosts": states}, ensure_ascii=False, indent=2))
        return 0 if states else 76
    try:
        while True:
            states = hosts()
            if not any(s["profile"] in request["profiles"] for s in states.values()):
                print("gq: no compatible runner online", file=sys.stderr)
                return 76
            with locked(root):
                host = choose(request, states, tickets(root, Path(stream.name)))
                if host:
                    profile = states[host]["profile"]
                    request["machine"] = "ryzen" if profile == "ryzen-win" else profile
                    request["host"] = host
                    stream.seek(0)
                    json.dump(request, stream)
                    stream.truncate()
                    stream.flush()
            if host:
                print(f"gq: {request['name']} -> {host}", file=sys.stderr, flush=True)
                return launch(host, max(0, deadline - time.monotonic()))
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                return 75
            time.sleep(min(2, remaining))
    finally:
        with locked(root):
            stream.close()
            Path(stream.name).unlink(missing_ok=True)


def run(argv, owner, forward):
    if any(key in os.environ for key in ("GQ_HOME", "GQ_PROFILE", "GQ_LEGACY_LOCK")):
        raise ValueError("Pool dispatch requires the shared host queues")
    if argv == ["status"]:
        return dispatch(None, 0, None)
    if argv[0] == "bench":
        return bench(argv[1:])
    if argv[0] != "run":
        raise ValueError("auto supports status, bench SCENARIO OUT, or run OPTIONS -- COMMAND")
    args = gq.parser().parse_args(argv)
    if (args.interactive or args.archive or args.cpu_quota is not None or args.display_shared
            or args.display_layout is not None or args.display_column):
        raise ValueError("Use a named host for interactive, archive, quota or shared display jobs")
    if not args.command or args.command[0] != "--":
        raise ValueError("Place job arguments after --")
    command = args.command[1:]
    if not command:
        raise ValueError("Missing job command")
    profiles = ["ryzen", "ryzen-win"]
    if command[0] in ("bash", "sh") or command[0].startswith("/"):
        profiles.remove("ryzen-win")
    if args.class_ != "quiet" and not (args.display or args.display_exclusive or args.gpu_mem):
        profiles.append("dev-ubuntu")
    if command[0].lower().endswith((".exe", ".cmd", ".bat")) or "\\" in command[0]:
        profiles = ["ryzen-win"]
    profiles = [p for p in profiles if 0 < args.threads <= gq.PROFILES[p]["threads"]
                and 0 < args.mem <= gq.PROFILES[p]["mem"] and args.gpu_mem <= gq.PROFILES[p].get("gpu_mem", 0)]
    if not profiles:
        raise ValueError("Job exceeds pool capacity")
    if args.class_ == "batch" and args.max > 7200:
        raise ValueError("Batch jobs cannot exceed two hours")
    request = {"name": args.name, "profiles": profiles, "class": args.class_,
               "threads": args.threads, "mem": args.mem, "gpu_mem": args.gpu_mem}

    def launch(host, remaining):
        options = ["run", "--class", args.class_, "--threads", str(args.threads), "--mem", str(args.mem),
                   "--gpu-mem", str(args.gpu_mem), "--max", str(args.max), "--wait-max", str(remaining),
                   "--name", args.name]
        if args.class_ == "quiet" or args.display or args.display_exclusive:
            # Even an interactive game must wait for a performance run.
            options += ["--display", "--display-exclusive"]
        job = options + ["--"] + command
        if host != "ryzen-win":
            return forward(host, job)
        code = f"""
import os, runpy, sys
from pathlib import Path
os.environ['GQ_OWNER'] = {owner!r}
sys.argv = ['gq.py'] + {job!r}
if sys.argv[{len(options)+2}] == 'python3':
    sys.argv[{len(options)+2}] = sys.executable
runpy.run_path(str(Path.home() / 'gothic-ai/bin/gq.py'), run_name='__main__')
"""
        encoded = remote(host, code)
        if len(encoded) > 8000:
            raise ValueError("Command exceeds Windows SSH command length")
        return forward(host, job, encoded)

    return dispatch(request, args.wait_max if args.wait_max is not None else 900, launch)


def trusted_head(root):
    """Keep automatic uploads of fetched PR heads off the service machine."""
    def git(*args):
        return subprocess.check_output(["git", "-C", str(root), *args],
                                       stderr=subprocess.DEVNULL, text=True).strip()

    try:
        origin = git("remote", "get-url", "origin").removesuffix(".git").lower()
        if origin not in ("https://github.com/kaifaty/gothicai", "git@github.com:kaifaty/gothicai",
                          "ssh://git@github.com/kaifaty/gothicai"):
            return None
        # A local push to the canonical repository is also a maintainer baseline.
        bases = ["refs/remotes/origin/main"]
        branch = git("branch", "--show-current")
        if branch:
            remote = "refs/remotes/origin/" + branch
            with contextlib.suppress(subprocess.CalledProcessError):
                if git("reflog", "show", "-1", "--format=%gs", remote) == "update by push":
                    bases.append(remote)
        head = git("rev-parse", "--verify", "HEAD")
        extra = git("rev-list", head, "--not", *bases).splitlines()
        if not extra:
            return head
        # Author fields and branch names alone do not prove local development.
        local = git("reflog", "show", "--format=%H", "--grep-reflog=^commit: ", "HEAD")
        return head if set(extra).issubset(local.splitlines()) else None
    except (OSError, subprocess.CalledProcessError):
        return None


def bench(argv):
    if len(argv) != 2:
        raise ValueError("Expected bench SCENARIO OUT")
    scripts = Path(__file__).parent
    scenario = Path(argv[0])
    if not scenario.is_file():
        scenario = scripts / "bench" / (argv[0] + ".bench")
    lines = scenario.read_text().splitlines()
    headless = os.environ.get("BENCH_HEADLESS", "1" if "# @headless" in lines else "0") == "1"
    if os.environ.get("KEEP") == "1":
        raise ValueError("Use BENCH_HOST=local for KEEP")
    timing = (os.environ.get("OPENGOTHIC_FPS_LOG") == "1"
              or any(line.split()[:1] == ["cadence"] for line in lines)
              or scenario.stem in ("streaming-flythrough", "streaming-shots", "furniture-parts"))
    kind = "quiet" if timing else os.environ.get("RYZEN_BENCH_CLASS", "batch")
    window = any(os.environ.get(k) == "1" for k in ("RYZEN_BENCH_WINDOW", "OPENGOTHIC_BENCH_VISIBLE"))
    shared = (kind == "batch" and not window and not os.environ.get("RYZEN_BENCH_ARCHIVE")
              and (headless or (os.environ.get("TEMPEST_WINDOW_SIZE", "640x480") == "640x480"
                   and os.environ.get("TEMPEST_OFFSCREEN_FPS", "5") == "5"
                   and os.environ.get("TEMPEST_OFFSCREEN", "1") == "1")))
    root = os.environ.get("RYZEN_SOURCE_ROOT") or scripts.parent
    head = trusted_head(root) if shared else None
    if shared and not head:
        print("gq: unverified checkout, skipping automatic dev-ubuntu upload", file=sys.stderr)
        shared = False
    try:
        mem = gq.memory(os.environ.get("BENCH_MEM", "6G")) if headless else 5 * gq.GIB
    except argparse.ArgumentTypeError as error:
        raise ValueError("Invalid BENCH_MEM") from error
    profiles = [p for p in ("ryzen", "dev-ubuntu") if (shared or p == "ryzen")
                and 0 < mem <= gq.PROFILES[p]["mem"]]
    if not profiles:
        raise ValueError("Bench exceeds pool capacity")
    request = {"name": scenario.stem, "profiles": profiles, "class": kind,
               "threads": 3 if shared and not headless else 4, "mem": mem,
               "gpu_mem": 0 if headless else (2 if shared else 3) * gq.GIB}

    def launch(host, remaining):
        env = dict(os.environ, BENCH_HOST="ryzen" if host == "ryzen" else "dev-ubuntu",
                   RYZEN_HOST=host, RYZEN_LOCK_WAIT=str(math.ceil(remaining)), RYZEN_BENCH_CLASS=kind)
        if host != "ryzen":
            if not head or trusted_head(root) != head:
                raise ValueError("Checkout changed while queued")
            env["GQ_BENCH_HEAD"] = head
            env["DEV_UBUNTU_HOST"] = host
            if not headless:
                env.update(TEMPEST_OFFSCREEN="1", TEMPEST_WINDOW_SIZE="640x480", TEMPEST_OFFSCREEN_FPS="5")
        child = subprocess.Popen([str(scripts / "bench.sh"), *argv], env=env, start_new_session=True)

        def stop(signum, _frame):
            with contextlib.suppress(ProcessLookupError):
                os.killpg(child.pid, signum)

        handlers = {sig: signal.signal(sig, stop) for sig in (signal.SIGINT, signal.SIGTERM, signal.SIGHUP)}
        try:
            code = child.wait()
            return code if code >= 0 else 128 - code
        finally:
            for sig, previous in handlers.items():
                signal.signal(sig, previous)

    return dispatch(request, float(os.environ.get("RYZEN_LOCK_WAIT", 900)), launch)
