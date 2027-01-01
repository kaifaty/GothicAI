"""Open handles of this process while winproc.py starts, stops and refuses process trees."""

import asyncio
import ctypes
import gc
import subprocess
import sys
import time

from gothic_launcher import supervisor as sv
from gothic_launcher import winproc

k = winproc._kernel32()
k.GetCurrentProcess.restype = ctypes.c_void_p
k.GetProcessHandleCount.argtypes = (ctypes.c_void_p, ctypes.c_void_p)


def handles():
    gc.collect()
    n = ctypes.c_uint32()
    assert k.GetProcessHandleCount(k.GetCurrentProcess(), ctypes.byref(n))
    return n.value


CHILD = "import subprocess,sys,time; subprocess.Popen([sys.executable,'-c','import time; time.sleep(600)']); print(1,flush=True); time.sleep(600)"


def tree():
    job = winproc.Job()
    p = subprocess.Popen(
        [sys.executable, "-c", CHILD], creationflags=winproc.CREATION_FLAGS, stdout=subprocess.PIPE
    )
    job.add(p.pid)
    winproc.resume(p.pid)
    p.stdout.readline()
    assert job.active() >= 2
    job.terminate()
    p.wait()
    t = time.monotonic()
    while job.active():
        assert time.monotonic() - t < 10
        time.sleep(0.005)
    job.close()
    p.stdout.close()


def refused():
    job = winproc.Job()
    for f in (job.add, winproc.resume):
        try:
            f(0xFFFFFFF0)
        except OSError:
            pass
        else:
            raise AssertionError("no error")
    job.close()


def run(name, f, n):
    for _ in range(5):
        f()
    seen = [handles()]
    t = time.perf_counter()
    for i in range(n):
        f()
        if (i + 1) % (n // 4) == 0:
            seen.append(handles())
    print(
        f"{name}: {n} times, handles {seen}, {1000 * (time.perf_counter() - t) / n:.1f} ms each", flush=True
    )


run("job made and closed", lambda: winproc.Job().close(), 1000)
run("a tree of two started and ended", tree, 100)
run("refused attach and resume", refused, 400)


async def restarts():
    async def one():
        p, job = await sv._start([sys.executable, "-c", CHILD], stdout=asyncio.subprocess.PIPE)
        await p.stdout.readline()
        await sv._end_job(p, job)

    async def failed():
        real = winproc.Job.add

        def refuse(self, pid):
            raise OSError("refused")

        winproc.Job.add = refuse
        try:
            await sv._start([sys.executable, "-c", CHILD], stdout=asyncio.subprocess.PIPE)
        except OSError:
            pass
        finally:
            winproc.Job.add = real
        await asyncio.sleep(0.05)

    for name, f, n in (("supervisor start and stop", one, 60), ("supervisor, attach refused", failed, 60)):
        for _ in range(5):
            await f()
        seen = [handles()]
        for i in range(n):
            await f()
            if (i + 1) % (n // 4) == 0:
                await asyncio.sleep(0.2)
                seen.append(handles())
        print(f"{name}: {n} times, handles {seen}", flush=True)


asyncio.run(restarts())
