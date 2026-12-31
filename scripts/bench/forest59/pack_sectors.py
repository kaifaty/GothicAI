"""Pack baked Forest59 cells into resident ClusterPages assets.

python pack_sectors.py fir.clod range.json sectors.gpu
All integers/floats are little endian, no padding between arrays.
FGP2 u32 stepCm, tileCount, woodClusters, crownClusters.
Per tile: f32 translation[3], pivotOffsetCm, u32 clusters, nodes, pages, blobBytes.
Then Group[pages], BvhNode[nodes], PageHeader[pages], u8 blob[blobBytes].
Set positionStep=.125, rootPageCount=pages, groupChildPage[*]=UINT32_MAX.
Only the root pose is baked. There are no rig bones, dependencies or triangles.
"""
import hashlib
import json
import math
import os
from pathlib import Path
import struct
import sys

os.environ['OPENBLAS_NUM_THREADS'] = '1'
os.environ['MKL_NUM_THREADS'] = '1'
import numpy as np

GROUP = struct.Struct('<5f')
PAGE = struct.Struct('<4fQ6I')
CHILD = struct.Struct('<10f2I')
CLUSTER = struct.Struct('<4f3i5I2ifI')
INF = float('inf')
POS_STEP = 0.125
PAGE_FLAGS = 1 | 8  # PageFlagRoot | PageFlagVoxels
LUMA = np.array([.2126,.7152,.0722])
MAX_PAGE = 65536


def require(cond, detail):
    if not cond:
        raise ValueError(detail)


def linear(rgb):
    x = rgb.astype(float)/255
    return np.where(x<=.04045, x/12.92, ((x+.055)/1.055)**2.4)


def srgb(rgb):
    x = np.clip(rgb,0,1)
    return np.where(x<=.0031308, x*12.92, 1.055*x**(1/2.4)-.055)


def quant(x, maximum=255):
    return np.floor(np.clip(x,0,1)*maximum+.5).astype(np.uint32)


def oct_encode(n, bits):
    xy = n[:,:2]/np.maximum(np.abs(n).sum(1,keepdims=True),1e-12)
    xy = np.where((n[:,2]<0)[:,None],(1-np.abs(xy[:,::-1]))*np.where(xy<0,-1.,1.),xy)
    u,v = quant(.5+.5*xy, (1<<bits)-1).T
    return u | (v<<bits)


def oct_decode(p):
    xy = np.column_stack((p&15,(p>>4)&15))/7.5-1
    z = 1-np.abs(xy).sum(1)
    xy = np.where((z<0)[:,None],(1-np.abs(xy[:,::-1]))*np.where(xy<0,-1.,1.),xy)
    n = np.column_stack((xy,z))
    return n/np.linalg.norm(n,axis=1,keepdims=True)


def source(blob):
    # Read the terminal rest-pose samples and their lighting attributes.
    h = struct.unpack_from('<16I',blob)
    require(h[:2]==(1145848647,5),'Expected V5 clod')
    pt = 80+h[11]*24+h[10]*192
    entries = []
    for j in range(h[8]):
        rel,size = struct.unpack_from('<QI',blob,pt+48*j+16)
        page = memoryview(blob)[len(blob)-h[14]+rel:][:size]
        n,_,gt,ct,unit = struct.unpack_from('<4If',page)
        for i in range(n):
            cl = CLUSTER.unpack_from(page,ct*4+i*64)
            if not cl[10]&0x80000000:
                continue
            if struct.unpack_from('<f',page,gt*4+(cl[8]>>16)*24+16)[0]!=INF:
                continue
            require(cl[7]>>24==2,'Expected surface root clusters')
            origin = [q*unit for q in cl[4:7]]
            step, bbase, abase = cl[14],cl[15]&65535,cl[15]>>16
            for bi in range((cl[7]>>16)&255):
                mask,loc,rgb,meta,attr = struct.unpack_from('<Q4I',page,bbase*4+24*bi)
                base = [(loc>>(6*a))&63 for a in range(3)]
                idx = attr&65535
                while mask:
                    bit = (mask & -mask).bit_length()-1
                    mask &= mask-1
                    mat,code = struct.unpack_from('<HH',page,4*(abase+idx))
                    idx += 1
                    frac = [(((code>>(4*a))&15)+.5)/16 for a in range(3)]
                    x,y,z = [origin[a]+(base[a]+((bit>>(2*a))&3)+frac[a])*step for a in range(3)]
                    entries.append((x,-z,y,((code>>12)+1)*step/24,mat,rgb,meta))
    p = np.asarray(entries,float)
    mat,rgb,meta = p[:,4:].astype(np.uint32).T
    color = linear((rgb[:,None]>>np.array([0,8,16],np.uint32))&255)
    lum = np.maximum(1e-4,color@LUMA)
    delta = (((mat>>8)&15).astype(float)-8)/7*(meta>>24)/255
    corrected = np.clip(color*(np.clip(lum+delta,0,1)/lum)[:,None],0,1)
    # Position is in scene (Z-up) space, normal in engine (Y-up) space.
    material = np.column_stack((oct_decode(mat),corrected,(mat>>12)/15,((meta>>16)&255)/255))
    return p[:,:4].astype(np.float32),material


def aggregate(src, trees, step):
    points,attrs = src
    inst = np.empty((len(trees),len(points),3),np.float32)
    a = np.broadcast_to(attrs,(len(trees),*attrs.shape)).copy()
    x,y,z = points[:,:3].T
    for i,(_,pos,yaw) in enumerate(trees):
        t = math.radians(yaw)
        c,s = math.cos(t),math.sin(t)
        inst[i,:,0] = pos[0]+x*c-y*s
        inst[i,:,1] = pos[1]+x*s+y*c
        inst[i,:,2] = pos[2]+z
        a[i,:,0] = attrs[:,0]*c+attrs[:,2]*s
        a[i,:,2] = attrs[:,2]*c-attrs[:,0]*s
    # Combine samples in world space with projected-area weights.
    xyz = inst.reshape(-1,3)
    q = np.floor(xyz/step).astype(np.int32)
    lo = q.min(0)
    require((q-lo).max()<65536,'Sector exceeds packed grid')
    def key(v):
        x,y,z = (v-lo).astype(np.int64).T
        return (x<<32)|(y<<16)|z
    unique,idx = np.unique(key(q),return_inverse=True)
    grid = np.column_stack([(unique>>shift)&65535 for shift in (32,16,0)]).astype(np.int32)+lo
    idx = idx.reshape(-1)
    area = np.tile(points[:,3].astype(float)**2,len(trees))
    weight = np.bincount(idx,area)
    attrs = np.column_stack([np.bincount(idx,area*channel)/weight for channel in a.reshape(-1,8).T])
    frac = np.column_stack([np.rint(255*np.bincount(idx,(xyz[:,k]/step-q[:,k])*area)/weight)
                            for k in range(3)]).clip(0,255)
    radius = np.rint(255*np.sqrt(weight)/step).clip(1,255)/255.
    return encode_cells(frac,radius,grid,attrs)


def encode_cells(frac, radius, grid, attrs):
    # Switch from scene X,Y,Z to engine X,Z,-Y, reflecting the complete Y cell.
    # Both f=0 and f=255 belong to the original cell even after rounding.
    xyz = grid[:,[0,2,1]].copy()
    xyz[:,2] = -xyz[:,2]-1
    lo = xyz.min(0)
    center = (lo+xyz.max(0)+1)//2
    xyz -= lo
    frac = frac[:,[0,2,1]].astype(np.uint32)
    frac[:,2] = 255-frac[:,2]
    off = np.minimum((frac*16)//255,15)
    size = np.floor(radius*24+.5).clip(1,16).astype(np.uint32)
    code = off[:,0]|(off[:,1]<<4)|(off[:,2]<<8)|((size-1)<<12)
    # The low six bits are the brick mask bit (not a Morton code).
    # Above that, Morton order keeps nearby 4^3 bricks together.
    bit = (xyz[:,0]&3)|((xyz[:,1]&3)<<2)|((xyz[:,2]&3)<<4)
    brick = xyz>>2
    morton = np.zeros(len(xyz),np.int64)
    for k in range(int(brick.max()).bit_length()):
        for axis in range(3):
            morton |= ((brick[:,axis].astype(np.int64)>>k)&1)<<(k*3+axis)
    order = np.argsort((morton<<6)|bit)
    starts = np.flatnonzero(np.r_[True,np.diff(morton[order])!=0])
    count = np.diff(np.r_[starts,len(order)])
    require(count.max()<=64,'Overfull brick')
    mask = np.bitwise_or.reduceat(np.uint64(1)<<bit[order].astype(np.uint64),starts)
    require(sum(int(m).bit_count() for m in mask)==len(xyz),'Repeated cell in a brick')
    bxyz = brick[order[starts]]*4
    attr = attrs[order]
    # Match brick albedo, mean normal, luma spread, openness and per-cell deltas
    # in clustervoxels.cpp. Source roughness already includes Toksvig variance.
    weight = radius[order]**2
    mean = np.add.reduceat(attr*weight[:,None],starts,axis=0)/np.add.reduceat(weight,starts)[:,None]
    col = quant(srgb(mean[:,3:6]))
    rgb = col[:,0]|(col[:,1]<<8)|(col[:,2]<<16)|(quant(mean[:,6])<<24)
    lum = attr[:,3:6]@LUMA
    base_lum = np.repeat(linear(col)@LUMA,count)
    delta = lum-base_lum
    spread = quant(np.maximum.reduceat(np.abs(delta),starts))
    step_l = np.repeat(spread,count)/255.
    diff = np.divide(delta,step_l,out=np.zeros_like(delta),where=step_l>0)
    q = np.floor(np.clip(diff,-1,1)*7+.5).astype(np.int32)
    meta = oct_encode(mean[:,:3],8)|(quant(mean[:,7])<<16)|(spread<<24)
    cov = quant(np.add.reduceat(np.minimum(1,weight/(.78**2)),starts)/count)
    packed = oct_encode(attr[:,:3],4)|((q+8).astype(np.uint32)<<8)|(quant(attr[:,6],15)<<12)|(code[order]<<16)
    return center,lo-center,bxyz,morton[order[starts]],mask,starts,count,rgb,meta,cov,packed


def sphere(low,high):
    center = (low+high)*.5
    return (*center,float(np.linalg.norm(high-center))+.125)


def clusters(enc,step):
    center,shift,bxyz,morton,mask,starts,count,rgb,meta,cov,packed = enc
    result = []
    # Within one 16^3-brick block all offsets fit the 6-bit field, irrespective of holes.
    limits = np.r_[0,np.flatnonzero(np.diff(morton>>12))+1,len(mask)]
    for begin,end in zip(limits[:-1],limits[1:]):
        for a in range(begin,end,64):
            b = min(a+64,end)
            origin = bxyz[a:b].min(0)
            x,y,z = (bxyz[a:b]-origin).astype(np.uint32).T
            require(max(x.max(),y.max(),z.max())<64,'Brick local offset overflow')
            loc = x|(y<<6)|(z<<12)  # root bone 0, no moving pose
            words = np.empty((b-a,6),'<u4')
            words[:,0] = mask[a:b]&np.uint64(0xffffffff)
            words[:,1] = mask[a:b]>>np.uint64(32)
            words[:,2] = loc
            words[:,3] = rgb[a:b]
            words[:,4] = meta[a:b]
            words[:,5] = (starts[a:b]-starts[a]).astype(np.uint32)|(cov[a:b]<<16)|np.uint32(0x80000000)
            binding = np.full(b-a,255<<12,'<u4')  # secondary bone 0, weight 255
            cells = packed[starts[a]:starts[b-1]+count[b-1]].astype('<u4')
            payload = words.tobytes()+binding.tobytes()+cells.tobytes()
            low = (origin+shift)*step
            high = (bxyz[a:b].max(0)+shift+4)*step
            q_origin = (low*8).tolist()
            require(len(payload)==4*((b-a)*7+len(cells)),'Surface stride')
            result.append((low,high,q_origin,b-a,len(cells),payload))
    return result


def bounds(chunks):
    return np.min([c[0] for c in chunks],axis=0),np.max([c[1] for c in chunks],axis=0)


def make_bvh(leaves):
    nodes = []
    def visit(items):
        if len(items)==1:
            return items[0]
        index = len(nodes)
        nodes.append(None)
        n = min(len(items),4)
        children = [visit(items[i*len(items)//n:(i+1)*len(items)//n]) for i in range(n)]
        node = bytearray()
        for low,high,child,flags in children:
            s = sphere(low,high)
            node.extend(CHILD.pack(*s,*s,0.,INF,child,flags))
        node.extend(CHILD.pack(*([0.]*10),0xffffffff,0)*(4-n))
        nodes[index] = bytes(node)
        return (*bounds(children),index,1)
    if len(leaves)==1:
        low,high,child,flags = leaves[0]
        s = sphere(low,high)
        nodes.append(CHILD.pack(*s,*s,0.,INF,child,flags)+CHILD.pack(*([0.]*10),0xffffffff,0)*3)
    else:
        require(visit(leaves)[2]==0,'BVH root index')
    return b''.join(nodes)


def page_asset(chunks,translation,step):
    blob,groups,pages = bytearray(),bytearray(),bytearray()
    leaves = []
    first = pid = 0
    while first<len(chunks):
        n = 0
        # Page header + a terminal group + padding, each cluster has a 4-byte ID.
        used = 64
        while first+n<len(chunks):
            proposed = used+68+len(chunks[first+n][-1])
            if proposed>MAX_PAGE:
                break
            used = proposed
            n += 1
        require(0<n<=1024,'Cluster page capacity')
        subset = chunks[first:first+n]
        page = bytearray((used+15)&~15)
        extent = sphere(*bounds(subset))
        groups.extend(GROUP.pack(*extent,INF))
        pages.extend(PAGE.pack(*extent,len(blob),len(page),n,0,0,PAGE_FLAGS,0))
        struct.pack_into('<4If3I',page,0,n,1,8,16,POS_STEP,pid,PAGE_FLAGS,16+16*n)
        struct.pack_into('<5fI',page,32,*extent,INF,pid)
        struct.pack_into(f'<{n}I',page,64+64*n,*range(first,first+n))
        pos = 64+68*n
        for i,(low,high,qorg,nb,nc,payload) in enumerate(subset):
            brick = pos//4
            attr = brick+nb*7
            # One terminal group and no refined group. Material slot 1, VoxelFormatSurface.
            CLUSTER.pack_into(page,64+i*64,*sphere(low,high),*qorg,1|(nb<<16)|(2<<24),
                              0xffff,0,(8<<28)|(6<<16),0xffffffff,len(payload)//4,nc,step,brick|(attr<<16))
            page[pos:pos+len(payload)] = payload
            pos += len(payload)
        require(pos==used and len(page)<=MAX_PAGE,'Unexpected page layout')
        for i in range(0,n,8):
            run = subset[i:i+8]
            leaves.append((*bounds(run),(pid<<10)|i,0x80000000|len(run)))
        blob.extend(page)
        first += n
        pid += 1
    bvh = make_bvh(leaves)
    header = struct.pack('<3f4I',*translation,len(chunks),len(bvh)//192,pid,len(blob))
    return header+groups+bvh+pages+blob


def convert(step,src,trees):
    enc = aggregate(src,trees,step)
    # Anchor the sector shear at mean ground height. Keep the original
    # selection envelope independent of the vertical shift.
    pivot = round(sum(t[1][2] for t in trees)/len(trees)/step)
    lift = int(enc[0][1])-pivot
    enc[0][1] -= lift
    enc[1][1] += lift
    chunks = clusters(enc,step)
    translation = enc[0]*step
    result = page_asset(chunks,translation,step)
    return result[:12]+struct.pack("<f",lift*step)+result[12:]


def main():
    if len(sys.argv)!=4:
        raise SystemExit(__doc__)
    asset,scene_path,output=map(Path,sys.argv[1:])
    blob=asset.read_bytes()
    require(hashlib.sha256(blob).hexdigest()=="11201a3338be983ea440995095af30ec94338f9fb60cefe7a4eb9046ab4a1338",
            'Expected the Forest59 hybrid spruce')
    scene=json.loads(scene_path.read_text())
    require(scene['instance_sha256']=='f7f18c82d7e0bcfed5d09abeb9d11d0ee9287ac67e5678486462b9d5dae80415',
            'Unexpected forest placements')
    by_key={t[0]:t for t in scene['trees']}
    require(len(by_key)==len(scene['trees'])==1024, 'Expected 1024 unique tree keys')
    h=struct.unpack_from('<16I',blob)
    pt=80+h[11]*24+h[10]*192
    counts=[0,0]
    for j in range(h[9]):
        offset=struct.unpack_from('<Q',blob,pt+48*j+16)[0]+len(blob)-h[14]
        n,_,_,ct=struct.unpack_from('<4I',blob,offset)
        for k in range(n):
            m,=struct.unpack_from('<H',blob,offset+4*ct+64*k+28)
            counts[m]+=1
    require(sum(counts)==h[12] and min(counts)>0, 'Invalid material counts')
    src=source(blob)
    data=bytearray(struct.pack('<4s4I',b'FGP2',40,64,*counts))
    for x in range(0,32,4):
        for y in range(0,32,4):
            trees=[by_key[f'tree-cost-{x+j}-{y+k}'] for j in range(4) for k in range(4)]
            data.extend(convert(40,src,trees))
    with output.open("xb") as stream:
        stream.write(data)
    print(hashlib.sha256(data).hexdigest())


if __name__=='__main__':
    main()
