#pragma once

#include <iosfwd>

#include "engineconstants.h"
#include "resourcetypes.h"
#include "drawbuckets.h"
#include "drawclusters.h"
#include "drawcommands.h"
#include "instancestorage.h"
#include "meshlevels.h"
#include "objectentries.h"
#include "texturescreendemand.h"

#include <array>
#include <atomic>
#include <filesystem>
#include <unordered_set>
#include <map>
#include <mutex>
#include <optional>
#include <span>

namespace Tempest { class Painter; }
class SceneGlobals;
class Camera;
class Frustrum;
class RtScene;
class Landscape;
class Sky;
class AnimMesh;
class ChunkResidency;

class VisualObjects final {
  public:
    struct MorphSample {
      uint32_t frame0 = 0, frame1 = 0;
      float alpha = 0, intensity = 0;
      };

    class Item final {
      public:
      Item()=default;
      Item(VisualObjects& owner,size_t id)
          :owner(&owner),id(id){}
      Item(Item&& obj):owner(obj.owner),id(obj.id){
        obj.owner=nullptr;
        obj.id   =0;
        }
      Item& operator=(Item&& obj) {
        std::swap(obj.owner,owner);
        std::swap(obj.id,   id);
        return *this;
        }
      ~Item() {
        if(owner)
          owner->free(this->id);
        }

      bool     isEmpty() const { return owner==nullptr; }

      void     setObjMatrix(const Tempest::Matrix4x4& mt);
      void     setObjMatrix(const Tempest::Matrix4x4& mt, const Tempest::Vec3& texturePosition);
      void     setTexturePosition(const Tempest::Vec3& position);
      // An owner placed by a position (spatial: an NPC, an item, a mobsi; not spatial: the hero's, always whole).
      // Returns how far, in centimetres, it may move from `position` before a call can change its demand: the margin
      // of its exponent, or the edge of its chunk; infinity when not spatial.
      float    setTextureOwner(const Tempest::Vec3& position, bool spatial);
      void     setTextureCategory(ResourceTypes::TextureCategory category);
      void     setAsGhost  (bool g);
      void     setFatness  (float f);
      void     setWind     (asset::AnimationType m, float intensity);
      void     setRootSlope(uint32_t packedSlope);
      void     setVisible  (bool visible);
      // Two vec4 entries (local position, local normal) per packed vertex.
      void     setDeformation(const std::vector<Tempest::Vec4>& vertices);
      // The same for the packed vertices [first, first+count) only: the object reads no others (vertexRange).
      // With the same range as before only the vertices [changedFirst, changedEnd) of the mesh are written.
      void     setDeformation(const Tempest::Vec4* vertices, size_t count, uint32_t first,
                              uint32_t changedFirst, uint32_t changedEnd);
      // Dynamic facial wrinkle-zone weights [0..1]^4 from FaceRig::wrinkleWeights() (graphics/skinwrinkle.h).
      void     setWrinkles(const Tempest::Vec4& weights);
      // the packed vertices of the mesh this object draws: [first, end)
      std::pair<uint32_t,uint32_t> vertexRange() const;
      void     startMMAnim (std::string_view anim, float intensity, uint64_t timeUntil, bool freeOnly = false);
      void     setMMShape  (std::string_view anim, uint32_t frame0, uint32_t frame1, float alpha, float intensity);
      float    morphWeight (std::string_view anim);  // as shown now: intensity and fade
      MorphSample morphSample(std::string_view anim, uint64_t tick) const;

      const Material&    material() const;
      const Bounds&      bounds()   const;
      Tempest::Matrix4x4 position() const;
      const StaticMesh*  mesh()     const;
      std::pair<uint32_t,uint32_t> meshSlice() const;
      uint32_t           bucketId() const;

      private:
      friend class VisualObjects;
      VisualObjects* owner = nullptr;
      size_t         id    = 0;
      };

    VisualObjects(const SceneGlobals& globals, const std::pair<Tempest::Vec3, Tempest::Vec3>& bbox);
    ~VisualObjects();

    // Keep a complete static placement or fall back to ordinary release.
    static bool setStaticActive(std::span<Item> parts, bool active);

    // Only the owner thread builds a cell. Keep a bounded working set and
    // finish before handing control back to the component queue.
    class StaticBatch {
      public:
        StaticBatch(VisualObjects& scene, size_t count);
        ~StaticBatch();
        StaticBatch(const StaticBatch&)=delete;
        void activate();

      private:
        friend class VisualObjects;
        InstanceStorage::Id allocate();
        VisualObjects& scene;
        size_t remaining, available=0, size=0;
        std::array<InstanceStorage::Id,32> slots;
        std::array<size_t,128> ids;
        std::array<bool,128> toggle{};
        // Only canonical submesh materials of live draws in this batch.
        std::array<const Material*,128> sources;
        std::array<uint8_t,64> lookup{};  // index into ids plus one
      };

    Item   get(const StaticMesh& mesh, const Material& mat, size_t iboOffset, size_t iboLength, bool staticDraw,
               uint32_t subIndex = uint32_t(-1), const Tempest::Matrix4x4* placement = nullptr);
    Item   get(const AnimMesh& mesh,   const Material& mat, size_t iboOff, size_t iboLen, const InstanceStorage::Id& anim);
    // texturePosition: a landscape package's chunk; texel: its triangles' UV density and world bounds
    Item   get(const StaticMesh& mesh, const Material& mat, size_t iboOff, size_t iboLen, const PackedMesh::Cluster* cluster, DrawCommands::Type type,
               const Tempest::Vec3* texturePosition = nullptr, const TexelDensity* texel = nullptr,
               std::span<const PackedMesh::ClusterLevel> levels = {}, uint32_t pagedMaterial = uint32_t(-1),
               bool deferLandscapeDemand = false);
    // All Items referencing the mesh must have been released first.
    void   invalidate(const StaticMesh& mesh);
    void   setTextureResidency(ChunkResidency* residency);
    // Evaluates the owners whose distance demand is due at the residency's view; `flush`: all of them, without
    // the frame budget (before the first frame's synchronous texture loading).
    void   updateTextureView(bool flush = false);
    // OPENGOTHIC_TEXTURE_DUMP (texturedump.h): every texture owner, as CSV
    void   dumpTextureOwners(const std::filesystem::path& file) const;
    // OPENGOTHIC_TEXTURE_DUMP: a line a second with the demand work done since the last one
    void   reportTextureCensus();
    // Queue entries dropped because their owner is past the end of `objects`: by the due loop, by the compaction.
    // For gothic-material-texture-test.
    std::pair<uint64_t,uint64_t> textureQueueDroppedPastEnd() const;
    bool   textureChunkActive(const Tempest::Vec3& position) const;
    ChunkResidency* textureResidencyManager() const;

    InstanceStorage::Id alloc(size_t size);
    bool                realloc(InstanceStorage::Id& id, size_t size);
    auto                instanceSsbo() const -> const Tempest::StorageBuffer&;
    // instanceMem as it was after the previous commit, or instanceSsbo() while history is off
    auto                instanceSsboPrev() const -> const Tempest::StorageBuffer&;
    void                setInstanceHistory(bool enabled);

    const DrawClusters& clusters()     const { return clustersMem; }
    const DrawCommands& drawCommands() const { return drawCmd; }
    const DrawBuckets&  drawBuckets()  const { return bucketsMem; };
    uint64_t            vsmStaticRev() const { return vsmStaticRev_.load(std::memory_order_relaxed); }

    // Changes since the last sun cache update. Water alone advances rev without adding bounds.
    struct VsmChanges {
      uint64_t from = 0, rev = 0;
      bool     full = false, hasBounds = false;
      double   lo[3] = {}, hi[3] = {};
      };
    VsmChanges takeVsmChanges() const;

    void preFrameUpdate (uint8_t fId);
    void prepareGlobals (Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId);
    void postFrameupdate();

    void visibilityPass (Tempest::Encoder<Tempest::CommandBuffer>& cmd, int pass, bool history = false,
                         bool visBufferActive = false, bool skipVisEligible = false);
    DrawCommands&       treeHistoryCommands()       { return drawCmd; }
    const DrawCommands& treeHistoryCommands() const { return drawCmd; }
    void visibilityStats(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId);
    void writeTreeOcclusionProbe(std::ostream& out, std::ostream& decisions);
    // the selected level and the bounds of every tree with levels, a line each; the probe above has them too
    void writeTreeLevels(std::ostream& out);
    void visibilityVsm  (Tempest::Encoder<Tempest::CommandBuffer>& cmd, const Tempest::StorageBuffer* geometryStats,
                         const Tempest::StorageBuffer* vsmPageListOverride = nullptr,
                         DrawCommands::VsmPassMode mode = DrawCommands::VsmPassMode::All,
                         const Tempest::StorageBuffer* vsmStaticDirtyInd = nullptr);
    uint32_t vsmClusterCount() const { return drawCmd.clusterCount(); }

    void drawMultiply   (Tempest::Encoder<Tempest::CommandBuffer>& cmd);
    void drawTranslucent(Tempest::Encoder<Tempest::CommandBuffer>& cmd);
    bool hasVisibleWater(const Frustrum& fr);
    void drawWater      (Tempest::Encoder<Tempest::CommandBuffer>& cmd);
    void drawGBuffer    (Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId, DrawCommands::HistoryDraw history,
                         uint32_t skipSkinnedVisBeforeCmdId = 0u);
    enum class BenchImpostors { Auto, Force, Off };
    static BenchImpostors benchImpostors;
    enum class BenchShadowLevels { Auto, On, Off, Full };
    static BenchShadowLevels benchShadowLevels;
    static std::optional<float> benchShadowNearPx;
    void logVsmShadowProbe(uint64_t frameNo) const;
    void drawShadow     (Tempest::Encoder<Tempest::CommandBuffer>& cmd, int layer);
    void drawVsm        (Tempest::Encoder<Tempest::CommandBuffer>& cmd,
                         const Tempest::StorageBuffer* vsmPageListOverride = nullptr);
    void drawHiZ        (Tempest::Encoder<Tempest::CommandBuffer>& cmd);

    // The objects marked since the last frame into their slots of `out`, then the frame's upload and TLAS build
    void updateRtScene(RtScene& out, Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId);
    // A BLAS of a Landscape in the ray scene: its solid or alpha-tested submeshes (RtScene::isMergedLandscape), a
    // geometry each. Like an object it takes its slot at the next frame; until that frame frees the slot, the BLAS and
    // the buffers of `geom` outlive freeRtLandscape (Resources::recycle).
    size_t addRtLandscape(const Tempest::AccelerationStructure& blas, Material::AlphaFunc alpha,
                          std::vector<RtScene::Geometry> geom);
    void   setRtLandscapeVisible(size_t id, bool visible);
    void   freeRtLandscape(size_t id);

    void dbgClusters(Tempest::Painter& p, Tempest::Vec2 wsz);

  private:
    struct InstanceDesc {
      void setPosition(const Tempest::Matrix4x4& m) {
        for(int i=0; i<4; ++i)
          for(int r=0; r<3; ++r)
            pos[i][r] = m.at(i,r);
        }
      float    pos[4][3] = {};
      float    fatness   = 0;
      uint32_t animPtr   = 0;
      uint32_t deformPtr = 0; // a static tree with a bough hierarchy: its level band (treelevelband.h)
      uint32_t deformCount = 0;
      };
    struct MorphDesc;
    struct MorphData;

    // A morph anim fades in from timeStart and out until timeUntil, at the speeds of its mesh (the original
    // engine's blend in/out: a face comes and goes in about a second); one face replacing another on the
    // same layer fades in while the other fades out
    struct MorphAnim {
      size_t   id        = 0;
      uint64_t timeStart = 0;
      uint64_t timeUntil = 0;
      float    intensity = 0;
      bool     manual    = false;  // frames set by the owner (setMMShape) instead of played in time
      uint32_t frame0    = 0;
      uint32_t frame1    = 0;
      float    alpha     = 0;
      };

    static constexpr uint8_t NoLevels = 0xFF;

    struct Object {
      bool     isEmpty() const { return cmdId==uint16_t(-1); }

      Tempest::Matrix4x4  pos;
      InstanceStorage::Id objInstance;
      InstanceStorage::Id objMorphAnim;
      InstanceStorage::Id objDeform;
      uint32_t            deformCount = 0;
      uint32_t            deformFirst = 0;  // the packed vertex objDeform starts at
      uint32_t            wrinkleBits = 0;  // packed 4x7-bit wrinkle weights (SkinWrinkle::packWeights)

      DrawCommands::Type  type      = DrawCommands::Type::Landscape;
      uint32_t            iboOff    = 0;
      uint32_t            iboLen    = 0;
      uint32_t            animPtr   = 0;
      uint32_t            rootSlope = 0;
      DrawBuckets::Id     bucketId;
      uint16_t            cmdId     = uint16_t(-1);
      uint16_t            impostorShadowCmd = uint16_t(-1);
      uint16_t            pagedMainCmdId    = uint16_t(-1);
      uint32_t            pagedInstanceId   = uint32_t(-1);
      uint32_t            pagedPayloadReserve = 0;
      uint32_t            clusterId = 0;
      uint32_t            clusterCount = 1;
      uint64_t            timeShift = 0;

      Material::AlphaFunc alpha = Material::Solid;
      MorphAnim           morphAnim[MaxMorphLayers];
      asset::AnimationType wind        = asset::AnimationType::NONE;
      float               windIntensity = 0;
      float               fatness       = 0;
      uint32_t            strandMeshlets = 0;    // strands: the first meshlets of the list that are drawn now; 0: not strands
      float               strandWider    = 1;    // ...and how much wider each strand is for the ones left out
      uint8_t             strandLevel    = 0;    // ...the level: 2^(-level/8) of the list
      bool                tree           = false; // a tree in the wind: its sphere follows the wind's fade
      uint16_t            treeFade       = 0;     // ...the fade its sphere is grown by now (preFrameUpdateTrees)
      // the fade's interval cache (foliagefadeinterval.h): the distance range where treeFade holds and the pixel scale
      // it was derived with; empty when its size has changed. treeEntry: its place in treeEntries
      float               fadePx         = -1;
      float               fadeLo         = 0;
      float               fadeHi         = 0;
      uint32_t            treeEntry      = 0;
      uint8_t             levelSub       = NoLevels; // its submesh of a mesh with levels of detail (meshlevels.h)
      MeshLevels::Selection level;                // ...the stage selected for this instance, 0 the mesh itself
      uint8_t             shadowLevel    = 0;
      uint8_t             shadowProbeLevel = 0;
      // A tree with a bough hierarchy (treelevelband.h): the second cluster, its instance and command for the coarser
      // side of a level band, the meshlets reserved for it, and the band word of the object's own instance
      uint32_t            bandCluster    = uint32_t(-1);
      InstanceStorage::Id bandInstance;
      uint16_t            bandCmd        = uint16_t(-1);
      uint32_t            bandReserve    = 0;
      uint32_t            bandWord       = 0;
      // the level selection cache (preFrameUpdateLevels): the scene key and transform stamp of the last full
      // selection, the deform count it was computed with, the heights the band replay takes, and the squared
      // distance interval mirror (meshlevelinterval.h); levelEntry: its place in levelEntries;
      // posStamp grows at setObjMatrix/setAsGhost
      uint32_t            posStamp       = 0;
      uint32_t            levelEntry     = 0;
      uint64_t            lodKey         = 0;
      uint32_t            lodDeform      = 0;
      float               lodHeight      = 0;
      float               lodShadowHeight = 0;
      float               lodLoSq        = 1.f;
      float               lodHiSq        = 0.f;
      bool                clusterLod     = false;
      bool                isGhost       = false;
      bool                visible       = true;
      bool                retained      = false;
      bool                vsmDynamic    = false;
      ResourceTypes::TextureCategory textureCategory = ResourceTypes::TextureCategory::Dynamic;
      bool                textureDemand = false;
      bool                textureChunkRegistered = false;
      bool                textureChunkedLandscape = false;
      bool                textureWorldOwner = false;
      ResourceTypes::TextureNeed textureNeed;
      // Measured on screen (texeldensity.h): a static mesh's submesh in mesh space, a landscape package's material in
      // the world. textureTexel: in the world, where a static one was last placed (textureAnchor, its position).
      bool                textureMeasured = false;
      bool                texturePlaced = false;
      bool                textureScheduled = false;
      uint32_t            textureSlot = 0;  // position in the registered chunk's dense id list
      uint64_t            textureStamp = 0;     // of its entry in textureScreen
      TexelDensity        textureLocal;
      TexelDensity        textureTexel;
      // An owner placed by a position (textureWorldOwner): a sphere of this radius around texturePosition, centimetres;
      // -1 for bounds from textureTexel.
      float               textureRadius = -1;
      float               textureScale  = 1;   // the scale of pos it was placed with
      // How far it may move from texturePosition without calling back (setTextureOwner), centimetres: set only by its
      // own calls; its evaluations measure to the sphere grown by it.
      float               textureReach  = 0;
      Tempest::Vec3       textureAnchor;
      float               textureAxes[3][3] = {};  // the axes of pos it was placed with
      Tempest::Vec3       texturePosition;
      std::pair<int32_t,int32_t> textureChunk;
      uint32_t            rtSlot  = RtScene::NoSlot;  // its slot of the ray scene
      bool                rtDirty = false;            // in rtDirty: the slot takes the state at the next frame
      };

    void     preFrameUpdateWind();
    void     preFrameUpdateMorph();
    void     preFrameUpdateStrands();
    void     preFrameUpdateTrees();
    void     preFrameUpdateLevels();
    void     refreshLevelIds();
    void     treeMoved(Object& obj, const Tempest::Matrix4x4& to); // ahead of the change of obj.pos
    void     treeFadeLost(Object& obj);
    void     setImpostorShadow(Object& obj, bool enable);
    // The level bands of a tree with a bough hierarchy (visualobjects_levelband.cpp)
    void     allocLevelBand(Object& obj);
    void     freeLevelBand(Object& obj);
    uint32_t updateLevelBand(Object& obj, float height, float shadowHeight, bool shadowLevels, bool fullShadows,
                             MeshLevels::Selection& level, uint8_t& shadowLevel, bool& shadowCoarse);
    // Builds the impostor instances of impostorDraws and uploads impostorBuffer[fId]; drawImpostors reads only
    // the published runs and the buffer
    void     prepareImpostors(uint8_t fId);
    void     drawImpostors(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId, bool history);
    // the meshlets the object's cluster draws while visible: [first, first+count) of its bucket's mesh
    std::pair<uint32_t,uint32_t> drawnMeshlets(Object& obj);

    size_t   implAlloc();
    void     free(size_t id);
    // Callers hold textureSync across changes to owners and chunk membership.
    void     detachTextureChunk(Object& object);
    friend class Landscape;
    void     landscapeDemand(std::span<const Item> blocks, bool add);
    struct TextureBatch;
    void     updateTextureDemand(size_t id, TextureBatch* batch=nullptr);
    uint64_t textureBatchOwners=0, textureBatchGroups=0, textureBatchFlushes=0;
    void     setTextureDemand(Object& object, bool active);
    void     updateTextureFocus();
    bool     textureScreenOwner(const Object& object) const;
    // Bounds and density in the world from where the owner is (texturePosition, pos)
    void     placeTexture(Object& object);
    // An owner placed by a position whose matrix now scales by more than 5% otherwise than when it was placed (a body
    // registered before its pose is set): placed and evaluated again, its anchor and reach unchanged
    void     updateTextureScale(size_t id);
    // An owner placed by a position: measured to its sphere grown by its reach
    TextureScreenDemand::Result evaluateTexture(const Object& object) const;
    // the distance class it registered with its exponent, NoClass before it had one
    static uint32_t textureClass(const Object& object);
    // The reach of an owner placed by a position at its own evaluation (setTextureOwner); `moved`: it was registered
    // there already and moved past its previous reach
    float    textureAllowance(const Object& object, bool moved) const;
    // Metres from the nearer of the hero and the camera to its bounds; -1 without a density or a view
    double   textureDistance(const Object& object) const;
    void     scheduleTexture(Object& object, size_t id, double expiry);
    void     unscheduleTexture(Object& object);

    uint32_t clusterId(const PackedMesh::Cluster* cx, size_t firstMeshlet, size_t meshletCount, uint32_t bucketId,
                       uint16_t commandId, std::span<const PackedMesh::ClusterLevel> levels, uint32_t instanceId = uint32_t(-1));
    uint32_t clusterId(const DrawBuckets::Bucket& bucket, size_t firstMeshlet, size_t meshletCount, uint32_t bucketId, uint16_t commandId);

    void     startMMAnim(size_t i, std::string_view animName, float intensity, uint64_t timeUntil, bool freeOnly);
    void     setMMShape (size_t i, std::string_view animName, uint32_t frame0, uint32_t frame1, float alpha, float intensity);
    float    morphWeight(Object& obj, const MorphAnim& a);
    float    morphWeight(size_t i, std::string_view animName);
    auto     morphSlot  (Object& obj) -> MorphAnim&;
    void     setAsGhost(size_t i, bool g);

    void     updateInstance(size_t id, Tempest::Matrix4x4* pos = nullptr, bool skipClusterPos = false);
    static bool gpuWindEnabled();
    static uint32_t packGpuWind(asset::AnimationType mode, float intensity);
    bool     canUseGpuWind(Object& obj) const;
    void     syncWindState(size_t id);
    // Marks the object for the ray scene: its slot takes the object's state when the frame is built
    void     updateRtAs(size_t id);
    void     updateRtSlot(RtScene& out, Object& obj);
    uint64_t bumpVsmStaticRev() { return vsmStaticRev_.fetch_add(1u, std::memory_order_relaxed); }

    void     dbgDraw(Tempest::Painter& p, Tempest::Vec2 wsz, const Camera& cam, const DrawClusters::Cluster& cx);
    void     dbgDrawBBox(Tempest::Painter& p, Tempest::Vec2 wsz, const Camera& cam, const DrawClusters::Cluster& c);

    const SceneGlobals&        scene;
    std::atomic<uint64_t>      vsmStaticRev_{1u};
    mutable VsmChanges         pendingVsm; // protected by textureSync

    InstanceStorage            instanceMem;
    DrawBuckets                bucketsMem;
    DrawClusters               clustersMem;
    DrawCommands               drawCmd;

    struct WindEntry final {
      uint32_t      id        = 0;
      Tempest::Vec3 center;
      float         radius    = 0.f;
      bool          hasBounds = false;
      };

    StaticBatch*               staticBatch=nullptr;
    size_t                     retainedDraws=0, peakRetained=0, resumedDraws=0, toggles=0, ranges=0;
    // A view change can append thousands of draws. Keep live objects in place
    // when the slot table grows, preserving the dense IDs used by the GPU.
    struct ObjectSlots {
      static constexpr size_t PageSize=256;
      std::vector<std::vector<Object>> pages;
      size_t count=0;

      size_t size() const { return count; }
      Object& operator[](size_t id) { return pages[id/PageSize][id%PageSize]; }
      const Object& operator[](size_t id) const { return pages[id/PageSize][id%PageSize]; }
      size_t append();
      void trim();
      };
    ObjectSlots                objects;
    std::unordered_set<size_t> objectsWind;
    std::vector<WindEntry>     windEntries; // dense sorted cache of objectsWind + precomputed world bounds
    bool                       windEntriesDirty = true;
    std::unordered_set<size_t> objectsMorph;
    std::unordered_set<size_t> objectsStrand;
    std::unordered_set<size_t> objectsTree;
    std::unordered_set<size_t> objectsLevels;
    std::unordered_set<size_t> objectsWater;
    // Dense iteration caches of the two sets (reports/engine/2026-11-27-instance-management, next cycle): the sets
    // stay the membership truth; the sorted id vectors give the frame loops sequential access to objects[] instead
    // of a pointer chase through scattered set nodes and random object slots. Rebuilt only when membership changes.
    std::vector<size_t>      treeIds;
    std::vector<size_t>      levelsIds;
    std::vector<size_t>      waterIds;
    bool                     treeIdsDirty   = true;
    bool                     levelsIdsDirty = true;
    std::vector<ObjectEntries::Tree>  treeEntries;  // of treeIds, for treeEntriesPx
    std::vector<uint32_t>             treeMisses;   // the places in treeIds whose fade is not known to hold
    std::vector<ObjectEntries::Level> levelEntries; // of levelsIds
    std::vector<uint32_t>             levelMisses;  // the places in levelsIds whose interval is not known to hold
    float                             treeEntriesPx = -1;
    bool                     waterIdsDirty  = true;
    // the level cache's scene key: grows when any non-camera input of the preFrameUpdateLevels selection changes
    uint32_t               lodSceneKey = 1;
    static constexpr uint32_t LodShadowLevels = 1u, LodFullShadows = 2u, LodVsmStats = 16u; // of LodSceneInputs::flags
    struct LodSceneInputs {
      float    py      = 0;
      int      resY    = 0;
      float    cardScale = 1;
      float    nearPx  = 0;
      float    probePx = 0;
      uint32_t flags   = 0;
      bool operator==(const LodSceneInputs&) const = default;
      };
    LodSceneInputs         lodScenePrev;
    // The level of an object by its height on the screen, ahead of its band: reads the object, writes nothing.
    struct LevelPick {
      MeshLevels::Selection level;
      uint32_t              joint        = 0;
      float                 height       = 0;
      float                 shadowHeight = 0;
      uint8_t               shadowNear   = 0;
      uint8_t               previousNear = 0;
      uint8_t               shadowLevel  = 0;
      bool                  shadowCoarse = false;
      bool                  tree         = false;
      };
    std::vector<LevelPick>  levelPicks;
    LevelPick               pickObjectLevel(const Object& obj, const StaticMesh& mesh, const ObjectEntries::Level& at,
                                            const Tempest::Vec3& cam, bool canImpostor) const; // for the scene inputs of lodScenePrev
    struct ShadowProbe {
      uint32_t coarseTrees = 0, changedTrees = 0;
      uint64_t coarseMeshlets = 0, coarseTriangles = 0;
      uint64_t oldMeshlets = 0, oldTriangles = 0, newMeshlets = 0, newTriangles = 0;
      };
    ShadowProbe                shadowProbe;
    struct ImpostorInstance {
      float    transform[16];
      uint32_t info[4] = {};
      };
    static_assert(sizeof(ImpostorInstance)==80);
    std::vector<size_t>           impostorDraws;
    std::vector<ImpostorInstance> impostorInstances;
    Tempest::StorageBuffer       impostorBuffer[ResourceTypes::MaxFramesInFlight];
    // Published impostor runs of the frame being recorded (prepareImpostors): one per mesh, its instance range in
    // impostorBuffer[fId], the push and the texture handles by value (ref-counted), as DrawBuckets::BucketPub
    struct ImpostorPub {
      struct Push {
        Tempest::Vec4 centerRadius, halfExtent; // Push of impostor_common.glsl
        }                push;
      Tempest::Texture2d tex[3];
      size_t             first = 0, count = 0;
      bool               joint = false;
      };
    std::vector<ImpostorPub>      impostorPub[ResourceTypes::MaxFramesInFlight];
    std::vector<size_t>        objectsFree;
    mutable std::recursive_mutex textureSync;
    ChunkResidency*            textureResidency = nullptr;
    uint64_t                   textureSubscription = 0;
    uint64_t                   textureFocusSubscription = 0;
    uint64_t                   textureViewSubscription = 0;
    TextureScreenDemand        textureScreen;
    uint64_t                   textureStampNext = 0;
    struct TextureCensus {
      bool     enabled = false;
      uint64_t demandCalls = 0, placements = 0, moves = 0, evaluations = 0, stale = 0, compactions = 0, focusOwners = 0;
      uint64_t classes = 0;  // registrations from a distance class change with the same exponent
      uint64_t sweep = 0;    // owners evaluated by the sweep on entering a stage that uses the class
      uint64_t late = 0;     // frames whose due owners outlasted the budget; the most metres the queue was behind
      double   lateMetres = 0;
      double   viewMs = 0, focusMs = 0, viewMaxMs = 0, focusMaxMs = 0;
      uint64_t resourceCalls = 0, requeues = 0, loads = 0;  // Resources totals at the last line
      std::chrono::steady_clock::time_point since{};
      } textureCensus;
    size_t                     textureScheduledCount = 0;
    uint64_t                   textureDroppedPastEnd[2] = {};
    TextureScreenDemand::View  textureView;
    size_t                     textureClassSweep = size_t(-1);  // the next owner the sweep evaluates; size_t(-1): none
    bool                       textureScreenMode = false;
    struct TextureChunk {
      std::vector<size_t> ids;
      uint32_t            ring = uint32_t(-1);  // the ring the last focus change applied to it
      };
    std::map<std::pair<int32_t,int32_t>,TextureChunk> textureChunks;

    // A BLAS of a Landscape in the ray scene (addRtLandscape)
    struct RtLandscape {
      const Tempest::AccelerationStructure* blas    = nullptr;
      std::vector<RtScene::Geometry>        geom;
      Material::AlphaFunc                   alpha   = Material::Solid;
      uint32_t                              slot    = RtScene::NoSlot;
      bool                                  used    = false;
      bool                                  visible = true;
      bool                                  dirty   = false;
      };

    // Marks of the ray scene: objects move and appear from worker threads too (Interactive::updateAnimation), and the
    // whole world's landscape comes from a loading thread
    std::mutex                 rtSync;
    std::vector<size_t>        rtDirty, rtDirtyFrame;
    std::vector<uint32_t>      rtFreed, rtFreedFrame;
    std::vector<RtLandscape>   rtLandscapes;
    std::vector<size_t>        rtLandscapesFree;
    std::vector<size_t>        rtLandscapeDirty, rtLandscapeDirtyFrame;

    friend class Item;
  };

