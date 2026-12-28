"""Bengar outlet, fork and Greg crest in Gothic world metres."""
import argparse
import json
from pathlib import Path
import numpy as np
from scipy.interpolate import CubicSpline
from scipy.spatial import cKDTree

MAIN = [(406,-261),(401,-255),(395,-250),(388,-246),(384.5,-242),(383.2,-238),
        (382.6,-234),(382,-230),(381.6,-226),(382.4,-222),(385.4,-218),
        (388.4,-214),(389.5,-210),(390,-206),(390.7,-202),(392.4,-198),
        (396.2,-194),(399.8,-190),(404.7,-186),(410.4,-182),(419.6,-178),
        (424.8,-174),(427.3,-170),(429.5,-166),(432,-162),(436.3,-158),
        (441.2,-154),(448.5,-150),(458,-146),(466,-143),(470.8,-138),
        (472,-134),(472.7,-131),(473.5,-128)]
FORK = [(419.6,-178),(426,-175),(434,-174),(441,-170),(447,-166),(451,-162),
        (455,-158),(458,-154),(462,-150),(466,-146),(470.8,-138)]


def route(points, waypoints):
    length = np.r_[0,np.cumsum(np.linalg.norm(np.diff(waypoints,axis=0),axis=1))]
    spline = CubicSpline(length, waypoints)
    s = np.linspace(0,length[-1],int(length[-1]*10)+1)
    distance, i = cKDTree(spline(s)).query(points)
    tangent = spline(s[i],1)
    tangent /= np.linalg.norm(tangent,axis=-1,keepdims=True)
    offset = spline(s[i])-points
    return distance, tangent, offset, s[i]


def terrain(source, out):
    """Edit a staged copy of the channel chunks; retain vertex IDs and lighting."""
    import struct
    import sys
    sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"world"))
    import chunk_glb as cg
    import world_census as wc

    chunks = ["5_-4","6_-5","6_-4","6_-3","7_-3"]
    water = []
    bed_positions = []
    for name in chunks:
        for record, triangles, _ in wc.read_triangles(source/(name+".glb")):
            if record["name"] == "NW_MISC_SWAMPWATER_01_SEA_01":
                q = triangles*[-.01,.01,.01]
                water.extend(q[q[:,:,1].min(axis=1)>22])
            if record["name"] == "NW_NATURE_SMALL_STREAM_01":
                bed_positions.append(triangles.reshape(-1,3))
    # A bank vertex can belong to the stream only in the neighbouring chunk.
    bed_positions = np.unique(np.vstack(bed_positions).view("V12"))
    cells, heights, _ = wc.rasterize(np.asarray(water),.125)
    tree = cKDTree((cells+.5)*.125)
    out.mkdir(exist_ok=True,parents=True)
    for name in chunks:
        doc, raw = cg.read_glb(source/(name+".glb"))
        data = bytearray(raw)
        mesh, = doc["meshes"]
        primitives = mesh["primitives"]
        def material(p):
            return doc["materials"][p["material"]]["name"]

        if name == "6_-5":
            old = {"OWODWFALL_HITSURFACE_A0","NW_NATURE_LAKE01_WATERFALL_01"}
            if not old.issubset(set(map(material,primitives))):
                raise ValueError("Missing original Bengar curtain")
            mesh["primitives"] = [p for p in primitives if material(p) not in old]
        pos_id, = set(p["attributes"]["POSITION"] for p in primitives)
        pos = cg.accessor(doc,data,pos_id)
        if not np.shares_memory(pos,np.frombuffer(data,"u1")):
            raise ValueError("Interleaved channel chunk")
        q = pos*[-.01,.01,.01]
        points = q[:,::2]
        distance = np.minimum(route(points,MAIN)[0],route(points,FORK)[0])
        shore, idx = tree.query(points)
        depth = heights[idx]-q[:,1]
        bed = np.isin(pos.view("V12").ravel(),bed_positions)
        bed &= (shore<1.6)&(depth>-.75)&(distance<3.6)
        target = 1.15+.27*np.cos(points[:,1]*.32)
        # A deeper pool downstream of the stone arch, between two fords.
        target += .82*np.exp(-((points[:,0]-418.)/7.5)**2-((points[:,1]+178.)/6.)**2)
        weight = np.clip((3.6-distance)/1.9,0,1)*np.clip((1.6-shore)/1.4,0,1)
        pos[bed,1] -= (100*weight*np.clip(target-depth,0,2.1))[bed]
        # Lift the submerged log crossing and its walkable collision proxy
        # together. Keep the landings fixed at both ends of the ramps.
        if name in ("5_-4","6_-4"):
            span = np.zeros(len(q),bool)
            for prim in primitives:
                if material(prim) in ("NW_NATURE_BARK_04","NW_NATURE_BARKRINGS_02","NW_MISC_FULLALPHA_01"):
                    span[cg.accessor(doc,data,prim["indices"])] = True
            span &= (np.abs(q[:,0]-386)<9)&(np.abs(q[:,2]+244)<8)&(np.abs(q[:,1]-28)<2)
            along = (q[:,0]-386.8)*.72+(q[:,2]+245.6)*.694
            pos[span,1] += 148*np.clip((4.1-np.abs(along[span]))/2.5,0,1)
        desc = doc["accessors"][pos_id]
        desc.update(min=pos.min(0).tolist(),max=pos.max(0).tolist())
        body = json.dumps(doc,separators=(",",":")).encode()
        body += b" "*(-len(body)%4)
        head = struct.pack("<4sIIII",b"glTF",2,28+len(body)+len(data),len(body),0x4e4f534a)
        (out/(name+".glb")).write_bytes(head+body+struct.pack("<II",len(data),0x004e4942)+data)


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("out",type=Path)
    cli.add_argument("--chunks",type=Path)
    args = cli.parse_args()
    if args.chunks:
        terrain(args.chunks,args.out/"chunks")
        # These stock plants were rooted in the original shallow bed.
        # Keep the bank vegetation and the tree by the downstream lip.
        plants = [12298,12300,12301,12821,12822,12823,12824,13580,13581,13582,13584,
                  13585,13586,13587,13589,13590,13591,13592,13593,13594,13595,13596,
                  13597,13598,13611,13612]
        layers = args.out/"vobs.d"
        layers.mkdir(exist_ok=True)
        (layers/"bengar-channel.json").write_text(json.dumps(dict(format=1,remove=[f"NEWWORLD.ZEN/base_gothic/{n}" for n in plants])))
