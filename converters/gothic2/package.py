"""Publish the Gothic II combined base and videos as a content SDK v1 directory."""

import hashlib
import json
import shutil
from pathlib import Path


def _read(path):
    return json.loads(path.read_bytes())


def _write(path, data):
    with path.open('w', encoding='utf-8', newline='\n') as stream:
        json.dump(data, stream, separators=(',', ':'), allow_nan=False)
        stream.write('\n')


def _cross(a, b):
    return (a[1]*b[2] - a[2]*b[1], a[2]*b[0] - a[0]*b[2], a[0]*b[1] - a[1]*b[0])


def _dot(a, b):
    return a[0]*b[0] + a[1]*b[1] + a[2]*b[2]


def _transform(row, parent):
    # scene.json stores world poses in cm, in rows. The SDK needs parent-local
    # columns. Invert the actual parent basis to retain scale and rounding.
    columns = list(zip(*row['rotation']))
    position = row['position']
    if parent is not None:
        a, b, c = zip(*parent['rotation'])
        cofactors = (_cross(b, c), _cross(c, a), _cross(a, b))
        det = _dot(a, cofactors[0])
        if not det:
            raise ValueError('singular placement parent')

        def local(v):
            return [_dot(r, v) / det for r in cofactors]

        columns = [local(v) for v in columns]
        position = local([x - y for x, y in zip(position, parent['position'])])
    # Match the world and mesh GLBs by mirroring X on both sides of the
    # rotation, but keep the SDK's centimetres instead of glTF metres.
    x, y, z = columns
    return [x[0], -x[1], -x[2], 0, -y[0], y[1], y[2], 0,
            -z[0], z[1], z[2], 0, -position[0], position[1], position[2], 1]


def _placements(scene, resource, templates, instances):
    rows = scene['placements']
    world = scene['source']['world']
    for i, row in enumerate(rows):
        if not row['key'].startswith(world + '/'):
            raise ValueError('placement belongs to another world')
        parent = None
        if row['parent'] != 0xffffffff:
            if not 0 <= row['parent'] < i:
                raise ValueError('invalid placement parent')
            parent = rows[row['parent']]
        # The source record binds components and visuals by placement key. Keep
        # the exact key for mods and saves, never persist the local row index.
        key = row['key'].lower()
        template = 'gothic2_template:' + key
        templates.append(dict(id=template, resources=[resource], source_key=row['key']))
        instance = dict(id='gothic2:' + key, source_key=row['key'], template=template,
                        transform=_transform(row, parent))
        if parent is not None:
            instance['parent'] = 'gothic2:' + parent['key'].lower()
        instances.append(instance)


def _summary(base, videos, profile, video_fallbacks):
    programs = _read(base / 'programs/programs.json')
    units = _read(base / 'outputunits/outputunits.json')
    audio = _read(base / 'content/audio/audio.json')
    definitions = {}
    uncaptured = {}
    for kind in ('items', 'npcs', 'routines', 'placement'):
        count = missed = 0
        for path in (base / 'definitions').glob('*/' + kind + '.json'):
            rows = _read(path)['records']
            count += len(rows)
            missed += sum(row['status'] == 'uncaptured' for row in rows)
        definitions[kind] = count
        uncaptured[kind] = missed
    return dict(
        profile=profile, programs=len(programs['programs']), definitions=definitions,
        quests=len(_read(base / 'data/quests.json')['quests']),
        dialogue_nodes=len(_read(base / 'storygraph/story.json')['nodes']),
        dialogue_blocks=sum(len(_read(base / 'outputunits' / (key + '.json'))['blocks'])
                            for key in units['records']),
        sounds=len(audio['sounds']),
        speech=sum(row['class'] == 'speech' for row in audio['sounds'].values()),
        videos=len(videos), video_tracks=sum(len(v['info']['tracks']) for v in videos),
        losses=dict(uncaptured=uncaptured, repeated_video_frames=video_fallbacks,
                    skipped_program_sources=sum(bool(s['skipped']) for s in programs['sources']),
                    skipped_dialogue_sources=sum(bool(s['skipped']) for s in units['sources'])),
    )


def write_package(root: Path, profile: str, video_fallbacks: int) -> dict:
    """Index a fresh import. Run the SDK validator on the staging tree before publication."""
    base = root / 'base'
    videos = _read(root / 'videos/videos.json')['videos']
    report = _summary(base, videos, profile, video_fallbacks)
    locale = profile.rsplit('-', 1)[-1]
    resources, templates, instances = [], [], []
    worlds = 0

    def add(path, digest=None):
        # Alternate language records can coexist in the program and dialogue
        # indexes. Only label the actual projections of the selected profile.
        localized = path in ('base/data/dialogs.json', 'base/data/quests.json', 'base/storygraph/story.json')
        translated = localized or path.startswith('videos/')
        identity = hashlib.sha256((locale + '/' + path if translated else path).encode()).hexdigest()
        if digest is None:
            digest = hashlib.sha256((root / path).read_bytes()).hexdigest()
        record = dict(id='gothic2_resource:' + identity, path=path, sha256=digest,
                      codec='gothic2/' + (Path(path).suffix[1:].lower() or 'binary'))
        # Stock texture names can contain spaces. Preserve the exact base
        # inventory for existing readers and expose a portable SDK path too.
        if ' ' in path:
            record['original_path'] = path
            record['path'] = 'payloads/' + identity
            (root / 'payloads').mkdir(exist_ok=True)
            shutil.copyfile(root / path, root / record['path'])
        if localized:
            record['locale'] = locale
        resources.append(record)
        return record['id']

    # Use the importer's own inventory. The independent SDK validator hashes
    # the listed payloads on disk, including the complete separate video base.
    add('base/base.json')
    add('base/base-files.json')
    for entry in _read(base / 'base-files.json')['files']:
        name = entry['path']
        resource = add('base/' + name, entry['sha256'])
        if name.startswith('content/worlds/') and name.endswith('/scene.json'):
            _placements(_read(base / name), resource, templates, instances)
            worlds += 1
    add('videos/videos.json')
    for video in videos:
        add('videos/' + video['file'], video['sha256'])
    if not instances:
        raise ValueError('empty Gothic II scene')
    # Include report.json in the resource count.
    report.update(resources=len(resources) + 1, worlds=worlds, placements=len(instances),
                  parents=sum('parent' in row for row in instances))
    _write(root / 'report.json', report)
    add('report.json')
    extension = dict(id='gothic2:combined', version=1, required=False, profile=profile,
                     resources=[row['id'] for row in resources])
    _write(root / 'manifest.json', dict(
        schema=1, coordinates='right-handed-y-up-cm', locales=[locale], resources=resources,
        templates=templates, instances=instances, extensions=[extension]))
    return report


def main():
    import argparse
    import subprocess
    import sys
    import tempfile

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('importer', type=Path, help='built gothic2-import executable')
    parser.add_argument('installation', type=Path)
    parser.add_argument('output', type=Path, help='new package directory')
    args = parser.parse_args()
    output = args.output.absolute()
    validator = Path(__file__).resolve().parents[2] / 'sdk/content/validate.py'
    if output.exists() or output.is_symlink():
        parser.error('output already exists')
    if not validator.is_file():
        parser.error('missing SDK validator')
    with tempfile.TemporaryDirectory(dir=output.parent, prefix='.gothic2-') as tmp:
        stage = Path(tmp) / 'package'
        result = subprocess.run([args.importer.resolve(), args.installation, stage],
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        sys.stderr.buffer.write(result.stderr)
        if result.returncode:
            sys.stderr.buffer.write(result.stdout)
            return 1
        profile = result.stdout.splitlines()[-1]
        if not profile.startswith(b'profile '):
            parser.error('missing importer profile')
        report = write_package(stage, profile[8:].decode('ascii'),
                               result.stderr.count(b'displaying previous frame, audio retained'))
        subprocess.run([sys.executable, '-I', validator, stage], check=True)
        if output.exists() or output.is_symlink():
            parser.error('output already exists')
        stage.rename(output)
    print(json.dumps(report, sort_keys=True))
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
