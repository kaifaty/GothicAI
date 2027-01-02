#pragma once

#include <Tempest/RenderPipeline>
#include <Tempest/Shader>
#include <Tempest/Device>
#include <atomic>
#include <future>
#include <list>
#include <mutex>

#include "graphics/drawcommands.h"
#include "engineconstants.h"
#include "material.h"

class Shaders {
  public:
    Shaders();
    ~Shaders();

    void waitCompiler();

    struct Warmup {
      Tempest::TextureFormat hdr, depth;
      const Tempest::RenderPipeline* sun;
      const Tempest::RenderPipeline* ambient;
      const Tempest::RenderPipeline* lamps;
      };
    void startWarmup(Warmup targets);

    enum PipelineType: uint8_t {
      T_Depth,
      T_Shadow,
      T_Vsm,
      T_Main,
      T_HistoryGBuffer,
      T_HistoryDepth,
      T_HistoryDepthVerify,
      };

    struct Options {
      bool     doBindless        = false;
      bool     doRtScene         = false;
      bool     doRayQuery        = false;
      bool     doMeshShading     = false;
      bool     doVirtualShadow   = false;
      bool     voxelStats        = false;
      bool     doFogGrid         = false;
      bool     doMaterialMaps    = false;
      };

    static Shaders& inst(bool waitCompiler = true);
    static const Options& options();

    static bool isVsmSupported();
    static bool isLightsTreeSupported();
    static bool isGi1Supported();
    static bool isGi2Supported();
    static bool isHiZHistorySupported();

    Tempest::RenderPipeline  lights, lightsRq, lightsVsm;
    Tempest::RenderPipeline  lightsVsmHard;       // [INTERNAL] vsmLampSoft=0: lamp shadows in one gather, no PCSS
    Tempest::RenderPipeline  lightsVsmStochastic; // [INTERNAL] vsmLampSoft=2 / JIVAT_VSM_LAMP_STOCHASTIC=1: MegaLights 2-4 gather soft
    Tempest::RenderPipeline  lightsVsmProbe;      // JIVAT_VSM_LAMP and JIVAT_VSM_STATS: lamp filter study
    Tempest::RenderPipeline  directLight,  directLightSh, directLightRq;
    Tempest::RenderPipeline  ambientLight, ambientLightSsao, ambientLightSurf;
    // ORM-enabled lighting pipelines used when rain wetness creates a transient wet.orm on vanilla/HD textures (!doMaterialMaps).
    Tempest::RenderPipeline  directLightWet, directLightShWet, directLightRqWet, vsmDirectLightWet;
    Tempest::RenderPipeline  lightsWet, lightsRqWet, lightsVsmWet, lightsVsmHardWet, lightsVsmStochasticWet;
    Tempest::RenderPipeline  ambientLightWet, ambientLightSsaoWet, probeAmbientWet;
    Tempest::ComputePipeline probeAmbientHalf, probeAmbientHalfWet;
    Tempest::RenderPipeline  probeAmbientApply, probeAmbientApplyWet;
    // Deferred rain wetness & puddle G-buffer pass (Stage 3)
    Tempest::RenderPipeline  wetSurface, wetSurfaceRT;
    // Volumetric point lights in fog (Stage 2 / item 1)
    Tempest::RenderPipeline  lightVol, lightVolVsm, lightVolRt, lightVolApply, lightGridApply;
    Tempest::ComputePipeline lightGrid;

    Tempest::ComputePipeline copyBuf;
    Tempest::ComputePipeline copyGlobals;
    Tempest::ComputePipeline copyImg;
    Tempest::ComputePipeline patch;
    Tempest::ComputePipeline patchCopy; // InstanceStorage history: cur -> prev by a list in the patch buffer
    Tempest::RenderPipeline  copy, downscale;
    Tempest::RenderPipeline  stash;
    Tempest::RenderPipeline  bink;

    Tempest::ComputePipeline ssao, ssaoBlur, ssaoDepth, ssaoCache;

    Tempest::ComputePipeline irradiance;

    // Scalable and Production Ready Sky and Atmosphere
    Tempest::RenderPipeline  skyTransmittance, skyMultiScattering;
    Tempest::RenderPipeline  skyViewLut, skyViewCldLut, sky, skySep;
    Tempest::RenderPipeline  fog;
    Tempest::RenderPipeline  fog3dHQ;
    Tempest::RenderPipeline  fog3dHQSky;     // fog3dHQ with the sky seen from the camera (FOG_SKY_VIS), under GI
    Tempest::ComputePipeline fogSkyVis;      // fog_sky_vis.comp: the sky seen from the camera, with ray query

    // Blood on the GBuffer (physics stage 8, step 4c): albedo RGB, and roughness with material maps
    Tempest::RenderPipeline  bloodDecal, bloodDecalAlbedo; // with and without the ORM target
    // Projected PBR world decals (world detail plan step D5): DBuffer box pass + G-buffer composite
    Tempest::RenderPipeline  worldDecal, worldDecalApply;
    Tempest::RenderPipeline  grass[2], grassCulled[2];      // plain opaque blades (early_fragment_tests), indexed by historyOwner
    Tempest::RenderPipeline  grassFlora[2], grassFloraCulled[2]; // ears & distant flora cards (alpha discard), indexed by historyOwner
    Tempest::RenderPipeline  grassMesh[2], grassMeshCulled[2];   // true 3D volumetric flora meshes (early_fragment_tests), indexed by historyOwner
    Tempest::ComputePipeline grassCull, grassCullFinish;
    Tempest::ComputePipeline grassContactMask;
    Tempest::ComputePipeline grassBend;
    // GRM2 vertex-pulling hair strands & Phase H2 guide physics (reports/render-features/2026-12-01-hair-next-gen)
    Tempest::RenderPipeline  hairStrand[2], hairOitDepth, hairOitAccum[2], hairOitResolve, hairShadow;
    Tempest::ComputePipeline hairSim;
    // GPU compute particle & micro-debris pool (docs/physics-fx-architecture.md, Stage 1)
    Tempest::ComputePipeline gpuPfxInit, gpuPfxPrepare, gpuPfxEmit, gpuPfxSim, gpuPfxFinalize;
    Tempest::RenderPipeline  gpuPfxDrawAdd, gpuPfxDrawAlpha;
    // GPU XPBD compute cloth solver & renderer (docs/physics-fx-architecture.md, Stage 2)
    Tempest::ComputePipeline clothGpuSim;
    Tempest::RenderPipeline  clothGpuDraw[4], clothGpuShadow; // [doMaterialMaps*2 + historyOwner]
    Tempest::RenderPipeline  sun;
    Tempest::ComputePipeline cloudsLut, fogOcclusion, fogOcclusionEmpty;
    Tempest::ComputePipeline cloudShapeGen, cloudDetailGen, cloudWeatherGen, cloudCirrusGen;
    Tempest::RenderPipeline  cloudMarch, cloudResolve;
    Tempest::ComputePipeline fogViewLut3d, fogViewLutSep;
    Tempest::ComputePipeline skyExposure;
    Tempest::ComputePipeline eyeMeter;

    Tempest::RenderPipeline  underwaterT, underwaterS;
    Tempest::ComputePipeline waterfallExpand, waterfallPrefix, waterfallScatter;
    Tempest::ComputePipeline waterfallTexGen, waterfallSim, waterfallSimRt;
    Tempest::ComputePipeline riverSim;
    Tempest::ComputePipeline waterSolverFill, waterSolverVelocity, waterSolverDepth;
    Tempest::ComputePipeline waterFoam, waterSpray, waterLive, waterBodies, waterBodiesCopy, waterFalls, waterFallsCopy;
    Tempest::ComputePipeline waterGroupsClear, waterGroups, waterDrawsClear, waterSurfacePrepare, waterSurfaceTiles;
    Tempest::RenderPipeline  waterSurface, waterFar;
    Tempest::RenderPipeline  waterSolverView;
    Tempest::RenderPipeline  waterfallMist, waterfallParticles, waterfallAccum, waterfallSurface, waterfallDetail, waterfallResolve, waterfallResolveTiles;
    Tempest::RenderPipeline  waterReflection, waterReflectionSSR;
    Tempest::RenderPipeline  waterReflectionRT, waterReflectionRTNoGi;
    Tempest::RenderPipeline  waterReflectionHalf, waterReflectionSSRHalf;
    Tempest::RenderPipeline  waterReflectionRTHalf, waterReflectionRTNoGiHalf;
    Tempest::RenderPipeline  waterReflectionTaa, waterReflectionTaaHalf, waterReflectionDown, waterReflectionApply;
    Tempest::RenderPipeline  surfaceReflectionSSR, surfaceReflectionSSRHalf;
    Tempest::RenderPipeline  surfaceReflectionRT, surfaceReflectionRTNoGi;
    Tempest::RenderPipeline  surfaceReflectionRTHalf, surfaceReflectionRTNoGiHalf;
    Tempest::RenderPipeline  surfaceReflectionTaa, surfaceReflectionApply;

    Tempest::RenderPipeline  tonemapping, tonemappingUpscale;
    Tempest::RenderPipeline  motionView; // debug: gbufMotion as the frame (JIVAT_MOTION_VIEW=1)
    Tempest::RenderPipeline  reactiveView; // debug: the TAA reactive mask as the frame (JIVAT_TAA_REACTIVE_VIEW=1)
    Tempest::RenderPipeline  bloomDownKaris, bloomDown, bloomUp, bloomMix;
    Tempest::RenderPipeline  dofPrefilter, dofDilate, dofBokeh, dofFill, dofComposite;
    Tempest::RenderPipeline  motionBlurVelocity, motionBlurTileMax, motionBlurNeighborMax, motionBlurGather;
    Tempest::RenderPipeline  sssBlur;

    // AA
    Tempest::ComputePipeline cmaa2EdgeColor2x2Presets[uint32_t(AaPreset::PRESETS_COUNT)];
    Tempest::ComputePipeline cmaa2ProcessCandidates;
    Tempest::RenderPipeline  cmaa2DeferredColorApply2x2;
    Tempest::RenderPipeline  taaResolve, taaSharpen;
    // temporal upscale (MetalFX Temporal): camera motion vectors, tonemapping with the bloom in it
    Tempest::RenderPipeline  motionCamera, tonemappingBloom, tonemappingTaa;
    Tempest::RenderPipeline  taauResolve, taauPrepare, taauFoliage;

    // HUD

    // HiZ
    Tempest::ComputePipeline hiZPot, hiZPotVis, hiZMip;
    Tempest::ComputePipeline ssrHzbBuild, ssrHzbMip4;
    Tempest::ComputePipeline hizHistoryPot, hizHistoryPotVis, hizHistoryMip, hizHistoryClassify, hizHistoryCompact, hizHistorySample, hizHistoryVerify;

    // Cluster
    Tempest::ComputePipeline clusterInit, clusterPatch, clusterLodCut;
    Tempest::ComputePipeline clusterPageUpload, clusterPageCull, clusterPageCullHiZ, clusterPageCullHiZ2, clusterPageCullVsm;
    Tempest::ComputePipeline clusterBvhTraverse, clusterBvhTraverseHiZ, clusterBvhTraverseVsm;
    Tempest::ComputePipeline shootEval, shootEvalHiZ, shootEvalHiZ2, shootEvalVsm, shootEvalVsmEmit;
    Tempest::ComputePipeline shootCamera, shootSun, shootSunEmit, shootSunBudget, shootOrder;
    Tempest::ComputePipeline clusterBvhEval, clusterBvhEvalHiZ, clusterBvhEvalHiZ2, clusterBvhEvalVsm, clusterBvhEvalVsmEmit;
    Tempest::ComputePipeline treePose;
    // Visibility Buffer (Nanite Phase 2.1-2.3, 5.4, 6.1)
    Tempest::ComputePipeline visClear, visSwRaster, visSwRaster32Depth, visSwRaster32Id, visHiZRetest, visPyramid, visPyramidUpper, visVoxelFine, visVoxelFineBricks, visVoxelLarge, visVoxelTiles, visVoxelSlices;
    Tempest::ComputePipeline visSwRasterAt, visSwRasterAt32Depth, visSwRasterAt32Id;
    Tempest::ComputePipeline visVoxelRaster, visVoxelRaster32Depth, visVoxelRaster32Id;
    Tempest::ComputePipeline visDispSplit, visDispSwRaster, visDispSwRaster32Depth, visDispSwRaster32Id;
    Tempest::ComputePipeline visTileClassify;
    Tempest::ComputePipeline visSkinPrepare, visSkinDeform, visSkinSw, visSkinSw32Depth, visSkinSw32Id;
    Tempest::RenderPipeline  visHwRaster, visHwRasterMesh, visHwRasterTwoSided, visHwRasterMeshTwoSided;
    Tempest::RenderPipeline  visHwRasterAt, visHwRasterAtMesh, visHwRasterAtTwoSided, visHwRasterAtMeshTwoSided;
    Tempest::RenderPipeline  visSkinHw, visSkinHwMesh;
    Tempest::RenderPipeline  visDispHwRaster, visDispHwRasterMesh, visDispHwRasterMeshMp4;
    Tempest::RenderPipeline  visResolve, visResolveHist, visResolveSkinned, visResolveSkinnedHist;
    Tempest::RenderPipeline  visResolveTileLight, visResolveTileHeavy, visResolveTileFoliage, visResolveTileLandscape, visResolveTileSurface, visResolveTileRelief, visResolveTileSkinned;
    Tempest::RenderPipeline  visResolveTileLightHist, visResolveTileHeavyHist, visResolveTileFoliageHist, visResolveTileLandscapeHist, visResolveTileSurfaceHist, visResolveTileReliefHist, visResolveTileSkinnedHist;
    Tempest::ComputePipeline visibilityPassSh, visibilityPassHiZ, visibilityPassHiZCr;
    Tempest::ComputePipeline visibilityPassShOrd, visibilityPassHiZOrd, visibilityPassHiZCrOrd;
    Tempest::ComputePipeline visibilityPassHiZProbe, visibilityPassHiZProbeOrd;
    Tempest::ComputePipeline visibilityPassHistory, visibilityPassHistoryOrd;
    Tempest::ComputePipeline visibilityStats; // the frame profile's counters of the main view (DrawCommands::visibilityStats)

    // RT/RQ
    Tempest::RenderPipeline  rtDbg;
    Tempest::RenderPipeline  rtPathtrace;
    Tempest::RenderPipeline  hashDbg;

    // GI
    Tempest::RenderPipeline  probeDbg, probeHitDbg;
    Tempest::ComputePipeline probeInit, probeClear, probeClearHash, probeMakeHash;
    Tempest::ComputePipeline probeVote, probePrune, probeAlocation, probeHitAlloc, probeClearVotes;
    Tempest::ComputePipeline probeTrace, probeRelight, probeRelightNew, probeLighting, probeStats;
    Tempest::ComputePipeline probeMakeHashOrdered, probeRelightOrdered, probeRelightNewOrdered, probeLightingOrdered, probeOrderRequests;
    void prepareOrderedProbes();
    Tempest::RenderPipeline  probeAmbient;

    // GI-Surf
    Tempest::RenderPipeline  surfDbg;
    Tempest::ComputePipeline surfBinClear, surfBinPass, surfBinAlloc, surfBinSort;

    Tempest::ComputePipeline surfAlloc, surfApply, surfFList;
    Tempest::ComputePipeline surfUpdate, surfCulling, surfDecimate, surfCompact;

    Tempest::ComputePipeline surfPathtrace, surfRaycast, surLighting;

    // Lights tree
    Tempest::ComputePipeline lightsMorton, lightsTopology, lightsTree, lightsBvh;
    Tempest::RenderPipeline  lightsTreeDbg;

    // Epipolar
    Tempest::ComputePipeline fogEpipolarVsm;
    Tempest::ComputePipeline fogEpipolarOcclusion;

    // Virtual shadow
    Tempest::ComputePipeline vsmVisibilityPass;
    Tempest::ComputePipeline vsmCullMeshlets; // the meshlets of the visibility pass's candidates: count, then write
    Tempest::ComputePipeline vsmClear, vsmClearOmni, vsmCullLights, vsmMarkPages, vsmMarkOmniPages, vsmPostprocessOmni;
    Tempest::ComputePipeline vsmTrimPages, vsmSortPages, vsmListPages, vsmClumpPages, vsmAllocPages, vsmAlloc2Pages, vsmMergePages;
    Tempest::ComputePipeline vsmPackDraw0, vsmPackDraw1;
    Tempest::ComputePipeline vsmCullMeshletsStats, vsmPackDraw0Stats, vsmPackDraw1Stats, vsmCountPrimitives;
    Tempest::ComputePipeline vsmFogPages, vsmFogShadow;
    Tempest::ComputePipeline vsmCacheReset, vsmCacheSync, vsmCacheSyncNear, vsmCacheRetry, vsmCacheCrowns, vsmOmniCacheSync, vsmPagePrepare, vsmPageStats, vsmDispSplit;
    Tempest::RenderPipeline  vsmCacheClear, vsmCacheCopy;
    Tempest::RenderPipeline  vsmDispRaster, vsmDispRasterMesh, vsmDispRasterMeshMp4;
    Tempest::RenderPipeline  vsmVoxelRaster, vsmVoxelRasterMesh, shootSunDual;
    Tempest::RenderPipeline  vsmDirectLight;
    Tempest::RenderPipeline  vsmDbg;

    Tempest::ComputePipeline vsmRendering;

    // Inventory
    Tempest::RenderPipeline  inventory;

    enum class Bough : uint8_t { None, Cards, Joint };
    const Tempest::RenderPipeline* materialPipeline(const Material& desc, DrawCommands::Type t, PipelineType pt,
                                                    bool bindless, Bough bough = Bough::None) const;
    const Tempest::RenderPipeline& impostorPipeline(bool history, bool joint) const;

  private:
    struct Entry {
      Tempest::RenderPipeline pipeline;
      Material::AlphaFunc     alpha        = Material::Solid;
      DrawCommands::Type      type         = DrawCommands::Static;
      PipelineType            pipelineType = PipelineType::T_Main;
      bool                    bindless     = false;
      bool                    trivial        = false;
      bool                    twoSided       = false;
      bool                    pfx6Way        = false;
      bool                    waterfallDepth = false;
      bool                    ownWater       = false;
      Bough                   bough          = Bough::None;
      };

    mutable Tempest::RenderPipeline impostor[2][2];
    // guards the lazy find-or-create of impostor and materials: recording and tick may ask at the same time
    mutable std::mutex              pipelineSync;

    void                     setupOptions();
    void                     compileKeyShaders();
    void                     compileShaders() noexcept;
    static bool              isVulkanBackend();
    void                     compileUtilityShaders();
    void                     compileClusterAndVisibilityShaders(bool historySupported);
    void                     compileSsaoAndSubsystemsShaders(bool historySupported);
    void                     compileDeferredLightingAndWetnessShaders();
    void                     compileSkyCloudsAndFogShaders();
    void                     compileWaterAndReflectionShaders();
    void                     compileSunAndPointLightShaders();
    void                     compilePostProcessAndAaShaders();
    void                     compileHiZAndDebugShaders();
    void                     compileGiAndLightsTreeShaders();
    void                     compileVsmAndEpipolarShaders();
    void                     compileInventoryShader();

    Tempest::RenderPipeline  postEffect(std::string_view name);
    Tempest::RenderPipeline  postEffect(std::string_view name, Tempest::RenderState::ZTestMode ztest);
    Tempest::RenderPipeline  postEffect(std::string_view vs, std::string_view fs, Tempest::RenderState::ZTestMode ztest = Tempest::RenderState::ZTestMode::LEqual);
    Tempest::ComputePipeline computeShader(std::string_view name);
    void compileGrassShaders(bool historySupported);
    void compileHairShaders(bool historySupported);
    void compileGpuParticlesShaders();
    void compileClothGpuShaders(bool historySupported);
    void compileVisBufferShaders(bool historySupported);
    Tempest::RenderPipeline  fogShader (std::string_view name);
    Tempest::RenderPipeline  inWaterShader   (std::string_view name, bool isScattering);
    Tempest::RenderPipeline  reflectionShader(std::string_view name, bool hasMeshlets, bool additive = false,
                                              std::string_view meshShader = "water_reflection.mesh.sprv", bool coarse = false);
    Tempest::RenderPipeline  ambientLightShader(std::string_view name);
    Tempest::RenderPipeline bloodDecalShader(bool materialMaps);
    Tempest::RenderPipeline worldDecalShader();

    Options         opts;
    static Shaders* instance;

    void                     warmPipelines(const Warmup& targets);
    std::future<void>        deferredCompilation;
    std::future<void>        warmup;
    std::atomic_bool         stopWarmup{false};
    mutable std::list<Entry> materials;
  };
