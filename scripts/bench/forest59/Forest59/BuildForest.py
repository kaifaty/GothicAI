"""Build the isolated benchmark in Unreal Editor. The input checks also run in plain Python."""
import gc
import hashlib
import json
import math
from pathlib import Path
import struct

ROOT = Path(__file__).resolve().parent
SRC = ROOT / "SourceData"
DST = "/Game/Forest"
RECEIPT = ROOT / "Saved/Assembly.json"


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def verify():
    digests = json.loads((SRC / "sha256.json").read_text())
    require(len(digests) == 25, "Unexpected input file count")
    for name, digest in digests.items():
        require(Path(name).name == name and hashlib.sha256((SRC / name).read_bytes()).hexdigest() == digest,
                f"Input hash mismatch: {name}")
    raw = (SRC / "forest.json").read_bytes()
    require(raw == (ROOT / "Content/Bench/forest.json").read_bytes(), "Runtime manifest mismatch")
    data = json.loads(raw)
    require(len(data["trees"]) == len({row[0] for row in data["trees"]}) == 1024, "Invalid tree set")
    require(data["frame_pixels"] == [2560, 1440] and len(data["static_views"]) == 5 and
            [v["frame"] for v in data["run"]] == list(range(121)), "Invalid camera samples")
    hfov = 2 * math.atan(math.tan(math.radians(data["vertical_fov"]) / 2) * 16 / 9)
    require(abs(math.degrees(hfov) - data["horizontal_fov"]) < 1.e-5, "Field of view mismatch")
    parts = data["parts"]
    ids = []
    total = 0
    require(len(parts) == 15, "Expected 15 unique shoot meshes")
    counts = {"Ground": data["ground_triangles"], "Trunk": data["wood_triangles"]}
    for name, rows in parts.items():
        counts[name] = data["triangles"][name + ".firg"]
        total += counts[name] * len(rows)
        for index, position, quat, scale, *_ in rows:
            require(min(scale) > 0 and abs(sum(v*v for v in quat) - 1) < 1.e-6 and
                    all(map(math.isfinite, position + quat + scale)), f"Invalid shoot transform {index}")
            ids.append(index)
    require(sorted(ids) == list(range(7175)) and total == data["source_triangles"] == 1484215806,
            "Missing or duplicated shoot")
    for name, expected in counts.items():
        buf = memoryview((SRC / (name + ".bin")).read_bytes())
        nv, nt = struct.unpack_from("<II", buf)
        require(nt == expected and len(buf) == 8 + 32*nv + 12*nt and
                max(buf[8 + 32*nv:].cast("I")) < nv, f"Invalid geometry: {name}")
    return data


def save(asset):
    require(asset and u.EditorAssetLibrary.save_loaded_asset(asset, only_if_is_dirty=False),
            f"Could not save {asset}")


def load_texture(name):
    task = u.AssetImportTask()
    task.set_editor_property("automated", True)
    task.set_editor_property("filename", str(SRC / (name + ".png")))
    task.set_editor_property("destination_path", DST)
    task.set_editor_property("save", True)
    u.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    texture = u.EditorAssetLibrary.load_asset(DST + "/" + name)
    require(isinstance(texture, u.Texture2D), f"Texture import failed: {name}")
    if name.endswith(("_N", "_ORM")):
        kind = u.TextureCompressionSettings
        compression = kind.TC_NORMALMAP if name.endswith("_N") else kind.TC_MASKS
        texture.set_editor_property("compression_settings", compression)
        texture.set_editor_property("srgb", False)
        save(texture)
    return texture


def connect_bough_normals(mat, sample):
    """Point-sampled needles use geometric normals, as in treeMappedNormal."""
    edit = u.MaterialEditingLibrary

    def node(kind, x, y):
        result = edit.create_material_expression(mat, kind, x, y)
        require(result, f"Could not create {kind}")
        return result

    def wire(source, dest, index=0, output=""):
        names = edit.get_material_expression_input_names(dest)
        require(edit.connect_material_expressions(source, output, dest, names[index]),
                f"Cannot connect {source} to {dest} pin {index}")

    coords = node(u.MaterialExpressionTextureCoordinate, -1480, 185)
    total = node(u.MaterialExpressionAdd, -895, 165)
    for i, kind in enumerate((u.MaterialExpressionDDX, u.MaterialExpressionDDY)):
        delta = node(kind, -1290, 60 + i * 170)
        wire(coords, delta)
        length2 = node(u.MaterialExpressionDotProduct, -1080, 60 + i * 170)
        wire(delta, length2)
        wire(delta, length2, 1)
        wire(length2, total, i)
    flat = node(u.MaterialExpressionConstant3Vector, -660, 475)
    flat.set_editor_property("constant", u.LinearColor(0., 0., 1., 1.))
    choose = node(u.MaterialExpressionIf, -195, 158)
    choose.set_editor_property("const_b", 0.)
    choose.set_editor_property("equals_threshold", 1.e-20)
    wire(total, choose)
    wire(sample, choose, 2, "RGB")
    wire(flat, choose, 3)
    wire(flat, choose, 4)
    require(edit.connect_material_property(choose, "", u.MaterialProperty.MP_NORMAL), "Missing needle normals")


def material(name, texture=None):
    mat = u.AssetToolsHelpers.get_asset_tools().create_asset(name, DST, u.Material, u.MaterialFactoryNew())
    require(mat, f"Cannot create {name}")
    edit = u.MaterialEditingLibrary
    if texture is not None:
        usage = u.MaterialUsage
        for kind in (usage.MATUSAGE_INSTANCED_STATIC_MESHES, usage.MATUSAGE_NANITE,
                     usage.MATUSAGE_NANITE_ASSEMBLIES, usage.MATUSAGE_VOXELS):
            edit.set_base_material_usage(mat, kind, True)
        node = edit.create_material_expression(mat, u.MaterialExpressionTextureSample, -380, -50)
        node.set_editor_property("texture", load_texture(texture))
        output = "RGB"
        if texture == "boughs":
            mat.set_editor_property("two_sided", True)
        kinds = u.MaterialSamplerType
        normal = edit.create_material_expression(mat, u.MaterialExpressionTextureSample, -380, 230)
        normal.set_editor_property("texture", load_texture(texture + "_N"))
        normal.set_editor_property("sampler_type", kinds.SAMPLERTYPE_NORMAL)
        if texture == "boughs":
            connect_bough_normals(mat, normal)
        else:
            require(edit.connect_material_property(normal, "RGB", u.MaterialProperty.MP_NORMAL), "No normal map")
        masks = edit.create_material_expression(mat, u.MaterialExpressionTextureSample, -380, 510)
        masks.set_editor_property("texture", load_texture(texture + "_ORM"))
        masks.set_editor_property("sampler_type", kinds.SAMPLERTYPE_MASKS)
        prop = u.MaterialProperty
        for channel, target in (("R", prop.MP_AMBIENT_OCCLUSION), ("G", prop.MP_ROUGHNESS), ("B", prop.MP_METALLIC)):
            require(edit.connect_material_property(masks, channel, target), f"Missing ORM channel {channel}")
    else:
        node = edit.create_material_expression(mat, u.MaterialExpressionConstant3Vector, -380, -50)
        rgb = [((c/255 + .055)/1.055)**2.4 for c in (99, 91, 74)]
        node.set_editor_property("constant", u.LinearColor(*rgb, 1.0))
        output = ""
    require(edit.connect_material_property(node, output, u.MaterialProperty.MP_BASE_COLOR), "No base color")
    if texture is None:
        rough = edit.create_material_expression(mat, u.MaterialExpressionConstant, -280, 160)
        rough.set_editor_property("r", .64)
        require(edit.connect_material_property(rough, "", u.MaterialProperty.MP_ROUGHNESS), "No roughness")
    edit.recompile_material(mat)
    save(mat)
    return mat


def build_mesh(name, material_asset):
    raw = memoryview((SRC / (name + ".bin")).read_bytes())
    nv, nt = struct.unpack_from("<II", raw)
    u.log(f"Forest: building {name}, {nv} vertices and {nt} triangles")
    end = 8 + 32 * nv
    buffers = u.GeometryScriptSimpleMeshBuffers()
    # Set one array at a time so the largest template fits in memory.
    for prop, dtype, fmt in (("vertices", u.Vector, "<3f20x"), ("normals", u.Vector, "<12x3f8x"),
                             ("uv0", u.Vector2D, "<24x2f")):
        buffers.set_editor_property(prop, [dtype(*values) for values in struct.iter_unpack(fmt, raw[8:end])])
    buffers.set_editor_property("triangles", [u.IntVector(*t) for t in struct.iter_unpack("<III", raw[end:])])
    mesh, _ = u.GeometryScript_MeshEdits.append_buffers_to_mesh(u.DynamicMesh(), buffers)
    del buffers, raw
    require(mesh.get_triangle_count() == nt, f"Geometry Script dropped faces in {name}")
    opts = u.GeometryScriptCreateNewStaticMeshAssetOptions()
    opts.set_editor_property("enable_collision", False)
    opts.set_editor_property("enable_recompute_normals", False)
    opts.set_editor_property("enable_recompute_tangents", True)
    if name != "Ground":
        settings = u.MeshNaniteSettings()
        settings.set_editor_property("enabled", True)
        settings.set_editor_property("shape_preservation", u.NaniteShapePreservation.VOXELIZE)
        settings.set_editor_property("keep_percent_triangles", 1.0)
        opts.set_editor_property("enable_nanite", True)
        opts.set_editor_property("nanite_settings", settings)
    path = DST + "/" + ("Spruce" if name == "Trunk" else name)
    asset, outcome = u.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(mesh, path, opts)
    require(asset and outcome == u.GeometryScriptOutcomePins.SUCCESS, f"Asset creation failed: {name}")
    asset.set_material(0, material_asset)
    save(asset)
    if name != "Ground":
        verify_nanite(asset)
    return asset


def verify_nanite(asset):
    settings = asset.get_editor_property("nanite_settings")
    require(settings.get_editor_property("enabled") and settings.get_editor_property("shape_preservation")
            == u.NaniteShapePreservation.VOXELIZE, f"Missing Nanite voxelization on {asset.get_name()}")


def transform(row):
    _, pos, quat, scale, *_ = row
    xform = u.Transform()
    xform.set_editor_property("translation", u.Vector(*pos))
    xform.set_editor_property("rotation", u.Quat(*quat))
    xform.set_editor_property("scale3d", u.Vector(*scale))
    return xform


def build(data):
    version = u.SystemLibrary.get_engine_version()
    require(version.startswith("5.9."), f"Unreal Engine 5.9 required, found {version}")
    require(Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir())).resolve() == ROOT,
            "Open the Forest59 project")
    require(not RECEIPT.exists() and not u.EditorAssetLibrary.list_assets(DST, recursive=True),
            "Expected a clean /Game/Forest directory. Existing assets are protected.")
    u.NaniteShapePreservation.VOXELIZE
    bark = material("M_Bark", "bark")
    bough = material("M_Bough", "boughs")
    build_mesh("Ground", material("M_Ground"))
    base = build_mesh("Trunk", bark)
    assets = {}
    for name in data["parts"]:
        assets[name] = build_mesh(name, bough)
        gc.collect()
        u.SystemLibrary.collect_garbage()
    assemble(data, version, base, assets)


def assemble(data, version, base, assets):
    require(u.ForestMode.prepare_source_tree(base), "Could not configure the bare trunk before assembly")
    builder = u.NaniteAssemblyStaticMeshBuilder.begin_edit_static_mesh_assembly_build(base)
    require(builder, "Cannot start the Nanite Assembly")
    for name, rows in data["parts"].items():
        require(builder.add_assembly_parts(assets[name], [transform(row) for row in rows]),
                f"Failed to add {name} to assembly")
    assembly = builder.finish_assembly_build()
    require(assembly and assembly.get_path_name() == DST + "/Spruce.Spruce", "Unexpected assembly path")
    verify_nanite(assembly)
    save(assembly)
    receipt = {"engine": version, "source": data["instance_sha256"], "asset": assembly.get_path_name(),
               "templates": len(assets), "submitted_parts": sum(map(len, data["parts"].values()))}
    RECEIPT.parent.mkdir(exist_ok=True)
    RECEIPT.write_text(json.dumps(receipt, indent=2), encoding="utf-8")
    u.log(f"Forest assembly saved: {receipt}")


if __name__ == "__main__":
    import unreal as u
    build(verify())
