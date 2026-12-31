#ifndef MATERIALS_COMMON_GLSL
#define MATERIALS_COMMON_GLSL

#if defined(VIRTUAL_SHADOW)
#include "virtual_shadow/vsm_common.glsl"
#endif

#include "common.glsl"
#include "scene.glsl"

#if defined(BINDLESS)
#extension GL_EXT_nonuniform_qualifier : enable
#endif

/*
  GBUFFER | FORWARD | DEPTH_ONLY | WATER | EMISSIVE | GHOST
  VT_COLOR
  ATEST
  BINDLESS
*/

#define DEBUG_DRAW 0

#if DEBUG_DRAW
const uint DEBUG_DRAW_LOC = 20;
#endif

const uint MAX_NUM_SKELETAL_NODES = 255;
const uint MAX_MORPH_LAYERS       = 4;
const uint MaxVert                = 64;
const uint MaxPrim                = 64;
const uint MaxInd                 = MaxPrim*3;

const uint L_Scene      = 0;
const uint L_Payload    = 1;
const uint L_Instance   = 2;
const uint L_Pfx        = L_Instance;
const uint L_Bucket     = 3;
const uint L_Ibo        = 4;
const uint L_Vbo        = 5;
const uint L_Diffuse    = 6;
const uint L_Sampler    = 7;
const uint L_Shadow0    = 8;
const uint L_Shadow1    = 9;
const uint L_MorphId    = 10;
const uint L_Morph      = 11;
const uint L_SceneClr   = 12;
const uint L_GDepth     = 13;
const uint L_CmdOffsets = 14;
const uint L_Normal     = 15;
const uint L_Orm        = 16;
const uint L_FogLut     = 17;
const uint L_FogLutMs   = 18;
const uint L_VsmPageTbl = 19; // the sun's virtual shadow map in the forward pass (vsm_sun_shadow.glsl)
const uint L_VsmPageAtlas = 20;
const uint L_InstancePrev = 21; // instanceMem after the previous frame (InstanceStorage::ssboPrev), motion vectors
const uint L_WaterSurface     = L_FogLut;   // the solver's surface (WATER)
const uint L_WaterSurfaceFlow = L_FogLutMs; // its slope and velocity (WATER_SURFACE)
const uint L_WaterSurfaceFoam = L_Normal;   // its foam (WATER_SURFACE)
const uint L_FogOcc     = 22; // the sun's bits along the ray of the volumetric fog (fog3d.comp), for the fog under GI
const uint L_FarRiver  = L_FogOcc; // the rivers beyond the solver's window (landscape's WATER and WATER_SURFACE)
const uint L_WaterfallFluid  = 28; // 1024x1024 GPU-generated curl-advected fluid filament & normal map
const uint L_WaterfallFoam   = 29; // 1024x1024 GPU-generated lacy spider-web bubble foam & normal map
const uint L_PlantSurface    = L_WaterfallFluid; // the solver's surface under water plants (opaque and shadow passes of T_OBJ and T_LANDSCAPE)
const uint L_PlantFlow       = L_WaterfallFoam;  // its slope and velocity
const uint L_WaterOptics     = 31; // the colour of the world's water by place (landscape's WATER and WATER_SURFACE)
const uint L_ClusterPagePool = 30; // Fixed-cap 64 KiB compressed cluster page pool (Nanite Phase 1.3)
const uint L_TreePoseInstMap = L_MorphId; // T_OBJ only (disjoint with T_MORPH L_MorphId)
const uint L_TreePoseMeta    = L_Morph;   // T_OBJ only (disjoint with T_MORPH L_Morph)
const uint L_TreePoses       = 27;        // T_OBJ only (disjoint with T_LANDSCAPE L_LandscapeSeam)
const uint L_EnvField        = 26; // 128x128 RGBA8 ElementalField clipmap (WATER/FORWARD only; disjoint with GBUFFER-only L_GrassBorder)
const uint L_RiverFlow       = 23; // 128x128 RGBA8 LOD1 river flow/rapids map (WATER only; disjoint with GBUFFER L_FringeMain)
const uint L_RiverSim        = 24; // 256x256 RGBA16F LOD0 2.5D wave/wake sim (WATER only; disjoint with GBUFFER L_FringeNormal)
const uint L_WaterParams     = L_InstancePrev; // 21: WaterParams[] SSBO (WATER/WATERFALL only; disjoint with GBUFFER_MOTION)
const uint L_WaterVat        = 23; // RGBA16 ST-FLIP 3D fluid VAT array (WATERFALL vertex only; disjoint with GBUFFER/WATER)
const uint L_Irradiance      = 25; // sky irradiance LUT 3x2 RGBA32F (FORWARD/WATER/WATERFALL frag; disjoint with GBUFFER L_FringeOrm)
const uint L_VsmPages   = L_Shadow0;
const uint L_VsmLights  = L_Shadow1;

#define T_LANDSCAPE 0
#define T_OBJ       1
#define T_SKINING   2
#define T_MORPH     3
#define T_PFX       4

#ifndef MESH_TYPE
#define MESH_TYPE 255
#endif

#if (MESH_TYPE==T_OBJ || MESH_TYPE==T_SKINING || MESH_TYPE==T_MORPH)
#define LVL_OBJECT 1
#endif

// Varying defines (derived)
#if !defined(DEPTH_ONLY) || defined(ATEST)
#define MAT_UV 1
#endif

#if !defined(DEPTH_ONLY)
#define MAT_NORMAL 1
#endif

// TREE_BOUGH_JOINT && DEPTH_ONLY: the shadow cell of a level band (tree_bough_dissolve.glsl)
#if ((defined(FLAT_NORMAL) || defined(MATERIAL_MAPS)) && !defined(DEPTH_ONLY)) || defined(FORWARD) || defined(WATER) || \
    defined(WATERFALL) || (defined(TREE_BOUGH_JOINT) && defined(DEPTH_ONLY))
#define MAT_POSITION 1
#endif

#if defined(VT_COLOR) && !defined(DEPTH_ONLY)
#define MAT_COLOR 1
#endif

// Motion vectors of objects (graphics plan 1b): the G-buffer variants of objects carry where the point would be in the
// previous camera had it stood still, and how far its own move shifts that; xyw of clip space, divided per fragment.
// Landscape and particles write 0 without them
#if defined(GBUFFER_MOTION)
#define MAT_MOTION 1
#endif

// Dynamic facial wrinkle weights (skin_wrinkle.glsl): packed 4x7-bit weights carried from main.vert to main.frag
// on object/skinned/morph G-buffer passes with MATERIAL_MAPS (location 6, free below boughFadeIn at 7).
#if defined(GBUFFER_MOTION) && defined(MATERIAL_MAPS) && !defined(TREE_BOUGH_CARDS)
#define MAT_WRINKLE 1
#endif

// The main-view payload packs level + 1 above the 16-bit material bucket.
#if (MESH_TYPE!=T_PFX) && !defined(DEPTH_ONLY)
#define MAT_CLUSTER_LEVEL
#endif

// Static instances pass this bit from their animation word to the G-buffer material reference (meshlevels.h).
#define CanopyVertexNormal 0x40000000u

const vec4 MeshletPaddingPosition = vec4(0.0, 0.0, 2.0, 1.0);

#if defined(MAT_UV) || defined(MAT_NORMAL) || defined(MAT_POSITION) || defined(MAT_COLOR) || defined(MAT_MOTION)
#define MAT_VARYINGS 1
#endif

#if defined(DEPTH_ONLY) && defined(MAT_NORMAL)
#error "normals are not intended to be in use by depth-only pass"
#endif

struct Varyings {
#if defined(MAT_UV)
  vec2 uv;
#endif

#if defined(MAT_NORMAL)
  vec3 normal;
#endif

#if defined(MAT_POSITION)
  vec3 pos; // NOTE: per-primitve normal and shadow projection. need to remove
#endif

#if defined(MAT_COLOR)
  vec4 color;
#endif

#if defined(MAT_MOTION)
  vec3 prevStatic; // scene.reprojectClip * this frame's clip position: .xyw
  vec3 prevDelta;  // scene.viewProjectPrev * vec4(previous - current world position, 0): .xyw
#endif

#if (MESH_TYPE==T_PFX) && defined(MAT_UV)
  vec3 flip; // atlas flipbook: the next frame's uv and the blend towards it (pfx.vert); flip.z<0 when off
#endif
#if (MESH_TYPE==T_PFX) && defined(FORWARD)
  vec3 pointLight; // irradiance of the point lights near a particle (pfxbucket.cpp), lit as light.frag does
  vec3 pfxRight;   // world-space +U (right) axis of the sprite after roll/flipX (for 6-Way volumetric lightmaps)
  vec3 pfxUp;      // world-space -V (up) axis of the sprite after roll
#endif

#if defined(WATERFALL) && (MESH_TYPE!=T_PFX)
  float vatSurge;  // ST-FLIP VAT per-vertex surge intensity [-1..+1] (0 without VAT)
#endif

#if !defined(MAT_VARYINGS)
  float dummy; // GLSL has no support for empty structs
#endif
  };

layout(binding = L_Scene,    std140) uniform UboScene     { SceneDesc scene;       };

#if (MESH_TYPE!=T_PFX)
layout(binding = L_Instance, std430) readonly buffer Mem  { uint    instanceMem[]; };
layout(binding = L_Payload,  std430) readonly buffer Pbo  { uvec4   payload[];     };
layout(binding = L_Bucket,   std140) readonly buffer Bbo  { Bucket  bucket[];      };
#endif

#if defined(MAT_MOTION) && defined(LVL_OBJECT)
layout(binding = L_InstancePrev, std430) readonly buffer MemPrev { uint instanceMemPrev[]; };
#endif

#if (MESH_TYPE!=T_PFX)
layout(binding = L_Ibo,      std430) readonly buffer Ibo  { uint    indexes [];    } ibo[];
layout(binding = L_Vbo,      std430) readonly buffer Vbo  { float   vertices[];    } vbo[];
#endif
#if ((MESH_TYPE==T_LANDSCAPE) || (MESH_TYPE==T_OBJ)) && !defined(TREE_BOUGH_CARDS)
layout(binding = L_ClusterPagePool, std430) readonly buffer ClusterPagePoolBuf { uint clusterPageWords[]; };
#endif
#if (MESH_TYPE==T_OBJ) && !defined(TREE_BOUGH_CARDS) && !defined(GL_FRAGMENT_SHADER)
layout(binding = L_TreePoseInstMap, std430) readonly buffer TreePoseInstMapBuf { uint  treePoseInstMap[]; };
layout(binding = L_TreePoseMeta,    std430) readonly buffer TreePoseMetaBuf    { uvec4 treePoseMeta[];    };
layout(binding = L_TreePoses,       std430) readonly buffer TreePoseBuf        { vec4  treePosesRaw[];    };
uint pagedTreeSkin = 0xFFFFFFFFu;
#endif

#if defined(MAT_UV) && (defined(GL_FRAGMENT_SHADER) || (!defined(GL_TESS_CONTROL_SHADER) && !defined(GL_COMPUTE_SHADER) && defined(WATERFALL) && defined(MATERIAL_MAPS) && (MESH_TYPE!=T_PFX)))
layout(binding = L_Diffuse)          uniform  texture2D textureMain[];
#endif
#if defined(MAT_UV) && !defined(GL_FRAGMENT_SHADER) && !defined(GL_TESS_CONTROL_SHADER) && !defined(GL_COMPUTE_SHADER) && defined(WATERFALL) && defined(MATERIAL_MAPS) && (MESH_TYPE!=T_PFX)
layout(binding = L_WaterVat)         uniform  texture2D textureVat[];
#endif
#if defined(MAT_UV) && (defined(GL_FRAGMENT_SHADER) || (!defined(GL_TESS_CONTROL_SHADER) && !defined(GL_COMPUTE_SHADER) && (defined(WATER) || defined(WATERFALL)) && defined(MATERIAL_MAPS) && (MESH_TYPE!=T_PFX)))
layout(binding = L_Sampler)          uniform  sampler   samplerMain;
#if defined(MATERIAL_MAPS) && (((defined(GL_FRAGMENT_SHADER) && (defined(GBUFFER) || defined(WATER) || defined(WATERFALL))) || (!defined(GL_TESS_CONTROL_SHADER) && !defined(GL_COMPUTE_SHADER) && defined(WATER))) && (MESH_TYPE!=T_PFX) || (defined(GL_FRAGMENT_SHADER) && defined(FORWARD) && (MESH_TYPE==T_PFX)))
layout(binding = L_Orm)              uniform  texture2D textureOrm[];
#endif
#endif
#if defined(GL_FRAGMENT_SHADER) && defined(MAT_UV)
#if defined(MATERIAL_MAPS) && (((defined(GBUFFER) || defined(WATER) || defined(WATERFALL)) && (MESH_TYPE!=T_PFX)) || (defined(FORWARD) && (MESH_TYPE==T_PFX)))
layout(binding = L_Normal)           uniform  texture2D textureNormal[];
#endif
#endif

#if defined(WATER) || defined(WATERFALL)
layout(binding = L_WaterParams, std430) readonly buffer WaterParamBuf { WaterParams waterParams[]; };
#endif

#if (MESH_TYPE==T_MORPH)
layout(binding = L_MorphId,  std430) readonly buffer MId  { int     index[];       } morphId[];
layout(binding = L_Morph,    std430) readonly buffer MSmp { vec4    samples[];     } morph[];
#endif

#if defined(GL_FRAGMENT_SHADER) && (defined(FORWARD) || defined(WATER) || defined(WATERFALL)) && !defined(DEPTH_ONLY)
#define MAT_SUN_SHADOW 1
layout(binding = L_Shadow0)          uniform sampler2D textureSm0;
layout(binding = L_Shadow1)          uniform sampler2D textureSm1;
// under VSM the page table and atlas; else a 1x1x1 table, and the two cascades above are read
layout(binding = L_VsmPageTbl)       uniform utexture3D vsmPageTbl;
layout(binding = L_VsmPageAtlas)     uniform texture2D  vsmPageAtlas;
#endif

#if defined(GL_FRAGMENT_SHADER) && (defined(FORWARD) || defined(WATER) || defined(WATERFALL)) && !defined(DEPTH_ONLY)
layout(binding = L_Irradiance)       uniform texture2D  irradianceLut;

vec3 sampleSkyIrradiance(vec3 normal) {
  const vec3  n  = dot(normal, normal) > 1e-8 ? normalize(normal) : vec3(0.0, 1.0, 0.0);
  const vec3  n2 = n * n;
  const ivec3 d  = ivec3(greaterThanEqual(n, vec3(0.0)));
  vec3 ret = vec3(0.0);
  ret += texelFetch(irradianceLut, ivec2(0, d.x), 0).rgb * n2.x;
  ret += texelFetch(irradianceLut, ivec2(1, d.y), 0).rgb * n2.y;
  ret += texelFetch(irradianceLut, ivec2(2, d.z), 0).rgb * n2.z;
  return ret;
  }
#endif

#if defined(GL_FRAGMENT_SHADER) && (defined(FORWARD) || (defined(EMISSIVE) && !defined(MULTIPLY)) || defined(GHOST) || defined(WATERFALL)) && !defined(DEPTH_ONLY)
#define MAT_FOG 1
layout(binding = L_FogLut)           uniform sampler3D fogLut;
layout(binding = L_FogLutMs)         uniform sampler3D fogLutMs;
layout(binding = L_FogOcc, r32ui)    uniform readonly uimage2D fogOcclusion;
#endif

#if defined(GL_FRAGMENT_SHADER) && (MESH_TYPE==T_PFX) && (defined(FORWARD) || (defined(EMISSIVE) && !defined(MULTIPLY))) && !defined(DEPTH_ONLY)
// Soft particles: a sprite reads the opaque depth to fade where it meets the scene (pfxbucket.cpp binds it).
#define SOFT_PARTICLE 1
#endif

#if defined(GL_FRAGMENT_SHADER) && (defined(WATER) || defined(WATERFALL) || defined(GHOST) || (defined(FORWARD) && (MESH_TYPE!=T_PFX)))
layout(binding = L_SceneClr)         uniform sampler2D sceneColor;
layout(binding = L_GDepth  )         uniform sampler2D gbufferDepth;
#elif defined(SOFT_PARTICLE)
layout(binding = L_GDepth  )         uniform sampler2D gbufferDepth;
#endif

#if defined(GL_FRAGMENT_SHADER) && (defined(WATER) || (defined(FORWARD) && (MESH_TYPE!=T_PFX))) && !defined(DEPTH_ONLY)
layout(binding = L_WaterfallFluid)   uniform sampler2D waterfallFluidTex;
layout(binding = L_WaterfallFoam)    uniform sampler2D waterfallFoamTex;
layout(binding = L_EnvField)         uniform sampler2D envFieldMap;
#endif

#if defined(GL_FRAGMENT_SHADER) && defined(WATER) && !defined(DEPTH_ONLY)
#if !defined(WATER_SURFACE)
layout(binding = L_RiverFlow)        uniform sampler2D riverFlowMap;
#endif
layout(binding = L_RiverSim)         uniform sampler2D riverSimMap;
#if defined(WATER_SURFACE) && !defined(WATER_FAR)
layout(binding = L_WaterSurfaceFlow) uniform sampler2D surfaceFlowMap;
layout(binding = L_WaterSurfaceFoam) uniform sampler2D surfaceFoamMap;
#endif
#endif

#if defined(GL_FRAGMENT_SHADER) && defined(FLAT_NORMAL) && defined(WATER) && !defined(OWN_WATER)
#define UNDER_WATER_SURFACE 1
#define WATER_OPTICS_MAP 1
layout(binding = L_WaterOptics, std430) readonly buffer WaterOptics { uint opticsWords[]; };
#include "water/water_surface.glsl"
layout(binding = L_FarRiver, std430) readonly buffer FarRiver { uint farWords[]; };
#include "water/water_far.glsl"
#if !defined(WATER_FAR)
layout(binding = L_WaterSurface)     uniform sampler2D surfaceMap;

// The surface over a point, the solver's or that of a river beyond it: height, the map's height (cm), wave (cm), depth (m).
vec4 waterSurfaceAt(vec2 worldXZ) {
  const vec2 p = worldXZ - scene.waterSurface.xy;
  if(scene.waterSurface.w>0.0 && min(p.x,p.y)>=0.0 && max(p.x,p.y)<=scene.waterSurface.z)
    return texelFetch(surfaceMap, surfaceCell(worldXZ), 0);
  const uint tile = farTileAt(worldXZ);
  return tile==0u ? vec4(NoWater, NoWater, 0.0, 0.0) : farSurface(tile, farCellAt(tile, worldXZ));
  }
#endif
#endif

#if defined(VIRTUAL_SHADOW)
layout(binding = L_CmdOffsets, std430) readonly buffer IndirectBuf { IndirectCmd cmd[]; };
layout(binding = L_VsmPages,   std430) readonly buffer Pages       { VsmHeader header; uint pageList[]; } vsm;
layout(binding = L_VsmLights,  std430) readonly buffer Lights      { LightSource lights[]; };
#endif

#if (MESH_TYPE!=T_PFX)
mat4 pullMatrix(uint i) {
  i *= 16;
  mat4 ret;
  ret[0][0] = uintBitsToFloat(instanceMem[i+0]);
  ret[0][1] = uintBitsToFloat(instanceMem[i+1]);
  ret[0][2] = uintBitsToFloat(instanceMem[i+2]);
  ret[0][3] = uintBitsToFloat(instanceMem[i+3]);
  ret[1][0] = uintBitsToFloat(instanceMem[i+4]);
  ret[1][1] = uintBitsToFloat(instanceMem[i+5]);
  ret[1][2] = uintBitsToFloat(instanceMem[i+6]);
  ret[1][3] = uintBitsToFloat(instanceMem[i+7]);
  ret[2][0] = uintBitsToFloat(instanceMem[i+8]);
  ret[2][1] = uintBitsToFloat(instanceMem[i+9]);
  ret[2][2] = uintBitsToFloat(instanceMem[i+10]);
  ret[2][3] = uintBitsToFloat(instanceMem[i+11]);
  ret[3][0] = uintBitsToFloat(instanceMem[i+12]);
  ret[3][1] = uintBitsToFloat(instanceMem[i+13]);
  ret[3][2] = uintBitsToFloat(instanceMem[i+14]);
  ret[3][3] = uintBitsToFloat(instanceMem[i+15]);
  return ret;
  }

Instance pullInstance(uint i) {
  i *= 16;
  Instance ret;
  ret.mat[0][0] = uintBitsToFloat(instanceMem[i+0]);
  ret.mat[0][1] = uintBitsToFloat(instanceMem[i+1]);
  ret.mat[0][2] = uintBitsToFloat(instanceMem[i+2]);
  ret.mat[1][0] = uintBitsToFloat(instanceMem[i+3]);
  ret.mat[1][1] = uintBitsToFloat(instanceMem[i+4]);
  ret.mat[1][2] = uintBitsToFloat(instanceMem[i+5]);
  ret.mat[2][0] = uintBitsToFloat(instanceMem[i+6]);
  ret.mat[2][1] = uintBitsToFloat(instanceMem[i+7]);
  ret.mat[2][2] = uintBitsToFloat(instanceMem[i+8]);
  ret.mat[3][0] = uintBitsToFloat(instanceMem[i+9]);
  ret.mat[3][1] = uintBitsToFloat(instanceMem[i+10]);
  ret.mat[3][2] = uintBitsToFloat(instanceMem[i+11]);
  ret.fatness   = uintBitsToFloat(instanceMem[i+12]);
  ret.animPtr   = instanceMem[i+13];
  ret.deformPtr = instanceMem[i+14];
  ret.deformCount = instanceMem[i+15];
  return ret;
  }

uint canopyNormalTag(uint instanceId) {
  return instanceMem[instanceId*16u+13u] & CanopyVertexNormal;
  }

MorphDesc pullMorphDesc(uint i) {
  i *= 4;
  MorphDesc ret;
  ret.indexOffset         = instanceMem[i+0];
  ret.sample0             = instanceMem[i+1];
  ret.sample1             = instanceMem[i+2];
  ret.alpha16_intensity16 = instanceMem[i+3];
  return ret;
  }

#if defined(MAT_MOTION) && defined(LVL_OBJECT)
// the same records of the previous frame, always at the current pointers (InstanceStorage keeps a moved or new range
// equal to the current one, see the note's rule)
mat4 pullMatrixPrev(uint i) {
  i *= 16;
  mat4 ret;
  for(uint c=0; c<4; ++c)
    ret[c] = vec4(uintBitsToFloat(instanceMemPrev[i+c*4+0]), uintBitsToFloat(instanceMemPrev[i+c*4+1]),
                  uintBitsToFloat(instanceMemPrev[i+c*4+2]), uintBitsToFloat(instanceMemPrev[i+c*4+3]));
  return ret;
  }

mat4x3 pullInstanceMatPrev(uint i) {
  i *= 16;
  mat4x3 ret;
  for(uint c=0; c<4; ++c)
    ret[c] = vec3(uintBitsToFloat(instanceMemPrev[i+c*3+0]), uintBitsToFloat(instanceMemPrev[i+c*3+1]),
                  uintBitsToFloat(instanceMemPrev[i+c*3+2]));
  return ret;
  }

MorphDesc pullMorphDescPrev(uint i) {
  i *= 4;
  MorphDesc ret;
  ret.indexOffset         = instanceMemPrev[i+0];
  ret.sample0             = instanceMemPrev[i+1];
  ret.sample1             = instanceMemPrev[i+2];
  ret.alpha16_intensity16 = instanceMemPrev[i+3];
  return ret;
  }
#endif

vec3 pullPosition(uint instanceId) {
#if defined(LVL_OBJECT)
  return pullInstance(instanceId).mat[3];
#else
  return vec3(0);
#endif
  }
#endif

#endif
