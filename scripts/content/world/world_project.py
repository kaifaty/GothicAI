"""Run the permanent Blender project and recover versioned game data."""
import argparse
import base64
import os
from pathlib import Path
import plistlib
import subprocess
import sys
import tempfile

from world_lock import LOCK, encode, revision, sha, statement, validate
from world_store import WorldStore, atomic, digest, inventory, read, restore, vault_path

ROOT = Path(__file__).resolve().parents[3]
NAME = 'local.gothic-ai.world-backup'


def environment(home, tools, pin):
    base = home/'world-base'
    env = dict(os.environ, JIVAT_BASE_CACHE=str(base/'cache'), JIVAT_BASE_STORE=str(base/'store'),
               JIVAT_WATER_V2='1', WORLD='NEWWORLD.ZEN', BENCH_HOST='local', NO_BUILD='1',
               GAME_BIN=str(tools/'Gothic2Notr'))
    for binary, field in [('content-convert', 'converter'), ('Gothic2Notr', 'engine')]:
        if digest(tools/binary) != pin[field]:
            raise ValueError(f'Incompatible tool {binary}')
    game = read(home/'world-state/storage.json')['installation']
    env['GOTHIC_DIR'] = game
    for name in ('JIVAT_BASE', 'JIVAT_BASE_FINGERPRINT', 'JIVAT_CONTENT'):
        env.pop(name, None)
    subprocess.run([tools/'content-convert', 'resolve', game], env=env, check=True, stdout=sys.stderr)
    path = base/'cache'/pin['base']
    info = read(path/'base.json')
    if info['fingerprint'] != pin['base'] or info['format_sha256'] != pin['base_format']:
        raise ValueError('Incompatible game base')
    pointers = [read(p) for p in (base/'cache/current').glob('*.json')]
    if not any(p['gothic'] == game and Path(p['native_base']['path']) == path for p in pointers):
        raise ValueError('Installation did not resolve to the pinned base')
    env['JIVAT_BASE'] = str(path)
    return env


def cached_game(home, pin):
    path = home/'world-assets'/pin['game']
    if path.exists():
        if sha(encode(inventory(path))) != pin['game']:
            raise ValueError('Local world cache differs from pin')
        return path
    return restore(vault_path(home), pin, home, game_only=True)


def schedule(store):
    if sys.platform != 'darwin':
        raise ValueError('Automatic scheduling requires macOS launchd')
    target = Path.home()/'Library/LaunchAgents'/(NAME+'.plist')
    store.pending.mkdir(exist_ok=True, parents=True)
    logs = Path.home()/'Library/Logs/gothic-ai'
    logs.mkdir(parents=True, exist_ok=True)
    log = str(logs/'world-backup.log')
    spec = dict(Label=NAME, RunAtLoad=True, StartInterval=300, LowPriorityIO=True,
                WatchPaths=[str(store.pending)], StandardOutPath=log, StandardErrorPath=log,
                ProgramArguments=[sys.executable, str(Path(__file__).resolve()), 'sync', '--home', str(store.home)])
    atomic(target, plistlib.dumps(spec))
    domain = f'gui/{os.getuid()}'
    if subprocess.run(['launchctl', 'print', domain+'/'+NAME], stdout=subprocess.DEVNULL,
                      stderr=subprocess.DEVNULL).returncode == 0:
        subprocess.run(['launchctl', 'bootout', domain+'/'+NAME], check=True)
    subprocess.run(['launchctl', 'bootstrap', domain, target], check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action', choices=['sync','status','schedule','pin','restore','verify','edit','play','attest'])
    parser.add_argument('--home', type=Path, default=Path.home()/'.local/share/gothic-ai')
    version = parser.add_mutually_exclusive_group()
    version.add_argument('--ref', help='Commit or tag in the current Git repository')
    version.add_argument('--lock', type=Path, help='Explicit pin or private history entry')
    parser.add_argument('--out', type=Path)
    parser.add_argument('--bench', type=Path)
    parser.add_argument('--key', type=Path, help='SSH signing key for private release verification')
    args = parser.parse_args()
    action = args.action
    if (args.ref or args.lock) and action not in ('play','verify','restore','attest'):
        parser.error('This operation uses the working project')
    if action == 'attest' and not (args.ref and args.key):
        parser.error('attest requires --ref and --key')
    if action == 'restore' and not args.out:
        parser.error('restore requires a new --out directory')
    home = args.home.resolve()
    tools = home/'world-tools'
    store = None if args.ref or args.lock else WorldStore(home)
    if action == 'sync':
        store.sync()
        return
    if action == 'schedule':
        schedule(store)
        return
    if action == 'status':
        path = store.state/'status.json'
        print(dict(read(path) if path.exists() else {}, pending=len(list(store.pending.glob('*.json')))))
        return
    if args.ref:
        commit, pin = revision(args.ref)
    elif args.lock:
        pin = validate(read(args.lock))
    else:
        pin = store.capture()
    if action == 'restore':
        args.out.mkdir(parents=True, exist_ok=False)
        print(restore(vault_path(home), pin, args.out.resolve()))
        return
    env = environment(home, tools, pin)
    if action in ('verify','pin','attest'):
        if action == 'pin':
            store.sync()
        vault = vault_path(home)
        with tempfile.TemporaryDirectory(dir=home/'world-state') as tmp:
            restore(vault, pin, Path(tmp))
        if action == 'pin':
            if store.capture() != pin:
                raise ValueError('World changed during verification. Retry.')
            atomic(args.out or ROOT/LOCK, encode(pin))
        if action == 'attest':
            evidence = statement(commit, pin)
            sig = subprocess.run(['ssh-keygen','-Y','sign','-f',str(args.key),'-n','gothic-world','-'],
                                 input=evidence, capture_output=True, check=True).stdout
            folder = vault/'commits'/commit
            if folder.is_symlink() or folder.parent.is_symlink():
                raise ValueError('Unsafe commit directory')
            atomic(folder/'pin.json', encode(pin))
            atomic(folder/'restore.sig', sig)
            print(base64.b64encode(sig).decode())
        else:
            print(encode(pin).decode())
        return
    if action == 'edit':
        if sha(encode(inventory(store.content))) != store.config['input']:
            raise ValueError('Editor input checksum mismatch')
        blender = os.environ.get('BLENDER', '/Applications/Blender.app/Contents/MacOS/Blender')
        cmd = [blender, '--factory-startup', '--python-exit-code', '1', '--python',
               str(Path(__file__).with_name('world_editor.py')), '--', '--live',
               '--base', env['JIVAT_BASE'], '--content', str(store.content),
               '--region', store.config['region'], '--project', str(store.project),
               '--converter', str(tools/'content-convert')]
    else:
        layer = cached_game(home, pin) if args.ref or args.lock else (store.previews/'latest').resolve(strict=True)
        env['JIVAT_CONTENT'] = str(layer)
        env['TIMEOUT'] = '1200' if args.bench else '86400'
        if args.bench:
            env.pop('KEEP', None)
            env.pop('JIVAT_BENCH_KEEP', None)
        else:
            env['KEEP'] = '1'
        out = args.out or home/'world-state'/('play-'+os.urandom(6).hex())
        cmd = ['/bin/bash', str(ROOT/'scripts/bench.sh'), str((args.bench or tools/'play.bench').resolve()),
               str(out.resolve())]
    os.chdir(ROOT)
    os.execvpe(cmd[0], cmd, env)


if __name__ == '__main__':
    main()
