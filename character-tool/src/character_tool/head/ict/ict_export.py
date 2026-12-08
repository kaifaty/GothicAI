"""Export fitted ICT-FaceKit head (MIT, 52 ARKit shapes, zero Mark) + 4K Cycles textures to OpenGothic GLB/DDS.

Matches OpenGothic's exact GltfHeadMesh & FaceRig contract:
  - Nodes: face (OWN_HERO_HEAD_SKIN), eye_L/eye_R (OWN_HERO_HEAD_EYE),
           teeth (OWN_HERO_HEAD_TEETH), tongue (OWN_HERO_HEAD_TONGUE), lashes (OWN_HERO_HEAD_LASHES)
  - 52 MIT ARKit morph targets (camelCase: eyeBlinkLeft, jawOpen, mouthSmileLeft, ...)
  - Aligned to HUM_HEAD_PONY.MMB BIP01 HEAD frame, sliced cleanly at the lower-hull neck cut plane
  - Writes head.glb, head.frame.json, head.face.json, materials/head/*.dds, materials.json, characters.json

Usage (headless Blender):
  blender -b -P ict_export.py -- <ict_fit_dir> <bake_dir> <content_root> [--ict-dir <FaceXModel>]
"""
import json
import os
import shutil
import struct
import subprocess
import sys

import bmesh
import bpy
import numpy as np
from mathutils import Matrix, Vector

HERE = os.path.dirname(os.path.realpath(__file__))
HEAD_DIR = os.path.dirname(HERE)
sys.path.insert(0, HERE)
sys.path.insert(0, HEAD_DIR)

import ict_io
import ict_wrinkles
from head_paths import TEXPACK, base_cache


def _build_mesh_part(name, verts_local, polys_v, polys_uv, uvs_remapped, shape_deltas, cut_plane=None):
    """Create a Blender mesh object with UVMap, smooth shading, all 52 ARKit shape keys, and optional neck cut."""
    me = bpy.data.meshes.new(name)
    me.from_pydata(verts_local.tolist(), [], polys_v)
    uv_layer = me.uv_layers.new(name='UVMap')
    uv_loops = []
    for p_uv in polys_uv:
        for ti in p_uv:
            uv_loops.append(uvs_remapped[ti])
    uv_layer.data.foreach_set('uv', np.asarray(uv_loops, dtype=np.float32).ravel())
    me.polygons.foreach_set('use_smooth', np.ones(len(me.polygons), dtype=bool))
    me.update()

    ob = bpy.data.objects.new(name, me)
    bpy.context.scene.collection.objects.link(ob)

    if shape_deltas:
        ob.shape_key_add(name='Basis', from_mix=False)
        for sname, delta in shape_deltas:
            sk = ob.shape_key_add(name=sname, from_mix=False)
            sk.data.foreach_set('co', (verts_local + delta).astype(np.float32).ravel())

    if cut_plane is not None:
        plane_co, plane_no = cut_plane
        bm = bmesh.new()
        bm.from_mesh(ob.data)
        bmesh.ops.bisect_plane(
            bm,
            geom=bm.verts[:] + bm.edges[:] + bm.faces[:],
            dist=1e-6,
            plane_co=Vector(plane_co),
            plane_no=Vector(plane_no).normalized(),
            clear_outer=True,
        )
        bm.to_mesh(ob.data)
        bm.free()
        for p in ob.data.polygons:
            p.use_smooth = True

    return ob


def _extract_submesh(ict, V_all, expr_names, expr_all, mat_set, uv_remap_fn, vert_filter=None):
    """Extract subset of ICT polygons by material set into compact local vertex indices."""
    keep_p = [i for i, m in enumerate(ict['poly_mats']) if m in mat_set]
    if vert_filter is not None:
        keep_p = [i for i in keep_p if all(vert_filter[v] for v in ict['polys_v'][i])]
    used_v = sorted({v for i in keep_p for v in ict['polys_v'][i]})
    v_map = {old: new for new, old in enumerate(used_v)}
    used_arr = np.asarray(used_v, dtype=np.int32)

    polys_v = [[v_map[v] for v in ict['polys_v'][i]] for i in keep_p]
    polys_uv = [ict['polys_uv'][i] for i in keep_p]
    uvs_raw = ict['uvs']
    uvs_remapped = [uv_remap_fn(uvs_raw[ti], ict['poly_mats'][keep_p[0]]) for ti in range(len(uvs_raw))]
    # Per-polygon UV remap (needed when multiple materials like M_Sclera + M_Iris share one mesh)
    uv_flat = []
    polys_uv_flat = []
    idx = 0
    for pi in keep_p:
        pm = ict['poly_mats'][pi]
        p_new = []
        for ti in ict['polys_uv'][pi]:
            uv_flat.append(uv_remap_fn(uvs_raw[ti], pm))
            p_new.append(idx)
            idx += 1
        polys_uv_flat.append(p_new)

    V_loc = V_all[used_arr]
    shapes = [(str(sn), expr_all[si, used_arr]) for si, sn in enumerate(expr_names)] if expr_names is not None else []
    return V_loc, polys_v, polys_uv_flat, uv_flat, shapes


def _build_cloth_hair_tie(p_tie_exp, axis_exp, scale_s, mat, r_inner_m=0.0102, sleek_band=False):
    """Build a realistic medieval hair-tie band: either sleek tight 2-turn dark cord (sleek_band=True, e.g. Diego)
    or 3-turn wrapped woven cloth strip + back knot & short cloth ends (Hero)."""
    ax = np.asarray(axis_exp, dtype=np.float64)
    ax /= max(float(np.linalg.norm(ax)), 1e-9)
    # In export space: +y_bl is BACKWARD (+y_canon, facing away from neck), +x_bl is DOWN (-z_canon)
    back_raw = np.array([0.0, 1.0, 0.0], dtype=np.float64)
    e1 = back_raw - float(back_raw @ ax) * ax
    if np.linalg.norm(e1) < 1e-4:
        e1 = np.array([0.0, 0.0, 1.0], dtype=np.float64)
    e1 /= np.linalg.norm(e1)           # e1 points straight BACK (+y_bl)
    e2 = np.cross(ax, e1)
    e2 /= np.linalg.norm(e2)           # e2 points SIDEWAYS (left/right across ponytail)

    verts = []
    faces = []
    uvs_face = []

    def _add_tube(ring_centers, ring_n1, ring_n2, r1_arr, r2_arr, n_v=8, closed_u=False, u_scale=3.0):
        n_u = len(ring_centers)
        v_base = len(verts)
        for iu in range(n_u):
            c = ring_centers[iu]
            b1, b2 = ring_n1[iu], ring_n2[iu]
            r1, r2 = r1_arr[iu], r2_arr[iu]
            for iv in range(n_v):
                phi = (iv / float(n_v)) * 2.0 * np.pi
                p = c + b1 * (r1 * np.cos(phi)) + b2 * (r2 * np.sin(phi))
                verts.append(tuple(p))
        u_steps = n_u if closed_u else (n_u - 1)
        for iu in range(u_steps):
            iu2 = (iu + 1) % n_u
            u0 = (iu / float(max(u_steps, 1))) * u_scale
            u1 = ((iu + 1) / float(max(u_steps, 1))) * u_scale
            for iv in range(n_v):
                iv2 = (iv + 1) % n_v
                v0, v1 = iv / float(n_v), (iv + 1) / float(n_v)
                a = v_base + iu * n_v + iv
                b = v_base + iu2 * n_v + iv
                c = v_base + iu2 * n_v + iv2
                d = v_base + iu * n_v + iv2
                faces.append((a, b, c, d))
                uvs_face.append([(u0, v0), (u1, v0), (u1, v1), (u0, v1)])
        if not closed_u:
            # Cap both ends of open cloth strip cleanly
            for end_iu, flip in ((0, True), (n_u - 1, False)):
                ci = len(verts)
                verts.append(tuple(ring_centers[end_iu]))
                for iv in range(n_v):
                    iv2 = (iv + 1) % n_v
                    va = v_base + end_iu * n_v + iv
                    vb = v_base + end_iu * n_v + iv2
                    if flip:
                        faces.append((ci, vb, va))
                    else:
                        faces.append((ci, va, vb))
                    uvs_face.append([(0.5, 0.5), (0.6, 0.5), (0.5, 0.6)])

    # 1. Hair-tie coils wrapped snugly OUTSIDE the tilted ponytail waist!
    n_u = 36
    r_base = r_inner_m * scale_s
    if sleek_band:
        # Tight discreet 2-turn thin black cord/leather wrap (~5.2 mm total height, zero bulky knot or flaps!)
        band_half_w = 0.0016 * scale_s
        thick_half = 0.0010 * scale_s
        coils = [(-1.5, 0.4, 0.0), (1.5, -0.4, 0.20)]
    else:
        band_half_w = 0.0034 * scale_s
        thick_half = 0.0017 * scale_s
        coils = [(-4.4, 1.5, 0.0), (0.0, -1.4, 0.65), (4.4, 1.3, 0.25)]
    for coil_i, (z_off_mm, tilt_mm, r_add_mm) in enumerate(coils):
        rc_list, n1_list, n2_list, r1_list, r2_list = [], [], [], [], []
        for iu in range(n_u):
            th = (iu / float(n_u)) * 2.0 * np.pi
            rad_dir = np.cos(th) * e1 + np.sin(th) * e2
            dth_back = np.arctan2(np.sin(th), np.cos(th))
            knot_bulge = (0.0004 if sleek_band else 0.0016) * np.exp(-(dth_back ** 2) / 0.22) * scale_s
            wrinkle = (0.00012 if sleek_band else 0.00035) * np.sin(th * 3.0 + coil_i * 1.7) * scale_s
            zc = (z_off_mm * 0.001 + tilt_mm * 0.001 * np.sin(th + coil_i * 1.1)) * scale_s
            rc = r_base + thick_half + r_add_mm * 0.001 * scale_s + wrinkle + knot_bulge
            rc_list.append(p_tie_exp + ax * zc + rad_dir * rc)
            n1_list.append(rad_dir)
            n2_list.append(ax)
            r1_list.append(thick_half + (0.00015 if sleek_band else 0.0005) * np.exp(-(dth_back ** 2) / 0.25) * scale_s)
            r2_list.append(band_half_w)
        _add_tube(rc_list, n1_list, n2_list, r1_list, r2_list, n_v=8, closed_u=True, u_scale=3.0)

    if not sleek_band:
        # 2. Central back cloth knot & two short rustic cloth-strip ends draped gently down the back of the tail!
        knot_ctr = p_tie_exp + e1 * (r_base + thick_half * 2.1 + 0.0018 * scale_s)
        k_pts, k_n1, k_n2, k_r1, k_r2 = [], [], [], [], []
        for iu in range(10):
            t = iu / 9.0
            ang = (t - 0.5) * np.pi * 1.15
            p_k = knot_ctr + e2 * (np.sin(ang) * 0.0052 * scale_s) + ax * (np.sin(ang * 2.0) * 0.0016 * scale_s) + e1 * (np.cos(ang) * 0.0022 * scale_s)
            k_pts.append(p_k)
            k_n1.append(e1)
            k_n2.append(ax)
            k_r1.append(0.0020 * scale_s)
            k_r2.append(0.0034 * scale_s)
        _add_tube(k_pts, k_n1, k_n2, k_r1, k_r2, n_v=8, closed_u=False, u_scale=1.0)

        for side_sgn, tail_len_m, splay_m in ((-1.0, 0.017, 0.0065), (+1.0, 0.023, 0.0050)):
            t_pts, t_n1, t_n2, t_r1, t_r2 = [], [], [], [], []
            n_seg = 9
            for iu in range(n_seg):
                u = iu / float(n_seg - 1)
                r_out = r_base + thick_half * 2.1 + (0.0062 + 0.0052 * np.sin(u * np.pi * 0.78)) * scale_s
                side_off = side_sgn * (0.0022 + splay_m * (u ** 0.85)) * scale_s
                z_drop = (0.001 + tail_len_m * u) * scale_s
                p_t = p_tie_exp + e1 * r_out + e2 * side_off + ax * z_drop
                t_pts.append(p_t)
                t_n1.append(e1)
                t_n2.append(e2)
                t_r1.append((0.0010 + 0.0003 * (1.0 - u)) * scale_s)
                t_r2.append((0.0026 + 0.0014 * np.sin(u * np.pi * 0.8) - 0.0008 * (u ** 2)) * scale_s)
            _add_tube(t_pts, t_n1, t_n2, t_r1, t_r2, n_v=8, closed_u=False, u_scale=1.5)

    me = bpy.data.meshes.new('hair')
    me.from_pydata(verts, [], faces)
    me.polygons.foreach_set('use_smooth', [True] * len(me.polygons))
    uv_l = me.uv_layers.new(name='UVMap')
    for poly, f_uv in zip(me.polygons, uvs_face):
        for li, uv_val in zip(poly.loop_indices, f_uv):
            uv_l.data[li].uv = uv_val
    me.update()
    ob = bpy.data.objects.new('hair', me)
    bpy.context.scene.collection.objects.link(ob)
    ob.data.materials.append(mat)
    return ob


def _save_rgba_png_bpy(arr_u8, path):
    """Save an (H, W, 4) uint8 array as PNG using native Blender bpy.data.images (zero PIL dependency)."""
    h, w = arr_u8.shape[:2]
    im = bpy.data.images.new('_tmp_tie_png', width=w, height=h, alpha=True, float_buffer=False)
    im.colorspace_settings.name = 'Non-Color'
    # Blender stores bottom-to-top RGBA float [0..1]
    rgba_f = (arr_u8[::-1].astype(np.float32) / 255.0).ravel()
    im.pixels.foreach_set(rgba_f)
    im.filepath_raw = path
    im.file_format = 'PNG'
    im.save()
    bpy.data.images.remove(im)


def _write_hair_tie_textures(out_dir, dark_cord=False):
    """Generate 256x256 weathered medieval woven cloth albedo, normal (DXT5), and matte ORM."""
    sz = 256
    y, x = np.mgrid[:sz, :sz].astype(np.float32)
    rng = np.random.default_rng(19)
    # Coarse rustic medieval linen/hemp cross-weave + longitudinal wrap creases
    weave = 0.55 * np.sin(x * 2.0 * np.pi / 5.0) * np.sin(y * 2.0 * np.pi / 5.0)
    crease = 0.70 * np.sin(y * 2.0 * np.pi / 36.0 + 0.45 * np.sin(x * 2.0 * np.pi / 64.0))
    grain = rng.normal(0.0, 0.22, size=(sz, sz)).astype(np.float32)
    h = 0.42 * weave + 0.45 * crease + 0.13 * grain
    # Deep matte charcoal-black cord for jet-black hair (e.g. Diego) vs weathered medieval leather/linen-brown wrap (Hero)
    base = np.array([22.0, 21.0, 21.0], dtype=np.float32) if dark_cord else np.array([86.0, 70.0, 55.0], dtype=np.float32)
    alb = np.clip(base[None, None, :] * (1.0 + 0.24 * h[..., None]), 12.0 if dark_cord else 26.0, 148.0).astype(np.uint8)
    alpha_full = np.full((sz, sz, 1), 255, dtype=np.uint8)
    _save_rgba_png_bpy(np.concatenate([alb, alpha_full], axis=-1), os.path.join(out_dir, 'hair_tie.png'))
    # Tangent normal in OpenGothic DXT5 layout (R,G,B = Y, A = X <= 254)
    gx = np.clip((np.roll(h, -1, axis=1) - np.roll(h, 1, axis=1)) * 0.55, -0.85, 0.85)
    gy = np.clip((np.roll(h, -1, axis=0) - np.roll(h, 1, axis=0)) * 0.55, -0.85, 0.85)
    xb = np.clip(np.round((gx * 0.5 + 0.5) * 255.0), 0, 254).astype(np.uint8)
    yb = np.clip(np.round((gy * 0.5 + 0.5) * 255.0), 0, 255).astype(np.uint8)
    _save_rgba_png_bpy(np.dstack([yb, yb, yb, xb]), os.path.join(out_dir, 'hair_tie_normal.png'))
    orm = np.zeros((sz, sz, 4), dtype=np.uint8)
    orm[..., 0] = 255
    orm[..., 1] = 232  # 0.91 matte woven medieval fabric roughness
    orm[..., 3] = 255
    _save_rgba_png_bpy(orm, os.path.join(out_dir, 'hair_tie_orm.png'))


def main():
    argv = sys.argv[sys.argv.index('--') + 1:]
    ict_dir = ict_io.ICT_DEFAULT_DIR
    if '--ict-dir' in argv:
        i = argv.index('--ict-dir')
        ict_dir = argv[i + 1]
        del argv[i:i + 2]
    skin_override = ''
    if '--skin' in argv:
        i = argv.index('--skin')
        skin_override = os.path.abspath(os.path.expanduser(argv[i + 1]))
        del argv[i:i + 2]
    instance_raw = 'PC_HERO'
    if '--instance' in argv:
        i = argv.index('--instance')
        instance_raw = argv[i + 1].strip().upper()
        del argv[i:i + 2]
    instance_ids = [s.strip().upper() for s in instance_raw.split(',') if s.strip()] or ['PC_HERO']
    slug = ''
    if '--slug' in argv:
        i = argv.index('--slug')
        slug = argv[i + 1].strip().lower()
        del argv[i:i + 2]
    if not slug:
        slug = 'hero' if instance_ids[0] == 'PC_HERO' else instance_ids[0].lower()
    mat_folder = 'head' if slug == 'hero' else f'head_{slug}'
    mat_prefix = f'OWN_{slug.upper()}_HEAD'
    head_scale = 1.16
    if '--head-scale' in argv:
        i = argv.index('--head-scale')
        head_scale = float(argv[i + 1])
        del argv[i:i + 2]
    rest_skin_only = '--rest-skin-only' in argv
    if rest_skin_only:
        argv.remove('--rest-skin-only')
    soma_neck = '--soma-neck' in argv
    if soma_neck:
        argv.remove('--soma-neck')
    fit_dir, bake_dir, content_root = [os.path.abspath(os.path.expanduser(x)) for x in argv[:3]]

    ict = ict_io.load_ict_mesh(ict_dir)
    fit = np.load(os.path.join(fit_dir, 'ict_fitted.npz'))
    V_m = fit['verts_m'].astype(np.float64)            # (26719, 3) canonical metres (+X left, -Y fwd, +Z up)
    expr_names = fit['expr_names']
    expr_m = fit['expr_deltas_m'].astype(np.float64)   # (52, 26719, 3) canonical metres

    # Reconstruct pristine UN-WARPED anatomical ICT oral rig (M_GumsTongue + M_Teeth, 14062..21451):
    #   1. Replaces any IDW-distorted / 1.4x-oversized teeth from older fits with true adult human male proportions:
    #      upper central incisors ~8.2 mm wide x ~9.2 mm visible crown, dental arch ~56-60 mm (after S=1.16!).
    #   2. Seats upper incisor biting edge cleanly centered between mouth corners, 6.0 mm BEHIND the inner upper
    #      lip (zero buck-tooth protrusion!) and 1.4 mm below inner upper lip midline.
    #   3. Applies exact scaled analytical MIT ICT oral expression deltas (zero Sumner-Popovic island drift!).
    if not rest_skin_only:
        g_a, t_b = ict_io.PARTS['gums_tongue'][0], ict_io.PARTS['teeth'][1]
        lm_oral = np.asarray(ict['vi']['idx_to_landmark_verts'], dtype=np.int32)
        oral_canon = ict_io.ict_cm_to_canon_m(ict['verts_cm'][g_a:t_b]).astype(np.float64)
        # In raw ICT cm (+X=left, +Y=up, +Z=fwd): upper central incisor front biting edge is (0, -3.35, +10.79) cm
        inc_raw_m = ict_io.ict_cm_to_canon_m(np.array([[0.0, -3.35, 10.79]], dtype=np.float64))[0]
        # Scale in canonical metres so final exported size (* S=1.16) matches clinical human male dentition:
        #   s_xz = 0.80 -> central incisor width 8.7 * 0.80 * 1.16 = 8.1 mm, lower incisor 6.0 mm!
        #   s_z  = 0.76 -> crisp natural crown height (not tall horse-teeth!)
        scale_oral = np.array([0.80, 0.80, 0.76], dtype=np.float64)
        lip_u = V_m[lm_oral[62]]
        mx_ctr = 0.5 * float(V_m[lm_oral[48], 0] + V_m[lm_oral[54], 0])
        # Seat 5.9 mm canon (+Y = back, *1.16 = 6.8 mm behind inner upper lip!) and 2.6 mm below inner upper lip
        # midline so upper incisors stay hidden during closed-jaw S_ANGRY sneer while framing open speech cleanly!
        inc_tgt_m = np.array([mx_ctr, float(lip_u[1]) + 0.0059, float(lip_u[2]) - 0.0026], dtype=np.float64)
        V_m[g_a:t_b] = (oral_canon - inc_raw_m[None, :]) * scale_oral[None, :] + inc_tgt_m[None, :]
        raw_exprs = ict_io.load_ict_expressions(ict_dir)
        for si, sn in enumerate(expr_names):
            sn_s = str(sn)
            if sn_s in raw_exprs:
                d_oral = ict_io.ict_cm_to_canon_m(raw_exprs[sn_s][g_a:t_b]).astype(np.float64)
                expr_m[si, g_a:t_b] = d_oral * scale_oral[None, :]

    # Load original Gothic HUM_HEAD_PONY.MMB bounding box & lower-hull neck cut plane
    B = base_cache()
    j = json.load(open(os.path.join(B, 'models/HUM_HEAD_PONY.MMB.json')))['data']
    buf = open(os.path.join(B, 'models/HUM_HEAD_PONY.MMB.bin'), 'rb').read()
    pos = j['mesh']['positions']
    G = np.array(struct.unpack_from('<%df' % (3 * pos['count']), buf, pos['offset'])).reshape(-1, 3)
    g_min, g_max = G.min(0), G.max(0)

    skin_end = ict_io.PARTS['backhead'][1]
    face_end = ict_io.PARTS['face'][1]
    top = float(V_m[:skin_end, 2].max())
    nose = float(V_m[:face_end, 1].min())   # face looks along -Y
    S = head_scale
    top_offset = 1.0 + max(0.0, (1.16 - S) * 18.0)
    # Anchor head vertical seating to chin height if tall skull/elongated chin would otherwise sink into armor collar
    lm_all_top = np.asarray(ict['vi']['idx_to_landmark_verts'], dtype=np.int32)
    chin_up_raw = (float(V_m[lm_all_top[8], 2]) - top) * 100.0 * S + g_max[0] - top_offset
    if chin_up_raw < g_min[0] - 0.5:
        top_offset -= min(g_min[0] - 0.5 - chin_up_raw, 1.8)

    def to_export(c):
        up = (c[..., 2] - top) * 100.0 * S + g_max[0] - top_offset
        fwd = (nose - c[..., 1]) * 100.0 * S + g_max[2]
        across = c[..., 0] * 100.0 * S + 0.5 * (g_min[1] + g_max[1])
        return np.stack([-up, -fwd, across], axis=-1) / 100.0

    # Linear matrix M_exp (canonical m -> export Blender m) for exact shape-key deltas
    V_exp = to_export(V_m)
    # Linear part of to_export: dx_exp = (-dz_m, +dy_m, +dx_m) * S
    expr_exp = np.stack([-expr_m[..., 2], expr_m[..., 1], expr_m[..., 0]], axis=-1) * S

    # Preserve each character's exact Concept/Tripo fitted brow & eyelid expression (apply calm almond
    # rest-drape with firm lower lid via eyeSquint=0.09 & ZERO forced browDown so 100% of expressions stay intact!).
    # Record pre-blink eye corner axis first so eyeball vertical seating stays locked to true orbital center!
    lm_all_e = np.asarray(ict['vi']['idx_to_landmark_verts'], dtype=np.int32)
    pre_blink_eye_x = {
        'M_ScleraLeft':  float(0.5 * (V_exp[lm_all_e[42], 0] + V_exp[lm_all_e[45], 0])),
        'M_ScleraRight': float(0.5 * (V_exp[lm_all_e[39], 0] + V_exp[lm_all_e[36], 0])),
    }
    name_to_idx = {str(n): i for i, n in enumerate(expr_names)}
    rest_eye = np.zeros_like(V_exp)
    for k_nm, w_rest in (('eyeBlinkLeft', 0.18), ('eyeBlinkRight', 0.18),
                         ('eyeSquintLeft', 0.09), ('eyeSquintRight', 0.09)):
        if k_nm in name_to_idx:
            si = name_to_idx[k_nm]
            rest_eye += w_rest * expr_exp[si]
            expr_exp[si] = expr_exp[si] * (1.0 - w_rest)
    # Apply relaxed eyelid/brow offset to skin/lashes ONLY (never move rigid eyeballs!)
    eye_l_a, eye_l_b = ict_io.PARTS['eye_l']
    eye_r_a, eye_r_b = ict_io.PARTS['eye_r']
    rest_eye[eye_l_a:eye_l_b] = 0.0
    rest_eye[eye_r_a:eye_r_b] = 0.0
    V_exp = V_exp + rest_eye

    # Seat & aim eyeballs cleanly inside the fitted eyelid openings:
    # ICT-FaceKit's neutral M_Sclera UV (0.5, 0.5) pupil axis diverges outward by ~6 deg each (~12 deg exotropia!)
    # and pitches ~5 deg down. Compute the TRUE optical axis from M_Sclera vertices near UV (0.5, 0.5) and
    # rotate each eyeball rigidly around its sphere center into clean straight-ahead parallel rest gaze (0 deg
    # yaw; OpenGothic's runtime gaze rig handles target convergence dynamically!).
    uvs_raw = ict['uvs']
    for (ea, eb), mat_nm, lm_sl, ic_i, oc_i, sgn_in in (
        ((eye_l_a, eye_l_b), 'M_ScleraLeft',  slice(42, 48), 42, 45, -1.0),  # eye_L (+Z export): inward is -Z
        ((eye_r_a, eye_r_b), 'M_ScleraRight', slice(36, 42), 39, 36, +1.0),  # eye_R (-Z export): inward is +Z
    ):
        # Collect M_Sclera vertices and their exact UV (mod 1) to locate the painted pupil pole (0.5, 0.5)
        scl_v_uv = {}
        for pi, pm in enumerate(ict['poly_mats']):
            if pm != mat_nm:
                continue
            for vi, ti in zip(ict['polys_v'][pi], ict['polys_uv'][pi]):
                if vi not in scl_v_uv:
                    u0, v0 = uvs_raw[ti]
                    scl_v_uv[vi] = (u0 % 1.0, v0 % 1.0)
        scl_idx = np.array(sorted(scl_v_uv.keys()), dtype=np.int32)
        scl_uv = np.array([scl_v_uv[vi] for vi in scl_idx], dtype=np.float64)
        scl_p = V_exp[scl_idx]
        # Fit sphere center on outer M_Sclera (exclude sunk back if any)
        A_s = np.c_[2.0 * scl_p, np.ones(len(scl_p))]
        x_s = np.linalg.lstsq(A_s, (scl_p ** 2).sum(1), rcond=None)[0]
        c_e = x_s[:3]
        # True optical axis: mean of vertices inside UV pupil disk (du < 0.045) minus sphere center!
        du = np.hypot(scl_uv[:, 0] - 0.5, scl_uv[:, 1] - 0.5)
        p_pole = scl_p[du < 0.045].mean(0) if (du < 0.045).sum() > 3 else scl_p[np.argmin(du)]
        cur_ax = p_pole - c_e
        cur_ax /= max(np.linalg.norm(cur_ax), 1e-9)
        # Desired gaze axis in Blender export space (x=-up, y=-fwd, z=+across):
        # forward = (0, -1, 0), strictly parallel rest gaze (0.0 deg yaw -> zero cross-eyed bias!)
        yaw_in = 0.0
        pitch_up = np.radians(0.8)
        tgt_ax = np.array([-np.sin(pitch_up), -np.cos(pitch_up) * np.cos(yaw_in), np.cos(pitch_up) * np.sin(yaw_in)])
        tgt_ax /= np.linalg.norm(tgt_ax)
        v_cr = np.cross(cur_ax, tgt_ax)
        s_cr = float(np.linalg.norm(v_cr))
        c_dt = float(np.clip(cur_ax @ tgt_ax, -1.0, 1.0))
        ep = V_exp[ea:eb].copy()
        # Flatten ICT's +1.1 mm protruding geometric corneal bulge onto the clean sclera sphere r_e
        # (eye_cornea.py writes the exact optical corneal dome normals + depth into eye_orm.b, so geometric
        # protrusion would only poke through the lower/upper eyelids — see eye_cornea.py lines 4-7!)
        r_e = float(np.sqrt(max(x_s[3] + float(c_e @ c_e), 1e-9)))
        rel_ep = ep - c_e
        d_ep = np.linalg.norm(rel_ep, axis=1)
        bulge = d_ep > r_e
        if bulge.any():
            ep[bulge] = c_e + rel_ep[bulge] * (r_e / d_ep[bulge, None])

        if s_cr > 1e-6:
            K = np.array([[0, -v_cr[2], v_cr[1]], [v_cr[2], 0, -v_cr[0]], [-v_cr[1], v_cr[0], 0]])
            R_eye = np.eye(3) + K + (K @ K) * ((1.0 - c_dt) / (s_cr * s_cr))
            ep = (ep - c_e) @ R_eye.T + c_e
            p_pole = (p_pole - c_e) @ R_eye.T + c_e
        # Seat rotated pupil pole at TRUE anatomical eye position inside the palpebral fissure:
        #   - Horizontally: 52.5% from inner canthus -> outer canthus (0.475*ic + 0.525*oc) matching true
        #     human/Concept iris seating without inflating IPD!
        #   - Vertically: pre-blink canthal axis + 0.4 mm UP (-0.0004 in -X=up) so the upper lid drapes ~20%
        #     over the top of the iris while the lower lid kisses the bottom edge (zero lower scleral show!)
        #   - Depth: clean +2.0 mm orbit seat inside the fitted eyelid curvature (zero inner-lid collision!)
        anat_z = 0.475 * V_exp[lm_all_e[ic_i], 2] + 0.525 * V_exp[lm_all_e[oc_i], 2]
        anat_x = pre_blink_eye_x[mat_nm] - 0.0004
        ep[:, 0] += float(np.clip(anat_x - p_pole[0], -0.0032, 0.0032))
        ep[:, 1] += 0.0020   # clean anatomical orbit seat (zero inner-lid lining collision & zero lower-lid shadow trough!)
        ep[:, 2] += float(np.clip(anat_z - p_pole[2], -0.0032, 0.0032))
        V_exp[ea:eb] = ep

    # Final strict 0-penetration guard on rest-pose OUTER eyelids (M_Face front-facing skin ONLY):
    # NEVER push backward-facing inner conjunctiva / posterior lid-lining vertices (Vn_y >= -0.25) forward
    # in front of the iris (which otherwise pops a 1-vertex skin tab down over the top of the iris!).
    tris_f = ict['tris_v'][(ict['tri_mats'] == 'M_Face') & (ict['tris_v'] < face_end).all(1)]
    Vn_face = ict_io.compute_vertex_normals(V_exp[:face_end], tris_f)
    front_skin_v = Vn_face[:, 1] < -0.25  # in Blender export space, -Y_bl is forward!
    for ea, eb in ((eye_l_a, eye_l_b), (eye_r_a, eye_r_b)):
        ep = V_exp[ea:eb]
        A_s = np.c_[2.0 * ep, np.ones(len(ep))]
        x_s = np.linalg.lstsq(A_s, (ep ** 2).sum(1), rcond=None)[0]
        c_e = x_s[:3]
        r_e = float(np.linalg.norm(ep - c_e, axis=1).max())
        r_clr = r_e + 0.00040
        rel_f = V_exp[:face_end] - c_e
        d_f = np.linalg.norm(rel_f, axis=1)
        hit = front_skin_v & (d_f < r_clr) & (V_exp[:face_end, 1] < c_e[1] - 0.001)
        if hit.any():
            dx_h = rel_f[hit, 0]
            dz_h = rel_f[hit, 2]
            rem2 = np.maximum(r_clr * r_clr - dx_h * dx_h - dz_h * dz_h, 0.0)
            y_out = c_e[1] - np.sqrt(rem2)
            V_exp[:face_end][hit, 1] = np.minimum(V_exp[:face_end][hit, 1], y_out)

    # Compute exact oblique lower-hull neck cut plane from HUM_HEAD_PONY.MMB:
    # Gothic's original head has NO neck: its underside rises from chin (fwd=+10.7, up=-2.23) up to
    # occiput/nape (fwd=-5.68, up=+2.29), and the body's neck cylinder enters cleanly from below!
    # Using ONLY head vertices (z_m > top - 0.20) avoids ICT's wide shoulders corrupting _lo.
    head_only = V_m[:skin_end, 2] > (top - 0.20)
    _e = V_exp[:skin_end][head_only]
    _lo = -100.0 * _e[:, 1].max() + 1.5
    _q = G[G[:, 2] > _lo][:, [2, 0]]
    _q = _q[np.lexsort((_q[:, 1], _q[:, 0]))]
    _h = []
    for _p in _q:
        while len(_h) > 1 and (_h[-1][0] - _h[-2][0]) * (_p[1] - _h[-2][1]) - (_h[-1][1] - _h[-2][1]) * (_p[0] - _h[-2][0]) <= 0:
            _h.pop()
        _h.append(_p)
    _pt = np.array(_h)
    _pt = _pt[_pt[:, 1] < g_min[0] + 5.0]

    # Exact 2-point oblique plane:
    #  - Legacy mode (HUM_HEAD_PONY): rear anchor at HUM_HEAD_PONY nape, front 1.30 cm below chin + 9 cm tuck.
    #  - SOMA-X mode (--soma-neck): clean planar cut 3.20 cm below chin (-0.40 slope across bare mid-neck
    #    column below the entire beard/stubble zone, strictly above SOMA-X trapezius) and NO narrow legacy neck tuck,
    #    so soma_head_stitch joins 1-to-1 along a smooth bare-skin ring without ever deleting jaw/beard triangles!
    rear_pt = _pt[np.argmin(_pt[:, 0])]
    lm_all = np.asarray(ict['vi']['idx_to_landmark_verts'], dtype=np.int32)
    chin_exp = to_export(V_m[lm_all[8]])
    chin_up = float(-chin_exp[0] * 100.0)
    chin_fwd = float(-chin_exp[1] * 100.0)
    if soma_neck:
        front_up = chin_up - 3.20
        CUT_B = -0.40
        CUT_A = front_up - CUT_B * chin_fwd
    else:
        front_up = min(float(_pt[:, 1].min()) - 0.2, chin_up - 1.30)
        CUT_B = (front_up - float(rear_pt[1])) / max(chin_fwd - float(rear_pt[0]), 4.0)
        CUT_B = float(np.clip(CUT_B, -0.44, -0.22))
        CUT_A = float(rear_pt[1]) - CUT_B * float(rear_pt[0])

    # Smoothly tuck the bottom 3.5 cm rim above the oblique cut plane slightly inward into Gothic's
    # legacy body neck cylinder ONLY in legacy mode (skipped under --soma-neck to preserve full neck width!).
    if not soma_neck:
        g_neck = G[(G[:, 0] < g_min[0] + 4.0) & (G[:, 2] > -5.0)]
        g_neck_fwd_ctr = float(0.5 * (g_neck[:, 2].min() + g_neck[:, 2].max())) - 1.2
        g_neck_rad_x = min(float(0.5 * (g_neck[:, 1].max() - g_neck[:, 1].min())) * 0.88, 4.7)
        g_neck_rad_y = min(float(0.5 * (g_neck[:, 2].max() - g_neck[:, 2].min())) * 0.85, 5.2)
        up_cm = -V_exp[:skin_end, 0] * 100.0
        fwd_cm = -V_exp[:skin_end, 1] * 100.0
        acr_cm = V_exp[:skin_end, 2] * 100.0
        # Height above the oblique cut plane (cm)
        h_above_cut = up_cm - (CUT_A + CUT_B * fwd_cm)
        t_neck = np.clip((3.6 - h_above_cut) / 3.6, 0.0, 1.0) ** 1.6
        # Never pull the front chin/jaw (fwd > chin_fwd - 2.5 cm) inward — only neck sides & rear nape!
        jaw_guard = np.clip((chin_fwd - 2.2 - fwd_cm) / 3.2, 0.0, 1.0)
        t_tuck = t_neck * jaw_guard
        if t_tuck.max() > 0:
            dfwd = fwd_cm - g_neck_fwd_ctr
            dacr = acr_cm - 0.5 * (g_min[1] + g_max[1])
            r_ell = np.hypot(dacr / max(g_neck_rad_x, 3.5), dfwd / max(g_neck_rad_y, 3.8))
            shrink = np.where(r_ell > 1.0, 1.0 / np.maximum(r_ell, 1e-6), 1.0)
            f_pull = 1.0 - t_tuck * (1.0 - shrink)
            fwd_new = g_neck_fwd_ctr + dfwd * f_pull
            acr_new = 0.5 * (g_min[1] + g_max[1]) + dacr * f_pull
            V_exp[:skin_end, 1] = -fwd_new / 100.0
            V_exp[:skin_end, 2] = acr_new / 100.0
    CUT_C = top + CUT_B * nose + (CUT_A + CUT_B * g_max[2] - (g_max[0] - top_offset)) / (100.0 * S)
    print(f'ICT_EXPORT CUT ({"soma-neck" if soma_neck else "legacy"}): up = {CUT_A:.2f} {CUT_B:+.3f}*fwd cm (rear={rear_pt[0]:.1f},{rear_pt[1]:.1f} chin={chin_fwd:.1f},{chin_up:.1f})', flush=True)

    # Save exact final head.glb rest-pose skin vertices (after rest_eye, eyelid guard, AND t_tuck!) back in
    # canonical metres so ALL hair, nape, and facial-hair grooms grow strictly on the final exported head mesh
    # (guarantees 0.0 mm mismatch & zero floating nape/eyebrow roots!).
    up_fin = -V_exp[:skin_end, 0] * 100.0
    fwd_fin = -V_exp[:skin_end, 1] * 100.0
    acr_fin = V_exp[:skin_end, 2] * 100.0
    V_skin_rest = np.stack([
        (acr_fin - 0.5 * (g_min[1] + g_max[1])) / (100.0 * S),
        nose - (fwd_fin - g_max[2]) / (100.0 * S),
        top + (up_fin - (g_max[0] - top_offset)) / (100.0 * S),
    ], axis=-1).astype(np.float32)
    h_above_cut_m = ((up_fin - (CUT_A + CUT_B * fwd_fin)) / (100.0 * S)).astype(np.float32)
    rest_npz = os.path.join(fit_dir, 'head_rest_skin.npz')
    np.savez(
        rest_npz,
        V_skin_rest=V_skin_rest,
        h_above_cut_m=h_above_cut_m,
        cut=np.array([0.0, float(CUT_B), 1.0, float(CUT_C)], dtype=np.float32),
    )
    print(f'Wrote {rest_npz} (exact final head.glb rest skin, kept={(h_above_cut_m > 0).sum()}/{skin_end} verts)', flush=True)
    if rest_skin_only:
        return

    # Reset Blender scene cleanly
    bpy.ops.wm.read_factory_settings(use_empty=True)

    def uv_skin(uv, m):
        return (float(uv[0]) * 0.5, float(uv[1]))

    def uv_mod1(uv, m):
        return (float(uv[0]) % 1.0, float(uv[1]) % 1.0)

    # Keep upper eyelashes only (lower ICT lash mesh has 724 dense quads that read as heavy black eyeliner in MASK mode)
    V0_cm = ict['verts_cm']
    eye_y_cm = float(V0_cm[ict_io.PARTS['eye_l'][0]:ict_io.PARTS['eye_l'][1], 1].mean())
    upper_lash_v = V0_cm[:, 1] > (eye_y_cm - 0.15)
    # Exclude internal eye_socket_l/r bowls (13294..14062) from `face`: those inner cups sit right around
    # the eyeball and falsely occlude FaceRig::LidShade columns (turning the sclera corners pitch black!).
    face_no_eye_sock = np.ones(len(V0_cm), dtype=bool)
    face_no_eye_sock[ict_io.PARTS['eye_socket_l'][0]:ict_io.PARTS['eye_socket_r'][1]] = False

    parts_spec = [
        ('face',   {'M_Face', 'M_BackHead'},          uv_skin, True,  ((-CUT_A / 100.0, 0.0, 0.0), (1.0, -CUT_B, 0.0)), face_no_eye_sock),
        ('teeth',  {'M_Teeth'},                       uv_mod1, True,  None, None),
        ('tongue', {'M_GumsTongue'},                  uv_mod1, True,  None, None),
        ('lashes', {'M_EyeLashes'},                   uv_mod1, True,  None, upper_lash_v),
        # Export outer M_Sclera sphere ONLY (our 1024x1024 eye.png paints high-res iris+pupil+limbus at UV center!)
        ('eye_L',  {'M_ScleraLeft'},                  uv_mod1, False, None, None),
        ('eye_R',  {'M_ScleraRight'},                 uv_mod1, False, None, None),
    ]

    MAT_MAP = {'face': 'SKIN', 'teeth': 'TEETH', 'tongue': 'TONGUE', 'lashes': 'LASHES', 'eye_L': 'EYE', 'eye_R': 'EYE'}
    mats = {}
    bpy.ops.object.select_all(action='DESELECT')
    for pname, mset, uv_fn, with_shapes, cut_pl, vfilt in parts_spec:
        V_loc, pv, puv, uvf, sh = _extract_submesh(
            ict, V_exp, expr_names if with_shapes else None, expr_exp, mset, uv_fn, vert_filter=vfilt
        )
        ob = _build_mesh_part(pname, V_loc, pv, puv, uvf, sh, cut_plane=cut_pl)
        mkey = MAT_MAP[pname]
        if mkey not in mats:
            mats[mkey] = bpy.data.materials.new(f'{mat_prefix}_{mkey}')
        ob.data.materials.append(mats[mkey])
        ob.select_set(True)
        n_tris = sum(len(p.vertices) - 2 for p in ob.data.polygons)
        n_sk = len(ob.data.shape_keys.key_blocks) - 1 if ob.data.shape_keys else 0
        print(f'PART {pname:7s}: verts={len(ob.data.vertices):5d}, tris={n_tris:5d}, shapes={n_sk}', flush=True)

    # Optional procedural 3D wrapped cloth/leather hair-tie band fitted to the exact evaluated ponytail waist!
    has_hair_tie = False
    hair_npz = os.path.join(fit_dir, 'groom', 'hair_groom.npz')
    guides_npz = os.path.join(fit_dir, 'groom', 'master_guides.npz')
    tie_c, tie_ax_c, tie_r = None, None, 0.0130
    if os.path.exists(hair_npz):
        hg = np.load(hair_npz)
        if 'tie_center' in hg and bool(hg['has_ponytail']):
            tie_c = hg['tie_center'].astype(np.float64)
            tie_ax_c = hg['tie_axis'].astype(np.float64)
            tie_r = float(hg['tie_radius'])
    elif os.path.exists(guides_npz):
        mg = np.load(guides_npz)
        if bool(mg['has_ponytail']) and len(mg['tail_spine']) >= 2:
            tie_c = mg['p_tie'].astype(np.float64)
            sp_c = mg['tail_spine'].astype(np.float64)
            tie_ax_c = sp_c[min(2, len(sp_c) - 1)] - tie_c
    if tie_c is not None:
        p_tie_e = to_export(tie_c[None, :])[0]
        p_nxt_e = to_export((tie_c + tie_ax_c * 0.05)[None, :])[0]
        ax_e = p_nxt_e - p_tie_e
        if np.linalg.norm(ax_e) < 1e-5:
            ax_e = to_export((tie_c + np.array([0.0, 0.0, -0.05]))[None, :])[0] - p_tie_e
        sleek_tie = (tie_r < 0.0085)
        tie_mat = bpy.data.materials.new(f'{mat_prefix}_HAIR_TIE')
        ob_tie = _build_cloth_hair_tie(p_tie_e, ax_e, S, tie_mat, r_inner_m=tie_r, sleek_band=sleek_tie)
        ob_tie.select_set(True)
        has_hair_tie = True
        print(f'PART hair_tie: verts={len(ob_tie.data.vertices):5d}, tris={len(ob_tie.data.polygons)*2:5d} (r={tie_r*1000:.1f}mm {"sleek dark band" if sleek_tie else "cloth wrap"})', flush=True)

    # Export GLB
    hero_dir = os.path.join(content_root, 'characters', slug)
    os.makedirs(hero_dir, exist_ok=True)
    glb_path = os.path.join(hero_dir, 'head.glb')
    bpy.ops.export_scene.gltf(
        filepath=glb_path, export_format='GLB', use_selection=True, export_yup=True,
        export_apply=False, export_morph=True, export_morph_normal=True, export_morph_tangent=False,
        export_skins=False, export_animations=False, export_materials='EXPORT',
        export_image_format='NONE', export_extras=False,
    )

    # Patch GLB JSON: alphaMode MASK for lashes, remove empty pbrMetallicRoughness / images
    data = open(glb_path, 'rb').read()
    jl = struct.unpack_from('<I', data, 12)[0]
    gj = json.loads(data[20:20 + jl])
    for m in gj.get('materials', []):
        m.pop('pbrMetallicRoughness', None)
        if m['name'].endswith('LASHES'):
            m['alphaMode'] = 'MASK'
    for k in ('images', 'textures', 'samplers'):
        gj.pop(k, None)
    txt = json.dumps(gj, separators=(',', ':')).encode()
    txt += b' ' * ((4 - len(txt) % 4) % 4)
    rest = data[20 + jl:]
    out_glb = struct.pack('<III', 0x46546C67, 2, 12 + 8 + len(txt) + len(rest)) + struct.pack('<II', len(txt), 0x4E4F534A) + txt + rest
    open(glb_path, 'wb').write(out_glb)
    print(f'Wrote {glb_path} ({len(out_glb)/1e6:.2f} MB)', flush=True)

    # Write head.face.json (standard ARKit 52 profile + lid_shade + ARKit VISEME fallback — 100% Mark-free!)
    face_prof = json.load(open(os.path.join(HEAD_DIR, 'mpfb', 'test-head.face.json')))
    face_prof.setdefault('eyes', {})['lid_shade'] = {
        'about': 'The lids shade over the balls for the eye shader.',
        'part': 'face', 'upper_cm': 0.42, 'lower_cm': 0.12, 'upper_edge': 0.14, 'lower_edge': 0.65,
    }
    face_prof['wrinkle_zones'] = ict_wrinkles.default_wrinkle_zones()
    # Calibrate Mark-solved Audio2Face speech_face weights to ICT-FaceKit's ARKit mm amplitudes:
    # ICT mouthClose (-28.3 mm) & mouthShrugLower (-5.5 mm) & mouthRollLower (-4.5 mm) are 2.5-4x stronger than Mark;
    # scaling them eliminates 35.6% -> 0.0% lower-lip overbite while preserving wide open vowels & crisp lip closure!
    if 'speech_face' in face_prof:
        face_prof['speech_face']['scale'] = {
            'mouthClose': 0.25,
            'mouthRoll*': 0.25,
            'mouthShrug*': 0.35,
            'mouthPucker': 0.75,
        }
    if 'VISEME' in face_prof.get('anims', {}):
        # ICT exports pure ARKit 52 shapes (no Meta viseme_* targets); drive fallback loudness speech via ARKit mouth shapes
        face_prof['anims']['VISEME']['frames'] = [
            {},
            {'mouthPressLeft': 0.25, 'mouthPressRight': 0.25},
            {'jawOpen': 0.08, 'mouthStretchLeft': 0.18, 'mouthStretchRight': 0.18},
            {'jawOpen': 0.14, 'mouthStretchLeft': 0.14, 'mouthStretchRight': 0.14},
            {'jawOpen': 0.19, 'mouthFunnel': 0.12, 'mouthStretchLeft': 0.12, 'mouthStretchRight': 0.12},
            {'jawOpen': 0.24, 'mouthFunnel': 0.14},
            {'jawOpen': 0.27, 'mouthFunnel': 0.22, 'mouthPucker': 0.16},
            {'jawOpen': 0.31, 'mouthFunnel': 0.26, 'mouthPucker': 0.18},
            {'jawOpen': 0.35, 'mouthFunnel': 0.18},
            {'jawOpen': 0.40, 'mouthFunnel': 0.14},
            {'jawOpen': 0.44, 'mouthFunnel': 0.10, 'mouthLowerDownLeft': 0.10, 'mouthLowerDownRight': 0.10},
            {'jawOpen': 0.48, 'mouthLowerDownLeft': 0.14, 'mouthLowerDownRight': 0.14},
            {'jawOpen': 0.52, 'mouthLowerDownLeft': 0.18, 'mouthLowerDownRight': 0.18},
            {'jawOpen': 0.56, 'mouthLowerDownLeft': 0.20, 'mouthLowerDownRight': 0.20},
            {'jawOpen': 0.60, 'mouthFunnel': 0.12, 'mouthLowerDownLeft': 0.22, 'mouthLowerDownRight': 0.22},
            {'jawOpen': 0.64, 'mouthLowerDownLeft': 0.25, 'mouthLowerDownRight': 0.25},
        ]
    json.dump(face_prof, open(os.path.join(hero_dir, 'head.face.json'), 'w'), indent=2, ensure_ascii=False)

    # Write head.frame.json (canonical metres -> engine cm)
    _p = np.vstack([np.zeros(3), np.eye(3)])
    _e4 = to_export(_p)
    _g4 = np.stack([-100.0 * _e4[:, 0], 100.0 * _e4[:, 2], -100.0 * _e4[:, 1]], axis=1)
    json.dump(
        {'matrix': np.column_stack([(_g4[1:] - _g4[0]).T, _g4[0]]).tolist(), 'cut': [0.0, float(CUT_B), 1.0, float(CUT_C)]},
        open(os.path.join(hero_dir, 'head.frame.json'), 'w'),
    )

    # Pack DDS textures via TEXPACK
    png_dir = os.path.join(content_root, 'materials', f'{mat_folder}-png')
    dds_dir = os.path.join(content_root, 'materials', mat_folder)
    shutil.rmtree(png_dir, ignore_errors=True)
    os.makedirs(png_dir, exist_ok=True)
    os.makedirs(dds_dir, exist_ok=True)
    tex_files = {
        'skin.png':        skin_override if skin_override else os.path.join(bake_dir, 'skin_game.png'),
        'skin_normal.png': os.path.join(bake_dir, 'skin_normal.png'),
        'skin_orm.png':    os.path.join(bake_dir, 'skin_orm.png'),
        'eye.png':         os.path.join(bake_dir, 'eye.png'),
        'teeth.png':       os.path.join(bake_dir, 'teeth.png'),
        'tongue.png':      os.path.join(bake_dir, 'tongue.png'),
        'lashes.png':      os.path.join(bake_dir, 'lashes.png'),
    }
    for dst_name, src_path in tex_files.items():
        shutil.copyfile(src_path, os.path.join(png_dir, dst_name))
    eye_orm_src = os.path.join(bake_dir, 'eye_orm.png')
    if os.path.exists(eye_orm_src):
        shutil.copyfile(eye_orm_src, os.path.join(png_dir, 'eye_orm.png'))
    else:
        # Wet glossy cornea ORM (AO=255, Roughness=12/255 ~ 0.047, Metallic=0)
        orm_eye = np.zeros((64, 64, 4), dtype=np.uint8)
        orm_eye[:, :, 0] = 255; orm_eye[:, :, 1] = 12; orm_eye[:, :, 3] = 255
        _save_rgba_png_bpy(orm_eye, os.path.join(png_dir, 'eye_orm.png'))
    for opt_map in ('teeth_orm.png', 'tongue_orm.png', 'skin_wrinkle_mask.png', 'skin_wrinkle_normal.png'):
        p_opt = os.path.join(bake_dir, opt_map)
        if os.path.exists(p_opt):
            shutil.copyfile(p_opt, os.path.join(png_dir, opt_map))
    if has_hair_tie:
        # Match dark cord tie automatically when the character's hair ramp is jet-black
        dark_cord = False
        ramp_p = os.path.join(fit_dir, 'groom', 'hair_ramp.png')
        if os.path.exists(ramp_p):
            im_r = bpy.data.images.load(ramp_p, check_existing=False)
            pix_r = np.asarray(im_r.pixels[:], dtype=np.float32).reshape(-1, 4)[:, :3]
            dark_cord = float(np.median(pix_r)) < 0.28
            bpy.data.images.remove(im_r)
        _write_hair_tie_textures(png_dir, dark_cord=dark_cord)
    subprocess.run([TEXPACK, png_dir, dds_dir], check=True)
    shutil.rmtree(png_dir)

    # Write materials.json & characters.json (auto-wires head.groom + hair_ramp.dds if present!)
    skin_mat = {
        'albedo': f'{mat_folder}/skin.dds',
        'normal': f'{mat_folder}/skin_normal.dds',
        'orm': f'{mat_folder}/skin_orm.dds',
        'skin': True,
    }
    if (
        os.path.exists(os.path.join(dds_dir, 'skin_wrinkle_mask.dds'))
        and os.path.exists(os.path.join(dds_dir, 'skin_wrinkle_normal.dds'))
    ):
        skin_mat['wrinkle'] = {
            'mask': f'{mat_folder}/skin_wrinkle_mask.dds',
            'normal': f'{mat_folder}/skin_wrinkle_normal.dds',
            'strength': 1.0,
            'cavity': 0.18,
        }
    mat_json = {
        f'{mat_prefix}_SKIN.TGA': skin_mat,
        f'{mat_prefix}_EYE.TGA': {'albedo': f'{mat_folder}/eye.dds', 'orm': f'{mat_folder}/eye_orm.dds', 'eye': True},
        f'{mat_prefix}_TEETH.TGA': {
            'albedo': f'{mat_folder}/teeth.dds',
            **({'orm': f'{mat_folder}/teeth_orm.dds'} if os.path.exists(os.path.join(dds_dir, 'teeth_orm.dds')) else {}),
        },
        f'{mat_prefix}_TONGUE.TGA': {
            'albedo': f'{mat_folder}/tongue.dds',
            **({'orm': f'{mat_folder}/tongue_orm.dds'} if os.path.exists(os.path.join(dds_dir, 'tongue_orm.dds')) else {}),
        },
        f'{mat_prefix}_LASHES.TGA': {'albedo': f'{mat_folder}/lashes.dds'},
    }
    if has_hair_tie:
        mat_json[f'{mat_prefix}_HAIR_TIE.TGA'] = {
            'albedo': f'{mat_folder}/hair_tie.dds',
            'normal': f'{mat_folder}/hair_tie_normal.dds',
            'orm': f'{mat_folder}/hair_tie_orm.dds',
        }
    hero_entry = {'head': f'{slug}/head.glb', 'face': f'{slug}/head.face.json'}
    if os.path.exists(os.path.join(hero_dir, 'head.groom')):
        hero_entry['groom'] = f'{slug}/head.groom'
        mat_json[f'{mat_prefix}_STRANDS.TGA'] = {'albedo': f'{mat_folder}/hair_ramp.dds', 'hair': True, 'strand': True}
    json.dump(mat_json, open(os.path.join(content_root, 'materials', 'materials.json'), 'w'), indent=2)
    chars_json = {iid: dict(hero_entry) for iid in instance_ids}
    json.dump(chars_json, open(os.path.join(content_root, 'characters', 'characters.json'), 'w'), indent=2)
    print(f'ICT_EXPORT DONE ({",".join(instance_ids)} -> {slug}) -> {content_root}', flush=True)


if __name__ == '__main__':
    main()
