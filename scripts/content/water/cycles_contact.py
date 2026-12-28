"""Re-bake the lower jets with measured inflow and recorded Jivat poses."""
import argparse
import json
import math
import sys
import time
from pathlib import Path

import bpy
import numpy as np
from mathutils import Matrix, Vector

sys.path.insert(0, str(Path(__file__).parent))
from cycles_surface import particles_from
from stflip_run_blender import clear_scene, import_obj, make_box

START = 40
AXES = Matrix(((-1, 0, 0), (0, 0, -1), (0, 1, 0)))


def motion(path):
    events = [json.loads(line) for line in path.read_text().splitlines() if 'waterfall_' in line]
    bounds, = [r for r in events if r['kind'] == 'waterfall_barrel']
    rows = [r for r in events if r['kind'] == 'waterfall_motion']
    for i, row in enumerate(rows):
        if abs(row['elapsed_ms']-i*1000/30) > 1 or len(row['bodies']) != 1:
            raise ValueError(f'Expected a 30 Hz trace with one barrel at sample {i}')
    if len(rows) < 151:
        raise ValueError('Need five seconds of recorded motion')
    return bounds, rows


def convert(matrix, origin):
    m = Matrix(np.reshape(matrix, (4, 4)).T)
    return Matrix.Translation(AXES @ m.translation * .01 - origin) @ (AXES @ m.to_3x3()).to_4x4()


def pose(row, origin):
    return {name[6:]: convert(m, origin).translation for name, m in row['bones'].items()}


# Each tuple defines endpoints and the transverse radii of an anatomical segment.
def segments(p):
    yield p['PELVIS'], p['SPINE1'], .18, .145, 'coat'
    yield p['SPINE'], p['NECK'], .217, .148, 'coat'
    yield p['NECK'], p['HEAD'], .082, .08, 'skin'
    up = (p['HEAD']-p['NECK']).normalized()
    yield p['HEAD'], p['HEAD']+up*.171, .102, .113, 'head'
    for side in ('L ', 'R '):
        for a,b,r,material in [
            ('UPPERARM','FOREARM',.078,'coat'), ('FOREARM','HAND',.061,'leather'),
            ('HAND','FINGER0',.049,'skin'), ('THIGH','CALF',.11,'cloth'),
            ('CALF','FOOT',.081,'leather'), ('FOOT','TOE0',.074,'leather')]:
            yield p[side+a],p[side+b],r,r,material


def swimmer_mesh(p):
    verts, faces = [], []
    across = (p['R UPPERARM']-p['L UPPERARM']).normalized()
    for a,b,r,w,_ in segments(p):
        axis = (b-a).normalized()
        y = axis.cross(across).normalized()
        if y.length < .5:
            y = axis.orthogonal().normalized()
        x = y.cross(axis)
        base = len(verts)
        for j,(t,k) in enumerate(((-.14,.42),(.1,.98),(.65,1.),(1.13,.53))):
            for i in range(10):
                u = math.tau*i/10
                verts.append(a+(b-a)*t + k*(x*(r*math.cos(u))+y*(w*math.sin(u))))
                if j:
                    i0 = base+10*j+i
                    i1 = base+10*j+(i+1)%10
                    faces.append((i0-10, i1-10, i1, i0))
        faces.extend([tuple(range(base+9,base-1,-1)),tuple(range(base+30,base+40))])
    return verts,faces


def add_obstacle(name, trace, origin, rate=1, start=START):
    bounds, rows = trace
    if name == 'barrel':
        lo, hi = (Vector(bounds[k])*.01 for k in ('min_cm','max_cm'))
        bpy.ops.mesh.primitive_cylinder_add(vertices=24, radius=(hi.x-lo.x)/2,
                                            depth=hi.y-lo.y)
        obj = bpy.context.object
        obj.data.transform(Matrix.Translation((lo+hi)*.5) @ Matrix.Rotation(-math.pi/2,4,'X'))
        obj.rotation_mode = 'QUATERNION'
        for i,row in enumerate(rows):
            m = convert(row['bodies'][0]['transform'],origin)
            q = (m @ Matrix.Diagonal((-1., 1., 1., 1.))).to_quaternion()
            if q.dot(obj.rotation_quaternion)<0:
                q.negate()
            obj.location, obj.rotation_quaternion = m.translation,q
            for key in ('location','rotation_quaternion'):
                obj.keyframe_insert(key,frame=1+(start+i-1)*rate)
    elif name == 'swimmer':
        mesh = bpy.data.meshes.new('Moving body')
        v,f = swimmer_mesh(pose(rows[0],origin))
        mesh.from_pydata(v,[],f)
        obj = bpy.data.objects.new('Moving body',mesh)
        bpy.context.collection.objects.link(obj)
        obj.shape_key_add(name='Basis')
        keys = obj.data.shape_keys
        keys.use_relative = False
        for i,row in enumerate(rows):
            key = obj.shape_key_add(name=str(i),from_mix=False)
            key.interpolation = 'KEY_LINEAR'
            v,_ = swimmer_mesh(pose(row,origin))
            key.data.foreach_set('co',np.asarray(v,dtype=np.float32).ravel())
            keys.eval_time = key.frame
            keys.keyframe_insert('eval_time',frame=1+(start+i-1)*rate)
    else:
        raise ValueError(name)
    obj.stflip.role = 'OBSTACLE'
    obj.stflip.obstacle_animated = True
    return obj


def suspended_barrel(trace, origin, center):
    """Use the game barrel's actual pivot, pose format and dimensions for the probe."""
    bounds, recorded = trace
    rows = []
    pivot = AXES @ (Vector(bounds['min_cm'])+Vector(bounds['max_cm']))*.005
    def ramp(x):
        x = min(1., max(0., x))
        return x*x*(3-2*x)
    for i, row in enumerate(recorded):
        fraction = ramp((i-15)/24)-ramp((i-84)/24)
        target = Vector((center[0]+2.7*(1-fraction), center[1], 3.))
        translation = AXES.transposed() @ (target+origin-pivot)*100
        # Keep only values defined by this synthetic track. The original trace
        # also contains game velocities and depth that describe a different fall.
        matrix = [1,0,0,0, 0,1,0,0, 0,0,1,0, *translation,1]
        rows.append({'kind': row['kind'], 'elapsed_ms': row['elapsed_ms'],
                     'bodies': [{'transform': matrix, 'position_cm': list(translation)}]})
    return bounds, rows


def section(path, center, width, height, dx):
    with np.load(path) as data:
        p, v = particles_from(data), data['velocities'].astype(np.float32)
    select = (abs(p[:,2]-height)<.3) & (v[:,2]<-10)
    strips = []
    step = width/7
    for j in range(7):
        x = center+(j-3)*step
        mask = select & (abs(p[:,0]-x)<step*.5)
        if mask.sum() < 4:
            continue
        y = float(np.median(p[mask,1]))
        depth = mask.sum()*dx**3/(8*.6*step)
        strips.append((x-step/2,x+step/2,y-depth/2,y+depth/2,tuple(v[mask].mean(axis=0))))
    if not strips:
        raise ValueError(f'No incoming water in {path} at {height} m')
    return strips


def bake(directory, source, site, events, arm, mode, resolution, tension, rate, frames,
         sheet_scale=1., cfl=8., exchange=False):
    clear_scene()
    scene = bpy.context.scene
    scene.render.fps = 30*rate
    scene.frame_start,scene.frame_end = 1,1+(frames-1)*rate
    origin = Vector(json.loads((site/'site.json').read_text())['origin_blender_m'])
    cache = directory/'cache'
    patch = arm=='sheet'
    if mode=='probe' and arm!='barrel':
        raise ValueError('The suspended probe requires a barrel')
    if patch and mode!='control':
        raise ValueError('Sheet refinement has no obstacle')
    if sheet_scale <= 0 or (not patch and sheet_scale != 1.) or cfl <= 0:
        raise ValueError('Invalid sheet calibration or CFL target')
    cache.mkdir(parents=True,exist_ok=False)
    center = 1.45 if arm=='barrel' else -5.3
    if patch:
        lower,upper = (-6.5,-8.8,8.),(-4.1,-3.6,12.8)
        height,width = 12.,2.15
    else:
        floor = -4.55 if arm=='barrel' else -2.35
        lower,upper = (center-3.45,-15,floor),(center+3.45,-2.8,8.1)
        height,width = 7.,4.55
        pool = make_box('Lake',(lower[0]+.2,-14.7,floor+.2),(upper[0]-.2,-3,0))
        pool.stflip.role = 'LIQUID'
    domain = make_box('Lower jet',lower,upper)
    if patch:
        drain = make_box('Drain',(lower[0],lower[1],8.),(upper[0],upper[1],8.4))
    else:
        drain = make_box('Drain',lower,(upper[0],-13.6,1.3))
    drain.stflip.role = 'OUTFLOW'
    drain.stflip.outflow_mode = 'VOLUME'
    rock = import_obj(site/'collider_rock.obj','Cliff')
    rock.stflip.role = 'OBSTACLE'
    solid = rock.modifiers.new('Stone','SOLIDIFY')
    solid.thickness = .6
    solid.offset = -1.
    solid.use_even_offset = True
    dx = json.loads((source/'cache/stflip_meta.json').read_text())['dx']
    inlet = [section(source/'cache'/f'stflip_{i:06}.npz',center,width,height,dx)
             for i in range(75, 75+frames)]
    if sheet_scale != 1.:
        # Match measured discharge at different resolutions without changing jet speed.
        inlet = [[(a,b,(y+z-(z-y)*sheet_scale)/2,(y+z+(z-y)*sheet_scale)/2,v)
                  for a,b,y,z,v in sample] for sample in inlet]
    # Register a source with the Blender operator. At each frame, replace the
    # source cells using the moving cross section in solver-local coordinates.
    x0,x1,y0,y1,velocity = inlet[0][len(inlet[0])//2]
    obj = make_box('Jet',(x0,y0,height),(x1,y1,height+.6))
    obj.stflip.role = 'INFLOW'
    obj.stflip.inflow_velocity_mode = 'UNIFORM'
    obj.stflip.inflow_velocity = velocity
    if mode!='control':
        trace = motion(events)
        if mode=='probe':
            trace = suspended_barrel(trace,origin,(center,-6.5))
            with (directory/'probe.jsonl').open('w') as stream:
                for row in [trace[0],*trace[1]]:
                    print(json.dumps(row),file=stream)
        add_obstacle(arm,trace,origin,rate)
    scene.frame_set(1)
    st = scene.stflip
    st.domain = domain
    st.resolution = resolution
    st.surface_tension = tension
    st.cfl_target = cfl
    st.pcg_tolerance = .0005
    st.particles_per_cell = 8
    st.transfer = 'apic'
    st.pressure_solver = 'multigrid'
    st.st_enabled = True
    # The unoccupied barrel region is also the optical control for the probe.
    st.whitewater = mode != 'control' or patch or arm=='barrel'
    st.sparse = False
    st.whitewater_max = 45000 if arm=='barrel' and mode!='contact' else 90000
    st.backend = 'cuda'
    st.create_surface = False
    st.cache_dir = str(cache.resolve())
    (directory/'inlet.json').write_text(json.dumps({
        'source': str(source.resolve()), 'height_m': height,
        'arm': arm, 'mode': mode, 'rate': rate,
        'strips': inlet,
    }, default=float))
    bpy.ops.wm.save_as_mainfile(filepath=str((directory/'contact.blend').resolve()))
    t = time.monotonic()
    # ST-FLIP 0.24 evaluates even immutable cliff triangles on every moving
    # obstacle update. Cache their grids only for this fixed-domain bake.
    from bl_ext.user_default.st_flip.addon import voxelize
    original = voxelize.solid_sdfs_from_objects
    stationary = None

    def sampled(objects, depsgraph, origin, dx, dims):
        nonlocal stationary
        if rock not in objects:
            return original(objects,depsgraph,origin,dx,dims)
        if stationary is None:
            stationary = original([rock],depsgraph,origin,dx,dims)
        animated = [o for o in objects if o != rock]
        if not animated:
            return stationary
        moving = original(animated,depsgraph,origin,dx,dims)
        return tuple(np.minimum(a,b) for a,b in zip(stationary,moving))

    from bl_ext.user_default.st_flip.stflip.solver import STFLIPSolver
    advance = STFLIPSolver.step_frame
    dims, spacing, base = voxelize.domain_grid(domain,resolution)
    axes = [offset+(np.arange(n)+.5)*spacing for offset,n in zip(base,dims)]
    budget = None
    def step(solver):
        nonlocal budget
        if exchange and budget is None:
            from cycles_exchange import Budget
            budget = Budget(solver,base)
        index = min(int(round(solver.time*30)),frames-1)
        # ST-FLIP 0.24 exposes add_inflow but has no replace operation.
        # The local domain owns only this one bank of sources.
        solver._inflows.clear()
        solver._next_source = 1
        for left,right,front,back,velocity in inlet[index]:
            bounds = ((left,right),(front,back),(height,height+.6))
            masks = [(a>=lo)&(a<hi) for a,(lo,hi) in zip(axes,bounds)]
            cells = masks[0][:,None,None]&masks[1][None,:,None]&masks[2][None,None,:]
            if cells.any():
                solver.add_inflow(cells,velocity)
        if not solver._inflows:
            raise ValueError(f'Empty inlet at sample {index}')
        result = advance(solver)
        if budget is not None:
            budget.save(directory,1+round(solver.time*30*rate))
        return result

    STFLIPSolver.step_frame = step
    voxelize.solid_sdfs_from_objects = sampled
    try:
        bpy.ops.stflip.bake()
    finally:
        STFLIPSolver.step_frame = advance
        voxelize.solid_sdfs_from_objects = original
    if str(st.bake_state)!='COMPLETE' or st.bake_error:
        raise RuntimeError(f'{st.bake_state} {st.bake_error}')
    print('Bake seconds', time.monotonic()-t,flush=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    for arg in ('directory','source','site','events'):
        parser.add_argument(arg,type=Path)
    parser.add_argument('arm', choices=('barrel','swimmer','sheet'))
    parser.add_argument('mode', choices=('control','contact','probe'))
    parser.add_argument('--resolution', type=int, default=68)
    parser.add_argument('--tension', type=float, default=0.)
    parser.add_argument('--sheet-scale', type=float, default=1.)
    parser.add_argument('--exchange',action='store_true')
    parser.add_argument('--cfl', type=float, default=8.)
    parser.add_argument('--rate', type=int, choices=(1,2,4), default=1)
    parser.add_argument('--frames', type=int, choices=range(2,190), default=189, metavar='N')
    bake(**vars(parser.parse_args(sys.argv[sys.argv.index('--')+1:])))
