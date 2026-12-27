"""Blender background extraction of the Heartwood clearing reference, seed 103."""
import sys
from pathlib import Path

import bpy
import numpy as np


def array(collection, key, width, dtype=np.float32):
    data = np.empty((len(collection), width), dtype)
    collection.foreach_get(key, data.ravel())
    return data


def positions(mesh):
    return array(mesh.vertices, 'co', 3)


out = Path(sys.argv[sys.argv.index('--') + 1])
out.mkdir(parents=True, exist_ok=True)
source = Path(bpy.data.filepath).parent
axes = (source / 'extended').read_text()
(out / 'axes').write_text(axes)
for name in ('english_oak_cluster.png', 'oak.jpg', 'oak_normal.jpg'):
    (out / name).write_bytes(bpy.data.images[name].packed_file.data)

objects = bpy.context.scene.objects
cards = []
for name in ('leaves', 'Bough foliage'):
    mesh = objects[name].data
    indices = array(mesh.loops, 'vertex_index', 1, np.int32).reshape(-1, 4)
    cards.append(positions(mesh)[indices])
np.save(out / 'cards.npy', np.concatenate(cards))

obj = objects['MTree | C scaffold']
bpy.context.view_layer.objects.active = obj
for level, target in enumerate((21500, 11500, 2800)):
    mod = obj.modifiers.new('Reduce scaffold', 'DECIMATE')
    mod.ratio = target / len(obj.data.vertices)
    mod.use_collapse_triangulate = True
    bpy.ops.object.modifier_apply(modifier=mod.name)
    mesh = obj.data
    mesh.calc_loop_triangles()
    np.savez(out / f'wood{level}.npz', position=positions(mesh),
             normal=array(mesh.vertices, 'normal', 3),
             index=array(mesh.loop_triangles, 'vertices', 3, np.int32),
             uv=array(mesh.uv_layers.active.data, 'uv', 2)[array(mesh.loop_triangles, 'loops', 3, np.int32)],
             damage=array(mesh.color_attributes['wood'].data, 'color', 4))
    print(level, len(mesh.vertices), len(mesh.loop_triangles), flush=True)
