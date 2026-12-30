#!/usr/bin/env python3
"""Verify island evidence, or run it with --run. Thresholds live here, never in the program."""

import argparse
import ast
import gzip
import json
import math
from pathlib import Path, PurePosixPath
import posixpath
import re
import subprocess

MIN_CROSSINGS = 3
CHUNK_METRES = 64
SHOTS = {"beach", "rocks", "hill"}
SYSTEM_ROOTS = ("/usr", "/bin", "/sbin", "/lib", "/lib32", "/lib64", "/etc", "/proc", "/sys", "/dev", "/tmp/.X11-unix", "/selinux", "/var/cache/libx11")
WINDOWS_SYSTEM_ROOTS = (
    "C:/Windows",
    "C:/ProgramData/NVIDIA Corporation",
    "C:/Program Files/NVIDIA Corporation",
    "C:/Program Files/Common Files",
)
# Windows 11 stores OS language .mui packs under WindowsApps/Microsoft.LanguageExperiencePack*
WINDOWS_SYSTEM_PREFIXES = (
    "C:/Program Files/WindowsApps/Microsoft.LanguageExperiencePack",
)
# vulkan-1.dll probes machine-wide layer manifests before applying layer filters.
WINDOWS_VULKAN_MANIFEST_ROOTS = (
    "C:/Windows",
    "C:/ProgramData",
    "C:/Program Files",
    "C:/Program Files (x86)",
)
STEAM_LAYER_MANIFESTS = {'steamoverlayvulkanlayer64.json', 'steamfossilizevulkanlayer64.json'}
WINDOWS_DEVICE_ROOTS = (
    "/Device/Null",
    "/Device/ConDrv",
    "/Device/NamedPipe",
    "/Device/MountPointManager",
    "/Device/CNG",
    "/Device/KsecDD",
    "/Device/DeviceApi",
    "/Device/Afd",
    "/Device/DxgKrnl",
)
# Path operand indices, counting all syscall arguments. execve's argv/env strings are not file operands.
PATH_ARGS = {
    "open": (0,), "creat": (0,), "openat": (1,), "openat2": (1,),
    "stat": (0,), "stat64": (0,), "lstat": (0,), "lstat64": (0,),
    "newfstatat": (1,), "fstatat64": (1,), "statx": (1,),
    "access": (0,), "faccessat": (1,), "faccessat2": (1,),
    "readlink": (0,), "readlinkat": (1,), "execve": (0,), "execveat": (1,),
    "chdir": (0,), "mkdir": (0,), "mkdirat": (1,), "rmdir": (0,),
    "unlink": (0,), "unlinkat": (1,), "rename": (0, 1), "renameat": (1, 3), "renameat2": (1, 3),
    "link": (0, 1), "linkat": (1, 3), "symlink": (0, 1), "symlinkat": (0, 2),
    "chmod": (0,), "fchmodat": (1,), "chown": (0,), "lchown": (0,), "fchownat": (1,),
    "truncate": (0,), "utime": (0,), "utimes": (0,), "utimensat": (1,),
    "statfs": (0,), "statfs64": (0,),
}
AT_CALLS = {name for name in PATH_ARGS if name.endswith('at') or name.endswith('at2') or name in ('openat2', 'statx', 'newfstatat', 'fstatat64')}


def inside(path, root):
    return path == root or path.startswith(root.rstrip('/') + '/')


def path_basename(raw):
    return raw.replace('\\', '/').rsplit('/', 1)[-1]


def normalize_win_path(raw, device_map):
    """Map NT device paths (\\Device\\HarddiskVolumeN\\...) to normalized C:/... form."""
    text = raw.strip()
    for prefix in ('\\??\\', '\\\\?\\'):
        if text.startswith(prefix):
            text = text[len(prefix):]
            break
    if text.startswith(('\\Device\\', '/Device/')):
        slashed = text.replace('/', '\\')
        low = slashed.lower()
        for dev in sorted(device_map or (), key=len, reverse=True):
            dev_bs = dev.replace('/', '\\').rstrip('\\')
            dlow = dev_bs.lower()
            if low == dlow or low.startswith(dlow + '\\'):
                drive = device_map[dev].rstrip('\\/')
                text = drive + slashed[len(dev_bs):]
                break
    text = text.replace('\\', '/')
    if re.match(r'^[a-zA-Z]:', text):
        drive = text[:2].upper()
        rest = text[2:] or '/'
        norm = posixpath.normpath('/' + rest.lstrip('/'))
        return drive + norm
    if text.startswith('/'):
        return posixpath.normpath(text)
    return posixpath.normpath('/' + text)


def inside_win(path, root):
    p = path.lower().rstrip('/')
    r = root.lower().rstrip('/')
    return p == r or p.startswith(r + '/')


def registered_vulkan_manifests(report):
    """Use the Windows runner's HKLM snapshot, even when checking on another host."""
    manifests = set()
    for raw in report.get('vulkan_implicit_manifests') or ():
        if not isinstance(raw, str):
            continue
        path = raw.replace('\\', '/').lower()
        if not re.fullmatch(r'[a-z]:/[^:]+\.json', path) or posixpath.normpath(path) != path:
            continue
        parts = path.split('/')
        if parts[1] == 'users' or 'steamapps' in parts or 'userdata' in parts:
            continue
        if (any(inside_win(path, root) for root in WINDOWS_VULKAN_MANIFEST_ROOTS)
                or parts[-1] in STEAM_LAYER_MANIFESTS
                or (parts[-2] == 'bin' and re.fullmatch(r'vklayer_[a-z0-9_]+\.json', parts[-1]))):
            manifests.add(path)
    return manifests


def win_ancestors(roots):
    """Exact parent directories leading to allowed roots (e.g. D:/gothic-ai for D:/gothic-ai/e2e/...)."""
    ancestors = set()
    for root in roots:
        cur = root.rstrip('/')
        while '/' in cur:
            cur = cur.rsplit('/', 1)[0]
            if re.fullmatch(r'[A-Za-z]:', cur) or not cur:
                break
            ancestors.add(cur.lower())
    return ancestors


def trace_paths_win_etw(text, run_root, device_map):
    """Group win-etw-v1 event IDs by path so manifest probes can be checked separately."""
    paths, errors = {}, []
    dev_map = dict(device_map or {})
    root_pid = None
    saw_meta = False
    exited = False
    file_calls = 0
    for line in text.splitlines():
        if not line.strip():
            continue
        try:
            rec = json.loads(line)
        except json.JSONDecodeError:
            errors.append('unrecognized etw trace line: ' + line[:160])
            continue
        if not isinstance(rec, dict) or 'kind' not in rec:
            errors.append('malformed etw trace record: ' + line[:160])
            continue
        kind = rec['kind']
        if kind == 'meta':
            if rec.get('format') != 'win-etw-v1':
                errors.append(f"unsupported etw trace format: {rec.get('format')}")
                continue
            saw_meta = True
            root_pid = rec.get('root_pid')
            if isinstance(rec.get('device_map'), dict):
                dev_map.update(rec['device_map'])
            # Recordings made before 2026-12-27 have no counters.
            lost = rec.get('lost', dict(events=0, buffers=0))
            if lost['events'] != 0 or lost['buffers'] != 0:
                errors.append(f"etw trace is incomplete: lost {lost['events']} events and {lost['buffers']} buffers")
        elif kind == 'process_exit':
            if root_pid is None or rec.get('pid') == root_pid:
                exited = True
        elif kind == 'process_start':
            img = rec.get('image')
            if isinstance(img, str) and img:
                paths.setdefault(normalize_win_path(img, dev_map), set()).add('process_start')
        elif kind == 'file':
            raw = rec.get('path')
            if not isinstance(raw, str) or not raw:
                errors.append('missing file path in etw record: ' + line[:160])
                continue
            event_id = rec.get('id')
            if not isinstance(event_id, int):
                errors.append('missing file event ID in etw record: ' + line[:160])
                continue
            # NameDelete retires a FileKey mapping. Actual deletion is DeletePath (26).
            if event_id == 11:
                continue
            if event_id != 10:  # NameCreate alone cannot establish that file I/O was traced.
                file_calls += 1
            paths.setdefault(normalize_win_path(raw, dev_map), set()).add(event_id)
        else:
            errors.append(f'unsupported etw record kind: {kind}')
    if not saw_meta:
        errors.append('etw trace missing meta header')
    if not file_calls or not exited:
        errors.append('trace is empty or has no process exit')
    return paths, errors


def arguments(text):
    """Split syscall operands, respecting quoted strings and nested structs/arrays."""
    return re.split(r',\s*(?=(?:[^"\\]*(?:\\.[^"\\]*)*"[^"\\]*(?:\\.[^"\\]*)*")*[^"\\]*$)(?![^\[\]{}]*[\]}])', text)


def trace_paths(text, run_root):
    """Resolve even failed opens, dirfds and child cwd; reject truncated/unparseable traces."""
    cwd, pending, paths, errors = {}, {}, set(), []
    ancestors = {str(parent) for parent in PurePosixPath(run_root).parents}
    calls = 0
    exited = False
    for line in text.splitlines():
        match = re.match(r'(?:\[pid\s+)?(\d+)\]?\s+(.*)', line)
        if not match:
            errors.append('unrecognized trace line: ' + line[:160])
            continue
        pid, body = match.groups()
        cwd.setdefault(pid, run_root)
        if '<unfinished ...>' in body:
            pending[pid] = body.replace('<unfinished ...>', '')
            continue
        if body.startswith('<... '):
            if pid not in pending:
                errors.append('resumed syscall without start: ' + line[:160])
                continue
            body = pending.pop(pid) + re.sub(r'^<\.\.\. \w+ resumed>', '', body)
        if body.startswith('+++ exited with '):
            exited = True
            continue
        if body.startswith(('--- ', '+++ ', 'strace:')):
            continue
        call = re.match(r'(\w+)\((.*)\)\s+=\s+(.*)', body)
        if not call:
            errors.append('unparsed syscall: ' + line[:160])
            continue
        name, raw, result = call.groups()
        calls += 1
        if name in ('clone', 'clone3', 'fork', 'vfork'):
            child = re.match(r'(\d+)', result)
            if child:
                cwd[child[1]] = cwd[pid]
            continue
        if name not in PATH_ARGS:
            errors.append('unsupported file syscall: ' + name)
            continue
        args = arguments(raw)
        resolved = []
        for index in PATH_ARGS[name]:
            if index >= len(args):
                errors.append('missing file operand: ' + line[:160])
                continue
            token = args[index]
            # NULL is valid in utimensat; empty strings designate the annotated fd itself.
            if token == 'NULL':
                continue
            try:
                path = ast.literal_eval(token)
            except (ValueError, SyntaxError):
                errors.append('unparsed file operand: ' + line[:160])
                continue
            if not isinstance(path, str):
                errors.append('non-string path: ' + line[:160])
                continue
            # Canonicalizing a non-link and creating an existing directory can probe
            # each literal parent of the sandbox. Never exempt opens or symlink targets.
            if path in ancestors and (
                (name == 'readlink' and result.startswith('-1 EINVAL ')) or
                (name == 'mkdir' and result.startswith('-1 EEXIST '))
            ):
                continue
            base = cwd[pid]
            if name in ('symlink', 'symlinkat') and index == 0:
                # A relative symlink target is relative to the new link's directory, not the process cwd.
                destination = ast.literal_eval(args[PATH_ARGS[name][-1]])
                if name == 'symlinkat':
                    annotation = re.search(r'<(/[^>]*)>', args[1])
                    if annotation:
                        base = annotation[1]
                    elif args[1] != 'AT_FDCWD' and not destination.startswith('/'):
                        errors.append('unresolved symlink directory fd: ' + line[:160])
                        continue
                base = posixpath.dirname(posixpath.join(base, destination))
            if name in AT_CALLS and index > 0:
                directory = args[index-1]
                annotation = re.search(r'<(/[^>]*)>', directory)
                if annotation:
                    base = annotation[1]
                elif directory != 'AT_FDCWD' and not path.startswith('/'):
                    errors.append('unresolved directory fd: ' + line[:160])
                    continue
            # Normalize after resolving dirfd: '..' can escape an otherwise allowed directory.
            full = posixpath.normpath(posixpath.join(base, path))
            paths.add(full)
            resolved.append(full)
        # -yy resolves returned file descriptors through symlinks. Check those targets as well.
        paths.update(posixpath.normpath(p.removesuffix(' (deleted)')) for p in re.findall(r'<(/[^>]*)>', raw + ' = ' + result))
        if name == 'chdir' and result == '0' and resolved:
            cwd[pid] = resolved[0]
    if pending:
        errors.append(f'{len(pending)} unfinished syscalls')
    if not calls or not exited:
        errors.append('trace is empty or has no process exit')
    return paths, errors


def verify(folder):
    report = json.loads((folder / 'report.json').read_text(encoding='utf-8'))
    context = {k: report[k] for k in ('run_root', 'binary_dir', 'uid', 'program_exit')}
    for extra in ('platform', 'trace_format', 'root_pid', 'device_map', 'vulkan_implicit_manifests', 'total_seconds'):
        if extra in report:
            context[extra] = report[extra]
    is_windows = report.get('platform') == 'windows' or report.get('trace_format') == 'win-etw-v1'
    if context['program_exit'] != 0:
        # A crash before the first event is a program regression, with a persisted verdict even without a clip.
        result = dict(context, passed=False, failures=[f"program exited with code {context['program_exit']}"])
        (folder / 'report.json').write_text(json.dumps(result, indent=2) + '\n')
        return result
    events = [json.loads(line) for line in (folder / 'events.jsonl').read_text(encoding='utf-8').splitlines()]
    failures = []
    def require(ok, reason):
        if not ok:
            failures.append(reason)
    require(bool(events) and events[0]['event'] == 'start', 'missing start event')
    end = events[-1] if events else {}
    require(end.get('event') == 'end' and end.get('completed') is True and end.get('exit_code') == 0
            and context['program_exit'] == 0, 'program did not exit 0 at track end')
    require(30000 <= end.get('ms', 0) <= 60000, 'track duration must be 30–60 seconds')
    kinds = [e['event'] for e in events]
    require('census' in kinds and (folder / 'census.json').is_file(), 'missing content census')
    crossings, axes, jumping, jumps, lands = 0, set(), False, 0, 0
    previous_ms = -1
    for e in events:
        require(e['ms'] >= previous_ms, 'event time went backwards')
        previous_ms = e['ms']
        require(all(math.isfinite(e[k]) for k in ('x', 'y', 'z')), 'non-finite hero position')
        if e['event'] == 'jump':
            require(not jumping and not e['grounded'], 'invalid jump event')
            jumping, jumps = True, jumps + 1
        elif e['event'] == 'land':
            require(jumping and e['grounded'], 'landing without a jump or ground contact')
            jumping, lands = False, lands + 1
        require(e['grounded'] or jumping, f"hero off ground outside a jump at {e['ms']} ms")
        if e['event'] == 'chunk':
            a = tuple(map(int, e['from'].split(',')))
            b = tuple(map(int, e['to'].split(',')))
            require(len(a) == len(b) == 2 and a != b, 'invalid chunk crossing')
            require(b == (math.floor(e['x']/CHUNK_METRES), math.floor(e['z']/CHUNK_METRES)), 'chunk does not match hero position')
            axes.update(i for i in range(2) if a[i] != b[i])
            crossings += 1
    require(crossings >= MIN_CROSSINGS, f'only {crossings} chunk crossings; need {MIN_CROSSINGS}')
    require(len(axes) == 2, 'chunk crossings must cover both X and Z axes')
    transitions = [e for e in events if e['event'] == 'residency']
    for e in transitions:
        require(bool(re.fullmatch(r'-?\d+,-?\d+', e['id'])) and e['from'] != e['to']
                and {e['from'], e['to']} <= {'Outside', 'Far', 'Near'}, 'invalid residency transition')
    loads = sum(e['ms'] > 0 and e['from'] == 'Far' and e['to'] == 'Near' for e in transitions)
    unloads = sum(e['ms'] > 0 and e['from'] == 'Near' and e['to'] == 'Far' for e in transitions)
    require(loads > 0 and unloads > 0, f'near-belt streaming missing after startup: {loads} Far→Near, {unloads} Near→Far')
    require(jumps > 0 and lands == jumps and not jumping, f'jump/landing missing or incomplete: {jumps} jumps, {lands} landings')
    samples = [e['ms'] for e in events if e['event'] == 'position']
    require(bool(samples) and max(b-a for a, b in zip([0]+samples, samples+[end.get('ms', 0)])) <= 117,
            'position samples missing or more than 117 ms apart')
    shots = {e['name'] for e in events if e['event'] == 'shot' and path_basename(e['file']) == e['name']+'.png'
             and (folder / (e['name']+'.png')).is_file()}
    require(SHOTS <= shots, 'missing shots: ' + ', '.join(sorted(SHOTS-shots)))
    require((folder / 'clip.mp4').is_file(), 'missing clip.mp4')
    texture_loads = sum(e['event'] == 'texture' and e['ms'] > 0 for e in events)
    require(texture_loads > 0, 'missing texture loads after startup')
    if is_windows:
        dev_map = report.get('device_map') or {}
        with gzip.open(folder / 'etw-trace.jsonl.gz', 'rt', encoding='utf-8') as trace:
            paths, errors = trace_paths_win_etw(trace.read(), context['run_root'], dev_map)
        win_run = normalize_win_path(context['run_root'], dev_map)
        win_bin = normalize_win_path(context['binary_dir'], dev_map)
        allowed = WINDOWS_SYSTEM_ROOTS + WINDOWS_DEVICE_ROOTS + (win_run, win_bin)
        exact_allowed = win_ancestors(allowed)
        # Windows 11 MUI loader probes <parent>/SystemResources/engine-island.exe.mun beside the executable.
        bin_parent = win_bin.rstrip('/').rsplit('/', 1)[0] if '/' in win_bin else ''
        if bin_parent:
            exact_allowed.add(f'{bin_parent}/SystemResources/engine-island.exe.mun'.lower())
        manifests = registered_vulkan_manifests(report)
        win_prefixes = tuple(p.lower() for p in WINDOWS_SYSTEM_PREFIXES)
        forbidden = sorted(
            p for p, event_ids in paths.items()
            if not re.fullmatch(r'[A-Z]:/', p) and p != '/'
            and p.lower().rstrip('/') not in exact_allowed
            and not (p.lower() in manifests and event_ids <= {10, 12})  # NameCreate, Create
            and not any(inside_win(p, root) for root in allowed)
            and not any(p.lower().startswith(pref) for pref in win_prefixes)
        )
    else:
        with gzip.open(folder / 'strace.log.gz', 'rt') as trace:
            paths, errors = trace_paths(trace.read(), context['run_root'])
        allowed = SYSTEM_ROOTS + (context['run_root'], context['binary_dir'], f"/run/user/{context['uid']}")
        forbidden = sorted(p for p in paths if p != '/' and not any(inside(p, root) for root in allowed))
    require(not forbidden, f'{len(forbidden)} paths outside allowed roots (including failed attempts)')
    failures.extend(errors)
    result = dict(context, passed=not failures, crossings=crossings, loads=loads, unloads=unloads, jumps=jumps,
                  landings=lands, shots=sorted(shots), traced_paths=len(paths), forbidden_paths=forbidden,
                  frame_median_ms=end.get('frame_median_ms'), frame_p95_ms=end.get('frame_p95_ms'),
                  frames=end.get('frames'), duration_ms=end.get('ms'), texture_loads=texture_loads, failures=sorted(set(failures)))
    (folder / 'report.json').write_text(json.dumps(result, indent=2) + '\n')
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder', type=Path)
    parser.add_argument('--run', action='store_true', help='run island.sh instead of checking existing evidence')
    args = parser.parse_args()
    if args.run:
        return subprocess.call([str(Path(__file__).with_name('island.sh')), str(args.folder)])
    try:
        report = verify(args.folder)
    except (OSError, ValueError, KeyError, TypeError, IndexError) as exc:
        print(f'island: invalid or missing evidence: {exc}')
        return 1
    print(json.dumps(report, indent=2))
    return 0 if report['passed'] else 1


if __name__ == '__main__':
    raise SystemExit(main())
