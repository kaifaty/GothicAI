# Windows job objects of the launcher: ctypes or Rust (#2894)

[Issue #2894](https://github.com/kaifaty/GothicAI/issues/2894), part of #2875. **Decision:** [`winproc.py`](../../../launcher/core/src/gothic_launcher/winproc.py) stays in Python. There is no ready way to give the player a compiled module, and the present code neither leaks handles nor fails its tests. No Rust was written.

## Can a ready package reach the player

The Windows archive holds the sources of the launcher core with its `uv.lock`. Setup runs `uv sync --locked`, which downloads locked wheels from PyPI. The same project folder is used from Git on Mac, Linux and Windows.

| Way | Result |
|---|---|
| Wheel put only into the release archive | Does not work. With a Windows-only wheel as a path source, `uv run --locked` stops with "failed to query metadata" on every machine without the file, Linux included (uv 0.12.10). |
| Wheel in Git | A binary in the repository, built and committed again by hand after each change. |
| Built on the player's machine | Needs Cargo, which the issue excludes. |
| Wheel published on PyPI or in a GitHub release | Works without Cargo. It needs a separate package, a Windows build of its own, and each change published before the lock file can name it. |

Only the last way fits, and none of it exists. The issue says to stop before the port in that case.

## What the port would remove

`winproc.py` has 182 lines of code. 95 of them are constants, five structure layouts and twelve prototypes. Another 72 are the job and the resume, with five `CloseHandle` calls, four of them on error paths or in `finally`. The file has not changed since it was written on 2026-10-28.

Handles of the process on ryzen-win (Windows, Python 3.12.3), five rounds of warm-up first, counted four times during each run by [handles.py](handles.py):

| Case | Times | Handles before | After |
|---|---:|---:|---:|
| Job made and closed | 1,000 | 159 | 159 |
| Tree of two processes started and ended | 100 | 162 | 162 |
| Attach and resume refused | 400 | 162 | 162 |
| Supervisor starts and stops a tree | 60 | 174 | 174 |
| Supervisor, attach refused | 60 | 174 | 174 |

`tests/test_windows.py` passed on the same machine, 26 of 26: a killed launcher leaves no process, a restart ends the whole tree, a process joins its job before it runs.

So the port would trade 95 lines of fixed declarations for a package to build, publish and lock.

## When to come back

- Another module needs a compiled wheel for the launcher core, so its publication is already paid for.
- A leak or a wrong layout appears in this file.

`pywin32` publishes ready Windows wheels, 7 MB each. It was not tried.

## Repeating

From `launcher/core` on Windows: `uv run --locked pytest -q tests/test_windows.py` and `uv run --locked python ../../reports/infra/2026-12-31-windows-jobs/handles.py`.
