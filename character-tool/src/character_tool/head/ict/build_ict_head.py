"""End-to-end 100% MIT / Mark-free Tripo 3.5 -> ICT-FaceKit -> OpenGothic character head & hair builder.

Stages:
  1. ict_fit.py        : Rigidly align Tripo bald -> full (< 0.5 mm), 100-D ICT PCA + 5-stage NRICP
                         (< 0.2 mm median face error), Sumner-Popovic transfer of 51 MIT ARKit shapes.
  2. ict_bake.py       : Direct 4096x2048 Blender Cycles PBR bake from Tripo 3.5 original 4K GLBs,
                         followed by --compose (albedo, tangent normal, ORM, eye, teeth, tongue, lashes).
  3. groom_shell.py    : 3D hair shell (tripo_full \\ ict_head), auto ear regime (TUCKED vs DRAPED),
                         auto ponytail spine, strict Head U Ears 3D SDF collision, real 3D beard/stubble,
                         concept-matched hair_ramp.png, and exact scalp-root skin tinting.
  4. ict_export.py     : Export head.glb (51 MIT ARKit shapes, upper lashes, level collar cut, relaxed gaze),
                         head.frame.json, head.face.json, and pack 7 head DDS textures.
  5. groom_export.py   : Export GRM2 head.groom (24 pts, 16 cohesive Verlet ponytail guides, SkinAttached beard) + hair_ramp.dds.

Usage:
  python build_ict_head.py <tripo_full_dir> <tripo_bald_dir> <work_dir> <content_root>
      [--ict-dir <FaceXModel>] [--strands 44200] [--skip-fit] [--skip-bake]
"""
import json
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.realpath(__file__))
HEAD_DIR = os.path.dirname(HERE)
sys.path.insert(0, HEAD_DIR)

from head_paths import MPFB, TEXPACK, executable

VENV_PY = executable('GOTHIC_MPFB_PYTHON', os.path.join(MPFB, 'venv/bin/python'))
BLENDER = executable('BLENDER', '/opt/homebrew/bin/blender')


def _run(cmd):
    print('RUN:', ' '.join(cmd), flush=True)
    subprocess.run(cmd, check=True)


def main():
    args = sys.argv[1:]
    skip_fit = '--skip-fit' in args
    if skip_fit:
        args.remove('--skip-fit')
    skip_bake = '--skip-bake' in args
    if skip_bake:
        args.remove('--skip-bake')

    def opt(name, default=None):
        if name not in args:
            return default
        i = args.index(name)
        v = args[i + 1]
        del args[i:i + 2]
        return v

    ict_dir = opt('--ict-dir', '')
    concept_img = opt('--concept', '')
    n_strands = str(opt('--strands', '44200'))
    wrinkle_age = str(opt('--wrinkle-age', '1.0'))
    beard_style = str(opt('--beard-style', 'auto'))
    eye_style = str(opt('--eye-style', 'auto'))
    head_scale = str(opt('--head-scale', '1.16'))
    instance_raw = (opt('--instance', 'PC_HERO') or 'PC_HERO').strip().upper()
    instance_ids = [s.strip().upper() for s in instance_raw.split(',') if s.strip()] or ['PC_HERO']
    slug = (opt('--slug', '') or '').strip().lower()
    if not slug:
        slug = 'hero' if instance_ids[0] == 'PC_HERO' else instance_ids[0].lower()
    mat_folder = 'head' if slug == 'hero' else f'head_{slug}'
    mat_prefix = f'OWN_{slug.upper()}_HEAD'
    body_tex = opt('--body-tex', '')
    full_dir, bald_dir, work_dir, content_root = [os.path.abspath(os.path.expanduser(p)) for p in args[:4]]

    bake_dir = os.path.join(work_dir, 'bake')
    groom_dir = os.path.join(work_dir, 'groom')
    os.makedirs(work_dir, exist_ok=True)
    ict_flags = ['--ict-dir', ict_dir] if ict_dir else []
    concept_flags = ['--concept', os.path.abspath(os.path.expanduser(concept_img))] if concept_img else []
    body_tex_flags = ['--body-tex', 'none' if body_tex.lower() == 'none' else os.path.abspath(os.path.expanduser(body_tex))] if body_tex else []
    wrinkle_flags = ['--wrinkle-age', wrinkle_age] if float(wrinkle_age) != 1.0 else []
    eye_flags = ['--eye-style', eye_style] if eye_style != 'auto' else []
    beard_flags = ['--beard-style', beard_style] if beard_style != 'auto' else []
    scale_flags = ['--head-scale', head_scale] if float(head_scale) != 1.16 else []
    id_flags = ['--instance', ','.join(instance_ids), '--slug', slug, *scale_flags]

    # 0. Auto-convert Tripo 3.5 model.glb -> raw.npz when raw.npz is not yet present
    for d in (full_dir, bald_dir):
        raw_p = os.path.join(d, 'raw.npz')
        glb_p = os.path.join(d, 'model.glb')
        if not os.path.exists(raw_p) and os.path.exists(glb_p):
            _run([
                VENV_PY, '-c',
                f"import sys; sys.path.insert(0, {HERE!r}); import ict_io; ict_io.tripo_glb_to_raw({glb_p!r}, {raw_p!r})",
            ])

    # 1. Fit ICT-FaceKit directly to Tripo 3.5 full + bald (optionally locked to original 2D Concept portrait!)
    if not skip_fit:
        _run([
            VENV_PY, os.path.join(HERE, 'ict_fit.py'),
            os.path.join(full_dir, 'raw.npz'),
            os.path.join(bald_dir, 'raw.npz'),
            work_dir, *ict_flags, *concept_flags,
        ])

    # 2. 4K Cycles Bake from Tripo 3.5 model.glb + compose maps
    if not skip_bake:
        _run([
            BLENDER, '-b', '-P', os.path.join(HERE, 'ict_bake.py'), '--',
            work_dir,
            os.path.join(full_dir, 'model.glb'),
            os.path.join(bald_dir, 'model.glb'),
            bake_dir, *ict_flags,
        ])
    _run([VENV_PY, os.path.join(HERE, 'ict_bake.py'), '--compose', work_dir, bake_dir, *body_tex_flags, *wrinkle_flags, *eye_flags, *ict_flags])

    # 2b. Export exact final head.glb rest-pose skin (after rest_eye + neck t_tuck + oblique cut) BEFORE grooming
    #     so ALL hair, nape, and facial-hair roots sit strictly on the final exported head mesh (0.0 mm floating gap!)
    _run([
        BLENDER, '-b', '--python-exit-code', '1', '-P', os.path.join(HERE, 'ict_export.py'), '--',
        work_dir, bake_dir, content_root,
        '--rest-skin-only',
        *id_flags,
        *ict_flags,
    ])

    # 3. 3D-Shell Master Guides + Facial Hair + Scalp Root Tint -> Blender 5.3 Hair Curves / Geometry Nodes Stack!
    _run([
        VENV_PY, os.path.join(HERE, 'groom_shell.py'),
        work_dir,
        os.path.join(full_dir, 'raw.npz'),
        groom_dir,
        '--strands', n_strands,
        '--guides-only',
        '--skin-in', os.path.join(bake_dir, 'skin_game.png'),
        *beard_flags,
        *ict_flags,
    ])
    _run([
        VENV_PY, os.path.join(HERE, 'hair_curves_groom.py'), '--prepare',
        groom_dir,
    ])
    _run([
        BLENDER, '-b', '-P', os.path.join(HERE, 'hair_curves_groom.py'), '--',
        groom_dir,
        '--strands', n_strands,
    ])
    _run([
        VENV_PY, os.path.join(HERE, 'hair_curves_groom.py'), '--finish',
        groom_dir,
    ])

    # 4. Export ICT head GLB + DDS textures (with root-tinted scalp under hair footprint)
    _run([
        BLENDER, '-b', '--python-exit-code', '1', '-P', os.path.join(HERE, 'ict_export.py'), '--',
        work_dir, bake_dir, content_root,
        '--skin', os.path.join(groom_dir, 'skin_game_roots.png'),
        *id_flags,
        *ict_flags,
    ])

    # 4b. OpenGothic AAA Eye Shader pass (eye_material.py --depth + eye_cornea.py + FaceRig LidShade):
    #     - Calibrates sclera luminance & warmth to this head's exact cheek skin (zero glowing eyes!)
    #     - Bakes iris depth under the corneal dome into eye_orm.b (Jimenez 2012 cornea refraction!)
    #     - Writes corneal dome normals (R = 7.75/12 * R_ball) into head.glb for crisp wet GGX catchlights!
    #     - Enables real-time per-frame eyelid shadow (LidShade) in head.face.json!
    hero_dir = os.path.join(content_root, 'characters', slug)
    head_glb = os.path.join(hero_dir, 'head.glb')
    eye_dir = os.path.join(work_dir, 'eye_mat')
    _run([
        VENV_PY, os.path.join(HEAD_DIR, 'eye_material.py'),
        head_glb,
        os.path.join(bake_dir, 'eye.png'),
        os.path.join(bake_dir, 'skin_game.png'),
        eye_dir,
        '--share', '0.90',
        '--depth',
    ])
    _run([
        VENV_PY, os.path.join(HEAD_DIR, 'eye_cornea.py'),
        head_glb,
        os.path.join(eye_dir, 'eye_material.json'),
        head_glb,
    ])
    # Pack calibrated eye_game.png + eye_orm.png into materials/head/{eye,eye_orm}.dds
    # Polish wet corneal tear-film roughness (0.028 on corneal dome where depth B > 4) for crisp AAA catchlights!
    from PIL import Image
    import numpy as np
    eye_orm_p = os.path.join(eye_dir, 'eye_orm.png')
    eorm = np.asarray(Image.open(eye_orm_p).convert('RGB')).copy()
    cornea_dome = eorm[..., 2] > 4
    eorm[cornea_dome, 1] = np.minimum(eorm[cornea_dome, 1], 14)  # 14/255 = 0.055 crisp wet cornea catchlight without blue sky washout!
    Image.fromarray(eorm).save(eye_orm_p)

    eye_tmp = os.path.join(content_root, 'materials', 'eye-tmp')
    os.makedirs(eye_tmp, exist_ok=True)
    shutil.copyfile(os.path.join(eye_dir, 'eye_game.png'), os.path.join(eye_tmp, 'eye.png'))
    shutil.copyfile(os.path.join(eye_dir, 'eye_orm.png'), os.path.join(eye_tmp, 'eye_orm.png'))
    _run([TEXPACK, eye_tmp, os.path.join(content_root, 'materials', mat_folder)])
    shutil.rmtree(eye_tmp, ignore_errors=True)
    # Enable dynamic FaceRig LidShade in head.face.json
    face_json_p = os.path.join(hero_dir, 'head.face.json')
    prof = json.load(open(face_json_p))
    prof.setdefault('eyes', {})['lid_shade'] = {
        'about': "The lids' shade over the balls for the eye shader (reports/content/2026-11-hero-head/eye-shader.md).",
        'part': 'face', 'upper_cm': 0.44, 'lower_cm': 0.10, 'upper_edge': 0.18, 'lower_edge': 0.78,
    }
    json.dump(prof, open(face_json_p, 'w'), indent=2, ensure_ascii=False)

    # 5. Export GRM2 head.groom (24 pts, 16 cohesive Verlet ponytail guides when ponytail present, else static 0-guide + SkinAttached beard)
    hair_meta = np.load(os.path.join(groom_dir, 'hair_groom.npz'))
    has_ponytail = bool(hair_meta['has_ponytail']) if 'has_ponytail' in hair_meta else True
    n_dyn_guides = '16' if has_ponytail else '0'
    cmd_ge = [
        VENV_PY, os.path.join(HEAD_DIR, 'hair', 'groom_export.py'),
        os.path.join(hero_dir, 'head.frame.json'),
        os.path.join(groom_dir, 'ict_uv.npz'),
        os.path.join(groom_dir, 'ict_groups.npz'),
        hero_dir,
        '--hair', os.path.join(groom_dir, 'hair_groom.npz'),
        '--strands', n_strands,
        '--long-pts', '24',
        '--max-wide', '2.2',
        '--v2',
        '--guides', n_dyn_guides,
        '--material', f'{mat_prefix}_STRANDS.TGA',
        '--head', os.path.join(hero_dir, 'head.glb'),
        '--ramp', os.path.join(groom_dir, 'hair_ramp.png'),
    ]
    beard_npz = os.path.join(groom_dir, 'beard_groom.npz')
    if os.path.exists(beard_npz):
        cmd_ge += ['--beard', beard_npz]
    _run(cmd_ge)

    # Pack hair_ramp.dds and ensure characters.json / materials.json wire the groom
    ramp_tmp = os.path.join(content_root, 'materials', 'ramp-tmp')
    os.makedirs(ramp_tmp, exist_ok=True)
    shutil.copyfile(os.path.join(groom_dir, 'hair_ramp.png'), os.path.join(ramp_tmp, 'hair_ramp.png'))
    _run([TEXPACK, ramp_tmp, os.path.join(content_root, 'materials', mat_folder)])
    shutil.rmtree(ramp_tmp, ignore_errors=True)

    mp = os.path.join(content_root, 'materials', 'materials.json')
    m = json.load(open(mp))
    m[f'{mat_prefix}_EYE.TGA'] = {'albedo': f'{mat_folder}/eye.dds', 'orm': f'{mat_folder}/eye_orm.dds', 'eye': True}
    m[f'{mat_prefix}_STRANDS.TGA'] = {'albedo': f'{mat_folder}/hair_ramp.dds', 'hair': True, 'strand': True}
    json.dump(m, open(mp, 'w'), indent=2)
    cp = os.path.join(content_root, 'characters', 'characters.json')
    c = json.load(open(cp))
    for iid in instance_ids:
        c[iid]['groom'] = f'{slug}/head.groom'
    json.dump(c, open(cp, 'w'), indent=2)

    print(f'BUILD_ICT_HEAD DONE ({",".join(instance_ids)} -> {slug}) -> {content_root}', flush=True)


if __name__ == '__main__':
    main()
