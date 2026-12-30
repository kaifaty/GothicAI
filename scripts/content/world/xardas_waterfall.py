"""Replace Xardas' Tower Waterfall (NEWWORLD/4,-4,5,-4) with the ST-FLIP baked envelope mesh and bowl flow UV.

Usage via world_edit.py:
    python3 scripts/content/world/world_edit.py build-region xardas-waterfall-1 \\
        --set xardas-waterfall --region NEWWORLD/4,-4,5,-4 \\
        --edit scripts/content/world/xardas_waterfall.py

Reads `envelope_sheet_world.obj` and `hotspots.json` from $XARDAS_WATERFALL_BAKED
(default: ~/.local/share/gothic-ai/content-staging/xardas-waterfall/baked).
"""
from __future__ import annotations

import json
import os
from math import sin
from pathlib import Path

import bmesh
import bpy
from mathutils import Vector

import world_bpy

INPUTS: list[Path] = []
PARAMETERS = {
    'site': 'xardas-tower-waterfall',
    'box_gothic_cm': [28500.0, 3000.0, -25500.0, 33000.0, 7800.0, -21000.0],
    'remove_materials': ['OWODWFALL_WATERFALL_01', 'OWODWFALL_HITSURFACE_A0'],
    'envelope_material': 'OWN_WFALL_XARDAS_01',
    'veil_material': 'OWN_WFALL_XARDAS_VEIL',
    'crown_material': 'OWN_WFALL_XARDAS_CROWN',
    'trickle_material': 'OWN_WFALL_XARDAS_TRICKLE',
    'collar_material': 'OWN_WFALL_XARDAS_COLLAR',
    'crown_rock_material': 'OWN_WFALL_WETROCK_01',
    'bowl_material': 'OWN_WFALL_XARDAS_BOWL',
    'pool_source_material': 'NW_MISC_SWAMPWATER_SEA_01',
    'rock_template_material': 'NW_MISC_CAVEWALL_02',
    'bowl_target_edge_cm': 48.0,
}

DEFAULT_BAKED = Path.home() / '.local/share/gothic-ai/content-staging/xardas-waterfall/baked'


def _in_box_cm(co_blender: Vector, box_cm: list[float]) -> bool:
    g = world_bpy.to_gothic(co_blender)
    return (box_cm[0] <= g.x <= box_cm[3]
            and box_cm[1] <= g.y <= box_cm[4]
            and box_cm[2] <= g.z <= box_cm[5])


def _load_obj(path: Path) -> tuple[list[tuple[float, float, float]], list[tuple[float, float]], list[tuple[tuple[int, int], ...]]]:
    verts: list[tuple[float, float, float]] = []
    uvs: list[tuple[float, float]] = []
    faces: list[tuple[tuple[int, int], ...]] = []
    for line in path.read_text().splitlines():
        if line.startswith('v '):
            p = line.split()
            # envelope_sheet_world.obj is in Blender meters; world_edit chunks are in Blender cm.
            verts.append((float(p[1]) * 100.0, float(p[2]) * 100.0, float(p[3]) * 100.0))
        elif line.startswith('vt '):
            p = line.split()
            uvs.append((float(p[1]), float(p[2])))
        elif line.startswith('f '):
            corners = []
            for tok in line.split()[1:]:
                parts = tok.split('/')
                vi = int(parts[0]) - 1
                ti = int(parts[1]) - 1 if len(parts) > 1 and parts[1] else vi
                corners.append((vi, ti))
            if len(corners) >= 3:
                faces.append(tuple(corners))
    return verts, uvs, faces


def _ensure_material(me: bpy.types.Mesh, name: str, texture: str, template_name: str,
                     *, disable_collision: bool | None = None, clear_ani: bool = False,
                     fallback_solid: bool = False) -> int:
    for idx, mat in enumerate(me.materials):
        if world_bpy.gothic_name(mat) == name:
            return idx
    template = next((m for m in me.materials if world_bpy.gothic_name(m) == template_name), None)
    if template and template.get('gothic'):
        record = template['gothic'].to_dict()
    elif fallback_solid:
        # Solid cliff rock fallback (group=2 stone, alpha_func=1 SOLID) so Material::loadAlphaFunc
        # classifies OWN_WFALL_WETROCK_01 as Material::Solid even on minimal synthetic chunks.
        record = {'name': name, 'group': 2, 'alpha_func': 1}
    else:
        record = {'name': name}
    record.pop('index', None)
    record['name'] = name
    record['texture'] = texture
    if disable_collision is not None:
        record['disable_collision'] = bool(disable_collision)
    if clear_ani:
        record['tex_ani_map_dir'] = [0.0, 0.0]
        record['tex_ani_fps'] = 0.0
    mat = bpy.data.materials.new(name)
    mat['gothic'] = record
    me.materials.append(mat)
    return len(me.materials) - 1


def _move_firs(bm, names):
    # These are part of the world mesh. Each trunk, tip and tier of branches
    # is a separate island. Match their centres before moving any of them.
    # Gothic cm: original X/Z, new X/Z, root height just inside the hillside.
    sites = [
        (30042, -24132, 29600, -24400, 5780),
        (30452, -23981, 30200, -25100, 6820),
        (30898, -23832, 29700, -24750, 6190),
        (31330, -23784, 31400, -25100, 6880),
        (31494, -23740, 31760, -24950, 6500),
        (31777, -23619, 31990, -24600, 5850),
    ]
    trees = [[] for _ in sites]
    parts = {v for f in bm.faces if names[f.material_index] in ('NW_NATURE_TREE_NEEDLE_03', 'NW_NATURE_BARK_02')
             for v in f.verts}
    while parts:
        island = [parts.pop()]
        for v in island:
            for edge in v.link_edges:
                other = edge.other_vert(v)
                if other in parts:
                    parts.remove(other)
                    island.append(other)
        centre = world_bpy.to_gothic(sum((v.co for v in island), Vector()) / len(island))
        for tree, (x, z, *_) in zip(trees, sites):
            if (centre.x-x)**2 + (centre.z-z)**2 < 60**2:
                tree.extend(island)
                break
    for tree, (x, z, tx, tz, root) in zip(trees, sites):
        # Four trunk vertices, a ten-vertex tip and eight pairs of branch cards.
        if len(tree) != 86:
            raise ValueError(f'Incomplete fir at {x}, {z}: {len(tree)} vertices')
        delta = Vector((x-tx, z-tz, root-min(v.co.z for v in tree)))
        for v in tree:
            v.co += delta


def _fade(t):
    t = min(1., max(0., t))
    return t*t*(3.-2.*t)


def _channel(s):
    """Bank positions (Gothic X, cm) at distance s upstream from the brink."""
    bend = _fade((s-460)/460)
    head = _fade((s-900)/340)
    centre = 30930 - 48*sin(s/165) + 35*bend - 155*head
    width = 542 - 276*bend - 110*head + 25*sin(s/79)*_fade(s/180) - 46*_fade((170-s)/170)
    spine = 30932 - 24*sin(s/93)
    split = 164*_fade((575-s)/300) + 32*_fade((180-s)/180)
    # The two strips share the same centre vertex above the rock spur.
    middle = spine + (centre-spine)*_fade((s-440)/250)
    return centre-width, middle-split, middle+split, centre+width


def _level(x, s):
    # The two recorded surfaces turn over at 64.18 and 63.87 m. Match
    # their different heads, then accelerate over the upper rock shelves.
    east = _fade((x-30780)/290)
    return (6430 + .115*s - 31*east*_fade((575-s)/290)
            - (42 + 6*sin(x/58))*_fade((205-s)/205)
            + 72*_fade((s-470)/245) + 120*_fade((s-820)/310))


def _brook(ctx, bm, slot):
    """Continuous sloping WATER mesh feeding both recorded arms."""
    layer = ctx.chunk_layer(bm)
    owner = ctx.chunk_number('4_-4')
    uv = bm.loops.layers.uv.verify()
    verts, faces = [], []
    previous = None
    for s in range(-60, 1321, 20):
        left, a, b, right = _channel(s)
        # Bury both margins in the banks. At the fork keep the seam welded
        # until the ridge projects through the surface.
        gap = max(0., (b-a)*.5-109)
        mid = (a+b)*.5
        row = []
        for lo, hi in ((left-110, mid-gap), (mid+gap, right+110)):
            strip = []
            for i in range(15):
                if i == 0 and row and not gap:
                    strip.append(row[0][-1])
                    continue
                x = lo+(hi-lo)*i/14
                # Continue the river under the first bend of the recorded
                # sheet. The two lips have different heads and widths.
                east = bool(row)
                cx = 31301 if east else 30587
                u = (i-7)/7
                jet = _fade((60-s)/120)
                x += (cx + u*(182 if east else 169) - .24*s - x)*jet
                run = s + (30*u + 12*u*u)*jet*_fade((s+60)/60)
                d = max(0., .2423*(x-cx) - .9702*(run + (36 if east else 24)))
                # Same horizontal release speed as round_inlets (320 cm/s).
                h = (6387 if east else 6418) + .135*run - 981*d*d/(2*320**2)
                h -= 21 + 4*sin(x/43) + 10*u**4 + 6*_fade(-s/60)
                level = _level(x,run)
                level += (h-level)*_fade((160-s)/145)
                v = bm.verts.new((-x, 23700+run, level))
                verts.append(v)
                strip.append(v)
            row.append(strip)
        if previous:
            for near, far in zip(previous, row):
                for i in range(14):
                    f = bm.faces.new((near[i], far[i], far[i+1], near[i+1]))
                    f[layer] = owner
                    f.material_index = slot
                    f.smooth = True
                    for loop in f.loops:
                        loop[uv].uv = (loop.vert.co.x/512, loop.vert.co.y/512)
                    faces.append(f)
        previous = row
    ctx.allow_open(faces, 'xardas-feeder-stream')
    bmesh.ops.triangulate(bm, faces=faces)
    ctx.mark_new(bm, verts)


def _rock_uv(face, uv):
    # Reproject steep banks after cutting the channel. The original
    # hillside UVs stretch vertically on the new cliff faces.
    axis = max(range(3), key=lambda i: abs(face.normal[i]))
    u, v = ((1, 2), (0, 2), (0, 1))[axis]
    for loop in face.loops:
        p = loop.vert.co
        loop[uv].uv = (p[u]/360, p[v]/360)


def _outcrops(ctx, bm, slot):
    # Closed, collidable rock outcrops in Gothic cm. The first pair
    # carries the bed across the recess behind the falling sheets.
    layer = ctx.chunk_layer(bm)
    owner = ctx.chunk_number('4_-4')
    uv = bm.loops.layers.uv.verify()
    sills = (
        (30572, 104, 6262, 274, 174, 104),
        (31292, 106, 6230, 268, 178, 104),
    )
    boulders = (
        (30300, 57, 6372, 131, 146, 96),
        (30877, 55, 6370, 130, 157, 90),
        (31020, 118, 6350, 90, 110, 82),
        (30750, 1308, 6875, 285, 158, 162),
        (30600, 1150, 6780, 133, 186, 152),
        (31071, 1210, 6726, 105, 163, 183),
        (31184, 918, 6584, 127, 174, 124),
        (30710, 760, 6505, 167, 107, 104),
        (30479, 647, 6532, 102, 181, 111),
        (31367, 557, 6424, 154, 91, 101),
        (30929, 505, 6431, 94, 146, 104),
        (30365, 265, 6427, 94, 157, 125),
        (31482, 232, 6368, 78, 115, 80),
    )
    for rock in sills + boulders:
        x, s, h, rx, rs, rh = rock
        sill = rock in sills
        verts = bmesh.ops.create_icosphere(bm, subdivisions=3 if sill else 2, radius=1.)['verts']
        for v in verts:
            a, b, c = v.co
            if sill:
                # Broad submerged sills with shallow tops at the brink.
                k = (a**6+b**6+c**6)**(-1/6)
                v.co = (-x+rx*a*k, 23700+s+rs*b*k, h+rh*c*k+16*b)
            else:
                scale = 1. + .085*sin(x+4*a-3*b+2*c)
                v.co = (-x+rx*a*scale, 23700+s+rs*b*scale, h+rh*(c+.09*a-.08*b)*scale)
        for f in {f for v in verts for f in v.link_faces}:
            f[layer] = owner
            f.material_index = slot
            f.normal_update()
            _rock_uv(f, uv)
        ctx.mark_new(bm, verts)


def _shape_gorge(ctx, bm, names):
    # Refine only the cliff around the two falls. Keep the GLB's UV seams,
    # chunk ownership and original vertex IDs on the surviving corners.
    rock = names.index(PARAMETERS['rock_template_material'])

    def local(co):
        x, y, z = co
        return (-31950 < x < -29950 and 22800 < y < 24550 and 4200 < z < 6600
                and (z > 5200 or y < 23900))

    def refine(e):
        p = (e.verts[0].co + e.verts[1].co) * .5
        if -31900 < p.x < -29900 and 23600 < p.y < 25300 and p.z > 5600:
            return e.calc_length() > 52 and not e.is_boundary
        return e.calc_length() > 75 and local(p)

    # A split can invalidate BMesh handles. Identify the new corners by
    # position before displacing anything, including across material seams.
    originals = {v.co[:] for v in bm.verts}
    for _ in range(6):
        cut = [e for e in bm.edges if refine(e)
               and e.link_faces and all(f.material_index == rock for f in e.link_faces)]
        if not cut:
            break
        bmesh.ops.subdivide_edges(bm, edges=cut, cuts=1, use_grid_fill=True, use_single_edge=True)
        bmesh.ops.triangulate(bm, faces=[f for f in bm.faces if len(f.verts) > 3])

    ctx.mark_new(bm, [v for v in bm.verts if v.co[:] not in originals])

    for v in bm.verts:
        if not local(v.co) or not v.link_faces or any(f.material_index != rock for f in v.link_faces):
            continue
        x, h, z = world_bpy.to_gothic(v.co)
        # Raise the rock behind the two inlets. Blend into the existing
        # ridge and keep a rocky saddle between the arms.
        bank = _fade((x-29950)/410)*_fade((31950-x)/450)*_fade((z+24550)/500)*_fade((-z-23150)/480)
        west = _fade((265-abs(x-30580))/140)
        east = _fade((280-abs(x-31290))/165)
        crest = 6580 - 165*west - 205*east
        h += max(0., crest-h)*.86*_fade((h-5200)/760)*bank
        # Back and sides of the falling surface, measured over 240 frames.
        # Let the edges graze the rock while the centre falls freely.
        drop = max(0., 6300-h)
        left = _fade((x-30200)/205)*_fade((30960-x)/155)
        right = _fade((x-30970)/135)*_fade((31760+.06*drop-x)/220)
        back = -23860 + .22*drop + min(drop,450.)*.18
        blend = max(left, right)*_fade((h-4200)/350)*_fade((z+22800)/-250)*_fade((6330-h)/220)
        # Compress overhangs instead of snapping all vertices to one plane.
        depth = max(0., z-back+95)
        v.co.y += blend*depth*depth/(95+depth)
        v.co.z = h

    # Cut the shared bed and raise its banks before it divides around
    # the spine. Blend out before the original cliff and region boundary.
    for v in bm.verts:
        x, h, z = world_bpy.to_gothic(v.co)
        s = -z-23700
        if not (29900 < x < 31900 and -80 < s < 1460 and h > 5450):
            continue
        if any(f.material_index != rock for f in v.link_faces):
            continue
        left, a, b, right = _channel(s)
        edge = max(left-x, x-right)
        bank = max(edge, min(x-a,b-x) - max(0., s-575))
        detail = sin(x/57+s/87)*sin(s/53) + .42*sin((x-s)/34)
        bottom = -81 + 18*detail + 24*_fade((s-600)/400)
        relief = bottom + (108-bottom)*_fade((bank+75+22*detail)/185)
        relief += (40*detail + 43*sin(.017*s+x/132))*_fade((bank+24)/148)
        # Tuck the upstream end under the rock at the spring.
        relief += 190*_fade((s-1180+20*detail)/122)
        weight = _fade((300-edge)/198)*_fade((s+90)/110)*_fade((1460-s)/140)*_fade((h-5450)/420)
        v.co.z += weight*(_level(x,s)+relief-h)

    bm.normal_update()
    uv = bm.loops.layers.uv.verify()
    for f in bm.faces:
        if f.material_index != rock:
            continue
        x, y, z = f.calc_center_median()
        if -31830 < x < -30000 and 23690 < y < 25100 and z > 5900:
            _rock_uv(f, uv)
    _outcrops(ctx, bm, rock)


def edit(ctx) -> None:
    baked_dir = Path(os.environ.get('XARDAS_WATERFALL_BAKED', str(DEFAULT_BAKED))).expanduser().resolve()
    obj_path = baked_dir / 'envelope_sheet_world.obj'
    hotspots_path = baked_dir / 'hotspots.json'
    if not hotspots_path.is_file():
        raise RuntimeError(f'Missing ST-FLIP baked files in {baked_dir} (run stflip_bake.py extract + pack first)')

    hotspots = json.loads(hotspots_path.read_text())
    # (path, mat_name, open_reason, template_name, is_solid_rock)
    params = PARAMETERS.copy()
    layers_to_add = [
        (obj_path, params['envelope_material'], 'xardas-waterfall-stflip-envelope', 'OWODWFALL_WATERFALL_01', False),
    ]
    for fname, param_key, reason, tpl, is_solid in (
        ('envelope_veil_world.obj', 'veil_material', 'xardas-waterfall-stflip-veil', 'OWODWFALL_WATERFALL_01', False),
        ('envelope_crown_world.obj', 'crown_material', 'xardas-waterfall-stflip-crown', 'OWODWFALL_WATERFALL_01', False),
        ('envelope_trickles_world.obj', 'trickle_material', 'xardas-waterfall-stflip-trickles', 'OWODWFALL_WATERFALL_01', False),
        ('envelope_collar_world.obj', 'collar_material', 'xardas-waterfall-stflip-collar', 'OWODWFALL_WATERFALL_01', False),
        ('envelope_crown_rock_world.obj', 'crown_rock_material', 'xardas-waterfall-stflip-crown-rock',
         params['rock_template_material'], True),
    ):
        lpath = baked_dir / fname
        if lpath.is_file():
            layers_to_add.append((lpath, params[param_key], reason, tpl, is_solid))

    site = hotspots.get('site', {})
    slug = site.get('site_id', 'xardas')
    streamed = slug == 'xardas' and hotspots.get('streams')
    if streamed:
        # The old rock teeth fit the baked ribbon but pierce the new inlets.
        layers_to_add = [layer for layer in layers_to_add if layer[1] != params['crown_rock_material']]
    if slug != 'xardas':
        layers_to_add.clear()
        params.update(box_gothic_cm=[100*x for x in site['box_gothic_m']],
                      remove_materials=[site['waterfall_material'], 'OWODWFALL_HITSURFACE_A0'],
                      pool_source_material=site['pool_material'],
                      bowl_material=f'OWN_WFALL_{slug.upper()}_BOWL')
    box_cm = params['box_gothic_cm']

    me = ctx.mesh
    layer_slots = {}
    for _, mat_name, _, tpl_name, is_solid in layers_to_add:
        layer_slots[mat_name] = _ensure_material(
            me,
            mat_name,
            f"{mat_name}.TGA",
            tpl_name,
            disable_collision=True,
            clear_ani=True,
            fallback_solid=is_solid,
        )
    bowl_slot = _ensure_material(
        me,
        params['bowl_material'],
        f"{params['bowl_material']}.TGA",
        params['pool_source_material'],
        disable_collision=False,
        clear_ani=True,
    )

    mat_names = [world_bpy.gothic_name(m) for m in me.materials]
    remove_slots = {i for i, n in enumerate(mat_names) if n in params['remove_materials']}
    pool_slots = {i for i, n in enumerate(mat_names) if n == params['pool_source_material']}

    bm = bmesh.new()
    bm.from_mesh(me)
    bm.faces.ensure_lookup_table()
    bm.verts.ensure_lookup_table()

    uv_layer = bm.loops.layers.uv.verify()
    vid_layer = bm.verts.layers.int.get('_VERTEX')
    fid_layer = bm.verts.layers.int.get('_FEATURE')

    if streamed:
        _move_firs(bm, mat_names)
        _shape_gorge(ctx, bm, mat_names)
        _brook(ctx, bm, mat_names.index(params['pool_source_material']))

    # 1. Remove old flat waterfall sheet & vertical spray skirt inside site box
    to_remove = [
        f for f in bm.faces
        if f.material_index in remove_slots and _in_box_cm(f.calc_center_median(), box_cm)
    ]
    if to_remove:
        ctx.allow_open(to_remove, 'xardas-waterfall-legacy-removed')
        if hasattr(ctx, 'allow_remove_duplicates'):
            ctx.allow_remove_duplicates(bm, to_remove)
        bmesh.ops.delete(bm, geom=to_remove, context='FACES')
        bm.faces.ensure_lookup_table()

    # 2. Add ST-FLIP baked layers (core envelope + outer spray veil + 3D churning splash crown)
    chunk_layer = ctx.chunk_layer(bm) if hasattr(ctx, 'chunk_layer') else None
    chunk_num = ctx.chunk_number('4_-4') if layers_to_add and hasattr(ctx, 'chunk_number') else None

    added_faces = []
    all_new_verts = []
    for layer_path, mat_name, open_reason, _, _ in layers_to_add:
        if not layer_path.is_file():
            raise RuntimeError(f"Missing ST-FLIP layer {layer_path}")
        l_verts, l_uvs, l_faces = _load_obj(layer_path)
        bm_verts = [bm.verts.new(Vector(co)) for co in l_verts]
        all_new_verts.extend(bm_verts)
        slot = layer_slots[mat_name]
        layer_faces = []
        for tri in l_faces:
            vs = [bm_verts[vi] for vi, _ in tri]
            if len(set(vs)) < 3:
                continue
            try:
                f = bm.faces.new(vs)
            except ValueError:
                continue
            f.material_index = slot
            f.smooth = True
            if chunk_layer is not None and chunk_num is not None:
                f[chunk_layer] = chunk_num
            for loop, (_, ti) in zip(f.loops, tri):
                loop[uv_layer].uv = l_uvs[ti]
            layer_faces.append(f)
        if layer_faces:
            ctx.allow_open(layer_faces, open_reason)
            added_faces.extend(layer_faces)

    if hasattr(ctx, 'mark_new'):
        ctx.mark_new(bm, all_new_verts)
    else:
        for v in all_new_verts:
            if vid_layer is not None:
                v[vid_layer] = -1
            if fid_layer is not None:
                v[fid_layer] = -1

    # For the streamed swamp pond, use the bowl slot only to select
    # subdivision edges. Keep the same UV interpolation and material as
    # the surrounding pond, including shared edges across region borders.
    pond = slug == 'greg' and hotspots.get('streams')
    if pond and len(pool_slots) != 1:
        raise ValueError(f"Expected a single receiving pond material in {slug}")
    bb = hotspots['bowl_bounds']
    cx_cm = float(bb['center_world_xy_m'][0]) * 100.0
    cy_cm = float(bb['center_world_xy_m'][1]) * 100.0
    rad_cm = float(bb['radius_m']) * 100.0
    fx, fy = [float(x) for x in hotspots['flow_dir_blender_xy']]
    rx, ry = [float(x) for x in hotspots['right_dir_blender_xy']]

    bowl_count = 0
    for f in bm.faces:
        if f.material_index not in pool_slots:
            continue
        c = f.calc_center_median()
        if not _in_box_cm(c, box_cm) or abs(c.z-100*hotspots['origin_blender_m'][2]) > 5:
            continue
        # Include any pool triangle that touches the bowl circle so the circular foam fade never clips on a triangle edge.
        if not any((v.co.x - cx_cm) ** 2 + (v.co.y - cy_cm) ** 2 <= (rad_cm * 1.15) ** 2 for v in f.verts):
            continue
        f.material_index = bowl_slot
        bowl_count += 1

    # 3b. Subdivide OWN_WFALL_XARDAS_BOWL faces to ~0.40-0.60 m edges for 3D boil & radial waves on Apple Metal
    #     (where tesselationShader == false), strictly preserving RegionContext border & mark_new invariants.
    border_layer = ctx.border_layer(bm) if hasattr(ctx, 'border_layer') else None
    fid_loop_layer = bm.loops.layers.float.get('_FEATURE')
    vid_vert_layer = bm.verts.layers.float.get('_VERTEX')
    target_edge_cm = float(params.get('bowl_target_edge_cm', 48.0))
    water_slots = pool_slots | {bowl_slot}

    def _vkey(co) -> tuple[int, int, int]:
        return (int(round(co.x * 100.0)), int(round(co.y * 100.0)), int(round(co.z * 100.0)))

    # Record original water vertex coords + exact (vid, feature) BEFORE subdivision (safe across bmesh ops!)
    orig_water_coords: set[tuple[int, int, int]] = set()
    orig_feat_by_key: dict[tuple[int, int, int], float] = {}
    for f in bm.faces:
        if f.material_index in water_slots:
            for loop in f.loops:
                k = _vkey(loop.vert.co)
                orig_water_coords.add(k)
                if fid_loop_layer is not None and k not in orig_feat_by_key:
                    orig_feat_by_key[k] = loop[fid_loop_layer]

    def _is_region_border_edge(edge) -> bool:
        if border_layer is None:
            return False
        # Newly interpolated vertices can inherit a border bit. Only two
        # original border vertices identify an edge shared with another tile.
        return all(v[border_layer] == 1 and _vkey(v.co) in orig_water_coords for v in edge.verts)

    for _pass in range(6 if slug != 'xardas' else 3):
        bm.edges.ensure_lookup_table()
        bm.faces.ensure_lookup_table()
        edges_to_split = [
            e for e in bm.edges
            if len(e.link_faces) >= 1
            and any(f.material_index == bowl_slot for f in e.link_faces)
            and all(f.material_index in water_slots for f in e.link_faces)
            and e.calc_length() > target_edge_cm
            and not _is_region_border_edge(e)
            and not e.is_boundary
        ]
        if not edges_to_split:
            break
        bmesh.ops.subdivide_edges(
            bm,
            edges=edges_to_split,
            cuts=1,
            use_grid_fill=True,
            use_single_edge=True,
        )
        # Immediately triangulate any non-triangle water faces (including perimeter transition faces) -> zero T-junctions!
        ngons = [f for f in bm.faces if f.material_index in water_slots and len(f.verts) > 3]
        if ngons:
            bmesh.ops.triangulate(bm, faces=ngons)

    # Mark ONLY newly created water vertices (positions absent from orig_water_coords) via ctx.mark_new
    new_subdiv_verts = []
    seen_new: set = set()
    for f in bm.faces:
        if f.material_index in water_slots:
            for v in f.verts:
                if v not in seen_new and _vkey(v.co) not in orig_water_coords:
                    seen_new.add(v)
                    new_subdiv_verts.append(v)
    if new_subdiv_verts:
        if hasattr(ctx, 'mark_new'):
            ctx.mark_new(bm, new_subdiv_verts)
        else:
            for v in new_subdiv_verts:
                if vid_vert_layer is not None:
                    v[vid_vert_layer] = -1.0
                if fid_loop_layer is not None:
                    for loop in v.link_loops:
                        loop[fid_loop_layer] = -1.0
    if fid_loop_layer is not None:
        # Restore exact base _FEATURE on original water vertices touched by subdivision/triangulation
        for f in bm.faces:
            if f.material_index in water_slots:
                for loop in f.loops:
                    k = _vkey(loop.vert.co)
                    if k in orig_feat_by_key:
                        loop[fid_loop_layer] = orig_feat_by_key[k]
                    elif k not in orig_water_coords:
                        loop[fid_loop_layer] = -1.0

    # Assign exact linear un-clamped flow UV onto all OWN_WFALL_XARDAS_BOWL loops AFTER subdivision
    bm.faces.ensure_lookup_table()
    bowl_tris_final = 0
    for f in bm.faces:
        if f.material_index != bowl_slot:
            continue
        bowl_tris_final += 1
        if pond:
            f.material_index = next(iter(pool_slots))
            continue
        for loop in f.loops:
            vx = loop.vert.co.x - cx_cm
            vy = loop.vert.co.y - cy_cm
            # Linear un-clamped UV: mainWater & water_bowl mask flow/foam cleanly outside [0, 1]^2 for zero seam.
            u_g = (vx * rx + vy * ry + rad_cm) / (2.0 * rad_cm)
            v_g = (vx * fx + vy * fy + rad_cm) / (2.0 * rad_cm)
            # Blender V = 1 - v_gltf so glTF export writes TEXCOORD_0 = (u_g, v_g)
            loop[uv_layer].uv = (u_g, 1.0 - v_g)

    if slug != 'xardas' and (not to_remove or not bowl_count):
        raise ValueError(f"Missing waterfall or receiving lake in {slug}")

    # Purge orphaned vertices left by face removal
    orphan = [v for v in bm.verts if not v.link_faces]
    if orphan:
        bmesh.ops.delete(bm, geom=orphan, context='VERTS')

    bm.to_mesh(me)
    bm.free()
    me.update()
    print(f'[xardas_waterfall] removed={len(to_remove)} legacy faces, added={len(added_faces)} ST-FLIP faces, bowl_faces={bowl_count} -> {bowl_tris_final} subdivided tris')
