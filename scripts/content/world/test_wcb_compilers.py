"""The set and the comparison of wcb_compilers.py. The cook itself runs in .github/workflows/wcb-compilers.yml."""
import json
import struct

import pytest
import wcb_compilers as wcb


def write_cooked(root, changed=None):
    """A cooked set with one record of zeros in every section; `changed` is (cell, section, byte)."""
    for cell in wcb.CELLS:
        head = bytearray(144)
        head[:4] = b'GWCB'
        struct.pack_into('<I', head, 4, 7)
        struct.pack_into('<IQ', head, 124, len(wcb.SECTIONS), 144)
        table, body = b'', b''
        for kind, (_, stride) in wcb.SECTIONS.items():
            record = bytearray(stride)
            if changed and changed[:2] == (cell, kind):
                record[changed[2]] = 1
            table += struct.pack('<IIIIQQ', kind, stride, 1, 0, 144 + 32 * len(wcb.SECTIONS) + len(body), stride)
            body += record
        path = root / f'chunks/{cell}.wcb'
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(bytes(head) + table + body)
    for name in wcb.BUNDLES:
        (root / name).write_bytes(b'bundle')
    return root


def test_set_is_written_from_integers_alone(tmp_path):
    for name in ('a', 'b'):
        wcb.write_set(tmp_path / name)
    files = sorted(p.relative_to(tmp_path / 'a') for p in (tmp_path / 'a').rglob('*') if p.is_file())
    assert len(files) == 7
    assert all((tmp_path / 'a' / f).read_bytes() == (tmp_path / 'b' / f).read_bytes() for f in files)


def test_edited_cells_need_the_full_transform(tmp_path):
    wcb.write_set(tmp_path)

    def nodes(path):
        data = path.read_bytes()
        size = struct.unpack_from('<I', data, 12)[0]
        return json.loads(data[20:20 + size])['nodes']

    assert nodes(tmp_path / 'world/chunks/1_0.glb') == [{'name': 'cell', 'mesh': 0, 'scale': [0.01, 0.01, 0.01]}]
    child, parent = nodes(tmp_path / 'edit/chunks/1_0.glb')
    assert parent['children'] == [0] and all('rotation' in n and len(set(n['scale'])) == 3 for n in (child, parent))
    assert 'matrix' in nodes(tmp_path / 'edit/chunks/2_0.glb')[0]


def test_compare(tmp_path, capsys):
    sets = [write_cooked(tmp_path / 'a'), write_cooked(tmp_path / 'b')]
    assert wcb.main(['compare', *map(str, sets)]) == 0
    out = capsys.readouterr().out
    assert '2 sets are the same' in out and out.count(' bytes\n') == len(wcb.CELLS) * len(wcb.HIERARCHY)


@pytest.mark.parametrize('kind', wcb.SECTIONS)
def test_compare_names_the_section_that_differs(tmp_path, capsys, kind):
    last = wcb.SECTIONS[kind][1] - 1
    sets = [write_cooked(tmp_path / 'a'), write_cooked(tmp_path / 'b'), write_cooked(tmp_path / 'c', ('2_0', kind, last))]
    assert wcb.main(['compare', *map(str, sets)]) == 1
    out = capsys.readouterr().out
    assert f'2_0 {wcb.SECTIONS[kind][0]}: {sets[0]} and {sets[2]} differ' in out and f'record 0, byte {last}:' in out
    assert '1 differences' in out


def test_compare_reads_the_bundles(tmp_path, capsys):
    sets = [write_cooked(tmp_path / 'a'), write_cooked(tmp_path / 'b')]
    (sets[1] / 'fartiles.wft').write_bytes(b'bundle and more')
    assert wcb.main(['compare', *map(str, sets)]) == 1
    assert 'fartiles.wft:' in capsys.readouterr().out


def test_compare_rejects_another_format(tmp_path):
    sets = [write_cooked(tmp_path / 'a'), write_cooked(tmp_path / 'b')]
    path = sets[1] / 'chunks/0_0.wcb'
    data = bytearray(path.read_bytes())
    data[4] = 8
    path.write_bytes(data)
    with pytest.raises(SystemExit, match='not a .wcb v7'):
        wcb.main(['compare', *map(str, sets)])
