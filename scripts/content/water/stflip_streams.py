"""Transport samples for separate falling jets, in Gothic centimetres and seconds."""
import numpy as np


def source_ids(ids, run):
    """Keep one flow budget per lip when the solver uses several emitters."""
    inflows = run.get("inflows", [])
    if not inflows or "lip" not in inflows[0]:
        return ids
    # The bake records usable emitters in solver order.
    if ids.max(initial=0) > len(inflows):
        raise ValueError("Unknown ST-FLIP source")
    return np.asarray([0]+[i["lip"] for i in inflows], dtype=np.int32)[ids.clip(min=0)]


def extract_streams(points, velocities, sources, origin, top, fps):
    # The guide only sets section heights, approximate arrival times and
    # rejection bounds for recirculating pool water. No lateral sorting.
    origin = np.asarray(origin)
    tracks = []
    for source in np.unique(sources):
        mask = (sources == source) & (velocities[:, 2] < -1.) & (points[:, 2] > 0)
        p, v = points[mask], velocities[mask]
        if len(p) < 100:
            raise ValueError(f"Insufficient falling samples for source {source}")
        edges = np.linspace(min(top, np.percentile(p[:, 2], 99.8)), 0, 49)
        path = []
        for high, low in zip(edges, edges[1:]):
            section = (p[:, 2] <= high) & (p[:, 2] > low)
            if not section.any():
                raise ValueError(f"Missing cross section for source {source}")
            xy = p[section, :2]
            center = np.median(xy, axis=0)
            x, z = -100*(center+origin[:2])
            y = 100*(origin[2]+(high+low)*.5)
            speed = float(-np.median(v[section, 2])*100)
            radius = max(1., 100*np.percentile(np.linalg.norm(xy-center, axis=1), 98))
            t = 0 if not path else path[-1][0]+2*(path[-1][2]-y)/(path[-1][4]+speed)
            path.append([t, x, y, z, speed, radius])
        end = path[-1].copy()
        end[0] += (end[2]-100*origin[2])/end[4]
        end[2] = 100*origin[2]
        path.append(end)
        tracks.append(dict(source=int(source), lanes=[np.asarray(path).round(5).tolist()]))
    return dict(format=2, fps=fps, streams=tracks)


def pool_grid(obj, center, radius, origin):
    """Rasterize the lower water triangles, in the same orientation as world XZ."""
    cell = max(.12, radius / 28)
    zz, xx = np.mgrid[-32:33, -32:33] * -cell
    grid = np.stack([xx+center[0], zz+center[1]], axis=-1)
    vertices, faces = [], []
    if obj.is_file():
        for line in obj.read_text().splitlines():
            if line.startswith("v "):
                vertices.append([float(v) for v in line.split()[1:3]])
            if line.startswith("f "):
                faces.append([int(t.split("/")[0])-1 for t in line.split()[1:]])
    wet = np.zeros(xx.shape, bool)
    for a, b, c in np.asarray(vertices)[faces] if faces else ():
        matrix = np.stack([b-a, c-a])
        if abs(np.linalg.det(matrix)) < 1.e-8:
            continue
        coords = (grid-a) @ np.linalg.inv(matrix)
        wet |= (coords.min(axis=-1) >= -1.e-5) & (coords.sum(axis=-1) <= 1.00001)
    if not wet.any():
        raise ValueError("No lower lake geometry in the impact grid")
    pool = [-100*(center[0]+origin[0]), 100*origin[2], -100*(center[1]+origin[1]), 100*cell]
    return pool, "".join(map(str, wet.astype(int).flat))


def falling_mask(track, pos, ids, vel, origin):
    # Recirculating pool particles retain the ID of their original source.
    # Select the descending jet by its local speed and section footprint.
    lanes = np.asarray(track["lanes"])
    y = 100*(pos[:, 2]+origin[2])
    levels = lanes[:, :, 2].mean(axis=0)
    level = np.searchsorted(-.5*(levels[:-1]+levels[1:]), -y)
    speed = np.median(lanes[:, :, 4], axis=0)[level]
    xy = -100*(pos[:, :2]+origin[:2])
    base = lanes[:, :, [1, 3]]
    reach = lanes[0,level,5,None]+125
    lower = base[0,level]-reach
    upper = base[0,level]+reach
    return ((ids == track["source"]) & (vel[:, 2] < -np.maximum(1., speed*.005)) &
            (xy >= lower).all(axis=1) & (xy <= upper).all(axis=1))


def sections(track, pos, ids, vel, spray, origin, cell, previous):
    """Segment a measured XZ slice, then resolve peaks within each connected jet."""
    from scipy.ndimage import label
    from scipy.spatial.distance import cdist

    path = np.asarray(track["lanes"])[0]
    falling = falling_mask(track, pos, ids, vel, origin)
    height = 100*(pos[:, 2]+origin[2])
    mask = falling & (pos[:, 2] > 0) & (height < path[0, 2]+(path[0, 2]-path[1, 2])*.5)
    xyz = (pos[mask]+origin)[:, [0, 2, 1]]*[-100, 100, -100]
    velocity = vel[mask][:, [0, 2, 1]]*[-100, 100, -100]
    cuts = -.5*(path[:-2, 2]+path[1:-1, 2])
    levels = np.searchsorted(cuts, -xyz[:, 1])
    indices = np.argsort(levels)
    jet = []
    active = []
    for j, sel in enumerate(np.split(indices, np.searchsorted(levels[indices], np.arange(1,len(path)-1)))):
        if not len(sel):
            jet.append(None)
            active.append(set())
            continue
        x = xyz[sel][:, [0, 2]]
        v = velocity[sel]
        # Downward flux through a horizontal plane, for equal-volume particles.
        weight = -v[:, 1]
        grid = np.floor(x/cell).astype(int)
        lo = grid.min(axis=0)
        ix = tuple((grid-lo).T)
        counts = np.zeros(grid.max(axis=0)-lo+1)
        np.add.at(counts, ix, weight)
        labels, _ = label(counts > 0, np.ones((3,3)))
        group = labels[ix]
        total = np.bincount(group, weight)
        main = total.argmax()
        components = np.flatnonzero(total >= .05*weight.sum())
        # Require a second observation within a cell of an independent jet.
        valid = [main]
        support = set()
        for k in components:
            cells = np.argwhere(labels == k)+lo
            support.update(map(tuple, cells))
            if k != main and previous and any(tuple(c) in previous[j] for c in cells):
                valid.append(k)
        active.append(support)
        rows = []
        regions = []
        for k in valid:
            keep = group == k
            points, w, speeds = x[keep], weight[keep], v[keep]
            # Seed on the densest cell, then resolve uncovered density peaks.
            # Never place a centroid in a dry cell between disconnected peaks.
            cells = np.argwhere(labels == k)
            density = counts[tuple(cells.T)]
            centers = (cells+lo+.5)*cell
            regions.append(centers)
            seeds = [centers[density.argmax()]]
            dist = cdist(centers, seeds, "sqeuclidean")[:, 0]
            limit = max(1, round(len(track["lanes"])*total[k]/total[valid].sum()))
            for _ in range(1, limit):
                n = (density*dist).argmax()
                if dist[n] < cell*cell:
                    break
                seeds.append(centers[n])
                dist = np.minimum(dist, cdist(centers, seeds[-1:], "sqeuclidean")[:, 0])
            centers = np.asarray(seeds)
            for _ in range(3):
                cluster = cdist(points, centers, "sqeuclidean").argmin(axis=1)
                mass = np.bincount(cluster, w, minlength=len(centers))
                centers = np.stack([np.bincount(cluster, w*q, minlength=len(centers))
                                    for q in points.T], axis=1)/mass.clip(min=1e-6)[:, None]
            for i in np.flatnonzero(mass):
                take = cluster == i
                weights = w[take]/mass[i]
                offset = points[take]-centers[i]
                cov = (offset.T*weights) @ offset
                eig, axes = np.linalg.eigh(cov)
                minor, major = np.clip(2.1*np.sqrt(eig.clip(min=0)), 4., 65.)
                # A few distant droplets must not stretch a sheet all the way
                # across a dry region. Export them in the spray pass instead.
                major = min(major, 3.*minor)
                angle = np.arctan2(*axes[::-1, 1])
                vel3 = weights @ speeds[take]
                center = centers[i]
                if (offset**2).sum(axis=1).min() > cell**2:
                    center = points[take][(offset**2).sum(axis=1).argmin()]
                rows.append([*center, major, 0., minor, angle, *vel3, mass[i]])
        # Track the occupied footprint as well as the peak centres. Near
        # confluences a fitted trajectory may otherwise bridge a dry slit.
        jet.append((np.asarray(rows), regions))
    # Secondary particles are a local aeration proxy only.
    from scipy.spatial import cKDTree
    cloud = cKDTree((spray+origin)[:, [0, 2, 1]]*[-100, 100, -100])
    for j, rows in enumerate(jet):
        if rows is None:
            continue
        rows = rows[0]
        points = np.column_stack((rows[:, 0], np.full(len(rows),path[j, 2]), rows[:, 1]))
        bubbles = cloud.query_ball_point(points, 36., return_length=True)
        rows[:, 3] = np.clip(.06+.43*j/len(path)+.31*(1-np.exp(-bubbles/9))+
                             .14*(1-rows[:, 4]/rows[:, 2]), 0., 1.)
    return jet, active


def transport(track, samples, fps, overlap, cell=22.5):
    """Follow each release through its future sections, with a fixed mass budget."""
    from scipy.optimize import linear_sum_assignment
    from scipy.spatial.distance import cdist

    path = np.asarray(track["lanes"])[0]
    n = len(track["lanes"])
    frames = len(samples)-overlap
    data = np.zeros((n,len(path),frames,10))
    def allocate(rows):
        # Each peak gets its flux quota of whole parcels. A peak may feed
        # multiple downstream branches, all carrying their original mass.
        quota = rows[:,9]/rows[:,9].sum()*n
        copies = np.floor(quota).astype(int)
        residual = quota-copies
        # Prefer uncovered outer branches to redundant samples in the core.
        distance = cdist(rows[:,:2], rows[:,:2])
        for _ in range(n-copies.sum()):
            nearest = distance[:,copies>0].min(axis=1) if copies.any() else np.ones(len(rows))
            k = (residual*(1+nearest/25)).argmax()
            copies[k] += 1
            residual[k] = 0
        points = np.repeat(rows, copies, axis=0)
        points[:,9] /= np.repeat(copies, copies)
        return points

    for j, section in enumerate(path[:-1]):
        t = round(section[0]*fps)
        for f in range(frames):
            frame = (f+t)%frames
            rows = samples[frame][j]
            if rows is None:
                # A fully dry slice interrupts this release. Never invent an
                # impact or a contact on the far side of missing measurements.
                continue
            rows, regions = rows
            footprint = np.concatenate(regions)
            points = allocate(rows)
            if frame < overlap and samples[frame+frames][j] is not None:
                tail = allocate(samples[frame+frames][j][0])
                tail = tail[linear_sum_assignment(cdist(points[:,:2], tail[:,:2]))[1]]
                blend = .5+.5*np.cos(np.pi*frame/overlap)
                # Interpolate close pairs only. An isolated jet switches at
                # the seam instead of travelling through the intervening air.
                near = np.linalg.norm(tail[:,:2]-points[:,:2], axis=1) < tail[:,2]+points[:,2]
                tail[:,5] += np.pi*np.rint((points[:,5]-tail[:,5])/np.pi)
                points += (tail-points)*np.where(near,blend,float(blend>.5))[:,None]
            if j:
                prev = data[:,j-1,f]
                predicted = prev[:, :2]+prev[:, [6,8]]*(section[0]-path[j-1,0])
                cost = cdist(predicted,points[:, :2],"sqeuclidean")
                if f:
                    cost += .15*cdist(data[:,j,f-1,:2],points[:, :2],"sqeuclidean").clip(max=10000)
            elif f:
                cost = cdist(data[:,j,f-1,:2],points[:, :2],"sqeuclidean")
            else:
                cost = np.zeros((n,n))
            matched = points[linear_sum_assignment(cost)[1]]
            if j:
                # A newly merged peak or a missing thin tail must not pull a
                # detached jet back across metres of air in a single tick.
                dt = section[0]-path[j-1,0]
                error = matched[:,:2]-predicted
                length = np.linalg.norm(error,axis=1,keepdims=True)
                limit = 150.*dt
                matched[:,:2] = predicted+error*np.minimum(1.,limit/length.clip(min=.001))
                detached = length[:,0] > 2*matched[:,2]+limit
                matched[detached,6:9] = prev[detached,6:9]
                matched[detached,7] = -section[4]
                matched[detached,2:6] = prev[detached,2:6]
                matched[detached,2] *= .94
                matched[detached,4] *= .94
            # Bound a drifting parcel by measured wet cells. Distribute the
            # correction upstream in flight time to avoid a kink at the split.
            distance = cdist(matched[:,:2],footprint)
            nearest = footprint[distance.argmin(axis=1)]
            delta = nearest-matched[:,:2]
            if j:
                dry = distance.min(axis=1)>cell*.72
                delta[~dry] = 0.
                back = max(0,j-8)
                fade = (path[back:j,0]-path[back,0])/(path[j,0]-path[back,0])
                data[:,back:j,f,:2] += delta[:,None,:]*fade[None,:,None]
                matched[:,:2] += delta
            data[:,j,f] = matched
    anchors = np.zeros(data.shape[:3], dtype=bool)
    # Each sustained component must retain a carrier even if it has
    # rejoined another one by the time the next section is sampled.
    for j, section in enumerate(path[:-1]):
        for f in range(frames):
            sample = samples[(f+round(section[0]*fps))%frames][j]
            if sample is None or len(sample[1])<2:
                continue
            regions = sample[1]
            if len(regions)>n:
                raise ValueError("Too many separate jets for the available carriers")
            packets = data[:,j,f]
            xy = packets[:,:2]
            distances = [cdist(xy, region) for region in regions]
            cost = np.stack([d.min(axis=1) for d in distances])
            # One-to-one assignment protects a small offshoot from being
            # consumed by the closer, denser neighbour.
            owner = cost.argmin(axis=0)
            groups, slots = linear_sum_assignment(cost)
            owner[slots] = groups
            anchors[slots[groups>0],j,f] = True
            for k,distance in enumerate(distances):
                take = owner == k
                nearest = regions[k][distance[take].argmin(axis=1)]
                if k:
                    # Keep one representative near the core. Tracking the
                    # nearest edge instead lets the whole jet drift inwards.
                    region = regions[k]
                    core = np.linalg.norm(region-region.mean(axis=0),axis=1).argmin()
                    nearest[np.flatnonzero(take)==slots[k]] = region[core]
                delta = nearest-xy[take]
                correction = np.linalg.norm(delta,axis=1)
                xy[take] += delta*np.clip(1.-.4*cell/correction.clip(min=.001),0.,1.)[:,None]
                # Reduce the width of an edge parcel near another component.
                # Its mass stays constant, so the optical density increases.
                other = np.concatenate([cells for i,cells in enumerate(regions) if i!=k])
                radius = .4*cdist(xy[take],other).min(axis=1)
                packets[take,2] = np.minimum(packets[take,2],radius)
                packets[take,4] = np.minimum(packets[take,4],radius)
    data[:,-1] = data[:,-2]
    dt = path[-1,0]-path[-2,0]
    data[:,-1,:,:2] += data[:,-1,:,6:9:2]*dt
    pos = data[:,:,:,:2]
    # Limit transverse correction in both directions of flight time. This
    # prevents a transient satellite from pulling a carrier across the gap
    # in one section when there is no physically continuous route to it.
    for direction in (-1,1):
        steps = range(len(path)-1) if direction>0 else range(len(path)-2,-1,-1)
        for j in steps:
            dt = path[j+1,0]-path[j,0]
            src = j+int(direction<0)
            dst = src+direction
            speed = data[:,j,:,6:9:2]
            predicted = pos[:,src]+direction*speed*dt
            error = pos[:,dst]-predicted
            length = np.linalg.norm(error,axis=2,keepdims=True)
            # Allow more correction downstream as the jet fans out.
            limit = (260. if direction<0 else 520.)*dt
            adjust = error*np.maximum(0.,1.-limit/length.clip(min=.001))
            if direction<0:
                adjust[anchors[:,dst]] = 0.
            pos[:,dst] -= adjust
    # Match entire trajectories before blending successive release phases.
    # An isolated jet must not swap places with its neighbour halfway down.
    for f in range(1,frames):
        cost = cdist(pos[:,:,f-1].reshape(n,-1),pos[:,:,f].reshape(n,-1))
        data[:,:,f] = data[linear_sum_assignment(cost)[1],:,f]
    # Derive the velocity used by collisions and streaks from the fitted path.
    data[:,:,:,[6,8]] = np.gradient(pos,path[:,0],axis=1)
    # All branches reference a single release clock. The same flux travels
    # through every downstream section, including redirected free flight.
    weights = data[:,0,:,9].copy()
    weights[:,np.any(data[:,:,:,9] == 0, axis=(0,1))] = 0
    if not weights.any():
        raise ValueError(f"No continuous trajectory for source {track['source']}")
    weights = (np.roll(weights,1,axis=1)+2*weights+np.roll(weights,-1,axis=1))*.25*(weights>0)
    weights *= 12/weights.sum(axis=0).mean()
    data[:,:,:,9] = weights[:,None,:]
    data[:,:,:,0] -= path[None,:,None,1]
    data[:,:,:,1] -= path[None,:,None,3]
    # Preserve the measured flow curve for inspection and pack validation.
    track["hits"] = np.column_stack((np.zeros((frames,2)),weights.sum(axis=0)/12)).tolist()
    return data


def write_profiles(streams, frames, origin, output, cell=.225, overlap=0):
    tracks = streams["streams"]
    previous = [None]*len(tracks)
    recorded = [[] for _ in tracks]
    for track in tracks:
        # Assign a bounded number of parcels to the measured width of this lip.
        guide = np.asarray(track["lanes"]).mean(axis=0)
        if streams["format"] == 1:
            guide[:,5] = np.max(np.linalg.norm(np.asarray(track["lanes"])[:,:,[1,3]]-
                                                guide[None,:,[1,3]],axis=2),axis=0)+90
        count = int(np.clip(np.ceil(guide[0,5]/11), 8, 24))
        track["lanes"] = [guide.tolist()]*count
    for p, ids, v, w in frames:
        for i, track in enumerate(tracks):
            jet, previous[i] = sections(track, p, ids, v, w, np.asarray(origin), cell*100, previous[i])
            recorded[i].append(jet)
    data = np.concatenate([transport(t, a, streams["fps"], overlap, cell*100) for t,a in zip(tracks,recorded)])
    if not np.isfinite(data).all():
        raise ValueError("Non-finite waterfall profile")
    streams.update(format=2, frames=data.shape[2])
    data.astype("<f4").tofile(output)


def sample_spray(w, origin, tracks, previous, fps):
    """Balance live droplets across lips, heights and whitewater classes."""
    from scipy.spatial import cKDTree
    rows = np.zeros((1536,8), dtype=np.float32)
    # Bubbles (1) contribute to aeration but cannot be airborne droplets.
    good = np.flatnonzero((w["pos"][:,2] > .04) & (w["life"] > 0) & (w["kind"] != 1))
    if not len(good):
        return rows
    scale = np.array([-100,100,-100])
    pos = (w["pos"][good]+origin)[:,[0,2,1]]*scale
    paths = np.asarray([t["lanes"][0] for t in tracks])
    tree = cKDTree(paths[:,:,1:4].reshape(-1,3))
    source = tree.query(pos)[1]//paths.shape[1]
    height = np.clip(w["pos"][good,2]*8/(paths[source,0,2]*.01-origin[2]),0,7).astype(int)
    group = (source*8+height)*3+w["kind"][good]
    # Preserve moving samples when the solver compacts the particle buffer.
    # Unmatched points get stratified replacements, with no interpolation
    # between arbitrary particle indices in the runtime.
    slots = np.full(len(good), len(rows))
    if previous is not None:
        predicted = previous[:,:3]+previous[:,4:7]/fps
        distance, nearest = cKDTree(pos).query(predicted)
        valid = ((previous[:,3] > 1/fps) & (distance < 8.) &
                 (previous[:,7] == w["kind"][good[nearest]]))
        np.minimum.at(slots, nearest[valid], np.flatnonzero(valid))
    order = np.lexsort((np.arange(len(good))*2654435761 % 2**32, slots, group))
    _, first, sizes = np.unique(group[order],return_index=True,return_counts=True)
    rank = np.arange(len(order))-np.repeat(first,sizes)
    pick = order[np.argsort(rank,kind="stable")[:len(rows)]]
    target = slots[pick]
    missing = target == len(rows)
    available = np.ones(len(rows),dtype=bool)
    available[target[~missing]] = False
    target[missing] = np.flatnonzero(available)[:missing.sum()]
    sel = good[pick]
    rows[target,:3] = pos[pick]
    rows[target,3] = w["life"][sel]
    rows[target,4:7] = w["vel"][sel][:,[0,2,1]]*scale
    rows[target,7] = w["kind"][sel]
    return rows


def write_spray(paths, streams, origin, output):
    mist = []
    for path in paths:
        if not path.is_file():
            mist.append(np.zeros((1536,8), dtype=np.float32))
            continue
        with np.load(path) as w:
            mist.append(sample_spray(dict(w),origin,streams["streams"],
                                     mist[-1] if mist else None,streams["fps"]))
    data = np.stack(mist)
    if len(data) != streams["frames"] or not np.isfinite(data).all():
        raise ValueError("Invalid secondary particles")
    streams["spray"] = data.shape[1]
    data.astype("<f4").tofile(output)


def stream_particles(data, lips, native_run=None):
    if native_run is not None:
        ids = source_ids(data["attr_source"], native_run)
        mask = ids >= 1
        return data["positions"][mask], ids[mask], data["velocities"][mask].astype(np.float32)
    ids = lips[data["source"]]
    if (ids < 0).any():
        raise ValueError("Unknown ST-FLIP source")
    raw = data["positions_mm"]
    mask = (ids > 0) & (raw[:, 2] > 0)
    return raw[mask].astype(np.float32)*.001, ids[mask], data["velocities"][mask].astype(np.float32)


def surface_air(cache, frame, vertices):
    """Match the Cycles 25 cm whitewater grid at the reduced surface."""
    from scipy.ndimage import convolve1d

    with np.load(cache / f"stflip_ww_{frame:06}.npz") as w:
        kind = w["kind"]
        active = (w["life"] > 0) & ((kind == 0) | (kind == 1))
        points = w["pos"][active]
        weights = np.where(kind[active] == 0, 1.3, 1.)
    # Only cells adjacent to the sampled surface enter the separable filter.
    cells = np.floor(vertices*4).astype(int)
    start = cells.min(0)-1
    shape = cells.max(0)-start+2
    ijk = np.floor(points*4).astype(int)-start
    valid = ((ijk >= 0) & (ijk < shape)).all(axis=1)
    density = np.zeros(shape, dtype=np.float32)
    np.add.at(density, tuple(ijk[valid].T), weights[valid])
    for axis in range(3):
        density = convolve1d(density, [.25,.5,.25], axis=axis, mode="constant")
    # Keep the full five bits for the normalized density. The shader splits
    # diffuse foam from the transmitting interface using the Cycles gain.
    return 1-np.exp(-.4*density[tuple((cells-start).T)])


SPILL_SPEED = 320.  # cm/s


def round_inlets(pos, tri, streams, meta):
    """Hide emitter boxes under a continuous spill profile (cm)."""
    site = meta["site"].get("site_id", "xardas")
    if site not in ("greg", "xardas", "bengar"):
        return
    forward = -np.asarray(meta["flow_dir_blender_xy"])
    across = np.array([forward[1], -forward[0]])
    blend = np.zeros(len(pos))
    arms = streams["streams"]
    if site == "bengar":
        # The three inlets stand above different ledges. Bend only their
        # upper rows back into the cliff, keeping the falling walls intact.
        lips = np.array([arm["lanes"][0][0][1:4] for arm in arms])
        stations = lips[:, [0,2]] @ across
        order = np.argsort(stations)
        station = pos[:, [0,2]] @ across
        elevation = np.interp(station, stations[order], lips[order,1])
        h = np.clip((pos[:,1]-elevation+155.)/240., 0., 1.)
        pos[:, [0,2]] -= (330.*h*h)[:,None]*forward
        pos[:,1] -= 122.*h + 36.*h*h
        blend = h
    elif site == "greg":
        # The four feeds share a sloping bank. Interpolate the release line
        # across the bank so adjoining emitters never deform a vertex twice.
        lips = np.array([arm["lanes"][0][0][1:4] for arm in arms])
        stations = lips[:, [0,2]] @ across
        order = np.argsort(stations)
        line = np.interp(pos[:, [0,2]] @ across, stations[order], lips[order][:, [0,2]] @ forward)
        crest = 100*(meta["origin_blender_m"][2]+meta["sheet_bounds"]["z_max_m"])
        d = np.clip(pos[:, [0,2]] @ forward-line, 0., 130.)
        cap = crest-981*d*d/(2*SPILL_SPEED**2)
        # Preserve some vertical separation at the crest so adjacent rows
        # still have distinct heights after packing to whole centimetres.
        h = np.maximum(0., pos[:,1]-cap+55.)
        pos[:,1] += .85*(55.*np.tanh(h/55.)-h)
        blend = np.clip((pos[:,1]-crest+180.)/140., 0., 1.)
    else:
        for arm in arms:
            _, x, y, z, _, radius = arm["lanes"][0][0]
            # Fit each channel to its own bank height. Keep the two sheets
            # independent, and leave the fully developed fall below them alone.
            head = {1: 90., 2: 60.}[arm["source"]]
            mask = (pos[:,1] > y-390) & (np.abs(pos[:,0]-x) < 330) & (np.abs(pos[:,2]-z) < 450)
            delta = pos[mask] - [x, y-85, z]
            u = delta[:,[0,2]] @ across
            d = delta[:,[0,2]] @ forward
            h = delta[:,1]
            # Project from inside the jet. The upper face follows a horizontal
            # release under gravity, h = H - g*d^2/(2*v^2), v = 3.2 m/s.
            # Solve for inverse radial scale and round the transitions to the
            # banks and upstream face using a high-order norm.
            height = head+85
            b = h/height
            a = 981*np.maximum(d, 0.)**2/(2*SPILL_SPEED**2*height)
            top = .5*(b+np.sqrt(b*b+4*a))
            scale = (top**6 + (u/radius)**6 + (np.maximum(-d, 0.)/165)**6)**(1/6)
            # Rays on the underside never meet the parabola. Leave the back
            # of the stream in place and blend into its simulated thickness.
            outer = np.clip((scale-.35)/.6, 0., 1.)
            fade = np.clip((h+305)/350, 0., 1.)
            weight = fade*fade*(3-2*fade) * outer*outer*(3-2*outer)
            # Retain a little radial separation where the old box faces meet.
            blend[mask] = weight
            pos[mask] += delta * (.96*weight*(1/np.maximum(scale,.35)-1))[:,None]

    relax_surface(pos, tri, blend)


def relax_surface(pos, tri, blend):
    """Relax connected triangles without bridging gaps between sheets."""
    faces = tri[(blend[tri] > 0).any(axis=1)]
    src = faces.ravel()
    dst = faces[:,[1,2,0]].ravel()
    degree = np.bincount(src, minlength=len(pos)) + np.bincount(dst, minlength=len(pos))
    for _ in range(4):
        for axis in pos.T:
            total = np.bincount(src, axis[dst], minlength=len(pos))
            total += np.bincount(dst, axis[src], minlength=len(pos))
            axis += .5*blend*(total/np.maximum(degree,1)-axis)


def fit_greg_crest(pos, tri):
    """Meet both stream outlets in NEWWORLD chunk 7_-3 (Gothic cm)."""
    # The simulation has one release height. The west and east rims of
    # NW_MISC_SWAMPWATER_01_SEA_01 actually follow different bank profiles.
    x, y, z = pos.T
    stations = [47041,47147,47211,47342,47431,48075,48187,48378,48437]
    rim = np.interp(x, stations, [2377,2336,2318,2313,2313,2384,2372,2359,2414])
    edge = np.interp(x, stations, [-13050,-12977,-12964,-13058,-13150,
                                    -13329,-13259,-13261,-13374])

    def smooth(t):
        t = np.clip(t,0.,1.)
        return t*t*(3.-2.*t)

    # Reuse the upstream rows of the sheet. Meet the stream below its
    # surface, then roll over the final bend without exposing a back face.
    weight = smooth((y-2000.)/400.)
    # The right bank of the west outlet climbs faster and the simulated
    # inlet ends earlier there. Stretch those rows farther into the bed.
    bank = smooth((x-47225.)/145.)*smooth((48075.-x)/644.)
    # On the opposite side the bank runs from (47041,-13050) to
    # (46989,-13219). Pull the rounded inlet over the exposed bed.
    flank = smooth((47200.-x)/145.)
    z -= (125.+55.*bank+18.*flank)*weight*smooth((edge+135.-z)/160.)
    upstream = edge-z
    # Rise per cm along -Z, measured at the two banks of each outlet.
    slope = np.interp(x, stations, [.22,.18,.13,.23,.41,.69,.43,.43,.36])
    bed = rim+slope*np.clip(upstream,0.,180.)
    # Ease the top into the slope. The clearance at the rim must cover
    # the water depth fade, then decrease before the fully developed jet.
    bend = smooth(1.-upstream/(145.+45.*bank))*smooth((upstream+190.)/190.)
    y += (bed-2411.+54.*bend)*weight
    shoulder = flank*weight*smooth((upstream+105.)/115.)
    x -= shoulder*(24.+.36*np.clip(upstream,0.,150.))
    y -= shoulder*16.*smooth((upstream+65.)/125.)

    # Roll the high east bank into the crest. Keep the west seam, overlap
    # and the freely falling rows in their original positions.
    crest = weight*smooth((135.-upstream)/110.)*smooth((x-47100.)/105.)
    ends = smooth((x-48365.)/75.)
    y -= 18.*ends*crest
    relax_surface(pos, tri, crest)


def surface_nets(field):
    """One vertex per cut cell, one outward-facing quad per sign-changing edge."""
    inside = field > 0
    # A checkerboard face would give a single mesh edge four incident faces.
    # Join the wet corners through the corner closest to the isosurface.
    while True:
        changed = False
        for axis in range(3):
            values = np.moveaxis(field, axis, 0)
            wet = np.moveaxis(inside, axis, 0)
            a, b = wet[:, :-1, :-1], wet[:, 1:, :-1]
            c, d = wet[:, 1:, 1:], wet[:, :-1, 1:]
            i,j,k = np.nonzero((a == c) & (b == d) & (a != b))
            if len(i):
                changed = True
                u = j+a[i,j,k]
                v = j+b[i,j,k]
                right = values[i,u,k] < values[i,v,k+1]
                corner = (i, np.where(right,v,u), k+right)
                wet[corner] = True
                values[corner] = .01
        if not changed:
            break

    corners = np.lib.stride_tricks.sliding_window_view(inside, (2,2,2))
    cut = corners.any(axis=(3,4,5)) & ~corners.all(axis=(3,4,5))
    index = np.full(cut.shape, -1, dtype=np.int32)
    index[cut] = np.arange(cut.sum())
    points, faces = [], []
    for axis in range(3):
        start = np.column_stack(np.nonzero(np.diff(inside,axis=axis)))
        along, u, v = np.roll(np.eye(3,dtype=int),-axis,axis=0)
        x = field[tuple(start.T)]
        y = field[tuple((start+along).T)]
        # Avoid collapsing neighbouring vertices in the centimetre encoding.
        fraction = np.clip(x/(x-y), .1, .9)
        points.append(start+fraction[:,None]*along)
        quad = np.column_stack([index[tuple((start-delta).T)] for delta in (0,u,u+v,v)])
        quad[x<0] = quad[x<0,::-1]
        faces.append(quad)
    q = np.vstack(faces)
    weights = np.bincount(q.ravel())
    pos = np.column_stack([np.bincount(q.ravel(),np.repeat(r,4))/weights
                           for r in np.vstack(points).T])
    return pos, q


def split_quads(q):
    return np.vstack((q[:,[0,1,2]],q[:,[0,2,3]]))


def plunge_surface(sheet, falling, center, *, site="xardas"):
    """Reconstruct two continuous curtains from the ST-FLIP take (cm)."""
    from scipy.ndimage import binary_closing, gaussian_filter, label

    # Deposit subcell samples on a stationary grid. The Cycles skin preserves
    # thin folds where the descending particles alone undersample the film.
    step = 20.
    cloud = (np.vstack((falling, sheet))-center)/step
    cell = np.floor(cloud).astype(int)
    fraction = cloud-cell
    if not len(cell) or cell[:,1].min() > 0 or cell[:,1].max() < 5:
        raise ValueError("Expected a complete plunge reaching the pool")
    start = cell.min(axis=0)-4
    cell -= start
    density = np.zeros(cell.max(axis=0)+6, dtype=np.float32)
    for offset in np.ndindex(2,2,2):
        weights = np.prod(np.where(offset,fraction,1-fraction),axis=1)
        keys = np.ravel_multi_index((cell+offset).T,density.shape)
        density += np.bincount(keys,weights,minlength=density.size).reshape(density.shape)
    # At the foot only the descending markers remain. Blend the two
    # thresholds over the filter footprint around the 1 m lake cut.
    waterline = -start[1]
    heights = (np.arange(density.shape[1])-waterline)*step
    # Greg's 25.8 cm simulation has fewer samples per 20 cm grid cell.
    # Each visible curtain is fed by two adjacent emitters.
    levels = {"xardas": (1.75,8.), "greg": (1.,2.3), "bengar": (.85,.85)}
    threshold = np.interp(heights, [80.,120.], levels[site])
    field = gaussian_filter(density,.7,mode="constant")-threshold[None,:,None]
    field[:,waterline-1:waterline+1] = field[:,waterline+1:waterline+2]
    if site in ("greg", "bengar"):
        # Native takes include recirculating markers all the way to the
        # bottom. End the skin one row below the pool, as in plunge takes.
        field[:,:waterline-1] = -1.
    # Keep only components connecting the crest and pool. The spray pass
    # already carries the detached drops. Close cell-sized gaps in the skin.
    labels, _ = label(field > 0)
    upper = waterline+int(.8*heights.max()/step)
    feeds = np.intersect1d(labels[:,waterline,:],labels[:,upper,:])
    feeds = feeds[feeds != 0]
    if site == "bengar":
        # Two adjacent feeds on the west bank sometimes join in mid-air.
        x = (np.where(np.isin(labels[:,upper,:],feeds))[0]+start[0])*step
        if not (2 <= len(feeds) <= 3 and np.any(x < -400) and np.any(x > 400)):
            raise ValueError(f"Incomplete Bengar plunge, {len(feeds)} feeds")
    elif len(feeds) != 2:
        raise ValueError(f"Expected two {site} curtains, got {len(feeds)}")
    wet = np.isin(labels,feeds)
    field[~wet] = np.minimum(field[~wet],-.01)
    field[binary_closing(wet,np.ones((3,3,3))) & ~wet] = .01
    pos, quads = surface_nets(field)
    return (pos+start)*step+center, quads


def write_surface(mesh, baked, first, overlap, cache, lips, cell, native_run=None):
    """Reduce the Cycles polygon cache and bind its vertices to live release lanes."""
    import json
    from scipy.spatial import cKDTree

    path = baked / "streams.json"
    streams = json.loads(path.read_text())
    meta = json.loads((baked / "hotspots.json").read_text())
    origin = np.array(meta["origin_blender_m"])
    pivot = origin[[0,2,1]]*[-100,100,-100]
    center = np.array(streams["pool"][:3])
    count, fps = streams["frames"], streams["fps"]
    guides = np.array([lane for arm in streams["streams"] for lane in arm["lanes"]])
    lanes, levels = guides.shape[:2]
    if lanes > 255 or guides[:,-1,0].max() > 2.55:
        raise ValueError("Surface exceeds the lane or flight time range")
    flow = np.fromfile(path.with_suffix(".flow"), "<f4").reshape(lanes,levels,count,10)
    times = guides[:,:,0]
    li, si = np.indices(times.shape)
    site = meta["site"].get("site_id", "xardas")
    combined = (site in ("greg", "bengar") or
                (site == "xardas" and lips is not None and 1 in lips and 2 in lips))
    records = []
    with path.with_suffix(".surface").open("wb") as out:
        for i in range(count):
            # The first overlap frames of the release clock follow the tail.
            frame = first+i+(count if i < overlap else 0)
            if mesh is None and site == "bengar":
                # Native markers supply both the skin and the spray.
                local = xyz = np.empty((0,3))
            else:
                with np.load(mesh / f"{frame:06}.npz") as raw:
                    local = raw["v"]
                    xyz = local[:,[0,2,1]]*[-100,100,-100]+pivot
                    tri = raw["tri"]
                    quads = raw["quad"]
            # Keep the lake in the live displacement pass. Tuck the last
            # row below its surface, as in the coupled Cycles pass.
            height = xyz[:,1]-center[1]
            keep = height > 12
            # Stationary markers outside the falling jet form suspended
            # sheets in the Cycles mesh. Require nearby descending water
            # between the lip and the splash zone, using the same frame.
            with np.load(cache / f"stflip_{frame:06}.npz") as data:
                p, ids, vel = stream_particles(data, lips, native_run)
            active = np.logical_or.reduce([falling_mask(arm,p,ids,vel,origin)
                                           for arm in streams["streams"]])
            falling = (height > 100) & (xyz[:,1] < guides[:,0,2].min())
            distance, _ = cKDTree(p[active]).query(local[falling],distance_upper_bound=2*cell)
            keep[falling] = np.isfinite(distance)
            if combined:
                sheet = xyz[keep & (height > 100)]
                markers = p[active][:,[0,2,1]]*[-100,100,-100]+pivot
                pos, quads = plunge_surface(sheet, markers, center, site=site)
                tri = split_quads(quads)
            else:
                xyz[:,1] -= np.clip((38-height)/26,0,1)*30
                quads = quads[keep[quads].all(axis=1)]
                tri = tri[keep[tri].all(axis=1)]
                tri = np.concatenate((tri,quads[:,[0,1,2]],quads[:,[0,2,3]]))

                # Cluster in a fixed world grid. Shared mesh edges must collapse
                # to the same pair of indices on both sides of each face.
                voxels = np.floor((xyz-center)/20).astype(np.int32)
                keys = np.ravel_multi_index((voxels-voxels.min(0)).T,np.ptp(voxels,axis=0)+1)
                _, indices = np.unique(keys,return_inverse=True)
                indices = indices.ravel()
                hits = np.bincount(indices)
                pos = np.column_stack([np.bincount(indices,v)/hits for v in xyz.T])
                a,b,c = indices[tri].T
                tri = np.stack((a,b,c),axis=1)[(a!=b)&(a!=c)&(b!=c)]
                used, remap = np.unique(tri,return_inverse=True)
                pos = pos[used]
                tri = remap.reshape(-1,3)
            if not len(tri) or len(pos)>65535 or len(tri)>150000:
                raise ValueError(f"Invalid surface size at frame {frame}")
            round_inlets(pos, tri, streams, meta)
            carriers = pos
            if site == "greg":
                carriers = pos.copy()
                fit_greg_crest(pos, tri)
            if combined:
                # The rounded crest compresses some faces. Flip their diagonal
                # if centimetre packing would collapse a triangle to a line.
                a,b,c = np.rint(pos-center)[tri.T]
                flat = (np.cross(b-a,c-a)==0).all(axis=1).reshape(2,-1).any(axis=0)
                quads[flat] = np.roll(quads[flat],1,axis=1)
                tri = split_quads(quads)
            a,b,c = pos[tri.T]
            area = np.cross(b-a,c-a)
            norm = np.column_stack([sum(np.bincount(idx,values,minlength=len(pos)) for idx in tri.T)
                                    for values in area.T])
            norm /= np.maximum(1e-6,np.linalg.norm(norm,axis=1,keepdims=True))

            # A mesh vertex follows the closest *current* carrier. The flow
            # table is indexed by release time, not time at this height.
            age = i-times*fps
            base = np.floor(age).astype(int)
            left = flow[li,si,base%count]
            right = flow[li,si,(base+1)%count]
            samples = left+(right-left)*(age-base)[:,:,None]
            xyz = guides[:,:,1:4].copy()
            xyz[:,:,[0,2]] += samples[:,:,:2]
            _, nearest = cKDTree(xyz.reshape(-1,3)).query(carriers)
            lane, section = np.divmod(nearest,levels)
            flight = times[lane,section]+(xyz[lane,section,1]-carriers[:,1])/guides[lane,section,4]
            if site == "bengar" and (len(guides) > 255 or not np.isfinite(flight).all()
                                     or flight.max() > 2.55):
                raise ValueError(f"Bengar stream exceeds packed vertex range at frame {frame}")
            rel = np.rint(pos-center)
            if not np.isfinite(pos).all() or np.max(abs(rel))>32767:
                raise ValueError(f"Invalid surface coordinates at frame {frame}")
            # Packed vertex layout shared with WaterfallStream::SurfaceVertex.
            verts = np.empty((len(pos),12),dtype=np.uint8)
            verts[:,:6] = rel.astype("<i2").view(np.uint8).reshape(-1,6)
            verts[:,6:9] = np.rint(norm*127).astype(np.int8).view(np.uint8)
            verts[:,9] = lane
            verts[:,10] = np.rint(flight*100).clip(0,255)
            # A coarse cell can turn detached spray into an opaque plate.
            # Keep its geometry, but fade it beyond the measured flow.
            delta = carriers[:,[0,2]]-xyz[lane,section][:,[0,2]]
            distance = np.linalg.norm(delta,axis=1)
            support = np.clip((180-distance)/100,0,1)
            local = (carriers-pivot)[:,[0,2,1]]*[-.01,-.01,.01]
            air = np.rint(surface_air(cache,frame,local)*31)
            verts[:,11] = air+32*np.rint(support*7)
            verts.tofile(out)
            if site in ("greg", "bengar"):
                # Surface Nets emits one axis at a time, then split_quads
                # separates the two halves of each face. Group them in 4x4x4
                # cell blocks to reuse nearby vertices in the GPU cache.
                blocks = rel[tri[:,0]] // 80
                tri = tri[np.lexsort(blocks.T)]
            tri.astype("<u2").tofile(out)
            records.append([len(pos),len(tri)])
    streams["surface"] = records
    if site in ("xardas", "greg"):
        streams["spill_velocity"] = (-SPILL_SPEED*np.asarray(meta["flow_dir_blender_xy"])).tolist()
    path.write_text(json.dumps(streams,allow_nan=False))


def refresh_profiles(cache, baked, first, last, overlap=0, mesh=None):
    """Stream a longer steady clip into the measured channels without rebaking the mesh."""
    import json
    meta = json.loads((baked / "hotspots.json").read_text())
    path = baked / "streams.json"
    streams = json.loads(path.read_text())
    origin = np.asarray(meta["origin_blender_m"])
    # Both cache writers emit stflip_meta.json. Inspect the particle layout.
    with np.load(cache / f"stflip_{first:06d}.npz") as frame:
        is_plunge = "positions_mm" in frame
    lips = None
    if is_plunge:
        # Cycles plunge recordings store the pool and both arms together.
        # The cache origin is the solver grid corner, already applied to pos.
        run = json.loads((cache / "stflip_meta.json").read_text())
        if run["solver"] != "st-flip" or run["mode"] != "both" or run["parcels"]:
            raise ValueError("Expected the unobstructed ST-FLIP plunge recording")
        fps, cell = run["settings"]["fps"], run["dx"]
        lips = np.full(256, -1, dtype=int)
        lips[0] = 0
        for key, lip in run["sources"].items():
            lips[int(key)] = lip
    else:
        run = json.loads((cache.parent / "run_meta.json").read_text())
        fps, cell = run["fps"], run.get("dx_m", .225)
    if not 0 < fps <= 240 or overlap < 0 or last-first < 2*overlap+1:
        raise ValueError("Invalid profile timing")
    streams["fps"] = fps
    streams.pop("surface", None)
    streams.pop("spill_velocity", None)
    if mesh is not None:
        source = json.loads((mesh / "source.json").read_text())
        recording = json.loads((cache / "stflip_meta.json").read_text())
        if (not recording.get("cache_owner_id") or source["cache"] != recording["cache_owner_id"]
                or source["hybrid"] or not np.isclose(source["dx"], recording["dx"])
                or not np.isclose(cell, recording["dx"], atol=1e-5)):
            raise ValueError("Surface and ST-FLIP recording do not match")
        cell = recording["dx"]
        if not is_plunge and last > recording["frame_end_baked"]:
            raise ValueError("Incomplete native ST-FLIP recording")

    native_run = None if is_plunge else run
    def frames():
        for frame in range(first,last+1):
            with np.load(cache / f"stflip_{frame:06d}.npz") as d:
                p, ids, v = stream_particles(d, lips, native_run)
                if mesh is not None and not is_plunge:
                    expected = [arm["source"] for arm in streams["streams"]]
                    if sorted(expected) != np.unique(ids).tolist():
                        raise ValueError(f"Native ST-FLIP sources do not match the guides at frame {frame}")
            with np.load(cache / f"stflip_ww_{frame:06d}.npz") as w:
                yield p, ids, v, w["pos"][w["life"]>0]

    if is_plunge:
        # Keep the installed world mask and rebuild the guides from this take.
        p, ids, v, _ = next(frames())
        # Section zero is a midpoint. Using its height as the lip would
        # lower the crest by half a section on every re-export.
        top = meta["sheet_bounds"]["z_max_m"]
        streams.update(extract_streams(p, v, ids, origin, top, fps))
    write_profiles(streams, frames(), origin, path.with_suffix(".flow"), cell, overlap)
    write_spray((cache / f"stflip_ww_{i:06d}.npz" for i in range(first,first+streams["frames"])),
                streams,origin,path.with_suffix(".spray"))
    path.write_text(json.dumps(streams, allow_nan=False))
    if mesh is not None:
        write_surface(mesh, baked, first, overlap, cache, lips, cell, native_run)


if __name__ == "__main__":
    import argparse
    from pathlib import Path

    parser = argparse.ArgumentParser(description="Replace the short loop using an extended ST-FLIP recording")
    parser.add_argument("--cache", type=Path, required=True)
    parser.add_argument("--baked", type=Path, required=True)
    parser.add_argument("--first", type=int, required=True)
    parser.add_argument("--last", type=int, required=True)
    parser.add_argument("--overlap", type=int, default=0)
    parser.add_argument("--mesh", type=Path, help="Matching Cycles surface cache")
    args = parser.parse_args()
    refresh_profiles(args.cache, args.baked, args.first, args.last, args.overlap, args.mesh)
