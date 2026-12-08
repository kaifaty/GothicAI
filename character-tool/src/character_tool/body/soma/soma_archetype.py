"""Reusable Gothic SOMA-X base archetypes (anatomical proportions, muscular sculpt, 33-twist neck rig).

Bakes Gothic's heroic proportions (athletic deltoid/biceps/forearm/chest/thigh sculpt, masculine neck,
monotonic diagonal trapezius slope, 55.8 cm Gothic arm length normalization, and Neck2 50% twist bone
via reparenting Head -> Neck1) into a reusable base mesh/rig before garment fitting, weight transfer,
or texture baking so Blender and OpenGothic stay strictly 1:1.
"""
from __future__ import annotations

import shutil
from dataclasses import dataclass
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

from .soma_io import DEFAULT_SOMA_DIR, load_soma


@dataclass(frozen=True)
class ArchetypeSpec:
    """Anatomical sculpt and proportion parameters for a Gothic character body archetype."""

    name: str
    build_scale: tuple[float, float, float]  # (sx, sy, sz) applied at export to body + garment + joints
    arm_len_scale: float                     # 0.91 matches Gothic 2's 55.7 cm shoulder->wrist length
    clavicle_drop_deg: float                 # 8.0 cancels Gothic S_RUN idle shoulder shrug on SOMA-X
    upper_arm_base: float                    # deltoid/biceps radial inflation base
    upper_arm_peak: float                    # additional mid-biceps/triceps radial peak
    forearm_gain: float                      # brachioradialis upper forearm inflation
    thigh_gain: float                        # quad/hamstring radial inflation
    calf_gain: float                         # gastrocnemius radial inflation
    chest_depth_gain: float                  # front-to-back pectoral/lat ribcage depth
    neck_width_gain: float                   # +X masculine neck thickness
    neck_depth_gain: float                   # +Z neck depth
    trapezius_lift_cm: float                 # monotonic diagonal trapezius crest peaking at neck base
    supraclavicular_fill_cm: float           # subtle forward fill behind collarbone
    nape_back_cm: float = 0.0                # backward (-Z) nape fill to meet occiput cleanly without rear hollow
    upper_back_flatten_cm: float = 0.0       # forward (+Z) kyphosis correction on upper thoracic back / C7 hump


ARCHETYPES: dict[str, ArchetypeSpec] = {
    "gothic_male_hero": ArchetypeSpec(
        name="gothic_male_hero",
        build_scale=(1.08, 1.032, 1.00),
        arm_len_scale=0.91,
        clavicle_drop_deg=8.0,
        upper_arm_base=0.20,
        upper_arm_peak=0.08,
        forearm_gain=0.20,
        thigh_gain=0.11,
        calf_gain=0.09,
        chest_depth_gain=0.0,
        neck_width_gain=0.14,
        neck_depth_gain=0.16,
        trapezius_lift_cm=0.45,
        supraclavicular_fill_cm=0.45,
        nape_back_cm=1.0,
        upper_back_flatten_cm=3.2,
    ),
    "gothic_male_standard": ArchetypeSpec(
        name="gothic_male_standard",
        build_scale=(1.04, 1.015, 1.03),
        arm_len_scale=0.91,
        clavicle_drop_deg=8.0,
        upper_arm_base=0.12,
        upper_arm_peak=0.05,
        forearm_gain=0.12,
        thigh_gain=0.06,
        calf_gain=0.05,
        chest_depth_gain=0.07,
        neck_width_gain=0.12,
        neck_depth_gain=0.10,
        trapezius_lift_cm=0.95,
        supraclavicular_fill_cm=0.55,
    ),
    "gothic_male_heavy": ArchetypeSpec(
        name="gothic_male_heavy",
        build_scale=(1.16, 1.045, 1.13),
        arm_len_scale=0.91,
        clavicle_drop_deg=8.0,
        upper_arm_base=0.26,
        upper_arm_peak=0.10,
        forearm_gain=0.25,
        thigh_gain=0.16,
        calf_gain=0.13,
        chest_depth_gain=0.18,
        neck_width_gain=0.22,
        neck_depth_gain=0.18,
        trapezius_lift_cm=1.70,
        supraclavicular_fill_cm=1.05,
    ),
    "none": ArchetypeSpec(
        name="none",
        build_scale=(1.0, 1.0, 1.0),
        arm_len_scale=1.0,
        clavicle_drop_deg=8.0,
        upper_arm_base=0.0,
        upper_arm_peak=0.0,
        forearm_gain=0.0,
        thigh_gain=0.0,
        calf_gain=0.0,
        chest_depth_gain=0.0,
        neck_width_gain=0.0,
        neck_depth_gain=0.0,
        trapezius_lift_cm=0.0,
        supraclavicular_fill_cm=0.0,
    ),
}


def get_archetype(name: str = "gothic_male_hero") -> ArchetypeSpec:
    key = name.lower() if name.lower() == "none" else name
    if key not in ARCHETYPES:
        raise ValueError(f"Unknown Gothic SOMA-X archetype {name!r}; expected one of {sorted(ARCHETYPES)}")
    return ARCHETYPES[key]


def _smoothstep(x: np.ndarray, a: float, b: float) -> np.ndarray:
    u = np.clip((x - a) / max(b - a, 1e-9), 0.0, 1.0)
    return u * u * (3.0 - 2.0 * u)


def _limb_radial_inflate(
    co: np.ndarray,
    p0: np.ndarray,
    p1: np.ndarray,
    t_lo: float,
    t_hi: float,
    r_max: float,
    gain_fn,
    x_side: int | None = None,
) -> np.ndarray:
    """Compute smooth radial displacement away from bone segment p0->p1."""
    u = p1 - p0
    L = float(np.linalg.norm(u))
    u = u / max(L, 1e-9)
    d = co - p0[None, :]
    t_raw = np.sum(d * u[None, :], axis=1) / max(L, 1e-9)
    proj = p0[None, :] + (t_raw * L)[:, None] * u[None, :]
    rad_vec = co - proj
    r = np.linalg.norm(rad_vec, axis=1)

    m = (t_raw >= t_lo) & (t_raw <= t_hi) & (r < r_max) & (r > 1e-3)
    if x_side is not None:
        m &= (co[:, 0] * x_side > 0.0)
    disp = np.zeros_like(co)
    if not np.any(m):
        return disp
    g = gain_fn(t_raw[m])
    rf = np.clip((r_max - r[m]) / (0.25 * r_max), 0.0, 1.0)
    rf = rf * rf * (3.0 - 2.0 * rf)
    disp[m] = rad_vec[m] * (g * rf)[:, None]
    return disp


def reparent_neck2_twist(
    joint_names: list[str],
    parent_indices: list[int] | np.ndarray,
) -> list[int]:
    """Reparent Head directly under Neck1 so Neck2 becomes a leaf twist bone (50% head yaw share)."""
    parents = [int(p) for p in parent_indices]
    sidx = {n: i for i, n in enumerate(joint_names)}
    if "Head" in sidx and "Neck1" in sidx:
        parents[sidx["Head"]] = sidx["Neck1"]
    return parents


def build_arm_anchors(
    bind_transforms_scaled: np.ndarray,
    joint_names: list[str],
) -> list[tuple[int, np.ndarray, np.ndarray, float, np.ndarray, np.ndarray, float]]:
    """Precompute Left/Right shoulder->elbow->hand axes for arm-length normalization."""
    sidx = {n: i for i, n in enumerate(joint_names)}
    anchors = []
    for Side, sgn in (("Left", 1), ("Right", -1)):
        p_sh = bind_transforms_scaled[sidx[f"{Side}Arm"], :3, 3].copy()
        p_el = bind_transforms_scaled[sidx[f"{Side}ForeArm"], :3, 3].copy()
        p_ha = bind_transforms_scaled[sidx[f"{Side}Hand"], :3, 3].copy()
        v1 = p_el - p_sh
        l1 = float(np.linalg.norm(v1))
        u1 = v1 / max(l1, 1e-9)
        v2 = p_ha - p_el
        l2 = float(np.linalg.norm(v2))
        u2 = v2 / max(l2, 1e-9)
        anchors.append((sgn, p_sh, u1, l1, p_el, u2, l2))
    return anchors


def normalize_arm_points(
    pts_scaled: np.ndarray,
    arm_anchors: list[tuple[int, np.ndarray, np.ndarray, float, np.ndarray, np.ndarray, float]],
    arm_len_scale: float = 0.91,
) -> np.ndarray:
    """Shorten upper-arm & forearm smoothly along bone axes while translating hands/fingers rigidly."""
    if abs(arm_len_scale - 1.0) < 1e-6:
        return pts_scaled.copy()
    out = pts_scaled.copy()
    for sgn, p_sh, u1, l1, p_el, u2, l2 in arm_anchors:
        d1 = pts_scaled - p_sh[None, :]
        t1 = np.sum(d1 * u1[None, :], axis=1)
        r1 = np.linalg.norm(d1 - t1[:, None] * u1[None, :], axis=1)
        d2 = pts_scaled - p_el[None, :]
        t2 = np.sum(d2 * u2[None, :], axis=1)
        r2 = np.linalg.norm(d2 - t2[:, None] * u2[None, :], axis=1)
        on_arm = (pts_scaled[:, 0] * sgn > abs(p_sh[0]) - 2.0) & (pts_scaled[:, 1] > 60.0) & (
            ((t1 >= 0.0) & (t1 <= l1 + 2.0) & (r1 < 14.0))
            | ((t2 >= -2.0) & (r2 < 16.0))
        )
        if not np.any(on_arm):
            continue
        s1 = np.clip(t1[on_arm] / max(l1, 1e-9), 0.0, 1.0)
        shift1 = -(1.0 - arm_len_scale) * l1 * s1[:, None] * u1[None, :]
        s2 = np.clip(t2[on_arm] / max(l2, 1e-9), 0.0, 1.0)
        shift2 = -(1.0 - arm_len_scale) * l2 * s2[:, None] * u2[None, :]
        out[on_arm] += shift1 + shift2
    return out


def apply_archetype_sculpt(
    verts_soma: np.ndarray,
    bind_transforms: np.ndarray,
    joint_names: list[str],
    spec: ArchetypeSpec,
) -> tuple[np.ndarray, dict]:
    """Apply anatomical muscular & neck/trapezius sculpt to SOMA-X vertices (cm, Y-up, +Z front, +X Left)."""
    sidx = {n: i for i, n in enumerate(joint_names)}
    bt = np.asarray(bind_transforms, dtype=np.float64)
    J = lambda name: bt[sidx[name], :3, 3]

    co0 = np.asarray(verts_soma, dtype=np.float64).copy()
    disp = np.zeros_like(co0)

    # 1. Limbs (upper arms, forearms, thighs, calves)
    for Side, sgn in (("Left", 1), ("Right", -1)):
        p_sh, p_el, p_ha = J(f"{Side}Arm"), J(f"{Side}ForeArm"), J(f"{Side}Hand")
        disp += _limb_radial_inflate(
            co0, p_sh, p_el, t_lo=-0.08, t_hi=1.08, r_max=10.2,
            gain_fn=lambda t: (
                (spec.upper_arm_base + spec.upper_arm_peak * _smoothstep(t, 0.15, 0.45))
                * _smoothstep(t, -0.08, 0.12)
                * (1.0 - 0.35 * _smoothstep(t, 0.68, 1.08))
            ),
            x_side=sgn,
        )
        disp += _limb_radial_inflate(
            co0, p_el, p_ha, t_lo=-0.05, t_hi=0.92, r_max=8.5,
            gain_fn=lambda t: spec.forearm_gain * _smoothstep(t, -0.05, 0.12) * (1.0 - _smoothstep(t, 0.22, 0.92)),
            x_side=sgn,
        )
        p_hip, p_kn, p_ft = J(f"{Side}Leg"), J(f"{Side}Shin"), J(f"{Side}Foot")
        disp += _limb_radial_inflate(
            co0, p_hip, p_kn, t_lo=0.05, t_hi=0.98, r_max=14.0,
            gain_fn=lambda t: spec.thigh_gain * _smoothstep(t, 0.05, 0.25) * (1.0 - 0.35 * _smoothstep(t, 0.72, 0.98)),
            x_side=sgn,
        )
        disp += _limb_radial_inflate(
            co0, p_kn, p_ft, t_lo=0.04, t_hi=0.88, r_max=10.5,
            gain_fn=lambda t: spec.calf_gain * _smoothstep(t, 0.04, 0.22) * (1.0 - _smoothstep(t, 0.55, 0.88)),
            x_side=sgn,
        )

    # 2. Chest / Ribcage / Upper back depth
    chest_z0 = float(J("Chest")[2])
    m_chest = (co0[:, 1] >= 110.0) & (co0[:, 1] <= 150.0) & (np.abs(co0[:, 0]) <= 22.0)
    if np.any(m_chest):
        y = co0[m_chest, 1]
        x = np.abs(co0[m_chest, 0])
        wy = _smoothstep(y, 110.0, 126.0) * (1.0 - _smoothstep(y, 140.0, 150.0))
        wx = 1.0 - _smoothstep(x, 15.0, 22.0)
        disp[m_chest, 2] += (co0[m_chest, 2] - chest_z0) * (spec.chest_depth_gain * wy * wx)

    # 2b. Upper-back / C7 kyphosis flattening (fades smoothly 146 -> 158.5 so spine-to-nape curve stays monotonic)
    if spec.upper_back_flatten_cm > 0.0:
        m_uback = (co0[:, 1] >= 120.0) & (co0[:, 1] <= 159.0) & (np.abs(co0[:, 0]) <= 22.0)
        if np.any(m_uback):
            yb = co0[m_uback, 1]
            xb = np.abs(co0[m_uback, 0])
            zb = co0[m_uback, 2]
            wy_b = _smoothstep(yb, 120.0, 136.0) * (1.0 - _smoothstep(yb, 146.0, 158.5))
            wx_b = 1.0 - _smoothstep(xb, 11.0, 22.0)
            # Only pull back-facing upper thoracic / scapula surface (behind Chest joint Z) forward (+Z)
            wz_b = _smoothstep(chest_z0 - zb, 2.0, 8.0)
            disp[m_uback, 2] += spec.upper_back_flatten_cm * wy_b * wx_b * wz_b

    # 3. Masculine Neck Thickness & Upper-Nape Occiput Transition (strictly non-overlapping with upper_back_flatten)
    p_n1, p_n2 = J("Neck1"), J("Neck2")
    m_neck = (co0[:, 1] >= 146.0) & (co0[:, 1] <= 167.5) & (np.abs(co0[:, 0]) <= 10.2)
    if np.any(m_neck):
        y = co0[m_neck, 1]
        x = co0[m_neck, 0]
        z = co0[m_neck, 2]
        alpha_n = np.clip((y - p_n1[1]) / max(p_n2[1] - p_n1[1], 1e-6), 0.0, 1.5)
        zc = p_n1[2] + alpha_n * (p_n2[2] - p_n1[2])
        wy = _smoothstep(y, 146.0, 151.0) * (1.0 - _smoothstep(y, 163.5, 167.5))
        wx = 1.0 - _smoothstep(np.abs(x), 7.2, 10.2)
        w = wy * wx
        dz_rel = z - zc
        disp[m_neck, 0] += x * (spec.neck_width_gain * w)
        # Apply neck_depth_gain to front/throat (+Z) only; rear nape (-Z) gets a gentle flare ONLY at Y >= 158.5
        # under the occiput so it never collides with upper_back_flatten or forms a mid-neck lump!
        w_front_depth = np.where(dz_rel < 0.0, 0.0, w)
        disp[m_neck, 2] += dz_rel * (spec.neck_depth_gain * w_front_depth)
        if spec.nape_back_cm > 0.0:
            wy_rear = _smoothstep(y, 158.5, 163.5) * (1.0 - _smoothstep(y, 165.5, 168.5))
            w_back = _smoothstep(-dz_rel, 0.0, 3.0) * (1.0 - _smoothstep(-dz_rel, 6.0, 8.5))
            disp[m_neck, 2] -= spec.nape_back_cm * (wy_rear * wx) * w_back

    # 4. Monotonic Diagonal Trapezius & Supraclavicular Slope (peaks at neck base |x|=5.8..7.2 cm -> 0 at acromion)
    m_trap = (co0[:, 1] >= 142.0) & (co0[:, 1] <= 158.0) & (np.abs(co0[:, 0]) >= 3.0) & (np.abs(co0[:, 0]) <= 18.0)
    if np.any(m_trap):
        y = co0[m_trap, 1]
        ax = np.abs(co0[m_trap, 0])
        z = co0[m_trap, 2]
        wx = _smoothstep(ax, 3.0, 5.8) * (1.0 - _smoothstep(ax, 7.2, 17.2))
        wy_up = _smoothstep(y, 144.0, 149.5) * (1.0 - _smoothstep(y, 154.0, 158.0))
        wz_top = 1.0 - _smoothstep(z, p_n1[2] + 1.5, p_n1[2] + 7.5)
        disp[m_trap, 1] += spec.trapezius_lift_cm * wx * wy_up * (0.50 + 0.50 * wz_top)
        wz_front = _smoothstep(z, p_n1[2] - 4.0, p_n1[2] + 2.0)
        wy_cl = _smoothstep(y, 142.0, 147.0) * (1.0 - _smoothstep(y, 152.0, 156.5))
        disp[m_trap, 2] += spec.supraclavicular_fill_cm * wx * wy_cl * wz_front

    co1 = co0 + disp
    metrics: dict[str, dict[str, float]] = {}
    for label, p0, p1, sgn in (
        ("biceps", J("LeftArm"), J("LeftForeArm"), 1),
        ("forearm", J("LeftForeArm"), J("LeftHand"), 1),
        ("thigh", J("LeftLeg"), J("LeftShin"), 1),
    ):
        u = p1 - p0
        L = float(np.linalg.norm(u))
        u = u / max(L, 1e-9)
        t0 = ((co0 - p0) @ u) / max(L, 1e-9)
        r0 = np.linalg.norm((co0 - p0) - (t0 * L)[:, None] * u, axis=1)
        r1 = np.linalg.norm((co1 - p0) - (t0 * L)[:, None] * u, axis=1)
        m = (t0 > 0.35) & (t0 < 0.65) & (r0 < 12.0) & (co0[:, 0] * sgn > 0)
        if np.any(m):
            metrics[label] = {
                "before_diam_cm": round(float(2.0 * np.median(r0[m])), 2),
                "after_diam_cm": round(float(2.0 * np.median(r1[m])), 2),
            }
    return co1.astype(np.float32), metrics


def fit_garment_torso_depth(
    outfit_co: np.ndarray,
    body_co: np.ndarray,
    front_clearance_cm: float = 1.6,
    back_clearance_cm: float = 1.3,
) -> tuple[np.ndarray, dict[str, float]]:
    """Proportional Z-tailoring of a Tripo torso garment against the fitted SOMA-X body.

    Tripo 3.5 often inflates dark torso garments by 4-6 cm in depth (+Z/-Z) relative to the real
    body underneath. Scaling `(z - z_mid)` proportionally per height band preserves 100% of front
    lacing/buckle relief while bringing clothed chest depth down to realistic athletic proportions
    (~27.5-29 cm instead of 35-38 cm) with guaranteed clearance over the skin.
    """
    out = np.asarray(outfit_co, dtype=np.float64).copy()
    body = np.asarray(body_co, dtype=np.float64)
    if len(out) < 100 or len(body) < 100:
        return out.astype(np.float32), {"adjusted": 0.0}

    y_grid = np.linspace(86.0, 156.0, 36)
    bf = np.full(len(y_grid), np.nan)
    bb = np.full(len(y_grid), np.nan)
    gf = np.full(len(y_grid), np.nan)
    gb = np.full(len(y_grid), np.nan)
    for i, yc in enumerate(y_grid):
        mb = (np.abs(body[:, 1] - yc) <= 3.5) & (np.abs(body[:, 0]) <= 18.0)
        mg = (np.abs(out[:, 1] - yc) <= 3.5) & (np.abs(out[:, 0]) <= 18.0)
        if mb.sum() >= 12 and mg.sum() >= 12:
            bf[i] = float(np.percentile(body[mb, 2], 98.0))
            bb[i] = float(np.percentile(body[mb, 2], 2.0))
            gf[i] = float(np.percentile(out[mg, 2], 98.0))
            gb[i] = float(np.percentile(out[mg, 2], 2.0))

    valid = ~np.isnan(bf)
    if valid.sum() < 5:
        return out.astype(np.float32), {"adjusted": 0.0}

    def _fill_smooth(arr: np.ndarray) -> np.ndarray:
        filled = np.interp(y_grid, y_grid[valid], arr[valid])
        kern = np.array([0.1, 0.2, 0.4, 0.2, 0.1], dtype=np.float64)
        padded = np.pad(filled, 2, mode="edge")
        return np.convolve(padded, kern, mode="valid")

    bf_s, bb_s = _fill_smooth(bf), _fill_smooth(bb)
    gf_s, gb_s = _fill_smooth(gf), _fill_smooth(gb)
    z_mid_g = 0.5 * (bf_s + bb_s)
    # Target front/back envelope: never pull closer than clearance, never expand already-snug garments
    tf_g = np.minimum(gf_s, bf_s + front_clearance_cm)
    tb_g = np.maximum(gb_s, bb_s - back_clearance_cm)
    sf_g = np.clip((tf_g - z_mid_g) / np.maximum(gf_s - z_mid_g, 1.0), 0.65, 1.0)
    sb_g = np.clip((z_mid_g - tb_g) / np.maximum(z_mid_g - gb_s, 1.0), 0.72, 1.0)

    # Smooth spatial mask over torso (keeps arms/sleeves & legs completely untouched)
    y_all = out[:, 1]
    ax_all = np.abs(out[:, 0])
    w_y = _smoothstep(y_all, 88.0, 102.0) * (1.0 - _smoothstep(y_all, 146.0, 156.0))
    w_x = 1.0 - _smoothstep(ax_all, 16.0, 24.5)
    w = w_y * w_x
    mask = w > 1e-4
    if not np.any(mask):
        return out.astype(np.float32), {"adjusted": 0.0}

    ym = y_all[mask]
    zm = out[mask, 2]
    wm = w[mask]
    z_mid = np.interp(ym, y_grid, z_mid_g)
    sf = np.interp(ym, y_grid, sf_g)
    sb = np.interp(ym, y_grid, sb_g)
    scale = np.where(zm >= z_mid, sf, sb)
    scale_eff = 1.0 + wm * (scale - 1.0)
    out[mask, 2] = z_mid + (zm - z_mid) * scale_eff

    mc = (y_all >= 126.0) & (y_all <= 144.0) & (ax_all <= 18.0)
    depth_before = float(np.percentile(outfit_co[mc, 2], 98.0) - np.percentile(outfit_co[mc, 2], 2.0)) if mc.any() else 0.0
    depth_after = float(np.percentile(out[mc, 2], 98.0) - np.percentile(out[mc, 2], 2.0)) if mc.any() else 0.0
    return out.astype(np.float32), {
        "adjusted": float(mask.sum()),
        "chest_depth_before_cm": round(depth_before, 2),
        "chest_depth_after_cm": round(depth_after, 2),
    }


def fit_garment_shoulder_drape(
    outfit_co: np.ndarray,
    body_co: np.ndarray,
    clearance_cm: float = 0.90,
) -> tuple[np.ndarray, dict[str, float]]:
    """Lift flat-clipped upper shoulder/collar fabric cleanly over the diagonal trapezius ridge.

    When a Tripo tunic neckline is clipped horizontally near Y ~ 151 cm, the bare trapezius ridge
    (|X| = 9..17 cm, Y = 152..156 cm) pokes above the shoulder seam like bony fins. Smoothly lifting
    the upper shoulder band onto `body_top_Y(|X|) + clearance_cm` restores a natural draped neckline
    while keeping the front chest V-lacing (|X| < 8.5 cm) and sleeves untouched.
    """
    out = np.asarray(outfit_co, dtype=np.float64).copy()
    body = np.asarray(body_co, dtype=np.float64)
    if len(out) < 100 or len(body) < 100:
        return out.astype(np.float32), {"lifted": 0.0}

    x_grid = np.linspace(0.0, 19.5, 40)
    b_top = np.full(len(x_grid), np.nan)
    g_top = np.full(len(x_grid), np.nan)
    for i, xc in enumerate(x_grid):
        mb = (np.abs(np.abs(body[:, 0]) - xc) <= 0.8) & (body[:, 1] >= 138.0) & (body[:, 1] <= 156.5)
        mg = (np.abs(np.abs(out[:, 0]) - xc) <= 0.8) & (out[:, 1] >= 138.0) & (out[:, 1] <= 160.0)
        if mb.sum() >= 6 and mg.sum() >= 6:
            b_top[i] = float(np.percentile(body[mb, 1], 99.0))
            g_top[i] = float(np.percentile(out[mg, 1], 99.0))

    valid = (~np.isnan(b_top)) & (~np.isnan(g_top))
    if valid.sum() < 4:
        return out.astype(np.float32), {"lifted": 0.0}

    b_s = np.interp(x_grid, x_grid[valid], b_top[valid])
    g_s = np.interp(x_grid, x_grid[valid], g_top[valid])
    # Smooth the shoulder profile so collar transitions continuously from center back to outer deltoid
    kern = np.array([0.1, 0.2, 0.4, 0.2, 0.1], dtype=np.float64)
    b_s = np.convolve(np.pad(b_s, 2, mode="edge"), kern, mode="valid")
    g_s = np.convolve(np.pad(g_s, 2, mode="edge"), kern, mode="valid")
    # Cap back-center collar height to the trapezius shoulder height at |X|=9.5 so it forms a clean crew-back neckline
    back_cap = float(np.interp(9.5, x_grid, b_s)) + clearance_cm
    target_y = np.minimum(b_s + clearance_cm, back_cap)
    deficit_g = np.clip(target_y - g_s, 0.0, 7.5)
    if float(deficit_g.max()) < 0.15:
        return out.astype(np.float32), {"lifted": 0.0, "max_lift_cm": 0.0}

    ax_all = np.abs(out[:, 0])
    y_all = out[:, 1]
    z_all = out[:, 2]
    # Front (Z > 0): keep the V-neck chest opening (|X| < 8.6) untouched;
    # Back (Z <= 0): lift continuously across |X| = 0..19 so there is no square cutout on the nape!
    w_outer = 1.0 - _smoothstep(ax_all, 17.5, 20.5)
    w_front_x = _smoothstep(ax_all, 8.4, 11.2)
    is_back = 1.0 - _smoothstep(z_all, -2.5, 2.0)
    w_x = np.maximum(w_front_x, is_back) * w_outer
    w_y = _smoothstep(y_all, 139.0, 149.5)
    w_z = 1.0 - 0.35 * _smoothstep(z_all, 4.0, 10.0)
    w = w_x * w_y * w_z
    mask = w > 1e-4
    if not np.any(mask):
        return out.astype(np.float32), {"lifted": 0.0, "max_lift_cm": 0.0}

    lift = np.interp(ax_all[mask], x_grid, deficit_g) * w[mask]
    out[mask, 1] += lift
    return out.astype(np.float32), {
        "lifted": float(mask.sum()),
        "max_lift_cm": round(float(lift.max()), 2),
    }


def build_reusable_archetype_base(
    out_npz: Path,
    archetype_name: str = "gothic_male_hero",
    soma_dir: Path | str = DEFAULT_SOMA_DIR,
) -> dict:
    """Create a reusable Gothic SOMA-X base archetype .npz directly from neutral SOMA-X assets."""
    spec = get_archetype(archetype_name)
    asset = load_soma(soma_dir)
    verts_sculpted, metrics = apply_archetype_sculpt(
        asset.bind_verts, asset.bind_transforms, asset.joint_names, spec
    )
    parents = reparent_neck2_twist(asset.joint_names, asset.parent_indices)
    out_npz.parent.mkdir(parents=True, exist_ok=True)
    np.savez_compressed(
        out_npz,
        archetype=np.array(spec.name),
        build_scale=np.array(spec.build_scale, dtype=np.float32),
        arm_len_scale=np.array(spec.arm_len_scale, dtype=np.float32),
        clavicle_drop_deg=np.array(spec.clavicle_drop_deg, dtype=np.float32),
        verts=verts_sculpted,
        quads=asset.quads,
        triangles=asset.triangles,
        uv_coords=asset.uv_coords,
        uv_quad_indices=asset.uv_quad_indices,
        joint_names=np.array(asset.joint_names),
        parent_indices=np.array(parents, dtype=np.int32),
        bind_transforms=asset.bind_transforms,
        joint_indices=asset.joint_indices,
        joint_weights=asset.joint_weights,
    )
    return {"path": str(out_npz), "archetype": spec.name, "metrics": metrics}


def apply_archetype_to_run(run_dir: Path, archetype_name: str = "gothic_male_hero") -> dict:
    """Apply a Gothic archetype idempotently to run_dir/fitted_soma.npz (refreshing pre-sculpt backup on new fits)."""
    spec = get_archetype(archetype_name)
    npz_path = run_dir / "fitted_soma.npz"
    backup_path = run_dir / "fitted_soma_pre_sculpt.npz"
    current = dict(np.load(npz_path, allow_pickle=True))
    # Refresh the pre-sculpt backup whenever fitted_soma.npz is a fresh unsculpted fit (no 'archetype' marker),
    # while keeping repeated calls to apply_archetype_to_run idempotent against the stored backup.
    if (not backup_path.exists()) or ("archetype" not in current):
        shutil.copy2(npz_path, backup_path)

    data = dict(np.load(backup_path, allow_pickle=True))
    jnames = [str(x) for x in data["joint_names"]]
    bt = data["bind_transforms"].astype(np.float64)
    verts_sculpted, metrics = apply_archetype_sculpt(data["verts_outfit"], bt, jnames, spec)
    parents = reparent_neck2_twist(jnames, data["parent_indices"])

    data["verts_outfit"] = verts_sculpted
    data["parent_indices"] = np.array(parents, dtype=np.int32)
    data["archetype"] = np.array(spec.name)
    data["build_scale"] = np.array(spec.build_scale, dtype=np.float32)
    data["arm_len_scale"] = np.array(spec.arm_len_scale, dtype=np.float32)
    np.savez_compressed(npz_path, **data)
    return {"run_dir": str(run_dir), "archetype": spec.name, "metrics": metrics}


def clean_shorts_groin_albedo(run_dir: Path) -> dict:
    """Inpaint warm peach ray-miss blotches on the beige linen shorts (y <= 101.2 cm) in 4K skin_albedo.png."""
    alb_p = run_dir / "bake" / "skin_albedo.png"
    bak_p = run_dir / "bake" / "skin_albedo_pre_shorts_fix.png"
    if not alb_p.is_file():
        return {"skipped": True}
    if not bak_p.exists():
        shutil.copy2(alb_p, bak_p)

    src_npz = run_dir / "fitted_soma_pre_sculpt.npz"
    if not src_npz.is_file():
        src_npz = run_dir / "fitted_soma.npz"
    data = dict(np.load(src_npz, allow_pickle=True))
    co = data["verts_outfit"].astype(np.float64)
    quads = data["quads"].astype(int)
    uv = data["uv_coords"].astype(np.float64)
    uq = data["uv_quad_indices"].astype(int)

    im = Image.open(bak_p).convert("RGB")
    W, H = im.size
    arr = np.asarray(im, dtype=np.float32) / 255.0

    qc = co[quads].mean(axis=1)
    shorts_q = (qc[:, 1] >= 75.0) & (qc[:, 1] <= 101.2) & (np.abs(qc[:, 0]) <= 22.0)
    mask_im = Image.new("L", (W, H), 0)
    dr = ImageDraw.Draw(mask_im)
    for qi in np.where(shorts_q)[0]:
        pts = [(float(uv[uvi, 0]) * (W - 1), (1.0 - float(uv[uvi, 1])) * (H - 1)) for uvi in uq[qi]]
        dr.polygon(pts, fill=255)
    shorts_mask = np.asarray(mask_im) > 127

    r, g, b = arr[..., 0], arr[..., 1], arr[..., 2]
    luma = 0.2126 * r + 0.7152 * g + 0.0722 * b
    bad = shorts_mask & (((r - b) > 0.120) | ((r - g) > 0.060) | (luma < 0.16))
    for _ in range(4):
        bad |= (
            np.roll(bad, 1, 0) | np.roll(bad, -1, 0) | np.roll(bad, 1, 1) | np.roll(bad, -1, 1)
        ) & shorts_mask

    good_shorts = shorts_mask & (~bad)
    if bad.sum() > 0 and good_shorts.sum() > 1000:
        cur = arr.copy()
        valid = good_shorts.astype(np.float32)
        for _ in range(140):
            cnt = np.zeros_like(valid)
            acc = np.zeros_like(cur)
            for dy, dx in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                sv = np.roll(valid, (dy, dx), (0, 1))
                cnt += sv
                acc += np.roll(cur * valid[..., None], (dy, dx), (0, 1))
            grow = bad & (valid < 0.5) & (cnt > 0.5)
            if not np.any(grow):
                break
            cur[grow] = acc[grow] / cnt[grow, None]
            valid[grow] = 1.0
        rem = bad & (valid < 0.5)
        if np.any(rem):
            cur[rem] = np.median(arr[good_shorts], axis=0)
        Image.fromarray(np.clip(cur * 255.0, 0, 255).astype(np.uint8)).save(alb_p)
    return {"shorts_texels": int(shorts_mask.sum()), "blotch_texels": int(bad.sum())}
