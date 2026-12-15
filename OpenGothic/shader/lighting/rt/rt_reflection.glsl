#ifndef RT_REFLECTION_GLSL
#define RT_REFLECTION_GLSL

// Shared hardware ray-query reflection trace & hit-shading helper used by both
// water reflections (water_reflection.frag) and PBR surface reflections (surface_reflection_trace.frag).
// Expects the caller to include rt_common.glsl, tonemapping.glsl, scene.glsl, common.glsl,
// and (when GI_PROBES is defined) probe_common.glsl + lights_common.glsl, and declare:
//   UboScene (binding 0), rt_common (bindings 6..11), skyLUT (12), irradiance (13),
//   and when GI_PROBES: lightsTree (14), hashTable (15), probes (16), probesLighting (17).

const float SkyRayT         = 25000.0;       // sentinel hit distance for sky misses (fits RGBA16F)
const float RtReflMaxDist   = 200.0 * 100.0; // 200 m, matches probeRayDistance
const float RtShadowMaxDist = 500.0 * 100.0;

// 16-phase Halton(2,3) sequence in [-0.5, +0.5] for temporal supersampling.
vec2 rtHaltonJitter(uint frame) {
  const vec2 seq[16] = vec2[16](
    vec2( 0.000000, -0.166667), vec2(-0.250000,  0.166667),
    vec2( 0.250000, -0.388889), vec2(-0.375000, -0.055556),
    vec2( 0.125000,  0.277778), vec2(-0.125000, -0.277778),
    vec2( 0.375000,  0.055556), vec2(-0.437500,  0.388889),
    vec2( 0.062500, -0.462963), vec2(-0.187500, -0.129630),
    vec2( 0.312500,  0.203704), vec2(-0.312500, -0.351852),
    vec2( 0.187500, -0.018519), vec2(-0.062500,  0.314815),
    vec2( 0.437500, -0.240741), vec2(-0.468750,  0.092593)
  );
  return seq[frame & 15u];
  }

#if defined(RAY_QUERY)
vec3 pullPosition(uint id, uint vboOffset) {
  const float x = vbo[nonuniformEXT(id)].vert[vboOffset*9 + 0];
  const float y = vbo[nonuniformEXT(id)].vert[vboOffset*9 + 1];
  const float z = vbo[nonuniformEXT(id)].vert[vboOffset*9 + 2];
  return vec3(x, y, z);
  }

vec3 rtSkyIrradiance(vec3 n) {
  ivec3 d;
  d.x = n.x>=0 ? 1 : 0;
  d.y = n.y>=0 ? 1 : 0;
  d.z = n.z>=0 ? 1 : 0;

  n = n*n;

  vec3 ret = vec3(0);
  ret += texelFetch(irradiance, ivec2(0,d.x), 0).rgb * n.x;
  ret += texelFetch(irradiance, ivec2(1,d.y), 0).rgb * n.y;
  ret += texelFetch(irradiance, ivec2(2,d.z), 0).rgb * n.z;
  return ret;
  }

bool rtPlanetOcclusion(float y, vec3 sunDir) {
  const float h = RPlanet + max(y*0.1, 0.0);
  return rayIntersect(vec3(0.0, h, 0.0), sunDir, RPlanet)>=0.0;
  }

float rtShadowRay(vec3 origin, vec3 dir, float tMax) {
  rayQueryEXT rayQuery;
  rayQueryInitializeEXT(rayQuery, topLevelAS, RayFlagsShadow, CM_ShadowCaster, origin, 1.0, dir, tMax);
  rayQueryProceedShadow(rayQuery);
  if(rayQueryGetIntersectionTypeEXT(rayQuery, true) == gl_RayQueryCommittedIntersectionNoneEXT)
    return 1.0;
  return 0.0;
  }

float rtSunLight(vec3 norm, vec3 pos) {
  if(scene.sunDir.y<=0.0)
    return 0.0;
  const float lamb = max(dot(norm, scene.sunDir), 0.0);
  if(lamb<=0.0 || rtPlanetOcclusion(pos.y, scene.sunDir))
    return 0.0;
  return lamb * rtShadowRay(pos, scene.sunDir, RtShadowMaxDist);
  }

#if defined(GI_PROBES)
ivec3 rtHitCorner(vec3 pos, vec3 norm, float step) {
  return ivec3(round((pos + norm*(probeCageBias + 0.5*step))/step));
  }

bool rtLookupProbe(vec3 pos, vec3 norm, int lod, out uint id) {
  const float step    = probeGridStep * float(1 << lod);
  const ivec3 px      = rtHitCorner(pos, norm, step);
  const vec3  wpos    = vec3(px) * step;
  const ivec3 gridPos = px * (1 << lod);
  id = 0;
  if(dot(wpos - pos, norm)<0.0)
    return false;

  uint probeId = hashTable[probeGridPosHash(gridPos) % hashTable.length()];
  [[loop]]
  for(int i=0; i<8; ++i) {
    if(probeId>=probeHeader.count)
      return false;
    const Probe p = probe[probeId];
    if((p.bits & TRACED_BIT)!=0u && probeIsSame(p.pos, wpos, lod)) {
      if((p.bits & (NEW_BIT | BAD_BIT | UNUSED_BIT))!=0u)
        return false;
      id = probeId;
      return true;
      }
    probeId = p.pNext;
    }
  return false;
  }

bool rtFindProbe(vec3 pos, vec3 norm, out uint id) {
  const int lod = probeGridLod(pos, scene.camPos, scene.probeLodScale);
  if(rtLookupProbe(pos, norm, lod, id))
    return true;
  if(lod<12 && rtLookupProbe(pos, norm, lod+1, id))
    return true;
  return false;
  }

vec3 rtLocalLight(vec3 at, vec3 norm, float primaryRayT, float lobeSpread) {
  uint  stack[32];
  uint  ptr  = 0;
  uint  node = 0 | BVH_BoxNode;

  vec3  sumLight = vec3(0.0);
  float bestLum[2]   = float[2](0.0, 0.0);
  vec3  bestPos[2]   = vec3[2](vec3(0.0), vec3(0.0));
  vec3  bestCol[2]   = vec3[2](vec3(0.0), vec3(0.0));
  float bestRange[2] = float[2](0.0, 0.0);

  [[loop]]
  while(true) {
    const uint type = bvhGetNodeType(node);
    if(type==BVH_LightNode) {
      const BVHNode n     = lightsTree.node[node & 0x0FFFFFFFu];
      const float   range = uintBitsToFloat(n.ptrL);
      const vec3    toL   = n.lmin - at;
      const float   dist  = length(toL);
      if(dist<range) {
        const vec3  dirToL = toL / max(dist, 0.001);
        const float inten  = lightIntensity(norm, dist, -dirToL, range);
        if(inten>0.0) {
          const vec3  contrib = n.lmax * inten;
          const float lum     = dot(contrib, vec3(0.2126, 0.7152, 0.0722));
          if(lum>bestLum[0]) {
            sumLight     += bestCol[1];
            bestLum[1]    = bestLum[0];
            bestPos[1]    = bestPos[0];
            bestCol[1]    = bestCol[0];
            bestRange[1]  = bestRange[0];
            bestLum[0]    = lum;
            bestPos[0]    = n.lmin;
            bestCol[0]    = contrib;
            bestRange[0]  = range;
            }
          else if(lum>bestLum[1]) {
            sumLight     += bestCol[1];
            bestLum[1]    = lum;
            bestPos[1]    = n.lmin;
            bestCol[1]    = contrib;
            bestRange[1]  = range;
            }
          else {
            sumLight     += contrib;
            }
          }
        }
      }
    else if(type==BVH_BoxNode) {
      const BVHNode n     = lightsTree.node[node & 0x0FFFFFFFu];
      const bool    left  = bvhIntersectBox(at, n.lmin, n.lmax);
      const bool    right = bvhIntersectBox(at, n.rmin, n.rmax);
      if(left && right && ptr<stack.length()) {
        stack[ptr++] = n.ptrR;
        node = n.ptrL;
        continue;
        }
      if(left || right) {
        node = left ? n.ptrL : n.ptrR;
        continue;
        }
      }
    if(ptr==0)
      break;
    node = stack[--ptr];
    }

  // Adaptive secondary shadow-ray budget (Lumen-style): skip sub-threshold lamps, drop 2nd shadow ray
  // on distant/rough glossy cones, and skip secondary lamp shadow rays beyond 40 m.
  const int maxShadowRays = (primaryRayT > 4000.0) ? 0
                          : ((primaryRayT > 2000.0 || lobeSpread > 0.12) ? 1 : 2);
  for(int k=0; k<2; ++k) {
    if(bestLum[k]<=0.0)
      continue;
    if(k >= maxShadowRays || bestLum[k] < 0.015) {
      sumLight += bestCol[k];
      continue;
      }
    const vec3  toL     = bestPos[k] - at;
    const float dist    = length(toL);
    const float rayDist = dist - bestRange[k]*0.0375;
    const float sh      = rayDist<=0.0 ? 1.0 : rtShadowRay(at, toL/max(dist, 0.001), rayDist);
    sumLight += bestCol[k] * sh;
    }
  return sumLight;
  }
#endif

// Traces 1 reflection ray from `start + normalBiasDir * originBias` along `refl` and shades the hit
// in post-exposure HDR linear units. Returns vec4(radiance.rgb, storedRayT_cm).
// `lobeSpread`: 0.0 for mirror/water, ~0.5*roughness^2 for glossy PBR cones.
// `cullMask`: CM_Opaque | CM_Transparent for water; include CM_Water for PBR surfaces.
vec4 rtTraceReflection(vec3 start, vec3 normalBiasDir, vec3 refl, vec3 sky,
                       float camDist, float pixelAngle, float lobeSpread,
                       float originBias, float tMin, uint cullMask) {
  const uint  flags  = gl_RayFlagsSkipAABBEXT | gl_RayFlagsCullBackFacingTrianglesEXT;
  const vec3  origin = start + normalBiasDir * originBias;

  rayQueryEXT rayQuery;
  rayQueryInitializeEXT(rayQuery, topLevelAS, flags, cullMask,
                        origin, tMin, refl, RtReflMaxDist);
  rayQueryProceedAlphaTest(rayQuery);

  if(rayQueryGetIntersectionTypeEXT(rayQuery, true) == gl_RayQueryCommittedIntersectionNoneEXT)
    return vec4(sky, SkyRayT);

  const HitDesc hit  = pullCommitedHitDesc(rayQuery);
  const float   rayT = rayQueryGetIntersectionTEXT(rayQuery, true);
  const bool    face = !(rayQueryGetIntersectionFrontFaceEXT(rayQuery, true));

  const uint  id    = hit.instanceId;
  const uvec3 index = pullTrinagleIds(id, hit.primitiveId);

  const vec3 p0  = pullPosition(id, index.x);
  const vec3 p1  = pullPosition(id, index.y);
  const vec3 p2  = pullPosition(id, index.z);

  const vec2 uv0 = pullTexcoord(id, index.x);
  const vec2 uv1 = pullTexcoord(id, index.y);
  const vec2 uv2 = pullTexcoord(id, index.z);

  const vec3 nr0 = pullNormal(id, index.x);
  const vec3 nr1 = pullNormal(id, index.y);
  const vec3 nr2 = pullNormal(id, index.z);

  const vec3 b  = hit.baryCoord;
  const vec2 uv = b.x*uv0 + b.y*uv1 + b.z*uv2;
  vec3       nr = b.x*nr0 + b.y*nr1 + b.z*nr2;

  const mat3x3 matrix = mat3x3(rayQueryGetIntersectionObjectToWorldEXT(rayQuery, true));
  nr = normalize(matrix * nr);
  if(face && hit.flip)
    nr = -nr;
  if(dot(nr, refl) > 0.0)
    nr = -nr;

  // Ray-cone mip from exact hit-triangle texel density, pixel angular footprint, and GGX lobe spread.
  const vec3  e1         = matrix * (p1 - p0);
  const vec3  e2         = matrix * (p2 - p0);
  const float worldArea  = length(cross(e1, e2));
  const vec2  texSize    = vec2(textureSize(sampler2D(textures[nonuniformEXT(id)], smp), 0));
  const vec2  duv1       = (uv1 - uv0) * texSize;
  const vec2  duv2       = (uv2 - uv0) * texSize;
  const float uvArea     = abs(duv1.x * duv2.y - duv1.y * duv2.x);
  const float texelPerCm = sqrt(uvArea / max(worldArea, 1e-4));
  const float coneWidth  = camDist * pixelAngle + rayT * (pixelAngle + lobeSpread);
  const float grazing    = inversesqrt(max(abs(dot(refl, nr)), 0.15));
  const float mip        = clamp(log2(max(coneWidth * grazing * texelPerCm, 1.0)) + scene.mipBias, 0.0, 5.5);

  const vec3  diff   = textureLod(sampler2D(textures[nonuniformEXT(id)], smp), uv, mip).rgb;
  const vec3  albedo = min(textureAlbedo(diff), vec3(0.95));

  const vec3 hitPos = origin + refl * rayT;
  const vec3 at     = hitPos + nr * 1.5;

  const vec3 sunDirect = rtSunLight(nr, at) * scene.sunColor;

  vec3 indirect;
#if defined(GI_PROBES)
  uint probeId = 0;
  if(rtFindProbe(hitPos, nr, probeId)) {
    indirect = probeReadIrradiance(probesLighting, probeId, nr);
    } else {
    indirect = scene.ambient + rtSkyIrradiance(nr)*0.8 + (nr.y*0.25+0.75) * NightAmbient * Fd_Lambert;
    }
  const vec3 lampsExposed = rtLocalLight(at, nr, rayT, lobeSpread) * max(1.0, scene.exposure);
#else
  indirect = scene.ambient + rtSkyIrradiance(nr)*0.8 + (nr.y*0.25+0.75) * NightAmbient * Fd_Lambert;
  const vec3 lampsExposed = vec3(0.0);
#endif

  vec3 hitColor;
  if(hit.water) {
    // Water meshes in TLAS (CM_Water) reflect the sky via Fresnel over a deep sea-teal body rather than
    // exposing the below-horizon void behind the bay/river. Use flat up-normal on horizontal water sheets
    // to avoid coarse water-mesh triangle facets.
    const vec3 wN = (abs(nr.y) > 0.5) ? vec3(0.0, (nr.y >= 0.0 ? 1.0 : -1.0), 0.0) : nr;
    vec3 wRefl = reflect(refl, wN);
    wRefl.y = max(wRefl.y, 0.02);
    wRefl = normalize(wRefl);
    const vec3  wSky      = textureSkyLUT(skyLUT, vec3(0, RPlanet, 0), wRefl, scene.sunDir) * scene.GSunIntensity * scene.exposure;
    const float cosI      = max(dot(-refl, wN), 0.0);
    const float fresnel   = 0.02 + 0.98 * pow(1.0 - cosI, 5.0);
    const vec3  waterBody = vec3(0.015, 0.055, 0.075) * ((sunDirect * Fd_Lambert + indirect) * scene.exposure + lampsExposed * Fd_Lambert);
    hitColor = mix(waterBody, wSky, clamp(fresnel, 0.05, 0.92));
    } else {
    hitColor = (albedo * sunDirect * Fd_Lambert + albedo * indirect) * scene.exposure
             + albedo * lampsExposed * Fd_Lambert;
    }

  const float horizonFade = smoothstep(RtReflMaxDist * 0.8, RtReflMaxDist, rayT);
  const float storedT     = mix(max(rayT, 1.0), SkyRayT, horizonFade);
  return vec4(mix(hitColor, sky, horizonFade), storedT);
  }
#endif

#endif
