#pragma once

#include <Tempest/Matrix4x4>
#include <Tempest/StorageImage>
#include <Tempest/UniformBuffer>
#include <Tempest/Vec>
#include <Tempest/ZBuffer>
#include <array>
#include <cmath>

#include "graphics/dynamic/frustrum.h"
#include "rtscene.h"
#include "resourcetypes.h"
#include "graphics/crownlight.h"
#include "graphics/treewindfade.h"
#include "graphics/foliagewind.h"
#include "graphics/foliageactors.h"
#include "graphics/houselights.h"
#include "graphics/wetzones.h"
#include "graphics/waterrain.h"

class Sky;
class WorldView;

class SceneGlobals final {
  public:
    SceneGlobals();
    ~SceneGlobals();

    enum VisCamera : uint8_t {
      V_Shadow0    = 0,
      V_Shadow1    = 1,
      V_ShadowLast = 1,
      V_Main       = 2,
      V_HiZ        = 3,
      V_Vsm        = 4,
      V_Count
      };

    // UboGlobal::viewFlags, as VF_* in scene.glsl
    enum ViewFlag : uint32_t {
      VF_HIZ = 0x1,
      VF_TAA = 0x2,
      VF_HAIR_DEBUG = 0x4,
      VF_SHADOW = 0x8,
      VF_LAMP_CONTACT = 0x10,
      VF_CONTACT_AO = 0x20,
      VF_GRASS_CONTACT = 0x40,
      VF_CROWN_MASK = 0x80,
      VF_HIZ_NO_CANOPY = 0x100,
      VF_TREE_OCCLUSION_PROBE = 0x200,
      VF_HIZ_PRECISE = 0x400,
      VF_HIZ_VERIFY  = 0x800,
      VF_HIZ_HISTORY_REFERENCE = 0x1000,
      VF_SPECULAR_AA = 0x2000,
      VF_PROBE_SPECULAR = 0x4000,
      VF_SURFACE_REFL = 0x8000,
      // Bits 16..31 of viewFlags belong to Grass::PartViewMask (sceneglobals.cpp commitUbo); use ViewFlag2 below.
      };

    // UboGlobal::viewFlags2, as VF2_* in scene.glsl
    enum ViewFlag2 : uint32_t {
      VF2_SKIN_SSS        = 0x1,
      VF2_PARALLAX        = 0x2,
      VF2_WATER_SHORE     = 0x4,
      VF2_LANDSCAPE_BLEND = 0x8,
      VF2_LANDSCAPE_CLIFF = 0x10,
      VF2_WATERFALLS      = 0x20,
      VF2_FOLIAGE_AUTO    = 0x40,
      VF2_WINDOW_AUTO     = 0x80,
      VF2_HEARTH_FIRE     = 0x100,
      VF2_RIVER_FLOW        = 0x200,
      VF2_AQUATIC_FLORA     = 0x400,
      VF2_VSM_SUN_EARLY_OUT = 0x800,
      };

    static bool isShadowView(VisCamera v);

    void setViewProject(const Tempest::Matrix4x4& view, const Tempest::Matrix4x4& proj,
                        float zNear, float zFar,
                        const Tempest::Matrix4x4 *sh);
    void setViewLwc(const Tempest::Matrix4x4& view, const Tempest::Matrix4x4& proj, const Tempest::Matrix4x4 *sh);
    void setViewVsm(const Tempest::Matrix4x4& view, const Tempest::Matrix4x4& viewLwc, Tempest::Point pageOrigin = {}, float depthAnchor = 0.5f);
    // TAA: the sub-pixel shift J of the main projection (J*proj), taken by the next setViewProject/setViewLwc;
    // nullptr leaves the projection as it is
    void setJitter(const Tempest::Matrix4x4* jitter);
    void setSky(const Sky& s);
    void setWorld(const WorldView& wview);
    void setUnderWater(bool w);
    // TAA: the bias of the material textures' mip level in the main view; shadows keep 0
    void setMipBias(float bias);
    void setTaaFrame(bool taa, bool lampTaa, uint32_t frame);
    void setLandscapeMask(bool enabled) { landscapeMask = enabled; }
    bool isLandscapeMask() const { return landscapeMask; }
    void setTreeOcclusionProbe(bool verify) { uboGlobalCpu.viewFlags |= VF_TREE_OCCLUSION_PROBE | (verify ? VF_HIZ_VERIFY : 0u); }
    bool isTreeOcclusionProbe() const { return (uboGlobalCpu.viewFlags & VF_TREE_OCCLUSION_PROBE)!=0; }
    // motion vectors of objects: on/off and the camera's part (identity and this frame's camera on a cut)
    void setMotion(bool enabled, const Tempest::Matrix4x4& reprojectClip, const Tempest::Matrix4x4& viewProjectPrev);
    // the TAA reactive mask (graphics plan 1v): the added light on screen that makes an additive pixel fully reactive
    void setTaaReactiveLref(float lref);
    // VSM lamps: an object nearer than this to a light (cm, along its cube face's axis) is no blocker of it
    void setVsmLampNear(float cm);
    void setLampNearKnee(float knee);
    // the houses whose windows fade with their lamps (graphics/houselights.h), once a world
    void setHouses(const std::vector<HouseLights::House>& houses);
    void setWetZones(const std::vector<WetZones::Zone>& zones);
    // nearby hero & NPC capsules for interactive bush bending (graphics/foliageactors.h)
    void setFoliageActors(const Tempest::Vec4* actors, uint32_t count);
    // VSM lamps: the sides of a surface a cube face keeps: 1 the far one, 2 both for the world mesh, 3 for objects too
    void setVsmLampSides(uint32_t sides);
    // bench `vsm study <bits>`: the shadow test on a mesh's facets, VSM_STUDY_* of scene.glsl (0: the game's)
    void setVsmStudy(uint32_t bits);
    // PBR environment reflections: directional L2 GI probe specular (2a) and pre-TAA traced surface reflections (2b)
    void setReflectionsFlags(bool probeSpecular, bool surfaceRefl);
    // Human skin subsurface scattering + dual-lobe sebum specular (graphics/skinsss.h)
    void setSkinSss(bool enabled);
    // Height-map Parallax Occlusion Mapping (graphics/parallax.h, step D4)
    void setParallax(bool enabled, float scaleMul = 1.f);
    // Water shoreline foam, soft edge, underwater caustics & wet shore band (graphics/watershore.h, Stage 6 / B8)
    void setWaterShore(bool enabled);
    // Landscape seam height-blending & steep-cliff biplanar projection (graphics/landscapeblend.h, step B3)
    void setLandscapeBlend(bool seamEnabled, bool cliffEnabled);
    // World-wide automatic living foliage (wind + backlit leaf translucency, graphics/foliageauto.h)
    void setFoliageAuto(bool enabled);
    // World-wide automatic glowing night windows (graphics/windowauto.h)
    void setWindowAuto(bool enabled);
    // World-wide automatic procedural HDR fire & breathing hearth embers (graphics/hearthfire.h)
    void setHearthFire(bool enabled);
    // Procedural PBR waterfalls, plunge-pool foam, mist & wet spray zone (graphics/waterfalls.h)
    void setWaterfalls(bool enabled,
                       const std::array<Tempest::Vec4, 4>& plunges = {},
                       const std::array<Tempest::Vec4, 4>& plungeDirs = {});
    // Volumetric 3D clouds, ground cloud shadows & storm sky (graphics/volumetricclouds.h, Stage 6 / B8)
    void setClouds(const Tempest::Vec4& params, const Tempest::Vec4& wind);
    // Interactive hero grass parting (graphics/grass/grassauto.h, shader/grass/grass.vert)
    void setGrassBender(const Tempest::Vec3& pos, float radiusCm);
    // Stage 3 ElementalField / EnvField GPU clipmap (graphics/envfield.h, shader/common/env_field.glsl)
    void setEnvField(const Tempest::Vec4& params, const Tempest::Texture2d* tex);
    // The solver's surface (WaterSolver), or nothing.
    void setWaterRain(const WaterRain& rain);
    void setWaterSurface(const Tempest::Vec4& params, const Tempest::StorageImage* surface, const Tempest::StorageImage* flow);
    // Stage 2 Rivers, mountain streams & progressive 2.5D GPU flow solver (graphics/riverflow.h, water/river_flow.glsl)
    void setRiverFlow(bool enabled,
                      const Tempest::Vec4& flowParams, const Tempest::Texture2d* flowTex,
                      const Tempest::Vec4& simParams,  const Tempest::StorageImage* simTex);
    // GrassAuto v2 multi-actor elastic bend field (graphics/grass/grassbend.h) & aquatic pond flora (graphics/aquaticflora.h)
    void setGrassBendGrid(const Tempest::Vec4& curGrid,  const Tempest::StorageImage* curTex,
                          const Tempest::Vec4& prevGrid, const Tempest::StorageImage* prevTex);
    void setAquaticFlora(bool enabled);
    void useFullSunFilterForTest() { uboGlobalCpu.viewFlags2 &= ~VF2_VSM_SUN_EARLY_OUT; }

    void setTime(uint64_t time);
    void commitUbo(uint8_t fId);
    void prepareGlobals(Tempest::Encoder<Tempest::CommandBuffer> &cmd, uint8_t frameId);
    Tempest::StorageBuffer treeHistoryReferenceUbo() const;

    void setResolution(uint32_t w, uint32_t h, Tempest::Size output = Tempest::Size());
    // The rows of the frame shown, after any upscale of the main view: set before preFrameUpdate
    void setOutputHeight(int h) { outputH = h; }
    int  outputHeight() const { return outputH; }
    void setHiZ(const Tempest::Texture2d& hiZ);
    void setShadowMap(const Tempest::Texture2d* tex[]);
    void setFog(const Tempest::StorageImage* lut, const Tempest::StorageImage* lutMs);
    void setFogOcclusion(const Tempest::StorageImage* occlusion);
    void setIrradianceLut(const Tempest::StorageImage* lut);

    void setVirtualShadowMap(bool enabled,
                             const Tempest::ZBuffer&       vsmPageData,
                             const Tempest::StorageImage&  pageTbl,
                             const Tempest::StorageImage&  pageHiZ,
                             const Tempest::StorageBuffer& vsmPageList);

    const Tempest::Matrix4x4& viewProject() const;
    const Tempest::Matrix4x4& viewProjectInv() const;
    const Tempest::Matrix4x4& viewShadow(uint8_t view) const;
    const Tempest::Vec3       clipInfo() const;
    // the eye of the main view and the size of the frame it is drawn into (the levels of strands, VisualObjects)
    Tempest::Vec3             camPos()    const { return uboGlobalCpu.camPos;    }
    void setOverview(float weight) { uboGlobalCpu.overview=weight; }
    float                     verticalProjection() const { return std::abs(uboGlobalCpu.project[1][1]); }
    // SceneDesc::foliageFade.x of the frame (commitUbo): the scale of the tree's wind fade, 0 without it
    bool                      motionVectorsEnabled() const { return uboGlobalCpu.motionVectors!=0; }
    float                     foliageFade() const { return uboGlobalCpu.foliageFade.x; }
    Tempest::Vec4             foliageWind() const { return uboGlobalCpu.foliageWind; }
    Tempest::Vec4             foliageWindPrev() const { return uboGlobalCpu.foliageWindPrev; }
    Tempest::Vec4             foliageSwing() const { return uboGlobalCpu.foliageSwing; }
    Tempest::Vec4             foliageSwingPrev() const { return uboGlobalCpu.foliageSwingPrev; }
    Tempest::Vec4             foliageFront() const { return uboGlobalCpu.foliageFront; }
    // SceneDesc::grassRing: the field of grass says where its blades end (GrassField); zero without it
    void                      setGrassRing(const Tempest::Vec4& ring) { uboGlobalCpu.grassRing = ring; }
    // the last frame drew blades: the sun's screen ray over them runs in the next (graphics/grasscontact.h)
    void                      setGrassDrawn(bool drawn) { grassDrawn = drawn; }
    bool                      grassContactActive() const { return (uboGlobalCpu.viewFlags & VF_GRASS_CONTACT)!=0; }
    Tempest::Point            screenRes() const { return uboGlobalCpu.screenRes; }
    const Tempest::Matrix4x4& vsmView() const { return uboGlobalCpu.viewVirtualShadow; }
    Tempest::Point            vsmPageOrigin() const { return uboGlobalCpu.vsmPageOrigin; }
    float                     vsmDepthAnchor() const { return sunDepthAnchor; }

    const Tempest::Matrix4x4  viewProjectLwc() const;
    const Tempest::Matrix4x4  viewProjectLwcInv() const;

    uint64_t                          tickCount = 0;
    Tempest::Vec3                     worldWindVelocity() const {
      return WorldWind::sample(tickCount, windPeriod, zWindEnabled, windScale);
      }
    const Tempest::Texture2d*         shadowMap[2] = {};

    Tempest::Matrix4x4                view, proj;
    Tempest::Matrix4x4                viewLwc;
    Tempest::Vec3                     originLwc;
    float                             znear = 0;

    // Per-frame constants for tree_pose.comp. A paused game clock can still have a moving camera.
    struct TreePoseView {
      Tempest::Vec4 eyeFade = {}; // xyz: main camera, w: wind fade scale
      float focalPx = 0.f;
      float sunScale = 0.f;       // mip-zero clip units per world cm
      Tempest::Vec4 sunX = {}, sunY = {};
      } treeView, treeViewPrev;
    Tempest::Vec4                     treeFrontKPrev = {};

    const Tempest::Texture2d*         sceneColor;
    const Tempest::Texture2d*         sceneDepth;
    const Tempest::Texture2d*         sceneHaze; // the frame before the haze pass
    const Tempest::Texture2d*         zbuffer;

    const Tempest::Texture2d*         gbufDiffuse;
    const Tempest::Texture2d*         gbufNormals;

    const Tempest::Texture2d*         hiZ;

    const Tempest::StorageImage*      fogLut;
    const Tempest::StorageImage*      fogLutMs;
    // the sun's bits along the ray of the volumetric fog (R32UI, fog3d.comp), read by the fog of translucent under GI
    const Tempest::StorageImage*      fogOcclusion;
    const Tempest::StorageImage*      irradianceLut;
    // 1024x1024 GPU-generated curl-advected fluid filament & lacy spider-web foam maps (waterfall_tex_gen.comp)
    const Tempest::StorageImage*      waterfallFluid = nullptr;
    const Tempest::StorageImage*      waterfallFoam  = nullptr;
    // 128x128 RGBA8 ElementalField clipmap (fireHeat, burn, frost, updraft; graphics/envfield.h)
    const Tempest::Texture2d*         envFieldTex    = nullptr;
    // Stage 2 RiverFlow LOD 1 (128x128 RGBA8) & LOD 0 (256x256 RGBA16F) maps (graphics/riverflow.h)
    const Tempest::Texture2d*         riverFlowTex   = nullptr;
    const Tempest::StorageImage*      riverSimTex    = nullptr;
    const Tempest::StorageImage*      waterSurfaceTex = nullptr; // setWaterSurface
    const Tempest::StorageImage*      waterFlowTex    = nullptr;
    const Tempest::StorageBuffer*     farRiver        = nullptr; // FarRiver::buffer, every frame
    Tempest::StorageBuffer            waterOptics;               // WaterOptics::bake
    const Tempest::StorageImage*      waterFoamTex    = nullptr; // Renderer, once the solver has moved it
    // GrassAuto v2 multi-actor elastic bend ping-pong images (256x256 RGBA16F, graphics/grass/grassbend.h)
    const Tempest::StorageImage*      grassBendTex     = nullptr;
    const Tempest::StorageImage*      grassBendPrevTex = nullptr;

    const Tempest::StorageBuffer*     lights        = nullptr;
    // the meadows' borders with a verge (GrassField, shader/grass/grass_border.glsl); without a field the buffer
    // that says there is none
    const Tempest::StorageBuffer*     grassBorder   = nullptr;
    Tempest::StorageBuffer            grassBorderNone;
    // natural landscape material seam 3D spatial grid (LandscapeSeamField, shader/materials/landscape_blend.glsl)
    const Tempest::StorageBuffer*     landscapeSeams = nullptr;
    Tempest::StorageBuffer            landscapeSeamsNone;
    const Tempest::StorageBuffer*     plungeWaves = nullptr;

    const Tempest::Texture2d*         vsmPageData   = nullptr;
    const Tempest::StorageImage*      vsmPageTbl    = nullptr;
    const Tempest::StorageImage*      vsmPageHiZ    = nullptr;
    const Tempest::StorageBuffer*     vsmPageList   = nullptr;
    bool                              vsmEnabled    = false;
    Tempest::StorageImage             vsmDbg;

    struct UboGlobal final {
      Tempest::Matrix4x4              viewProject;
      Tempest::Matrix4x4              viewProjectInv;
      Tempest::Matrix4x4              viewShadow[ResourceTypes::ShadowLayers];
      Tempest::Matrix4x4              viewProjectLwcInv;
      Tempest::Matrix4x4              viewShadowLwc[ResourceTypes::ShadowLayers];
      Tempest::Matrix4x4              viewVirtualShadow;
      Tempest::Matrix4x4              viewVirtualShadowLwc;
      Tempest::Matrix4x4              viewProject2VirtualShadow;
      Tempest::Vec4                   vsmDdx, vsmDdy;
      Tempest::Matrix4x4              view, project, projectInv;
      Tempest::Vec3                   sunDir        = {0,0,1};
      float                           waveAnim      = 0;
      Tempest::Vec3                   lightAmb      = {1,1,1};
      float                           exposure      = 1;
      Tempest::Vec3                   lightCl       = {0,0,0};
      float                           GSunIntensity = 0;
      Tempest::Vec4                   frustrum[6];
      Tempest::Vec3                   clipInfo;
      uint32_t                        tickCount32 = 0;
      Tempest::Vec3                   camPos;
      float                           isNight = 0;
      Tempest::Vec2                   screenResInv;
      Tempest::Vec2                   closeupShadowSlice;

      Tempest::Vec3                   pfxLeft  = {};
      uint32_t                        underWater = 0;
      Tempest::Vec3                   pfxTop   = {};
      float                           luminanceMed = 0;
      Tempest::Vec3                   pfxDepth = {};
      float                           plPosY = {};
      Tempest::Point                  hiZTileSize = {};
      Tempest::Point                  screenRes = {};
      Tempest::Vec2                   cloudsDir[2] = {};

      float                           probeLodScale = 0.002f; // 1/cm: probeGridLod in probe_common.glsl
      uint32_t                        fogQuality = 0;
      float                           mipBias      = 0; // TAA: the main view only (commitUbo), 0 in shadows
      float                           mipGradScale = 1; // exp2(mipBias)
      uint32_t                        taaFrame     = 0; // TAA: the frame number (Renderer::prepareTaa), 0 without TAA
      uint32_t                        taaActive    = 0; // the lamp taps turn by taaFrame (light.frag)
      // motion vectors of objects (graphics plan 1b): the main view only (commitUbo), 0 in the other views.
      // Both matrices carry this frame's jitter, so the residual has none (Taa::motionResidual)
      uint32_t                        motionVectors = 0;
      float                           reactiveLrefInv = 4.f; // TAA reactive mask: 1/Lref of added light (main.frag)
      Tempest::Matrix4x4              reprojectClip   = Tempest::Matrix4x4::mkIdentity(); // Taa::reprojection
      Tempest::Matrix4x4              viewProjectPrev = Tempest::Matrix4x4::mkIdentity(); // Taa::viewProjectPrev
      float                           vsmLampNear     = 30.f; // cm: VSM lamps, the fixture plane (main.vert)
      uint32_t                        vsmLampSides    = 3;    // VSM lamps: the sides a cube face keeps (main.vert)
      uint32_t                        vsmStudy        = 0;    // bench `vsm study`: VSM_STUDY_* of scene.glsl
      uint32_t                        viewFlags       = 0; // VF_* of scene.glsl: VF_HIZ in V_HiZ only (commitUbo), VF_TAA
      float                           fogSkyVis       = 1; // the sky seen from the camera under GI (fog_sky_vis.comp)
      float                           lampNearKnee    = 0; // lamps: the limit of the light near a lamp (light.frag), 0 off
      float                           dayHour         = 12; // 0..24 of the game's day: the windows' evening (windowglow.h)
      uint32_t                        houseCount      = 0; // the houses of `house` below (graphics/houselights.h)
      // living foliage (graphics/foliagewind.h): the world's wind of this frame and of the previous one (setTime)
      Tempest::Vec4                   foliageWind;
      Tempest::Vec4                   foliagePhase;
      Tempest::Vec4                   foliageWindPrev;
      Tempest::Vec4                   foliagePhasePrev;
      Tempest::Vec4                   foliageSwing;
      Tempest::Vec4                   foliageSwingPrev;
      // the travelling front of the gust (graphics/foliagefront.h) and the grass ring (graphics/grass/grassparams.h)
      Tempest::Vec4                   foliageFront;
      Tempest::Vec4                   foliageFrontK;
      Tempest::Vec4                   foliageFade; // x: FoliageTree::fadeScale of the main view (commitUbo), 0 off
      Tempest::Vec4                   grassRing;
      // the houses whose windows fade with their lamps (HouseLights::pack): three vectors a house
      Tempest::Vec4                   house[3*HouseLights::MaxHouses];
      alignas(16) uint32_t            grassGroundParts = 0;
      uint32_t                        viewFlags2       = VF2_VSM_SUN_EARLY_OUT; // VF2_* of scene.glsl (shares padding slot before vsmPageOrigin)
      Tempest::Point                  vsmPageOrigin    = {}; // mip-0 world-grid page origin (VsmSunGrid)
      Tempest::Vec4                   pomParams        = {1.f, 0.f, 0.f, 0.f}; // x: POM scale multiplier
      Tempest::Vec4                   cloudParams      = {0.46f, 0.048f, 0.f, 0.f}; // x: coverage, y: sigma_t, z: storm, w: enabled
      Tempest::Vec4                   cloudWind        = {0.f, 0.f, 1400.f, 3800.f}; // xy: wind offset (m), z: baseH, w: topH
      Tempest::Vec4                   grassBender      = {0.f, 0.f, 0.f, 0.f}; // xyz: hero pos cm, w: bend radius cm (0 off)
      Tempest::Vec4                   grassBenderPrev  = {0.f, 0.f, 0.f, 0.f}; // previous frame for motion vectors
      Tempest::Vec4                   waterfallPlunge[4]    = {}; // xyz: plunge center (cm), w: radius (cm, 0 = unused)
      Tempest::Vec4                   waterfallPlungeDir[4] = {}; // xz: outward dir, y: height scale, w: active weight
      Tempest::Vec4                   envField              = {}; // xy: clipmap origin XZ (cm), z: 1/extent, w: active 0|1
      Tempest::Vec4                   worldWind             = {}; // xy: wind dir, z: basePhase, w: active 0|1 (WorldWind::frameParams)
      Tempest::Vec4                   worldWindPrev         = {}; // previous frame for TAA motion vectors
      Tempest::Vec4                   riverFlow             = {}; // xy: LOD1 origin XZ (cm), z: 1/9600, w: active 0|1
      Tempest::Vec4                   riverSim              = {}; // xy: LOD0 origin XZ (cm), z: 1/3200, w: active 0|1
      Tempest::Vec4                   grassBendGrid         = {}; // xy: bend origin XZ (cm), z: 1/3200, w: active 0|1
      Tempest::Vec4                   grassBendGridPrev     = {}; // previous frame grid for TAA motion vectors
      alignas(16) uint32_t            foliageActorCount     = 0;
      uint32_t                        foliageActorPrevCount = 0;
      uint32_t                        foliageActorPad0      = 0;
      uint32_t                        foliageActorPad1      = 0;
      Tempest::Vec4                   foliageActors[FoliageActors::MaxActors];
      Tempest::Vec4                   foliageActorsPrev[FoliageActors::MaxActors];
      alignas(16) uint32_t            wetZoneCount          = 0;
      float                           overview              = 0.f;
      uint32_t                        wetZonePad[2]         = {};
      Tempest::Vec4                   wetZone[2*WetZones::MaxZones];
      Tempest::Vec4                   waterSurface          = {}; // the solver's: xy: corner XZ, z: side (cm), w: active 0|1
      Tempest::Vec4                   waterRain             = {}; // x: strength 0..1, zw: the shelter map's corner in cells
      WaterRain::Words                waterRoof             = {};
      };

    Tempest::UniformBuffer<UboGlobal> uboGlobalPf[ResourceTypes::MaxFramesInFlight][V_Count];
    Tempest::StorageBuffer            uboGlobal[V_Count];

    Frustrum                          frustrum[V_Count];

    bool                              zWindEnabled = false;
    bool                              grassDrawn   = false; // setGrassDrawn
    int                               outputH      = 0;     // setOutputHeight
    bool                              grassBenderValid = false;
    bool                              landscapeMask = false;
    bool                              legacyWind = true;
    float                             windScale = 1.f;
    uint64_t                          windPeriod = 6000;
    uint64_t                          foliageTick = uint64_t(-1); // the tick of the last setTime (the previous frame's wind)

    RtScene                           rtScene;

  private:
    UboGlobal                         uboGlobalCpu;
    float                             sunDepthAnchor = 0.5f; // VsmSunGrid::View::depthAnchor
    std::array<Tempest::Vec4,FoliageActors::MaxActors> stagedFoliageActors = {};
    uint32_t                          stagedFoliageActorCount = 0;
    Tempest::Matrix4x4                jitter;
    bool                              jitterEnabled = false;

    UboGlobal                         makeViewUbo(VisCamera v) const;
    Tempest::Matrix4x4                jittered(const Tempest::Matrix4x4& proj) const;
  };
