"""Build the seed-103 oak from the reduced scaffold and packed Sapling sheets."""
import numpy as np
from PIL import Image, ImageDraw
from scipy.ndimage import distance_transform_edt, gaussian_filter
from scipy.spatial import cKDTree

BARK = 'OWN_TREE_OAK_BARK'
LEAVES = 'OWN_TREE_OAK_LEAVES'


def branch_field(path):
    # Recover primary branch IDs from the paths that entered ManifoldMesher.
    points, owners, parents = [], [], []
    with path.open() as stream:
        for line in stream:
            parent, _, _, count = line.split()
            parent = int(parent)
            owner = 0 if parent < 0 else (len(parents) if parent == 0 else parents[parent])
            parents.append(owner)
            axis = np.array([list(map(float, next(stream).split()[:3])) for _ in range(int(count))])
            for a, b in zip(axis, axis[1:]):
                samples = np.linspace(a, b, max(2, int(np.linalg.norm(b-a) * 8)))
                points.extend(samples)
                owners.extend([owner] * len(samples))
    return cKDTree(points), np.asarray(owners)


def wind(field, pos):
    tree, ids = field
    owner = ids[tree.query(pos)[1]]
    radius = np.linalg.norm(pos[:, :2], axis=1)
    weight = np.clip((radius-1)/13, 0, 1) * np.clip((pos[:, 2]-2)/4, 0, 1)
    colour = np.zeros((len(pos), 4), np.uint8)
    colour[:, 0] = np.where(owner, weight*210, 0)
    colour[:, 1] = np.where(colour[:, 0], owner*97 % 255, 0)
    colour[:, 3] = 255
    return colour


def bark_uv(pos):
    # The right half of the sheet is reserved for the scar on the lower stem.
    x, y, z = pos.T
    return np.column_stack((.75 + x/12, 1 - (z+1)/7))


def textures(source, out, dds, cards, pilot):
    def load(name, size):
        return np.asarray(Image.open(source / name).resize((size, size), Image.Resampling.LANCZOS))

    leaf = Image.open(source / 'english_oak_cluster.png').convert('RGBA')
    atlas = Image.new('RGBA', (2048, 2048))
    rng = np.random.default_rng(103)
    for i in range(16):
        # Paired leaves fan out from a curved petiole. Upper rows carry mature sprays.
        spray = Image.new('RGBA', (512, 512))
        pen = ImageDraw.Draw(spray)
        bend = rng.uniform(-57, 57)
        stem = [(256 + bend*t*t, 494-335*t) for t in np.linspace(0, 1, 7)]
        pen.line(stem, (69, 58, 31, 255), 4)
        for j in range(7 + i % 2):
            side = (-1)**j
            t = j/7
            x, y = stem[round(t*6)]
            angle = side*rng.uniform(47, 76)*(1-.55*t)
            size = int(rng.uniform(184, 232))
            tile = leaf.resize((size, size)).rotate(angle, Image.Resampling.BICUBIC, expand=True)
            cx = x - np.sin(np.radians(angle))*size*.49
            cy = y - np.cos(np.radians(angle))*size*.44
            pen.line([(x, y), (cx, cy)], (66, 60, 30, 255), 3)
            spray.alpha_composite(tile, (round(cx-tile.width/2), round(cy-tile.height/2)))
        # Gutter around every tile keeps bilinear filtering off neighbouring stems.
        atlas.paste(spray.resize((492, 492), Image.Resampling.LANCZOS), (512*(i%4)+10, 512*(i//4)+10))
    sheet = np.asarray(atlas)
    alpha = sheet[:, :, 3].astype('f') / 255
    tones = np.array([[.26, .235, .53], [.33, .29, .6], [.42, .34, .56], [.56, .42, .61]])
    green = pilot.linear(sheet[:, :, :3]) * tones.repeat(512, axis=0)[:, None, :]
    cards.write_cutout(dds, pilot.encode, out / 'leaves-albedo.dds', green, alpha)
    # Relief follows the source veins and the rolled edges of each blade.
    mask = alpha > .5
    depth = distance_transform_edt(mask).astype('f')
    value = sheet[:, :, 1].astype('f') / 255
    veins = (value-gaussian_filter(value, 2))*mask
    relief = gaussian_filter(np.minimum(depth, 14)*.23 + 2.8*veins, .9)
    dy, dx = np.gradient(relief)
    normal = np.stack((-dx, -dy, np.ones_like(dx)), axis=2)
    normal /= np.linalg.norm(normal, axis=2, keepdims=True)
    dds.write_dds(out / 'leaves-normal.dds', normal, normal=True)
    rough = np.clip(.81 - .17*value - .3*veins, .46, .85)
    dds.write_dds(out / 'leaves-orm.dds', np.stack((1-.09*mask, rough, np.zeros_like(rough)), axis=2))
    dds.write_dds(out / 'bark-orm.dds', np.full((16, 16, 3), [1., .88, 0.]))

    wood = np.load(source / 'wood0.npz')
    p = wood['position']
    front = (p[:, 1] < .1) & (p[:, 2] < 6) & (abs(p[:, 0]) < 3)
    atlas = np.tile(load('oak.jpg', 512)/255., (4, 4, 1))
    row, col = np.mgrid[:2048, 1024:2048]
    dist, nearest = cKDTree(bark_uv(p[front])*2048).query(np.stack((col, row), axis=-1))
    pigment = wood['damage'][front][nearest]
    blend = pigment[:, :, 3:] * np.clip(2-dist[:, :, None]/20, 0, 1)
    atlas[:, 1024:] += (pilot.encode(pigment[:, :, :3])/255. - atlas[:, 1024:]) * blend
    dds.write_dds(out / 'bark-albedo.dds', atlas)
    normal = np.tile(load('oak_normal.jpg', 512)/127.5-1, (4, 4, 1))
    normal[:, :, 1] *= -1
    dds.write_dds(out / 'bark-normal.dds', normal, normal=True)


def shoots(bark, center, spacing):
    # Grow a short path to each occupied crown cell. Every edge goes towards
    # a strictly smaller scaffold distance, so each path ends on the wood.
    cells, group = np.unique(np.floor(center / spacing), axis=0, return_inverse=True)
    group = group.ravel()
    tips = np.zeros_like(cells)
    np.add.at(tips, group, center)
    tips /= np.bincount(group)[:, None]
    wood = bark['position']
    distance, anchor = cKDTree(wood).query(tips)
    lengths, candidates = cKDTree(tips).query(tips, k=16)
    cost = lengths + .65*distance[candidates]
    cost[distance[candidates] >= distance[:, None]] = np.inf
    parent = candidates[np.arange(len(tips)), cost.argmin(axis=1)]
    rooted = cost.min(axis=1) >= distance
    start = tips[parent].copy()
    start[rooted] = wood[anchor[rooted]]
    axis = tips-start
    axis /= np.maximum(np.linalg.norm(axis, axis=1, keepdims=True), 1e-8)
    side = np.cross(axis, np.where(abs(axis[:, 2:]) < .9, [0, 0, 1], [1, 0, 0]))
    side /= np.linalg.norm(side, axis=1, keepdims=True)
    angle = np.arange(3)[None, :, None] * (2*np.pi/3)
    normal = np.cos(angle)*side[:, None] + np.sin(angle)*np.cross(axis, side)[:, None]
    size = np.ones(len(tips))
    for i in np.argsort(-distance):
        if not rooted[i]:
            size[parent[i]] += size[i]
    radius = np.minimum(.085, .018*np.sqrt(size))
    rings = tips[:, None] + radius[:, None, None]*normal
    end = np.arange(len(tips)*3).reshape(-1, 3) + len(wood)
    base = end[parent].copy()
    base[rooted] = anchor[rooted, None]
    b, e = np.roll(base, -1, axis=1), np.roll(end, -1, axis=1)
    faces = np.stack((base, e, end), axis=-1).reshape(-1, 3)
    other = np.stack((base, b, e), axis=-1)[~rooted].reshape(-1, 3)
    bark['index'] = np.vstack((bark['index'], faces, other))
    bark['position'] = np.vstack((wood, rings.reshape(-1, 3)))
    bark['normal'] = np.vstack((bark['normal'], normal.reshape(-1, 3)))
    bark['uv'] = np.vstack((bark['uv'], np.tile([[0, .1], [.2, .2], [.4, .1]], (len(tips), 1))))
    return group, tips


def map_bark(bark, wood):
    # Split only UV seams, after attaching shoots to the welded scaffold.
    triangles = wood['index']
    corners = wood['position'][triangles]
    x, y, z = corners.mean(axis=1).T
    scar = (y < .1) & (z < 5.7) & (abs(corners[:, :, 0]).max(axis=1) < 2.95)
    uv = wood['uv'].astype(float) * [.125, -.125] + [.018, 0.]
    uv[scar] = bark_uv(corners[scar].reshape(-1, 3)).reshape(-1, 3, 2)
    if uv[:, :, 0].min() < 0 or uv[:, :, 0].max() > 1:
        raise ValueError('Bark coordinates outside the atlas')
    keys, remap = np.unique(np.column_stack((triangles.ravel(), uv.reshape(-1, 2))),
                            axis=0, return_inverse=True)
    source = keys[:, 0].astype(int)
    n = len(wood['position'])
    lookup = np.arange(len(bark['position'])) + len(source) - n
    lookup[source] = np.arange(len(source))
    shoots = lookup[bark['index'][len(triangles):]]
    bark['index'] = np.vstack((remap.reshape(-1, 3), shoots))
    bark['uv'] = np.vstack((keys[:, 1:], bark['uv'][n:]))
    for key in ('position', 'normal', 'colour'):
        bark[key] = np.vstack((bark[key][source], bark[key][n:]))


def unit(v):
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-8)


def crown(cards):
    # Rank original shoots by distance to local tufts. The same ordered sample
    # supplies all LODs, with stable lighting, tile choice and fold direction.
    rng = np.random.default_rng(103)
    centers = cards.mean(axis=1)
    buds = centers[rng.choice(len(cards), 1150, replace=False)]
    distance, patch = cKDTree(buds).query(centers)
    weight = .23 + np.exp(-.5*(distance/.86)**2)
    order = np.argsort(rng.exponential(size=len(cards))/weight)[:7950]
    c = centers[order]
    local = unit(c-buds[patch[order]])
    # Approximate exposure using neighbouring shoots above each spray.
    density = cKDTree(c).query_ball_point(c+[0, 0, 1.3], 2.25, return_length=True)
    exposure = np.clip(1-density/48 + .18*(c[:, 2]-15)/12, 0, 1)
    light = unit(.55*unit(c-[0, 0, 13]) + .58*local + [0, 0, .48])
    age = np.clip((3*exposure+rng.normal(0, .75, len(c))).round(), 0, 3)
    tile = np.column_stack((rng.integers(0, 4, len(c)), age))
    return cards[order], light, exposure, tile


def build(source):
    field = branch_field(source / 'axes')
    raw = np.load(source / 'cards.npy')
    cards, light, exposure, tile = crown(raw)
    for level, count in enumerate((7950, 5400, 1500)):
        wood = np.load(source / f'wood{level}.npz')
        p = wood['position']
        bark = dict(name=BARK, group='WOOD', cutout=False, two_sided=False,
                    position=p, normal=wood['normal'], index=wood['index'],
                    uv=np.zeros((len(p), 2)))
        selected = cards[:count]
        center = selected.mean(axis=1)
        group, tips = shoots(bark, center, (1.25, 1.65, 2.6)[level])
        bark['colour'] = wind(field, bark['position'])
        map_bark(bark, wood)
        scale = (len(raw)/count)**.46
        offset = (selected-center[:, None])*scale
        face = unit(np.cross(offset[:, 1]-offset[:, 0], offset[:, 2]-offset[:, 0]))
        # Fold along the existing diagonal without new vertices or draw calls.
        fold = np.array([1., -1., 1., -1.])[None, :, None]
        width = np.linalg.norm(offset[:, 1]-offset[:, 0], axis=1)
        pos = center[:, None] + offset + fold*face[:, None]*width[:, None, None]*.065
        normal = unit(light[:count, None] + .29*unit(offset) + .17*fold*face[:, None])
        uv = (tile[:count, None] + [[0, 1], [0, 0], [1, 0], [1, 1]]) / 4
        colour = wind(field, tips)[group]
        colour[:, 3] = 125 + 130*exposure[:count]
        colour = colour.repeat(4, axis=0)
        colour[:, 2] = np.tile([0, 255, 255, 0], count)
        indices = np.arange(count)[:, None, None]*4 + np.array([[0, 1, 2], [0, 2, 3]])
        leaves = dict(name=LEAVES, group='UNDEF', cutout=True, two_sided=True,
                      position=pos.reshape(-1, 3), normal=normal.reshape(-1, 3),
                      index=indices.reshape(-1, 3), colour=colour,
                      uv=uv.reshape(-1, 2))
        yield [bark, leaves]
