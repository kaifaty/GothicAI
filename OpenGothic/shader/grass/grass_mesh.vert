#version 450
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive : enable

#include "scene.glsl"
#include "common.glsl"
#include "materials/foliage_wind.glsl"
#include "grass/grass_common.glsl"
#include "grass/grass_blade.glsl"
#include "common/env_field.glsl"

// True 3D volumetric botanical flora pass (reports/render-features/2026-12-07-volumetric-plants):
// hardware-instanced 3D meshes pulled from a 2-LOD static SSBO library (10 species: 8 meadow wildflowers/
// forbs/panicles, 3D woodland fern bush, 3D marsh cattail clump) with 4K PBR atlas (albedo/normal/ORM)
// and automatic procedural fallback — driven directly by the existing 16-byte Grass::Blade buffer with
// 0 discard (full Early-Z), wind sway, GrassBend parting, and exact motion vectors.

struct FloraMeshVert {
  vec4 posFlex; // xyz: local plant coords (root at 0, y in ~0..1), w: wind bend weight
  vec4 normSss; // xyz: smooth 3D botanical normal, w: translucency (SSS)
  vec4 colAo;   // textured: tangent xyz + bitangent sign; fallback: linear RGB + baked AO
  vec4 matInfo; // textured: atlas u, v, foliage harmony, heightFrac; fallback: rough, harmony, partVar, heightFrac
  };

const uint FloraMeshLod1Link = 15u;

layout(binding = 0, std140) uniform UboScene {
  SceneDesc scene;
  };
layout(binding = 1, std430) readonly buffer Blades { uvec4 blade[]; };
layout(binding = 2) uniform sampler2D ground;
layout(binding = 3) uniform sampler2D sward;
#if defined(GRASS_GPU_CULL)
layout(binding = 4, std430) readonly buffer Compacted { uint compact[]; };
layout(binding = 5, std430) readonly buffer Windows { uvec2 windows[]; };
#else
layout(binding = 4, std430) readonly buffer Spans { uint span[]; };
#endif
layout(binding = 6) uniform sampler2D envFieldMap;
layout(binding = 7) uniform sampler2D grassBendCur;
layout(binding = 8) uniform sampler2D grassBendPrev;
layout(binding = 9, std430) readonly buffer FloraVerts { FloraMeshVert meshVert[]; };
layout(binding = 10, std430) readonly buffer FloraIndices { uint meshIdx[]; };

layout(push_constant, std430) uniform Push {
  vec4  origin;
  float wind;
  float translucency;
  uint  table;
  uint  segments;
  vec4  shape;
  float swardK;
  uint  pack;
  uint  kind;
  } push;

layout(location = 0) out vec4 outColor;      // rgb: final base color before lighting, a: ao
layout(location = 1) out vec3 outNormal;     // world-space 3D botanical normal
layout(location = 2) out vec4 outPbr;        // x: rough, y: sss, z: sheen, w: heightFrac
layout(location = 3) out vec3 outPrevStatic;
layout(location = 4) out vec3 outPrevDelta;
layout(location = 5) out vec3 outViewDir;    // scene.camPos - worldPos (for guaranteed two-sided normal flip)
layout(location = 6) out vec4 outEnv;        // EnvField: r=fireHeat, g=burn, b=frost, a=updraft
layout(location = 7) out vec4 outLocal;      // textured: world tangent xyz + sign; fallback: local coords + harmony
layout(location = 8) flat out uint outTexMode; // 1u: 4K PBR atlas, 0u: procedural vertex fallback
layout(location = 9) out float outVertAo;    // textured: per-vertex 3D heart/cavity AO; fallback: 1.0

out gl_PerVertex {
  vec4 gl_Position;
  };

vec2 bladeBend(vec3 root, vec4 bender) {
  if(bender.w<=0.0)
    return vec2(0.0);
  const vec3 d = root - bender.xyz;
  if(abs(d.y)>130.0)
    return vec2(0.0);
  const float r2 = dot(d.xz, d.xz);
  const float R  = bender.w;
  if(r2>=R*R)
    return vec2(0.0);
  const float dist    = sqrt(r2);
  const float falloff = 1.0 - smoothstep(14.0, R, dist);
  const vec2  dir     = dist>1.0 ? d.xz/dist : vec2(1.0, 0.0);
  return dir*(falloff*1.95);
  }

vec2 sampleGrassBendGrid(sampler2D bendTex, vec4 grid, vec3 root, vec4 fallbackBender, out float squash) {
  squash = 0.0;
  if(grid.w > 0.5) {
    const vec2 uv = (root.xz - grid.xy) * grid.z;
    if(uv.x >= 0.01 && uv.x <= 0.99 && uv.y >= 0.01 && uv.y <= 0.99) {
      const vec4  b     = textureLod(bendTex, uv, 0.0);
      const float hMask = 1.0 - smoothstep(90.0, 130.0, abs(root.y - b.w));
      squash            = clamp(b.z * hMask, 0.0, 1.0);
      return b.xy * hMask;
      }
    }
  return bladeBend(root, fallbackBender);
  }

vec2 floraWindVec(float height, float tuft, float rank, float still,
                  vec4 wind, vec4 phase, vec4 swingOf, vec3 loc, vec3 root, vec2 bendVec) {
  vec2 v = bendVec;
  if(wind.w<=0.0 || push.wind<=0.0)
    return v;
  const vec2  dir    = wind.xy;
  const vec2  across = vec2(-wind.y, wind.x);
  const float w1 = sin(6.2831853*(fract(root.z/FoliageWave1Length) - phase.x));
  const float w2 = sin(6.2831853*(fract(dot(root.xz,FoliageWave2Dir)/FoliageWave2Length) - phase.y));
  const float g  = FoliageWave1Share*w1 + FoliageWave2Share*w2;
  const float sw = min(push.wind*loc.y*GrassSwingK, FoliageSwingMaxTan)*1.4*still;
  const float tl = min(1.5*tan(min(grassLeanAngle(height)*loc.x*push.wind*((1.0 - FoliageWaveSwing) + FoliageWaveSwing*g), 1.0)),
                       GrassLeanMaxTan - sw);
  v += dir * max(tl, 0.0);
  if(sw>0.0) {
    const float len = height<16.0 ? 12.0 : (height<32.0 ? 20.0 : 40.0);
    const float n1  = floor(FoliageSwingRate/sqrt(len)*(1.0 + FoliageSwingSpread*(fract(tuft*2.236068)-0.5)) + 0.5);
    const float a1  = 6.2831853*(fract(n1*swingOf.x) + fract(tuft*1.618034)) + rank*0.9;
    v += dir    * (sw * 0.65 * sin(a1));
    v += across * (sw * 0.35 * cos(a1));
    }
  if(((scene.viewFlags2 & VF2_GRASS_OPT) == 0u) || still > 0.0) {
    const float amp = 1.2*still*push.wind*(FoliageFlutterCalm + FoliageFlutterWind*min(loc.z,FoliageFlutterMaxQ));
    v += dir    * (amp*0.5*sin(6.2831853*(phase.z + tuft) + rank*6.0));
    v += across * (amp*0.4*sin(6.2831853*(phase.w + fract(tuft*1.618034)) + rank*7.8 + 1.7));
    }
  return v;
  }

void hideMesh() {
  gl_Position   = vec4(uintBitsToFloat(0x7fc00000));
  outColor      = vec4(0);
  outNormal     = vec3(0,1,0);
  outPbr        = vec4(0.6, 0.5, 0.0, 0.0);
  outPrevStatic = vec3(0,0,1);
  outPrevDelta  = vec3(0);
  outViewDir    = vec3(0,1,0);
  outEnv        = vec4(0);
  outLocal      = vec4(0);
  outTexMode    = 0u;
  outVertAo     = 1.0;
  }

void main() {
  const uint lod0Stride = meshIdx[0];
  const uint lod1Stride = meshIdx[1];
  const uint lod1Base   = meshIdx[2];
  const uint linkMode   = push.segments & 0xFFu;
  const bool isLod1     = (linkMode == FloraMeshLod1Link);
  const bool usePbrTex  = (push.segments & 0x100u) != 0u;
  const uint lodStride  = isLod1 ? lod1Stride : lod0Stride;
  const uint lodBase    = isLod1 ? lod1Base   : 4u;

  const uint inst     = uint(gl_InstanceIndex);
  const bool isPacked = push.pack!=1u;
  int vertex = gl_VertexIndex;
  uint bladeIndex;
#if defined(GRASS_GPU_CULL)
  const uvec2 window = windows[push.table];
  uint at = inst*push.pack;
  if(isPacked) {
    const int copy = vertex / int(lodStride);
    vertex -= copy * int(lodStride);
    at += uint(copy);
    if(at>=window.y) {
      hideMesh();
      return;
      }
    }
  bladeIndex = compact[window.x+at];
#else
  const uint stride = isPacked ? 3u : 2u;
  uint       at     = push.table;
  if(inst>=span[at + stride*7u]) at += stride*8u;
  if(inst>=span[at + stride*3u]) at += stride*4u;
  if(inst>=span[at + stride])    at += stride*2u;
  if(inst>=span[at])             at += stride;

  const uint bladeOffset = span[at+1u];
  bladeIndex = inst + bladeOffset;
  if(isPacked) {
    const int copy = vertex / int(lodStride);
    vertex -= copy * int(lodStride);
    bladeIndex = inst*push.pack + uint(copy) + bladeOffset;
    if(bladeIndex>=span[at+2u]) {
      hideMesh();
      return;
      }
    }
#endif

  const uvec4 b = blade[bladeIndex];
  const uint sp = b.w >> 28;
  uint meshId = 0u;
  if(push.kind == GrassKindFern)
    meshId = 8u;
  else if(push.kind == GrassKindCattail)
    meshId = 9u;
  else
    meshId = uint(grassFlora3dCell(sp));

  const uint vi = meshIdx[lodBase + meshId * lodStride + uint(vertex)];
  if(vi == 0xFFFFFFFFu) {
    hideMesh();
    return;
    }

  const vec3  root   = grassBladeRoot(b, push.origin.xyz);
  const float rank   = grassBladeRank(b);
  const float facing = float(b.z & 0xFFu)*(6.2831853/256.0);
  const float tuft   = float((b.z >> 8) & 0xFFu)/256.0;
  const vec2  gxz    = vec2(float((b.z >> 16) & 0xFFu) - 128.0, float(b.z >> 24) - 128.0)/127.0;
  const vec3  gn     = vec3(gxz.x, sqrt(max(1.0 - dot(gxz,gxz), 0.04)), gxz.y);
  const vec2  uv     = vec2(float(b.w & 0xFFFu), float((b.w >> 12) & 0xFFFu))/4096.0;

  const vec4  ring   = grassBladeRing(push.shape, scene.grassRing);
  const float d      = distance(root, scene.camPos);
  float       height = grassBladeHeight(b, push.kind, rank, ring, d);
  const uint  partsOff = grassPartsOff(ring.w);
#if !defined(GRASS_GPU_CULL)
  if(!grassBladeGrown(height, ring, partsOff)) {
    hideMesh();
    return;
    }
#endif

  const float sizeJit = 0.86 + 0.34 * float((b.w >> 24) & 0xFu) / 15.0;
  float kindScale = sizeJit;
  if(meshId == 8u)
    kindScale *= 1.18; // generous lush 3D woodland/swamp fern rosette
  else if(meshId == 5u)
    kindScale *= 1.25; // broad low ground-hugging plantain & clover rosette
  else if(meshId != 9u)
    kindScale *= 1.08;

  const vec4  env        = sampleEnvFieldLod(envFieldMap, scene.envField, root.xz);
  const float baseHeight = height * kindScale * mix(1.0, 0.32, env.g);
  float       squashCur  = 0.0;
  const vec2  bendCur    = sampleGrassBendGrid(grassBendCur, scene.grassBendGrid, root, scene.grassBender, squashCur);
  const float plantH     = baseHeight * (1.0 - 0.26 * squashCur);

  // Build slope-aligned local plant frame (low rosettes & ferns follow slope closely; tall stalks grow mostly upright)
  const float slopeK = (meshId == 5u || meshId == 8u) ? 0.80 : 0.34;
  const vec3  upA    = normalize(mix(vec3(0.0, 1.0, 0.0), gn, slopeK));
  const vec3  yawDir = vec3(cos(facing), 0.0, sin(facing));
  const vec3  fwdA   = normalize(yawDir - upA * dot(yawDir, upA));
  const vec3  rightA = cross(upA, fwdA);

  const FloraMeshVert mv = meshVert[vi];
  const vec3  locP3 = mv.posFlex.xyz * plantH;
  const vec3  rel   = rightA * locP3.x + upA * locP3.y + fwdA * locP3.z;

  const float still = (1.0 - smoothstep(GrassStillFrom, GrassStillTo, d)) * (1.0 - 0.90 * env.b);
  const vec3  loc   = foliageFrontAt(root.z, scene.foliageFront.xy, scene.foliageFrontK, scene.foliageWind, scene.foliageSwing);
  const vec4  windE = vec4(scene.foliageWind.xy, scene.foliageWind.z * (1.0 - 0.85 * env.b), scene.foliageWind.w);
  const vec2  wVec  = floraWindVec(plantH, tuft, rank, still, windE, scene.foliagePhase, scene.foliageSwing, loc, root, bendCur);

  const float wf     = mv.posFlex.w;
  const float bendK  = wf * wf * plantH * 0.28;
  const vec2  dispXZ = wVec * bendK;
  const float dipY   = -0.24 * dot(dispXZ, dispXZ) / max(plantH, 8.0);
  const vec3  pos    = root + rel + vec3(dispXZ.x, dipY, dispXZ.y);

  const vec4 clip = scene.viewProject * vec4(pos, 1.0);
  gl_Position = clip;

  if(scene.motionVectors!=0u) {
    const bool grassOpt   = (scene.viewFlags2 & VF2_GRASS_OPT) != 0u;
    outPrevStatic         = (scene.reprojectClip * clip).xyw;
    float      squashPrev = 0.0;
    const vec2 bendPrev   = sampleGrassBendGrid(grassBendPrev, scene.grassBendGridPrev, root, scene.grassBenderPrev, squashPrev);
    const bool sameBend   = (bendPrev == bendCur) && (squashPrev == squashCur);
    const bool sameWind   = (push.wind <= 0.0) ||
                            (windE.w <= 0.0 && scene.foliageWindPrev.w <= 0.0) ||
                            (scene.foliageWind == scene.foliageWindPrev &&
                             scene.foliagePhase == scene.foliagePhasePrev &&
                             scene.foliageSwing == scene.foliageSwingPrev &&
                             scene.foliageFront.xy == scene.foliageFront.zw);
    if(grassOpt && sameBend && (wf <= 0.001 || sameWind)) {
      outPrevDelta = vec3(0.0);
      } else {
      const vec3  locP       = foliageFrontAt(root.z, scene.foliageFront.zw, scene.foliageFrontK, scene.foliageWindPrev, scene.foliageSwingPrev);
      const vec4  windEP     = vec4(scene.foliageWindPrev.xy, scene.foliageWindPrev.z * (1.0 - 0.85 * env.b), scene.foliageWindPrev.w);
      const float plantHPrev = baseHeight * (1.0 - 0.26 * squashPrev);
      const vec3  locP3Prev  = mv.posFlex.xyz * plantHPrev;
      const vec3  relPrev    = rightA * locP3Prev.x + upA * locP3Prev.y + fwdA * locP3Prev.z;
      const vec2  wVecP      = floraWindVec(plantHPrev, tuft, rank, still, windEP, scene.foliagePhasePrev, scene.foliageSwingPrev, locP, root, bendPrev);
      const vec2  dispXZP    = wVecP * (wf * wf * plantHPrev * 0.28);
      const float dipYP      = -0.24 * dot(dispXZP, dispXZP) / max(plantHPrev, 8.0);
      const vec3  prev       = root + relPrev + vec3(dispXZP.x, dipYP, dispXZP.y);
      outPrevDelta           = (scene.viewProjectPrev * vec4(prev - pos, 0.0)).xyw;
      }
    } else {
    outPrevStatic = vec3(0,0,1);
    outPrevDelta  = vec3(0);
    }

  // Transform 3D botanical normal with gentle wind lean tilt
  vec3 worldN = normalize(rightA * mv.normSss.x + upA * mv.normSss.y + fwdA * mv.normSss.z);
  worldN = normalize(worldN - vec3(wVec.x, 0.0, wVec.y) * (wf * 0.22));
  if((partsOff & GrassPartNormal)!=0u)
    worldN = gn;

  const vec3  groundCol = textureLod(ground, uv, max(float(textureQueryLevels(ground)) - 6.0, 0.0)).rgb;
  const float waveCrest = 0.5 + 0.5 * foliageWaves(root, scene.foliagePhase);
  const float sheen     = GrassLeanSheen * min(length(wVec) / (0.6 * GrassLeanMaxTan), 1.0) * (0.65 + 0.55 * waveCrest);

  if(usePbrTex) {
    vec3 worldT = normalize(rightA * mv.colAo.x + upA * mv.colAo.y + fwdA * mv.colAo.z);
    const float jitter = mix(0.92, 1.08, fract(rank * 37.13 + tuft * 17.71));
    outColor   = vec4(groundCol, jitter);
    outNormal  = worldN;
    outPbr     = vec4(mv.matInfo.x, mv.matInfo.y, sheen, mv.matInfo.w);
    outLocal   = vec4(worldT, mv.colAo.w);
    outTexMode = 1u;
    outVertAo  = clamp(mv.matInfo.z, 0.14, 1.0);
    } else {
    // Harmonize green foliage & stems gently with local ground luminance/tone while preserving vivid blossom species hues
    const float gLuma     = max(dot(groundCol, vec3(0.30, 0.59, 0.11)), 0.04);
    const float harmK     = clamp(gLuma / 0.14, 0.55, 1.35);
    const vec3  baseCol   = mv.colAo.rgb;
    const vec3  folCol    = mix(baseCol * harmK, baseCol * (0.55 + 0.45 * (groundCol / max(gLuma, 0.06)) * harmK), 0.40);
    const float jitter    = mix(0.90, 1.10, fract(rank * 37.13 + tuft * 17.71 + mv.matInfo.z * 5.31));
    const float rootK     = (partsOff & GrassPartRoot)!=0u ? 1.0 : mix(0.50, 1.0, smoothstep(0.0, 0.26, mv.matInfo.w));
    const vec3  finalCol  = min(mix(baseCol, folCol, mv.matInfo.y) * (jitter * rootK), vec3(1.0));
    const float finalAo   = (partsOff & GrassPartRootAo)!=0u ? 1.0 : (mv.colAo.a * mix(0.68, 1.0, smoothstep(0.0, 0.35, mv.matInfo.w)));

    outColor   = vec4(finalCol, finalAo);
    outNormal  = worldN;
    outPbr     = vec4(mv.matInfo.x, mv.normSss.w, sheen, mv.matInfo.w);
    outLocal   = vec4(mv.posFlex.xyz, mv.matInfo.y);
    outTexMode = 0u;
    outVertAo  = 1.0;
    }
  outViewDir = scene.camPos - pos;
  outEnv     = env;

  if((partsOff & GrassPartOffscreen)!=0u)
    gl_Position = vec4(4.0*(abs(clip.w)+1.0), clip.y, clip.z, abs(clip.w)+1.0);
  }
