#ifndef VERTEX_PROCESS_GLSL
#define VERTEX_PROCESS_GLSL

#include "common.glsl"
#include "foliage_tree.glsl"
#include "aquatic_flora.glsl"
#if defined(WATER) && (MESH_TYPE!=T_PFX)
#include "water/gerstner_wave.glsl"
#include "water/water_boil.glsl"
#endif
#if (MESH_TYPE==T_SKINING)
#include "materials/skin_dqs.glsl"
#endif
#if (MESH_TYPE==T_OBJ) && !defined(TREE_BOUGH_CARDS) && !defined(GL_FRAGMENT_SHADER)
#define VIS_TREE_HAS_POSE_BUFFERS 1
#include "vis_tree_deform.glsl"
#endif

struct Vertex {
#if (MESH_TYPE==T_LANDSCAPE) || (MESH_TYPE==T_OBJ) || (MESH_TYPE==T_MORPH)
  vec3  pos;
  uint  color;
  vec3  normal;
  vec2  uv;
#elif(MESH_TYPE==T_SKINING)
  vec3  pos0;
  vec3  pos1;
  vec3  pos2;
  vec3  pos3;
  uvec4 boneId;
  vec4  weight;
  vec3  normal;
  vec2  uv;
  uint  color;       // not a colour: 0 when normalLocal is valid (Resources::VertexA)
  uvec4 normalLocal; // the normal in each bone's rest frame, octahedral snorm16x2
#elif (MESH_TYPE==T_PFX)
  vec3  pos;
  vec3  normal;
  vec2  uv;
  vec3  size;
  uint  bits0;
  vec3  dir;
  uint  color;
#endif
  };

#if (MESH_TYPE==T_SKINING)
// The octahedral snorm16x2 of packOctNormal (packedmesh.cpp)
vec3 octNormal(uint bits) {
  const vec2 e = unpackSnorm2x16(bits);
  vec3 n = vec3(e, 1.0 - abs(e.x) - abs(e.y));
  if(n.z<0.0)
    n.xy = (1.0 - abs(n.yx)) * vec2(n.x>=0.0 ? 1.0 : -1.0, n.y>=0.0 ? 1.0 : -1.0);
  return normalize(n);
  }
#endif

Vertex pullVertex(uint bucketId, uint id) {
#if defined(BINDLESS)
  nonuniformEXT uint vi = bucketId;
#else
  const         uint vi = 0;
#endif
  Vertex ret;
#if (MESH_TYPE==T_SKINING)
  id *=27;
  ret.normal = vec3(vbo[vi].vertices[id + 0], vbo[vi].vertices[id + 1], vbo[vi].vertices[id + 2]);
  ret.uv     = vec2(vbo[vi].vertices[id + 3], vbo[vi].vertices[id + 4]);
  ret.color  = floatBitsToUint(vbo[vi].vertices[id + 5]);
  ret.pos0   = vec3(vbo[vi].vertices[id +  6], vbo[vi].vertices[id +  7], vbo[vi].vertices[id +  8]);
  ret.pos1   = vec3(vbo[vi].vertices[id +  9], vbo[vi].vertices[id + 10], vbo[vi].vertices[id + 11]);
  ret.pos2   = vec3(vbo[vi].vertices[id + 12], vbo[vi].vertices[id + 13], vbo[vi].vertices[id + 14]);
  ret.pos3   = vec3(vbo[vi].vertices[id + 15], vbo[vi].vertices[id + 16], vbo[vi].vertices[id + 17]);
  ret.boneId = uvec4(unpackUnorm4x8(floatBitsToUint(vbo[vi].vertices[id + 18]))*255.0);
  ret.weight = vec4(vbo[vi].vertices[id + 19], vbo[vi].vertices[id + 20], vbo[vi].vertices[id + 21], vbo[vi].vertices[id + 22]);
  ret.normalLocal = uvec4(floatBitsToUint(vbo[vi].vertices[id + 23]), floatBitsToUint(vbo[vi].vertices[id + 24]),
                          floatBitsToUint(vbo[vi].vertices[id + 25]), floatBitsToUint(vbo[vi].vertices[id + 26]));
#elif (MESH_TYPE==T_LANDSCAPE) || (MESH_TYPE==T_OBJ) || (MESH_TYPE==T_MORPH)
  id *= 9;
  ret.pos    = vec3(vbo[vi].vertices[id + 0], vbo[vi].vertices[id + 1], vbo[vi].vertices[id + 2]);
  ret.normal = vec3(vbo[vi].vertices[id + 3], vbo[vi].vertices[id + 4], vbo[vi].vertices[id + 5]);
  ret.uv     = vec2(vbo[vi].vertices[id + 6], vbo[vi].vertices[id + 7]);
  ret.color  = floatBitsToUint(vbo[vi].vertices[id + 8]);
#else
#error "unknown mesh type"
#endif
  return ret;
  }

#if (MESH_TYPE==T_MORPH)
vec3 morphOffset(uint bucketId, uint animPtr, uint vertexIndex) {
#if defined(BINDLESS)
  nonuniformEXT uint i = bucketId;
#else
  const         uint i = 0;
#endif
  MorphDesc md        = pullMorphDesc(animPtr);
  vec2      ai        = unpackUnorm2x16(md.alpha16_intensity16);
  float     alpha     = ai.x;
  float     intensity = ai.y;
  if(intensity<=0)
    return vec3(0);

  uint  vId   = vertexIndex + md.indexOffset;
  int   index = morphId[i].index[vId];
  if(index<0)
    return vec3(0);

  uint  f0 = md.sample0;
  uint  f1 = md.sample1;
  vec3  a  = morph[i].samples[f0 + index].xyz;
  vec3  b  = morph[i].samples[f1 + index].xyz;

  return mix(a,b,alpha) * intensity;
  }
#endif

#if (MESH_TYPE==T_MORPH) && defined(MAT_MOTION)
// morphOffset with the previous frame's descriptor at the same pointer
vec3 morphOffsetPrev(uint bucketId, uint animPtr, uint vertexIndex) {
#if defined(BINDLESS)
  nonuniformEXT uint i = bucketId;
#else
  const         uint i = 0;
#endif
  MorphDesc md        = pullMorphDescPrev(animPtr);
  vec2      ai        = unpackUnorm2x16(md.alpha16_intensity16);
  float     alpha     = ai.x;
  float     intensity = ai.y;
  if(intensity<=0)
    return vec3(0);

  uint  vId   = vertexIndex + md.indexOffset;
  int   index = morphId[i].index[vId];
  if(index<0)
    return vec3(0);

  vec3  a  = morph[i].samples[md.sample0 + index].xyz;
  vec3  b  = morph[i].samples[md.sample1 + index].xyz;
  return mix(a,b,alpha) * intensity;
  }
#endif

#if (MESH_TYPE==T_OBJ)
// Strands as ribbons (graphics/mesh/groommesh.cpp, reports/content/2026-11-npc-hair/strands.md). A point of a strand
// comes as two vertices at one place; here they are moved apart across the strand, at a right angle to the way to
// the eye of this view, so the ribbon always faces it. A hair is thinner than a pixel: the ribbon is drawn a pixel
// wide and takes the hair's share of it as its cover, which the hashed alpha test of main.frag cuts and TAA
// averages. The varyings of such a vertex are its own:
//   uv.x    -1 and 1 at the edges of the ribbon: the strand's direction on the screen is where it does not change
//   uv.y    the strand's tint, 0..255, plus 0.98 of the cover
//   normal  the normal of the hair's surface, as long as 0.5 + half of the light that reaches the point
struct StrandVertex {
  float halfWidth; // cm, as it is drawn at this level of detail; 0: not a strand
  float wider;     // how much wider than the hair of the file that is: the level draws 1/wider of the list
  float side;
  float id;        // the strand's random number, 0..1
  float tint;
  vec3  tangent;
  };
StrandVertex strandVx;

const float StrandShadowShare = 0.10; // cm: a strand of this width always casts a shadow, a thinner one as often as it is thinner
const float StrandShadowWidth = 0.20; // cm: the ribbon it casts the shadow with. Twice the share: the holes between the few close

vec3 strandOctNormal(vec2 e) {
  e = e*2.0 - 1.0;
  vec3 n = vec3(e, 1.0 - abs(e.x) - abs(e.y));
  if(n.z<0.0)
    n.xy = (1.0 - abs(n.yx)) * vec2(n.x>=0.0 ? 1.0 : -1.0, n.y>=0.0 ? 1.0 : -1.0);
  return normalize(n);
  }

// toEye: from the point to the eye of the view, a unit vector. width: what is drawn, cover: the hair's share of it
void strandRibbon(inout Varyings shOut, inout vec3 pos, vec3 toEye, float width, float cover) {
  vec3  s = cross(strandVx.tangent, toEye);
  float l = length(s);
  if(l>1e-4)
    pos += s*(strandVx.side*0.5*width/l);
#if defined(MAT_UV)
  shOut.uv  = vec2(strandVx.side, strandVx.tint + 0.98*cover);
#endif
#if defined(MAT_POSITION)
  shOut.pos = pos;
#endif
  }

// A shadow view draws the first part of the list of strands (strandShadowMeshlets, scene.glsl): a strand of it
// stands for the hairs that part leaves out and is as wide as all of them. A hair is far thinner than a texel, so
// a strand of StrandShadowShare casts a ribbon of StrandShadowWidth; a thinner one does it as often as it is
// thinner (by its random number), a wider one with a ribbon that much wider: the cover of the shadow does not
// depend on how much of the list is drawn. false: this vertex takes no part
bool strandShadowRibbon(inout Varyings shOut, inout vec3 pos, vec3 toEye) {
  const float part  = min(1.0/strandVx.wider, StrandShadowList);
  const float width = 2.0*strandVx.halfWidth/(strandVx.wider*part);
  if(strandVx.id*StrandShadowShare>width)
    return false;
  strandRibbon(shOut, pos, toEye, StrandShadowWidth*max(1.0, width/StrandShadowShare), 1.0);
  return true;
  }
#endif

#if (MESH_TYPE==T_PFX)
void rotate(out vec3 rx, out vec3 ry, float a, in vec3 x, in vec3 y){
  const float c = cos(a);
  const float s = sin(a);

  rx.x = x.x*c - y.x*s;
  rx.y = x.y*c - y.y*s;
  rx.z = x.z*c - y.z*s;

  ry.x = x.x*s + y.x*c;
  ry.y = x.y*s + y.y*c;
  ry.z = x.z*s + y.z*c;
  }
#endif

vec3 processVertexCommon(out Varyings shOut, in Vertex v, uint bucketId, uint instanceId, uint vboOffset) {
#if defined(LVL_OBJECT)
  Instance obj = pullInstance(instanceId);
#if (MESH_TYPE==T_OBJ)
  applyWorldWind(obj.mat, obj.deformPtr, obj.deformCount, scene.worldWind);
  // Static root fit precedes the motion history snapshot and every wind/shadow pass.
  // World-space rise per cm, packed by VisualObjects::Item::setRootSlope.
  if((obj.animPtr & 0xBF000000u)==0x20000000u && v.pos.y<200.0) {
    vec2 slope = (vec2(obj.animPtr & 4095u, (obj.animPtr>>12u) & 4095u)-2048.0)/2047.0;
    vec2 grad = vec2(dot(obj.mat[0].xz, slope), dot(obj.mat[2].xz, slope));
    float h = dot(v.pos.xz, grad);
    float t = clamp((200.0-v.pos.y)/140.0, 0.0, 1.0);
    float fade = t*t*(3.0-2.0*t);
    float drop = clamp(h, -250.0, 0.0);
    // Inverse transpose of the local height displacement.
    v.normal.y /= 1.0 - drop*6.0*t*(1.0-t)/140.0;
    if(h<0.0 && h> -250.0)
      v.normal.xz -= v.normal.y*fade*grad;
    v.normal = normalize(v.normal);
    v.pos.y += drop*fade;
    }
#endif
#endif

#if (MESH_TYPE==T_MORPH)
  vec3 morphRestPosition = v.pos;
#endif
#if defined(MAT_MOTION) && (MESH_TYPE==T_OBJ || MESH_TYPE==T_MORPH)
  const vec3 restPos = v.pos; // the previous position below starts from the mesh again
#endif

  // Position offsets
#if (MESH_TYPE==T_MORPH)
  for(int i=0; i<MAX_MORPH_LAYERS; ++i)
    v.pos += morphOffset(bucketId, obj.animPtr+i, vboOffset);
#endif

#if (MESH_TYPE==T_OBJ || MESH_TYPE==T_MORPH) && defined(LVL_OBJECT)
  // Cloth shares the normal object pipeline in every render pass, including
  // Metal/MoltenVK. UVs and colour stay in the immutable packed mesh.
  if(vboOffset<obj.deformCount) {
    uint at = obj.deformPtr + vboOffset*8;
#if (MESH_TYPE==T_MORPH)
    vec3 morphDelta = v.pos-morphRestPosition;
    float simulationWeight = uintBitsToFloat(instanceMem[at+3]);
#endif
    v.pos = vec3(uintBitsToFloat(instanceMem[at+0]),
                 uintBitsToFloat(instanceMem[at+1]),
                 uintBitsToFloat(instanceMem[at+2]));
#if (MESH_TYPE==T_MORPH)
    // Keep the original morph phase in the distance blend. It continues to
    // play while Jolt owns the nearby cloth, so entering/leaving never resets it.
    v.pos += morphDelta*(1.0-simulationWeight);
#endif
    v.normal = vec3(uintBitsToFloat(instanceMem[at+4]),
                    uintBitsToFloat(instanceMem[at+5]),
                    uintBitsToFloat(instanceMem[at+6]));
    }
#endif

#if (MESH_TYPE==T_OBJ) && defined(LVL_OBJECT)
#if !defined(TREE_BOUGH_CARDS)
  const bool hasTreeRigSkin = (pagedTreeSkin != 0xFFFFFFFFu);
  uint treeRigPoseRef = 0u;
  if(hasTreeRigSkin) {
    treeRigPoseRef = (instanceId < treePoseInstMap.length()) ? treePoseInstMap[instanceId] : 0u;
    visDeformTreeVertex(v.pos, v.normal, v.color, pagedTreeSkin, bucket[bucketId], obj.mat, treeRigPoseRef, false);
    }
#else
  const bool hasTreeRigSkin = false;
#endif
  // Living foliage (foliage_wind.glsl, foliage_tree.glsl, foliage_bush.glsl): wind and interactive bush bending
  // run in every pass alike, so shadows and TAA motion vectors follow the moved leaves.
  const uint rawFol  = (!hasTreeRigSkin && (bucket[bucketId].flags & BK_FOLIAGE)!=0u) ? bucket[bucketId].foliage : 0u;
  const uint foliage = ((rawFol >> 24)==FoliageAnchorAuto && (scene.viewFlags2 & VF2_FOLIAGE_AUTO)==0u) ? 0u : rawFol;
  const bool isBush  = !hasTreeRigSkin && (bucket[bucketId].flags & BK_FOLIAGE)!=0u && (foliage >> 24)==FoliageAnchorBush;
  const vec3 bushRestPos = v.pos;
  // far off a tree's or bush's wind fades, and past that its vertices are not moved at all (foliageTreeFade): by the
  // main camera, whose place every view's scene keeps, so the plant and its shadow fade as one
  const vec3 treeFade = (foliageMoves(foliage) || isBush)
                        ? foliageTreeFade(foliage, bucket[bucketId].foliageReach, obj.mat, scene.camPos, scene.foliageFade.x)
                        : vec3(0.0);
  if(foliageMoves(foliage) && treeFade.x>0.0) {
    // the gust comes to the tuft's place when the front does (foliageFrontAt); a tree/bush reads it at every vertex
    const vec3 at = foliageFrontAt(obj.mat[3].z, scene.foliageFront.xy, scene.foliageFrontK, scene.foliageWind, scene.foliageSwing);
    v.pos = foliageMove(v.pos, v.color, foliage, bucket[bucketId].foliageReach, obj.mat,
                        vec4(scene.foliageWind.xy, at.x, scene.foliageWind.w), scene.foliagePhase, vec4(scene.foliageSwing.x, at.y, at.z, 0.0),
                        scene.foliageFront.xy, scene.foliageFrontK, treeFade);
    }
  if(isBush && treeFade.x>0.0 && scene.foliageActorCount>0u) {
    const float bushH = max(bucket[bucketId].foliageReach, 1e-3);
    const float u     = clamp(v.pos.y / bushH, 0.0, 1.0);
    if(u>0.0) {
      const vec3  wpos = obj.mat * vec4(v.pos, 1.0);
      const float h    = foliagePlaceHash(obj.mat[3]);
      vec2 pushXZ = vec2(0.0);
      const uint n = min(scene.foliageActorCount, uint(FOLIAGE_ACTORS_MAX));
      for(uint i=0u; i<n; ++i)
        pushXZ += foliageBushActorPush(wpos, u, scene.foliageActors[i], bushRestPos, h);
      v.pos = foliageBushApplyPush(v.pos, bushH, obj.mat, pushXZ, treeFade.x);
      }
    }
#endif

  // Normals
  vec3 normal = v.normal;
#if defined(LVL_OBJECT)
  normal = obj.mat*vec4(normal,0);
#endif

  // Position
#if (MESH_TYPE==T_SKINING)
  vec3 pos  = vec3(0);
  vec3 dpos = normal*obj.fatness;
  const uvec4 boneId = v.boneId + uvec4(obj.animPtr);
  const mat4  m0 = pullMatrix(boneId.x);
  const mat4  m1 = pullMatrix(boneId.y);
  const mat4  m2 = pullMatrix(boneId.z);
  const mat4  m3 = pullMatrix(boneId.w);
  const vec3  t0 = mat4x3(m0) * vec4(v.pos0, 1.0);
  const vec3  t1 = mat4x3(m1) * vec4(v.pos1, 1.0);
  const vec3  t2 = mat4x3(m2) * vec4(v.pos2, 1.0);
  const vec3  t3 = mat4x3(m3) * vec4(v.pos3, 1.0);
  vec4 dqsQuat;
  bool useDqs;
  const vec3 dqsOff = skinBlendOffset(m0, m1, m2, m3, t0, t1, t2, t3, v.weight, dqsQuat, useDqs);
  const vec3 skinPos = useDqs
    ? (t0 + dqsOff)
    : (t0*v.weight.x + t1*v.weight.y + t2*v.weight.z + t3*v.weight.w);
  pos = skinPos + dpos;

#if defined(MAT_NORMAL)
  // Shading follows the bones like the position. The fatness offset above keeps the rest normal, as the shadow
  // passes do, so the surface stays where they put it.
  if(v.color<=0xFFFFu) {
    if(useDqs) {
      const vec3 n = dqsRotate(dqsQuat, v.normal);
      if(dot(n,n)>1e-12)
        normal = normalize(n);
      } else {
      const vec3 n = mat3(m0)*octNormal(v.normalLocal.x)*v.weight.x +
                     mat3(m1)*octNormal(v.normalLocal.y)*v.weight.y +
                     mat3(m2)*octNormal(v.normalLocal.z)*v.weight.z +
                     mat3(m3)*octNormal(v.normalLocal.w)*v.weight.w;
      if(dot(n,n)>1e-12)
        normal = normalize(n);
      }
    }
#endif
#elif (MESH_TYPE==T_OBJ || MESH_TYPE==T_MORPH)
  vec3 dpos = normal*obj.fatness;
#if (MESH_TYPE==T_OBJ)
  // strands have no fatness: their slot says how much wider a strand is drawn (the levels of detail, below)
  if((bucket[bucketId].flags & BK_STRAND)!=0u)
    dpos = vec3(0);
#endif
  vec3 pos  = obj.mat*vec4(v.pos,1.0) + dpos;
#else
  vec3 pos  = v.pos;
#if (MESH_TYPE==T_LANDSCAPE) && defined(FORWARD)
  if((scene.viewFlags2 & VF2_WATERFALLS)!=0u && (bucket[bucketId].flags & BK_WATERFALL)!=0u) {
    const float tW   = float(scene.tickCount32 % 3600000u) * 0.001;
    const float uS   = sin(clamp(v.uv.x, 0.0, 1.0) * M_PI);
    const float vert = 1.0 - smoothstep(0.42, 0.85, abs(normal.y));
    const float hLen = length(normal.xz);
    const vec3  outN = (hLen > 0.05) ? vec3(-normal.x / hLen, 0.0, -normal.z / hLen) : vec3(0.0);
    const float w1   = 0.5 + 0.5 * sin(pos.y * 0.017 + tW * 5.2 + (pos.x + pos.z) * 0.011);
    const float w2   = 0.5 + 0.5 * sin(pos.y * 0.031 + tW * 7.8 - (pos.x - pos.z) * 0.016);
    // Displace strictly OUTWARD (>= 0) so the water curtain swells with heavy surges and never sinks into cliff rock!
    pos += outN * ((w1 * 11.0 + w2 * 5.0) * uS * vert);
    }
#endif
#endif

#if (MESH_TYPE==T_OBJ || MESH_TYPE==T_LANDSCAPE)
  vec3 aquaticCurOff = vec3(0.0);
  vec3 aquaticWater  = vec3(0.0); // the part of the solver's water, in the previous frame the same
  bool aquaticFloats = false;
  uint aquaticCls    = AquaticNone;
  if((scene.viewFlags2 & VF2_AQUATIC_FLORA)!=0u) {
    aquaticCls = aquaticFloraClass(bucket[bucketId].extraFlags);
    if(aquaticCls != AquaticNone) {
      const float aqTime = float(scene.tickCount32 % 3600000u) * 0.001;
#if defined(AQUATIC_WATER)
      aquaticWater  = aquaticWaterOffset(aquaticCls, pos, aqTime, aquaticFloats);
#endif
      aquaticCurOff = aquaticWater + evalAquaticVertexOffset(aquaticCls, pos, aquaticFloats, aqTime, scene.grassBender);
      pos += aquaticCurOff;
      }
    }
#endif

#if defined(WATER) && (MESH_TYPE!=T_PFX)
  {
    vec3 wOff = vec3(0.0);
    applyWaterBoilAndWaves(pos, normal, v.uv, bucketId, wOff);
  }
#endif

#if defined(WATERFALL) && (MESH_TYPE!=T_PFX)
  float wfVatSurge = 0.0;
  {
    const uint wfId = bucket[bucketId].emberAuto;
    if(wfId!=0u) {
      const WaterParams wp = waterParams[wfId];
      // Real 64-frame ST-FLIP 3D fluid VAT + downward-moving parcel bulges + clump heightfield.
      // Pinned cleanly at crest (v ~ 0) and deep toe (v > 0.92).
      const float amp    = wp.waveScale * 34.0;
      const bool  hasVat = (wp.flags & WF_HAS_VAT)!=0u && wp.vatScaleCm>0.01;
      if(amp>0.01 || hasVat) {
        const float nLen = length(normal);
        const vec3  nDir = nLen>1e-5 ? normal / nLen : vec3(0.0, 1.0, 0.0);
        const float t    = float(scene.tickCount32 % 1000000u) * 0.001;
        const float spd  = max(wp.flowSpeed, 0.5);
        const bool  hasFlow  = (wp.flags & WF_HAS_FLOW)!=0u;
        const float strandId = hasFlow ? floor(v.uv.x) : 0.0;
        const float localU   = hasFlow ? (v.uv.x - strandId) : clamp(fract(v.uv.x), 0.0, 1.0);
        const float phOff    = strandId * 1.6180339;
        const float fallT    = clamp(v.uv.y, 0.0, 1.0);
        const float yWarp    = fallT * (0.65 + 0.55 * fallT);
        const float pin      = smoothstep(0.0, 0.08, v.uv.y) * (1.0 - smoothstep(0.92, 1.0, v.uv.y));
        const float xM       = (pos.x + pos.z) * 0.01;

        vec3 side = cross(vec3(0.0, 1.0, 0.0), nDir);
        const float sLen = length(side);
        if(sLen>1e-4)
          side /= sLen;

        float dNdy = 0.0;
        float dNdx = 0.0;

        if(amp>0.01) {
          const float angU = localU * 6.2831853;
          const float ph1 = yWarp * 8.5  - t * spd * 3.8 + phOff + sin(angU + xM * 1.1) * 0.9;
          const float ph2 = yWarp * 15.5 - t * spd * 6.2 + phOff * 1.7 - cos(angU * 2.0 - xM * 1.8 + t * 0.7) * 0.7;
          const float ph3 = yWarp * 24.0 - t * spd * 9.0 + phOff * 2.3 + sin(angU * 3.0 + xM * 2.0);

          const float s1  = max(0.5 + 0.5 * sin(ph1), 1e-4);
          const float s2  = max(0.5 + 0.5 * sin(ph2), 1e-4);
          const float s3  = max(0.5 + 0.5 * sin(ph3), 1e-4);
          const float c1  = pow(s1, 1.6) - 0.36;
          const float c2  = pow(s2, 1.6) - 0.36;
          const float c3  = pow(s3, 1.6) - 0.36;
          const float dN  = (c1 * 0.62 + c2 * 0.30 + c3 * 0.08) * amp * pin;

          if(sLen>1e-4) {
            const float dS = (cos(ph1 * 0.85 + 1.3 + angU) * 0.62 +
                              sin(ph2 * 0.70 - 0.8) * 0.38) * (amp * 0.28) * pin;
            pos += side * dS;
            }
          pos += nDir * dN;

          const float dc1 = 0.8 * pow(s1, 0.6) * cos(ph1);
          const float dc2 = 0.8 * pow(s2, 0.6) * cos(ph2);
          const float dc3 = 0.8 * pow(s3, 0.6) * cos(ph3);
          const float dyWarpDf = 0.65 + 1.1 * fallT;
          dNdy += (dc1 * 0.62 * 8.5 + dc2 * 0.30 * 15.5 + dc3 * 0.08 * 24.0) * (amp * 0.00055) * dyWarpDf * pin;
          dNdx += (dc1 * 0.62 * cos(angU + xM * 1.1) * 2.2 +
                   dc2 * 0.30 * sin(angU * 2.0 - xM * 1.8 + t * 0.7) * 2.6 +
                   dc3 * 0.08 * cos(angU * 3.0 + xM * 2.0) * 2.4) * (amp * 0.0014) * pin;
          }

#if defined(MATERIAL_MAPS)
#if defined(BINDLESS)
        nonuniformEXT uint tId = bucketId;
#else
        const uint tId = 0u;
#endif
        if(hasVat) {
          // 64-frame (8x8) lossless RGBA16 ST-FLIP 3D fluid Vertex Animation Texture:
          // each 64x64 cell packs Left stream (32x64) + Right stream (32x64) with half-texel inset.
          const float fCont  = mod(t * max(wp.vatFps, 1.0), 64.0);
          const uint  f0     = uint(floor(fCont)) & 63u;
          const uint  f1     = (f0 + 1u) & 63u;
          const float fFrac  = fract(fCont);
          const float sIdx   = mod(strandId, 2.0);
          const float uVat   = clamp((localU - 0.002) / 0.996, 0.0, 1.0);
          const float vVat   = fallT;
          const vec2  c0     = vec2(float(f0 & 7u) * 64.0 + sIdx * 32.0 + 0.5, float(f0 >> 3u) * 64.0 + 0.5) / 512.0;
          const vec2  c1     = vec2(float(f1 & 7u) * 64.0 + sIdx * 32.0 + 0.5, float(f1 >> 3u) * 64.0 + 0.5) / 512.0;
          const vec2  tSpan  = vec2(31.0 / 512.0, 63.0 / 512.0);

          const vec2  uvOff  = vec2(uVat, vVat) * tSpan;
          const vec4  sMix   = mix(textureLod(sampler2D(textureVat[tId], samplerMain), c0 + uvOff, 0.0),
                                   textureLod(sampler2D(textureVat[tId], samplerMain), c1 + uvOff, 0.0), fFrac);
          const vec3  vatD   = (sMix.rgb * 2.0 - 1.0) * wp.vatScaleCm * pin;
          pos += vatD;
          wfVatSurge = (sMix.a * 2.0 - 1.0) * pin;

          // Dynamic finite-difference VAT surface normal tilt so protruding 3D surges catch real directional sunlight
          const vec2  offU   = vec2(fract(uVat + 1.0 / 31.0), vVat) * tSpan;
          const vec2  offV   = vec2(uVat, min(vVat + 1.0 / 63.0, 1.0)) * tSpan;
          const vec3  vatDu  = (mix(textureLod(sampler2D(textureVat[tId], samplerMain), c0 + offU, 0.0).rgb,
                                    textureLod(sampler2D(textureVat[tId], samplerMain), c1 + offU, 0.0).rgb, fFrac) * 2.0 - 1.0) * wp.vatScaleCm * pin;
          const vec3  vatDv  = (mix(textureLod(sampler2D(textureVat[tId], samplerMain), c0 + offV, 0.0).rgb,
                                    textureLod(sampler2D(textureVat[tId], samplerMain), c1 + offV, 0.0).rgb, fFrac) * 2.0 - 1.0) * wp.vatScaleCm * pin;
          dNdx += clamp(dot(vatDu - vatD, nDir) / 52.0, -0.48, 0.48);
          dNdy += clamp(dot(vatDv - vatD, nDir) / 52.0, -0.48, 0.48);
          }

        if(hasFlow && amp>0.01) {
          // Real ST-FLIP 3D clump heightfield micro-displacement (packed into wfall_albedo.dds Alpha)
          const float uOffD    = fract(strandId * 0.381966);
          const float uTileDA  = max(2.0, floor(wp.detailUvScale * 2.20 + 0.5));
          const float uTileDB  = max(3.0, floor(wp.detailUvScale * 3.40 + 0.5));
          const float vScrollA = (fallT / (1.0 + 0.22 * fallT)) * wp.detailUvScale * 3.10 - t * spd * 0.72;
          const float vScrollB = (fallT / (1.0 + 0.45 * fallT)) * wp.detailUvScale * 4.60 - t * spd * 1.25;
          const vec2  uvDA     = vec2((localU + uOffD) * uTileDA, vScrollA);
          const vec2  uvDB     = vec2((localU + uOffD + 0.37) * uTileDB, vScrollB);

          const float hA       = textureLod(sampler2D(textureMain[tId], samplerMain), uvDA, 1.5).a;
          const float hB       = textureLod(sampler2D(textureMain[tId], samplerMain), uvDB, 1.5).a;
          const float clumpH   = mix(hA, hB, 0.42) - 0.72;
          const float clumpEnv = wp.waveScale * 24.0 * smoothstep(0.05, 0.38, fallT) * pin;
          pos += nDir * (clumpH * clumpEnv);

          const float hAu      = textureLod(sampler2D(textureMain[tId], samplerMain), uvDA + vec2(0.04, 0.0), 1.5).a;
          const float hAv      = textureLod(sampler2D(textureMain[tId], samplerMain), uvDA + vec2(0.0, 0.04), 1.5).a;
          dNdx += clamp((hAu - hA) * wp.waveScale * 1.35 * pin, -0.35, 0.35);
          dNdy += clamp((hAv - hA) * wp.waveScale * 1.15 * pin, -0.35, 0.35);
          }
#endif

        vec3 upTan = cross(nDir, sLen>1e-4 ? side : vec3(1.0, 0.0, 0.0));
        const float uLen = length(upTan);
        if(uLen>1e-4)
          upTan /= uLen;
        normal = normalize(nDir + upTan * clamp(dNdy, -0.62, 0.62)
                                - (sLen>1e-4 ? side : vec3(0.0)) * clamp(dNdx, -0.52, 0.52));
        }
      }
    }
#endif

#if defined(MAT_UV)
  shOut.uv     = v.uv;
#endif

#if defined(MAT_NORMAL)
  shOut.normal = normal;
#endif

#if defined(MAT_POSITION)
  shOut.pos    = pos;
#endif

#if defined(WATERFALL) && (MESH_TYPE!=T_PFX)
  shOut.vatSurge = wfVatSurge;
#endif

#if defined(MAT_COLOR)
  shOut.color = unpackUnorm4x8(v.color);
#endif

#if (MESH_TYPE==T_OBJ)
  strandVx.halfWidth = 0.0;
  strandVx.wider     = 1.0;
  if((bucket[bucketId].flags & BK_STRAND)!=0u) {
    // the vertex's normal is the strand's direction; its colour holds the surface normal, the light and the tint
    const vec4  c     = unpackUnorm4x8(v.color);
    const float scale = length(normal);
    // a level of detail draws the first part of the list of strands, each wider for the ones left out
    // (VisualObjects::preFrameUpdateStrands): the instance's fatness slot holds how much
    strandVx.wider     = max(obj.fatness, 1.0);
    strandVx.halfWidth = abs(v.uv.x)*scale*strandVx.wider;
    strandVx.side      = v.uv.x<0.0 ? -1.0 : 1.0;
    strandVx.id        = v.uv.y;
    strandVx.tint      = floor(c.w*255.0 + 0.5);
    strandVx.tangent   = normal/max(scale,1e-6);
#if defined(MAT_NORMAL)
    shOut.normal = normalize(obj.mat*vec4(strandOctNormal(c.xy),0.0))*(0.5 + 0.5*c.z);
#endif
    }
#if defined(MAT_NORMAL) && defined(LVL_OBJECT)
  if((bucket[bucketId].flags & BK_EYE)!=0u) {
    // An eyeball (reports/content/2026-11-hero-head/eye-shader.md): the face rig writes how much of the light the lids
    // leave to the vertex as 1 + that share into the free w of its deformed normal (FaceRig::write); 0 there, or no
    // deformation at all, is a head the rig gives no shade: the mean. The share rides to main.frag in the normal's
    // length, as the strands' light does
    float lid = EyeLidFar;
    if(vboOffset<obj.deformCount) {
      const float w = uintBitsToFloat(instanceMem[obj.deformPtr + vboOffset*8 + 7]);
      if(w>=0.5)
        lid = clamp(w - 1.0, 0.0, 1.0);
      }
    shOut.normal = normalize(normal)*(0.5 + 0.5*lid);
    }
  if((bucket[bucketId].flags & BK_CROWN)!=0u) {
    // A tree's crown (lighting/crown_light.glsl): the openness of the vertex (COLOR_0 A of the own GLB, 1 without
    // it) rides to main.frag in the normal's length, as the lid's shade does
    vec3  crownN    = normal*inversesqrt(max(dot(normal,normal), 1e-12));
    float crownOpen = unpackUnorm4x8(v.color).a;
#if (MESH_TYPE==T_OBJ)
    if((bucket[bucketId].flags & BK_FOLIAGE)!=0u && (bucket[bucketId].foliage >> 24)==FoliageAnchorField) {
      // A field of corn (foliage_wind.glsl): the wave shows by the light. Where the corn lies over, the normal goes
      // over against the wind and the vertex opens, at the place of the row, so a row is lit as one
      const vec3  at = foliageFrontAt(obj.mat[3].z, scene.foliageFront.xy, scene.foliageFrontK, scene.foliageWind, scene.foliageSwing);
      const float l  = foliageFieldLight(bucket[bucketId].foliage, obj.mat[3], at.x, scene.foliageWind, scene.foliagePhase);
      crownN    = normalize(crownN - vec3(scene.foliageWind.x, 0.0, scene.foliageWind.y)*(FoliageFieldNormalTan*l));
      crownOpen = min(crownOpen + FoliageFieldSheen*l, 1.0);
      }
#endif
    shOut.normal = crownN*(0.5 + 0.5*crownOpen);
    }
#endif
#endif

#if defined(MAT_MOTION) && defined(LVL_OBJECT)
  // Motion vectors (graphics plan 1b): the same vertex once more, from the previous frame's instance buffer and at the
  // current pointers: bones, matrix (wind, physics), morph descriptors and cloth vertices. The fatness offset is the
  // current one; no second normal, UV or colour. The offset d = previous - current is taken as a difference of the
  // inputs, not of two world positions: it is exactly 0 for what stood still and keeps its precision far from the
  // world's origin. It waits in prevDelta for processVertex
  shOut.prevDelta = vec3(0);
  if(scene.motionVectors!=0u) {
#if (MESH_TYPE==T_SKINING)
    const mat4 mp0 = pullMatrixPrev(boneId.x);
    const mat4 mp1 = pullMatrixPrev(boneId.y);
    const mat4 mp2 = pullMatrixPrev(boneId.z);
    const mat4 mp3 = pullMatrixPrev(boneId.w);
    if(useDqs) {
      const vec3 tp0 = mat4x3(mp0) * vec4(v.pos0, 1.0);
      const vec3 tp1 = mat4x3(mp1) * vec4(v.pos1, 1.0);
      const vec3 tp2 = mat4x3(mp2) * vec4(v.pos2, 1.0);
      const vec3 tp3 = mat4x3(mp3) * vec4(v.pos3, 1.0);
      vec4 prevQuat;
      bool prevDqs;
      const vec3 prevOff = skinBlendOffset(mp0, mp1, mp2, mp3, tp0, tp1, tp2, tp3, v.weight, prevQuat, prevDqs);
      if(prevDqs) {
        shOut.prevDelta = ((mat4x3(mp0) - mat4x3(m0)) * vec4(v.pos0, 1.0)) + (prevOff - dqsOff);
        } else {
        const vec3 prevPos = tp0*v.weight.x + tp1*v.weight.y + tp2*v.weight.z + tp3*v.weight.w;
        shOut.prevDelta = prevPos - skinPos;
        }
      } else {
      shOut.prevDelta = ((mat4x3(mp0)-mat4x3(m0))*vec4(v.pos0,1.0))*v.weight.x +
                        ((mat4x3(mp1)-mat4x3(m1))*vec4(v.pos1,1.0))*v.weight.y +
                        ((mat4x3(mp2)-mat4x3(m2))*vec4(v.pos2,1.0))*v.weight.z +
                        ((mat4x3(mp3)-mat4x3(m3))*vec4(v.pos3,1.0))*v.weight.w;
      }
#else
    vec3 local = restPos;
#if (MESH_TYPE==T_MORPH)
    for(int i=0; i<MAX_MORPH_LAYERS; ++i)
      local += morphOffsetPrev(bucketId, obj.animPtr+i, vboOffset);
#endif
    if(vboOffset<obj.deformCount) {
      uint at = obj.deformPtr + vboOffset*8;
#if (MESH_TYPE==T_MORPH)
      vec3  morphDelta       = local-restPos;
      float simulationWeight = uintBitsToFloat(instanceMemPrev[at+3]);
#endif
      local = vec3(uintBitsToFloat(instanceMemPrev[at+0]),
                   uintBitsToFloat(instanceMemPrev[at+1]),
                   uintBitsToFloat(instanceMemPrev[at+2]));
#if (MESH_TYPE==T_MORPH)
      local += morphDelta*(1.0-simulationWeight);
#endif
      }
#if (MESH_TYPE==T_OBJ)
#if !defined(TREE_BOUGH_CARDS)
    if(hasTreeRigSkin) {
      vec3 prevNrm = v.normal;
      visDeformTreeVertex(local, prevNrm, v.color, pagedTreeSkin, bucket[bucketId], obj.mat, treeRigPoseRef, true);
      }
#endif
    // the leaf where the previous frame's wind and actors had it; a pause gives the same place and no motion.
    // The fade is this frame's: the vector is the wind's and actors' alone
    if(foliageMoves(foliage) && treeFade.x>0.0) {
      const vec3 at = foliageFrontAt(obj.mat[3].z, scene.foliageFront.zw, scene.foliageFrontK, scene.foliageWindPrev,
                                     scene.foliageSwingPrev);
      local = foliageMove(local, v.color, foliage, bucket[bucketId].foliageReach, obj.mat,
                          vec4(scene.foliageWindPrev.xy, at.x, scene.foliageWindPrev.w), scene.foliagePhasePrev,
                          vec4(scene.foliageSwingPrev.x, at.y, at.z, 0.0), scene.foliageFront.zw, scene.foliageFrontK, treeFade);
      }
    if(isBush && treeFade.x>0.0 && scene.foliageActorPrevCount>0u) {
      const float bushH = max(bucket[bucketId].foliageReach, 1e-3);
      const float u     = clamp(local.y / bushH, 0.0, 1.0);
      if(u>0.0) {
        const vec3  wpos = obj.mat * vec4(local, 1.0);
        const float h    = foliagePlaceHash(obj.mat[3]);
        vec2 pushXZ = vec2(0.0);
        const uint n = min(scene.foliageActorPrevCount, uint(FOLIAGE_ACTORS_MAX));
        for(uint i=0u; i<n; ++i)
          pushXZ += foliageBushActorPush(wpos, u, scene.foliageActorsPrev[i], restPos, h);
        local = foliageBushApplyPush(local, bushH, obj.mat, pushXZ, treeFade.x);
        }
      }
#endif
    // prev.mat*local' - mat*local = (prev.mat - mat)*local' + mat*(local' - local); v.pos is this frame's local
    mat4x3 prevMat = pullInstanceMatPrev(instanceId);
#if (MESH_TYPE==T_OBJ)
    applyPreviousWorldWind(prevMat, obj.deformPtr, obj.deformCount, scene.worldWindPrev);
#endif
    shOut.prevDelta = (prevMat - obj.mat)*vec4(local,1.0) + obj.mat*vec4(local - v.pos,0.0);
#if (MESH_TYPE==T_OBJ)
    if(aquaticCls != AquaticNone) {
      const float aqTimePrev = float((scene.tickCount32 >= 16u ? scene.tickCount32 - 16u : 0u) % 3600000u) * 0.001;
      const vec3  basePos    = pos - aquaticCurOff;
      const vec3  aqPrevOff  = aquaticWater + evalAquaticVertexOffset(aquaticCls, basePos, aquaticFloats, aqTimePrev, scene.grassBenderPrev);
      shOut.prevDelta += (aqPrevOff - aquaticCurOff);
      }
#endif
#endif
    }
#endif
#if defined(MAT_MOTION) && !defined(LVL_OBJECT)
  shOut.prevDelta = vec3(0.0);
#if (MESH_TYPE==T_LANDSCAPE)
  if(scene.motionVectors!=0u && aquaticCls != AquaticNone) {
    const float aqTimePrev = float((scene.tickCount32 >= 16u ? scene.tickCount32 - 16u : 0u) % 3600000u) * 0.001;
    const vec3  basePos    = pos - aquaticCurOff;
    const vec3  aqPrevOff  = aquaticWater + evalAquaticVertexOffset(aquaticCls, basePos, aquaticFloats, aqTimePrev, scene.grassBenderPrev);
    shOut.prevDelta = aqPrevOff - aquaticCurOff;
    }
#endif
#endif

  return pos;
  // return scene.viewProject*vec4(pos,1.0);
  }

vec4 processVertex(out Varyings shOut, in Vertex v, uint bucketId, uint instanceId, uint vboOffset) {
  vec3 pos  = processVertexCommon(shOut, v, bucketId, instanceId, vboOffset);
#if (MESH_TYPE==T_OBJ)
  if(strandVx.halfWidth>0.0) {
    if((scene.viewFlags & VF_SHADOW)!=0u) {
      if(!strandShadowRibbon(shOut, pos, scene.sunDir))
        return vec4(uintBitsToFloat(0x7fc00000));
      }
    else if((scene.viewFlags & VF_HIZ)!=0u) {
      return vec4(uintBitsToFloat(0x7fc00000)); // a hair hides nothing: never an occluder
      }
    else {
      // a pixel at the point's depth, in the world's units
      const float depth = (scene.viewProject*vec4(pos,1.0)).w;
      const float pixel = 2.0*depth/(abs(scene.project[1][1])*float(scene.screenRes.y));
      const float width = 2.0*strandVx.halfWidth;
      strandRibbon(shOut, pos, normalize(scene.camPos-pos), max(width,pixel), clamp(width/max(pixel,1e-6),0.0,1.0));
      }
    }
#endif
  vec4 clip = scene.viewProject*vec4(pos,1.0);
#if defined(MAT_MOTION)
  // the residual is divided per fragment (main.frag): both are linear in the world position
  if(scene.motionVectors!=0u) {
    shOut.prevStatic = (scene.reprojectClip*clip).xyw;
    shOut.prevDelta  = (scene.viewProjectPrev*vec4(shOut.prevDelta,0.0)).xyw;
    } else {
    shOut.prevStatic = vec3(0,0,1);
    shOut.prevDelta  = vec3(0);
    }
#endif
  return clip;
  }

#endif
