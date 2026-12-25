"""Build the swaying spruce from the assets of BuildForest.py: the same trunk, shoots and placements on the game's bones.

Unreal's own path for Nanite foliage in the wind: a skeletal Nanite Assembly posed by the Dynamic Wind plugin.
"""
import gc
import json
from pathlib import Path
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import BuildForest as base  # noqa: E402

DST = "/Game/ForestWind"
RECEIPT = base.ROOT / "Saved/WindAssembly.json"
KINDS = {1: "Trunk", 2: "Whorl", 3: "Shoot"}
require = base.require


def read_rig():
    bones = json.loads((base.SRC / "geometry-rig.json").read_text())["bones"]
    require(len(bones) == 274 and bones[0][0] == -1 and all(b[0] < i for i, b in enumerate(bones)), "Unexpected rig")
    return bones


def names_of(bones):
    return [f"{KINDS.get(b[1], 'Root')}_{i:03d}" for i, b in enumerate(bones)]


def skin_of_trunk(count):
    rows = list(struct.iter_unpack("<HHf", (base.SRC / "Trunk.skin").read_bytes()))
    require(len(rows) == count and all(max(a, b) < 274 and 0 <= w <= 1 for a, b, w in rows), "Invalid trunk skin")
    return rows


def influences(kind, a, b, weight):
    pairs = [(a, weight), (b, 1 - weight)] if a != b and weight < 1 else [(a, 1.)]
    result = []
    for bone, share in pairs:
        if share > 0:
            item = kind()
            item.set_editor_property("bone_index", bone)
            item.set_editor_property("weight" if kind is u.GeometryScriptBoneWeight else "bone_weight", share)
            result.append(item)
    return result


def skeletal_mesh(name, skeleton, material, skin=None):
    raw = memoryview((base.SRC / (name + ".bin")).read_bytes())
    nv, nt = struct.unpack_from("<II", raw)
    u.log(f"Forest wind: building {name}, {nv} vertices and {nt} triangles")
    end = 8 + 32 * nv
    buffers = u.GeometryScriptSimpleMeshBuffers()
    for prop, dtype, fmt in (("vertices", u.Vector, "<3f20x"), ("normals", u.Vector, "<12x3f8x"),
                             ("uv0", u.Vector2D, "<24x2f")):
        buffers.set_editor_property(prop, [dtype(*values) for values in struct.iter_unpack(fmt, raw[8:end])])
    buffers.set_editor_property("triangles", [u.IntVector(*t) for t in struct.iter_unpack("<III", raw[end:])])
    mesh, _ = u.GeometryScript_MeshEdits.append_buffers_to_mesh(u.DynamicMesh(), buffers)
    del buffers, raw
    require(mesh.get_triangle_count() == nt, f"Geometry Script dropped faces in {name}")
    weights = u.GeometryScript_BoneWeights
    weights.mesh_create_bone_weights(mesh)
    weights.set_all_vertex_bone_weights(mesh, influences(u.GeometryScriptBoneWeight, 0, 0, 1.))
    if skin:
        for vertex, (a, b, w) in enumerate(skin):
            weights.set_vertex_bone_weights(mesh, vertex, influences(u.GeometryScriptBoneWeight, a, b, w))
    settings = u.MeshNaniteSettings()
    settings.set_editor_property("enabled", True)
    settings.set_editor_property("shape_preservation", u.NaniteShapePreservation.VOXELIZE)
    settings.set_editor_property("keep_percent_triangles", 1.0)
    opts = u.GeometryScriptCreateNewSkeletalMeshAssetOptions()
    opts.set_editor_property("enable_recompute_normals", False)
    opts.set_editor_property("enable_recompute_tangents", True)
    opts.set_editor_property("apply_nanite_settings", True)
    opts.set_editor_property("nanite_settings", settings)
    opts.set_editor_property("materials", {"Bark" if skin else "Bough": material})
    path = DST + "/" + ("Spruce" if skin else name)
    asset, outcome = u.GeometryScript_NewAssetUtils.create_new_skeletal_mesh_asset_from_mesh(mesh, skeleton, path, opts)
    require(asset and outcome == u.GeometryScriptOutcomePins.SUCCESS, f"Asset creation failed: {name}")
    base.save(asset)
    base.verify_nanite(asset)
    return asset


def binding(row):
    """The shoot keeps its place in the tree and follows the two bones the game blends."""
    a, b, w = row[4:7]
    item = u.NaniteAssemblySkeletalMeshPartBinding()
    item.set_editor_property("transform", base.transform(row))
    item.set_editor_property("transform_space", u.NaniteAssemblyNodeTransformSpace.LOCAL)
    item.set_editor_property("bone_influences", influences(u.NaniteAssemblyBoneInfluence, a, b, w / 255))
    return item


def wind(mesh, bones, names):
    """Trunk, whorls and shoots are the plugin's three simulation groups. Its physical defaults stay."""
    data = dict(
        Joints=[dict(JointName=n, SimulationGroupIndex=b[1] - 1) for b, n in zip(bones, names) if b[1]],
        SimulationGroups=[dict(Influence=1., bIsTrunkGroup=kind == 1) for kind in (1, 2, 3)],
        bIsGroundCover=False, GustAttenuation=0.)
    require(u.DynamicWindBlueprintLibrary.import_dynamic_wind_skeletal_data_from_json_string(mesh, json.dumps(data)),
            "The Dynamic Wind import failed")


def build(data):
    require(base.RECEIPT.exists() and not RECEIPT.exists() and
            not u.EditorAssetLibrary.list_assets(DST, recursive=True), "Run BuildForest.py first, and this script once")
    bones = read_rig()
    names = names_of(bones)
    # Engine axes of the game to Unreal's: X stays, Z turns into -Y, Y into Z.
    pivots = [u.Vector(b[2], -b[4], b[3]) for b in bones]
    skeleton = u.ForestMode.make_skeleton(DST + "/Bones", names, [b[0] for b in bones], pivots)
    require(skeleton, "Cannot create the skeleton")
    base.save(skeleton)
    materials = []
    for name in ("M_Bark", "M_Bough"):
        mat = u.EditorAssetLibrary.load_asset(base.DST + "/" + name)
        for usage in [getattr(u.MaterialUsage, k) for k in dir(u.MaterialUsage) if "SKELETAL" in k or "SKINNED" in k]:
            u.MaterialEditingLibrary.set_base_material_usage(mat, usage, True)
        u.MaterialEditingLibrary.recompile_material(mat)
        base.save(mat)
        materials.append(mat)
    nv = struct.unpack_from("<I", (base.SRC / "Trunk.bin").read_bytes())[0]
    tree = skeletal_mesh("Trunk", skeleton, materials[0], skin_of_trunk(nv))
    parts = {}
    for name in data["parts"]:
        parts[name] = skeletal_mesh(name, skeleton, materials[1])
        gc.collect()
        u.SystemLibrary.collect_garbage()
    builder = u.NaniteAssemblySkeletalMeshBuilder.begin_edit_skeletal_mesh_assembly_build(tree)
    require(builder, "Cannot start the skeletal Nanite Assembly")
    for name, rows in data["parts"].items():
        require(builder.add_assembly_parts(parts[name], [binding(row) for row in rows]), f"Failed to add {name}")
    require(builder.finish_assembly_build(), "The skeletal assembly build failed")
    base.verify_nanite(tree)
    wind(tree, bones, names)
    require(u.ForestMode.finish_wind(tree), "The wind bake failed")
    base.save(tree)
    receipt = {"source": data["instance_sha256"], "asset": tree.get_path_name(), "bones": len(bones),
               "templates": len(parts), "submitted_parts": sum(map(len, data["parts"].values()))}
    RECEIPT.write_text(json.dumps(receipt, indent=2), encoding="utf-8")
    u.log(f"Forest wind assembly saved: {receipt}")


if __name__ == "__main__":
    import unreal as u
    base.u = u
    build(base.verify())
