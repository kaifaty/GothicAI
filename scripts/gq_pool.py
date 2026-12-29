"""Shared POSIX client queue. The selected machine's gq owns final admission."""
import argparse
import base64
import contextlib
import fcntl
import json
import math
import os
import re
from pathlib import Path
import signal
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor

import gq
from ryzen_game import gpu_required_mib

# A single SSH probe can time out while the runner is online.
RUNNER_GAP = 60

# Read the installed queue under its own lock. Never transmit commands or environments.
PROBE = """
import json, runpy
from pathlib import Path
backend = runpy.run_path(str(Path.home() / 'gothic-ai/bin' / FILENAME))
q = backend['Queue']()
q.reconcile()
jobs = [dict((k, j[k]) for k in ('id','owner','name','class','status','threads','mem','gpu_mem'))
        for j in q.jobs() if j['status'] not in backend['TERMINAL']]
print(json.dumps(dict(profile=q.profile_name, limits=q.profile, jobs=jobs, disk=q.disk_free(),
                      gpu=backend['gpu_memory_free']() if q.profile_name=='dev-ubuntu' else None)))
"""


def remote(role, code, python=None):
    if role == "ryzen-win":
        python = python or "python"
        if not isinstance(python, str) or not re.fullmatch(r"[a-zA-Z0-9_%.: \\-]+", python):
            raise ValueError("Invalid Windows Python path")
        python = f'"{python}"'
    else:
        python = "python3"
    data = base64.b64encode(code.encode()).decode()
    return f"""{python} -c "import base64;exec(base64.b64decode('{data}'))" """


def probe(role, route, host):
    filename = "gq.py" if role == "ryzen-win" else "gq"
    command = remote(role, PROBE.replace("FILENAME", repr(filename)), route.get("python"))
    try:
        result = subprocess.run(["ssh", "-T", "-oBatchMode=yes", "-oConnectTimeout=2", "--", host, command],
                                capture_output=True, timeout=5, check=True)
        state = json.loads(result.stdout)
        if state["profile"] == role and isinstance(state.get("limits"), dict):
            state["machine"] = route["machine"]
            return state
    except (OSError, ValueError, KeyError, subprocess.SubprocessError):
        pass
    return None


def hosts():
    routes = gq.routes()
    if "DEV_UBUNTU_HOST" in os.environ and "dev-ubuntu" in routes:
        alias = os.environ["DEV_UBUNTU_HOST"]
        if alias not in routes["dev-ubuntu"]["ssh"]:
            raise ValueError("DEV_UBUNTU_HOST is not configured in gq.json")
        routes["dev-ubuntu"]["ssh"] = [alias]
    states = {}
    machines = set()
    with ThreadPoolExecutor(max_workers=len(routes) + 1) as pool:
        probes = {host: pool.submit(probe, role, route, host)
                  for role, route in routes.items() for host in route["ssh"]}
        for route in routes.values():
            for host in route["ssh"]:
                state = probes[host].result()
                if not state:
                    continue
                if state["machine"] in machines:
                    raise ValueError("Multiple queues responded for the same machine. Check SSH aliases.")
                machines.add(state["machine"])
                states[host] = state
                break
    return states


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


def fits(request, state):
    limits = state["limits"]
    if state["profile"] == "dev-ubuntu" and request["gpu_mem"] and not limits.get("offscreen_fps"):
        return False
    return (request["threads"] <= limits["threads"] and request["mem"] <= limits["mem"]
            and request["gpu_mem"] <= limits.get("gpu_mem", math.inf)
            and (request["class"] != "quiet" or limits["quiet"]))


def choose(request, states, others):
    options = []
    for host, state in states.items():
        profile = state["profile"]
        if profile not in request["profiles"]:
            continue
        limits = state["limits"]
        if state["disk"] < limits["min_disk"] or not fits(request, state):
            continue
        # Both Ryzen aliases refer to one physical machine.
        machine = state["machine"]
        reserved = [j for j in others if j.get("machine") == machine]
        pending = [j for j in others if "machine" not in j and profile in j["profiles"] and fits(j, state)]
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
                               limits.get("gpu_reserve", gq.GIB) + used["gpu_mem"] + request["gpu_mem"])
                if (state["gpu"] or 0) < required:
                    continue
            elif used["gpu_mem"] + request["gpu_mem"] > limits["gpu_mem"]:
                continue
        load = max(used[k] / limits[k] for k in ("threads", "mem"))
        options.append((load, host))
    return min(options, key=lambda pair: pair[0])[1] if options else None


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
    answered = None
    try:
        while True:
            states = hosts()
            compatible = [s for s in states.values() if s["profile"] in request["profiles"]]
            now = time.monotonic()
            if any(fits(request, s) for s in compatible):
                answered = now
            elif answered is None or now - answered >= RUNNER_GAP:
                if answered is not None or not compatible:
                    print("gq: no compatible runner online", file=sys.stderr)
                    return 76
                raise ValueError("Job exceeds available pool capacity")
            with locked(root):
                host = choose(request, states, tickets(root, Path(stream.name)))
                if host:
                    profile = states[host]["profile"]
                    request["machine"] = states[host]["machine"]
                    request["host"] = host
                    stream.seek(0)
                    json.dump(request, stream)
                    stream.truncate()
                    stream.flush()
            if host:
                print(f"gq: {request['name']} -> {host}", file=sys.stderr, flush=True)
                return launch(host, profile, max(0, deadline - time.monotonic()))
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
    if args.threads <= 0 or args.mem <= 0 or args.gpu_mem < 0:
        raise ValueError("Job exceeds pool capacity")
    if args.class_ == "batch" and args.max > 7200:
        raise ValueError("Batch jobs cannot exceed two hours")
    request = {"name": args.name, "profiles": profiles, "class": args.class_,
               "threads": args.threads, "mem": args.mem, "gpu_mem": args.gpu_mem}

    def launch(host, profile, remaining):
        options = ["run", "--class", args.class_, "--threads", str(args.threads), "--mem", str(args.mem),
                   "--gpu-mem", str(args.gpu_mem), "--max", str(args.max), "--wait-max", str(remaining),
                   "--name", args.name]
        if args.class_ == "quiet" or args.display or args.display_exclusive:
            # Even an interactive game must wait for a performance run.
            options += ["--display", "--display-exclusive"]
        job = options + ["--"] + command
        if profile != "ryzen-win":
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
        encoded = remote(profile, code, gq.routes()[profile].get("python"))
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
    timing = (os.environ.get("JIVAT_FPS_LOG") == "1"
              or any(line.split()[:1] == ["cadence"] for line in lines)
              or scenario.stem in ("streaming-flythrough", "streaming-shots", "furniture-parts"))
    kind = "quiet" if timing else os.environ.get("RYZEN_BENCH_CLASS", "batch")
    window = any(os.environ.get(k) == "1" for k in ("RYZEN_BENCH_WINDOW", "JIVAT_BENCH_VISIBLE"))
    shared = (kind == "batch" and not window and not os.environ.get("RYZEN_BENCH_ARCHIVE")
              and (headless or (os.environ.get("TEMPEST_WINDOW_SIZE", "640x480") == "640x480"
                   and "TEMPEST_OFFSCREEN_FPS" not in os.environ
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
    profiles = ["ryzen", "dev-ubuntu"] if shared else ["ryzen"]
    if mem <= 0:
        raise ValueError("Bench exceeds pool capacity")
    request = {"name": scenario.stem, "profiles": profiles, "class": kind,
               "threads": 3 if shared and not headless else 4, "mem": mem,
               "gpu_mem": 0 if headless else (2 if shared else 3) * gq.GIB}

    def launch(host, profile, remaining):
        env = dict(os.environ, BENCH_HOST=profile,
                   RYZEN_HOST=host, RYZEN_LOCK_WAIT=str(math.ceil(remaining)), RYZEN_BENCH_CLASS=kind)
        if profile != "ryzen":
            if not head or trusted_head(root) != head:
                raise ValueError("Checkout changed while queued")
            env["GQ_BENCH_HEAD"] = head
            env["DEV_UBUNTU_HOST"] = host
            if not headless:
                env.update(TEMPEST_OFFSCREEN="1", TEMPEST_WINDOW_SIZE="640x480")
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
