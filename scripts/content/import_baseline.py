"""Capture or compare a Gothic II import baseline without exporting game records."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import tempfile
import time


DEFINITIONS = ('items', 'npcs', 'routines', 'placement')


def encode(value):
    return json.dumps(value, sort_keys=True, separators=(',', ':')).encode()


def digest(values):
    return hashlib.sha256(encode(sorted(values))).hexdigest()


def read(path):
    return json.loads(path.read_bytes())


def binding(path, root):
    sha = hashlib.sha256()
    with path.open('rb') as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b''):
            sha.update(chunk)
    return dict(path=path.relative_to(root).as_posix(), size=path.stat().st_size, sha256=sha.hexdigest())


def inventory(root):
    # Enumerate local files, never follow paths supplied by the manifest.
    files = []
    for path in root.rglob('*'):
        if path.is_symlink():
            raise ValueError('unexpected symbolic link')
        if path.is_file() and path not in (root / 'base.json', root / 'base-files.json'):
            files.append(binding(path, root))
    return sorted(files, key=lambda entry: entry['path'])


def capture(root):
    meta = read(root / 'base.json')
    manifest = root / 'base-files.json'
    if not all(re.fullmatch('[a-f0-9]{64}', meta[k]) for k in ('format_sha256', 'fingerprint')):
        raise ValueError('invalid base identity')
    files = inventory(root)
    if binding(manifest, root) != meta['manifest'] or files != read(manifest)['files']:
        raise ValueError('base inventory differs from manifest')

    keys = []
    links = []
    counts = {}
    for kind in DEFINITIONS:
        count = 0
        for path in (root / 'definitions').glob('*/' + kind + '.json'):
            for row in read(path)['records']:
                key = (kind, path.parent.name, row['symbol'])
                keys.append(key)
                count += 1
                if kind == 'routines':
                    for index, step in enumerate(row['rows']):
                        links.append((*key, index, step['state'], step['waypoint']))
        counts[kind] = count
    worlds = sorted((root / 'content' / 'worlds').glob('*/waynet.json'))
    counts.update(worlds=len(worlds), waypoints=0, dialogue_blocks=0)
    for path in worlds:
        net = read(path)['waynet']
        points = [p['name'] for p in net['points']]
        counts['waypoints'] += len(points)
        keys.extend(('waypoint', path.parent.name, name) for name in points)
        for a, b in net['edges']:
            if min(a, b) < 0 or max(a, b) >= len(points):
                raise ValueError('invalid waypoint edge')
            links.append(('edge', path.parent.name, points[a], points[b]))
    for path in (root / 'outputunits').glob('*.json'):
        if path.name != 'outputunits.json':
            blocks = read(path)['blocks']
            counts['dialogue_blocks'] += len(blocks)
            keys.extend(('line', path.stem, block['name']) for block in blocks)
    if not all(counts.values()) or not links:
        raise ValueError('missing baseline records')
    return dict(fingerprint=meta['fingerprint'], format_sha256=meta['format_sha256'],
                identity_sha256=binding(root / 'base.json', root)['sha256'],
                manifest_sha256=meta['manifest']['sha256'], files=len(files) + 2,
                bytes=sum(f['size'] for f in files) + manifest.stat().st_size + (root / 'base.json').stat().st_size,
                records=counts, keys=len(keys), keys_sha256=digest(keys),
                links=len(links), links_sha256=digest(links))


def compare(actual, expected):
    if actual != expected:
        raise ValueError('baseline mismatch')


def fixture(root, destination):
    # Minimal synthetic slices of the records inspected above, not a playable base.
    def write(name, data):
        path = root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(encode(data))

    for kind in DEFINITIONS:
        row = dict(symbol='TEST_' + kind)
        if kind == 'routines':
            row['rows'] = [dict(state='TEST_STATE', waypoint=destination)]
        write(f'definitions/test/{kind}.json', dict(records=[row]))
    write('content/worlds/test/waynet.json',
          dict(waynet=dict(points=[dict(name='A'), dict(name='B')], edges=[[0, 1]])))
    write('outputunits/test.json', dict(blocks=[dict(name='TEST_LINE')]))
    write('base-files.json', dict(files=inventory(root)))
    write('base.json', dict(fingerprint='1' * 64, format_sha256='2' * 64,
                            manifest=binding(root / 'base-files.json', root)))


def self_test(root):
    start = time.perf_counter()
    fixture(root, 'A')
    cold = capture(root)
    middle = time.perf_counter()
    warm = capture(root)
    end = time.perf_counter()
    compare(warm, cold)
    fixture(root, 'B')
    changed = capture(root)
    if changed['keys_sha256'] != cold['keys_sha256'] or changed['links_sha256'] == cold['links_sha256']:
        raise ValueError('unexpected relation digest')
    try:
        compare(changed, cold)
    except ValueError:
        return dict(cold=dict(seconds=middle-start, **cold), warm=dict(seconds=end-middle, **warm),
                    changed_relation_rejected=True)
    raise RuntimeError('mutation passed comparison')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('base', type=Path, nargs='?')
    parser.add_argument('--compare', type=Path, help='JSON from a previous capture of this same base')
    parser.add_argument('--self-test', action='store_true')
    args = parser.parse_args()
    if args.self_test and args.base is None and args.compare is None:
        with tempfile.TemporaryDirectory() as tmp:
            result = self_test(Path(tmp))
    elif args.base and not args.self_test:
        result = capture(args.base)
        if args.compare:
            compare(result, read(args.compare))
    else:
        parser.error('provide BASE [--compare PATH] or --self-test')
    print(json.dumps(result, indent=2, sort_keys=True))


if __name__ == '__main__':
    try:
        main()
    except (OSError, KeyError, TypeError, ValueError):
        # A parser or filesystem exception might include a private path or game content.
        raise SystemExit('Baseline mismatch or invalid input') from None
