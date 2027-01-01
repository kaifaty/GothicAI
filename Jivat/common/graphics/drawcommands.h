#pragma once

#include <Tempest/RenderPipeline>
#include <Tempest/StorageBuffer>
#include <Tempest/Texture2d>
#include <array>
#include <iosfwd>
#include <memory>
#include <vector>

#include "resourcetypes.h"
#include "graphics/encodebatch.h"
#include "graphics/visbuffer.h"
#include "sceneglobals.h"

class VisualObjects;
class DrawBuckets;
class DrawClusters;
class TreeBoughRender;

class DrawCommands {
  public:
    // Meshlet-page pairs the VSM visibility pass may emit a frame: VSM_MAX_MESHLETS in vsm_common.glsl
    static constexpr uint32_t VsmMaxMeshlets = 512*1024;
    // workgroups of vsm_cull_meshlets.comp: each takes the candidates one after another
    static constexpr uint32_t VsmCullGroups  = 2048;
    static uint32_t vsmPairCap(); // VsmMaxMeshlets, or JIVAT_VSM_PAIRS for a study
    // Everything but the grid for WaterSolver::drawSurface and FarRiver::draw.
    static void bindWaterSurface(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const SceneGlobals& scene);
    // the sun's virtual shadow map for a forward-lit draw, or the 1x1x1 table that sends it to the cascades
    static void bindSunVsm(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const SceneGlobals& scene,
                           uint32_t tblSlot, uint32_t atlasSlot);

    enum Type : uint8_t {
      Landscape,
      Static,
      Movable,
      Animated,
      Pfx,
      Morph,
      };
    static uint32_t hiddenTypes; // debug (test bench): a bit per Type that is not drawn
    static bool     hidePfxObjects; // debug (test bench), `view hide pfx` only: the particles of PfxObjects too

    enum class HistoryDraw : uint8_t { Off, Unfiltered, Early, EarlyVerify, Filtered };
    enum class VsmPassMode : uint32_t { All = 0, StaticDirty = 1, DynamicOverlay = 2 };
    static bool treeHistoryEnabled();

    struct DrawCmd {
      const Tempest::RenderPipeline* pMain        = nullptr;
      const Tempest::RenderPipeline* pShadow      = nullptr;
      const Tempest::RenderPipeline* pVsm         = nullptr;
      const Tempest::RenderPipeline* pHiZ         = nullptr;
      const Tempest::RenderPipeline* pHistoryGBuffer = nullptr;
      const Tempest::RenderPipeline* pHistoryDepth   = nullptr;
      const Tempest::RenderPipeline* pHistoryVerify  = nullptr;
      Type                           type         = Type::Landscape;

      Material::AlphaFunc            alpha        = Material::Solid;
      uint32_t                       firstPayload = 0;
      uint32_t                       maxPayload   = 0;

      // bindfull only
      uint32_t                       bucketId        = 0;
      uint32_t                       pipeSortKey     = 0;
      bool                           skinVisEligible = false;

      bool                           isForwardShading() const;
      bool                           isShadowmapRequired() const;
      bool                           isSceneInfoRequired() const;
      bool                           isTextureInShadowPass() const;
      bool                           isBindless() const;
      bool                           isMeshShader() const;
      };

    DrawCommands(VisualObjects& owner, DrawBuckets& buckets, DrawClusters& clusters, const SceneGlobals& scene);
    ~DrawCommands();

    const DrawCmd& operator[](size_t i) const { return cmd[i]; }

    void     commit(Tempest::Encoder<Tempest::CommandBuffer>& cmd);
    uint16_t commandId(const Material& m, Type type, uint32_t bucketId, bool shadowOnly = false);
    void     addClusters(uint16_t cmdId, uint32_t meshletCount);
    void     setStreamingPayload() { streamingPayload=true; }
    void     setPendingPayload(size_t count) { pendingPayload=count; }
    void     addBough(const StaticMesh& mesh, uint32_t cluster, uint16_t main, uint16_t impostor,
                      uint32_t first, uint32_t count);
    void     removeBough(uint32_t cluster);
    void     setBoughTransform(uint32_t cluster, const Tempest::Matrix4x4& transform);

    void     visibilityPass(Tempest::Encoder<Tempest::CommandBuffer>& cmd, int pass, bool history = false,
                            bool visBufferActive = false, bool skipVisEligible = false);
    void     cullVisBufferPass1(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const Tempest::Texture2d* prevHiZ);
    void     cullVisBufferPass2(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const Tempest::Texture2d* hiZ = nullptr);
    void     visibilityStats(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId);
    void     writeTreeOcclusionDecisions(std::ostream& out);
    void     visibilityVsm(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const Tempest::StorageBuffer* geometryStats,
                           const Tempest::StorageBuffer* vsmPageListOverride = nullptr,
                           VsmPassMode mode = VsmPassMode::All,
                           const Tempest::StorageBuffer* vsmStaticDirtyInd = nullptr);
    uint32_t clusterCount() const;

    void     drawHiZ(Tempest::Encoder<Tempest::CommandBuffer>& cmd);
    void     drawCommon(Tempest::Encoder<Tempest::CommandBuffer>& cmd, SceneGlobals::VisCamera viewId, Material::AlphaFunc func,
                        HistoryDraw history = HistoryDraw::Off, uint32_t skipSkinnedVisBeforeCmdId = 0u);
    bool     hasSkinnedVisCmds(uint32_t hidden = 0u) const;
    uint32_t collectSkinnedVisCmds(std::vector<VisBuffer::SkinnedVisCmd>& out, uint32_t maxClusters,
                                   uint32_t hidden, uint32_t& outTotalMaxClusters) const;
    const Tempest::StorageBuffer& mainIndirectSsbo() const { return views[SceneGlobals::V_Main].indirectCmd; }
    const Tempest::StorageBuffer& mainPayloadSsbo()  const { return views[SceneGlobals::V_Main].visClusters; }

    bool prepareHistory(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const Tempest::Texture2d& winners, uint8_t fId);
    bool hasHistory() const { return history.previousCount!=0; }
    void classifyHistory(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const Tempest::Texture2d& depth,
                         float depthRoundoff, bool late, bool reset);
    void prepareHistoryPayload(bool replayHiZ);
    void compactHistory(Tempest::Encoder<Tempest::CommandBuffer>& cmd, bool early);
    void finishHistory(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const Tempest::Texture2d& winners, uint8_t fId);
    void finishBoughVisibility(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId, bool late);
    bool hasPendingBoughExpansion() const { return boughHistoryToken!=0; }
    bool diagnoseBoughVisibility(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId, const Tempest::Texture2d& depth,
                                  const Tempest::Matrix4x4& viewProject, bool verify, uint64_t stamp);
    const Tempest::StorageBuffer& historyStatus() const { return history.status; }
    uint32_t historyClusterCount() const;

    void     drawVsm(Tempest::Encoder<Tempest::CommandBuffer>& cmd,
                     const Tempest::StorageBuffer* vsmPageListOverride = nullptr);

  private:
    enum TaskLinkpackage : uint8_t {
      T_Scene      = 0,
      T_Payload    = 1,
      T_Instance   = 2,
      T_Bucket     = 3,
      T_Indirect   = 4,
      T_Clusters   = 5,
      T_Lights     = 6,
      T_HiZ        = 7,
      T_VsmPages   = 8,
      T_CmdOffsets = 9,
      T_Order      = T_Lights, // visibility_pass*_ordered.comp: the clusters in their canonical order
      };

    enum UboLinkpackage : uint8_t {
      L_Scene      = 0,
      L_Payload    = 1,
      L_Instance   = 2,
      L_Pfx        = L_Instance,
      L_Bucket     = 3,
      L_Ibo        = 4,
      L_Vbo        = 5,
      L_Diffuse    = 6,
      L_Sampler    = 7,
      L_Shadow0    = 8,
      L_Shadow1    = 9,
      L_MorphId    = 10,
      L_Morph      = 11,
      L_SceneClr   = 12,
      L_GDepth     = 13,
      L_CmdOffsets = 14,
      L_Normal     = 15,
      L_Orm        = 16,
      L_FogLut     = 17,
      L_FogLutMs   = 18,
      L_WaterSurface     = L_FogLut,   // the solver's surface (landscape's water)
      L_WaterSurfaceFlow = L_FogLutMs, // its slope and velocity (WaterSolver::drawSurface)
      L_WaterSurfaceFoam = L_Normal,   // its foam
      L_VsmPageTbl = 19,
      L_VsmPageAtlas = 20,
      L_InstancePrev = 21, // the instance buffer after the previous frame (motion vectors, G-buffer pass)
      L_FogOcc     = 22, // the sun's bits along the ray of the fog (fog3d.comp), for the fog of translucent under GI
      L_FarRiver   = L_FogOcc, // the rivers beyond the solver's window (landscape's water and FarRiver::draw)
      L_FringeMain   = 23, // the fringe's maps without bindless (material_projection.glsl); with it, in the arrays
      L_FringeNormal = 24,
      L_FringeOrm    = 25,
      L_GrassBorder    = 26, // the meadows' borders with a verge, bindless only (shader/grass/grass_border.glsl)
      L_LandscapeSeam  = 27, // natural terrain 3D seam grid, bindless landscape G-buffer (shader/materials/landscape_blend.glsl)
      L_WaterfallFluid  = 28, // 1024x1024 GPU-generated curl-advected fluid filament & normal map
      L_WaterfallFoam   = 29, // 1024x1024 GPU-generated lacy spider-web bubble foam & normal map
      L_PlantSurface    = L_WaterfallFluid, // the solver's surface under water plants (opaque and shadow passes, aquatic_flora.glsl)
      L_PlantFlow       = L_WaterfallFoam,  // its slope and velocity
      L_WaterOptics     = 31, // the colour of the world's water by place (landscape's water, WaterSolver::drawSurface, FarRiver::draw)
      L_ClusterPagePool = 30, // Fixed-cap 64 KiB compressed cluster page pool (Nanite Phase 1.3)
      L_EnvField       = 26, // 128x128 RGBA8 ElementalField clipmap (WATER/FORWARD only; disjoint with GBUFFER-only L_GrassBorder)
      L_RiverFlow      = 23, // 128x128 RGBA8 LOD1 river flow/rapids map (WATER only; disjoint with GBUFFER L_FringeMain)
      L_RiverSim       = 24, // 256x256 RGBA16F LOD0 2.5D wave/wake sim (WATER only; disjoint with GBUFFER L_FringeNormal)
      L_WaterParams    = L_InstancePrev, // 21: WaterParams[] SSBO (WATER/WATERFALL only; disjoint with GBUFFER_MOTION)
      L_WaterVat       = L_FringeMain,   // 23: RGBA16 ST-FLIP VAT array (WATERFALL vertex only; disjoint with GBUFFER/WATER)
      L_Irradiance     = L_FringeOrm,    // 25: sky irradiance LUT 3x2 RGBA32F (FORWARD/WATER/WATERFALL frag; disjoint with GBUFFER)
      L_VsmPages        = L_Shadow0,
      L_Lights          = L_Shadow1,
      L_TreePoseInstMap = L_MorphId,       // T_OBJ non-bough-cards only (disjoint with Morph)
      L_TreePoseMeta    = L_Morph,         // T_OBJ non-bough-cards only (disjoint with Morph)
      L_TreePoses       = L_LandscapeSeam, // T_OBJ non-bough-cards only (disjoint with Landscape)
      };

    struct IndirectCmd {
      uint32_t vertexCount   = 0;
      uint32_t instanceCount = 0;
      uint32_t firstVertex   = 0;
      uint32_t firstInstance = 0;
      uint32_t writeOffset   = 0;
      };

    struct View {
      SceneGlobals::VisCamera viewport = SceneGlobals::V_Main;
      Tempest::StorageBuffer  visClusters, indirectCmd;
      Tempest::StorageBuffer  vsmClusters;
      };

    bool                     isViewEnabled(SceneGlobals::VisCamera v) const;
    void                     prepareOrderedClusters();
    void                     selectClusterLodCut(Tempest::Encoder<Tempest::CommandBuffer>& cmd);
    const Tempest::StorageBuffer& activeClusterCut() const;

    struct PassBindState {
      const Tempest::RenderPipeline* boundPipeline        = nullptr;
      uint32_t                       boundBucketId        = uint32_t(-1);
      Tempest::Texture2d             boundDiffuse;
      int8_t                         boundSamplerIsShadow = -1;
      bool commonBound        = false;
      bool bindlessGeoBound   = false;
      bool bindlessTexBound   = false;
      bool bindlessMapsBound  = false;
      bool bindlessMorphBound = false;
      bool shadowBound        = false;
      bool sceneInfoBound     = false;
      bool waterfallBound     = false;
      bool riverBound         = false;
      bool fogBound           = false;
      bool surfaceBound       = false;
      bool plantBound         = false;
      bool landscapeBound     = false;
      bool treePoseBound      = false;
      };

    struct BindTarget;
    static void              bindWaterfallMaps(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const SceneGlobals& scene);
    static void              bindRiverMaps(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const SceneGlobals& scene);
    void                     setBindingsImpl(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const BindTarget& cx,
                                             SceneGlobals::VisCamera viewId, const Tempest::StorageBuffer& payload,
                                             PassBindState& st, const Tempest::StorageBuffer* vsmPageListOverride = nullptr);
    void                     setBindings(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const DrawCmd& cx,
                                         SceneGlobals::VisCamera viewId, const Tempest::StorageBuffer& payload,
                                         PassBindState& st,
                                         const Tempest::StorageBuffer* vsmPageListOverride = nullptr);
    void                     setBindings(Tempest::Encoder<Tempest::CommandBuffer>& cmd,
                                         const EncodeBatchOpt::BakedDrawEntry& cx,
                                         SceneGlobals::VisCamera viewId, const Tempest::StorageBuffer& payload,
                                         PassBindState& st,
                                         const Tempest::StorageBuffer* vsmPageListOverride = nullptr);
    void                     sampleHistory(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const Tempest::Texture2d& owners, uint32_t phase);

    VisualObjects&           owner;
    DrawBuckets&             buckets;
    DrawClusters&            clusters;
    const SceneGlobals&      scene;
    size_t                   maxPayload = 0;
    size_t                   pendingPayload = 0;
    bool                     streamingPayload = false;
    size_t                   visibilityBytes() const;

    std::vector<DrawCmd>     cmd;
    std::vector<DrawCmd*>    ord;
    bool                     cmdDurtyBit = false;
    View                     views[SceneGlobals::V_Count];

    // Published draw state of the frame being recorded: tick writes cmd/ord, recording reads cur.
    // Rebuilt at commit only when the commands or the cluster count changed; otherwise reused.
    struct Pub {
      std::vector<DrawCmd>                     cmd;
      std::vector<const DrawCmd*>              ord;
      EncodeBatchOpt::BakedDrawTable           baked;
      std::array<EncodeBatchOpt::BakedSlice,2> shadowSlices = {};
      size_t                                   maxPayload   = 0;
      size_t                                   pendingPayload = 0;
      size_t                                   clusterCount = 0;
      bool                                     hasLevels    = false;
      bool                                     batchBuilt   = false;
      bool                                     treeHistory  = false;
      };
    std::shared_ptr<Pub>     pub;
    const Pub*               cur = nullptr;
    bool                     pubDirty = true;
    void                     publish();

    const Tempest::StorageBuffer& historyPayload() const;

    struct HistoryCommand {
      uint32_t first, blocks, flags, stride;
      bool operator==(const HistoryCommand&) const = default;
      };
    static_assert(sizeof(HistoryCommand)==4*sizeof(uint32_t));
    struct {
      View view;
      std::vector<HistoryCommand> uploadedCommands;
      Tempest::StorageBuffer commands, blocks, compactScratch, status, stats, counts[2];
      Tempest::StorageBuffer read[ResourceTypes::MaxFramesInFlight];
      bool written[ResourceTypes::MaxFramesInFlight] = {};
      bool dirty = true;
      uint32_t groupCount = 0;
      uint32_t previousCount = 0;
      uint32_t readIndex = 0;
      } history;

    const bool               vsmSupported;

    // bench `deterministic on`: cluster ids sorted by what they draw, not by the order they were allocated in
    std::vector<uint32_t>    orderIds, orderNext;
    bool                     pubOrdered = false;
    Tempest::StorageBuffer   orderSsbo;
    Tempest::StorageBuffer   treeOcclusionDecisions;
    Tempest::StorageBuffer   vsmIndirectCmd;
    Tempest::StorageBuffer   vsmCandidates; // vsm_visibility_pass.comp: a cluster and a page entry, for the meshlets' pass
    Tempest::StorageBuffer   vsmDispPatches;
    Tempest::StorageBuffer   vsmDispPatchInd;
    Tempest::StorageBuffer   vsmDispPatchIndZero;
    uint32_t                 vsmDispPatchCap = 0;
    // Shared per-frame cluster LOD cut (cluster_lod_cut.comp), read by HiZ, main, shadow and VSM visibility passes.
    Tempest::StorageBuffer   clusterCut, noClusterCut;
    Tempest::StorageBuffer   cmdCapsGpu;

    // the frame profile's counters of the main view (visibility_stats.comp): the GPU's sums, and per frame slot their
    // host-visible copy and whether it holds a frame not read yet
    Tempest::StorageBuffer   statsSum;
    Tempest::StorageBuffer   statsRead[ResourceTypes::MaxFramesInFlight];
    bool                     statsWritten[ResourceTypes::MaxFramesInFlight] = {};
    std::unique_ptr<TreeBoughRender> liveBoughs;
    TreeBoughRender*         boughs = nullptr; // published at commit, before recording
    bool                     boughExpanded = false;
    uint32_t                 boughHistoryToken = 0;
    friend class TreeBoughRender;
  };
