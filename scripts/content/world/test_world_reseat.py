"""Tests of the vob re-seat tool (world_reseat.py).

Synthetic worlds test elevation preservation, rotation handling, idempotency, save-bound filtering, earlier-layer
interaction, max-shift safety guards and walk_check round-trips without game data. The last test shifts a real
NEWWORLD chunk in a temporary content folder, runs world_reseat.py --verify through content-convert check-vob-layer
and confirms world_walk_check.py sees every eligible object re-seated; it skips without a local base or converter.
"""
import json
import math
import sys
from pathlib import Path

import numpy as np
import pytest

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import chunk_glb as cg
import world_reseat as reseat
import world_walk_check as walk
from test_world_census import chunk, make_world, square
from test_world_walk_check import raised, tiles, waynet
from world_fixtures import write_glb


def make_vob(
    vid: int,
    visual: str,
    pos: tuple[float, float, float],
    *,
    vob_class: str = 'zCVob',
    rotation: list[list[float]] | None = None,
    show_visual: bool = True,
    visual_type: str = 'MULTI_RESOLUTION_MESH',
    children: list[dict] | None = None,
) -> dict:
    return {
        'id': vid,
        'class': vob_class,
        'type': vob_class,
        'position': list(pos),
        'rotation': rotation if rotation is not None else [[1.0, 0.0, 0.0], [0.0, 1.0, 0.0], [0.0, 0.0, 1.0]],
        'show_visual': show_visual,
        'anim_mode': 'NONE',
        'anim_strength': 0.0,
        'visual_name': visual,
        'associated_visual_type': visual_type,
        'visual': {'type': visual_type, 'name': visual} if visual else None,
        'children': children or [],
    }


def build_base(root: Path, vob_tree: list[dict], height_fn=None) -> Path:
    base = make_world(root, {'0_0': tiles(height_fn) if height_fn else tiles()})
    waynet(base)
    (base / 'worlds' / 'TEST' / 'vobs.json').write_text(json.dumps({'format': 1, 'vobs': vob_tree}))
    return base


def pitch_yaw_matrix(pitch_deg: float, yaw_deg: float) -> list[list[float]]:
    cp, sp = math.cos(math.radians(pitch_deg)), math.sin(math.radians(pitch_deg))
    cy, sy = math.cos(math.radians(yaw_deg)), math.sin(math.radians(yaw_deg))
    rx = np.array([[1.0, 0.0, 0.0], [0.0, cp, -sp], [0.0, sp, cp]])
    ry = np.array([[cy, 0.0, sy], [0.0, 1.0, 0.0], [-sy, 0.0, cy]])
    return [[round(float(v), 6) for v in row] for row in (rx @ ry)]


def test_reseat_raises_and_lowers_preserving_burial_and_rotation(tmp_path):
    rot_tilted = pitch_yaw_matrix(12.0, 35.0)
    vobs = [
        make_vob(10, 'NW_NATURE_TANNE_75P.3DS', (250.0, -15.0, 250.0)),                # buried 15 cm, ground +0.25 m
        make_vob(11, 'NW_NATURE_ROCK_01.3DS', (550.0, 5.0, 550.0), rotation=rot_tilted),  # +5 cm, ground -0.18 m
        make_vob(12, 'NW_NATURE_BUSH_01.3DS', (850.0, 0.0, 850.0)),                    # ground +0.03 m (within tol)
    ]
    base = build_base(tmp_path / 'base', vobs)
    content = tmp_path / 'content'

    def h(i, j):
        if (i, j) == (2, 2):
            return 0.25
        if (i, j) == (5, 5):
            return -0.18
        if (i, j) == (8, 8):
            return 0.03
        return 0.0

    chunk(content / 'worlds' / 'TEST' / 'chunks' / '0_0.glb', *tiles(h))
    layer_doc, report = reseat.plan_reseat(base, 'TEST', content)

    assert report['moved_count'] == 2
    assert report['skipped_count'] == 0
    assert layer_doc['format'] == 1
    by_id = {m['id']: m for m in layer_doc['move']}
    assert set(by_id) == {10, 11}
    assert by_id[10]['position'] == [250.0, 10.0, 250.0]
    assert by_id[11]['position'] == [550.0, -13.0, 550.0]
    assert np.allclose(by_id[11]['rotation'], rot_tilted, atol=1e-6)


def test_reseat_is_idempotent_and_cleans_up_when_terrain_reverts(tmp_path):
    base = build_base(tmp_path / 'base', [make_vob(7, 'NW_NATURE_TANNE_75P.3DS', (1050.0, -10.0, 350.0))])
    content = tmp_path / 'content'
    chunk(content / 'worlds' / 'TEST' / 'chunks' / '0_0.glb', *tiles(raised({(10, 3)}, 0.22)))

    # Before reseat: walk_check lists id 7.
    before = walk.walk_check(base, 'TEST', content)
    assert [o['id'] for o in before['objects']['moved']] == [7]
    assert before['objects']['reseated'] == 0

    # First run writes vobs.d/reseat.json.
    assert reseat.main(['TEST', '--base', str(base), '--content', str(content)]) == 0
    layer_file = content / 'worlds' / 'TEST' / 'vobs.d' / 'reseat.json'
    first_bytes = layer_file.read_bytes()
    doc = json.loads(first_bytes)
    assert doc['move'][0]['id'] == 7
    assert doc['move'][0]['position'] == [1050.0, 12.0, 350.0]

    # Walk check now sees id 7 as already re-seated (no un-seated objects left).
    after = walk.walk_check(base, 'TEST', content)
    assert after['objects']['moved'] == []
    assert after['objects']['reseated'] == 1

    # Second run is byte-for-byte identical (no double-shifting!).
    assert reseat.main(['TEST', '--base', str(base), '--content', str(content)]) == 0
    assert layer_file.read_bytes() == first_bytes

    # Reverting terrain to base height empties move cleanly.
    chunk(content / 'worlds' / 'TEST' / 'chunks' / '0_0.glb', *tiles())
    assert reseat.main(['TEST', '--base', str(base), '--content', str(content)]) == 0
    assert json.loads(layer_file.read_text()) == {'format': 1, 'move': []}


def test_reseat_from_walk_objects_json_matches_live_mode(tmp_path):
    base = build_base(tmp_path / 'base', [
        make_vob(7, 'NW_NATURE_TANNE_75P.3DS', (1050.0, -10.0, 350.0)),
        make_vob(8, 'NW_NATURE_TANNE_75P.3DS', (450.0, 0.0, 450.0)),
    ])
    content = tmp_path / 'content'
    chunk(content / 'worlds' / 'TEST' / 'chunks' / '0_0.glb', *tiles(raised({(10, 3), (4, 4)}, 0.15)))

    walk_out = tmp_path / 'walk_out'
    assert walk.main(['TEST', '--base', str(base), '--content', str(content), '--out', str(walk_out)]) == 0
    objects_json = walk_out / 'TEST_walk_objects.json'

    live_layer, _ = reseat.plan_reseat(base, 'TEST', content)
    from_obj_layer, _ = reseat.plan_reseat(base, 'TEST', content, objects_path=objects_json)
    assert from_obj_layer == live_layer

    # Wrong world name in --objects is rejected.
    with pytest.raises(ValueError, match='expected OTHER'):
        reseat.plan_reseat(base, 'OTHER', content, objects_path=objects_json)


def test_skips_save_bound_classes_movables_and_save_bound_children(tmp_path):
    vobs = [
        make_vob(1, 'NW_NATURE_TANNE_75P.3DS', (150.0, 0.0, 150.0)),
        make_vob(2, 'BENCH_1_OC.ASC', (250.0, 0.0, 150.0), vob_class='oCMobInter'),
        make_vob(3, '', (350.0, 0.0, 150.0), vob_class='zCVobLight'),
        make_vob(4, 'NW_HARBOUR_BARREL_01.3DS', (450.0, 0.0, 150.0)),
        make_vob(5, 'OW_MISC_WALL_TORCH_01.3DS', (550.0, 0.0, 150.0), children=[
            make_vob(6, '', (550.0, 40.0, 150.0), vob_class='zCVobLight'),
        ]),
        make_vob(7, 'NW_NATURE_TREE_01.3DS', (650.0, 0.0, 150.0), children=[
            make_vob(8, 'NW_NATURE_IVY_01.3DS', (650.0, 30.0, 150.0)),
        ]),
        # Hidden movable visual is not classified by MovableVobs::classify (movablevobs.cpp:66).
        make_vob(9, 'NW_CITY_TABLE_01.3DS', (750.0, 0.0, 150.0), show_visual=False),
        # Save-bound ancestor does not block a plain zCVob child (voblayer.cpp:340-345).
        make_vob(10, '', (850.0, 0.0, 150.0), vob_class='zCVobLevelCompo', children=[
            make_vob(11, 'NW_NATURE_ROCK_02.3DS', (850.0, 0.0, 150.0)),
        ]),
    ]
    base = build_base(tmp_path / 'base', vobs)
    content = tmp_path / 'content'
    chunk(content / 'worlds' / 'TEST' / 'chunks' / '0_0.glb',
          *tiles(raised({(i, 1) for i in range(1, 10)}, 0.20)))

    layer_doc, report = reseat.plan_reseat(base, 'TEST', content)
    moved_ids = [m['id'] for m in layer_doc['move']]
    assert moved_ids == [1, 7, 8, 9, 11]

    skipped = {row['id']: (row['reason'], row.get('detail')) for row in report['skipped']}
    assert skipped == {
        2: ('save_bound_class:oCMobInter', None),
        3: ('save_bound_class:zCVobLight', None),
        4: ('movable_vob:barrel', None),
        5: ('save_bound_child:zCVobLight', 'child id 6'),
        6: ('save_bound_class:zCVobLight', None),
        10: ('save_bound_class:zCVobLevelCompo', None),
    }


def test_skips_layer_added_earlier_moved_max_shift_and_missing_ground(tmp_path):
    vobs = [
        make_vob(1, 'NW_NATURE_TANNE_75P.3DS', (150.0, 0.0, 150.0)),  # removed by 01-early.json
        make_vob(2, 'NW_NATURE_TANNE_75P.3DS', (250.0, 0.0, 150.0)),  # moved by 01-early.json
        make_vob(3, 'NW_NATURE_TANNE_75P.3DS', (350.0, 0.0, 150.0)),  # ground jumps +2.2 m (> 1.5 m default)
        make_vob(4, 'NW_NATURE_TANNE_75P.3DS', (450.0, 0.0, 150.0)),  # ground vanishes in B
        make_vob(5, 'NW_NATURE_TANNE_75P.3DS', (1850.0, 0.0, 150.0)),  # ground appears only in B
    ]
    base = build_base(tmp_path / 'base', vobs)
    content = tmp_path / 'content'

    # Content chunk: remove tile (4,1), add tile (18,1), raise (1..3, 1), and deck under id 3 at +2.2 m
    # (note: id 3 stands at y=1.5 m above old ground so +2.2 m ground is within OBJECT_REACH_M=1.0).
    vobs[2]['position'] = [350.0, 150.0, 150.0]
    (base / 'worlds' / 'TEST' / 'vobs.json').write_text(json.dumps({'format': 1, 'vobs': vobs}))

    content_squares = []
    for i in range(16):
        for j in range(16):
            if (i, j) == (4, 1):
                continue
            y = 0.0
            if (i, j) in ((1, 1), (2, 1)):
                y = 0.20
            elif (i, j) == (3, 1):
                y = 2.20
            content_squares.append(square(i, j, 1, y=y))
    content_squares.append(square(18, 1, 1, y=0.0))
    chunk(content / 'worlds' / 'TEST' / 'chunks' / '0_0.glb', *content_squares)

    vobs_d = content / 'worlds' / 'TEST' / 'vobs.d'
    vobs_d.mkdir(parents=True)
    (vobs_d / '01-early.json').write_text(json.dumps({
        'format': 1,
        'remove': [1],
        'move': [{'id': 2, 'position': [250.0, 20.0, 150.0], 'yaw_deg': 0.0}],
        'add': [{'key': 'crate', 'kind': 'mesh', 'visual': 'OWN_CRATE', 'position': [150.0, 0.0, 150.0],
                 'yaw_deg': 0.0, 'collision': 'mesh'}],
    }))

    layer_doc, report = reseat.plan_reseat(base, 'TEST', content, target_layer_name='reseat.json')
    assert layer_doc['move'] == []
    by_key = {(row['id'], row['key']): row['reason'] for row in report['skipped']}
    assert by_key == {
        (2, None): 'moved_by_earlier_layer:01-early.json',
        (3, None): 'exceeds_max_shift',
        (4, None): 'ground_lost',
        (5, None): 'ground_appeared',
        (None, 'crate'): 'layer_added:01-early.json',
    }

    # Increasing --max-shift allows id 3 to move.
    layer_big, _ = reseat.plan_reseat(base, 'TEST', content, target_layer_name='reseat.json', max_shift_m=3.0)
    assert [m['id'] for m in layer_big['move']] == [3]
    assert layer_big['move'][0]['position'] == [350.0, 370.0, 150.0]


def test_rotation_orthonormalization_and_scaled_rejection(tmp_path):
    drifted = [[1.008, 0.004, 0.0], [-0.004, 1.008, 0.0], [0.0, 0.0, 1.0]]      # ~0.016 drift (Spacer-like)
    scaled = [[2.0, 0.0, 0.0], [0.0, 2.0, 0.0], [0.0, 0.0, 2.0]]
    mirrored = [[-1.0, 0.0, 0.0], [0.0, 1.0, 0.0], [0.0, 0.0, 1.0]]
    vobs = [
        make_vob(1, 'FIRE_MEDIUM.PFX', (150.0, 0.0, 150.0), rotation=drifted, visual_type='PARTICLE_EFFECT'),
        make_vob(2, 'NW_NATURE_ROCK_01.3DS', (250.0, 0.0, 150.0), rotation=scaled),
        make_vob(3, 'NW_NATURE_ROCK_01.3DS', (350.0, 0.0, 150.0), rotation=mirrored),
    ]
    base = build_base(tmp_path / 'base', vobs)
    content = tmp_path / 'content'
    chunk(content / 'worlds' / 'TEST' / 'chunks' / '0_0.glb',
          *tiles(raised({(1, 1), (2, 1), (3, 1)}, 0.25)))

    layer_doc, report = reseat.plan_reseat(base, 'TEST', content)
    assert [m['id'] for m in layer_doc['move']] == [1]
    assert report['moved'][0]['rotation_orthonormalized'] is True
    R = np.asarray(layer_doc['move'][0]['rotation'], dtype=np.float64)
    assert float(np.max(np.abs(R.T @ R - np.eye(3)))) < 1e-5
    assert abs(float(np.linalg.det(R)) - 1.0) < 1e-5
    assert {row['id']: row['reason'] for row in report['skipped']} == {
        2: 'non_orthonormal_rotation',
        3: 'non_orthonormal_rotation',
    }


def test_dry_run_and_report_output(tmp_path, capsys):
    base = build_base(tmp_path / 'base', [make_vob(7, 'NW_NATURE_TANNE_75P.3DS', (1050.0, 0.0, 350.0))])
    content = tmp_path / 'content'
    chunk(content / 'worlds' / 'TEST' / 'chunks' / '0_0.glb', *tiles(raised({(10, 3)}, 0.20)))
    rep = tmp_path / 'rep'

    assert reseat.main(['TEST', '--base', str(base), '--content', str(content),
                        '--dry-run', '--report', str(rep)]) == 0
    assert not (content / 'worlds' / 'TEST' / 'vobs.d' / 'reseat.json').exists()
    assert (rep / 'TEST_reseat.md').is_file()
    rep_json = json.loads((rep / 'TEST_reseat.json').read_text())
    assert rep_json['moved_count'] == 1
    assert 'dry-run (not written)' in capsys.readouterr().out


def test_partial_region_update_preserves_existing_moves_outside_region(tmp_path):
    # Two chunks: 0_0 (x 0..64 m) with id 10, and 2_0 (x 128..192 m) with id 20.
    base = make_world(tmp_path / 'base', {
        '0_0': [square(0, 0, 16, y=0.0)],
        '2_0': [square(128, 0, 16, y=0.0)],
    })
    waynet(base)
    vobs = [
        make_vob(10, 'NW_NATURE_TANNE_75P.3DS', (500.0, 0.0, 500.0)),
        make_vob(20, 'NW_NATURE_TANNE_75P.3DS', (13300.0, 0.0, 500.0)),
    ]
    (base / 'worlds' / 'TEST' / 'vobs.json').write_text(json.dumps({'format': 1, 'vobs': vobs}))
    content = tmp_path / 'content'
    chunk(content / 'worlds' / 'TEST' / 'chunks' / '0_0.glb', square(0, 0, 16, y=0.20))
    chunk(content / 'worlds' / 'TEST' / 'chunks' / '2_0.glb', square(128, 0, 16, y=0.35))

    # First run covers whole world -> writes both id 10 and id 20.
    assert reseat.main(['TEST', '--base', str(base), '--content', str(content)]) == 0
    layer_file = content / 'worlds' / 'TEST' / 'vobs.d' / 'reseat.json'
    assert {m['id']: m['position'][1] for m in json.loads(layer_file.read_text())['move']} == {10: 20.0, 20: 35.0}

    # Edit only chunk 0_0 further to +0.40 m and update only --chunks 0_0.
    chunk(content / 'worlds' / 'TEST' / 'chunks' / '0_0.glb', square(0, 0, 16, y=0.40))
    rep_dir = tmp_path / 'rep'
    assert reseat.main(['TEST', '--base', str(base), '--content', str(content),
                        '--chunks', '0_0', '--report', str(rep_dir)]) == 0
    # id 10 is updated to 40 cm AND id 20 (outside 0_0) is preserved at 35 cm!
    assert {m['id']: m['position'][1] for m in json.loads(layer_file.read_text())['move']} == {10: 40.0, 20: 35.0}
    rep = json.loads((rep_dir / 'TEST_reseat.json').read_text())
    assert (rep['moved_count'], rep['retained_count'], rep['total_layer_moves']) == (1, 1, 2)


def test_objects_report_generated_with_target_layer_applied_is_rejected(tmp_path):
    base = build_base(tmp_path / 'base', [make_vob(7, 'NW_NATURE_TANNE_75P.3DS', (1050.0, -10.0, 350.0))])
    content = tmp_path / 'content'
    chunk(content / 'worlds' / 'TEST' / 'chunks' / '0_0.glb', *tiles(raised({(10, 3)}, 0.20)))

    # Apply reseat.json first.
    assert reseat.main(['TEST', '--base', str(base), '--content', str(content)]) == 0
    layer_file = content / 'worlds' / 'TEST' / 'vobs.d' / 'reseat.json'
    before_bytes = layer_file.read_bytes()

    # Now rerun walk_check (which sees id 7 already re-seated and records applied_move_layers=['reseat.json']).
    walk_out = tmp_path / 'walk_after'
    assert walk.main(['TEST', '--base', str(base), '--content', str(content), '--out', str(walk_out)]) == 0
    fresh_objects = walk_out / 'TEST_walk_objects.json'
    doc = json.loads(fresh_objects.read_text())
    assert doc['objects'] == [] and doc['applied_move_layers'] == ['reseat.json']

    # Passing that fresh report back into reseat must fail instead of wiping reseat.json!
    with pytest.raises(ValueError, match='already applied'):
        reseat.plan_reseat(base, 'TEST', content, objects_path=fresh_objects)
    assert layer_file.read_bytes() == before_bytes

    # Even a legacy report without applied_move_layers is rejected when overwriting an existing non-empty layer.
    doc.pop('applied_move_layers')
    legacy_objects = tmp_path / 'legacy_objects.json'
    legacy_objects.write_text(json.dumps(doc))
    with pytest.raises(ValueError, match='already has 1 moves'):
        reseat.plan_reseat(base, 'TEST', content, objects_path=legacy_objects)


def test_content_vobs_json_override_does_not_double_shift(tmp_path):
    # Base: ground at 0, id 10 and id 11 both at y=0.
    base = build_base(tmp_path / 'base', [
        make_vob(10, 'NW_NATURE_TANNE_75P.3DS', (250.0, 0.0, 250.0)),
        make_vob(11, 'NW_NATURE_TANNE_75P.3DS', (550.0, 0.0, 550.0)),
    ])
    content = tmp_path / 'content'
    chunk(content / 'worlds' / 'TEST' / 'chunks' / '0_0.glb', *tiles(raised({(2, 2), (5, 5)}, 0.20)))
    # Content vobs.json override partially raised id 10 to 10 cm (needs +10 cm more -> 20 cm),
    # and fully raised id 11 to 20 cm (already seated -> should emit no move).
    (content / 'worlds' / 'TEST' / 'vobs.json').write_text(json.dumps({
        'format': 1,
        'vobs': [
            make_vob(10, 'NW_NATURE_TANNE_75P.3DS', (250.0, 10.0, 250.0)),
            make_vob(11, 'NW_NATURE_TANNE_75P.3DS', (550.0, 20.0, 550.0)),
        ],
    }))

    # Report-based mode must land id 10 at 20 cm (not 30 cm) and skip id 11.
    walk_out = tmp_path / 'walk_out'
    assert walk.main(['TEST', '--base', str(base), '--content', str(content), '--out', str(walk_out)]) == 0
    obj_layer, obj_rep = reseat.plan_reseat(base, 'TEST', content,
                                            objects_path=walk_out / 'TEST_walk_objects.json')
    assert [m['id'] for m in obj_layer['move']] == [10]
    assert obj_layer['move'][0]['position'] == [250.0, 20.0, 250.0]
    assert obj_rep['moved'][0]['change_m'] == 0.1

    # Live mode must match report-based mode identically.
    live_layer, _ = reseat.plan_reseat(base, 'TEST', content)
    assert live_layer == obj_layer


def test_objects_report_with_content_requires_explicit_content_flag(tmp_path):
    base = build_base(tmp_path / 'base', [make_vob(10, 'NW_NATURE_TANNE_75P.3DS', (250.0, 0.0, 250.0))])
    content = tmp_path / 'content'
    chunk(content / 'worlds' / 'TEST' / 'chunks' / '0_0.glb', *tiles(raised({(5, 5)}, 0.20)))
    # Content overrides horizontal position of id 10 from (250, 250) to (550, 550).
    (content / 'worlds' / 'TEST' / 'vobs.json').write_text(json.dumps({
        'format': 1,
        'vobs': [make_vob(10, 'NW_NATURE_TANNE_75P.3DS', (550.0, 0.0, 550.0))],
    }))
    walk_out = tmp_path / 'walk_out'
    assert walk.main(['TEST', '--base', str(base), '--content', str(content), '--out', str(walk_out)]) == 0
    objects_json = walk_out / 'TEST_walk_objects.json'

    # Omitting --content must be rejected instead of silently falling back to base (250, 250).
    with pytest.raises(ValueError, match='pass --content'):
        reseat.plan_reseat(base, 'TEST', None, objects_path=objects_json)

    # With --content, the relocated horizontal coordinates (550, 550) are preserved.
    layer, _ = reseat.plan_reseat(base, 'TEST', content, objects_path=objects_json)
    assert layer['move'][0]['position'] == [550.0, 20.0, 550.0]


def test_refuses_symlinks_in_content_layer_path(tmp_path):
    base = build_base(tmp_path / 'base', [make_vob(7, 'NW_NATURE_TANNE_75P.3DS', (1050.0, 0.0, 350.0))])
    content = tmp_path / 'content'
    chunk(content / 'worlds' / 'TEST' / 'chunks' / '0_0.glb', *tiles(raised({(10, 3)}, 0.20)))
    victim = tmp_path / 'victim.txt'
    victim.write_text('do-not-touch', encoding='utf-8')

    # Case 1: symlink at vobs.d/reseat.json pointing outside content.
    vobs_d = content / 'worlds' / 'TEST' / 'vobs.d'
    vobs_d.mkdir(parents=True)
    link_file = vobs_d / 'reseat.json'
    link_file.symlink_to(victim)
    with pytest.raises(ValueError, match='symlink'):
        reseat.main(['TEST', '--base', str(base), '--content', str(content)])
    assert victim.read_text(encoding='utf-8') == 'do-not-touch'

    # Case 2: symlinked vobs.d directory pointing outside content.
    link_file.unlink()
    vobs_d.rmdir()
    outside_dir = tmp_path / 'outside'
    outside_dir.mkdir()
    vobs_d.symlink_to(outside_dir)
    with pytest.raises(ValueError, match='symlink'):
        reseat.main(['TEST', '--base', str(base), '--content', str(content)])
    assert not (outside_dir / 'reseat.json').exists()

    # Case 3: explicit --out symlink target is also refused.
    vobs_d.unlink()
    out_link = tmp_path / 'out_link.json'
    out_link.symlink_to(victim)
    with pytest.raises(ValueError, match='symlink'):
        reseat.main(['TEST', '--base', str(base), '--content', str(content), '--out', str(out_link)])
    assert victim.read_text(encoding='utf-8') == 'do-not-touch'


def test_real_newworld_chunk_reseat_verified_by_content_convert(tmp_path):
    try:
        base = reseat.census.resolve_base(None)
    except SystemExit:
        pytest.skip('no base')
    converter = reseat.find_converter()
    if converter is None:
        pytest.skip('no content-convert binary')
    chunk_name = '5_-1'
    src_chunk = base / 'worlds' / 'NEWWORLD' / 'chunks' / f'{chunk_name}.glb'
    if not src_chunk.is_file():
        pytest.skip('no NEWWORLD pilot chunk in base')

    # Shift a real NEWWORLD chunk up by +0.25 m into a temporary content folder.
    content = tmp_path / 'content'
    dst_chunk = content / 'worlds' / 'NEWWORLD' / 'chunks' / f'{chunk_name}.glb'
    raw = cg.read_chunk(src_chunk)
    world_mats = json.loads((base / 'worlds' / 'NEWWORLD' / 'world.json').read_text())['materials']
    mat_index = {m['name']: i for i, m in enumerate(world_mats)}
    prims = []
    for p in raw.primitives:
        pos = p.positions.astype(np.float32).reshape(-1, 3).copy()
        pos[:, 1] += 25.0  # +0.25 m in Gothic cm
        vids = p.vertex_ids.reshape(-1)
        tris = np.arange(len(pos), dtype=np.int64).reshape(-1, 3).tolist()
        m_idx = mat_index.get(p.material.get('name', ''), 0)
        prims.append((m_idx, pos, vids, tris))
    write_glb(dst_chunk, prims, world_mats)

    report_dir = tmp_path / 'report'
    rc = reseat.main([
        'NEWWORLD', '--base', str(base), '--content', str(content),
        '--chunks', chunk_name, '--verify', '--converter', str(converter),
        '--report', str(report_dir),
    ])
    assert rc == 0
    rep = json.loads((report_dir / 'NEWWORLD_reseat.json').read_text())
    assert rep['moved_count'] > 0
    assert rep['verified']['ok'] is True

    # Idempotency on real NEWWORLD.
    layer_file = content / 'worlds' / 'NEWWORLD' / 'vobs.d' / 'reseat.json'
    first_bytes = layer_file.read_bytes()
    assert reseat.main([
        'NEWWORLD', '--base', str(base), '--content', str(content),
        '--chunks', chunk_name,
    ]) == 0
    assert layer_file.read_bytes() == first_bytes

    # Round-trip with world_walk_check: none of the re-seated IDs remain un-seated.
    moved_ids = {row['id'] for row in rep['moved']}
    wc_res = walk.walk_check(base, 'NEWWORLD', content, walk.census.parse_chunks(chunk_name))
    still_unseated = {o['id'] for o in wc_res['objects']['moved'] if o['id'] is not None}
    assert moved_ids.isdisjoint(still_unseated)
    assert wc_res['objects']['reseated'] == len(moved_ids)
