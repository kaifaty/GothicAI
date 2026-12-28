#ifndef SHOOT_DENSITY_GLSL
#define SHOOT_DENSITY_GLSL

#include "materials/shoot_data.glsl"

#ifdef VOXEL_STATS
// Diagnostic variants only. One table per view over both Hi-Z or cache
// passes. Only the sun contributes on the VSM path. See ClusterShoots.
layout(binding = VOXEL_STATS, std430) buffer VoxelStats { uint64_t rasterCounts[]; };
uint rasterSteps;

uint rasterBase(uint id) {
  uint page;
  const uint level = isShootId(id) ? id&3u :
                     3u+(clusterPageWords[pagedClusterHeaderWord(id,page)+9u]>>25u);
#ifdef GL_COMPUTE_SHADER
  return 9u*level;
#else
  return 9u*(131u+level);
#endif
  }

void rasterProjection(uint id, uint index, uint boxes, bool valid) {
  if(index>=boxes)
    return;
  const uint base = rasterBase(id);
  if(index==0u) {
    atomicAdd(rasterCounts[base],1ul);
    atomicAdd(rasterCounts[base+1u],uint64_t(boxes));
    }
  if(!valid)
    atomicAdd(rasterCounts[base+2u],1ul);
  }

// Count cells in a register. A ray missing the clipped box has zero steps.
// Hits precede the final depth competition, fast VSM midpoints are separate.
void rasterRay(uint id, bool hit) {
  const uint base = rasterBase(id);
  atomicAdd(rasterCounts[base+4u],1ul);
  if(rasterSteps==0u)
    atomicAdd(rasterCounts[base+5u],1ul);
  else
    atomicAdd(rasterCounts[base+6u],uint64_t(rasterSteps));
  if(hit)
    atomicAdd(rasterCounts[base+7u],1ul);
  }
#endif

// .shoots v2-v7, one byte per sample in a shared local lattice. Each region
// owns a disjoint interval of cells. The six-bit brick ID selects its box.
uvec3 fieldXYZ(uint word) {
  return (uvec3(word) >> uvec3(0u,10u,20u)) & 1023u;
  }

VoxelClusterHeader rasterHeader(uint id) {
  if(!isShootId(id))
    return pagedPullVoxelCluster(id);
  const uint p = shootField(id);
  VoxelClusterHeader h;
  h.originCm = shootXYZ(p);
  h.voxelSizeCm = uintBitsToFloat(shootWords[p+3u]);
  h.brickCount = shootWords[p+5u];
  h.brickWordOff = p+7u;
  h.attrWordOff = h.brickWordOff + 2u*h.brickCount;
  h.surfaceWords = 0u;
  return h;
  }

mat4x3 crownWorld(mat4x3 inst, bool hasInst, uint rig, uint skin, uint error, bool prev) {
  if(!hasInst || rig==0u || rig>treePoseMeta.length())
    return hasInst ? inst : mat4x3(1.0);
  const float w = crownWeight(skin,error,treePoseMeta[rig-1u].w,prev);
  const uint first = skin&4095u;
  const uint second = (skin>>12u)&4095u;
  if(w==0.0 || w==1.0)
    return voxelComposeWorldMat(inst,true,rig,w==0.0 ? second : first,prev);
  const mat4x3 a = voxelComposeWorldMat(inst,true,rig,first,prev);
  const mat4x3 b = voxelComposeWorldMat(inst,true,rig,second,prev);
  return b+(a-b)*w;
  }

mat4x3 brickWorld(mat4x3 inst, bool hasInst, uint rig, VoxelBrick b, bool prev) {
  if(b.bindingWord==0xffffffffu)
    return voxelComposeWorldMat(inst,hasInst,rig,b.boneId,prev);
  return crownWorld(inst,hasInst,rig,b.boneId|(b.bindingWord<<12u),b.bindingWord>>20u,prev);
  }

mat4x3 fieldWorld(uint id, mat4x3 inst, uint rig, bool prev) {
  const uint at = shootPlacement(id);
  const uint skin = shootWords[at+12u];
  const mat4x3 pose = crownWorld(inst,true,rig,skin,shootMotionError(at),prev);
  const mat3 basis = shootBasis(at);
  return pose * mat4(basis[0].xyz,0.0,basis[1].xyz,0.0,basis[2].xyz,0.0,shootOrigin(at),1.0);
  }

// Return the first per-cell surface word, or zero for solid bricks and fields.
uint rasterBox(uint id, VoxelClusterHeader h, uint index, mat4x3 inst, bool hasInst, uint rig,
               out vec3 origin, out mat3 basis, out vec3 size, out uvec2 mask) {
  uint start = 0u;
  mat4x3 m;
  vec3 lo;
  if(isShootId(id)) {
    const uint box = h.brickWordOff + 2u*index;
    lo = vec3(fieldXYZ(shootWords[box]));
    size = vec3(fieldXYZ(shootWords[box+1u])) - lo;
    m = fieldWorld(id,inst,rig,false);
    const uint strength = (id>>9u)&7u;
    const bool packed = strength!=0u && shootWords[shootBase(id)+1u]>=7u;
    mask = uvec2(h.brickWordOff-7u,index | (fieldPrefix(id)<<6u) | (strength<<13u) | (uint(packed)<<16u));
    } else {
    const VoxelBrick b = pagedPullVoxelBrick(h,index);
    lo = b.offsetVox;
    size = vec3(4.0);
    m = brickWorld(inst,hasInst,rig,b,false);
    mask = b.occMask;
    start = voxelSurfaceAddress(h.attrWordOff+b.attrStart*h.surfaceWords,h.surfaceWords);
    }
  origin = m * vec4(h.originCm + lo*h.voxelSizeCm,1.0);
  basis = mat3(m)*h.voxelSizeCm;
  return start;
  }

bool crownLayout(uint bricks, uint attrs, uint count) {
  return attrs-bricks==(VOXEL_BRICK_HEADER_WORDS+1u)*count;
  }

// Splitting a brick by motion can leave just one cell in a 4^3 mask.
// Tighten only its projection. DDA and resolve still use the full brick origin.
bool crownProjection(uint id, VoxelClusterHeader h, uvec2 mask, mat3 basis,
                     inout vec3 origin, inout vec3 size) {
  if(isShootId(id) || !crownLayout(h.brickWordOff,h.attrWordOff,h.brickCount))
    return false;
  uint xy = mask.x | mask.y;
  xy = (xy | (xy>>16u)) & 0xffffu;
  uint x = xy | (xy>>8u);
  x = (x | (x>>4u)) & 15u;
  const int zMin = mask.x!=0u ? findLSB(mask.x)/16 : 2+findLSB(mask.y)/16;
  const int zMax = mask.y!=0u ? 2+findMSB(mask.y)/16 : findMSB(mask.x)/16;
  const vec3 lo = vec3(findLSB(x),findLSB(xy)/4,zMin);
  const vec3 hi = vec3(findMSB(x),findMSB(xy)/4,zMax);
  origin += basis*lo;
  size = hi-lo+1.0;
  return true;
  }

uint fieldBlock(uint data, uvec3 shape, uvec3 cell, uint prefix, out uint full) {
  const uvec3 dims = (shape+3u)>>2u;
  const uvec3 b = cell>>2u;
  full = shootWords[data+(b.z*dims.y+b.y)*dims.x+b.x];
  return prefix!=0u && full!=0u ? shootWords[data+full+15u+prefix] : full;
  }

// V5 stores a material ramp and the integrated crown response of the
// triangle normals. Fetch surface data only for the winning camera ray.
vec4 fieldSurface(uint id, VoxelClusterHeader h, uvec3 cell, out float openness) {
  const uint light = shootWords[shootPlacement(id)+13u]&255u;
  if(shootWords[shootBase(id)+1u]<5u) {
    openness = float(light)/255.0;
    return vec4(unpackUnorm4x8(shootWords[h.brickWordOff-1u]).rgb,1.0);
    }
  const uint prefix = fieldPrefix(id);
  const uvec3 shape = fieldXYZ(shootWords[h.brickWordOff-3u]);
  uint full;
  const uint block = fieldBlock(h.attrWordOff,shape,cell,prefix,full);
  uint wood = 0u;
  if(block!=0u) {
    // Only complete fine bricks have the 127 residual offsets.
    const uint extra = (id&3u)==0u && prefix==0u ? SHOOT_PARTS-1u : 0u;
    const uint i = (cell.z&3u)*16u + (cell.y&3u)*4u + (cell.x&3u);
    const uint word = shootWords[h.attrWordOff+block+16u+extra+(i>>3u)];
    wood = (word>>((i&7u)*4u))&15u;
    }
  const uint ramp = fieldDirectory(id)+3u;
  const vec2 response = unpackUnorm2x16(shootWords[ramp+16u+light]);
  openness = mix(response.x,response.y,float(wood)/15.0);
  return unpackUnorm4x8(shootWords[ramp+wood]);
  }

uint fieldByte(uint data, uint dimensions, uvec3 cell, uint prefix, out uint full) {
  full = 0u;
  const uvec3 shape = fieldXYZ(dimensions);
  if((dimensions&0x80000000u)!=0u) {
    const uint block = fieldBlock(data,shape,cell,prefix,full);
    if(block==0u)
      return 0u;
    const uint word = block+(cell.z&3u)*4u+(cell.y&3u);
    return (shootWords[data+word] >> ((cell.x&3u)*8u)) & 255u;
    }
  const uint i = (cell.z*shape.y+cell.y)*shape.x+cell.x;
  return (shootWords[data+(i>>2u)] >> ((i&3u)*8u)) & 255u;
  }

uint subcellShift(vec3 p) {
  const uvec3 halfCell = uvec3(greaterThanEqual(p,vec3(0.5)));
  return 4u*(halfCell.x + 2u*halfCell.y + 4u*halfCell.z);
  }

// Only the full brick carries profiles. Residuals supply the current density.
// V6 has one word per cell. V7 ranks set bits in x-fastest order.
uint fieldProfile(uint data, uint full, uvec3 cell, bool packed) {
  const uint base = data+full+16u+SHOOT_PARTS-1u+8u;
  const uvec3 c = cell&3u;
  const uint i = c.x+4u*c.y+16u*c.z;
  if(!packed)
    return shootWords[base+i];
  // Fetch the contiguous header together. The lower half contributes
  // its entire population only for a cell in the upper half.
  const uint lo = shootWords[base];
  const uint hi = shootWords[base+1u];
  const uint first = shootWords[base+2u];
  const uint mask = i<32u ? lo : hi;
  const uint bit = 1u<<(i&31u);
  if((mask&bit)==0u)
    return 0x44444444u;
  const uint rank = uint(bitCount(mask&(bit-1u)) + bitCount(i<32u ? 0u : lo));
  return shootWords[data+first+rank];
  }

// Integrate projected needle area over the actual length inside each cell.
// Empty cells store a chessboard distance. Exit the largest guaranteed empty
// cube in one step, even for a grazing ray. No surface is drawn for a miss.
bool traceFieldCells(uvec2 region, vec3 ro, vec3 rd, float rayLimit, bool refine, out float hit) {
  const uint p = region.x;
  const uint box = p+7u+2u*(region.y&63u);
  const uvec3 lo = fieldXYZ(shootWords[box]);
  const uvec3 size = fieldXYZ(shootWords[box+1u])-lo;
  const uint dimensions = shootWords[p+4u];
  const uint prefix = (region.y>>6u)&127u;
  const float strength = float((region.y>>13u)&7u)/7.0;
  const uint data = p+7u+2u*shootWords[p+5u];
  const float len = length(rd);
  const vec3 dir = rd/max(len,1e-10);
  const vec3 inv = mix(vec3(-1.0),vec3(1.0),greaterThanEqual(dir,vec3(0.0)))/max(abs(dir),vec3(1e-12));
  const vec3 a = -ro*inv;
  const vec3 b = (vec3(size)-ro)*inv;
  const vec3 first = min(a,b), last = max(a,b);
  float t = max(max(first.x,first.y),max(first.z,0.0));
  const float end = min(min(last.x,last.y),min(last.z,len*rayLimit));
  if(t>=end)
    return false;
  // Rebase before stepping: the sun projection can start far from the crown.
  const vec3 start = clamp(ro+t*dir,vec3(0.0),vec3(size));
  const vec3 signDir = sign(inv);
  const vec3 side = max(signDir,vec3(0.0));
  const float span = end-t;
  float remaining = 0.69314718 * 64.0;
  float s = 0.0;
  for(uint n=0u;n<size.x+size.y+size.z && s<span;++n) {
#ifdef VOXEL_STATS
    ++rasterSteps;
#endif
    const vec3 local = clamp(start+(s+0.0001)*dir,vec3(0.0),vec3(size)-0.0001);
    const uvec3 cell = uvec3(local);
    uint full;
    const uint value = fieldByte(data,dimensions,cell+lo,prefix,full);
    const float skip = value<128u ? max(float(value)-1.0,0.0) : 0.0;
    // A missing directory entry skips the full 4³ brick. The region
    // origin need not be aligned with its lower corner.
    const vec3 edge = value==0u ? vec3(cell)-vec3((cell+lo)&3u)+4.0*side
                                : vec3(cell)+side+signDir*skip;
    const vec3 next = (edge-start)*inv;
    const float exitCell = max(s+0.0001,min(min(next.x,next.y),next.z));
    const float stop = min(span,exitCell);
    if(value>128u) {
      float rho = float(value-128u);
      const uint weights = refine ? fieldProfile(data,full,cell+lo,(region.y&0x10000u)!=0u) : 0x44444444u;
      if(weights!=0x44444444u) {
        // Use the entire cell chord even if a nearer hit clips the ray.
        // Otherwise the density would depend on submission order.
        const vec3 origin = start+s*dir-vec3(cell);
        const vec3 quarter = (exitCell-s)*0.25*dir;
        const uint a0 = (weights>>subcellShift(origin+quarter))&15u;
        const uint a1 = (weights>>subcellShift(origin+3.0*quarter))&15u;
        rho *= mix(1.0,float(a0+a1)*0.125,strength);
        }
      if((stop-s)*rho >= remaining) {
        hit = (t+s+remaining/rho)/len;
        return true;
        }
      remaining -= (stop-s)*rho;
      }
    s = stop;
    }
  return false;
  }

bool traceField(uvec2 region, vec3 ro, vec3 rd, float rayLimit, out float hit) {
  // Specialize the loop once per region. Subpixel rays never need the
  // octant lookup or its intermediate coordinates.
  if((region.y>>13u)!=0u && (shootWords[region.x+4u]&0x40000000u)!=0u)
    return traceFieldCells(region,ro,rd,rayLimit,true,hit);
  return traceFieldCells(region,ro,rd,rayLimit,false,hit);
  }

float fieldDensity(VoxelClusterHeader h, uint dimensions, ivec3 cell, uint prefix) {
  if(any(lessThan(cell,ivec3(0))) || any(greaterThanEqual(cell,ivec3(fieldXYZ(dimensions)))))
    return 0.0;
  uint full;
  return max(0.0,float(fieldByte(h.attrWordOff,dimensions,uvec3(cell),prefix,full))-128.0);
  }

vec3 fieldNormal(uint id, VoxelClusterHeader h, vec3 pos, mat3 world) {
  const uint shape = shootWords[h.brickWordOff-3u];
  const ivec3 c = ivec3(floor(pos));
  vec3 n;
  for(int i=0;i<3;++i) {
    ivec3 axis = ivec3(0);
    axis[i] = 1;
    n[i] = fieldDensity(h,shape,c-axis,fieldPrefix(id))-fieldDensity(h,shape,c+axis,fieldPrefix(id));
    }
  const uint at = shootPlacement(id);
  const mat3 tree = world*inverse(shootBasis(at));
  const vec3 point = shootPoint(at,h.originCm + pos*h.voxelSizeCm);
  vec3 hull = vec3(point.x,0.0,point.z);
  hull /= max(0.001,length(hull));
  hull.y = 0.45 + 0.45*clamp(point.y/1800.0,0.0,1.0);
  const vec3 outward = normalize(tree*hull);
  if(dot(n,n)==0.0)
    return outward;
  n = normalize(transpose(inverse(world))*n);
  return normalize((dot(n,outward)<0.0 ? -0.6 : 0.6)*n+0.4*outward);
  }

#endif
