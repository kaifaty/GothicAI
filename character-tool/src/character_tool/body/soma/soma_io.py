"""SOMA-X asset loader (Apache 2.0, NVIDIA SOMA-X).

Loads:
- ``SOMA_neutral.npz``: 18,056-vertex neutral quad mesh (18,054 quads / 36,108 tris),
  128-D PCA shape basis (``shapedirs``, ``eigenvalues``), single-tile ``[0..1]`` game
  atlas ``uv_coord_st2`` / ``uv_indices_st2``, LOD1 ``triangles_low`` (9,006 tris),
  and semantic vertex segments (``segment_head``, ``segment_torso``, ``segment_feet``,
  ``segment_armpits``, ``segment_mouth_bag``, ``segment_eye_bags``).
- ``SOMA_template_rig.usda``: 110-joint skeleton (78 main SOMA joints + 32 NVIDIA
  production twist joints for upper/lower arms and upper/lower legs), world-space
  ``bindTransforms`` (cm, Y-up, +Z forward, +X character-left), and exact per-vertex
  sparse skinning weights on ``c_skin_mid`` (18,056 verts x up to 11 influences).
- ``SOMA_procedural_transforms.json``: twist rotation shares per twist joint.
"""
from __future__ import annotations

import json
import re
from dataclasses import dataclass
from pathlib import Path

import numpy as np

DEFAULT_SOMA_DIR = Path.home() / ".local" / "share" / "gothic-ai" / "soma-x" / "assets"


@dataclass
class SomaAsset:
    """Loaded NVIDIA SOMA-X neutral mesh, shape space, UV atlas, and 110-joint rig."""

    # Geometry in SOMA space (cm, +Y up, +Z forward, +X character-left)
    bind_verts: np.ndarray        # (18056, 3) float32 from c_skin_mid (matches bind_transforms)
    mean_verts: np.ndarray        # (18056, 3) float32 from SOMA_neutral.npz
    quads: np.ndarray             # (18054, 4) int32
    triangles: np.ndarray         # (36108, 3) int32
    shapedirs: np.ndarray         # (128, 18056, 3) float32
    eigenvalues: np.ndarray       # (128,) float32

    # Single-tile [0..1] game UV atlas (uv_coord_st2)
    uv_coords: np.ndarray         # (19692, 2) float32
    uv_quad_indices: np.ndarray   # (18054, 4) int32

    # 110-joint rig (78 main + 32 twist)
    joint_names: list[str]        # len 110, leaf names ("Root", "Hips", ..., "RightLegTwist4")
    joint_paths: list[str]        # len 110, full USD hierarchy paths
    parent_indices: list[int]     # len 110, -1 for Root
    bind_transforms: np.ndarray   # (110, 4, 4) float64, column-vector convention (translation in col 3!)
    joint_indices: np.ndarray     # (18056, K) int32
    joint_weights: np.ndarray     # (18056, K) float32

    # Semantic vertex segments (vertex indices)
    segments: dict[str, np.ndarray]

    # Twist specs: list of (twist_joint_name, of_joint, against_joint, axis_joint, share)
    twist_specs: list[tuple[str, str, str, str, float]]

    def joint_index(self, name: str) -> int:
        return self.joint_names.index(name)

    def joint_positions(self) -> np.ndarray:
        """World-space bind positions of all 110 joints, shape (110, 3) in cm."""
        return self.bind_transforms[:, :3, 3].copy()

    def top4_skinning(self, min_weight: float = 1e-3) -> tuple[np.ndarray, np.ndarray]:
        """Fold arbitrary-K per-vertex skin weights into top-4 influences via skeleton hierarchy."""
        from .soma_skin_transfer import fold_top4_weights

        return fold_top4_weights(
            self.joint_indices,
            self.joint_weights,
            self.parent_indices,
            min_weight=min_weight,
            fallback_joint=self.joint_index("Hips") if "Hips" in self.joint_names else 0,
        )


def _parse_twist_specs(proc_json: Path) -> list[tuple[str, str, str, str, float]]:
    """Build OpenGothic RenderRig twist tuples from SOMA_procedural_transforms.json."""
    if not proc_json.is_file():
        return []
    data = json.loads(proc_json.read_text(encoding="utf-8"))
    entries = data.get("parameter_matrices", {}).get("rotation", {}).get("entries", [])
    # Map each twist joint -> primary rotation coefficient on start_joint (reverse=True) or end_joint (reverse=False)
    by_row: dict[str, dict[str, float]] = {}
    for e in entries:
        by_row.setdefault(e["row"], {})[e["column"]] = float(e["value"])

    specs: list[tuple[str, str, str, str, float]] = []
    for seg in data.get("segments", []):
        start = seg["start_joint"]
        end = seg["end_joint"]
        parent = seg.get("parent_joint")
        rev = bool(seg.get("reverse", False))
        # Reverse segments (upper arm / thigh) cancel parent twist along segment: of=start, against=parent, axis=end.
        # Forward segments (forearm / shin) propagate distal twist along segment: of=end, against=start, axis=end.
        for tj in seg["twist_joints"]:
            row = by_row.get(tj, {})
            if rev and parent:
                share = float(row.get(start, 0.0))
                if abs(share) > 1e-4:
                    specs.append((tj, start, parent, end, share))
            else:
                share = float(row.get(end, 0.0))
                if abs(share) > 1e-4:
                    specs.append((tj, end, start, end, share))
    return specs


def load_soma(soma_dir: Path | str = DEFAULT_SOMA_DIR) -> SomaAsset:
    """Load SOMA_neutral.npz + SOMA_template_rig.usda + SOMA_procedural_transforms.json."""
    root = Path(soma_dir)
    npz_path = root / "SOMA_neutral.npz"
    usda_path = root / "SOMA_template_rig.usda"
    proc_path = root / "SOMA_procedural_transforms.json"
    if not npz_path.is_file() or not usda_path.is_file():
        raise FileNotFoundError(f"SOMA-X assets missing in {root} (expected SOMA_neutral.npz & SOMA_template_rig.usda)")

    npz = np.load(npz_path, allow_pickle=True)
    mean_verts = npz["mean"].astype(np.float32)
    n_verts = mean_verts.shape[0]
    shapedirs = npz["shapedirs"].astype(np.float32).reshape(-1, n_verts, 3)
    eigenvalues = npz["eigenvalues"].astype(np.float32)
    quads = npz["face_vert_indices"].astype(np.int32).reshape(-1, 4)
    triangles = npz["triangles"].astype(np.int32)
    uv_coords = npz["uv_coord_st2"].astype(np.float32)
    uv_quad_indices = npz["uv_indices_st2"].astype(np.int32).reshape(-1, 4)

    segments: dict[str, np.ndarray] = {}
    for k in npz.files:
        if k.startswith("segment_"):
            segments[k[len("segment_"):]] = npz[k].astype(np.int32)

    usda = usda_path.read_text(encoding="utf-8", errors="ignore")
    sk_start = usda.index('def Skeleton "Root"')
    sk_end = usda.index('def Mesh "c_skin_mid"')
    sk_text = usda[sk_start:sk_end]

    m_joints = re.search(r"uniform token\[\] joints = \[(.*?)\]", sk_text, re.S)
    if not m_joints:
        raise ValueError("Unable to parse Skeleton joints from SOMA_template_rig.usda")
    joint_paths = re.findall(r'"([^"]+)"', m_joints.group(1))
    joint_names = [p.rsplit("/", 1)[-1] for p in joint_paths]
    path_to_idx = {p: i for i, p in enumerate(joint_paths)}
    parent_indices = [
        -1 if "/" not in p else path_to_idx[p.rsplit("/", 1)[0]]
        for p in joint_paths
    ]

    m_bt = re.search(r"matrix4d\[\] bindTransforms = \[(.*?)\]\n", sk_text, re.S)
    if not m_bt:
        raise ValueError("Unable to parse bindTransforms from SOMA_template_rig.usda")
    bt_nums = np.fromstring(re.sub(r"[()\[\],]", " ", m_bt.group(1)), sep=" ", dtype=np.float64)
    # USD matrices are row-vector (translation in row 3); transpose to standard column-vector (translation in col 3).
    bind_row = bt_nums.reshape(len(joint_names), 4, 4)
    bind_transforms = np.transpose(bind_row, (0, 2, 1)).copy()

    m_start = sk_end
    m_end = usda.index('def Mesh "c_fullBody_hi"')
    m_text = usda[m_start:m_end]

    el_size = int(re.search(r"elementSize\s*=\s*(\d+)", m_text).group(1))
    ji_str = re.search(r"int\[\] primvars:skel:jointIndices = \[(.*?)\]", m_text, re.S).group(1)
    jw_str = re.search(r"float\[\] primvars:skel:jointWeights = \[(.*?)\]", m_text, re.S).group(1)
    pts_str = re.search(r"point3f\[\] points = \[(.*?)\]", m_text, re.S).group(1)

    joint_indices = np.fromstring(ji_str, sep=",", dtype=np.int32).reshape(n_verts, el_size)
    joint_weights = np.fromstring(jw_str, sep=",", dtype=np.float32).reshape(n_verts, el_size)
    bind_verts = np.fromstring(re.sub(r"[(),]", " ", pts_str), sep=" ", dtype=np.float32).reshape(n_verts, 3)

    # UsdSkel: Mesh primvars:skel:jointIndices index into Mesh's own skel:joints list (not Skeleton.joints directly!).
    m_mesh_joints = re.search(r"uniform token\[\] skel:joints = \[(.*?)\]", m_text, re.S)
    if m_mesh_joints:
        mesh_joint_paths = re.findall(r'"([^"]+)"', m_mesh_joints.group(1))
        remap = np.array([path_to_idx[p] for p in mesh_joint_paths], dtype=np.int32)
        joint_indices = remap[joint_indices]

    twist_specs = _parse_twist_specs(proc_path)

    return SomaAsset(
        bind_verts=bind_verts,
        mean_verts=mean_verts,
        quads=quads,
        triangles=triangles,
        shapedirs=shapedirs,
        eigenvalues=eigenvalues,
        uv_coords=uv_coords,
        uv_quad_indices=uv_quad_indices,
        joint_names=joint_names,
        joint_paths=joint_paths,
        parent_indices=parent_indices,
        bind_transforms=bind_transforms,
        joint_indices=joint_indices,
        joint_weights=joint_weights,
        segments=segments,
        twist_specs=twist_specs,
    )
