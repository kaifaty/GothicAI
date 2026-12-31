#ifndef SCENE_GLSL
#define SCENE_GLSL

// std140, because uniform buffer
// the houses the scene block carries (HouseLights::MaxHouses, common/graphics/houselights.h)
const int HOUSE_MAX = 32;
const int WET_ZONE_MAX = 16;
// nearby hero & NPC capsules for interactive bush bending (FoliageActors::MaxActors, common/graphics/foliageactors.h)
const int FOLIAGE_ACTORS_MAX = 12;

struct SceneDesc {
  mat4  viewProject;
  mat4  viewProjectInv;
  mat4  viewShadow[2];
  mat4  viewProjectLwcInv;
  mat4  viewShadowLwc[2];
  mat4  viewVirtualShadow;
  mat4  viewVirtualShadowLwc;
  mat4  viewProject2VirtualShadow;
  vec4  vsmDdx, vsmDdy;
  mat4  view;
  mat4  project;
  mat4  projectInv;
  vec3  sunDir;
  float waveAnim;
  vec3  ambient;
  float exposure;
  vec3  sunColor;
  float GSunIntensity;
  vec4  frustrum[6];
  vec3  clipInfo;
  uint  tickCount32;
  vec3  camPos;
  float isNight;
  vec2  screenResInv;
  vec2  closeupShadowSlice;
  vec3  pfxLeft;
  uint  underWater;
  vec3  pfxTop;
  float luminanceMed; // for debugging
  vec3  pfxDepth;
  float plPosY;
  ivec2 hiZTileSize;
  ivec2 screenRes;
  vec4  cloudsDir;
  float probeLodScale; // the lod of the GI probes by the distance to the camera: probeGridLod (probe_common.glsl)
  uint  fogQuality; // 0 - none, 1 - fog LUT, 2 - separate single and multi-scattering LUTs
  float mipBias;     // TAA: material textures of the main view a little sharper (0 without TAA and in shadows)
  float mipGradScale; // exp2(mipBias), for textureGrad
  uint  taaFrame;  // TAA: the frame number (hashed alpha in main.frag, the lamp taps in light.frag); 0 without TAA
  uint  taaActive; // 1 for stochastic lamp sampling with temporal AA
  uint  motionVectors; // motion vectors of objects into the G-buffer (main view only), 0 elsewhere
  float reactiveLrefInv; // TAA reactive mask: 1/Lref, the added light on screen of a fully reactive additive pixel
  mat4  reprojectClip;   // this frame's clip -> the previous camera's, for a point that stood still (Taa::reprojection)
  mat4  viewProjectPrev; // the previous camera with this frame's jitter: only on vec4(d,0)
  float vsmLampNear;     // cm: a lamp's fixture this close to its light casts no shadow ([INTERNAL] vsmLampNearCm)
  uint  vsmLampSides;    // VSM lamps: a cube face keeps the far side (1), both of the world mesh (2), of objects too (3)
  uint  vsmStudy;        // bench `vsm study <bits>`: VSM_STUDY_* below (0 in the game)
  uint  viewFlags;       // VF_* below: the occluder pass, TAA, shadow views
                         // Bits 16–24 carry Grass::Part for the cart track (grass/grass_track.glsl).
  float fogSkyVis;       // the sky seen from the camera under GI, 0..1 (fog_sky_vis.comp); 1 without it
  float lampNearKnee;    // a lamp's light never passes this many times its light at the range (light.frag); 0 off
  float dayHour;         // 0..24 of the game's day: the evening of the windows (materials/window_glow.glsl)
  uint  houseCount;      // the houses of `house` below
  // living foliage (materials/foliage_wind.glsl): the world's wind of this frame and of the previous one
  vec4  foliageWind;      // xy: its direction in the world's x and z; z: the lean's pressure; w: 1 when it blows
  vec4  foliagePhase;     // 0..1 of the periods of the two waves and the two flutters
  vec4  foliageWindPrev;
  vec4  foliagePhasePrev;
  vec4  foliageSwing;     // x: 0..1 of the swing's period; y: the swing as a share of the arm; z: the flutter's pressure
  vec4  foliageSwingPrev;
  // the travelling front of the gust (foliageFrontAt, foliage_wind.glsl; common/graphics/foliagefront.h)
  vec4  foliageFront;     // xy: 0..1 of the turns of the wind speed's two terms at z=0; zw: the previous frame's
  vec4  foliageFrontK;    // xy: their turns per cm of z; z: the wind's scale; w: 1 when the front runs
  // a tree's wind fades with the distance (foliageTreeFade, materials/foliage_tree.glsl): x the pixels of the main
  // view a unit of the tangent is, in every view; 0 without the fade
  vec4  foliageFade; // y: Forest59 wind LOD bits, zw: previous gust scale and enable
  // grass (grass/grass_common.glsl): x full density to here, cm; y the blades go into the ground from here; z the
  // ring's radius; w 1 with blades, 0.5 the ground's mark alone, 0 off
  vec4  grassRing;
  // the houses whose windows fade with their lamps (windowHouse, materials/window_glow.glsl): three vectors a house,
  // xyz the box's centre and w the cosine of its yaw; xyz its half size and w the sine; x the bedtime
  vec4  house[3*HOUSE_MAX];
  uint  grassGroundParts; // `grass ground <mask>` of the bench
  uint  viewFlags2;       // VF2_* below (viewFlags bits 16..31 belong to Grass::Part)
  ivec2 vsmPageOrigin;    // VsmSunGrid: mip-0 world-grid page origin for per-mip sun page alignment
  vec4  pomParams;        // x: POM scale multiplier (default 1.0, bench `pom on <scaleMul>`), yzw: reserved
  vec4  cloudParams;      // x: coverage [0..1], y: sigma_t (1/m), z: stormFactor [0..1], w: enabled (1 or 0)
  vec4  cloudWind;        // xy: world-space cloud scroll offset (meters), z: baseHeightM, w: topHeightM
  vec4  grassBender;      // xyz: hero world position (cm), w: parting radius (cm, 0 off)
  vec4  grassBenderPrev;  // previous frame hero position for exact TAA/motion-blur vectors
  vec4  waterfallPlunge[4];    // xyz: active waterfall plunge center (cm), w: plunge radius (cm, 0 = unused)
  vec4  waterfallPlungeDir[4]; // xz: horizontal outward flow dir, y: height scale [0.5..1.5], w: active weight [0..1]
  vec4  envField;              // xy: world clipmap origin XZ (cm), z: 1/extent (1/12800), w: active (0 or 1)
  vec4  worldWind;             // xy: wind dir, z: basePhase, w: active 0|1 (WorldWind::frameParams)
  vec4  worldWindPrev;         // previous frame worldWind for TAA motion vectors
  vec4  riverFlow;             // xy: LOD1 flow field origin XZ (cm), z: 1/9600, w: active (0 or 1)
  vec4  riverSim;              // xy: LOD0 2.5D sim origin XZ (cm), z: 1/3200, w: active (0 or 1)
  vec4  grassBendGrid;         // xy: elastic bend grid origin XZ (cm), z: 1/3200, w: active (0 or 1)
  vec4  grassBendGridPrev;     // previous frame bend grid for TAA motion vectors
  uint  foliageActorCount;
  uint  foliageActorPrevCount;
  uint  foliageActorPad0;
  uint  foliageActorPad1;
  vec4  foliageActors[FOLIAGE_ACTORS_MAX];     // xyz: waist world pos (cm), w: push radius (cm)
  vec4  foliageActorsPrev[FOLIAGE_ACTORS_MAX]; // previous frame's capsules for TAA motion vectors
  uint  wetZoneCount;     // smooth per-pixel rock/shore wetness zones (WetZones, graphics/wetzones.h)
  float overview;  // bench aerial camera, ground to high altitude
  uint  wetZonePad1;
  uint  wetZonePad2;
  vec4  wetZone[2*WET_ZONE_MAX];
  vec4  waterSurface;     // the solver's surface: xy its corner XZ, z its side (cm), w: active (0 or 1)
  vec4  waterRain;        // rain on water (water/water_rain.glsl): x its strength 0..1; zw the shelter map's corner in cells
  uvec4 waterRoof[32];    // the shelter map: a bit a cell, 1 under a roof
  };

// bench `vsm study <bits>`: the shadow test on a mesh's facets (reports/render-features/2026-11-11-facet-shards)
const uint VSM_STUDY_SUN_PIXEL  = 1u; // the sun: the facet's plane over one pixel, as before 2026-11-11 (direct_light.frag)
const uint VSM_STUDY_LAMP_FACET = 2u; // lamps: the facet's plane also where it stands edge-on to the lamp (light.frag)
const uint VSM_STUDY_CLASS      = 4u; // facets by their cosine to the light and the shadow's answer, as colours
const uint VSM_STUDY_SUN_DIFF   = 8u; // the sun: where the plane over a texel's footprint changes the shadow, as colours
const uint VSM_STUDY_NO_CONTACT = 32u; // lamps: without the screen ray of lamp_contact.glsl, as before 2026-11-15 (light.frag)
const uint VSM_STUDY_LAMP_FAR   = 16u; // lamps: the first search without the point's own texels, as before 2026-11-14 (light.frag)

// Match the background below the finite landscape to deep water at altitude.
const vec3 OverviewSea = vec3(0.00055,0.0045,0.009);

struct LightSource {
  vec3  pos;
  float range;
  vec3  color;
  float cookie; // 0: none; else the light mask's slot (integer part) and the light's yaw in turns (fraction)
  float sourceSize;  // cm: the flame's size, which sets the soft edge of its shadow (VSM, light.frag)
  float nearLimit;   // the lamp's own limit of the light near it in place of scene.lampNearKnee; 0: the common one
  float volScale;    // volumetric fog weight (0 skips static 2002 ambient-fill lights, 1 real fire/lamp/magic)
  float volOffsetY;  // cm Y-shift from light.pos to the visual flame (e.g. +85 cm on base FIRETREE_LAMP)
  float shadowRange; // stable maxRange for VSM shadow projection so range_animation_scale keeps VSM faces 100% cached
  float pad0, pad1, pad2;
  };

struct MorphDesc {
  uint  indexOffset;
  uint  sample0;
  uint  sample1;
  uint  alpha16_intensity16;
  };

struct Instance {
  mat4x3 mat;
  float  fatness;
  uint   animPtr;
  uint   deformPtr;
  uint   deformCount;
  };

// GPU static world wind (VisualObjects::packGpuWind): rides in Instance::deformPtr when deformCount==0.
// Bit 31 belongs to BoughBandTag (tree_bough_dissolve.glsl); bit 30 tags GPU static wind,
// bits 0..23 hold magnitude / 0.1 (exact 24-bit float32 precision).
const uint GpuWindTag   = 0x40000000u;
const uint GpuWindMask  = 0xC0000000u;
const uint GpuWindValue = 0x00FFFFFFu;

#include "materials/foliage_wind.glsl"

// SceneDesc precedes the per-stage uniform binding.
#define treeWindLodFlags() uint(scene.foliageFade.y)
#define applyWorldWind(m,p,n,w) applyInstanceWind(m,p,n,w,treeWindLodFlags(),scene.foliageFront.xy,scene.foliageFrontK,scene.foliageWind)
#define applyPreviousWorldWind(m,p,n,w) applyInstanceWind(m,p,n,w,treeWindLodFlags(),scene.foliageFront.zw,vec4(scene.foliageFrontK.xy,scene.foliageFade.zw),scene.foliageWindPrev)

void applyInstanceWind(inout mat4x3 mat, uint deformPtr, uint deformCount, vec4 w,
                       uint lod, vec2 phase, vec4 front, vec4 wind) {
  if(deformCount==0u && (deformPtr & GpuWindMask)==GpuWindTag && w.w>0.5) {
    const float magnitude = float(deformPtr & GpuWindValue) * (0.1 / float(GpuWindValue));
    if((lod & 1u)!=0u && (deformPtr & (1u<<24u))!=0u) {
      // The rig and its distant proxy sample the same front. Keep the
      // original shear bound and leave the local ground plane fixed.
      const float pressure = foliageFrontAt(mat[3].z,phase,front,wind,vec4(0.0)).x;
      const float lean = magnitude*clamp(pressure,0.0,1.0)*wind.w;
      mat[1].xz += wind.xy*lean;
      return;
      }
    const float shift     = mat[3][0]*w.x + mat[3][2]*w.y;
    const float amount    = magnitude * cos(w.z + shift*0.0001);
    mat[1][0] += w.x * amount;
    mat[1][2] += w.y * amount;
    }
  }

// Levels 1..128 are reserved for the LOD diagnostic. A higher low byte
// identifies a complementary pair of voxel masks, leaving the pose intact.
uint crownVisibilityWord(uint flags, uint level, uint pose) {
  const uint mask = (flags>>16u)&127u;
  return (pose<<8u) | (mask!=0u ? 128u+mask : (level&255u));
  }

struct IndirectCmd {
  uint  vertexCount;
  uint  instanceCount;
  uint  firstVertex;
  uint  firstInstance;
  uint  writeOffset;
  };

struct Cluster {
  vec4  sphere;
  uint  bucketId;
  uint  commandId;
  uint  firstMeshlet;
  int   meshletCount;
  uint  instanceId;
  uint  pad0;
  uint  pad1;
  uint  pad2;
  };

struct ShadowCluster {
  uint  firstMeshlet;
  int   meshletCount;
  uint  commandId;
  uint  padding;
  };

Cluster applyShadowCluster(Cluster cluster, ShadowCluster sc) {
  if(sc.meshletCount>0) {
    cluster.firstMeshlet = sc.firstMeshlet;
    cluster.meshletCount = sc.meshletCount;
    cluster.commandId    = sc.commandId & 0xFFFFu;
    }
  return cluster;
  }

const uint VF_HIZ = 0x1; // the occluder pass (V_HiZ): it draws into the main view's depth ahead of the G-buffer
const uint VF_TAA = 0x2; // TAA resolves the frame (also with MetalFX temporal)
const uint VF_SHADOW = 0x8; // a shadow view: the sun's cascades and the virtual shadow map
const uint VF_LAMP_CONTACT = 0x10; // lamps darken what their shadow map is too coarse for by a screen ray (lighting/lamp_contact.glsl)
const uint VF_CONTACT_AO = 0x20; // the light of the GI probes takes the short occlusion of ssao.comp (lighting/rt/probe_ambient.frag)
const uint VF_GRASS_CONTACT = 0x40; // blades shade the ground and each other by the sun's screen ray (grass/grass_contact.glsl)
const uint VF_CROWN_MASK = 0x80; // a crown shows its openness as a colour instead of its albedo (JIVAT_CROWN_LIGHT=mask)
const uint VF_TREE_OCCLUSION_PROBE = 0x200; // a bench-only G-buffer records the winning cluster per pixel
const uint VF_HIZ_PRECISE = 0x400;
const uint VF_HIZ_VERIFY = 0x800;
const uint VF_HIZ_HISTORY_REFERENCE = 0x1000; // the 3a probe reads the unfiltered history payload
const uint VF_SPECULAR_AA = 0x2000; // normal-variance specular AA raises roughness on sub-pixel normal detail (specular_aa.glsl)
const uint VF_PROBE_SPECULAR = 0x4000; // directional L2 GI probe specular for PBR surfaces (probe_ambient.frag)
const uint VF_SURFACE_REFL = 0x8000; // pre-TAA traced PBR surface reflections replace probe_ambient specular by surfaceReflWeight
const uint VF_HIZ_NO_CANOPY = 0x100; // the occluder pass leaves the crowns of trees out, BK_CANOPY (graphics/hizoccluders.h)
const uint VF_HAIR_DEBUG = 0x4; // hair pixels show the strand's direction as a colour instead of light (JIVAT_HAIR_DEBUG=1)

// SceneDesc::viewFlags2 (viewFlags bits 16..31 are owned by Grass::PartViewMask)
const uint VF2_SKIN_SSS        = 0x1;  // human skin subsurface scattering + dual-lobe sebum specular (skin_brdf.glsl, sss_blur.frag)
const uint VF2_PARALLAX        = 0x2;  // height-map Parallax Occlusion Mapping (materials/parallax.glsl, step D4)
const uint VF2_WATER_SHORE     = 0x4;  // shoreline foam, soft edge, underwater caustics & wet shore band (water/water_shore.glsl)
const uint VF2_LANDSCAPE_BLEND = 0x8;  // automatic landscape seam height-blending & world-projected ground (materials/landscape_blend.glsl)
const uint VF2_LANDSCAPE_CLIFF = 0x10; // steep-cliff biplanar world projection, macro variation & x4 Vista anti-tiling
const uint VF2_WATERFALLS      = 0x20; // procedural PBR waterfalls, plunge-pool foam, mist & wet spray zone (water/waterfall.glsl)
const uint VF2_FOLIAGE_AUTO    = 0x40; // world-wide automatic living foliage wind & backlit leaf translucency (foliageauto.h)
const uint VF2_WINDOW_AUTO     = 0x80;  // world-wide automatic glowing night windows (windowauto.h)
const uint VF2_HEARTH_FIRE     = 0x100; // world-wide automatic procedural HDR fire & breathing hearth embers (hearthfire.h)
const uint VF2_RIVER_FLOW        = 0x200; // rivers, mountain streams & progressive 2.5D GPU flow solver (water/river_flow.glsl)
const uint VF2_AQUATIC_FLORA     = 0x400; // modern aquatic & lakeside flora: duckweed, lily pads, blossoms & reeds (aquatic_flora.glsl)
const uint VF2_VSM_SUN_EARLY_OUT = 0x800; // Phase 7.1c: VSM sun same-page fast-path + 5-tap penumbra early-out (vsm_sun_shadow.glsl)

const uint BK_SOLID = 0x1;
const uint BK_SKIN  = 0x2;
const uint BK_MORPH = 0x4;
const uint BK_WATER = 0x8;
const uint BK_NORMAL = 0x10;
const uint BK_ORM    = 0x20;
const uint BK_MATERIAL_MAPS = 0x40;
const uint BK_ANTITILE = 0x80;
const uint BK_ANTITILE_ROTATE = 0x100;
const uint BK_HASHED_ALPHA = 0x200; // our glTF MASK: the alpha test takes a threshold per pixel and TAA frame (main.frag)
const uint BK_HAIR = 0x400; // hair cards: the strand's direction and the hair bit go into the G-buffer (main.frag)
const uint BK_STRAND = 0x800; // strands: the vertex shader makes ribbons of them (strandRibbon, vertex_process.glsl)
const uint BK_EYE = 0x1000; // an eyeball: the lid's shade from the face rig, the eye bit into the G-buffer (main.frag)
const uint BK_PROJECTION = 0x2000; // maps by world position, uvScale: repeats per cm (material_projection.glsl)
const uint BK_FRINGE = 0x4000; // grass over the projection where the mesh's v says (material_projection.glsl)
const uint BK_FOLIAGE = 0x8000; // leaves: the wind moves the vertices (foliage_wind.glsl), the sun shines through (main.frag)
const uint BK_GRASS = 0x10000; // a ground that grows grass: its look under and beyond the blades (grass/grass_ground.glsl)
const uint BK_WINDOW = 0x20000; // the material's glow is a window's, lit of an evening (materials/window_glow.glsl)
const uint BK_GROUND = 0x40000; // a meadow's own two layers by world position (grass/grass_layers.glsl)
const uint BK_VERGE = 0x80000; // the ground beside a meadow: the strip of its layers along their border
const uint BK_TRACK = 0x100000; // a road's own material: two layers by world position, the ribbon's maps (grass/grass_track.glsl)
const uint BK_TWO_SIDED = 0x200000; // an object's mesh drawn from both sides: the shadow pages' mesh shader keeps both (main.vert)
const uint BK_TWO_SIDED_FLIP = 0x400000; // the side away from the winding is lit by the normal turned to the eye (main.frag)
const uint BK_CROWN = 0x800000; // a tree's crown: the openness of the vertex darkens it into the depth (lighting/crown_light.glsl)
const uint BK_CANOPY = 0x1000000; // a tree's or bush's alpha-tested leaves: no occluder under VF_HIZ_NO_CANOPY (graphics/hizoccluders.h)
const uint BK_OWN_MESH = 0x2000000; // coverage capture uses the indexed static replacements
const uint BK_SSS = 0x4000000; // human skin: subsurface scattering bit into G-buffer (common.glsl, GBufSkinBits)
const uint BK_PARALLAX = 0x8000000; // height-map POM enabled for this material (materials/parallax.glsl)
const uint BK_PARALLAX_AO = 0x10000000; // POM reads height from ORM.r (AO) instead of ORM.a (DXT5 height)
const uint BK_WRINKLE = 0x20000000; // dynamic facial wrinkle maps (materials/skin_wrinkle.glsl): reuses fringeTex/Scale/Top0/Top1
const uint BK_WATERFALL = 0x40000000; // falling waterfall curtain (water/waterfall.glsl, mainForward)
const uint BK_WATERFALL_FOAM = 0x80000000; // waterfall plunge-pool collar & rock splash decals (water/waterfall.glsl)

// Bucket::extraFlags (second 32-bit flag word, occupies former landscapePad1 slot -> sizeof(Bucket) unchanged at 176 B)
const uint BK2_AQUATIC_SHIFT = 1u;  // bits 1..3: AquaticFlora::Class (1=Duckweed, 2=LilyPad, 3=LilyFlower, 4=WaterReed, 5=WaterGrass)
const uint BK2_AQUATIC_MASK  = 0xEu;
const uint BK2_DETAIL_NORMAL = 0x10u; // tiled micro-detail normal map (fringeTex, fringeBottom0=scale, fringeBottom1=strength)
const uint BK2_SHEEN         = 0x20u; // Charlie fabric sheen (sheen strength in Bucket::sheen; gbufOrm.a + GBufClothBits)
const uint BK2_DISPLACEMENT     = 0x40u;  // Nanite geometric displacement active (dispScaleCm/dispMaxCm/dispParams/dispFadePacked)
const uint BK2_DISPLACEMENT_AO  = 0x80u;  // displacement height sampled from ORM.r (AO) instead of ORM.a
const uint BK2_DISPLACEMENT_TEX = 0x100u; // displacement height sampled from dedicated textureOrm[fringeTex].r
const uint BK2_ALPHA_TEST       = 0x200u; // masked Material::AlphaTest (VisBuffer ATEST HW queue + GBuf hint bit 2)
const uint BK2_CARPET           = 0x400u; // near volumetric carpet slices under grass (grass_layers.glsl; packed in dispParams)
const uint BK2_NO_SHADOW        = 0x800u; // undergrowth material casts no shadow map geometry (graphics/foliagebush.h)
const uint BK2_BUSH_OPT         = 0x1000u;// undergrowth opts packed in Bucket::dispFadePacked (graphics/foliagebush.h)
const uint BK2_CROWN_RAYS       = 0x2000u;// rays meet this crown at the density of its needles: probe light takes no baked shade on top
const uint BK2_PROJECTED_RELIEF = 0x4000u; // three-plane material, independent of geometry support

// Strands in a shadow view: the first part of the list casts the shadow for all of it (the meshlets are dealt out
// evenly, groommesh.cpp), each strand as wide as that part is small (strandShadowRibbon, vertex_process.glsl).
// count: the meshlets the main view draws now; wider: how much of the list that leaves out (Instance::fatness of
// a strand object: the whole list is count*wider).
const float StrandShadowList = 0.125;
int strandShadowMeshlets(int count, float wider) {
  return min(count, max(1, int(ceil(float(count)*max(wider,1.0)*StrandShadowList))));
  }

struct Bucket {
  vec4  bbox[2];
  ivec2 texAniMapDirPeriod;
  float bboxRadius;
  float waveMaxAmplitude;
  float alphaWeight;
  float envMapping;
  uint  flags;
  float uvScale;
  float antitileCell;
  uint  diffuseFrames;
  uint  frameCount;
  uint  frameDuration;
  float turbidity;
  float turbidityDepth;
  float emissive;
  float reactive; // the TAA reactive weight of the material: 1 with a texture animation, else 0 (graphics plan 1v)
  uint  fringeTex;   // BK_FRINGE: its maps' index in the bindless arrays
  float fringeScale; // its repeats per repeat of the projection
  float fringeTop0, fringeTop1, fringeBottom0, fringeBottom1; // shares of v: solid to the first, tufts to the second
                     // BK_GROUND, BK_VERGE: fringeTex the sward's maps, the earth's the next; fringeScale and
                     // fringeTop0 their repeats per cm; fringeTop1 the far repeat's tile of the sward's
                     // BK_GROUND: fringeBottom0 the repeats per cm of the border's earth, its maps the third; 0 without
                     // BK_TRACK: the crust's, the loose earth's and the ribbon's maps after the verge's two, or
                     // from fringeTex without a verge; fringeBottom0, fringeBottom1 the layers' repeats per cm
  uint  foliage;     // BK_FOLIAGE: 8 bits each of wind, flutter, translucency, anchor (FoliageWind::pack);
                     // BK_GRASS, BK_VERGE: the record's numbers of the grass (Grass::pack);
                     // BK_WINDOW: the window's share and hours (WindowGlow::pack)
  float foliageReach; // the largest arm of its mesh at rest, from the X axis; of a tree, its height; bbox is grown by the travel
                      // BK_TRACK: the record's wander, fade and raggedness (Grass::pack of grasstrack.h)
  uint  meshletSpheres; // where the spheres of its mesh's meshlets start in DrawBuckets::meshletSpheres, meshlet i at
                        // +i; VSM_NO_SPHERES (0xFFFFFFFF) for none (vsm_cull_meshlets.comp)
  uint  treeHiZFirst;   // range of rest boxes for the tree's material and visual GLB (materials/tree_hiz_bounds.glsl)
  uint  treeHiZCount;
  float parallaxScale;  // BK_PARALLAX: normalized UV depth scale (0.015..0.045)
  uint  landscapeMeta;  // packed LandscapeBlend::packMeta (class | matKey<<3 | tileCm<<16), 0 for non-natural surfaces
  uint  emberAuto;      // GBUFFER: HearthFire::EmberStyle; WATER/WATERFALL: WaterParams[] index (waterId)
  uint  extraFlags;     // BK2_* flags in bits 0..15, landscape height field key in 16..31
  float sheen;          // BK2_SHEEN: Charlie fabric sheen strength [0..1]
  float dispScaleCm;    // BK2_DISPLACEMENT: world displacement range in cm (0 = off)
  float dispMaxCm;      // BK2_DISPLACEMENT: max |displacement| in cm for frustum/Hi-Z/VSM bounds inflation
  uint  dispParams;     // BK2_DISPLACEMENT: center16 | (maxSubdiv << 16); BK2_CARPET: Grass::packCarpet
  uint  dispFadePacked; // BK2_DISPLACEMENT: fadeStartCm16 | (fadeEndCm16 << 16); BK2_BUSH_OPT: FoliageBush::packOpt; sizeof(Bucket) == 176
  };

const uint WF_HAS_FLOW   = 1u << 0;
const uint WF_WATERFALL  = 1u << 1;
const uint WF_STREAM     = 1u << 2;
const uint WF_HAS_NORMAL = 1u << 3;
const uint WF_HAS_VAT    = 1u << 4;

// Mirrors WaterMaterial::GpuParams (graphics/watermaterial.h), 80 bytes std430.
struct WaterParams {
  float flowSpeed;
  float flowDistort;
  float detailUvScale;
  float softEdgeCm;

  float waveScale;
  float foamStrength;
  float roughness;
  float indoorSkyVis;

  float absorptionR;
  float absorptionG;
  float absorptionB;
  float absorptionDepthCm;

  float refraction;
  float opacity;
  uint  flags;
  float curlWarp;

  float boilHeightCm;
  float foamScatter;
  float vatScaleCm;
  float vatFps;
  };

#endif
