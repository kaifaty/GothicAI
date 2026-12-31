#include "materials/vis_queue.glsl"
#ifndef SHOOT_SELECT_GLSL
#define SHOOT_SELECT_GLSL

#define SHOOT_BINDING 21
#include "materials/shoot_data.glsl"
layout(binding = 22, std430) readonly buffer ShootMeta { uvec4 shootPoseMeta[]; };
layout(binding = 23, std430) readonly buffer ShootPoses { TreePose shootPoses[]; };
layout(binding = 24, std430) buffer ShootJobs { uvec4 shootJobs[]; };

// All vertices of one shoot use the same two bones. Build the posed transform
// once, with the same weights and world wind as the raster and resolve passes.
mat4x3 shootPose(PagedInstance inst, uint at) {
  if(inst.rigPoseRef!=0u) {
    const uvec4 meta = shootPoseMeta[inst.rigPoseRef-1u];
    if(meta.x!=TREE_INVALID_POSE && meta.z!=0u) {
      const uint skin = shootWords[at + 12u];
      const TreePose a = shootPoses[meta.x + (skin & 4095u)];
      const TreePose b = shootPoses[meta.x + ((skin >> 12u) & 4095u)];
      const float w = crownWeight(skin,shootMotionError(at),meta.w,false);
      return transpose(mat3x4(mix(b.x,a.x,w), mix(b.y,a.y,w), mix(b.z,a.z,w)));
      }
    }
  return mat4x3(1.0);
  }

mat4x3 shootWorld(PagedInstance inst, uint at) {
  Instance obj = pullInstance(inst.instanceId);
  applyWorldWind(obj.mat, obj.deformPtr, obj.deformCount, scene.worldWind);
  const mat3 basis = shootBasis(at);
  mat4x3 local = mat4x3(basis[0],basis[1],basis[2],shootOrigin(at));
  return obj.mat * mat4(shootPose(inst,at) * mat4(local));
  }

vec3 shootExtent(mat4x3 world, uint at) {
  const vec3 halfSize = shootXYZ(at);
  return abs(world[0])*halfSize.x + abs(world[1])*halfSize.y + abs(world[2])*halfSize.z + 0.25;
  }

vec3 shootCenter(mat4x3 world, uint at) {
  return world * vec4(shootXYZ(at),1.0);
  }

float shootRadius() {
  return clamp(push.lodHeight*(100.0/1440.0), 0.0, 100.0);
  }

// Keep the accepted near radius. Start replacing independent pieces over
// the next 60% of that radius, with the same distance for every projection.
const float SHOOT_BAND = 0.6;

// Project a 1 mm needle at the nearest point of the posed shoot. Keep the
// accepted near cut at 1440p and allow for changes in focal length and scale.
float needleRadius() {
  return max(shootRadius(),0.05*abs(push.lodProjection)*push.lodHeight);
  }

#ifdef VSM
const float THIN_LIMIT = 2.0;
#else
const float THIN_LIMIT = 8.5;
#endif

float outerRadius(uint slot) {
  const uint version = shootWords[shootWords[slot-1u]+1u];
  if(version==SHOOT_THINNED)
    return THIN_LIMIT*1.5*needleRadius();
  return shootRadius() * (version>=4u ? 1.0+SHOOT_BAND : 1.0);
  }

float shootDistance2(mat4x3 world, uint box) {
  const vec3 d = abs(shootCenter(world,box)-push.lodCamera.xyz)-shootExtent(world,box+4u);
  const vec3 outside = max(d,vec3(0));
  return dot(outside,outside);
  }

// Largest projected differential of a fine cell along either screen axis.
// Stagger thresholds by placement, never by frame or page. Only one level
// owns a shoot in each projection, including at a shared sun page edge.
uint fieldLevel(uint id, vec3 dx, vec3 dy) {
  const float footprint2 = max(dot(dx,dx),dot(dy,dy));
  const uint placement = (id>>12u)&8191u;
  const float jitter = float((placement*2654435761u)>>24u)/255.0;
#ifdef VSM
  const float limit = 0.55 + 0.20*jitter;
#else
  const float limit = 0.22 + 0.16*jitter;
#endif
  const uint level = fieldPrefix(id)==0u ? uint(footprint2<limit*limit) + uint(footprint2<0.25*limit*limit) : 0u;
  // Bits 9..11 are free only on field IDs. Fade in the subcell profile
  // between one and two pixels per parent cell. Keep subpixel work coarse.
  if(level!=0u || shootWords[shootBase(id)+1u]<6u)
    return level;
  return uint(round(7.0*clamp(sqrt(footprint2)-1.0,0.0,1.0)))<<9u;
  }

#ifdef VSM
#ifdef VSM_EMIT
void emitShadowField(PagedInstance inst, uint id, uint bucketId, uint entry, int mip) {
  // Omni projections retain the finest level. All pages of one sun mip
  // share the same orthographic differential, even across the atlas seam.
  const uint at = shootPlacement(id);
  const mat4x3 world = shootWorld(inst,at);
  if(mip<16 && sparseField(id)) {
    const float stepCm = uintBitsToFloat(shootWords[shootField(id)+3u]);
    const float scale = stepCm*0.5*float(VSM_PAGE_TBL_SIZE*VSM_PAGE_SIZE)/float(1u<<mip);
    const mat3 basis = transpose(mat3(scene.viewProject)*mat3(world));
    id |= fieldLevel(id,basis[0]*scale,basis[1]*scale);
    }
  uint bin = 0u;
  if(mip<16 && shootControl.length()>320)
    bin = sunDepthBin(shootCenter(world,at+16u));
  enqueueVsmVoxel(inst,id,bucketId,entry,mip,bin);
  }
#endif
#else
// Use the posed field bounds instead of the wind envelope for the final
// frustum and current-depth tests. A near-plane crossing stays at full detail.
bool projectField(PagedInstance inst, inout uint id) {
  const mat4 m = scene.viewProject * mat4(shootWorld(inst,shootPlacement(id)));
  const uint first = shootField(id);
  const vec4 origin = m * vec4(shootXYZ(first),1.0);
  const float stepCm = uintBitsToFloat(shootWords[first+3u]);
  const vec3 dimensions = vec3((uvec3(shootWords[first+4u])>>uvec3(0,10,20))&1023u);
  const vec4 clip = origin + m*vec4(dimensions*(stepCm*0.5),0.0);
  const vec2 pixels = scene.screenRes*0.5;
  if(clip.w>0.0) {
    const mat4 rows = transpose(m);
    const vec2 k = pixels*(stepCm/clip.w);
    const vec2 ndc = clip.xy/clip.w;
    id |= fieldLevel(id,(rows[0].xyz-ndc.x*rows[3].xyz)*k.x,(rows[1].xyz-ndc.y*rows[3].xyz)*k.y);
    }
  const uint p = shootField(id);
  const vec3 size = vec3((uvec3(shootWords[p+4u])>>uvec3(0,10,20))&1023u);
  const vec3 halfSize = size*(0.5*uintBitsToFloat(shootWords[p+3u]));
  const vec4 c = origin + m*vec4(halfSize,0.0);
  const vec4 r = abs(m[0])*halfSize.x + abs(m[1])*halfSize.y + abs(m[2])*halfSize.z;
  if(c.z+r.z<0.0 || c.z-r.z>c.w+r.w || any(greaterThan(abs(c.xy)-r.xy,vec2(c.w+r.w))))
    return false;
  if(c.w<=r.w || c.z<=r.z) {
    id &= ~3u;
    if(shootWords[shootBase(id)+1u]>=6u)
      id |= 7u<<9u;
    return true;
    }
  const vec3 mid = c.xyz/c.w;
  const vec3 pad = (r.xyz+abs(mid)*r.w)/(c.w-r.w);
  const vec2 lo = (mid.xy-pad.xy+1.0)*0.5;
  const vec2 hi = (mid.xy+pad.xy+1.0)*0.5;
  if(any(greaterThan(ceil(lo*scene.screenRes-0.51),floor(hi*scene.screenRes-0.49))))
    return false;
#ifdef HIZ
  return hiZTest(vec4(lo,hi),mid.z-pad.z);
#else
  return true;
#endif
  }
#endif

#ifndef SHOOT_EXPAND
uint contourRef(uint slot, uint meshlet) {
  const uint base = shootWords[slot-1u];
  const uint page = ((meshlet >> 10u) & 0x1fffffu) * CLUSTER_PAGE_WORDS;
  const uint ci = pageWords[page + pageWords[page+7u] + (meshlet & 1023u)];
  return shootWords[base + 8u + ci];
  }

uint contourId(uint slot, uint ref) {
  return 0xc0000000u | ((slot-1u) << 25u) | (((ref & 0x7fffffffu)-1u) << 12u);
  }

#ifdef VSM
// The BVH covers the full range of wind. At the cut, every contour of a
// placement has one skin and shares the same rest sphere (including rounding).
// Keep the original envelope through the needle transition in both passes.
vec4 posedContourBounds(PagedInstance inst, uint meshlet, vec4 bounds, mat4x3 mat, float pad) {
  const uint slot = (inst.flags >> 8u) & 63u;
  if(slot==0u || inst.rigPoseRef==0u)
    return bounds;
  const vec3 d = bounds.xyz - push.lodCamera.xyz;
  const float reach = outerRadius(slot)+bounds.w;
  if(dot(d,d)<=reach*reach)
    return bounds;
  const uint ref = contourRef(slot,meshlet);
  if(ref==0u)
    return bounds;
  const uint at = shootPlacement(contourId(slot,ref));
  const mat4x3 pose = mat * mat4(shootPose(inst,at));
  const vec3 center = pose * vec4(shootXYZ(at+24u),1.0);
  const float radius = uintBitsToFloat(shootWords[at+27u])*clusterLodScale(pose)+pad+0.25;
  const vec3 delta = center-push.lodCamera.xyz;
  const float nearLimit = outerRadius(slot)+radius;
  return dot(delta,delta)>nearLimit*nearLimit && radius<bounds.w ? vec4(center,radius) : bounds;
  }
#endif

mat4x3 bonePose(PagedInstance inst, uint bone) {
  if(inst.rigPoseRef!=0u) {
    const uvec4 meta = shootPoseMeta[inst.rigPoseRef-1u];
    if(meta.x!=TREE_INVALID_POSE && meta.z!=0u) {
      const TreePose p = shootPoses[meta.x + min(bone,meta.z-1u)];
      return transpose(mat3x4(p.x,p.y,p.z));
      }
    }
  return mat4x3(1.0);
  }

// The stored sphere of a voxel cluster holds the strongest wind and reaches pages and pixels the cluster never does.
// Pose the sphere of its cells instead (ClusterVoxels::writeRestBounds). Bricks mix the two bones with their own
// weights, so every cell stays in the hull of the two posed spheres.
vec4 posedVoxelBounds(PagedInstance inst, uint meshlet, vec4 bounds, mat4x3 mat, float pad) {
  const uint page  = ((meshlet>>10u)&0x1FFFFFu)*CLUSTER_PAGE_WORDS;
  const uint at    = page + pageWords[page+3u] + (meshlet&1023u)*16u;
  const uint bones = pageWords[at+9u];
  if((bones&(1u<<24u))==0u)
    return bounds;
  const vec3 origin = vec3(ivec3(pageWords[at+4u],pageWords[at+5u],pageWords[at+6u]))*uintBitsToFloat(pageWords[page+4u]);
  const vec3 cell = vec3((uvec3(pageWords[at+12u])>>uvec3(0u,8u,16u))&255u);
  const vec4 center = vec4(origin+cell*(0.5*uintBitsToFloat(pageWords[at+14u])),1.0);
  const mat4x3 first  = mat * mat4(bonePose(inst,bones&4095u));
  const mat4x3 second = mat * mat4(bonePose(inst,(bones>>12u)&4095u));
  const vec3 a = first*center, b = second*center;
  const float scale = max(clusterLodScale(first),clusterLodScale(second));
  const float radius = uintBitsToFloat(pageWords[at+13u])*scale + 0.5*distance(a,b) + pad + 0.25;
  return radius<bounds.w ? vec4(0.5*(a+b),radius) : bounds;
  }

// The old cut still owns streaming and LOD. For a field there is one
// ray-traced placement per leader, irrespective of its old triangle count.
uint fieldOwner(PagedInstance inst, uint meshlet) {
  const uint slot = (inst.flags >> 8u) & 63u;
  if(slot==0u || !densityVersion(shootWords[shootWords[slot-1u]+1u]))
    return 0u;
  const uint ref = contourRef(slot,meshlet);
  if(ref==0u)
    return 0u;
  return (ref & 0x80000000u)!=0u ? contourId(slot,ref) : 1u;
  }

// The cooker puts every contour cluster of a shoot on the same page with
// identical bounds and parent. Only the leader submits a replacement.
uint nearShoot(PagedInstance inst, uint meshlet, vec4 bounds, out bool leader) {
  leader = false;
  const uint slot = (inst.flags >> 8u) & 63u;
  if(slot==0u || inst.rigPoseRef==0u)
    return 0u;
  const float radius = outerRadius(slot);
  const vec3 d = bounds.xyz - push.lodCamera.xyz;
  if(dot(d,d) > (radius+bounds.w)*(radius+bounds.w))
    return 0u;
  const uint ref = contourRef(slot,meshlet);
  if(ref==0u)
    return 0u;
  const uint id = contourId(slot,ref);
  const uint at = shootPlacement(id);
  const mat4x3 world = shootWorld(inst, at);
  if(hasShootField(id) && shootWords[shootBase(id)+shootWords[shootBase(id)+7u]-1u]!=0u)
    return 0u;
  const float dist2 = shootDistance2(world,at+16u);
  if(dist2>radius*radius)
    return 0u;
  leader = (ref & 0x80000000u)!=0u;
  if(shootWords[shootBase(id)+1u]==SHOOT_THINNED) {
    // Never choose a different range on the far side of a page boundary.
    // Stagger the coarser switches by placement, independently of the frame.
    const float scale = clamp(clusterLodScale(world),1.0,1.35);
    const float phase = float(((ref&8191u)*2654435761u)>>24u)*(0.16/255.0)+0.92;
    const float distanceCm = sqrt(dist2);
    const float r = needleRadius()*scale;
    const float k = distanceCm/max(0.0001,r*phase);
    if(k>THIN_LIMIT) {
      leader = false;
      return 0u;
      }
#ifdef VSM
    // Both fine sun levels sample a wider footprint than a single needle.
    // Share a reduced range across pages and keep the solid paged mesh beyond it.
    return id | (k<=1.05 ? 3u : 4u);
#else
    if(distanceCm<=r)
      return id;
    // Switch the intermediate templates at about 0.74, 0.45 and 0.27 px
    // per millimetre before placement jitter. Keep both end cuts unchanged.
    return id | (1u + uint(k>1.35) + uint(k>2.2) + uint(k>3.7));
#endif
    }
  return id;
  }

bool queueShoot(uvec4 job, out uint index) {
  index = atomicAdd(shootControl[3],1u);
  if(index >= shootJobs.length())
    return false;
  shootJobs[index] = job;
  atomicMax(shootControl[0],index+1u);
  return true;
  }

bool queueShoot(uvec4 job) {
  uint index;
  return queueShoot(job,index);
  }
#endif

// A whole shoot box often encloses empty space. Refine only if an actual
// group reaches the near sphere. Make this decision before either visibility
// test so a shadow page outside the frustum still sees the same geometry.
#ifdef SHOOT_EXPAND
shared uint nearGroup;
#endif

// The prefix owns ranks [1,k]. Only the residual of ranks (k,128] is
// enqueued as a field. Never derive k from a frustum or shadow page.
uint refineShoot(uvec4 job, mat4x3 world, uint first, uint count, uint lane, uint stride) {
#ifdef SHOOT_EXPAND
  if(lane==0u)
    nearGroup = 0u;
  barrier();
#endif
  const float radius = shootRadius();
  const bool parts = hasShootParts(job.y);
  uint selected = 0u;
  for(uint g=lane;g<count;g+=stride) {
    const float d2 = shootDistance2(world,first+g*8u);
    if(d2<=radius*radius) {
      selected = SHOOT_PARTS;
      break;
      }
    if(parts && radius>0.0) {
      const float t = 1.0 - (sqrt(d2)-radius)/(SHOOT_BAND*radius);
      selected = max(selected,uint(clamp(t,0.0,1.0)*float(SHOOT_PARTS)));
      }
    }
#ifdef SHOOT_EXPAND
  if(selected!=0u)
    atomicMax(nearGroup,selected);
  barrier();
  selected = nearGroup;
  if(lane==0u && selected==0u)
    atomicAdd(shootControl[3],uint(-1));
#endif
  if(lane==0u && selected!=0u)
    atomicXor(shootControl[7], (job.x*0x9e3779b9u) ^ (job.y>>12u) ^ job.z);
  return selected;
  }

bool selectedGroup(uint group, uint prefix) {
  return prefix==SHOOT_PARTS || (shootWords[group+7u]>>16u)<=prefix;
  }

// In a v8 job the low bits hold a range index until expansion. Convert it
// to an actual local meshlet ID before replay, culling or rasterization.
uint shootRange(inout uint id, uint lane, out bool thinned) {
  const uint base = shootBase(id);
  const uint count = shootWords[shootPlacement(id)+15u];
  thinned = shootWords[base+1u]==SHOOT_THINNED;
  if(!thinned)
    return count;
  const uint level = id&4095u;
  const uint dir = base+shootWords[base+7u]-2u*shootWords[base+4u]+2u*((id>>12u)&8191u);
  const uint a = shootWords[dir], b = shootWords[dir+1u];
  const uvec4 end = uvec4(a&65535u,a>>16u,b&65535u,b>>16u);
  const uint first = level==0u ? 0u : end[level-1u];
  id = (id & ~4095u) | first;
#if !defined(VSM) || defined(VSM_EMIT)
  if(lane==0u)
    atomicAdd(shootControl[18u+level],1u);
#endif
  return (level==4u ? count : end[level])-first;
  }

#ifdef VSM
layout(binding = 26, std430) buffer SunBudget {
  uint useContours;
  uint extraPairs[2*VSM_RING_BINS];
  uint replayDemand; // zero disables replay, otherwise bounds both ends of the voxel queue
  } shootBudget;

#ifdef SHOOT_EXPAND
// The queue grows from the front. Each job needs 64 more slots at the
// back, one lane mask per slot. 64 lanes x 64 bits cover 4096 groups.
bool sunMasksFit() {
  return shootControl[0]<=uint(shootJobs.length())/65u;
  }
#endif

#ifdef SHOOT_BUDGET
// Mirror the prefix and hysteresis of vsm_cull_meshlets.admit. A new
// representation must not push any other shadow caster out of the list.
void admitSunShoots() {
  uint sum = 0u;
  const uint low = push.pairCap-push.pairCap/8u;
  bool fits = true;
  for(uint bin=0u;bin<VSM_PAIR_BINS;++bin) {
    uint demand = vsm.header.pairDemand[bin];
    const uint ring = bin-VSM_LAMP_BINS;
    if(ring<2u*VSM_RING_BINS)
      demand += shootBudget.extraPairs[ring];
    const bool drawn = (vsm.header.admitPrevBits[bin/32u] & (1u<<(bin%32u)))!=0u;
    const uint limit = drawn && shootBudget.useContours==0u ? push.pairCap : low;
    if(demand>limit || sum>limit-demand) {
      fits = false;
      break;
      }
    sum += demand;
    }
  for(uint i=0u;i<2u*VSM_RING_BINS;++i) {
    if(fits)
      vsm.header.pairDemand[VSM_LAMP_BINS+i] += shootBudget.extraPairs[i];
    shootBudget.extraPairs[i] = 0u;
    }
  shootBudget.useContours = fits ? 0u : 1u;
  // A successful budget admits *every* bin. Only then can the emit pass
  // reuse the entire demand queue. Inline work has no saved job to replay.
  shootBudget.replayDemand = fits && sunMasksFit() && shootControl[5]==0u ? max(sum,1u) : 0u;
  if(shootBudget.replayDemand==0u) {
    shootControl[0] = 0u;
    for(uint i=3u;i<8u;++i)
      shootControl[i] = 0u;
    }
  }
#endif

#ifdef VSM_EMIT
void writeSunGroup(PagedInstance inst, uvec4 job, bool detail, uint g, uint dst) {
  if(dst>=push.pairCap) {
    atomicAdd(shootControl[6],1u);
    return;
    }
  const uint id = detail ? job.y+g : (job.w & ~1023u) | shootWords[shootBase(job.y)+shootWords[shootPlacement(job.y)+23u]+g];
  payload[dst] = uvec4(inst.instanceId, id, inst.bucketId, (inst.commandId << 16u) | job.z);
  }

void countSunGroups(PagedInstance inst, ivec3 page, bool detail, uint hits, uint paired) {
  if(hits==0u)
    return;
  if(hits>paired)
    atomicAdd(cmd[inst.commandId].instanceCount,hits-paired);
  if((push.flags & 262144u)!=0u)
    atomicAdd(vsmVoxelInd[17u+vsmPairBand(page.z)],hits);
  if(detail)
    atomicAdd(shootControl[4],hits);
  }
#endif

// Page decisions are local to this pass, including off-camera casters.
void sunShoot(uvec4 job, uint lane, uint stride) {
  const uint partner = (job.z>>16u)-1u;
  job.z &= 65535u;
  const PagedInstance inst = pagedInstances[job.x];
  const uint data = vsm.pageList[job.z];
  const ivec3 page = unpackVsmPageInfo(data);
  bool thinned;
  const uint count = shootRange(job.y,lane,thinned);
#ifdef SHOOT_EXPAND
  const uint mask = uint(shootJobs.length()) - (gl_WorkGroupID.x+1u)*64u + lane;
#ifdef VSM_EMIT
  if(shootBudget.replayDemand!=0u) {
    const uvec4 saved = shootJobs[mask];
    const bool detail = saved.z!=0u;
    if(saved.z<SHOOT_PARTS && hasShootField(job.y)) {
      if(lane==0u)
        emitShadowField(inst,job.y | (saved.z<<2u),inst.bucketId,job.z,page.z);
      if(!detail)
        return;
      }
    const uint hits = uint(bitCount(saved.x)+bitCount(saved.y));
    if(hits==0u)
      return;
    uint dst = atomicAdd(vsm.header.meshletCount,hits);
    // Each leader links its pages in descending queue order. For each
    // level, only the last queued hit of a group can participate. All
    // additional pages across a boundary keep their regular draws.
    uvec2 unique = saved.xy;
    uvec2 overlap = uvec2(0u);
    uint otherJob = 0u;
    if(detail && partner!=INVALID_INDEX && shootBudget.replayDemand<=uint(vsmVoxelClusters.length())) {
      for(uint k=partner;k!=gl_WorkGroupID.x;) {
        const uvec4 other = shootJobs[uint(shootJobs.length())-(k+1u)*64u+lane];
        if((other.w & 0x8000u)==(saved.w & 0x8000u)) {
          if(k>gl_WorkGroupID.x)
            unique &= ~other.xy;
          } else if(other.z!=0u) {
          overlap |= other.xy;
          otherJob = max(otherJob,k);
          }
        k = other.w>>16u;
        }
      }
    const uvec2 commonMask = unique & overlap;
    const uint sharedHits = uint(bitCount(commonMask.x)+bitCount(commonMask.y));
    const uint written = min(hits,push.pairCap-min(dst,push.pairCap));
    countSunGroups(inst,page,detail,written,sharedHits);
    // Admission includes every voxel and both logical page hits. The queue
    // grows from the front for voxels and from the back for shared groups.
    uint dual = 0u;
    if(sharedHits!=0u && page.z==0) {
      dual = atomicAdd(vsmVoxelInd[27],sharedHits);
      const uint end = dual+sharedHits;
      atomicMax(vsmVoxelInd[24],min(end,32768u));
      atomicMax(vsmVoxelInd[25],(end+32767u)>>15u);
      }
    for(uint i=0u;i<2u;++i) {
      for(uint word=saved[i];word!=0u;word&=word-1u) {
        const uint g = lane + stride*(uint(findLSB(word))+32u*i);
        if((word & -word & commonMask[i])!=0u) {
          // Keep both page records for accounting and dynamic dirty bits.
          payload[dst++] = uvec4(inst.instanceId,job.y+g,inst.bucketId,(inst.commandId<<16u) | 0x8000u | job.z);
          if(page.z==0) {
            // Follow the same priority order as the level-one invocation.
            uint k = otherJob;
            do {
              const uvec4 other = shootJobs[uint(shootJobs.length())-(k+1u)*64u+lane];
              if((other.w & 0x8000u)!=0u && other.z!=0u && (other[i] & word & -word)!=0u) {
                vsmVoxelClusters[uint(vsmVoxelClusters.length())-1u-dual++] =
                    uvec4(inst.instanceId,job.y+g,inst.bucketId,job.z | ((other.w & 8191u)<<16u));
                break;
                }
              k = other.w>>16u;
              } while(k!=otherJob);
            }
          } else {
          writeSunGroup(inst,job,detail,g,dst++);
          }
        }
      }
    return;
    }
#else
  uvec2 bits = uvec2(0u);
#endif
#endif
  const uint at = shootPlacement(job.y);
  const mat4x3 world = shootWorld(inst,at);
  const ivec2 size = unpackVsmPageSize(data);
  const uint bin = vsmSunBin(page,size);
  const uint first = shootGroup(job.y);
  const uint selected = thinned ? SHOOT_PARTS : refineShoot(job,world,first,count,lane,stride);
  const bool detail = selected!=0u;
  const bool residual = selected<SHOOT_PARTS && hasShootField(job.y);
  const uint baseline = hasShootField(job.y) ? 1u : shootWords[at+19u];
#ifdef VSM_EMIT
  if(residual) {
    if(lane==0u)
      emitShadowField(inst,job.y | (selected<<2u),inst.bucketId,job.z,page.z);
    if(!detail)
      return;
    }
#endif
  const uint n = detail ? count : baseline;
  uint hits = 0u;
  for(uint g=lane;g<n;g+=stride) {
    if(detail) {
      const uint group = first + g*8u;
      if(!selectedGroup(group,selected))
        continue;
      const vec3 p = shootCenter(world,group);
      // Project the axes before enclosing the group in an axis-aligned
      // rectangle. A world AABB spills onto otherwise empty neighbour pages.
      const vec3 c = (scene.viewProject * vec4(p,1.0)).xyz;
      const mat3 basis = mat3(scene.viewProject)*mat3(world);
      const vec3 pad = (abs(scene.viewProject[0].xyz)+abs(scene.viewProject[1].xyz)+abs(scene.viewProject[2].xyz))*0.25;
      const vec3 e = mat3(abs(basis[0]),abs(basis[1]),abs(basis[2])) * shootXYZ(group+4u) + pad;
      const vec4 box = vec4(c.xy-e.xy,c.xy+e.xy);
      if(c.z-e.z>1.0 || c.z+e.z<0.0 || !vsmClusterPageOverlap(box,page,size,scene.vsmPageOrigin,false,false))
        continue;
      }
#if defined(SHOOT_EXPAND) && !defined(VSM_EMIT)
    bits[g>>11u] |= 1u<<((g>>6u)&31u);
#endif
#ifdef VSM_EMIT
    const uint dst = atomicAdd(vsm.header.meshletCount,1u);
    writeSunGroup(inst,job,detail,g,dst);
    if(dst>=push.pairCap)
      continue;
#endif
    ++hits;
    }
#ifndef VSM_EMIT
#ifdef SHOOT_EXPAND
  if(sunMasksFit())
    shootJobs[mask] = uvec4(bits,selected,job.z | (uint(page.z)<<15u) | (partner<<16u));
#endif
  // A partial shoot still needs its reserved field/page pair. Only a
  // complete replacement releases the baseline, once per page.
  if(detail && (hits!=0u || lane==0u))
    atomicAdd(shootBudget.extraPairs[bin-VSM_LAMP_BINS],hits-(lane==0u && !residual ? baseline : 0u));
#else
  countSunGroups(inst,page,detail,hits,0u);
#endif
  }

#ifndef SHOOT_EXPAND
#ifndef VSM_EMIT
// A single contour leader owns these links. Keep the original parallel
// page jobs and pair only distinct levels of the same opaque shoot.
void queueSunShoot(uvec4 job, inout uint pending) {
  uint index;
  if(!queueShoot(job,index)) {
    atomicAdd(shootControl[5],1u);
    sunShoot(job,0u,1u);
    return;
    }
  if((push.flags & 524288u)==0u)
    return;
  if(pending==INVALID_INDEX) {
    const PagedInstance inst = pagedInstances[job.x];
    const Bucket b = bucket[inst.bucketId];
    const Instance obj = pullInstance(inst.instanceId);
    if((b.flags & (BK_SOLID | BK_STRAND | BK_MORPH | BK_SKIN))==BK_SOLID &&
       (b.extraFlags & BK2_AQUATIC_MASK)==0u && obj.fatness==0.0 && obj.deformCount==0u)
      pending = index;
    return;
    }
  // Insert after the oldest job. A singleton keeps its unlinked marker.
  const uint oldest = shootJobs[pending].z;
  const uint prev = (oldest>>16u)==0u ? pending+1u : oldest>>16u;
  shootJobs[index].z = job.z | (prev<<16u);
  shootJobs[pending].z = (oldest & 65535u) | ((index+1u)<<16u);
  }
#else
bool replaceSunShoot(uint idx, uint id, bool leader, uint entry, uint meshlet) {
  if(id==0u)
    return false;
  if(shootBudget.replayDemand!=0u)
    return true;
  if(shootBudget.useContours!=0u) {
    if(leader)
      atomicAdd(shootControl[5],1u);
    return false;
    }
  if(leader) {
    const uvec4 job = uvec4(idx,id,entry,meshlet);
    // In the unlikely event of queue saturation, do the same work inline.
    // Dropping a job or making a different choice per pass breaks admission.
    if(!queueShoot(job)) {
      atomicAdd(shootControl[5],1u);
      sunShoot(job,0u,1u);
      }
    }
  return true;
  }
#endif
#endif
#else
// Allocate the whole visible set or none of it. A missing streaming page
// never reaches this code: the normal BVH cut keeps its voxel parent.
uint reserveShoot(uint count) {
  // One add per shoot. A compare/exchange loop here queued up all of them behind a single counter.
  // Past the end the counter only stays clamped: giving slots back could hand one out twice.
  const uint cap = visPayload.length();
  const uint old = atomicAdd(visDrawIndirect[12],count);
  if(old<=cap && count<=cap-old)
    return old;
  atomicMin(visDrawIndirect[12],cap);
  return INVALID_INDEX;
  }

uint reserveHardware(uint count) {
  const uint start = atomicAdd(visDrawIndirect[25],count);
  const uint end = start+count;
  atomicMax(visDrawIndirect[28],min(end,32768u));
  atomicMax(visDrawIndirect[29],(end+32767u)>>15u);
  return start;
  }

void writeShoot(PagedInstance inst, uint id, uint dst, uint hw, uint level) {
  visPayload[dst] = uvec4(inst.instanceId,id,inst.bucketId,(inst.rigPoseRef<<8u) | level);
  visIndexLists[visHwTwoIndex(visPayload.length(), hw)] = dst;
  }

void submitField(PagedInstance inst, uint id, uint level, uint dst) {
  visPayload[dst] = uvec4(inst.instanceId,id,inst.bucketId,crownVisibilityWord(inst.flags,level,inst.rigPoseRef));
  const uint slot = atomicAdd(visDrawIndirect[55],1u);
  visIndexLists[visVoxelIndex(visPayload.length(), slot)] = dst;
  if(shootControl.length()>320) {
    const uint at = shootPlacement(id);
    // +16 is template-local. The contour sphere at +24 already includes
    // the placement transform and must not be transformed a second time.
    const vec3 center = shootCenter(shootWorld(inst,at),at+16u);
    const float distanceCm = length(center-push.lodCamera.xyz);
    recordVoxel(slot,voxelBin(distanceCm),uvec4(dst));
    }
  atomicMax(visDrawIndirect[52],min(slot+1u,push.maxGroupsX));
  atomicAdd(shootControl[8u+(id&3u)],1u);
  if(fieldPrefix(id)!=0u)
    atomicAdd(shootControl[12],1u);
  }

void cameraField(PagedInstance inst, uint id, uint level) {
  if(sparseField(id) && !projectField(inst,id)) {
    atomicAdd(shootControl[11],1u);
    return;
    }
  // One slot per placement, just like a voxel cluster. A compare/exchange
  // retry loop here serializes the entire forest on the payload counter.
  const uint dst = atomicAdd(visDrawIndirect[12],1u);
  if(dst>=visPayload.length()) {
    atomicMin(visDrawIndirect[12],visPayload.length());
    atomicAdd(visDrawIndirect[7],1u);
    atomicAdd(shootControl[6],1u);
    return;
    }
  submitField(inst,id,level,dst);
  }

void restoreContour(uvec4 job, bool fallback) {
  const PagedInstance inst = pagedInstances[job.x];
  const uint at = shootPlacement(job.y);
  const uint count = shootWords[at+19u];
  const uint first = shootBase(job.y) + shootWords[at+23u];
  if(fallback)
    atomicAdd(shootControl[5],1u);
  if(hasShootField(job.y)) {
    cameraField(inst,job.y,job.w);
    return;
    }
  const uint dst = reserveShoot(count);
  if(dst!=INVALID_INDEX) {
    const uint hw = reserveHardware(count);
    for(uint i=0u;i<count;++i)
      writeShoot(inst, (job.z & ~1023u) | shootWords[first+i],dst+i,hw+i,job.w);
    return;
    }
  // The regular draw list reserves the full asset per instance, including
  // all contour meshlets. Use it when even the fallback cannot fit VisBuffer.
  const uint command = inst.commandId;
  const uint start = atomicAdd(cmd[command].instanceCount,count);
  if(start+count>cmdCap[command]) {
    atomicMin(cmd[command].instanceCount,cmdCap[command]);
    atomicAdd(shootControl[6],1u);
    return;
    }
  const uint w = (push.flags & 4u)!=0u ? job.w<<24u : job.w;
  for(uint i=0u;i<count;++i)
    payload[cmd[command].writeOffset+start+i] = uvec4(inst.instanceId, (job.z & ~1023u) | shootWords[first+i],inst.bucketId,w);
  }

#ifdef SHOOT_EXPAND
shared uint prefix[64];
shared uint shootStart;
shared uint shootHardware;
void cameraShoot(uvec4 job) {
  const PagedInstance inst = pagedInstances[job.x];
  const uint lane = gl_LocalInvocationIndex;
  bool thinned;
  const uint count = shootRange(job.y,lane,thinned);
  const uint at = shootPlacement(job.y);
  const mat4x3 world = shootWorld(inst,at);
  const uint first = shootGroup(job.y);
  const uint selected = thinned ? SHOOT_PARTS : refineShoot(job,world,first,count,lane,64u);
  if(selected==0u) {
    if(lane==0u)
      restoreContour(job,false);
    return;
    }
  // 64 lanes x 64 bits cover all 4096 groups addressable in a template.
  uvec2 mask = uvec2(0u);
  for(uint g=lane;g<count;g+=64u) {
    const uint group = first + g*8u;
    if(!selectedGroup(group,selected))
      continue;
    const vec3 p = shootCenter(world,group);
    const vec3 r = shootExtent(world,group+4u);
    bool visible = true;
    for(int i=0;i<6;++i)
      visible = visible && dot(vec4(p,1.0),scene.frustrum[i]) >= -dot(r,abs(scene.frustrum[i].xyz));
    if(visible)
      mask[g>>11u] |= 1u<<((g>>6u)&31u);
    }
  prefix[lane] = uint(bitCount(mask.x)+bitCount(mask.y));
  barrier();
  if(lane==0u) {
    uint sum = 0u;
    for(uint i=0u;i<64u;++i) {
      const uint n = prefix[i];
      prefix[i] = sum;
      sum += n;
      }
    uint field = job.y | (selected<<2u);
    const bool residual = selected<SHOOT_PARTS && hasShootField(job.y) && projectField(inst,field);
    // All or none: a failed reservation must restore the complete field.
    shootStart = reserveShoot(sum+uint(residual));
    if(shootStart==INVALID_INDEX) {
      restoreContour(job,true);
      } else {
      if(residual)
        submitField(inst,field,job.w,shootStart+sum);
      if(sum!=0u) {
        shootHardware = reserveHardware(sum);
        atomicAdd(shootControl[4],sum);
        }
      }
    }
  barrier();
  if(shootStart==INVALID_INDEX)
    return;
  uint offset = prefix[lane];
  for(uint j=0u;j<2u;++j) {
    uint bits = mask[j];
    while(bits!=0u) {
      const uint g = lane + 64u*(uint(findLSB(bits))+32u*j);
      writeShoot(inst,job.y+g,shootStart+offset,shootHardware+offset,job.w);
      bits &= bits-1u;
      ++offset;
      }
    }
  }
#endif
#endif
#endif
