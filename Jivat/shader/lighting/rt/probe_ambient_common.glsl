#ifndef PROBE_AMBIENT_COMMON_GLSL
#define PROBE_AMBIENT_COMMON_GLSL

vec3 unprojectDepthAt(ivec2 fragCoord, float z, ivec2 screenSize, mat4 viewProjectInv) {
  const vec2 inPos = vec2(2 * fragCoord + ivec2(1, 1)) / vec2(screenSize) - vec2(1.0);
  const vec4 pos   = vec4(inPos.xy, z, 1.0);
  const vec4 ret   = viewProjectInv * pos;
  return ret.xyz / ret.w;
  }

Probe mkZeroProbe() {
  Probe px;
  px.bits = UNUSED_BIT;
  px.planes = 0u;
  return px;
  }

Probe readProbe(const ivec3 gridPos, const vec3 wpos, out uint id, inout bool err) {
  const uint h       = probeGridPosHash(gridPos) % hashTable.length();
  const uint count   = min(probeHeader.count, uint(probe.length()));
  uint       probeId = hashTable[h];

  [[loop]]
  for(uint i = 0u; i < count && probeId < count; ++i) {
    const Probe p = probe[probeId];
    if((p.bits & UNUSED_BIT) != 0u)
      err = true;

    if((p.bits & TRACED_BIT) == 0u) {
      probeId = p.pNext;
      continue;
      }

    if(!probeIsSame(p.pos, wpos, 0)) {
      probeId = p.pNext;
      continue;
      }
    id = probeId;
    return p;
    }

  return mkZeroProbe();
  }

struct ProbeGatherResult {
  bool  blocked;
  vec4  colorSum;
  float skyVisibilitySum;
  vec3  reflSum;
  vec3  throughSum;
  };

bool behindPlane(uint plane, vec3 ldir) {
  if(plane==0u)
    return false;
  vec2 oct = (vec2(plane&31u,(plane>>5u)&31u)-15.0)/15.0;
  vec3 n = i_octahedral_32(packSnorm2x16(oct));
  return dot(n,ldir)>float(plane>>10u)*0.5+1.0;
  }

bool blockedByPlanes(uint planes, vec3 ldir) {
  if((planes&31u)==probeCornerTag) {
    uvec3 sides = uvec3(planes) >> uvec3(5,12,19);
    vec3 depth = vec3(sides & 63u)*0.5 + 1.0;
    vec3 oriented = mix(ldir,-ldir,notEqual(sides & 64u,uvec3(0)));
    return any(greaterThan(oriented,depth));
    }
  return behindPlane(planes&0xFFFFu,ldir) || behindPlane(planes>>16u,ldir);
  }

void addProbe(vec3 wpos, uint probeId, uint bits, uint planes, vec3 pixelPos, vec3 pixelNorm,
              bool computeSkyVis, bool probeSpecOn, vec3 reflDir,
              bool crownThrough, vec3 throughDir, bool applyStoreScale,
              inout ProbeGatherResult res) {
  const vec3 ldir = wpos - pixelPos;
  if(dot(ldir, pixelNorm) <= 0.0)
    return;
  if((bits & TRACED_BIT) == 0u)
    return;

  if(planes!=0u && dot(ldir,ldir)<4.0*probeGridStep*probeGridStep &&
     blockedByPlanes(planes,ldir)) {
    res.blocked = true;
    return;
    }
  float weight = 1.0;
  // cosine weight from https://advances.realtimerendering.com/s2015/SIGGRAPH_2015_Remedy_Notes.pdf
  weight *= max(0.01, dot(normalize(ldir), pixelNorm));
  // distance based weight
  weight *= 1.0 / (dot(ldir, ldir) + 0.00001);
  if((bits & BAD_BIT) != 0u)
    weight *= 0.00001;

  vec4 sh[7];
  probeFetchSh(probesLighting, probeId, sh);
  if(applyStoreScale) {
    res.colorSum.rgb += probeShEval(sh, pixelNorm) * (1.0 / probeStoreScale) * weight;
    } else {
    res.colorSum.rgb += probeShEval(sh, pixelNorm) * weight;
    }
  res.colorSum.w += weight;
#if defined(MATERIAL_MAPS)
  if(computeSkyVis)
    res.skyVisibilitySum += probeReadSkyVisibility(bits, pixelNorm) * weight;
  if(probeSpecOn) {
    if(applyStoreScale)
      res.reflSum += probeShEval(sh, reflDir) * (1.0 / probeStoreScale) * weight;
    else
      res.reflSum += probeShEval(sh, reflDir) * weight;
    }
  if(crownThrough) {
    if(applyStoreScale)
      res.throughSum += probeShEval(sh, throughDir) * (1.0 / probeStoreScale) * weight;
    else
      res.throughSum += probeShEval(sh, throughDir) * weight;
    }
#endif
  }

void probeGather(vec3 basePos, vec3 pos, vec3 norm, int lod,
                 bool computeSkyVis, bool probeSpecOn, vec3 reflDir,
                 bool crownThrough, vec3 throughDir, bool applyStoreScale,
                 out ProbeGatherResult res, inout bool err) {
  res.blocked          = false;
  res.colorSum         = vec4(0.0);
  res.skyVisibilitySum = 0.0;
  res.reflSum          = vec3(0.0);
  res.throughSum       = vec3(0.0);

  probeQuery pq;
  probeQueryInitialize(pq, pos, lod);

  // The cage of a probe cell spans 14-28 pixels: most subgroups share it. Then lane i finds corner i in the hash
  // once for all lanes, and every lane weighs the eight probes for its own pixel (the same probes and weights).
  const bool sameCage = gl_SubgroupSize >= 8 && subgroupAllEqual(lod) && subgroupAllEqual(pq.pLow) &&
                        subgroupAllEqual(pq.pHigh) && (subgroupBallot(true).x & 0xFFu) == 0xFFu;
  if(sameCage) {
    uint myId   = 0u;
    uint myBits = UNUSED_BIT;
    uint myPlanes = 0u;
    if(gl_SubgroupInvocationID < 8u) {
      probeQuery q = pq;
      probeQueryProceed(q, int(gl_SubgroupInvocationID));
      const Probe p = readProbe(probeQueryGridPos(q), probeQueryWorldPos(q), myId, err);
      myBits = p.bits;
      myPlanes = p.planes;
      }
    for(uint i = 0u; i < 8u; ++i) {
      probeQuery q = pq;
      probeQueryProceed(q, int(i));
      const uint id   = subgroupShuffle(myId,   i);
      const uint bits = subgroupShuffle(myBits, i);
      addProbe(probeQueryWorldPos(q), id, bits, subgroupShuffle(myPlanes,i), basePos, norm,
               computeSkyVis, probeSpecOn, reflDir,
               crownThrough, throughDir, applyStoreScale, res);
      }
    } else {
    while(probeQueryProceed(pq)) {
      const vec3  wpos = probeQueryWorldPos(pq);
      const ivec3 gPos = probeQueryGridPos(pq);
      const vec3  ldir = wpos - basePos;
      if(dot(ldir, norm) <= 0.0)
        continue;
      uint probeId = 0u;
      const Probe p = readProbe(gPos, wpos, probeId, err);
      addProbe(wpos, probeId, p.bits, p.planes, basePos, norm,
               computeSkyVis, probeSpecOn, reflDir,
               crownThrough, throughDir, applyStoreScale, res);
      }
    }

  const float minW = uintBitsToFloat(0x00000008);
  if(res.colorSum.w <= minW) {
    if(res.blocked) {
      res.colorSum.w = 1.0;
      return;
      }
    if(applyStoreScale) {
      res.colorSum.rgb = probeReadIrradiance(probesLighting, 0u, norm);
      } else {
      vec4 sh0[7];
      probeFetchSh(probesLighting, 0u, sh0);
      res.colorSum.rgb = probeShEval(sh0, norm);
      }
    res.colorSum.w = 1.0;
#if defined(MATERIAL_MAPS)
    res.skyVisibilitySum = 1.0;
    if(probeSpecOn) {
      if(applyStoreScale) {
        res.reflSum = probeReadIrradiance(probesLighting, 0u, reflDir);
        } else {
        vec4 sh0[7];
        probeFetchSh(probesLighting, 0u, sh0);
        res.reflSum = probeShEval(sh0, reflDir);
        }
      }
    if(crownThrough) {
      if(applyStoreScale) {
        res.throughSum = probeReadIrradiance(probesLighting, 0u, throughDir);
        } else {
        vec4 sh0[7];
        probeFetchSh(probesLighting, 0u, sh0);
        res.throughSum = probeShEval(sh0, throughDir);
        }
      }
#else
    res.skyVisibilitySum = 1.0;
#endif
    } else {
    res.colorSum.rgb = res.colorSum.rgb / max(res.colorSum.w, minW);
#if defined(MATERIAL_MAPS)
    res.skyVisibilitySum /= max(res.colorSum.w, minW);
    if(probeSpecOn)
      res.reflSum        /= max(res.colorSum.w, minW);
    res.throughSum       /= max(res.colorSum.w, minW);
#else
    res.skyVisibilitySum = 1.0;
#endif
    }
  }

#endif
