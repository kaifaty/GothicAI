"""The island gate must reject missing motion and every attempted private file read."""

import gzip
import importlib.util
import json
import os
import shutil
import subprocess
from pathlib import Path

import pytest

from shell_tools import bash_executable, path_with_python3

SPEC = importlib.util.spec_from_file_location('island_check', Path(__file__).resolve().parents[1] / 'island_check.py')
check = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(check)


def evidence(folder):
    context = dict(run_root='/task/run', binary_dir='/task/build', uid=1000, program_exit=0)
    (folder / 'report.json').write_text(json.dumps(context))
    def event(kind, ms, **fields):
        return dict(event=kind, ms=ms, x=1., y=1., z=1., grounded=True, **fields)
    events = [event('start', 0)]
    events += [event('position', ms) for ms in range(100, 30001, 100)]
    events += [event('residency', 100, id='-3,0', **{'from': 'Far', 'to': 'Near'}),
               event('residency', 200, id='2,0', **{'from': 'Near', 'to': 'Far'}),
               event('texture', 200, name='sand', source='/task/run/data/sand.dds'),
               event('jump', 550), event('land', 750)]
    for e in events:
        if 550 <= e['ms'] < 750:
            e['grounded'] = False
    for at, before, after, x, z in [(1000, '0,0', '1,0', 65, 1), (2000, '1,0', '1,1', 65, 65),
                                   (3000, '1,1', '2,1', 129, 65)]:
        e = event('chunk', at, **{'from': before, 'to': after})
        e.update(x=x, z=z)
        events.append(e)
    for at, name in [(1100, 'beach'), (2100, 'rocks'), (3100, 'hill')]:
        (folder / (name+'.png')).write_bytes(b'fixture')
        events.append(event('shot', at, name=name, file=f'/task/run/{name}.png'))
    events.append(event('census', 30000, content={}))
    events.sort(key=lambda e: e['ms'])
    events.append(event('end', 30000, completed=True, exit_code=0, frames=900,
                        frame_median_ms=25, frame_p95_ms=30))
    (folder / 'census.json').write_text('{}')
    (folder / 'clip.mp4').write_bytes(b'fixture')
    with gzip.open(folder / 'strace.log.gz', 'wt') as trace:
        trace.write('100 execve("/task/build/engine-island", ["/task/build/engine-island", "--script", "/not-a-file-operand"], 0x0) = 0\n'
                    '100 readlink("/task", 0x1234, 1023) = -1 EINVAL (Invalid argument)\n'
                    '100 mkdir("/task", 0700) = -1 EEXIST (File exists)\n'
                    '100 openat(AT_FDCWD, "data/sand.dds", O_RDONLY) = 3</task/run/data/sand.dds>\n'
                    '100 openat(AT_FDCWD, "/usr/lib/libc.so", O_RDONLY) = 4</usr/lib/libc.so>\n'
                    '100 +++ exited with 0 +++\n')
    return events


def save(folder, events):
    (folder / 'events.jsonl').write_text(''.join(json.dumps(e)+'\n' for e in events))


def test_pass(tmp_path):
    save(tmp_path, evidence(tmp_path))
    report = check.verify(tmp_path)
    assert report['passed'] and report['crossings'] == 3
    assert report['jumps'] == report['landings'] == 1 and report['forbidden_paths'] == []


@pytest.mark.parametrize('defect,reason', [
    ('exit', 'exit 0'), ('short', '30–60'), ('long', '30–60'),
    ('crossings', 'only 1'), ('two_crossings', 'only 2'), ('axis', 'both X and Z'),
    ('load', 'streaming missing'), ('unload', 'streaming missing'), ('jump', 'jump/landing'),
    ('land', 'incomplete'), ('ground', 'off ground'), ('shot', 'missing shots'),
    ('samples', 'position samples'), ('sparse_samples', 'position samples'), ('census', 'content census'), ('texture', 'texture loads'),
])
def test_motion_failures(tmp_path, defect, reason):
    events = evidence(tmp_path)
    if defect == 'exit':
        events[-1]['completed'] = False
    elif defect == 'short':
        events[-1]['ms'] = 20000
    elif defect == 'long':
        events[-1]['ms'] = 61000
        sample = next(e for e in events if e['event'] == 'position' and e['ms'] == 30000)
        events[-1:-1] = [dict(sample, ms=ms) for ms in range(30100, 61001, 100)]
    elif defect in ('crossings', 'two_crossings'):
        crossings = [e for e in events if e['event'] == 'chunk']
        keep = 1 if defect == 'crossings' else 2
        events = [e for e in events if e not in crossings[keep:]]
    elif defect == 'axis':
        for e in events:
            if e['event'] == 'chunk':
                e.update(z=1., **{'from': '0,0', 'to': '1,0'})
    elif defect in ('load', 'unload', 'jump', 'land', 'census', 'texture'):
        if defect in ('load', 'unload'):
            source = 'Far' if defect == 'load' else 'Near'
            events = [e for e in events if e['event'] != 'residency' or e['from'] != source]
        else:
            events = [e for e in events if e['event'] != defect]
        if defect == 'jump':
            events = [e for e in events if e['event'] != 'land']
            for e in events:
                e['grounded'] = True
    elif defect == 'ground':
        events[0]['grounded'] = False
    elif defect == 'shot':
        (tmp_path / 'hill.png').unlink()
    elif defect == 'samples':
        events = [e for e in events if e['event'] != 'position']
    elif defect == 'sparse_samples':
        events = [e for e in events if e['event'] != 'position' or e['ms'] % 200 == 0]
    save(tmp_path, events)
    report = check.verify(tmp_path)
    assert not report['passed']
    assert any(reason in failure for failure in report['failures']), report


@pytest.mark.parametrize('syscall', [
    'openat(AT_FDCWD, "/task", O_RDONLY) = -1 EACCES (Permission denied)',
    'readlink("/task", "/other", 1023) = 6',
    'mkdir("/task", 0700) = 0',
    'readlink("/task/other", 0x1234, 1023) = -1 EINVAL (Invalid argument)',
    'openat(AT_FDCWD, "/home/player/game/system/Gothic.ini", O_RDONLY) = 3</home/player/game/system/Gothic.ini>',
    'openat(AT_FDCWD, "/home/player/game/system/Gothic.ini", O_RDONLY) = -1 ENOENT (No such file or directory)',
    'openat(7</task/run/data>, "../../../home/player/Gothic.ini", O_RDONLY) = -1 ENOENT',
    'openat(7</home/player/game>, "system/Gothic.ini", O_RDONLY) = -1 ENOENT',
    'openat(AT_FDCWD, "../../game/Gothic.ini", O_RDONLY) = -1 ENOENT',
    'openat(AT_FDCWD, "/task/run/symlink", O_RDONLY) = 3</home/player/game/Gothic.ini>',
    'openat(AT_FDCWD, "/usr-private/Gothic.ini", O_RDONLY) = -1 ENOENT',
])
def test_private_paths_including_failed_opens(tmp_path, syscall):
    save(tmp_path, evidence(tmp_path))
    with gzip.open(tmp_path / 'strace.log.gz', 'at') as trace:
        trace.write('100 '+syscall+'\n')
    report = check.verify(tmp_path)
    assert not report['passed'] and report['forbidden_paths']


def test_child_cwd_and_resumed_call():
    paths, errors = check.trace_paths(
        '100 symlink("../nvidiactl", "/dev/char/195:255") = -1 EEXIST\n'
        '100 chdir("data") = 0\n'
        '100 clone(child_stack=NULL, flags=CLONE_VM|SIGCHLD <unfinished ...>\n'
        '100 <... clone resumed>) = 101\n'
        '101 openat(AT_FDCWD, "sand.dds", O_RDONLY <unfinished ...>\n'
        '101 <... openat resumed>) = 3</task/run/data/sand.dds>\n'
        '101 +++ exited with 0 +++\n', '/task/run')
    assert not errors and '/task/run/data/sand.dds' in paths
    assert '/dev/nvidiactl' in paths and '/task/nvidiactl' not in paths
    assert check.trace_paths('', '/task/run')[1]
    assert check.trace_paths('100 openat(AT_FDCWD, "data", O_RDONLY <unfinished ...>\n', '/task/run')[1]


def test_startup_publications_do_not_count(tmp_path):
    events = evidence(tmp_path)
    for e in events:
        if e['event'] in ('residency', 'texture'):
            e['ms'] = 0
    events.sort(key=lambda e: e['ms'])
    save(tmp_path, events)
    report = check.verify(tmp_path)
    assert not report['passed'] and report['loads'] == report['unloads'] == report['texture_loads'] == 0


def test_crash_before_events_has_verdict(tmp_path):
    (tmp_path / 'report.json').write_text(json.dumps(dict(
        run_root='/task/run', binary_dir='/task/build', uid=1000, program_exit=134)))
    report = check.verify(tmp_path)
    assert not report['passed'] and report['failures'] == ['program exited with code 134']
    assert json.loads((tmp_path / 'report.json').read_text()) == report


@pytest.mark.parametrize('failure,expected', [('configure', 76), ('build', 1), ('contract', 1), ('none', 0)])
def test_remote_build_exit_codes(tmp_path, failure, expected):
    state = tmp_path / 'state'
    tools = tmp_path / 'bin'
    tools.mkdir()
    (state / 'source/scripts').mkdir(parents=True)
    helper = Path(__file__).resolve().parents[1] / 'ryzen-build.sh'
    (state / 'source/scripts/ryzen-build.sh').write_bytes(helper.read_bytes())
    cmake = tools / 'cmake'
    cmake.write_text(r"""#!/bin/sh
echo "$1" >> "$HOME/cmake.calls"
case "$1:$ISLAND_TEST_FAILURE" in
  -S:configure|--build:build) exit 9 ;;
esac
if [ "$1" = --build ]; then
  mkdir -p "$2/jivat" "$2/island"
  binary="$2/jivat/gothic-island-program-test"
  printf '%s\n' '#!/bin/sh' 'test "$ISLAND_TEST_FAILURE" != contract' > "$binary"
  chmod +x "$binary"
  cp "$binary" "$2/jivat/engine-island"
fi
""", encoding='utf-8', newline='\n')
    cmake.chmod(0o755)
    # These preflight tools are not executed by the fake CMake.
    for name in ('ninja', 'gcc', 'g++', 'glslangValidator'):
        shutil.copy(cmake, tools / name)
    environment = dict(os.environ, HOME=str(tmp_path), PATH=path_with_python3(tools),
                       ISLAND_TEST_FAILURE=failure)
    if os.name == 'nt':
        # Use the direct CMake backend. The Linux pool requires fcntl.flock.
        environment['RYZEN_HOST'] = 'dev-ubuntu'
    result = subprocess.run([bash_executable(), helper.with_name('island-remote.sh').as_posix(),
                             'build', state.as_posix(), (state / 'run').as_posix()], env=environment,
                            capture_output=True, text=True, check=False)
    assert result.returncode == expected, result.stdout + result.stderr
    # A missing preflight tool would also return 76 without ever running CMake.
    calls = (tmp_path / 'cmake.calls').read_text(encoding='utf-8').splitlines()
    assert calls == (['-S'] if failure == 'configure' else ['-S', '--build'])
    if not expected:
        assert (state / 'run/runtime/jivat/engine-island').is_file()
        assert (state / 'run/runtime/island').is_dir()
        assert not (state / 'build').exists()


def windows_evidence(folder):
    device_map = {
        r'\Device\HarddiskVolume3': 'C:',
        r'\Device\HarddiskVolume4': 'D:',
    }
    context = dict(
        platform='windows',
        trace_format='win-etw-v1',
        run_root=r'D:\gothic-ai\e2e\wt\island\run-1',
        binary_dir=r'D:\gothic-ai\e2e\wt\island\build\jivat',
        uid=0,
        root_pid=4242,
        program_exit=0,
        device_map=device_map,
    )
    (folder / 'report.json').write_text(json.dumps(context))
    events = evidence(folder)
    # Re-write Windows report and Windows-style shot file paths, remove Linux strace.
    (folder / 'report.json').write_text(json.dumps(context))
    (folder / 'strace.log.gz').unlink()
    for e in events:
        if e['event'] == 'shot':
            e['file'] = rf"D:\gothic-ai\e2e\wt\island\run-1\{e['name']}.png"
        elif e['event'] == 'texture':
            e['source'] = r'D:\gothic-ai\e2e\wt\island\run-1\data\sand.dds'
    trace_lines = [
        dict(kind='meta', format='win-etw-v1', root_pid=4242, pids=[4242], device_map=device_map,
             lost=dict(events=0, buffers=0)),
        dict(kind='process_start', pid=4242, ppid=100, image=r'\Device\HarddiskVolume4\gothic-ai\e2e\wt\island\build\jivat\engine-island.exe'),
        dict(kind='file', id=12, pid=4242, path=r'\Device\HarddiskVolume3\Windows\System32\vulkan-1.dll'),
        dict(kind='file', id=12, pid=4242, path=r'\Device\HarddiskVolume4\gothic-ai\e2e\wt\island\run-1\data\sand.dds'),
        dict(kind='file', id=12, pid=4242, path=r'\Device\HarddiskVolume4\gothic-ai\e2e\wt\island\build\jivat\Tempest.dll'),
        dict(kind='process_exit', pid=4242, exit_code=0),
    ]
    with gzip.open(folder / 'etw-trace.jsonl.gz', 'wt', encoding='utf-8') as trace:
        for row in trace_lines:
            trace.write(json.dumps(row) + '\n')
    return events


def test_windows_etw_pass(tmp_path):
    save(tmp_path, windows_evidence(tmp_path))
    report = check.verify(tmp_path)
    assert report['passed'], report
    assert report['platform'] == 'windows'
    assert report['forbidden_paths'] == []
    assert report['traced_paths'] >= 4


@pytest.mark.parametrize('bad_path', [
    r'\Device\HarddiskVolume4\Games\Gothic II\system\Gothic.ini',
    r'\Device\HarddiskVolume3\Users\andry\.config\gothic-ai\settings.toml',
    r'\Device\HarddiskVolume3\Windows-private\evil.dll',
    r'\Device\HarddiskVolume4\gothic-ai\e2e\wt\island\run-1\..\..\..\..\Games\Gothic II\Gothic.ini',
    r'\Device\HarddiskVolume9\unknown_volume\secret.vdf',
])
def test_windows_etw_rejects_private_paths(tmp_path, bad_path):
    save(tmp_path, windows_evidence(tmp_path))
    with gzip.open(tmp_path / 'etw-trace.jsonl.gz', 'at', encoding='utf-8') as trace:
        trace.write(json.dumps(dict(kind='file', id=12, pid=4242, path=bad_path)) + '\n')
    report = check.verify(tmp_path)
    assert not report['passed'] and report['forbidden_paths'], report


def test_windows_etw_rejects_missing_exit_and_malformed_lines():
    device_map = {r'\Device\HarddiskVolume3': 'C:'}
    _, errors_no_exit = check.trace_paths_win_etw(
        json.dumps(dict(kind='meta', format='win-etw-v1', root_pid=10, device_map=device_map)) + '\n'
        + json.dumps(dict(kind='file', id=12, pid=10, path=r'\Device\HarddiskVolume3\Windows\System32\ntdll.dll')) + '\n',
        r'D:\run', device_map,
    )
    assert any('no process exit' in err for err in errors_no_exit)
    lost = dict(events=0, buffers=2)
    _, errors_lost = check.trace_paths_win_etw(
        json.dumps(dict(kind='meta', format='win-etw-v1', root_pid=10, lost=lost)) + '\n'
        + json.dumps(dict(kind='file', id=12, pid=10, path=r'C:\Windows\System32\ntdll.dll')) + '\n'
        + json.dumps(dict(kind='process_exit', pid=10, exit_code=0)) + '\n',
        r'D:\run', device_map,
    )
    assert errors_lost == ['etw trace is incomplete: lost 0 events and 2 buffers']
    _, errors_bad = check.trace_paths_win_etw('not-json\n', r'D:\run', device_map)
    assert errors_bad


def test_windows_etw_name_delete_does_not_hide_file_operations(tmp_path):
    save(tmp_path, windows_evidence(tmp_path))
    path = r'C:\Users\player\state.sqlite-wal'
    with gzip.open(tmp_path / 'etw-trace.jsonl.gz', 'at', encoding='utf-8') as trace:
        trace.write(json.dumps(dict(kind='file', id=11, pid=4242, path=path)) + '\n')
    assert check.verify(tmp_path)['passed']

    with gzip.open(tmp_path / 'etw-trace.jsonl.gz', 'at', encoding='utf-8') as trace:
        for event_id in (12, 26, 27, 30):
            name = path + str(event_id)
            for kind in (event_id, 11):
                trace.write(json.dumps(dict(kind='file', id=kind, pid=4242, path=name)) + '\n')
    assert check.verify(tmp_path)['forbidden_paths'] == [
        f'C:/Users/player/state.sqlite-wal{i}' for i in (12, 26, 27, 30)
    ]


def test_windows_etw_name_events_alone_are_not_a_trace():
    rows = [
        dict(kind='meta', format='win-etw-v1', root_pid=10),
        dict(kind='file', id=10, pid=10, path=r'C:\Windows\system32\dxgi.dll'),
        dict(kind='file', id=11, pid=10, path=r'C:\Windows\system32\dxgi.dll'),
        dict(kind='process_exit', pid=10),
    ]
    _, errors = check.trace_paths_win_etw('\n'.join(map(json.dumps, rows)), r'D:\run', {})
    assert errors


@pytest.mark.parametrize('steam_dir,sdk_dir', [
    (r'C:\Games\Steam', r'C:\VulkanSDK\1.4.300.0\Bin'),
    (r'D:\Steam', r'E:\Tools\Vulkan SDK\Bin'),
    (r'E:\Игры и программы\Клиент', r'D:\Инструменты\Графика\Bin'),
])
def test_windows_etw_registered_steam_and_sdk_manifests(tmp_path, steam_dir, sdk_dir):
    save(tmp_path, windows_evidence(tmp_path))
    steam = steam_dir + r'\SteamOverlayVulkanLayer64.json'
    sdk = sdk_dir + r'\VkLayer_khronos_validation.json'
    registered = [steam, steam_dir + r'\SteamFossilizeVulkanLayer64.json', sdk]
    rejected = [
        steam_dir + r'\steamapps\common\Gothic II\SteamOverlayVulkanLayer64.json',
        r'C:\Users\player\Steam\SteamOverlayVulkanLayer64.json',
        r'D:\Users\player\Steam\SteamOverlayVulkanLayer64.json',
        steam_dir + r'\userdata\SteamFossilizeVulkanLayer64.json',
        sdk_dir + r'\backup\VkLayer_monitor.json',
        steam_dir + r'\settings.json',
        sdk_dir + r'\VkLayer_khronos_validation.dll',
        sdk_dir + r'\settings.json',
    ]
    report = json.loads((tmp_path / 'report.json').read_text(encoding='utf-8'))
    report['device_map'][r'\Device\HarddiskVolume5'] = 'E:'
    report['vulkan_implicit_manifests'] = registered + rejected
    (tmp_path / 'report.json').write_text(json.dumps(report, ensure_ascii=False), encoding='utf-8')
    devices = {drive: dev for dev, drive in report['device_map'].items()}
    with gzip.open(tmp_path / 'etw-trace.jsonl.gz', 'at', encoding='utf-8') as trace:
        for path in registered:
            for event_id in (12, 10):
                device_path = devices[path[:2]] + path[2:].lower()
                trace.write(json.dumps(dict(kind='file', id=event_id, pid=4242, path=device_path)) + '\n')
    first = check.verify(tmp_path)
    assert first['passed'], first
    assert check.verify(tmp_path) == first  # The saved report must remain usable off the Windows host.

    # Matching names alone must not grant access to unregistered files.
    rejected.extend([steam_dir + r'\copy\SteamOverlayVulkanLayer64.json', sdk_dir + r'\VkLayer_monitor.json'])
    with gzip.open(tmp_path / 'etw-trace.jsonl.gz', 'at', encoding='utf-8') as trace:
        for path in rejected:
            trace.write(json.dumps(dict(kind='file', id=12, pid=4242, path=path)) + '\n')
        trace.write(json.dumps(dict(kind='file', id=26, pid=4242, path=steam)) + '\n')
    assert check.verify(tmp_path)['forbidden_paths'] == sorted(p.replace('\\', '/') for p in rejected + [steam])


def test_windows_etw_vulkan_implicit_manifest_rules(tmp_path):
    save(tmp_path, windows_evidence(tmp_path))
    report = json.loads((tmp_path / 'report.json').read_text())
    report['vulkan_implicit_manifests'] = [
        r'C:\Program Files (x86)\Steam\SteamOverlayVulkanLayer64.json',
        r'D:\Games\Gothic II\evil.json',
        r'C:\Program Files (x86)\Steam\SteamOverlayVulkanLayer64.dll',
    ]
    (tmp_path / 'report.json').write_text(json.dumps(report))
    with gzip.open(tmp_path / 'etw-trace.jsonl.gz', 'at', encoding='utf-8') as trace:
        trace.write(json.dumps(dict(
            kind='file', id=12, pid=4242,
            path=r'\Device\HarddiskVolume3\Program Files (x86)\Steam\SteamOverlayVulkanLayer64.json',
        )) + '\n')
    ok = check.verify(tmp_path)
    assert ok['passed'], ok
    # Re-running verify on the same folder must stay green (report.json keeps vulkan_implicit_manifests and device_map).
    ok_again = check.verify(tmp_path)
    assert ok_again['passed'], ok_again
    # Registry membership alone must not authorize unrelated JSON files.
    with gzip.open(tmp_path / 'etw-trace.jsonl.gz', 'at', encoding='utf-8') as trace:
        trace.write(json.dumps(dict(
            kind='file', id=12, pid=4242,
            path=r'\Device\HarddiskVolume4\Games\Gothic II\evil.json',
        )) + '\n')
    bad = check.verify(tmp_path)
    assert not bad['passed'] and 'D:/Games/Gothic II/evil.json' in bad['forbidden_paths']
