"""Generate sealed chambers and an aperture control in one standalone package."""
import json
from pathlib import Path
import shutil
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / 'scripts'))
from build_ashvale_world import _MeshBuilder, _pack_glb, _write_png_rgba
from gothic_world_builder import build_world_python


def build(dest):
    game = dest/'empty_game'
    shutil.copytree(ROOT/'mods/examples/empty_game', game)
    content = game/'content'
    room = _MeshBuilder('Rooms', 0)
    red = _MeshBuilder('Red', 1)
    script = ['deterministic on', 'seed 73013', 'overlay off', 'ui off', 'view hide animated morph pfx',
              'set time 22 0']
    for index, name in enumerate(('wall', 'thin', 'door', 'floor')):
        x = -8*index  # importer mirrors X
        h = 6 if index==3 else 3
        room.add_box(x,-.1,0,6,.2,6)
        room.add_box(x,h+.1,0,6,.2,6)
        for z in (-2.9,2.9):
            room.add_box(x,h/2,z,6,h,.2)
        room.add_box(x+2.9,h/2,0,.2,h,6)
        red.add_box(x-2.9,h/2,0,.2,h,6)
        # Overlap the outer walls so a crack cannot expose the opposite room.
        if index==3:
            room.add_box(x,3.125,0,5.8,.10,5.8)
        elif index==2:
            for dx in (-1.75,1.75):
                room.add_box(x+dx,1.5,.125,2.3,3.1,.20)
            room.add_box(x,2.6,.125,1.2,.9,.20)
        else:
            room.add_box(x,1.5,.125,5.8,3.1,.20 if index==0 else .04)

        a = 800*index
        if index==3:
            bright = f'{a} 500 -180 {a+155} 320 155'
            dark = f'{a} 115 -170 {a+155} 305 150'
            side = f'{a+125} 145 -140 {a+222} 305 150'
        else:
            bright = f'{a} 145 242 {a+122} 205 23'
            dark = f'{a} 145 -239 {a+122} 205 0'
            side = f'{a+120} 155 -200 {a+212} 230 0'
        script += [f'cam at {bright}', 'wait 6000', f'shot {name}-lit', 'wait 300', f'cam at {dark}',
                   'wait 8000', f'shot {name}-on1', 'wait 5000', f'shot {name}-on2',
                   f'cam fly {side} 800', 'wait 5500', f'shot {name}-side',
                   f'cam fly {dark} 800', 'wait 8500', f'shot {name}-move1',
                   'wait 5000', f'shot {name}-move2', 'wait 10000', f'shot {name}-off1',
                   'wait 6000', f'shot {name}-off2', 'wait 300']
    for mode in ('gi','pt'):
        lines = list(script)
        if mode=='pt':
            lines.insert(5,'toggle pathtrace')
        (dest/f'{mode}.bench').write_text('\n'.join(lines)+'\n')
    materials, images, textures = [], [], []
    for i, (name, rgb) in enumerate((('NEUTRAL', (108,108,108)), ('WARM', (135,62,54)))):
        _write_png_rgba(content/'textures'/(name+'.PNG'),16,16,[bytes((*rgb,255))*16]*16)
        images.append({'uri':name+'.TGA'})
        textures.append({'source':i})
        materials.append({'name':name,'pbrMetallicRoughness':{'baseColorTexture':{'index':i},
                                                               'baseColorFactor':[1,1,1,1]}})
    world = content/'worlds/meadow'
    with tempfile.TemporaryDirectory(dir=dest) as tmp:
        glb = _pack_glb(Path(tmp)/'meadow.glb',materials,[room,red],
                        [{'name':'START','translation':[0,.1,-2]}],textures,images)
        build_world_python(glb,world,mod_id='empty_game')
    manifest = world/'world.json'
    data = json.loads(manifest.read_text())
    data['lights'] = [{'key':'probe_lamp','name':'probe_lamp','pos':[0,150,125],
                       'range':550,'color':[16,16,16]}]
    manifest.write_text(json.dumps(data,indent=2)+'\n')


if __name__=='__main__':
    build(Path(sys.argv[1]))
