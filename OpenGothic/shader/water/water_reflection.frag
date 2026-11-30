#version 460
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive    : enable
#if defined(RAY_QUERY)
#extension GL_EXT_control_flow_attributes : enable
#endif

#if defined(RAY_QUERY)
#include "lighting/rt/rt_common.glsl"
#include "lighting/tonemapping.glsl"
#endif
#if defined(GI_PROBES)
#include "lighting/rt/probe_common.glsl"
#include "lighting/lightstree/lights_common.glsl"
#endif
#include "scene.glsl"
#include "common.glsl"

// Pass 1 of decoupled water reflections:
// Traces 1 coherent ray per water pixel off the smooth macro water plane (0,1,0) with Halton subpixel
// jitter across TAA frames. Outputs vec4(rawRadiance.rgb, rayT_cm), where rayT==0 marks non-water pixels.
layout(location = 0) out vec4 outColor;

#if defined(RAY_QUERY)
layout(push_constant, std140) uniform Push {
  uint flags; // bit 0: use SSR before RT fallback
  } push;
#endif

layout(binding = 0, std140) uniform UboScene {
  SceneDesc scene;
  };

layout(binding = 1) uniform sampler2D  sceneColor;
layout(binding = 2) uniform sampler2D  gbufDiffuse; // shared with water_reflection.mesh
layout(binding = 3) uniform usampler2D gbufNormal;
layout(binding = 4) uniform sampler2D  gbufDepth;
layout(binding = 5) uniform sampler2D  zbuffer;

// Bindings 6..11 belong to rt_common.glsl when RAY_QUERY is enabled.
layout(binding = 12) uniform sampler2D skyLUT;

#if defined(RAY_QUERY)
layout(binding = 13) uniform texture2D irradiance;
#endif
#if defined(GI_PROBES)
layout(binding = 14, std430) readonly buffer BVH  { BVHNode node[]; } lightsTree;
layout(binding = 15, std430) readonly buffer Hbo  { uint hashTable[]; };
layout(binding = 16, std430) readonly buffer Pbo  { ProbesHeader probeHeader; Probe probe[]; };
layout(binding = 17) uniform sampler2D            probesLighting;
#endif

const uint  FlagUseSsr    = 1u << 0;
const float SkyRayT       = 25000.0; // sentinel hit distance for sky misses (fits RGBA16F)
const float RtReflMaxDist = 200.0 * 100.0; // 200 m, matches probeRayDistance

// 16-phase Halton(2,3) subpixel jitter in [-0.5, +0.5] for temporal supersampling on smooth water plane.
vec2 haltonJitter(uint frame) {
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

float intersectPlane(const vec3 pos, const vec3 dir, const vec4 plane) {
  float dist = dot(vec4(pos,1.0), plane);
  float step = -dot(plane.xyz,dir);
  if(abs(step)<=0.0)
    return 0;
  return dist/step;
  }

float intersectFrustum(const vec3 pos, const vec3 dir) {
  float ret = 0;
  for(int i=0; i<6; ++i) {
    if(i==0 || i==1)
      continue;
    float len = intersectPlane(pos,dir,scene.frustrum[i]);
    if(len>0 && (len<ret || ret==0))
      ret = len;
    }
  return ret;
  }

float ssrEdgeFade(vec2 uv) {
  const vec2 e = min(uv, vec2(1.0) - uv);
  return smoothstep(0.0, 0.08, e.x) * smoothstep(0.0, 0.08, e.y);
  }

#if defined(RAY_QUERY)
const float RtShadowMaxDist = 500.0 * 100.0;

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

vec3 rtLocalLight(vec3 at, vec3 norm) {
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

  for(int k=0; k<2; ++k) {
    if(bestLum[k]<=0.0)
      continue;
    const vec3  toL     = bestPos[k] - at;
    const float dist    = length(toL);
    const float rayDist = dist - bestRange[k]*0.0375;
    const float sh      = rayDist<=0.0 ? 1.0 : rtShadowRay(at, toL/max(dist, 0.001), rayDist);
    sumLight += bestCol[k] * sh;
    }
  return sumLight;
  }
#endif

vec4 rtTraceSmooth(vec3 start, vec3 smoothNormal, vec3 refl, vec3 sky,
                   float camToWater, float pixelAngle) {
  const uint  flags  = gl_RayFlagsSkipAABBEXT | gl_RayFlagsCullBackFacingTrianglesEXT;
  const vec3  origin = start + smoothNormal * 2.0;

  rayQueryEXT rayQuery;
  rayQueryInitializeEXT(rayQuery, topLevelAS, flags, CM_Opaque | CM_Transparent,
                        origin, 1.0, refl, RtReflMaxDist);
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

  // Flat-mirror ray-cone mip from exact hit-triangle texel density and pixel angular footprint.
  const vec3  e1         = matrix * (p1 - p0);
  const vec3  e2         = matrix * (p2 - p0);
  const float worldArea  = length(cross(e1, e2));
  const vec2  texSize    = vec2(textureSize(sampler2D(textures[nonuniformEXT(id)], smp), 0));
  const vec2  duv1       = (uv1 - uv0) * texSize;
  const vec2  duv2       = (uv2 - uv0) * texSize;
  const float uvArea     = abs(duv1.x * duv2.y - duv1.y * duv2.x);
  const float texelPerCm = sqrt(uvArea / max(worldArea, 1e-4));
  const float coneWidth  = (camToWater + rayT) * pixelAngle;
  const float grazing    = inversesqrt(max(abs(dot(refl, nr)), 0.15));
  const float mip        = clamp(log2(max(coneWidth * grazing * texelPerCm, 1.0)) + scene.mipBias, 0.0, 5.5);

  const vec3  diff   = textureLod(sampler2D(textures[nonuniformEXT(id)], smp), uv, mip).rgb;
  const vec3  albedo = min(textureAlbedo(diff), vec3(0.95));

  const vec3 hitPos = origin + refl * rayT;
  const vec3 at     = hitPos + nr * 1.5;

  vec3 sunDirect = rtSunLight(nr, at) * scene.sunColor;

  vec3 indirect;
#if defined(GI_PROBES)
  uint probeId = 0;
  if(rtFindProbe(hitPos, nr, probeId)) {
    indirect = probeReadIrradiance(probesLighting, probeId, nr);
    } else {
    indirect = scene.ambient + rtSkyIrradiance(nr)*0.8 + (nr.y*0.25+0.75) * NightAmbient * Fd_Lambert;
    }
  const vec3 lampsExposed = rtLocalLight(at, nr) * max(1.0, scene.exposure);
#else
  indirect = scene.ambient + rtSkyIrradiance(nr)*0.8 + (nr.y*0.25+0.75) * NightAmbient * Fd_Lambert;
  const vec3 lampsExposed = vec3(0.0);
#endif

  vec3 hitColor = (albedo * sunDirect * Fd_Lambert + albedo * indirect) * scene.exposure
                + albedo * lampsExposed * Fd_Lambert;

  const float horizonFade = smoothstep(RtReflMaxDist * 0.8, RtReflMaxDist, rayT);
  const float storedT     = mix(max(rayT, 1.0), SkyRayT, horizonFade);
  return vec4(mix(hitColor, sky, horizonFade), storedT);
  }
#endif

vec4 ssrTrace(vec3 orig, vec3 start, vec3 refl, out float hitDistOut, out int occludedOut) {
#if defined(RAY_QUERY)
  const int   SSR_STEPS  = 32;
  const float MaxSsrDist = 5500.0;
#else
  const int   SSR_STEPS  = 64;
#endif
  const float ZBias      = 0.0;

  hitDistOut  = SkyRayT;
  occludedOut = 0;

  float rayLen = intersectFrustum(start, refl);
  if(rayLen<=0.0)
    return vec4(0.0);
#if defined(RAY_QUERY)
  rayLen = min(rayLen, MaxSsrDist);
#endif

  const vec4  dest4 = scene.viewProject * vec4(start + refl*rayLen, 1.0);
  const vec3  dest  = dest4.xyz / dest4.w;
  const float off   = 0.5;

  vec3  prevPos  = orig;
  float prevLinZ = linearDepth(orig.z, scene.clipInfo);
  vec2  hitUv    = orig.xy*0.5 + vec2(0.5);
  vec3  hitNdc   = orig;
  bool  found    = false;

  for(int i=1; i<=SSR_STEPS; ++i) {
    const float t   = float(i - 1 + off) / float(SSR_STEPS);
    const vec3  pos = mix(orig, dest, t*t);
    if(pos.z>=1.0)
      break;

    const vec2 p = pos.xy*0.5 + vec2(0.5);
    if(any(lessThan(p, vec2(0.0))) || any(greaterThan(p, vec2(1.0))))
      break;

    const float rayLinZ  = linearDepth(pos.z, scene.clipInfo);
    const float stepLinZ = abs(rayLinZ - prevLinZ);

    const float smpDepth = textureLod(zbuffer, p, 0).r + ZBias;
    if(smpDepth>=0.99999) {
      prevPos  = pos;
      prevLinZ = rayLinZ;
      continue;
      }

    if(smpDepth > pos.z) {
      prevPos  = pos;
      prevLinZ = rayLinZ;
      continue;
      }

    const float surfLinZ = linearDepth(smpDepth, scene.clipInfo);
    const float maxThick = max(45.0, stepLinZ * 1.5 + rayLinZ * 0.02);

    const vec4  hit4   = scene.viewProjectInv * vec4(pos.xy, smpDepth, 1.0);
    const vec3  hitVec = hit4.xyz/hit4.w - start;
    const float angCos = dot(hitVec, refl);

    if(angCos<0.0 || (rayLinZ - surfLinZ) > maxThick) {
      occludedOut++;
      prevPos  = pos;
      prevLinZ = rayLinZ;
      continue;
      }

    vec3 lo = prevPos;
    vec3 hi = pos;
    for(int b=0; b<4; ++b) {
      const vec3  mid = 0.5 * (lo + hi);
      const vec2  muv = mid.xy*0.5 + vec2(0.5);
      const float md  = textureLod(zbuffer, muv, 0).r + ZBias;
      if(md <= mid.z)
        hi = mid;
      else
        lo = mid;
      }

    hitNdc = hi;
    hitUv  = hi.xy*0.5 + vec2(0.5);
    found  = true;
    break;
    }

  if(!found)
    return vec4(0.0);

  const float hitDepth = textureLod(zbuffer, hitUv, 0).r;
  const vec4  finalHit = scene.viewProjectInv * vec4(hitNdc.xy, hitDepth, 1.0);
  hitDistOut = max(length(finalHit.xyz/finalHit.w - start), 1.0);

  float weight = ssrEdgeFade(hitUv);
#if defined(RAY_QUERY)
  weight *= 1.0 - smoothstep(2500.0, MaxSsrDist, hitDistOut);
#endif
  if(weight<=0.0)
    return vec4(0.0);

  const vec3 col = textureLod(sceneColor, hitUv, 0).rgb;
  return vec4(col, weight);
  }

vec3 evalSky(vec3 refl, bool underWater) {
  if(underWater)
    return vec3(0.0);
  return textureSkyLUT(skyLUT, vec3(0,RPlanet,0), refl, scene.sunDir) * scene.GSunIntensity * scene.exposure;
  }

void main() {
  const ivec2 fragCoordPx = ivec2(gl_FragCoord.xy);
  const vec4  diff        = texelFetch(gbufDiffuse, fragCoordPx, 0);

  if(!isGBufWater(diff.a))
    discard;

  const bool  underWater = (scene.underWater!=0);
  const float depth      = texelFetch(gbufDepth,  fragCoordPx, 0).r;
  const vec3  waveNormal = normalFetch(gbufNormal, fragCoordPx);

  // Smooth macro water plane normal: eliminates wave-driven ray divergence and lets Pass 2
  // accumulate 16x temporally anti-aliased reflections cleanly. Falls back to wave normal on steep waterfalls.
  vec3 smoothNormal = underWater ? vec3(0.0, -1.0, 0.0) : vec3(0.0, 1.0, 0.0);
  if(abs(waveNormal.y) < 0.5)
    smoothNormal = waveNormal;

  // Subpixel Halton jitter inside the pixel for temporal supersampling (only when RT is active).
#if defined(RAY_QUERY)
  const vec2 jitterPx = haltonJitter(scene.taaFrame);
#else
  const vec2 jitterPx = vec2(0.0);
#endif
  const vec2 ndc   = ((gl_FragCoord.xy + jitterPx) * scene.screenResInv) * 2.0 - vec2(1.0);
  const vec4 start4 = scene.viewProjectInv * vec4(ndc.x, ndc.y, depth, 1.0);
  const vec3 start  = start4.xyz / start4.w;

  const vec3 view = normalize(start - scene.camPos);
  vec3       refl = reflect(view, smoothNormal);
  if(refl.y<0.0 && !underWater)
    refl.y = -refl.y;

  const vec3 sky = evalSky(refl, underWater);

#if defined(RAY_QUERY)
  const float camToWater = length(start - scene.camPos);
  const float pixelAngle = 2.0 * scene.screenResInv.y / max(abs(scene.project[1][1]), 0.1);
  if((push.flags & FlagUseSsr)!=0u) {
    float ssrDist  = SkyRayT;
    int   occluded = 0;
    const vec4 ssr = ssrTrace(vec3(ndc, depth), start, refl, ssrDist, occluded);
    if(ssr.a >= 0.999) {
      outColor = vec4(max(ssr.rgb, vec3(0.0)), clamp(ssrDist, 1.0, SkyRayT));
      return;
      }
    const vec4 rt = rtTraceSmooth(start, smoothNormal, refl, sky, camToWater, pixelAngle);
    outColor = vec4(max(mix(rt.rgb, ssr.rgb, ssr.a), vec3(0.0)), mix(rt.a, ssrDist, ssr.a));
    return;
    }
  const vec4 rt = rtTraceSmooth(start, smoothNormal, refl, sky, camToWater, pixelAngle);
  outColor = vec4(max(rt.rgb, vec3(0.0)), clamp(rt.a, 1.0, SkyRayT));
#elif defined(SSR)
  const int SSR_OCCLUSION = 50;
  float ssrDist  = SkyRayT;
  int   occluded = 0;
  const vec4 ssr = ssrTrace(vec3(ndc, depth), start, refl, ssrDist, occluded);
  vec3 col = sky;
  float distOut = SkyRayT;
  if(ssr.a > 0.0) {
    col     = mix(sky, ssr.rgb, ssr.a);
    distOut = mix(SkyRayT, ssrDist, ssr.a);
    }
  else if(occluded > SSR_OCCLUSION) {
    const float z  = texelFetch(zbuffer, fragCoordPx, 0).r;
    const vec3  zs = projectiveUnproject(scene.projectInv, vec3(ndc, z));
    const vec3  zb = projectiveUnproject(scene.projectInv, vec3(ndc, depth));
    float h = length(zs - zb) * 0.1;
    h = 0.1 + 0.9 * smoothstep(0.0, 0.25, h * 0.005);
    col = sky * h;
    }
  outColor = vec4(max(col, vec3(0.0)), clamp(distOut, 1.0, SkyRayT));
#else
  outColor = vec4(max(sky, vec3(0.0)), SkyRayT);
#endif
  }
