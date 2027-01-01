#pragma once

#include <Tempest/RenderPipeline>
#include <Tempest/CommandBuffer>
#include <Tempest/Matrix4x4>
#include <Tempest/Widget>
#include <Tempest/Device>
#include <Tempest/UniformBuffer>
#include <Tempest/VectorImage>

#include "resourcetypes.h"
#include "worldview.h"
#include "shaders.h"
#include "blooddecals.h"
#include "worlddecals.h"
#include "taa.h"
#include "dynamicscale.h"
#include "tonemapping.h"
#include "grading.h"
#include "dof.h"
#include "motionblur.h"
#include "landscapeblend.h"
#include "skinsss.h"
#include "wetness.h"
#include "parallax.h"
#include "volumetriclights.h"
#include "volumetricclouds.h"
#include "reflections.h"
#include "globalsopt.h"
#include "encodebatch.h"
#include "eyeadaptation.h"
#include "hizhistoryverify.h"
#include "rendergraph.h"
#include "visbuffer.h"
#include "vsmcache.h"
#include "vsmlampshadow.h"
#include "giambienthalfres.h"
#include "giopt.h"

class Camera;

class Renderer final {
  public:
    Renderer();
    ~Renderer();

    void onWorldChanged();
    // Begin the fixed sequence of frames after a deterministic streaming wait.
    void resetTemporal();
    // bench `vsm sides 1|2|3|0`: the sides a lamp's cube face keeps (settings.vsmLampSides) instead of the setting
    static uint32_t benchVsmLampSides;
    // bench `vsm study <bits>`: the shadow test on a mesh's facets (scene.vsmStudy, VSM_STUDY_* of scene.glsl)
    static uint32_t benchVsmStudy;
    // bench `ssao study <bits>` (reports/engine/2026-11-13-ssao-behind-camera): 1 the samples of ssao.comp behind
    // the camera are read off the screen as before 2026-11-13, 2 the frame is the blurred occlusion alone (red)
    static uint32_t benchSsaoStudy;
    static bool     benchClusterLodMask;
    // bench `tonemap aces|agx|agx-base|neutral|default`: override display tonemapper per shot (-1: setting)
    static int32_t  benchTonemapMode;
    // bench `reflections auto|rt|rt-only|ssr|sky|default`: override water reflections per shot (-1: setting)
    static int32_t  benchReflectionsMode;
    // bench `grading off|natural|gothic|vivid|default`: override color grading profile per shot (-1: setting)
    static int32_t  benchGradingMode;
    // bench `dof off|dialog|on|default [focusCm] [strength]`: override dialogue DoF per shot (-1: setting)
    static int32_t  benchDofMode;
    static float    benchDofFocusCm;
    static float    benchDofStrength;
    // bench `sss off|on|default [widthCm] [strength]`: override skin SSS per shot (-1: setting)
    static int32_t  benchSkinSss;
    static float    benchSkinSssWidthCm;
    static float    benchSkinSssStrength;
    // bench `rain <0..1|off|light|heavy|default>`, `wet <0..1|off|light|heavy|default>`, `pom on|off|default [scaleMul]`
    static float    benchRain;
    static float    benchWetness;
    static int32_t  benchParallax;
    static float    benchParallaxScaleMul;
    // bench `volfog off|on|default [densityMul]`: live volumetric point lights override (-1: setting)
    static int32_t  benchVolumetricLights;
    static float    benchVolumetricScale;
    // bench `clouds off|on|default [coverage]`: live volumetric 3D clouds override (-1: setting / auto)
    static int32_t  benchVolumetricClouds;
    static float    benchCloudCoverage;
    // bench `shore off|on|default`: live water shoreline foam, caustics & wet shore band override (-1: setting)
    static int32_t  benchWaterShore;
    // bench `waterfall off|on|default`, `waterfall flipbook off|on|default` (-1: setting)
    static int32_t  benchWaterfalls;
    static int32_t  benchWaterfallFlipbook;
    // bench `river off|on|default`: live river flow, mountain stream & 2.5D wave solver override (-1: setting)
    static int32_t  benchRiverFlow;
    // bench `solver off|on|view level|view speed`: the shallow water solver (graphics/watersolver.h). Nothing in the
    // frame reads it yet, so it runs for the bench only (0: off, 1: on, 2: its level drawn over the frame, 3: its speed)
    static int32_t  benchWaterSolver;
    // bench `motionblur off|object|on|default [strength]`: live motion blur mode override (-1: setting, 0: off, 1: object, 2: full)
    static int32_t  benchMotionBlur;
    static float    benchMotionBlurStrength;
    // bench `landscapeblend off|cliff|seam|on|default`: live landscape height-blend & cliff projection override (-1: setting)
    static int32_t  benchLandscapeBlend;

    void drawScene(Tempest::Attachment& result, Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId,
                   bool sceneActive);
    void prepareScene(Tempest::Attachment& result, Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId,
                      bool sceneActive);
    void recordScene(Tempest::Attachment& result, Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId,
                     bool sceneActive);
    Tempest::ZBuffer& uiDepthBuffer();
    void draw(Tempest::Attachment& result, Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId,
              WorldView& view, const Camera& camera);
    // Pipeline split: prepareFrame mutates and publishes on the caller; recordFrame only records and may
    // run on the recording thread while the caller simulates the next tick.
    void prepareFrame(Tempest::Attachment& result, Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId,
                      WorldView& view, const Camera& camera);
    void recordFrame(Tempest::Attachment& result, Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId,
                     WorldView& view);

    void dbgDraw(Tempest::Painter& painter);
    const VisBuffer& visBufferState() const { return visBuffer; }

    const VisBuffer& visibility() const { return visBuffer; }

    // reuse: an image of an earlier call to draw into again, if its size still fits (a video frame every step)
    Tempest::Attachment screenshoot(uint8_t frameId, Tempest::Attachment&& reuse = Tempest::Attachment(),
                                    bool benchShot = false, Tempest::Pixmap* landscapeCoverage = nullptr);

  private:
    void resetViewHistory();
    struct TreeOcclusionProbe {
      Tempest::StorageImage occluderDepth;
      Tempest::StorageImage mainDepth;
      bool verify = false;
      };
    TreeOcclusionProbe* treeProbe = nullptr;
    uint32_t treeProbeIndex = 0;
    Tempest::StorageImage landscapeDepth;
    bool captureLandscapeDepth = false;
    bool prepBloodReady = false;
    bool prepShotNative = false;
    bool prepInWater    = false;
    bool prepOverview   = false;
    bool prepWaterVisible = false;
    bool prepSunActive  = false;
    void captureTreeOcclusion(Tempest::Attachment& result, uint8_t fId, WorldView& view, const Camera& camera, bool verify);
    struct {
      Tempest::Attachment winners, earlyOwners, referenceOwners;
      Tempest::StorageImage pyramid, earlyDepth;
      Tempest::ZBuffer referenceDepth;
      HiZHistoryVerify verify;
      BenchProbe::HistoryVerifyRequest request;
      bool verifyFailed = false;
      bool valid = false;
      } treeHistory;
    void prepareHistoryVerify();
    void drawTreeHistory(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId, WorldView& view,
                         const BenchProbe::HistoryVerifyRequest& request);
    struct {
      Tempest::StorageImage finalPyramid;
      Tempest::Matrix4x4 previousViewProject;
      Tempest::ZBuffer referenceDepth;
      Tempest::StorageBuffer proofDepth;
      uint64_t frames = 0, proofStamp = 0;
      size_t proofPixels = 0, proofPixelBytes = 0;
      uint8_t proofSlot = 0;
      bool valid = false, proved = false;
      } boughHiZDiag;
    void readBoughHiZDepth(uint8_t fId);

    enum Quality : uint8_t {
      None,
      VolumetricLQ,
      VolumetricHQ,
      };
    void          configureUpscale(Tempest::Size output);
    Tempest::Size internalResolution(Tempest::Size src) const;
    float         internalResolutionScale() const;
    Tempest::Size effectResolution() const;
    Tempest::Size fogMaskResolution() const;

    void updateCamera(const Camera& camera);
    void prepareTaa(WorldView& wview, const Camera& camera);
    bool requiresRtScene() const;
    bool requiresLightsTree() const;

    Tempest::StorageImage&  usesImage2d(Tempest::StorageImage& ret, Tempest::TextureFormat frm, uint32_t w, uint32_t h, bool mips = false);
    Tempest::StorageImage&  usesImage2d(Tempest::StorageImage& ret, Tempest::TextureFormat frm, Tempest::Size sz, bool mips = false);
    Tempest::StorageImage&  usesImage3d(Tempest::StorageImage& ret, Tempest::TextureFormat frm, uint32_t w, uint32_t h, uint32_t d, bool mips = false);
    Tempest::ZBuffer&       usesZBuffer(Tempest::ZBuffer&      ret, Tempest::TextureFormat frm, uint32_t w, uint32_t h);
    Tempest::Attachment&    usesAttachment(Tempest::Attachment&ret, Tempest::TextureFormat frm, Tempest::Size sz);
    Tempest::Attachment&    usesAttachment(Tempest::Attachment&ret, Tempest::TextureFormat frm, uint32_t w, uint32_t h);
    Tempest::StorageBuffer& usesSsbo(Tempest::StorageBuffer& ret, size_t size);
    Tempest::StorageBuffer& usesSsboInit(Tempest::StorageBuffer& ret, size_t size);

    void prepareUniforms(WorldView& wview);
    void resetViewport(Tempest::Size size, Tempest::Size fullRes);
    void resetInternalTargets(Tempest::Size res);
    bool canRescaleViewport(Tempest::Size res, Tempest::Size fullRes) const;
    void rescaleViewport(Tempest::Size res);
    void updateRenderScale(Tempest::Encoder<Tempest::CommandBuffer>& cmd);
    void resetShadowmap();
    void resetSkyFog();

    void prepareSky       (Tempest::Encoder<Tempest::CommandBuffer>& cmd, WorldView& wview);
    void prepareClouds    (Tempest::Encoder<Tempest::CommandBuffer>& cmd, WorldView& wview);
    void prepareSSAO      (Tempest::Encoder<Tempest::CommandBuffer>& cmd, WorldView& wview);
    void prepareFog       (Tempest::Encoder<Tempest::CommandBuffer>& cmd, WorldView& wview);
    void prepareIrradiance(Tempest::Encoder<Tempest::CommandBuffer>& cmd, WorldView& wview);
    void prepareGi        (Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId, WorldView& wview);
    bool canUseHalfResGiAmbient() const;
    void prepareGiAmbientHalf(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const WorldView& wview);
    void readGiStats      (uint8_t fId);
    void prepareExposure  (Tempest::Encoder<Tempest::CommandBuffer>& cmd, WorldView& wview);
    bool eyeActive() const;
    void updateEye        (uint8_t fId, const Camera& camera);
    void drawEyeMeter     (Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId, const WorldView& wview);
    bool fogSkyActive() const;
    void updateFogSky     (const Camera& camera);
    void prepareFogSkyVis (Tempest::Encoder<Tempest::CommandBuffer>& cmd, WorldView& wview);
    void prepareEpipolar  (Tempest::Encoder<Tempest::CommandBuffer>& cmd, WorldView& wview);

    void prepareLightsBvh (Tempest::Encoder<Tempest::CommandBuffer>& cmd, WorldView& wview);

    void prepareSurfels   (Tempest::Encoder<Tempest::CommandBuffer>& cmd, WorldView& wview);
    void surfelsApply     (Tempest::Encoder<Tempest::CommandBuffer>& cmd, WorldView& wview, int32_t tileSize, bool postPass);
    void surfelsBinning   (Tempest::Encoder<Tempest::CommandBuffer>& cmd, WorldView& wview, int32_t tileSize, bool postPass);
    void surfelsTrace     (Tempest::Encoder<Tempest::CommandBuffer>& cmd, WorldView& wview, Tempest::StorageBuffer& surfels, bool postPass);

    void drawHiZ          (Tempest::Encoder<Tempest::CommandBuffer>& cmd, WorldView& view);
    void buildHiZ         (Tempest::Encoder<Tempest::CommandBuffer>& cmd, Tempest::StorageImage* history = nullptr,
                           bool isHistoryFormat = true);
    void buildSsrHzb      (Tempest::Encoder<Tempest::CommandBuffer>& cmd);
    void drawVsm          (Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId, WorldView& view);
    void logVsmStats      (const WorldView& view);
    void logVsmFrame      (uint8_t fId);
    void copyVsmFrame     (Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId);
    void drawGBuffer      (Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId, WorldView& view,
                           DrawCommands::HistoryDraw history = DrawCommands::HistoryDraw::Off,
                           Tempest::Attachment* winners = nullptr);
    void drawGWater       (Tempest::Encoder<Tempest::CommandBuffer>& cmd, WorldView& view);
    void drawShadowMap    (Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId, WorldView& view);
    void drawShadowResolve(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const WorldView& view,
                           bool useGrassContactMask, uint32_t grassContactStudy);
    void drawLights       (Tempest::Encoder<Tempest::CommandBuffer>& cmd, const WorldView& view);
    void drawLightFog     (Tempest::Encoder<Tempest::CommandBuffer>& cmd, const WorldView& view);
    void drawSky          (Tempest::Encoder<Tempest::CommandBuffer>& cmd, const WorldView& view);
    void drawAmbient      (Tempest::Encoder<Tempest::CommandBuffer>& cmd, const WorldView& view);
    Tonemap::VideoSettings tonemapSettings(Tempest::Size targetSize) const;
    void drawDof          (Tempest::Encoder<Tempest::CommandBuffer>& cmd, const WorldView& wview,
                           const Tempest::Texture2d& srcHdr, float rcasSharpness);
    void setupMotionBlurSettings();
    void prepareMotionBlur(uint64_t tickCount);
    void prepareLandscapeBlend(WorldView& wview);
    void drawMotionBlur   (Tempest::Encoder<Tempest::CommandBuffer>& cmd, const WorldView& wview,
                           const Tempest::Texture2d& srcHdr, float rcasSharpness);
    void drawSkinSss      (Tempest::Encoder<Tempest::CommandBuffer>& cmd, const WorldView& wview);
    void drawHairOit      (Tempest::Encoder<Tempest::CommandBuffer>& cmd, const WorldView& wview, uint8_t fId);
    void drawWetSurfaces  (Tempest::Encoder<Tempest::CommandBuffer>& cmd, const WorldView& wview);
    void setupWaterfallsSettings();
    void prepareWaterfalls(Tempest::Encoder<Tempest::CommandBuffer>& cmd, WorldView& wview, uint64_t tickCount);
    void drawWaterfallMist(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const WorldView& wview);
    void setupRiverFlowSettings();
    void prepareRivers    (Tempest::Encoder<Tempest::CommandBuffer>& cmd, WorldView& wview, uint64_t tickCount);
    void drawWaterSolver  (Tempest::Encoder<Tempest::CommandBuffer>& cmd, const WorldView& wview);
    const Tempest::Attachment& activeGbufDiffuse() const {
      return (wet.activeThisFrame && wet.diffuse.valid())
                 ? wet.diffuse.attachment()
                 : ((worldDecals.activeThisFrame() && worldDecals.hasOutputs()) ? worldDecals.outDiffuse() : gbufDiffuse);
      }
    const Tempest::Attachment& activeGbufNormal()  const {
      return (wet.activeThisFrame && wet.normal.valid())
                 ? wet.normal.attachment()
                 : ((worldDecals.activeThisFrame() && worldDecals.hasOutputs()) ? worldDecals.outNormal() : gbufNormal);
      }
    const Tempest::Attachment& activeGbufOrm()     const {
      return (wet.activeThisFrame && wet.orm.valid())
                 ? wet.orm.attachment()
                 : ((worldDecals.activeThisFrame() && worldDecals.hasOutputs()) ? worldDecals.outOrm() : gbufOrm);
      }
    bool                       hasActiveOrm()      const {
      return Shaders::options().doMaterialMaps || wet.activeThisFrame || worldDecals.activeThisFrame();
      }
    bool                       hasSynthesizedOrm() const {
      return (wet.activeThisFrame || worldDecals.activeThisFrame()) && !Shaders::options().doMaterialMaps;
      }
    Tempest::TextureFormat motionFormat() const;
    Tempest::TextureFormat hdrColorFormat() const;
    Tempest::TextureFormat hdrStorageFormat() const;
    void drawTonemapping  (Tempest::Attachment& result, Tempest::Encoder<Tempest::CommandBuffer>& cmd, const WorldView& wview);
    void drawBloom        (Tempest::Encoder<Tempest::CommandBuffer>& cmd, bool fused = false);
    void drawBloomMix     (Tempest::Encoder<Tempest::CommandBuffer>& cmd, Tempest::Attachment& target);
    void drawCMAA2        (Tempest::Attachment& result, Tempest::Encoder<Tempest::CommandBuffer>& cmd, const WorldView& wview);
    void drawTaa          (Tempest::Encoder<Tempest::CommandBuffer>& cmd, bool fused = false);
    void drawTonemappingTaa(Tempest::Attachment& result, Tempest::Encoder<Tempest::CommandBuffer>& cmd, const WorldView& wview);
    void drawTaaSharpen   (Tempest::Encoder<Tempest::CommandBuffer>& cmd, const Tempest::Attachment& src);
    void drawUpscale      (Tempest::Attachment& result, Tempest::Encoder<Tempest::CommandBuffer>& cmd);
    void drawTemporalUpscale(Tempest::Encoder<Tempest::CommandBuffer>& cmd);
    void drawTaauFoliage  (Tempest::Encoder<Tempest::CommandBuffer>& cmd);
    void drawTaau         (Tempest::Encoder<Tempest::CommandBuffer>& cmd);
    void drawMotionCamera (Tempest::Encoder<Tempest::CommandBuffer>& cmd);
    void drawTonemappingTemporal(Tempest::Attachment& result, Tempest::Encoder<Tempest::CommandBuffer>& cmd, const WorldView& wview);
    bool useTemporalUpscale(Tempest::Size res, Tempest::Size fullRes) const;
    void drawSurfaceReflections(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const WorldView& wview);
    void drawReflections  (Tempest::Encoder<Tempest::CommandBuffer>& cmd, const WorldView& wview);
    void drawUnderwater   (Tempest::Encoder<Tempest::CommandBuffer>& cmd, const WorldView& wview);
    void drawFog          (Tempest::Encoder<Tempest::CommandBuffer>& cmd, const WorldView& wview);
    void drawSunMoon      (Tempest::Encoder<Tempest::CommandBuffer>& cmd, const WorldView& wview);
    void drawSunMoon      (Tempest::Encoder<Tempest::CommandBuffer>& cmd, const WorldView& wview, bool isSun);

    void drawPathtrace    (Tempest::Encoder<Tempest::CommandBuffer>& cmd, WorldView& wview, uint8_t fId);

    void drawHaze(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId, WorldView& view);
    void stashSceneAux    (Tempest::Encoder<Tempest::CommandBuffer>& cmd);

    void drawRayQueryDbg  (Tempest::Encoder<Tempest::CommandBuffer>& cmd, const WorldView& wview);
    void drawMotionView   (Tempest::Attachment& result, Tempest::Encoder<Tempest::CommandBuffer>& cmd);
    void drawReactiveView (Tempest::Attachment& result, Tempest::Encoder<Tempest::CommandBuffer>& cmd);
    void drawSsaoView     (Tempest::Attachment& result, Tempest::Encoder<Tempest::CommandBuffer>& cmd);
    void prepareMotion    (WorldView& wview);
    void drawProbesDbg    (Tempest::Encoder<Tempest::CommandBuffer>& cmd, const WorldView& wview);
    void drawSurfelsDbg   (Tempest::Encoder<Tempest::CommandBuffer>& cmd, const WorldView& wview);
    void drawProbesHitDbg (Tempest::Encoder<Tempest::CommandBuffer>& cmd);
    void drawVsmDbg       (Tempest::Encoder<Tempest::CommandBuffer>& cmd, const WorldView& wview);
    void drawHashDbg      (Tempest::Attachment& result, Tempest::Encoder<Tempest::CommandBuffer>& cmd, const WorldView& wview);
    void drawLightTreeDbg (Tempest::Attachment& result, Tempest::Encoder<Tempest::CommandBuffer>& cmd, const WorldView& wview);

    void setupSettings();
    void setupCoreAndWindSettings();
    void setupVsmLampSettings();
    void setupDisplayAndSkySizeSettings();
    void setupTaaAndMotionSettings();
    void setupWorldFxSwitches();
    void setupUpscaleAndPostAaSettings();
    void setupLightingAndGiSettings();
    void setupPostAndMaterialEffectSettings();
    void setupVsmCacheAndBatchSettings();
    void logVisBufferSettings();
    void setupVolumetricAndWaterSettings();
    void toggleGi();
    void toggleVsm();
    void togglePathtrace();

    struct Settings {
      const uint32_t shadowResolution   = 2048;
      bool           vsmEnabled         = false;
      bool           pathTraceEnabled   = false;

      bool           zEnvMappingEnabled = false;
      bool           zCloudShadowScale  = false;
      bool           halfResAoFog       = true;
      bool           spatialUpscale     = false;
      bool           zFogRadial         = false;

      bool           zWindEnabled       = false;
      uint64_t       windPeriod         = 6000;

      GiMethod       giMethod           = GiMethod::None;
      bool           giAmbientHalfRes   = true; // [INTERNAL] giAmbientHalfRes=0|1, JIVAT_GI_AMBIENT_HALF_RES wins
      uint32_t       giAllocStride      = 2;    // [INTERNAL] giAllocStride=1|2, JIVAT_GI_ALLOC_STRIDE wins
      bool           giActiveDispatch   = true; // [INTERNAL] giActiveDispatch=0|1, JIVAT_GI_ACTIVE_DISPATCH wins
      bool           giStableRelit      = true; // [INTERNAL] giStableRelit=0|1, JIVAT_GI_STABLE_RELIT wins
      bool           aaEnabled          = false;
      bool           taaEnabled         = false;
      float          taaSharpness       = 0.75f; // RCAS after the resolve, 0..1
      bool           ssaoHistory        = true;  // SSAO: 8 samples a frame with a history; off: 32 a frame
      float          taaMipBias         = -0.5f; // material textures of the main view with TAA
      // a study of the temporal upscale (graphics plan 1g): MetalFX Temporal in place of the TAA resolve
      Tempest::TemporalMode upscaleMode = Tempest::TemporalMode::Auto;
      bool           temporalUpscale    = false; // the backend's own: JIVAT_UPSCALE=temporal, [INTERNAL] dlss
      float          renderScale        = 0;     // JIVAT_RENDER_SCALE=0.5..1 over vidResIndex; 0 unset
      bool           dynamicScale       = false; // [INTERNAL] dynamicScale, JIVAT_DYNAMIC_SCALE=0|1: by GPU time
      DynamicScale::Config dynamicScaleCfg;      // [INTERNAL] dynamicScaleMs, dynamicScaleMin, dynamicScaleMax
      bool           upscaleMipBiasSet  = false; // JIVAT_UPSCALE_MIP_BIAS over log2(in/out) - 1
      float          upscaleMipBias     = 0;
      // our own temporal upscale in the same place (taau_resolve.frag), any backend
      bool           taau               = false; // [INTERNAL] temporalUpscale, JIVAT_UPSCALE=taau|off
      float          taauAntiFlicker    = 1.f;   // [INTERNAL] taauAntiFlicker / JIVAT_TAAU_ANTI_FLICKER: phase-scaled edge stability boost (0: off)
      bool           bloomEnabled       = true;
      bool           hdr16f             = true;  // [INTERNAL] hdr16f=0|1, JIVAT_HDR16F wins: RGBA16F vs R11G11B10UF linear HDR
      // the glare of the bloom (bloom_down.frag): a pixel whose brightest channel is over bloomGlareTo whites of
      // the frame gives the chain 1 + bloomGlare times its light, from bloomGlareFrom on by a smooth step.
      // JIVAT_BLOOM_GLARE=<boost>[,<from>,<to>], 0 turns it off
      float          bloomGlare         = 10;
      float          bloomGlareFrom     = 2;
      float          bloomGlareTo       = 6;
      // motion vectors of objects (graphics plan 1b), on by default: -mv 0, [INTERNAL] motionVectors=0,
      // JIVAT_MOTION_VECTORS=0|1 over both
      bool           motionVectors      = false;
      bool           motionView         = false; // JIVAT_MOTION_VIEW=1: the frame shows gbufMotion (debug)
      float          motionViewPx       = 2;     // JIVAT_MOTION_VIEW_PX: px/frame of its full brightness
      // the TAA reactive mask of particles and animated translucent (graphics plan 1v), on by default
      // (setupSettings): [INTERNAL] taaReactive=0 turns it off, JIVAT_TAA_REACTIVE=0|1 over it. The mask is
      // written either way; off, the resolve does not use it
      bool           taaReactive        = false;
      bool           taaReactiveView    = false; // JIVAT_TAA_REACTIVE_VIEW=1: the frame shows taa.reactive
      float          taaReactiveMax     = 0.9f;  // JIVAT_TAA_REACTIVE_MAX: the mask's ceiling in the resolve
      float          taaReactiveLref    = 0.25f; // JIVAT_TAA_REACTIVE_LREF: added light of a full mask

      float          zVidBrightness     = 0.5;
      float          zVidContrast       = 0.5;
      float          zVidGamma          = 0.5;
      Tonemap::Mode  tonemapMode        = Tonemap::Mode::Agx;
      Tonemap::Look  agxLook            = Tonemap::AgxDefaultLook;
      bool           agxLookCustom      = false;
      Grading::Mode  gradingMode        = Grading::Mode::Natural;
      Dof::Mode      dofMode            = Dof::Mode::Dialog;
      MotionBlur::Mode motionBlurMode   = MotionBlur::Mode::Full;
      float            motionBlurStrength = 1.f;
      bool           skinSssEnabled     = true;
      bool           rainWetnessEnabled      = true;
      bool           parallaxEnabled         = true;
      bool           volumetricLightsEnabled = true;
      bool           volumetricCloudsEnabled = true;
      bool           waterShoreEnabled       = true;
      LandscapeBlend::Mode landscapeBlendMode = LandscapeBlend::Mode::Full;
      bool           waterfallsEnabled       = true;
      bool           waterfallFlipbook       = true;
      bool           riverFlowEnabled        = true;
      Reflections::Mode reflectionsMode = Reflections::Mode::Auto;
      bool           reflectionsHalfRes    = true;  // [INTERNAL] reflectionsHalfRes=0|1, JIVAT_REFL_HALF_RES wins
      bool           reflectionsHzb        = true;  // [INTERNAL] reflectionsHzb=0|1, JIVAT_REFL_HZB wins
      bool           vsmEmptySkip          = true;  // [INTERNAL] vsmEmptySkip=0|1, JIVAT_VSM_EMPTY_SKIP wins
      bool           globalsBatch          = true;  // [INTERNAL] globalsBatch=0|1, JIVAT_GLOBALS_BATCH wins
      bool           globalsProfileMarkers = false; // [INTERNAL] globalsProfileMarkers=0|1, JIVAT_GLOBALS_PROFILE_MARKERS wins
      bool           encodeBatch           = true;  // [INTERNAL] encodeBatch=0|1, JIVAT_ENCODE_BATCH wins
      bool           encodeProfileMarkers  = false; // [INTERNAL] encodeProfileMarkers=0|1, JIVAT_ENCODE_PROFILE_MARKERS wins

      float          sunSize            = 0;
      float          moonSize           = 0;

      float          vidResIndex        = 0;

      float          vsmMipBias         = 0.25; //TODO: set to lower, eventually
      bool           vsmStats           = false; // JIVAT_VSM_STATS=1: VSM counters to the log every 5 s
      bool           vsmStatsFrames     = false; // JIVAT_VSM_STATS=frames: the bins of pairs of every frame
      uint32_t       vsmLampMode        = 0;     // JIVAT_VSM_LAMP: 0 pcss, 1 hard, 2 flat (lamp filter study)
      float          vsmLampNarrow      = -1;    // JIVAT_VSM_LAMP_NARROW: four-tap penumbra, texels; <0 the shader's
      bool           vsmLampStudy       = false; // lamp filter study or VSM statistics
      float          vsmLampNearCm      = 30;    // [INTERNAL] vsmLampNearCm: a lamp's fixture this close casts no shadow
      float          lampNearKnee       = 30;    // JIVAT_LAMP_KNEE: the light near a lamp never passes this, 0 off
      // [INTERNAL] vsmLampSoft (0 hard, 1 soft PCSS, 2 stochastic MegaLights; 2 on Metal, 1 elsewhere),
      // JIVAT_VSM_LAMP_SOFT=0|1|2 and JIVAT_VSM_LAMP_STOCHASTIC=0|1 win
      VsmLampShadow::Mode vsmLampSoft   = VsmLampShadow::Mode::Pcss;
      // [INTERNAL] vsmLampSides, JIVAT_VSM_LAMP_SIDES wins: the sides a lamp's cube face keeps (1 the far side,
      // 2 both sides of the world mesh, 3 of objects too, the default; main.vert, meshShader)
      uint32_t       vsmLampSides       = 3;
      } settings;

    Frustrum                  frustrum[SceneGlobals::V_Count];
    Tempest::Matrix4x4        proj, viewProj, viewProjLwc;
    Tempest::Matrix4x4        shadowMatrix[ResourceTypes::ShadowLayers];
    Tempest::Vec3             clipInfo;

    RenderGraph::TransientPool transientPool;
    RenderGraph::FrameGraph    frameGraph;

    Tempest::Attachment       sceneLinear;
    // bloom chain (6 levels: half..1/64): acquired transiently from transientPool in drawBloom;
    // level 0 stays in bloomOutput until tonemapping mixes it in, levels 1..5 alias immediately.
    static constexpr size_t   BloomLevels = 6;
    RenderGraph::TransientPool::ScopedAttachment bloomOutput;
    Tempest::ZBuffer          zbuffer, shadowMap[ResourceTypes::ShadowLayers];
    bool                      shadowMapsCleared = false;
    Tempest::ZBuffer          zbufferUi;

    Tempest::Attachment       sceneOpaque;
    Tempest::Attachment       sceneDepth;
    struct {
      Tempest::Attachment     history[2];  // Pass 2: virtual-motion temporally accumulated smooth reflection
      uint8_t                 cur         = 0;
      bool                    valid       = false;
      bool                    lastHalfRes = false;
      uint32_t                frame       = 0;
      int32_t                 lastMode    = -1;
      } waterRefl;
    struct {
      Tempest::Attachment     history[2];  // Pass 2: temporally accumulated PBR surface reflections
      uint8_t                 cur             = 0;
      bool                    valid           = false;
      bool                    activeThisFrame = false;
      bool                    lastHalfRes     = false;
      uint32_t                frame           = 0;
      int32_t                 lastMode        = -1;
      } surfaceRefl;

    Tempest::Attachment       gbufDiffuse;
    Tempest::Attachment       gbufNormal;
    Tempest::Attachment       gbufOrm;
    Tempest::StorageImage     grassContactMask;
    Tempest::Attachment       grassContactDiagnostic;

    struct Shadow {
      Tempest::RenderPipeline* directLightPso = nullptr;
      } shadow;

    struct Lights {
      Tempest::RenderPipeline* directLightPso = nullptr;
      } lights;

    struct {
      Tempest::StorageBuffer bvh, tree;
      Tempest::StorageBuffer bvhMorton, bvhAlux, bvhCtrl;
      } lightsTree;

    struct Sky {
      Quality                quality       = Quality::None;

      Tempest::TextureFormat lutRGBFormat  = Tempest::TextureFormat::R11G11B10UF;
      Tempest::TextureFormat lutRGBAFormat = Tempest::TextureFormat::RGBA16F;

      Tempest::Sampler       sampler = Tempest::Sampler::bilinear();

      bool                   lutIsInitialized = false;
      bool                   cloudNoiseInitialized = false;
      Tempest::Attachment    transLut, multiScatLut, viewLut, viewCldLut;
      Tempest::StorageImage  cloudShape3D, cloudDetail3D, cloudWeather2D, cloudCirrus2D;
      Tempest::Attachment    cloudHistory[2];
      uint8_t                cloudCur              = 0;
      uint32_t               cloudFrame            = 0;
      bool                   cloudValid            = false;
      bool                   cloudsActiveThisFrame = false;
      float                  lastCloudCoverage     = -1.f;
      float                  lastCloudStorm        = -1.f;
      Tempest::StorageImage  cloudsLut, fogLut3D, fogLut3DMs, fogLamps, fogHistory;
      uint32_t               fogFrame = 0;
      float                  fogScale = 0.f;
      Tempest::StorageImage  occlusionLut, irradianceLut;
      } sky;

    struct SSAO {
      Tempest::TextureFormat    aoFormat = Tempest::TextureFormat::R8;
      Tempest::StorageImage     ssaoBuf;
      Tempest::StorageImage     ssaoBlur;
      Tempest::StorageImage     depthHalf; // R32F depth at half size for the samples of ssao.comp, ssao_depth.comp
      // the occlusion over frames (ssao.comp): two histories in turn, H and M per sample, linear depth, frames
      Tempest::StorageImage     history[2];
      uint8_t                   cur       = 0;     // history[cur] is written this frame, the other one read
      uint32_t                  frame     = 0;     // the cycle of 4 frames picks the samples
      bool                      valid     = false; // the history holds the last frame of this view
      } ssao;

    struct Cmaa2 {
      Tempest::StorageImage     workingEdges;
      Tempest::StorageBuffer    shapeCandidates;
      Tempest::StorageBuffer    deferredBlendLocationList;
      Tempest::StorageBuffer    deferredBlendItemList;
      Tempest::StorageImage     deferredBlendItemListHeads;
      Tempest::StorageBuffer    controlBuffer;
      Tempest::StorageBuffer    indirectBuffer;
      } cmaa2;

    // temporal AA by the camera (docs/graphics-plan.md, step 1a): two histories in turn, the resolved frame goes
    // into `output`, which then takes the place of sceneLinear
    struct {
      Tempest::Attachment       history[2];
      Tempest::Attachment       output;
      // the reactive mask (graphics plan 1v): R8, the second attachment of the translucent pass, cleared to 0 each
      // frame; how much a pixel shows what changes by itself (particles, animated translucent). There with the TAA
      // off too: the translucent pipelines always write it
      Tempest::Attachment       reactive;
      uint8_t                   cur       = 0;     // history[cur] is written this frame, the other one read
      uint32_t                  frame     = 0;     // the jitter phase
      bool                      active    = false; // this frame is jittered and resolved
      bool                      valid     = false; // the history holds a frame of this view
      bool                      shot      = false; // screenshoot(): an image of the internal size
      Tempest::Matrix4x4        reproject;
      Tempest::Vec2             jitter;              // this frame's offset, pixels of the internal resolution
      } taa;

    // The main camera of this frame and of the drawn frame before it, without jitter (updateCamera). TAA, the SSAO
    // history and the motion vectors of objects all reproject by this one pair; a cut (Camera::cuts), a jump
    // (Taa::isCameraJump), a new world or a reset of the temporal state break it
    struct {
      Taa::View                 cur, prev;
      uint32_t                  cuts       = 0;     // Camera::cuts() of `cur`
      bool                      hasCur     = false;
      bool                      continuous = false; // `prev` is the frame before `cur`, of the same shot
      } camHistory;

    // motion vectors of objects (graphics plan 1b): the objects' own motion, RG16F at the internal resolution, the
    // residual against the camera's in texture coordinates, current -> previous; 0 where nothing moves by itself
    Tempest::Attachment       gbufMotion;

    // the temporal upscale (graphics plan 1g): the scene is drawn smaller and resolved into a frame of the
    // swapchain's size in the place of the TAA resolve; bloom and tonemapping go on at that size.
    // JIVAT_UPSCALE=temporal: MetalFX Temporal, which keeps the history itself and writes `output`.
    // JIVAT_UPSCALE=taau: our own resolve (drawTaau), the history is taa.history at the swapchain's size
    struct {
      Tempest::Attachment       motion;              // MetalFX, RG16F: to where the point was a frame ago, input texture coordinates
      Tempest::Attachment       boxMid[2], boxExt[2];// our own, RGBA16F of the input's size (taau_prepare.frag), by taa.cur: colour box + motion in alpha
      Tempest::Attachment       depth[2];            // our own, RGBA16F, by taa.cur: 1 - depth and the motion of the frame for the next one's test
      Tempest::Attachment       flags;               // our own, RG8: what that test found (hidden, the edge)
      Tempest::Attachment       foliage;             // our own, R8 of the input's size: leaves, needles and grass (taau_foliage.frag)
      Tempest::StorageImage     output;              // MetalFX: linear HDR of the swapchain's size
      Tempest::Size             outSize;             // the resolved frame's size; 0 with no temporal upscale
      bool                      taau      = false;   // our own resolve, not MetalFX
      uint32_t                  phases    = Taa::Phases;
      float                     mipBias   = 0;
      bool                      active    = false;   // this frame is resolved by the temporal upscale
      bool                      rescaled  = false;   // the internal size has just changed: boxMid, boxExt and depth hold no last frame
      } temporal;

    struct {
      Tempest::Size configuredOutput;
      Tempest::TemporalRange range;
      DynamicScale::Controller              ctl;
      uint32_t                              serial = 0; // of the last GPU time taken (Device::lastGpuTime)
      std::chrono::steady_clock::time_point lastTime;
      } dynScale;

    struct Upscale {
      Tempest::Attachment       input;  // tonemapped frame at internal resolution
      Tempest::StorageImage     output; // MetalFX result at swapchain resolution
      } upscale;

    struct {
      Tempest::StorageImage     hiZ;
      Tempest::StorageImage     ssrMin;
      bool                      ssrMinBuiltThisFrame = false;
      } hiz;
    VisBuffer                   visBuffer;
    std::vector<VisBuffer::SkinnedVisCmd> skinVisCmdsScratch;

    struct {
      const uint32_t            atlasDim  = 256; // sqrt(maxProbes)
      const uint32_t            maxProbes = atlasDim*atlasDim; // 65536

      Tempest::StorageBuffer    voteTable, hashTable, freeList, newList, voteTiles;
      Tempest::StorageBuffer    requests;           // the age histogram and the requests of probes at hits
      Tempest::StorageBuffer    probes;
      Tempest::StorageBuffer    activeProbes;       // indirect dispatch headers + compacted active probe IDs
      Tempest::StorageImage     probesGBuffDiff;
      Tempest::StorageImage     probesGBuffNorm;
      Tempest::StorageImage     probesGBuffRayT;
      const uint32_t            irrTileW  = 4;   // probeIrrTileW/H of probe_common.glsl
      const uint32_t            irrTileH  = 2;
      Tempest::StorageImage     probesLighting;     // RGBA16F: the L2 harmonics of irradiance of a probe, 7 texels of 4x2
      Tempest::StorageImage     probesRadiance;     // R32UI, RGB9E5: the radiance of each sample, relit in turns
      uint32_t                  frame    = 0;       // turns the samples relit in a frame
      uint64_t                  lastTick = 0;       // the world's tick of the last lighting, for the blend over time
      float                     frameTime = 0;      // smoothed world time of a frame, s: how many samples to relight
      bool                      resetHistory = false; // initialise the probe pool and its lighting on the next GI frame
      int64_t                   dayTime     = -1;  // the game's time of day (gtime, ms) of this frame, set by draw
      int64_t                   lastDayTime = -1;  // of the last lighting: a jump lights the probes anew
      // the counters of probe_stats (live probes, traced in the frame), read back a frame slot later (FrameProfile)
      Tempest::StorageBuffer    stats[ResourceTypes::MaxFramesInFlight];
      bool                      statsWritten[ResourceTypes::MaxFramesInFlight] = {};
      Tempest::StorageImage     halfDiffSky;   // RGBA16F half-res: rgb = diffuse GI irradiance (in probeStoreScale units), a = skyVisibility (>= 0)
      Tempest::StorageImage     halfFolCrown;  // RGBA16F half-res (when hasActiveOrm()): rgb = reflSum or throughSum (in probeStoreScale units), a = 0|1(refl)|2(through)
      Tempest::StorageImage     halfDepth;     // R32F half-res: selected representative pixel raw zbuffer depth (1.0 if all 2x2 sky)
      Tempest::StorageImage     halfNormal;    // R32U half-res: selected representative pixel raw packed gbufNormal
      bool                      halfPreparedThisFrame = false;
      } gi;

    EyeAdaptation             eye; // the eye's adaptation under GI (renderer_eye.cpp)
    // the sky seen from the camera for the fog under GI (renderer_fogsky.cpp, fog_sky_vis.comp)
    struct {
      Tempest::StorageBuffer    state;            // the smoothed share and this frame's
      bool                      hasLast  = false;
      uint64_t                  lastTick = 0;
      Tempest::Vec3             lastCam;
      float                     alpha    = 0;     // 1 - exp(-dt/tau) of this frame
      uint32_t                  reset    = 1;
      bool                      ranLast  = false; // the pass ran in the frame before (reset otherwise)
      uint32_t                  frame    = 0;
      } fogSky;

    struct {
      const Tempest::IVec2      gbufTile   = {8};
      const uint32_t            gbufTilesX = 256;
      const uint32_t            gbufTilesY = 256;
      const uint32_t            maxSurfels = gbufTilesX*gbufTilesY;
      Tempest::StorageBuffer    surfels;

      Tempest::StorageImage     irrImage;
      Tempest::StorageImage     surfCnts, surfBins;
      Tempest::StorageBuffer    surfBinsCtrl, surfList;

      Tempest::StorageBuffer    gbuffFree;
      Tempest::StorageImage     gbuffDiff, gbuffNorm, gbuffHitT;
      } surf;

    struct {
      Tempest::Attachment       frame;
      uint32_t                  numFrames = 0;
      Tempest::Matrix4x4        mvpLast;
      } pt;

    struct {
      Tempest::StorageBuffer    epipoles;
      Tempest::StorageImage     epTrace;
      } epipolar;

    const int32_t VSM_PAGE_SIZE = 128;
    struct {
      Tempest::StorageImage     pageTbl;
      Tempest::StorageImage     pageHiZ;
      Tempest::ZBuffer          pageData;
      Tempest::ZBuffer          staticPageData;
      Tempest::StorageBuffer    pageList;
      Tempest::StorageBuffer    pageListTmp;
      Tempest::StorageBuffer    dirtyPageList;
      Tempest::StorageBuffer    cacheTags;
      Tempest::StorageBuffer    crownHistory;
      uint32_t                  crownCount = 0;
      uint32_t                  crownViewCuts = 0;
      bool                      previousViewCut = false;
      Tempest::StorageBuffer    cacheAlloc;
      Tempest::StorageBuffer    cacheAllocZero;
      Tempest::Vec3             nearEye;
      uint32_t                  nearTurns = 0; // refreshes left after the camera stopped
      Tempest::StorageBuffer    staticDepthStep; // VsmSunGrid::View::depthStep each static sun page was drawn at
      Tempest::StorageBuffer    nearBudget; // near static pages a frame may refresh (vsm_cache_retry.comp)
      Tempest::StorageBuffer    cacheDraw;
      Tempest::StorageBuffer    cacheDrawZero;
      Tempest::StorageBuffer    dirtySlots;
      Tempest::StorageBuffer    copyPairs;
      Tempest::StorageBuffer    frameTileStatic;
      Tempest::StorageBuffer    frameTileUnused;
      Tempest::StorageBuffer    staticTileGen;
      Tempest::StorageBuffer    omniFaceSlot;
      Tempest::StorageBuffer    omniCacheMeta;
      Tempest::StorageBuffer    pageDataOwner;
      Tempest::StorageBuffer    pagePrepDraw;
      Tempest::StorageBuffer    pagePrepDrawZero;
      Tempest::StorageBuffer    pageClearSlots;
      Tempest::StorageBuffer    pageTblOmni;
      Tempest::StorageBuffer    visibleLights;
      VisualObjects::VsmChanges changes; // of static casters, as of prepareFrame
      VsmCache::Controller      cacheCtrl;
      VsmCache::OmniController  omniCtrl;
      uint32_t                  omniCacheFrame = 0u;
      bool                      staticPageInit = false;
      bool                      pageDataInit   = false;

      Tempest::StorageImage     vsmDbg;

      uint64_t                  statsTime = 0; // last JIVAT_VSM_STATS line, ms
      // JIVAT_VSM_STATS=frames: each frame slot's copy of VsmHeader, read when the slot comes round again (its
      // fence waited for, or the bench's shot waited for the GPU), and the frame's number; the bins drawn by the
      // frames logged last, by number, to check the frame before's that the hysteresis takes
      Tempest::StorageBuffer    frameStats[ResourceTypes::MaxFramesInFlight];
      Tempest::StorageBuffer    geometryStats;
      Tempest::StorageBuffer    geometryRead[ResourceTypes::MaxFramesInFlight];
      Tempest::StorageBuffer    sunPagesRead[ResourceTypes::MaxFramesInFlight][2];
      bool                      sunCached[ResourceTypes::MaxFramesInFlight] = {};
      Tempest::StorageBuffer    voxelRead[ResourceTypes::MaxFramesInFlight][2];
      uint8_t                   voxelPasses[ResourceTypes::MaxFramesInFlight] = {};
      uint64_t                  frameStatsNo[ResourceTypes::MaxFramesInFlight] = {};
      bool                      frameStatsWritten[ResourceTypes::MaxFramesInFlight] = {};
      uint64_t                  frameNo = 0;
      uint64_t                  frameLoggedNo[4] = {};
      uint32_t                  frameLoggedAdmit[4][9] = {};
      uint32_t                  frameLoggedPrev[4][9] = {};
      Tempest::StorageBuffer    lampProbe;     // light_vsm_probe: one frame's lamp filter counters, a stamp per pixel
      uint32_t                  lampStamp  = 0; // the counted frame's stamp
      bool                      lampArmed  = false; // the next drawLights counts
      bool                      lampCounted = false; // lampProbe holds a counted frame
      } vsm;

    struct {
      RenderGraph::TransientPool::ScopedAttachment output;
      float                     blend           = 0.f;
      float                     focusDistCm     = 180.f;
      float                     strength        = 1.f;
      uint64_t                  lastTick        = 0;
      bool                      activeThisFrame = false;
      } dof;

    struct {
      RenderGraph::TransientPool::ScopedAttachment output; // RGBA16F, full output size: reconstructed HDR linear frame
      Tempest::Matrix4x4        reproject;      // camera reprojection for current frame (from prepareMotion)
      uint64_t                  lastTick         = 0;
      float                     lastDtSec        = 0.f;
      float                     halfShutterScale = 0.f;
      float                     cameraWeight     = 1.f;
      bool                      activeThisFrame  = false;
      } motionBlur;

    struct {
      float                     widthCm         = SkinSss::DefaultWidthCm;
      float                     strength        = SkinSss::DefaultStrength;
      bool                      activeThisFrame = false;
      } sss;

    struct {
      Tempest::ZBuffer          depth; // lazy-allocated only when OIT hair draws exist (0 VRAM otherwise)
      } hairOit;

    struct {
      RenderGraph::TransientPool::ScopedAttachment diffuse, normal, orm; // physically aliased via TransientPool
      Wetness::State            state;
      uint64_t                  lastTick        = 0;
      uint64_t                  timeMs          = 0;
      bool                      activeThisFrame = false;
      Tempest::StorageBuffer    noTrace; // bound while there is no water solver
      } wet;

    struct {
      bool                      texReady           = false;
      Tempest::StorageImage     fluidTex; // 1024x1024 RGBA8 curl-advected fluid filaments & normals
      Tempest::StorageImage     foamTex;  // 1024x1024 RGBA8 lacy spider-web bubble foam & normals
      bool                      flipbookLoaded     = false;
      bool                      flipbookReady      = false;
      bool                      lastFlipbookActive = false;
      const Tempest::Texture2d* surgePos           = nullptr;
      const Tempest::Texture2d* surgeNeg           = nullptr;
      const Tempest::Texture2d* surgeMv            = nullptr;
      const Tempest::Texture2d* boilPos            = nullptr;
      const Tempest::Texture2d* boilNeg            = nullptr;
      const Tempest::Texture2d* boilMv             = nullptr;
      uint64_t                  lastSimTick        = 0;
      uint32_t                  frameIdx           = 0;
      } wfRes;

    struct {
      uint64_t                  lastSimTick        = 0;
      } riverRes;

    Grading::Params             prepGrading;
    float                       prepIndoorWarmth = 0.f;

    Tempest::TextureFormat    shadowFormat  = Tempest::TextureFormat::Depth16;
    Tempest::TextureFormat    zBufferFormat = Tempest::TextureFormat::Depth16;
    Tempest::CommandBuffer    asyncComputeCmd[ResourceTypes::MaxFramesInFlight];

    Shaders&                  shaders = Shaders::inst(false);
    bool                      lightingWarmupStarted = false;
    BloodDecals               blood;
    WorldDecals               worldDecals;
  };
