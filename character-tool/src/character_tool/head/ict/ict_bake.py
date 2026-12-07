"""Direct 4K Cycles PBR Bake from Tripo 3.5 model.glb onto ICT-FaceKit head-only UV (4096x2048).

Eliminates every legacy Pixal3D texture artifact:
  - Bakes directly from Tripo 3.5's original 4K delighted baseColorTexture (zero vertex-color blur);
  - Bakes real geometric tangent-space normals from Tripo 3.5's 4.85M-poly mesh (zero stubble-brightness bumps);
  - Zero '--front' pale eye-band paste hack;
  - 100% head-only UV atlas (M_Face = left 2048x2048, M_BackHead = right 2048x2048 -> 3x sharper face);
  - Preserves true concept face skin tone, blending to HUM_BODY_NAKED ONLY in the 4-cm neck cut rim.

Usage (two-step: Blender Cycles bake, then venv Python texture composition):
  blender -b -P ict_bake.py -- <ict_fit_dir> <full.glb> <bald.glb> <out_dir> [--ict-dir <FaceXModel>]
  python ict_bake.py --compose <ict_fit_dir> <out_dir> [--body-tex <HUM_BODY_NAKED.dds>]
"""
import json
import os
import struct
import sys
import tempfile

import numpy as np

HERE = os.path.dirname(os.path.realpath(__file__))
HEAD_DIR = os.path.dirname(HERE)
sys.path.insert(0, HERE)
sys.path.insert(0, HEAD_DIR)

import ict_io
from head_paths import MPFB_DATA, base_cache


def _node_matrix(node):
    if 'matrix' in node:
        return np.array(node['matrix'], dtype=np.float64).reshape(4, 4).T
    M = np.eye(4, dtype=np.float64)
    if 'translation' in node:
        M[:3, 3] = node['translation']
    if 'rotation' in node:
        qx, qy, qz, qw = [float(v) for v in node['rotation']]
        M[:3, :3] = np.array([
            [1 - 2 * (qy * qy + qz * qz), 2 * (qx * qy - qz * qw),     2 * (qx * qz + qy * qw)],
            [2 * (qx * qy + qz * qw),     1 - 2 * (qx * qx + qz * qz), 2 * (qy * qz - qx * qw)],
            [2 * (qx * qz - qy * qw),     2 * (qy * qz + qx * qw),     1 - 2 * (qx * qx + qy * qy)],
        ], dtype=np.float64)
    if 'scale' in node:
        M[:3, :3] = M[:3, :3] * np.array(node['scale'], dtype=np.float64)[None, :]
    return M


def _read_accessor(gltf, bin_data, acc_idx):
    acc = gltf['accessors'][acc_idx]
    bv = gltf['bufferViews'][acc['bufferView']]
    comp_map = {5120: ('b', 1), 5121: ('B', 1), 5122: ('h', 2), 5123: ('H', 2), 5125: ('I', 4), 5126: ('f', 4)}
    type_cnt = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4}
    dt_code, csz = comp_map[acc['componentType']]
    ncomp = type_cnt[acc['type']]
    count = acc['count']
    byte_off = bv.get('byteOffset', 0) + acc.get('byteOffset', 0)
    stride = bv.get('byteStride', ncomp * csz)
    dt = np.dtype('<' + dt_code)
    if stride == ncomp * csz:
        arr = np.frombuffer(bin_data, dtype=dt, count=count * ncomp, offset=byte_off).reshape(count, ncomp)
    else:
        arr = np.empty((count, ncomp), dtype=dt)
        for i in range(count):
            arr[i] = np.frombuffer(bin_data, dtype=dt, count=ncomp, offset=byte_off + i * stride)
    return arr.squeeze(-1) if ncomp == 1 else arr


def _load_tripo_glb_as_blender_obj(glb_path, name, xform_fn, tmp_dir):
    """Load Tripo 3.5 GLB with its exact original 4K baseColorTexture in exact ict_fit cm coordinates."""
    import bpy
    data = open(glb_path, 'rb').read()
    jlen = struct.unpack_from('<I', data, 12)[0]
    gltf = json.loads(data[20:20 + jlen].decode('utf-8'))
    blen = struct.unpack_from('<I', data, 20 + jlen)[0]
    bin_data = data[28 + jlen:28 + jlen + blen]

    nodes = gltf.get('nodes', [])
    parents = {}
    for pi, n in enumerate(nodes):
        for ci in n.get('children', []):
            parents[ci] = pi

    def world_mat(ni):
        chain = []
        cur = ni
        while cur is not None:
            chain.append(_node_matrix(nodes[cur]))
            cur = parents.get(cur)
        M = np.eye(4, dtype=np.float64)
        for m in reversed(chain):
            M = M @ m
        return M

    all_v, all_f, all_uv = [], [], []
    tex_png = None
    v_base = 0
    for ni, node in enumerate(nodes):
        if 'mesh' not in node:
            continue
        M = world_mat(ni)
        mesh = gltf['meshes'][node['mesh']]
        for prim in mesh['primitives']:
            attrs = prim['attributes']
            pos = _read_accessor(gltf, bin_data, attrs['POSITION']).astype(np.float64)
            pos = (pos @ M[:3, :3].T) + M[:3, 3]
            uv = _read_accessor(gltf, bin_data, attrs['TEXCOORD_0']).astype(np.float64) if 'TEXCOORD_0' in attrs else np.zeros((len(pos), 2))
            idx = _read_accessor(gltf, bin_data, prim['indices']).astype(np.int32).reshape(-1, 3)
            all_v.append(pos)
            all_f.append(idx + v_base)
            all_uv.append(uv)
            v_base += len(pos)
            if tex_png is None and 'material' in prim:
                pbr = gltf['materials'][prim['material']].get('pbrMetallicRoughness', {})
                if 'baseColorTexture' in pbr:
                    tex = gltf['textures'][pbr['baseColorTexture']['index']]
                    im_def = gltf['images'][tex['source']]
                    bv = gltf['bufferViews'][im_def['bufferView']]
                    off = bv.get('byteOffset', 0)
                    raw_bytes = bin_data[off:off + bv['byteLength']]
                    ext = '.jpg' if 'jpeg' in im_def.get('mimeType', '') or raw_bytes[:2] == b'\xff\xd8' else '.png'
                    tex_png = os.path.join(tmp_dir, f'{name}_albedo{ext}')
                    open(tex_png, 'wb').write(raw_bytes)
                    print(f'Extracted {name} original GLB texture: {len(raw_bytes)/1e6:.2f} MB ({ext})', flush=True)

    V = np.vstack(all_v)
    F = np.vstack(all_f)
    UV = np.vstack(all_uv)

    # Apply the EXACT same Tripo GLB -> raw.npz rotation & normalization as tripo_to_raw.py!
    V = np.stack([-V[:, 2], V[:, 1], V[:, 0]], axis=1)
    lo, hi = V.min(0), V.max(0)
    ctr = 0.5 * (lo + hi)
    span = float((hi - lo).max())
    V_raw = (V - ctr) / max(span, 1e-6) * 0.96

    # Transform raw.npz -> ICT fitted cm -> metres for Blender Cycles (avoid tiny/huge clip)
    V_cm = xform_fn(V_raw)
    V_m = ict_io.ict_cm_to_canon_m(V_cm)

    me = bpy.data.meshes.new(name)
    me.from_pydata(V_m.tolist(), [], F.tolist())
    # Set glTF UVs (flip V: glTF v=0 top -> Blender v=0 bottom)
    uv_layer = me.uv_layers.new(name='UVMap')
    uv_f = UV[F.ravel()]
    uv_bl = np.column_stack([uv_f[:, 0], 1.0 - uv_f[:, 1]]).astype(np.float32).ravel()
    uv_layer.data.foreach_set('uv', uv_bl)
    me.polygons.foreach_set('use_smooth', np.ones(len(me.polygons), dtype=bool))
    me.update()

    ob = bpy.data.objects.new(name, me)
    bpy.context.scene.collection.objects.link(ob)

    mat = bpy.data.materials.new(f'{name}_mat')
    mat.use_nodes = True
    nt = mat.node_tree
    nt.nodes.clear()
    out = nt.nodes.new('ShaderNodeOutputMaterial')
    bsdf = nt.nodes.new('ShaderNodeBsdfPrincipled')
    bsdf.inputs['Roughness'].default_value = 1.0
    nt.links.new(bsdf.outputs['BSDF'], out.inputs['Surface'])
    if tex_png:
        tex_n = nt.nodes.new('ShaderNodeTexImage')
        tex_n.image = bpy.data.images.load(tex_png)
        tex_n.image.colorspace_settings.name = 'sRGB'
        nt.links.new(tex_n.outputs['Color'], bsdf.inputs['Base Color'])
    ob.data.materials.append(mat)
    return ob


def _build_ict_skin_obj(ict, V_m, name='ict_skin'):
    """Create Blender object for ICT outer skin (M_Face + M_BackHead verts < 11248) with 4096x2048 UV."""
    import bpy
    skin_end = ict_io.PARTS['backhead'][1]
    keep_p = [
        i for i, m in enumerate(ict['poly_mats'])
        if m in ('M_Face', 'M_BackHead') and all(v < skin_end for v in ict['polys_v'][i])
    ]
    polys_v = [ict['polys_v'][i] for i in keep_p]
    polys_uv = [ict['polys_uv'][i] for i in keep_p]
    uvs = ict['uvs']

    me = bpy.data.meshes.new(name)
    me.from_pydata(V_m[:skin_end].tolist(), [], polys_v)
    uv_layer = me.uv_layers.new(name='UVMap')
    # Map UDIM 0 (M_Face, u in 0..1) -> [0, 0.5] and UDIM 1 (M_BackHead, u in 1..2) -> [0.5, 1.0]
    uv_loops = []
    for p_uv in polys_uv:
        for ti in p_uv:
            u, v = uvs[ti]
            uv_loops.append((u * 0.5, v))
    uv_layer.data.foreach_set('uv', np.asarray(uv_loops, dtype=np.float32).ravel())
    me.polygons.foreach_set('use_smooth', np.ones(len(me.polygons), dtype=bool))
    me.update()

    ob = bpy.data.objects.new(name, me)
    bpy.context.scene.collection.objects.link(ob)
    return ob


def _cycles_bake(src_ob, dst_ob, bake_type, w, h, out_png, cage_extrusion=0.014, margin=16, is_normal=False):
    import bpy
    sc = bpy.context.scene
    sc.render.engine = 'CYCLES'
    sc.cycles.device = 'CPU'
    sc.cycles.samples = 1 if bake_type == 'DIFFUSE' else 4
    sc.cycles.use_denoising = False

    img = bpy.data.images.new(os.path.basename(out_png), width=w, height=h, alpha=False, float_buffer=is_normal)
    img.colorspace_settings.name = 'Non-Color' if is_normal else 'sRGB'

    mat = bpy.data.materials.new(f'bake_{bake_type}')
    mat.use_nodes = True
    nt = mat.node_tree
    tex_n = nt.nodes.new('ShaderNodeTexImage')
    tex_n.image = img
    nt.nodes.active = tex_n
    dst_ob.data.materials.clear()
    dst_ob.data.materials.append(mat)

    bpy.ops.object.select_all(action='DESELECT')
    src_ob.hide_render = False
    dst_ob.hide_render = False
    src_ob.select_set(True)
    dst_ob.select_set(True)
    bpy.context.view_layer.objects.active = dst_ob

    sc.render.bake.use_selected_to_active = True
    sc.render.bake.cage_extrusion = cage_extrusion
    sc.render.bake.max_ray_distance = cage_extrusion * 2.5
    sc.render.bake.margin = margin
    sc.render.bake.margin_type = 'EXTEND'
    if bake_type == 'DIFFUSE':
        sc.render.bake.use_pass_direct = False
        sc.render.bake.use_pass_indirect = False
        sc.render.bake.use_pass_color = True
        bpy.ops.object.bake(type='DIFFUSE')
    elif bake_type == 'NORMAL':
        sc.render.bake.normal_space = 'TANGENT'
        bpy.ops.object.bake(type='NORMAL')

    img.filepath_raw = out_png
    img.file_format = 'PNG'
    sc.render.image_settings.color_mode = 'RGB'
    sc.render.image_settings.color_depth = '8'
    img.save_render(out_png) if not is_normal else img.save()
    print(f'Baked {bake_type} ({w}x{h}) -> {out_png}', flush=True)
    bpy.data.images.remove(img)


def _project_concept_front_to_uv(skin_face, fit_dir, ict, xf):
    """Project the original 2D Concept portrait directly onto M_Face's 2048x2048 UV atlas via TPS warp.

    Preserves 1:1 likeness of brows, eyelids, tear corners, nose, lips, moles, skin pores & 3-day stubble
    from the original Concept art while removing directional studio shadows (delighting) and seamlessly
    feathering into Tripo 3.5 around temples, ears, hairline, and neck!
    """
    from PIL import Image
    from scipy import ndimage
    from scipy.interpolate import LinearNDInterpolator, RBFInterpolator

    c_png = xf.get('concept_front_png', '')
    c_json = xf.get('concept_pts_json', '')
    if not c_png or not os.path.exists(c_png) or not c_json or not os.path.exists(c_json):
        return skin_face, None

    c_im = np.asarray(Image.open(c_png).convert('RGB'), dtype=np.float32)
    ch, cw = c_im.shape[:2]
    mp_c = np.asarray(json.load(open(c_json))['points'], dtype=np.float64)[:, :2]
    fit = np.load(os.path.join(fit_dir, 'ict_fitted.npz'))
    V_cm = fit['verts_cm'].astype(np.float64)

    # 1. Build 70-point 3D->2D TPS warp from fitted ICT vertices (cm) -> Concept A pixels!
    lm68_v = np.asarray(ict['vi']['idx_to_landmark_verts'], dtype=np.int32)
    src_68 = V_cm[lm68_v, :2]
    dst_68 = mp_c[ict_io.MP_TO_IBUG68]
    # Add both iris/eye centers for tight ocular lock
    eye_l_c = V_cm[ict_io.PARTS['eye_l'][0]:ict_io.PARTS['eye_l'][1]].mean(0)[:2]
    eye_r_c = V_cm[ict_io.PARTS['eye_r'][0]:ict_io.PARTS['eye_r'][1]].mean(0)[:2]
    c_468, c_473 = mp_c[468], mp_c[473]
    # Match X polarity (ICT eye_l has +X; in front photo subject left is on right +px)
    c_eyel = c_468 if c_468[0] > c_473[0] else c_473
    c_eyer = c_473 if c_468[0] > c_473[0] else c_468
    src_pts = np.vstack([src_68, eye_l_c, eye_r_c])
    dst_pts = np.vstack([dst_68, c_eyel, c_eyer])
    tps = RBFInterpolator(src_pts, dst_pts, kernel='thin_plate_spline', smoothing=0.05)

    # 2. Map M_Face UVs (0..1, 0..1) -> fitted ICT (X, Y, Nz) at 512x512 then bilinear upsample to 2048x2048
    face_end = ict_io.PARTS['face'][1]
    skin_end = ict_io.PARTS['backhead'][1]
    tris_skin = ict['tris_v'][((ict['tri_mats'] == 'M_Face') | (ict['tri_mats'] == 'M_BackHead')) & (ict['tris_v'] < skin_end).all(1)]
    Vn = ict_io.compute_vertex_normals(V_cm[:skin_end], tris_skin)
    uvs = ict['uvs']
    # Gather unique (v, uv) for M_Face outer skin vertices
    v_uv = {}
    for pi, pm in enumerate(ict['poly_mats']):
        if pm != 'M_Face':
            continue
        for vi, ti in zip(ict['polys_v'][pi], ict['polys_uv'][pi]):
            if vi < face_end and vi not in v_uv:
                v_uv[vi] = uvs[ti]
    vis = np.array(sorted(v_uv.keys()), dtype=np.int32)
    uv_arr = np.array([v_uv[vi] for vi in vis], dtype=np.float64)
    vals = np.column_stack([V_cm[vis, 0], V_cm[vis, 1], Vn[vis, 2]])
    interp = LinearNDInterpolator(uv_arr, vals, fill_value=np.nan)

    G = 512
    u_g = np.linspace(0.0, 1.0, G)
    v_g = np.linspace(1.0, 0.0, G)  # image y=0 is v=1.0
    uu, vv = np.meshgrid(u_g, v_g)
    grid_vals = interp(np.column_stack([uu.ravel(), vv.ravel()])).reshape(G, G, 3)
    valid = ~np.isnan(grid_vals[..., 0])
    # Fill NaN borders with nearest valid via distance transform so bilinear upsample has zero NaN halos
    if (~valid).any():
        _, ind = ndimage.distance_transform_edt(~valid, return_indices=True)
        for c in range(3):
            grid_vals[..., c] = grid_vals[ind[0], ind[1], c]

    H_f, W_f = skin_face.shape[:2]  # 2048, 2048
    zoom_f = H_f / float(G)
    gx = ndimage.zoom(grid_vals[..., 0], zoom_f, order=1)
    gy = ndimage.zoom(grid_vals[..., 1], zoom_f, order=1)
    gnz = ndimage.zoom(grid_vals[..., 2], zoom_f, order=1)

    # 3. Warp (gx, gy) -> Concept A pixels via TPS (evaluate at 512x512 then zoom for 0.1s speed & zero jitter!)
    px_512 = tps(np.column_stack([grid_vals[..., 0].ravel(), grid_vals[..., 1].ravel()])).reshape(G, G, 2)
    sx = np.clip(ndimage.zoom(px_512[..., 0], zoom_f, order=1), 0.0, cw - 1.001)
    sy = np.clip(ndimage.zoom(px_512[..., 1], zoom_f, order=1), 0.0, ch - 1.001)
    proj_c = np.stack([ndimage.map_coordinates(c_im[..., c], [sy, sx], order=1) for c in range(3)], axis=-1)

    # 4. Build smooth frontal face mask (1.0 on front face below hairline, 0.0 on ears/temples/hair/neck/eyeballs)
    brow_top_y = float(V_cm[lm68_v[17:27], 1].max())
    chin_bot_y = float(V_cm[lm68_v[8], 1])
    cheek_max_x = float(np.abs(V_cm[lm68_v[[1, 15]], 0]).mean())
    w_nz = np.clip((gnz - 0.28) / 0.24, 0.0, 1.0)
    # Keep Concept's crisp photorealistic lips & dark lip-closing seam projected ALL the way around the curved
    # lip roll (where gnz drops below 0.52 and would otherwise expose Cycles missed-ray dark scribbles!)
    lip_cx = float(V_cm[lm68_v[48:68], 0].mean())
    lip_top_y = float(V_cm[lm68_v[50:53], 1].max())
    lip_bot_y = float(V_cm[lm68_v[56:59], 1].min())
    lip_hw_c = float(0.5 * abs(V_cm[lm68_v[54], 0] - V_cm[lm68_v[48], 0]))
    in_lip_zone = (
        np.clip((lip_hw_c + 0.55 - np.abs(gx - lip_cx)) / 0.35, 0.0, 1.0)
        * np.clip((lip_top_y + 0.35 - gy) / 0.25, 0.0, 1.0)
        * np.clip((gy - (lip_bot_y - 0.35)) / 0.25, 0.0, 1.0)
    )
    w_nz_lip = np.clip((gnz + 0.25) / 0.35, 0.0, 1.0)
    w_nz = np.maximum(w_nz, in_lip_zone * w_nz_lip)
    w_top = np.clip((brow_top_y + 2.8 - gy) / 1.8, 0.0, 1.0)      # fade smoothly before forehead hairline
    w_bot = np.clip((gy - (chin_bot_y - 0.8)) / 1.4, 0.0, 1.0)    # fade smoothly below chin onto neck
    w_side = np.clip((cheek_max_x * 0.96 - np.abs(gx)) / 1.8, 0.0, 1.0)
    # Exclude inner eyeball apertures (prevent Concept's painted sclera/iris from projecting onto eyelid inner rim!)
    r_eye_l = np.hypot((gx - eye_l_c[0]) / 1.45, (gy - eye_l_c[1]) / 0.58)
    r_eye_r = np.hypot((gx - eye_r_c[0]) / 1.45, (gy - eye_r_c[1]) / 0.58)
    w_not_eye = np.clip((np.minimum(r_eye_l, r_eye_r) - 0.72) / 0.25, 0.0, 1.0)
    w_mask = ndimage.gaussian_filter((w_nz * w_top * w_bot * w_side * w_not_eye).astype(np.float32), sigma=10.0)
    w_mask = np.clip(w_mask, 0.0, 1.0)

    # 5. Gentle delighting + seamless boundary tone match:
    # Remove directional left-vs-right studio lighting gradient from Concept A while keeping its healthy skin hue,
    # pores, rosy lips, caruncle corners, and exact 3-day stubble pattern!
    low_c = np.stack([ndimage.gaussian_filter(proj_c[..., c], sigma=135.0) for c in range(3)], axis=-1)
    low_t = np.stack([ndimage.gaussian_filter(skin_face[..., c], sigma=135.0) for c in range(3)], axis=-1)
    # Compute global tone match on clean cheek region so Concept's warm tone stays rich & borders match Tripo seamlessly
    core_m = w_mask > 0.75
    med_c = np.median(proj_c[core_m], axis=0)
    med_t = np.median(skin_face[core_m], axis=0)
    # Preserve 88% of Concept portrait's authentic skin ethnicity/warmth (only 12% Tripo target) so tanned
    # Mediterranean/olive-bronze characters never whiten into pale European peach!
    target_mean = 0.88 * med_c + 0.12 * med_t
    # Normalized delighting ratio removes left/right shadow slope while preserving lip/brow/beard local contrast
    lum_low_c = np.maximum(low_c @ np.array([0.2126, 0.7152, 0.0722]), 20.0)
    lum_low_t = np.maximum(low_t @ np.array([0.2126, 0.7152, 0.0722]), 20.0)
    light_ratio = np.clip((lum_low_t / float(np.median(lum_low_t[core_m]))) / (lum_low_c / float(np.median(lum_low_c[core_m]))), 0.80, 1.24)
    proj_delit = np.clip(proj_c * light_ratio[..., None] * (target_mean / np.maximum(med_c, 10.0))[None, None], 0.0, 255.0)

    # Seamlessly blend Concept A face projection into Tripo skin
    blended = skin_face * (1.0 - w_mask[..., None]) + proj_delit * w_mask[..., None]
    # Match Tripo's outer cheeks/ears/neck to Concept's true skin tone so zero pale/dark halo exists at the boundary!
    edge_corr = np.clip(target_mean / np.maximum(med_t, 10.0), 0.72, 1.18)
    print(f'Projected Concept A face -> M_Face UV (coverage={(w_mask > 0.5).mean()*100:.1f}%, med_c={med_c.round(1)}, med_t={med_t.round(1)})', flush=True)
    return blended, edge_corr


def _generate_eye_and_mouth_textures(out_dir, fit_dir, eye_style='auto'):
    """Generate crisp concept-matched ICT eyeball texture (M_Sclera outer sphere), teeth, tongue, lashes."""
    from PIL import Image
    from scipy import ndimage
    # Sample iris color directly from ORIGINAL Concept front portrait if available (fallback: Tripo ortho front)
    iris_srgb = np.array([82.0, 96.0, 92.0], dtype=np.float32)  # fallback muted steel-grey-green
    xf_p = os.path.join(fit_dir, 'xform.json')
    xf = json.load(open(xf_p)) if os.path.exists(xf_p) else {}
    pts_p = xf.get('concept_pts_json', '') or os.path.join(fit_dir, 'points', 'tripo_full.json')
    front_p = xf.get('concept_front_png', '') or os.path.join(fit_dir, 'tripo_full_ortho_front.png')
    if os.path.exists(pts_p) and os.path.exists(front_p):
        im = np.asarray(Image.open(front_p).convert('RGB'), dtype=np.float32)
        mp = np.asarray(json.load(open(pts_p))['points'])[:, :2]
        cols = []
        yy, xx = np.mgrid[:im.shape[0], :im.shape[1]]
        for c, ring in ((468, range(469, 473)), (473, range(474, 478))):
            r = float(np.linalg.norm(mp[list(ring)] - mp[c], axis=1).mean())
            rr = np.hypot(xx - mp[c][0], yy - mp[c][1])
            # Sample lower-half iris stroma (avoiding upper lid shadow and specular catchlight!)
            m = (rr > 0.36 * r) & (rr < 0.82 * r) & (yy > mp[c][1] - 0.15 * r)
            if m.any():
                c_pix = im[m]
                lum = c_pix @ np.array([0.2126, 0.7152, 0.0722])
                c_pix = c_pix[(lum > np.percentile(lum, 15)) & (lum < np.percentile(lum, 82))]
                if len(c_pix) > 0:
                    cols.append(np.median(c_pix, axis=0))
        if cols:
            iris_srgb = np.median(cols, axis=0)
    print(f'Sampled concept iris sRGB ({os.path.basename(front_p)}): {iris_srgb.round(1)}', flush=True)

    # 1. Photorealistic CC0 Eye Map (1024x1024 RGBA) mapped to ICT M_Sclera polar UV (center=(0.5, 0.5),
    # anatomical 11.7 mm iris diameter). Combines real CC0 stroma fibers + Jimenez (2012) concave-iris
    # internal caustic gradient (deep shaded upper iris -> luminous lower crescent) + muted natural steel-sage hue!
    S = 1024
    cc0_src = os.path.join(MPFB_DATA, 'eyes', 'materials', 'grey_eye.png')
    if not os.path.exists(cc0_src):
        cc0_src = os.path.join(MPFB_DATA, 'eyes', 'materials', 'bluegreen_eye.png')
    if os.path.exists(cc0_src):
        raw_im = np.asarray(Image.open(cc0_src).convert('RGB'), dtype=np.float32)
        rh, rw = raw_im.shape[:2]
        ry_g, rx_g = np.mgrid[:rh, :rw]
        roi = (np.hypot((rx_g / rw) - 0.70, (ry_g / rh) - 0.29) < 0.08)
        rlum = raw_im @ np.array([0.2126, 0.7152, 0.0722])
        p_pix = np.argwhere(roi & (rlum < np.percentile(rlum[roi], 4)))
        cy_s, cx_s = float(p_pix[:, 0].mean()), float(p_pix[:, 1].mean())
        dr_s = np.hypot(rx_g - cx_s, ry_g - cy_s)
        bins = np.linspace(0.05 * rw, 0.16 * rw, 60)
        prof = np.array([float(np.median(rlum[(dr_s >= bins[i]) & (dr_s < bins[i + 1])])) for i in range(59)])
        r_src_iris = float(bins[1 + int(np.argmax(np.diff(prof)))])

        r_dst_iris = 0.125 * S
        scale_px = r_src_iris / r_dst_iris
        yy, xx = np.mgrid[:S, :S]
        dx = xx - S * 0.5
        dy = yy - S * 0.5
        rr = np.hypot(dx, dy)
        r_max_src = 0.23 * rw
        r_map = r_max_src * np.tanh((rr * scale_px) / r_max_src)
        ang = np.arctan2(dy, dx)
        sx = np.clip(cx_s + r_map * np.cos(ang), 0.0, rw - 1.001)
        sy = np.clip(cy_s + r_map * np.sin(ang), 0.0, rh - 1.001)
        eye_img = np.stack([ndimage.map_coordinates(raw_im[..., c], [sy, sx], order=1) for c in range(3)], axis=-1)

        # Recolor FULL iris stroma out to rn=1.16 (covers the entire outer rim of grey_eye.png so ZERO
        # unrecolored pale blue-grey halo ring ever surrounds a dark brown iris!)
        rn = rr / r_dst_iris
        iris_w = np.clip((rn - 0.24) / 0.07, 0.0, 1.0) * np.clip((1.16 - rn) / 0.09, 0.0, 1.0)
        st_lum = (eye_img @ np.array([0.2126, 0.7152, 0.0722])) / 255.0
        st_med = float(np.median(st_lum[(rn > 0.36) & (rn < 0.78)]))
        st_ratio = np.clip(1.0 + 1.35 * (st_lum / max(st_med, 0.08) - 1.0), 0.26, 1.75)

        # Desaturate gently (30% toward neutral luminance) so outdoor blue sky ambient never turns eyes electric blue!
        il = float(iris_srgb @ np.array([0.2126, 0.7152, 0.0722]))
        is_pale_icy = (eye_style == 'pale') or (
            eye_style == 'auto' and (il > 118.0) and (float(iris_srgb[2]) >= float(iris_srgb[0]) - 2.0)
        )
        if is_pale_icy:
            # Pale milky icy-blue necromancer eyes (e.g. Xardas): preserve luminous pale icy stroma + subtle cool limbus
            # and smoky pale-slate center (still darkest <p3 so eye_material.py --depth detects exact pupil & limbus!)
            base_icy = np.array([164.0, 192.0, 210.0], dtype=np.float32)
            sampled_norm = iris_srgb * (182.0 / max(il, 1.0))
            tgt_col = np.clip(0.65 * base_icy + 0.35 * sampled_norm, 152.0, 212.0)
            y_norm = np.clip(dy / max(r_dst_iris, 1.0), -1.0, 1.0)
            caustic = (0.86 + 0.14 * (y_norm + 1.0) * 0.5 + 0.10 * np.clip(y_norm, 0.0, 1.0) ** 1.4)[..., None]
            st_soft = 0.72 + 0.28 * np.clip(st_ratio, 0.55, 1.35)
            limb_dark = (1.0 - 0.36 * np.clip((rn - 0.78) / 0.20, 0.0, 1.0) ** 1.4)[..., None]
            recol = st_soft[..., None] * tgt_col[None, None] * caustic * limb_dark
            eye_img = eye_img * (1.0 - 0.92 * iris_w[..., None]) + recol * (0.92 * iris_w[..., None])
            # Subtle smoky-slate cloudy center (darkest in eye so eye_material.py locks onto exact pupil center!)
            pupil_core = np.clip((0.28 - rn) / 0.08, 0.0, 1.0)[..., None]
            pupil_grad = (
                np.array([96.0, 118.0, 134.0], dtype=np.float32)[None, None]
                + np.array([56.0, 62.0, 66.0], dtype=np.float32)[None, None] * np.clip(rn / 0.28, 0.0, 1.0)[..., None] ** 1.6
            )
            eye_img = eye_img * (1.0 - 0.80 * pupil_core) + pupil_grad * (0.80 * pupil_core)
            print(f'Eye style: PALE ICY NECROMANCER (il={il:.1f}, tgt={tgt_col.round(1)})', flush=True)
        else:
            is_dark_brown = (il < 62.0) and (float(iris_srgb[0]) > float(iris_srgb[2]) * 1.18)
            if is_dark_brown:
                # Deep velvety espresso-brown Mediterranean irises (e.g. Diego): rich dark brown matching
                # Concept A without brightening into glassy orange-amber under noon sun!
                ch_br = iris_srgb / max(il, 1.0)
                warm_ref = np.array([1.45, 0.90, 0.58], dtype=np.float32)
                ch_br = 0.55 * ch_br + 0.45 * warm_ref
                ch_br /= float(ch_br @ np.array([0.2126, 0.7152, 0.0722]))
                tgt_col = np.clip(ch_br * 20.0, np.array([16.0, 9.0, 5.0]), np.array([42.0, 24.0, 14.0])).astype(np.float32)
                warm_col = np.clip(tgt_col * np.array([1.24, 1.15, 0.92], dtype=np.float32), 10.0, 58.0)
                print(f'Eye style: RICH DARK BROWN (il={il:.1f}, tgt={tgt_col.round(1)})', flush=True)
            else:
                muted_iris = 0.70 * iris_srgb + 0.30 * np.array([il, il, il], dtype=np.float32)
                tgt_col = np.clip(muted_iris * np.array([1.15, 1.22, 1.12], dtype=np.float32), 64.0, 152.0)
                warm_col = tgt_col * np.array([1.28, 1.14, 0.78], dtype=np.float32)
            # Subtle warm amber-hazel collarette ring around pupil (gives organic depth!)
            coll = np.exp(-((rn - 0.41) / 0.13) ** 2)[..., None]
            # Jimenez (2012) concave iris internal light bounce / caustic:
            # Upper iris (dy < 0) sits deep in lid/cornea shadow; lower iris crescent (dy > 0) glows softly!
            y_norm = np.clip(dy / max(r_dst_iris, 1.0), -1.0, 1.0)
            if is_dark_brown:
                caustic = (0.78 + 0.18 * (y_norm + 1.0) * 0.5 + 0.12 * np.clip(y_norm, 0.0, 1.0) ** 1.4)[..., None]
            else:
                caustic = (0.74 + 0.26 * (y_norm + 1.0) * 0.5 + 0.22 * np.clip(y_norm, 0.0, 1.0) ** 1.4)[..., None]
            # Crisp dark limbal edge fade on outer iris rim (stronger on dark brown eyes to eliminate any pale outer ring!)
            limb_str = 0.72 if is_dark_brown else 0.38
            limb_dark = (1.0 - limb_str * np.clip((rn - 0.78) / 0.22, 0.0, 1.0) ** 1.4)[..., None]
            recol = st_ratio[..., None] * (tgt_col[None, None] * (1.0 - 0.30 * coll) + warm_col[None, None] * (0.30 * coll)) * caustic * limb_dark
            blend_w = 0.99 if is_dark_brown else 0.86
            eye_img = eye_img * (1.0 - blend_w * iris_w[..., None]) + recol * (blend_w * iris_w[..., None])

            # Warm natural living sclera + gentle upper-eyelid ambient shadow + subtle warm peripheral vascularity
            # (eliminates cold icy-blue-grey sky cast on the outer sclera!)
            scl_w = np.clip((rn - 1.06) / 0.12, 0.0, 1.0)
            scl_warm = np.array([1.035, 0.985, 0.925], dtype=np.float32)
            # Gentle upper-lid cast shadow darkening the upper sclera smoothly (dy < 0)
            lid_shad = 1.0 - 0.20 * np.clip((-dy / (r_dst_iris * 1.6) - 0.05), 0.0, 1.0)
            # Subtle warm pink peripheral conjunctiva tint toward corners (rn > 1.55)
            periph_pink = np.clip((rn - 1.55) / 1.10, 0.0, 1.0)
            scl_tint = (scl_warm[None, None] * (1.0 - 0.14 * periph_pink[..., None])
                        + np.array([1.04, 0.88, 0.84], dtype=np.float32)[None, None] * (0.14 * periph_pink[..., None])) * lid_shad[..., None]
            eye_img = eye_img * (1.0 - scl_w[..., None]) + np.clip(eye_img * scl_tint, 0.0, 255.0) * scl_w[..., None]

            # Crisp deep jet-black pupil core with gentle center gradient (ensures eye_material's `< p3` finds exact center!)
            pupil_core = np.clip((0.30 - rn) / 0.05, 0.0, 1.0)[..., None]
            pupil_grad = (2.0 + 10.0 * np.clip(rn / 0.30, 0.0, 1.0) ** 2)[..., None]
            eye_img = eye_img * (1.0 - 0.92 * pupil_core) + pupil_grad * (0.92 * pupil_core)
    else:
        eye_img = np.full((S, S, 3), [210.0, 202.0, 194.0], dtype=np.float32)

    # Save RGBA (alpha=255 opaque) so eye_material.py --depth works out of the box!
    rgba = np.concatenate([np.clip(np.round(eye_img), 0, 255).astype(np.uint8), np.full((S, S, 1), 255, dtype=np.uint8)], axis=-1)
    Image.fromarray(rgba, 'RGBA').save(os.path.join(out_dir, 'eye.png'))

    # 2 & 3. Physically accurate 3D-geometry-driven PBR Teeth, Gums & Tongue (albedo + ORM with interdental & oral AO!)
    _bake_oral_textures(out_dir)

    # 4. Eyelashes (512x512 RGBA): clean dark espresso root-hugging lash line (zero crusty pale-brown fringe!)
    ly, lx = np.mgrid[:512, :512]
    u_l = lx / 512.0
    v_l = 1.0 - ly / 512.0
    strand = np.clip((np.sin(u_l * 2.0 * np.pi * 125.0 + 0.35 * np.sin(u_l * 31.0)) - 0.52) / 0.36, 0.0, 1.0)
    taper = np.clip((0.68 - v_l) * 2.2, 0.0, 1.0) * np.clip(v_l * 6.0, 0.0, 1.0)
    alpha = np.clip(strand * taper * 205.0, 0, 255).astype(np.uint8)
    lash = np.zeros((512, 512, 4), dtype=np.uint8)
    lash[..., :3] = [20, 16, 14]
    lash[..., 3] = alpha
    Image.fromarray(lash).save(os.path.join(out_dir, 'lashes.png'))


def run_cycles_bake(argv):
    import bpy

    def opt(name, default=None):
        if name not in argv:
            return default
        i = argv.index(name)
        v = argv[i + 1]
        del argv[i:i + 2]
        return v

    ict_dir = opt('--ict-dir', ict_io.ICT_DEFAULT_DIR)
    fit_dir, full_glb, bald_glb, out_dir = argv[:4]
    os.makedirs(out_dir, exist_ok=True)

    ict = ict_io.load_ict_mesh(ict_dir)
    fit = np.load(os.path.join(fit_dir, 'ict_fitted.npz'))
    xf = json.load(open(os.path.join(fit_dir, 'xform.json')))
    V_m = fit['verts_m'].astype(np.float64)

    s_cm = float(xf['tripo_full_scale_to_cm'])
    t_eye = np.array(xf['tripo_full_eye_mid'], dtype=np.float64)
    i_eye = np.array(xf['ict_eye_mid'], dtype=np.float64)
    bs = float(xf['bald_to_full_s'])
    bR = np.array(xf['bald_to_full_R'], dtype=np.float64)
    bt = np.array(xf['bald_to_full_t'], dtype=np.float64)

    def xf_full(V_raw):
        return (V_raw - t_eye) * s_cm + i_eye

    def xf_bald(V_raw):
        v0 = (V_raw - t_eye) * s_cm + i_eye
        return bs * (v0 @ bR.T) + bt

    bpy.ops.wm.read_factory_settings(use_empty=True)
    tmp_dir = tempfile.mkdtemp(prefix='ict_bake_')

    dst_ob = _build_ict_skin_obj(ict, V_m, 'ict_skin')
    full_ob = _load_tripo_glb_as_blender_obj(full_glb, 'tripo_full', xf_full, tmp_dir)
    bald_ob = _load_tripo_glb_as_blender_obj(bald_glb, 'tripo_bald', xf_bald, tmp_dir)

    W, H = 4096, 2048
    p_full_col = os.path.join(out_dir, 'bake_full_albedo.png')
    p_bald_col = os.path.join(out_dir, 'bake_bald_albedo.png')
    p_full_nrm = os.path.join(out_dir, 'bake_full_normal.png')
    p_bald_nrm = os.path.join(out_dir, 'bake_bald_normal.png')

    # 11 mm cage clears Tripo 3.5's goatee/mustache protrusion cleanly (zero black chin misses!),
    # while lip-slit & eyelid micro-cleanup in run_compose keeps inner borders spotless.
    bald_ob.hide_render = True
    _cycles_bake(full_ob, dst_ob, 'DIFFUSE', W, H, p_full_col, cage_extrusion=0.011, margin=16, is_normal=False)
    _cycles_bake(full_ob, dst_ob, 'NORMAL',  W, H, p_full_nrm, cage_extrusion=0.011, margin=16, is_normal=True)

    full_ob.hide_render = True
    bald_ob.hide_render = False
    _cycles_bake(bald_ob, dst_ob, 'DIFFUSE', W, H, p_bald_col, cage_extrusion=0.008, margin=16, is_normal=False)
    _cycles_bake(bald_ob, dst_ob, 'NORMAL',  W, H, p_bald_nrm, cage_extrusion=0.008, margin=16, is_normal=True)
    print(f'CYCLES_BAKE DONE -> {out_dir}', flush=True)


def run_compose(argv):
    from PIL import Image
    from scipy import ndimage

    def opt(name, default=None):
        if name not in argv:
            return default
        i = argv.index(name)
        v = argv[i + 1]
        del argv[i:i + 2]
        return v

    body_tex = opt('--body-tex', os.path.join(base_cache(), 'textures', 'HUM_BODY_NAKED_V8_C0.dds'))
    wrinkle_age = float(opt('--wrinkle-age', '1.0'))
    eye_style = str(opt('--eye-style', 'auto'))
    fit_dir, out_dir = argv[:2]
    W, H = 4096, 2048
    p_full_col = os.path.join(out_dir, 'bake_full_albedo.png')
    p_bald_col = os.path.join(out_dir, 'bake_bald_albedo.png')
    p_full_nrm = os.path.join(out_dir, 'bake_full_normal.png')
    p_bald_nrm = os.path.join(out_dir, 'bake_bald_normal.png')

    # Compose final game-ready skin_game.png, skin_normal.png (DXT5 XY in A/G), skin_orm.png!
    c_full = np.asarray(Image.open(p_full_col).convert('RGB'), dtype=np.float32)
    c_bald = np.asarray(Image.open(p_bald_col).convert('RGB'), dtype=np.float32)
    n_full = np.asarray(Image.open(p_full_nrm).convert('RGB'), dtype=np.float32) / 255.0 * 2.0 - 1.0
    n_bald = np.asarray(Image.open(p_bald_nrm).convert('RGB'), dtype=np.float32) / 255.0 * 2.0 - 1.0
    # Blender Cycles bakes tangent normals in OpenGL convention (+Y = up in image = +v_blender),
    # whereas OpenGothic mappedNormal() (main_gbuffer.frag), skin_material.py, ict_wrinkles.py,
    # and det_gy (-dH/dy_image) use Vulkan/DirectX UV convention (+Y = down in image = +v_vulkan).
    # Flip Y here so concave forehead wrinkles, brow furrows, eye bags and nasolabial folds shade
    # right-side up instead of lighting as inverted raised ridges under angled sun & sky!
    n_full[..., 1] = -n_full[..., 1]
    n_bald[..., 1] = -n_bald[..., 1]

    # Left half [0:2048] is M_Face (clean Tripo full face + clean Tripo bald on ears/far hairline edges!)
    # Right half [2048:4096] is M_BackHead (clean Tripo bald cranium + back neck!)
    skin = c_full.copy()
    nrm = n_full.copy()

    # Right half (M_BackHead) uses bald (hair-free cranium & back neck!)
    skin[:, 2048:] = c_bald[:, 2048:]
    nrm[:, 2048:] = n_bald[:, 2048:]

    # Ears, temples & forehead hairline edge use matched Tripo bald so dark sculpted hair on `full` NEVER
    # leaves vertical dark smudges on bare temples outside the 3D Hair Curves hairline!
    xx_f = np.arange(2048, dtype=np.float32) / 2048.0
    yy_f = np.arange(H, dtype=np.float32) / H
    ear_u = np.clip((0.185 - xx_f) / 0.045, 0.0, 1.0) + np.clip((xx_f - 0.815) / 0.045, 0.0, 1.0)
    ear_v = np.clip((0.68 - yy_f) / 0.08, 0.0, 1.0)
    ear_w = np.clip(ear_u[None, :] * ear_v[:, None], 0.0, 1.0)
    # Top 9% of M_Face UV (y < 0.095*H, strictly above forehead hairline / well above eyebrows at y~0.20)
    top_w = np.clip((0.095 - yy_f) / 0.045, 0.0, 1.0)[:, None]
    blend_bald = np.maximum(ear_w, top_w)[..., None]

    # Match bald brightness/hue to full's adjacent cheek skin (u~0.25..0.38, y~0.35..0.55)
    cheek_f = c_full[720:1120, 520:760].mean((0, 1))
    cheek_b = c_bald[720:1120, 520:760].mean((0, 1))
    bald_matched = np.clip(c_bald * (cheek_f / np.maximum(cheek_b, 1.0))[None, None], 0.0, 255.0)
    # Detect painted hair on outer temples/upper forehead (u < 0.29 or u > 0.71 or y < 0.20, keeping brows intact!)
    # where `full` is darker than `bald_matched`, and replace cleanly with bare `bald_matched` skin!
    lum_f_m = c_full[:, :2048] @ np.array([0.2126, 0.7152, 0.0722], dtype=np.float32)
    lum_b_m = bald_matched[:, :2048] @ np.array([0.2126, 0.7152, 0.0722], dtype=np.float32)
    temple_zone = (
        ((xx_f[None, :] < 0.285) | (xx_f[None, :] > 0.715)) & (yy_f[:, None] < 0.52)
    ) | (yy_f[:, None] < 0.17)
    dark_hair_on_skin = temple_zone & ((lum_b_m - lum_f_m) > 12.0)
    temple_hair_w = ndimage.gaussian_filter(
        ndimage.binary_dilation(dark_hair_on_skin, iterations=5).astype(np.float32), 4.0
    )[..., None]
    blend_bald = np.maximum(blend_bald, np.clip(temple_hair_w, 0.0, 1.0))

    skin[:, :2048] = skin[:, :2048] * (1.0 - blend_bald) + bald_matched[:, :2048] * blend_bald
    skin[:, 2048:] = bald_matched[:, 2048:]
    # Combine hairless `n_bald` (on hair/mustache/brows/temples/ears/backhead -> ZERO clay hair lumps!) with
    # `n_full` on clean bare facial skin (cheeks, nasolabial folds, nose, forehead, chin) where Tripo FULL
    # preserves Concept's 65% deeper sculpted nasolabial folds, cheekbones, and chin cleft!
    hair_on_full = ((lum_b_m - lum_f_m) > 12.0) | (lum_f_m < 62.0)
    hair_nrm_mask = ndimage.gaussian_filter(
        ndimage.binary_dilation(hair_on_full, iterations=12).astype(np.float32), 8.0
    )
    bare_face_nrm_w = np.clip(
        (1.0 - np.clip(hair_nrm_mask, 0.0, 1.0))
        * (1.0 - blend_bald[..., 0])
        * np.clip((xx_f[None, :] - 0.24) / 0.06, 0.0, 1.0)
        * np.clip((0.76 - xx_f[None, :]) / 0.06, 0.0, 1.0)
        * np.clip((yy_f[:, None] - 0.14) / 0.05, 0.0, 1.0)
        * np.clip((0.76 - yy_f[:, None]) / 0.08, 0.0, 1.0),
        0.0, 1.0,
    )[..., None]
    nrm = n_bald.copy()
    nrm[:, :2048] = n_bald[:, :2048] * (1.0 - bare_face_nrm_w) + n_full[:, :2048] * bare_face_nrm_w

    # Project original 2D Concept portrait directly onto frontal M_Face UV (1:1 likeness of brows, eyelids,
    # caruncle, nose, lips, pores & 3-day stubble!) with seamless delighting into Tripo 3.5 on temples/ears/neck!
    ict_for_sock = ict_io.load_ict_mesh(opt('--ict-dir', ict_io.ICT_DEFAULT_DIR))
    xf_p = os.path.join(fit_dir, 'xform.json')
    xf = json.load(open(xf_p)) if os.path.exists(xf_p) else {}
    skin_proj, edge_corr = _project_concept_front_to_uv(skin[:, :2048], fit_dir, ict_for_sock, xf)
    has_concept_proj = edge_corr is not None
    if has_concept_proj:
        skin[:, :2048] = skin_proj
        skin[:, 2048:] = np.clip(skin[:, 2048:] * edge_corr[None, None], 0.0, 255.0)

    # Remove any white/grey linen shirt collar baked on lower M_BackHead (low chromaticity r - b < 24 below y=0.58*H)
    bh_sub = skin[:, 2048:]
    neck_ref = np.median(bh_sub[900:1300, 700:1350].reshape(-1, 3), axis=0)
    shirt_m = ((bh_sub[..., 0] - bh_sub[..., 2]) < 24.0) & (yy_f[:, None] > 0.52)
    shirt_m = ndimage.binary_dilation(shirt_m, iterations=5)
    shirt_w = ndimage.gaussian_filter(shirt_m.astype(np.float32), 6.0)[..., None]
    skin[:, 2048:] = bh_sub * (1.0 - shirt_w) + neck_ref[None, None] * shirt_w
    nrm[:, 2048:] = nrm[:, 2048:] * (1.0 - shirt_w) + np.array([0.0, 0.0, 1.0])[None, None] * shirt_w

    # Clean any stray Tripo painted iris/sclera bleed on the inner eyelid margin (y in 490..660, x in 520..1520)
    lid_patch = skin[490:660, 520:1520]
    cool_eye = (lid_patch[..., 2] > lid_patch[..., 0] * 0.84) | (lid_patch[..., 1] > lid_patch[..., 0] * 0.90)
    if cool_eye.any():
        cool_w = ndimage.gaussian_filter(ndimage.binary_dilation(cool_eye, iterations=3).astype(np.float32), 2.5)[..., None]
        lid_skin = np.median(lid_patch[~cool_eye], axis=0) if (~cool_eye).any() else cheek_f
        skin[490:660, 520:1520] = lid_patch * (1.0 - cool_w) + lid_skin[None, None] * cool_w

    # Clean any dark mustache/cavity overshoot right along the inner lip vermilion seam (Tripo-only;
    # when Concept A's real photo lips are projected, keep their genuine photorealistic vermilion & lip line!)
    lip_patch = skin[1070:1235, 780:1268]
    ly, lx = np.mgrid[:lip_patch.shape[0], :lip_patch.shape[1]]
    lip_oval = (((lx - lip_patch.shape[1] * 0.5) / 205.0) ** 2 + ((ly - lip_patch.shape[0] * 0.5) / 68.0) ** 2) < 1.0
    if not has_concept_proj:
        lip_lum = lip_patch @ np.array([0.2126, 0.7152, 0.0722])
        bad_lip = ((lip_lum < 98.0) | ((lip_patch[..., 0] - lip_patch[..., 2]) < 24.0)) & lip_oval
        if bad_lip.any() and (~bad_lip & lip_oval).any():
            lip_ref = np.median(lip_patch[~bad_lip & lip_oval], axis=0)
            lip_w = ndimage.gaussian_filter(ndimage.binary_dilation(bad_lip, iterations=2).astype(np.float32), 2.5)[..., None]
            skin[1070:1235, 780:1268] = lip_patch * (1.0 - lip_w) + lip_ref[None, None] * lip_w
            nrm[1070:1235, 780:1268] = nrm[1070:1235, 780:1268] * (1.0 - lip_w) + np.array([0.0, 0.0, 1.0])[None, None] * lip_w

    # Fill any tiny black missed-ray holes inside M_Face (lum < 10): inside dark mustache/beard zones,
    # inpaint from nearest valid neighboring face pixels so Cycles misses NEVER punch tan skin spots into dark hair!
    face_sub = skin[:, :2048]
    missed_f = (face_sub.max(axis=-1) < 10.0) & (c_bald[:, :2048].max(axis=-1) > 20.0)
    if missed_f.any():
        _, nn_idx = ndimage.distance_transform_edt(missed_f, return_indices=True)
        inpaint_f = face_sub[nn_idx[0], nn_idx[1]]
        inpaint_lum = inpaint_f @ np.array([0.2126, 0.7152, 0.0722], dtype=np.float32)
        fill_src = np.where((inpaint_lum < 70.0)[..., None], inpaint_f, bald_matched[:, :2048])
        mw = ndimage.gaussian_filter(ndimage.binary_dilation(missed_f, iterations=3).astype(np.float32), 2.0)[..., None]
        skin[:, :2048] = face_sub * (1.0 - mw) + fill_src * mw

    # Paint ONLY exact ICT mouth_socket & eye_socket UV polygons dark (never touch outer M_BackHead scalp!)
    uv_s = ict_for_sock['uvs']
    ms_a, ms_b = ict_io.PARTS['mouth_socket']
    es_a, es_b = ict_io.PARTS['eye_socket_l'][0], ict_io.PARTS['eye_socket_r'][1]
    for pi, pm in enumerate(ict_for_sock['poly_mats']):
        if pm != 'M_BackHead':
            continue
        pv = ict_for_sock['polys_v'][pi]
        if all(ms_a <= v < ms_b for v in pv):
            col_s = np.array([50.0, 24.0, 24.0], dtype=np.float32)
        elif all(es_a <= v < es_b for v in pv):
            col_s = np.array([58.0, 40.0, 36.0], dtype=np.float32)
        else:
            continue
        pts_uv = np.array([uv_s[ti] for ti in ict_for_sock['polys_uv'][pi]])
        xs = np.clip(np.round(pts_uv[:, 0] * 0.5 * (W - 1)).astype(int), 0, W - 1)
        ys = np.clip(np.round((1.0 - pts_uv[:, 1]) * (H - 1)).astype(int), 0, H - 1)
        skin[max(0, int(ys.min()) - 2):min(H, int(ys.max()) + 3), max(0, int(xs.min()) - 2):min(W, int(xs.max()) + 3)] = col_s
        nrm[max(0, int(ys.min()) - 2):min(H, int(ys.max()) + 3), max(0, int(xs.min()) - 2):min(W, int(xs.max()) + 3)] = np.array([0.0, 0.0, 1.0], dtype=np.float32)

    # Preserve authentic Concept skin tone without artificial brightening when Concept projection is active
    if has_concept_proj:
        skin = np.clip(skin * np.array([1.00, 1.00, 0.98], dtype=np.float32)[None, None], 0.0, 255.0)
    else:
        skin = np.clip(skin * np.array([1.13, 1.05, 0.90], dtype=np.float32)[None, None], 0.0, 255.0)

    # Subtle healthy lip vitality ONLY when falling back to Tripo without Concept photo projection
    # (Concept portraits already carry authentic weathered lip color; extra rose tint washes out tan/dark lips!)
    if not has_concept_proj:
        lip_v = skin[1070:1235, 780:1268]
        lip_mask = ndimage.gaussian_filter(lip_oval.astype(np.float32), 6.0)[..., None]
        skin[1070:1235, 780:1268] = np.clip(
            lip_v * (1.0 - 0.16 * lip_mask) + (lip_v * np.array([1.08, 0.96, 0.95], dtype=np.float32)[None, None]) * (0.16 * lip_mask),
            0.0, 255.0,
        )

    # Subtle natural eyebrow undertone ONLY when falling back to Tripo without Concept photo projection
    if not has_concept_proj:
        brow_p = skin[340:510, 460:1580]
        brow_lum = brow_p @ np.array([0.2126, 0.7152, 0.0722])
        forehead_ref = float(np.median(skin[220:320, 700:1350] @ np.array([0.2126, 0.7152, 0.0722])))
        is_brow = np.clip((forehead_ref * 0.92 - brow_lum) / max(forehead_ref * 0.25, 10.0), 0.0, 1.0)
        is_brow = ndimage.gaussian_filter(is_brow, 1.5)[..., None]
        skin[340:510, 460:1580] = brow_p * (1.0 - 0.14 * is_brow) + (brow_p * np.array([0.74, 0.70, 0.64])[None, None]) * (0.14 * is_brow)

    # Neck-rim blend ONLY at the lower neck band of M_Face & M_BackHead (seamless join to HUM_BODY_HERO / HUM_BODY_NAKED!)
    # Pass --body-tex none for high-collared/robed NPCs (e.g. Xardas) to preserve natural aged neck skin & tendons!
    if body_tex and body_tex.lower() != 'none':
        if os.path.exists(body_tex):
            b_im = np.asarray(Image.open(body_tex).convert('RGB'), dtype=np.float32)
            sk_b = (
                (b_im[..., 0] > 105)
                & (b_im[..., 0] - b_im[..., 2] > 40)
                & (b_im[..., 1] > 0.55 * b_im[..., 0])
                & (b_im[..., 1] < 0.85 * b_im[..., 0])
            )
            body_rgb = np.median(b_im[sk_b], axis=0) if sk_b.any() else np.array([150.0, 108.0, 82.0], dtype=np.float32)
        else:
            body_rgb = np.array([150.0, 108.0, 82.0], dtype=np.float32)

        # Lower neck band (y > 0.72 -> 0.94) smoothly matches the active body's neck skin tone
        rim_w = np.clip((yy_f - 0.72) / 0.22, 0.0, 1.0)[:, None, None]
        skin = skin * (1.0 - 0.92 * rim_w) + body_rgb[None, None] * (0.92 * rim_w)

    # AAA Skin Sculpted Normal & Wrinkle Preservation:
    # Use a wide macro-tilt high-pass (sigma=64, 0.25) so broad 15-40 px anatomical folds (nasolabial folds,
    # cheek overhang, brow ridge, mentolabial chin sulcus & chin cleft) survive at full 3D depth!
    # First sanitize exploded Cycles inner-lip-seam normals (watertight Tripo closed-mouth rays hit the opposite
    # lip and spike |nx,ny| -> 0.8..1.0 across ICT's rolled inner lip vermilion at x=[795..1253], y=[1055..1260]!).
    ny_g, nx_g = np.mgrid[:H, :2048]
    lip_seam_ell = np.exp(-(((nx_g - 1024.0) / 210.0) ** 2 + ((ny_g - 1157.0) / 82.0) ** 2) ** 1.4).astype(np.float32)
    lip_inner_core = np.exp(-(((nx_g - 1024.0) / 185.0) ** 2 + ((ny_g - 1157.0) / 56.0) ** 2) ** 1.6).astype(np.float32)
    nx_raw = nrm[..., 0].copy()
    ny_raw = nrm[..., 1].copy()
    # Clamp & smoothly suppress grazing Cycles normal explosions strictly inside the closed-lip fold,
    # keeping subtle natural vertical lip micro-striae!
    lip_spike = np.clip((np.hypot(nx_raw[:, :2048], ny_raw[:, :2048]) - 0.28) / 0.24, 0.0, 1.0)
    lip_clean_w = np.clip(np.maximum(lip_inner_core * 0.88, lip_seam_ell * lip_spike), 0.0, 0.94)
    nx_raw[:, :2048] *= (1.0 - lip_clean_w)
    ny_raw[:, :2048] *= (1.0 - lip_clean_w)

    nx_lo = ndimage.gaussian_filter(nx_raw, sigma=64.0)
    ny_lo = ndimage.gaussian_filter(ny_raw, sigma=64.0)
    # Lightly denoise Tripo's raw mesh triangle facet edges (sigma=1.0) while preserving real folds
    nx_hp = ndimage.gaussian_filter(nx_raw - 0.25 * nx_lo, sigma=1.0)
    ny_hp = ndimage.gaussian_filter(ny_raw - 0.25 * ny_lo, sigma=1.0)

    age_gain = float(np.clip(0.86 * wrinkle_age, 0.65, 1.22))
    nrm_gain = np.full((H, W), age_gain, dtype=np.float32)
    # Keep lower neck & backhead gently softer while keeping the full face & nasolabial folds sharp
    neck_soft = np.clip((yy_f - 0.72) / 0.16, 0.0, 1.0)
    nrm_gain[:, :2048] = age_gain * (1.0 - 0.55 * neck_soft[:, None])
    nrm_gain[:, 2048:] = 0.38
    # Smooth ONLY tight inner eyelid slits & nostril pinholes (keep under-eye bags, crow's feet, nasolabial folds crisp!)
    lid_sm = np.maximum(
        np.exp(-((nx_g - 712.0) / 108.0) ** 2 - ((ny_g - 592.0) / 42.0) ** 2),
        np.exp(-((nx_g - 1336.0) / 108.0) ** 2 - ((ny_g - 592.0) / 42.0) ** 2),
    ).astype(np.float32)

    rng = np.random.default_rng(1)
    pore_scale = float(np.clip(wrinkle_age, 0.85, 1.35))

    # 1. Hair-masked multi-scale skin wrinkle & grain heightfield extracted directly from the 2K face albedo
    #    (preserves Concept A's true forehead creases, glabella frown lines, crow's feet, under-eye folds & pores
    #    in 3D tangent normal space so lighting & grazing angles catch real skin micro-relief instead of flat paint!)
    face_lum = (skin[:, :2048] @ np.array([0.2126, 0.7152, 0.0722], dtype=np.float32)).astype(np.float32)
    face_lum_lo = np.maximum(ndimage.gaussian_filter(face_lum, 28.0), 25.0)
    face_rel = (face_lum / face_lum_lo) - 1.0
    # Strict hair/beard/eyebrow exclusion: only bare skin pixels with luminance near local skin tone
    skin_detail_gate = (
        bare_face_nrm_w[..., 0]
        * (1.0 - lid_sm)
        * (1.0 - lip_seam_ell)
        * np.clip((face_rel + 0.26) / 0.14, 0.0, 1.0)
        * np.clip((0.76 - yy_f[:, None]) / 0.10, 0.0, 1.0)
    ).astype(np.float32)
    h_wrinkle_c = np.clip(
        ndimage.gaussian_filter(face_rel, 1.4) - ndimage.gaussian_filter(face_rel, 8.5),
        -0.14, 0.12,
    ) * skin_detail_gate
    h_grain_c = np.clip(
        ndimage.gaussian_filter(face_rel, 0.7) - ndimage.gaussian_filter(face_rel, 2.3),
        -0.08, 0.08,
    ) * skin_detail_gate

    # 2. Anatomically-zoned conservative cellular pore dimple heightfield (true inward pores + smooth ridges!)
    z_fine = rng.standard_normal((H, 2048)).astype(np.float32)
    z_med = rng.standard_normal((H, 2048)).astype(np.float32)
    hf_pore = ndimage.gaussian_filter(z_fine, 1.2) - ndimage.gaussian_filter(z_fine, 2.6)
    hm_pore = ndimage.gaussian_filter(z_med, 2.5) - ndimage.gaussian_filter(z_med, 5.2)
    # Asymmetric concave dimples (pores dip inward; ridges stay smooth)
    h_pore_cell = (
        -np.power(np.clip(-hf_pore, 0.0, 2.6), 1.35) * 0.55
        + hm_pore * 0.28
    ).astype(np.float32)
    # Anatomical pore strength in ICT canonical M_Face UV (2048x2048): stronger on nose & medial cheeks
    nose_tzone = np.exp(-((nx_g - 1024.0) / 145.0) ** 2 - ((ny_g - 804.0) / 190.0) ** 2)
    cheek_med = np.maximum(
        np.exp(-((nx_g - 790.0) / 170.0) ** 2 - ((ny_g - 865.0) / 160.0) ** 2),
        np.exp(-((nx_g - 1258.0) / 170.0) ** 2 - ((ny_g - 865.0) / 160.0) ** 2),
    )
    under_eye = np.maximum(
        np.exp(-((nx_g - 712.0) / 150.0) ** 2 - ((ny_g - 650.0) / 70.0) ** 2),
        np.exp(-((nx_g - 1336.0) / 150.0) ** 2 - ((ny_g - 650.0) / 70.0) ** 2),
    )
    pore_zone = (
        (0.75 + 0.65 * nose_tzone + 0.45 * cheek_med)
        * (1.0 - 0.55 * under_eye)
        * (1.0 - lid_sm)
        * (1.0 - lip_seam_ell)
        * np.clip((0.78 - yy_f[:, None]) / 0.12, 0.0, 1.0)
    ).astype(np.float32)

    # Combine physical micro-heightfields and take analytical gradient (-dH/dx, -dH/dy)
    # Keep wrinkle & grain slopes natural (6-14 deg organic rounded folds, never 27 deg razor shelves that
    # catch bright white specular lines along forehead creases under angled sun or zenith sky!).
    concept_boost = 1.0 if has_concept_proj else 0.65
    h_face_detail = (
        h_wrinkle_c * (1.15 * concept_boost)
        + h_grain_c * (0.75 * concept_boost)
        + h_pore_cell * (0.115 * pore_zone)
    ) * pore_scale
    det_gx = -ndimage.gaussian_filter(h_face_detail, 1.0, order=[0, 1])
    det_gy = -ndimage.gaussian_filter(h_face_detail, 1.0, order=[1, 0])
    # Subtle vertical lip micro-striae strictly on lip vermilion
    lip_h = ndimage.gaussian_filter(rng.standard_normal((H, 2048)).astype(np.float32), (9.0, 1.5)) * 0.055 * lip_seam_ell
    det_gx = det_gx + (-ndimage.gaussian_filter(lip_h, 0.85, order=[0, 1]))
    det_nx = np.clip(det_gx, -0.24, 0.24)
    det_ny = np.clip(det_gy, -0.24, 0.24)
    det_nz = np.sqrt(np.maximum(1.0 - det_nx * det_nx - det_ny * det_ny, 0.15))

    # Backhead soft skin grain (low frequency, no harsh noise)
    bh_h = ndimage.gaussian_filter(rng.standard_normal((H, 2048)).astype(np.float32), 2.0) * 0.045
    bh_nx = np.clip(-ndimage.gaussian_filter(bh_h, 0.8, order=[0, 1]), -0.20, 0.20)
    bh_ny = np.clip(-ndimage.gaussian_filter(bh_h, 0.8, order=[1, 0]), -0.20, 0.20)

    # Reoriented Normal Mapping (RNM) blend: rotates micro-pores & fine Concept wrinkles onto macro Tripo relief!
    # Soft-compress extreme sculpted clay ledges (>28 deg) with smooth tanh knee so forehead/brow creases
    # read as supple organic skin folds instead of sharp polygonal shelves while keeping 0-18 deg relief 1:1.
    bx_raw = nx_hp * nrm_gain
    by_raw = ny_hp * nrm_gain
    b_mag = np.sqrt(bx_raw * bx_raw + by_raw * by_raw)
    b_cap = 0.48
    b_scale = np.where(b_mag > 1e-6, (b_cap * np.tanh(b_mag / b_cap)) / np.maximum(b_mag, 1e-6), 1.0)
    bx = np.clip(bx_raw * b_scale, -0.52, 0.52)
    by = np.clip(by_raw * b_scale, -0.52, 0.52)
    bz = np.sqrt(np.maximum(1.0 - bx * bx - by * by, 0.04))

    dnx_full = np.concatenate([det_nx, bh_nx], axis=1)
    dny_full = np.concatenate([det_ny, bh_ny], axis=1)
    dnz_full = np.concatenate([det_nz, np.sqrt(np.maximum(1.0 - bh_nx * bh_nx - bh_ny * bh_ny, 0.1))], axis=1)

    tx, ty, tz = bx, by, bz + 1.0
    ux, uy, uz = -dnx_full, -dny_full, dnz_full
    tdotu = tx * ux + ty * uy + tz * uz
    rx = tx * tdotu - ux * tz
    ry = ty * tdotu - uy * tz
    rz = tz * tdotu - uz * tz
    rlen = np.maximum(np.sqrt(rx * rx + ry * ry + rz * rz), 1e-6)
    nx = np.clip(rx / rlen, -0.95, 0.95)
    ny = np.clip(ry / rlen, -0.95, 0.95)
    nx[:, :2048] *= (1.0 - 0.82 * lid_sm)
    ny[:, :2048] *= (1.0 - 0.82 * lid_sm)

    # Fine pore & Concept wrinkle cavity map for 2K skin_orm.png (AO + micro-roughness breakup!)
    detail_cav = np.clip(
        np.clip(-h_wrinkle_c * 5.2, 0.0, 1.0) * 0.72
        + np.clip(-h_grain_c * 6.5, 0.0, 1.0) * 0.28
        + np.clip(-h_pore_cell * 0.75 * pore_zone, 0.0, 1.0) * 0.38,
        0.0, 1.0,
    ).astype(np.float32)

    # Geometric crease/wrinkle cavity map from normal divergence (d(nx)/dx + d(ny)/dy):
    # Combine fine creases (sigma=1.6) + broader anatomical folds like nasolabial & mentolabial creases (sigma=4.2),
    # strictly excluding eyelid slits AND inner lip seam so lips stay clean while nasolabial folds read deeply!
    dnx_f = ndimage.gaussian_filter(nx_hp[:, :2048], 1.6, order=[0, 1])
    dny_f = ndimage.gaussian_filter(ny_hp[:, :2048], 1.6, order=[1, 0])
    dnx_b = ndimage.gaussian_filter(nx_hp[:, :2048], 4.2, order=[0, 1])
    dny_b = ndimage.gaussian_filter(ny_hp[:, :2048], 4.2, order=[1, 0])
    div_face = ndimage.gaussian_filter(np.clip(dnx_f + dny_f, 0.0, 0.5), 1.8) + 1.45 * ndimage.gaussian_filter(np.clip(dnx_b + dny_b, 0.0, 0.35), 2.5)
    # Keep cavity strictly inside facial skin (exclude outer ear/neck border, eyelid slits, and inner lip vermilion!)
    cav_gate = (
        np.clip((xx_f[None, :] - 0.16) / 0.06, 0.0, 1.0)
        * np.clip((0.84 - xx_f[None, :]) / 0.06, 0.0, 1.0)
        * np.clip((yy_f[:, None] - 0.08) / 0.05, 0.0, 1.0)
        * np.clip((0.76 - yy_f[:, None]) / 0.08, 0.0, 1.0)
        * (1.0 - lid_sm)
        * (1.0 - lip_seam_ell)
    )
    crease_cav = np.clip((div_face - 0.012) / 0.065, 0.0, 1.0) * cav_gate
    # Keep albedo cavity ultra-subtle (0.025) so forehead wrinkles read as sculpted 3D skin relief, NEVER dark pencil scratches!
    cav_albedo_w = float(np.clip(0.025 * wrinkle_age, 0.0, 0.05))
    skin[:, :2048] *= (1.0 - cav_albedo_w * crease_cav[..., None])

    # Also clean any bright specular/missed-ray speck on the lower-jaw beard border (e.g. bright dot on chin corner)
    jaw_p = skin[1240:1520, 460:1580]
    jaw_med = ndimage.median_filter(jaw_p, size=(7, 7, 1))
    bright_speck = (jaw_p.mean(axis=-1) - jaw_med.mean(axis=-1)) > 24.0
    if bright_speck.any():
        sw_m = ndimage.gaussian_filter(ndimage.binary_dilation(bright_speck, iterations=2).astype(np.float32), 2.0)[..., None]
        skin[1240:1520, 460:1580] = jaw_p * (1.0 - sw_m) + jaw_med * sw_m
    # OpenGothic DXT5 normal format: G=Y (also R,B=Y), A=X (clamped <= 254 so texpack uses DXT5!)
    xb = np.clip(np.round((nx * 0.5 + 0.5) * 255.0), 0, 254).astype(np.uint8)
    yb = np.clip(np.round((ny * 0.5 + 0.5) * 255.0), 0, 255).astype(np.uint8)
    Image.fromarray(np.dstack([yb, yb, yb, xb])).save(os.path.join(out_dir, 'skin_normal.png'))

    # Deep inner nostril cavity occlusion in ICT canonical M_Face UV: Tripo 3.5 is watertight (no deep nasal
    # cavities), so Cycles bakes bright cheek/nose-base skin onto ICT's upward-facing nostril floor vertices
    # (exact ICT neutral cavity UVs: L=(938.5, 908.0), R=(1109.5, 908.0), rx~26px, ry~19px). Darken the deep
    # cavity albedo AND bake cavity AO/matte roughness into skin_orm.png so nostrils never glow inside!
    nos_cav_f = np.maximum(
        np.exp(-(((nx_g - 938.5) / 31.0) ** 2 + ((ny_g - 908.0) / 23.0) ** 2) ** 1.3),
        np.exp(-(((nx_g - 1109.5) / 31.0) ** 2 + ((ny_g - 908.0) / 23.0) ** 2) ** 1.3),
    ).astype(np.float32)
    skin[:, :2048] *= (1.0 - 0.92 * nos_cav_f[..., None])

    # Save skin_game.png (clean 4K delighted Tripo 3.5 face + matched ears/backhead!)
    Image.fromarray(np.clip(np.round(skin), 0, 255).astype(np.uint8)).save(os.path.join(out_dir, 'skin_game.png'))

    # Save high-res skin_orm.png (2048x1024 -> 1024x1024 face: R=cavity AO, G=micro-broken skin roughness!)
    oh, ow = 1024, 2048
    os_f = oh / 512.0  # 2.0x relative to legacy 512x512 canonical face coords
    rough = np.full((oh, ow), 0.66, dtype=np.float32)
    gy, gx = np.mgrid[:oh, :ow]
    # Exact ICT M_Face UV coordinates scaled to 1024x1024 left half:
    # forehead (256,120), eyes (178/334,148), nose_tip (256,201), actual ICT lips (256,289.2)!
    rough -= 0.07 * np.exp(-((gx - 256.0 * os_f) / (36.0 * os_f)) ** 2 - ((gy - 201.0 * os_f) / (46.0 * os_f)) ** 2)   # gentle nose T-zone sheen
    rough -= 0.02 * np.exp(-((gx - 256.0 * os_f) / (88.0 * os_f)) ** 2 - ((gy - 120.0 * os_f) / (36.0 * os_f)) ** 2)   # calm velvety forehead (no grazing glare!)
    rough -= 0.08 * np.exp(-((gx - 256.0 * os_f) / (46.0 * os_f)) ** 2 - ((gy - 289.2 * os_f) / (16.0 * os_f)) ** 2)   # weathered satin lips
    # Moist tear-line / waterline & caruncle sheen around both eyelid openings
    rough -= 0.28 * np.exp(-((gx - 178.0 * os_f) / (26.0 * os_f)) ** 2 - ((gy - 148.0 * os_f) / (11.0 * os_f)) ** 2)
    rough -= 0.28 * np.exp(-((gx - 334.0 * os_f) / (26.0 * os_f)) ** 2 - ((gy - 148.0 * os_f) / (11.0 * os_f)) ** 2)
    # Deep nostril cavity AO + matte interior
    nos_cav_orm = np.maximum(
        np.exp(-(((gx - 234.6 * os_f) / (7.8 * os_f)) ** 2 + ((gy - 227.0 * os_f) / (5.8 * os_f)) ** 2) ** 1.3),
        np.exp(-(((gx - 277.4 * os_f) / (7.8 * os_f)) ** 2 + ((gy - 227.0 * os_f) / (5.8 * os_f)) ** 2) ** 1.3),
    ).astype(np.float32)
    lip_seam_ao = np.exp(-(((gx - 256.0 * os_f) / (44.0 * os_f)) ** 2 + ((gy - 289.2 * os_f) / (3.8 * os_f)) ** 2) ** 1.3).astype(np.float32)
    # Downsample macro geometric crease cavity, fine pore/wrinkle cavity, and micro-normal slope variance (Toksvig AA!)
    cav_orm = np.zeros((oh, ow), dtype=np.float32)
    cav_orm[:, :oh] = np.asarray(
        Image.fromarray(np.clip(np.round(crease_cav * 255.0), 0, 255).astype(np.uint8)).resize((oh, oh), Image.BILINEAR),
        dtype=np.float32,
    ) / 255.0
    det_cav_orm = np.zeros((oh, ow), dtype=np.float32)
    det_cav_orm[:, :oh] = np.asarray(
        Image.fromarray(np.clip(np.round(detail_cav * 255.0), 0, 255).astype(np.uint8)).resize((oh, oh), Image.BILINEAR),
        dtype=np.float32,
    ) / 255.0
    # Baking-time Toksvig normal-variance Specular AA across the FINAL combined normal map (both sculpted
    # Tripo folds and fine Concept wrinkles/pores): steep wrinkle walls widen their specular lobe naturally!
    nx_face_lo = ndimage.gaussian_filter(nx[:, :2048], 3.0)
    ny_face_lo = ndimage.gaussian_filter(ny[:, :2048], 3.0)
    hf_nx = nx[:, :2048] - nx_face_lo
    hf_ny = ny[:, :2048] - ny_face_lo
    norm_var = np.clip((hf_nx * hf_nx + hf_ny * hf_ny) / (0.24 * 0.24), 0.0, 1.0)
    slope_orm = np.zeros((oh, ow), dtype=np.float32)
    slope_orm[:, :oh] = np.asarray(
        Image.fromarray(np.clip(np.round(norm_var * 255.0), 0, 255).astype(np.uint8)).resize((oh, oh), Image.BILINEAR),
        dtype=np.float32,
    ) / 255.0
    rough = np.sqrt(np.clip(rough * rough + 0.28 * slope_orm, 0.04, 0.90)) + 0.12 * det_cav_orm + 0.08 * cav_orm
    rough = np.maximum(rough, 0.94 * nos_cav_orm)
    # Backhead & neck rim matte (0.86)
    rough[:, oh:] = 0.86
    rough[int(0.86 * oh):, :] = 0.86
    cav_ao_str = float(np.clip(0.22 * wrinkle_age, 0.0, 0.30))
    det_ao_str = float(np.clip(0.18 * wrinkle_age, 0.0, 0.24))
    orm = np.zeros((oh, ow, 3), dtype=np.uint8)
    ao_val = (
        (1.0 - 0.90 * nos_cav_orm)
        * (1.0 - cav_ao_str * cav_orm)
        * (1.0 - det_ao_str * det_cav_orm)
        * (1.0 - 0.30 * lip_seam_ao)
    )
    orm[..., 0] = np.clip(np.round(255.0 * ao_val), 12, 255).astype(np.uint8)
    orm[..., 1] = np.clip(np.round(np.clip(rough, 0.22, 0.95) * 255.0), 0, 255).astype(np.uint8)
    Image.fromarray(orm).save(os.path.join(out_dir, 'skin_orm.png'))

    # Generate eye, teeth, tongue, lashes maps + canonical 4-zone dynamic facial wrinkle maps
    _generate_eye_and_mouth_textures(out_dir, fit_dir, eye_style=eye_style)
    import ict_wrinkles
    ict_wrinkles.generate_ict_wrinkles(out_dir, age=wrinkle_age)
    print(f'ICT_COMPOSE DONE -> {out_dir} (wrinkle_age={wrinkle_age:.2f}, eye_style={eye_style})', flush=True)


def _dilate_uv_map(img_f, mask_b, n_iters=10):
    """Expand valid UV island colors outward into empty gutter pixels so DDS mipmaps never bleed black seams."""
    out = img_f.copy()
    valid = mask_b.copy()
    for _ in range(n_iters):
        if valid.all():
            break
        acc = np.zeros_like(out)
        cnt = np.zeros(valid.shape, dtype=np.float32)
        for dy, dx in ((-1, 0), (1, 0), (0, -1), (0, 1), (-1, -1), (-1, 1), (1, -1), (1, 1)):
            sv = np.roll(np.roll(valid, dy, axis=0), dx, axis=1)
            si = np.roll(np.roll(out, dy, axis=0), dx, axis=1)
            acc += np.where(sv[..., None], si, 0.0)
            cnt += sv.astype(np.float32)
        fill = (~valid) & (cnt > 0)
        if not fill.any():
            break
        out[fill] = acc[fill] / cnt[fill, None]
        valid |= fill
    return out


def _rasterize_uv_attributes(polys_v, polys_uv, uvs_raw, v_rgb, v_orm, size=512):
    """Exact barycentric triangle rasterizer into [0..1] mod-1 UV canvas for RGB albedo + ORM."""
    rgb = np.zeros((size, size, 3), dtype=np.float32)
    orm = np.zeros((size, size, 3), dtype=np.float32)
    cov = np.zeros((size, size), dtype=bool)
    for pvs, puvs in zip(polys_v, polys_uv):
        # Fan-triangulate quad/polygon
        for k in range(1, len(pvs) - 1):
            vi = (pvs[0], pvs[k], pvs[k + 1])
            ti = (puvs[0], puvs[k], puvs[k + 1])
            px = np.array([(uvs_raw[t][0] % 1.0) * (size - 1) for t in ti], dtype=np.float64)
            py = np.array([(1.0 - (uvs_raw[t][1] % 1.0)) * (size - 1) for t in ti], dtype=np.float64)
            x0 = max(0, int(np.floor(px.min()))); x1 = min(size - 1, int(np.ceil(px.max())))
            y0 = max(0, int(np.floor(py.min()))); y1 = min(size - 1, int(np.ceil(py.max())))
            if x1 < x0 or y1 < y0:
                continue
            denom = (py[1] - py[2]) * (px[0] - px[2]) + (px[2] - px[1]) * (py[0] - py[2])
            if abs(denom) < 1e-8:
                continue
            gx, gy = np.meshgrid(np.arange(x0, x1 + 1, dtype=np.float64),
                                 np.arange(y0, y1 + 1, dtype=np.float64))
            w0 = ((py[1] - py[2]) * (gx - px[2]) + (px[2] - px[1]) * (gy - py[2])) / denom
            w1 = ((py[2] - py[0]) * (gx - px[2]) + (px[0] - px[2]) * (gy - py[2])) / denom
            w2 = 1.0 - w0 - w1
            inside = (w0 >= -1e-4) & (w1 >= -1e-4) & (w2 >= -1e-4)
            if not inside.any():
                continue
            yy = gy[inside].astype(np.int32)
            xx = gx[inside].astype(np.int32)
            ww0, ww1, ww2 = w0[inside, None], w1[inside, None], w2[inside, None]
            rgb[yy, xx] = ww0 * v_rgb[vi[0]] + ww1 * v_rgb[vi[1]] + ww2 * v_rgb[vi[2]]
            orm[yy, xx] = ww0 * v_orm[vi[0]] + ww1 * v_orm[vi[1]] + ww2 * v_orm[vi[2]]
            cov[yy, xx] = True
    return _dilate_uv_map(rgb, cov, 12), _dilate_uv_map(orm, cov, 12)


def _bake_oral_textures(out_dir, ict_dir=ict_io.ICT_DEFAULT_DIR, size=512):
    """Bake 3D-geometry-driven natural medieval PBR teeth & gums/tongue maps (albedo + wet cavity ORM).

    Eliminates flat bright denture-white teeth and neon-pink tongue by computing per-vertex:
      - Interdental crevice AO between every pair of the 32 teeth
      - Gingival contact shadow & warm ochre cervical dentin near the gumline
      - Subtle incisal translucency & per-tooth medieval warmth (slightly richer canines)
      - Steep front-to-back oral-cavity shadow falloff (molars & deep palate recede naturally into darkness)
      - Wet enamel (roughness 0.18-0.24) and moist mucosa (roughness 0.26-0.32) ORM maps
    """
    from PIL import Image
    from scipy.spatial import cKDTree

    ict = ict_io.load_ict_mesh(ict_dir)
    exprs = ict_io.load_ict_expressions(ict_dir)
    V0 = ict['verts_cm'].astype(np.float64)
    d_jo = exprs['jawOpen'].astype(np.float64)
    uvs_raw = ict['uvs']
    ta, tb = ict_io.PARTS['teeth']
    ga, gb = ict_io.PARTS['gums_tongue']
    Vt = V0[ta:tb]
    Vg = V0[ga:gb]
    n_t = tb - ta
    n_g = gb - ga

    # 1. Identify all 32 connected teeth components for exact interdental crevice AO & per-tooth variation
    tris = ict['tris_v']
    tm = ict['tri_mats']
    t_tris = tris[tm == 'M_Teeth'] - ta
    parent = list(range(n_t))
    def _find(x):
        while parent[x] != x:
            parent[x] = parent[parent[x]]; x = parent[x]
        return x
    for a, b, c in t_tris:
        ra, rb, rc = _find(int(a)), _find(int(b)), _find(int(c))
        parent[rb] = ra; parent[rc] = ra
    comp_map = {}
    tooth_id = np.empty(n_t, dtype=np.int32)
    for i in range(n_t):
        r = _find(i)
        if r not in comp_map:
            comp_map[r] = len(comp_map)
        tooth_id[i] = comp_map[r]

    # Distance from each tooth vertex to nearest vertex of ANY OTHER tooth (interdental contact crevice!)
    d_other = np.full(n_t, 1.0, dtype=np.float64)
    for cid in range(len(comp_map)):
        sel = (tooth_id == cid)
        other = ~sel
        if sel.any() and other.any():
            d_other[sel], _ = cKDTree(Vt[other]).query(Vt[sel])
    # Distance from each tooth vertex to gums (gingival contact & root-to-tip height!)
    gum_tree = cKDTree(Vg)
    d_gum, _ = gum_tree.query(Vt)

    # Per-tooth subtle organic medieval tone & canine warmth
    rng = np.random.default_rng(42)
    t_rgb = np.zeros((n_t, 3), dtype=np.float32)
    t_orm = np.zeros((n_t, 3), dtype=np.float32)
    z_front_max = float(Vt[:, 2].max())  # ~10.79 cm
    for cid in range(len(comp_map)):
        sel = np.flatnonzero(tooth_id == cid)
        pts = Vt[sel]
        is_lower = float(np.linalg.norm(d_jo[ta + sel], axis=1).mean()) > 0.5
        # Crown height parameter h_crown: 0 at cervical gumline, 1 at biting incisal edge
        y_vals = pts[:, 1]
        if is_lower:
            # Lower tooth: top (max y) is incisal edge, bottom (min y) is root
            h_crown = np.clip((y_vals - (y_vals.max() - 1.05)) / 1.05, 0.0, 1.0)
        else:
            # Upper tooth: bottom (min y) is incisal edge, top (max y) is root
            h_crown = np.clip(((y_vals.min() + 1.10) - y_vals) / 1.10, 0.0, 1.0)

        # Healthy living warm human ivory (compensated for cool outdoor sky-shadow ambient):
        #   - Front crown: warm sunlit enamel ivory [218, 200, 168]
        #   - Cervical gumline: richer warm creamy-ochre dentin [178, 150, 114]
        #   - Incisal tip: subtle cooler semi-translucent enamel [204, 196, 184]
        x_abs = float(np.abs(pts[:, 0]).mean())
        is_canine = (x_abs > 1.25) and (x_abs < 1.85)
        jitter = rng.uniform(-4.0, 3.5)
        canine_warm = np.array([2.0, -4.0, -10.0]) if is_canine else np.zeros(3)
        enamel_mid = np.array([218.0, 200.0, 168.0]) + jitter + canine_warm
        cervical_col = np.array([178.0, 150.0, 114.0]) + jitter * 0.7 + canine_warm
        incisal_col = np.array([204.0, 196.0, 184.0]) + jitter * 0.5

        # Smooth crown gradient (cervical -> mid-crown -> subtle cool translucent incisal tip)
        w_cerv = np.clip(1.0 - h_crown / 0.48, 0.0, 1.0)[:, None]
        w_inc = np.clip((h_crown - 0.80) / 0.20, 0.0, 1.0)[:, None]
        col = enamel_mid[None, :] * (1.0 - w_cerv) + cervical_col[None, :] * w_cerv
        col = col * (1.0 - 0.30 * w_inc) + incisal_col[None, :] * (0.30 * w_inc)

        # Smooth analytical crown shading (zero noisy per-vertex blotches on incisors or molar chewing tops!):
        #   - Gentle interdental crevice fade ONLY on the true left/right side flanks (d_other)
        #   - Smooth cervical gumline contact shadow directly from analytical h_crown (zero random gum-vert dots!)
        #   - Smooth front-to-back oral-cavity depth falloff into the dark rear mouth
        inter_ao = 0.78 + 0.22 * np.clip((d_other[sel] - 0.01) / 0.14, 0.0, 1.0) ** 0.75
        gum_ao = 0.80 + 0.20 * np.clip(h_crown / 0.35, 0.0, 1.0)
        depth_t = np.clip((pts[:, 2] - (z_front_max - 5.2)) / 5.2, 0.0, 1.0)
        cav_ao = 0.45 + 0.55 * (depth_t ** 1.15)
        ul_ao = 0.92 if is_lower else 1.0
        albedo_shade = np.clip(inter_ao * gum_ao * cav_ao * ul_ao, 0.38, 1.0)

        t_rgb[sel] = col * albedo_shade[:, None]
        # Clean smooth oral/interdental AO in R channel (gates wet specular cleanly to exposed front enamel!)
        orm_ao = np.clip(0.40 + 0.60 * (inter_ao * gum_ao * cav_ao), 0.32, 1.0)
        t_orm[sel, 0] = np.clip(orm_ao * 255.0, 82, 255)
        # True wet saliva-coated enamel roughness (0.045..0.095 on crown, slightly rougher 0.15 in crevices)
        t_orm[sel, 1] = np.clip((0.045 + 0.105 * (1.0 - orm_ao)) * 255.0, 11, 44)
        t_orm[sel, 2] = 0.0

    # Rasterize M_Teeth into 512x512 teeth.png & teeth_orm.png (ICT's 8,696-tri 32-tooth mesh already carries
    # sculpted smooth labial normals; skip tangent-space normal maps on tiny UV islands to avoid 2x2 dFdx(uv) quad seams!)
    t_pv = [[v - ta for v in ict['polys_v'][pi]] for pi, pm in enumerate(ict['poly_mats']) if pm == 'M_Teeth']
    t_puv = [ict['polys_uv'][pi] for pi, pm in enumerate(ict['poly_mats']) if pm == 'M_Teeth']
    t_img, t_orm_img = _rasterize_uv_attributes(t_pv, t_puv, uvs_raw, t_rgb, t_orm, size=size)
    gy, gx = np.mgrid[:size, :size]
    t_img += (np.sin(gx * 0.45) * 1.2)[..., None]
    Image.fromarray(np.clip(np.round(t_img), 0, 255).astype(np.uint8)).save(os.path.join(out_dir, 'teeth.png'))
    Image.fromarray(np.clip(np.round(t_orm_img), 0, 255).astype(np.uint8)).save(os.path.join(out_dir, 'teeth_orm.png'))

    # 2. Gums & Tongue (M_GumsTongue): warm moist healthy gingival rose + deep dark rear oral cavity!
    d_to_tooth, _ = cKDTree(Vt).query(Vg)
    z_g_front = float(Vg[:, 2].max())
    g_depth = np.clip((Vg[:, 2] - (z_g_front - 5.2)) / 5.2, 0.0, 1.0)
    g_cav_ao = 0.20 + 0.80 * (g_depth ** 1.45)
    sock_ao = 0.72 + 0.28 * np.clip(d_to_tooth / 0.20, 0.0, 1.0)
    is_gum = np.clip(1.0 - (d_to_tooth - 0.35) / 0.85, 0.0, 1.0)[:, None]
    gum_col = np.array([124.0, 58.0, 54.0], dtype=np.float32)
    tongue_col = np.array([106.0, 48.0, 46.0], dtype=np.float32)
    mid_sulcus = np.exp(-((Vg[:, 0] / 0.38) ** 2)) * (1.0 - is_gum[:, 0])
    g_base = gum_col[None, :] * is_gum + tongue_col[None, :] * (1.0 - is_gum)
    g_base *= (1.0 - 0.16 * mid_sulcus[:, None])
    g_ao = np.clip(g_cav_ao * sock_ao, 0.16, 1.0)

    g_rgb = (g_base * (0.28 + 0.72 * g_ao[:, None])).astype(np.float32)
    g_orm = np.zeros((n_g, 3), dtype=np.float32)
    g_orm[:, 0] = np.clip((0.35 + 0.65 * g_ao) * 255.0, 55, 255)
    # Wet saliva-coated mucosa roughness (0.09..0.18 on front gums & tongue, matte 0.32 deep in throat)
    g_orm[:, 1] = np.clip((0.09 + 0.23 * (1.0 - g_ao)) * 255.0, 23, 85)
    g_orm[:, 2] = 0.0

    g_pv = [[v - ga for v in ict['polys_v'][pi]] for pi, pm in enumerate(ict['poly_mats']) if pm == 'M_GumsTongue']
    g_puv = [ict['polys_uv'][pi] for pi, pm in enumerate(ict['poly_mats']) if pm == 'M_GumsTongue']
    g_img, g_orm_img = _rasterize_uv_attributes(g_pv, g_puv, uvs_raw, g_rgb, g_orm, size=size)
    # Organic micro papillae grain on tongue/gums
    grain = rng.normal(0.0, 2.2, size=(size, size, 1)).astype(np.float32)
    g_img += grain
    Image.fromarray(np.clip(np.round(g_img), 0, 255).astype(np.uint8)).save(os.path.join(out_dir, 'tongue.png'))
    Image.fromarray(np.clip(np.round(g_orm_img), 0, 255).astype(np.uint8)).save(os.path.join(out_dir, 'tongue_orm.png'))
    print(f'BAKED ORAL PBR MAPS -> {out_dir}/teeth{{,_orm}}.png & tongue{{,_orm}}.png', flush=True)


def main():
    if '--oral-only' in sys.argv:
        i = sys.argv.index('--oral-only')
        _bake_oral_textures(os.path.abspath(os.path.expanduser(sys.argv[i + 1])))
    elif '--compose' in sys.argv:
        i = sys.argv.index('--compose')
        run_compose(list(sys.argv[i + 1:]))
    else:
        argv = list(sys.argv[sys.argv.index('--') + 1:])
        run_cycles_bake(argv)


if __name__ == '__main__':
    main()
