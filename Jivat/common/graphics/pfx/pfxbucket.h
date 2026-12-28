#pragma once

#include <Tempest/VertexBuffer>
#include <memory>
#include <vector>
#include <map>
#include <type_traits>
#include <unordered_set>

#include "graphics/encodebatch.h"
#include "graphics/material.h"
#include "graphics/lightgroup.h"
#include "graphics/pfx/firehaze.h"
#include "graphics/pfx/pfxslot.h"
#include "graphics/pfx/pfxslots.h"
#include "graphics/pfx/pfxmotion.h"
#include "graphics/pfx/pfxtrails.h"
#include "resourcetypes.h"

class ChunkResidency;
class PfxEmitterMesh;
class ParticleTarget;
class ParticleFx;
class PfxObjects;
class VisualObjects;

struct PfxBindState final {
  EncodeBatchOpt::PfxBindStateModel model;
  Tempest::Texture2d                boundDiffuse;
  Tempest::Texture2d                boundNormal;
  Tempest::Texture2d                boundOrm;
  const Tempest::RenderPipeline*    boundPso = nullptr;
  };

class PfxBucket {
  public:
    using Vertex = ResourceTypes::Vertex;

    PfxBucket(const ParticleFx &decl, PfxObjects& parent, const SceneGlobals& scene, VisualObjects& visual);
    ~PfxBucket();

    enum AllocState: uint8_t {
      S_Free,
      S_Fade,
      S_Inactive,
      S_Active,
      };

    static constexpr uint32_t kInvalidLivePos = 0xFFFFFFFFu;

    struct ImplEmitter final {
      AllocState    st           = S_Free;
      uint32_t      livePos      = kInvalidLivePos; // intrusive index in PfxBucket::liveEmitters
      size_t        block        = size_t(-1);
      bool          textureDemand = false;
      std::pair<int32_t,int32_t> textureChunk;

      Tempest::Vec3 pos          = {};
      Tempest::Vec3 steadyAt     = {}; // where the emitter was when its particles were last carried
      bool          carried      = false; // steadyAt is set
      Tempest::Vec3 trail        = {}; // the emitter's way in this tick: particles of a tail are born along it
      // the air that passes the emitter, cm/ms: minus its own motion, through a spring (particles.d "lean")
      Tempest::Vec3 air          = {};
      Tempest::Vec3 airRate      = {};
      float         grownMs      = 0;  // how long the emitter has burnt (particles.d "lean.grow")
      // the world's wind at the emitter this frame, cm/ms (particles.d "wind"), and how open its place is to it:
      // asked where the emitter first burns and again when it has gone a metre (PfxObjects::shelter)
      Tempest::Vec3 wind         = {};
      float         open         = 1.f;
      float         openTo       = 1.f;
      Tempest::Vec3 openAt       = {};
      uint64_t      openTime     = 0;
      bool          openAsked    = false;
      Tempest::Vec3 direction[3] = {{1,0,0}, {0,1,0}, {0,0,1}};
      bool          isLoop       = false;
      bool          spent        = false; // was looped and is not any more (a bolt that hit): its steady flame goes

      const ParticleTarget* targetNpc    = nullptr;

      const PfxEmitterMesh* mesh = nullptr;
      const Pose*           pose = nullptr;
      // the mesh's own bone matrices (a render rig's palette), read at each emission; nullptr - the pose's
      const std::vector<Tempest::Matrix4x4>* skin = nullptr;

      uint64_t      waitforNext = 0;
      std::unique_ptr<PfxSlot> next;
      uint64_t      born        = 0; // the world's time it was born (PfxSlot::setBorn): a looped pulse counts from it

      PfxMotion::Flicker flicker;  // a layer emitter's flame signal (vobs.d "flicker"): the particles' brightness
      };

    struct PfxState {
      Tempest::Vec3 pos;
      uint32_t      color  = 0;
      Tempest::Vec3 size;
      uint32_t      bits0  = 0;
      Tempest::Vec3 dir;
      uint32_t      colorB = 0;
      };

    // Published draw state of the frame being recorded: the material and its texture handles copied by value
    // (ref-counted), so a streaming publish that move-assigns a holder cannot change what recording binds.
    // Built by PfxObjects::preFrameUpdate; the per-fId Draw items and the scene stay as they are.
    struct PubDraw {
      Material::AlphaFunc             alpha        = Material::AlphaTest;
      uint64_t                        texAniFPSInv = 1;
      Tempest::Texture2d              tex, trl, normal, orm;
      std::vector<Tempest::Texture2d> frames;
      float                           hazeShift = 0;
      };

    const ParticleFx&           decl;
    PfxObjects&                 parent;
    // the push data of main_pfx_f/_e (main.frag PushPfx); of a haze (main_pfx_x) hdrFrom is its shift and hdrInvRange
    // one over its cell, cm
    struct Push {
      float    reactive    = 0; // ParticleFx::taaReactive (graphics plan 1v)
      float    hdrFrom     = 0; // particles.d "hdr": the night's gain over a texel's brightness
      float    hdrInvRange = 0; // 1/(to - from); 0: off
      float    hdrEdge     = 1;
      uint32_t fireStyle   = 0; // HearthFire::FlameStyle: procedural HDR fire for vanilla sprites (0: off)
      float    softDepth   = 15.0f; // soft particle depth fade distance in cm
      };
    static_assert(sizeof(Push)==24);
    const Push                  push;

    bool                        isEmpty() const;
    bool                        isEmptyForFrame(uint8_t fId) const;
    bool                        isAutoHazeBucket() const { return isAutoHaze; }
    size_t                      liveDynamicParticles() const;
    void                        invalidateDecal();

    void                        preFrameUpdate(const SceneGlobals& scene, uint8_t fId);
    void                        drawGBuffer    (Tempest::Encoder<Tempest::CommandBuffer>& cmd, const SceneGlobals &scene,
                                                uint8_t fId, bool historyOwner, const PubDraw& pub);
    void                        drawShadow     (Tempest::Encoder<Tempest::CommandBuffer>& cmd, const SceneGlobals &scene, uint8_t fId, int layer,
                                                const PubDraw& pub);
    void                        drawMultiply   (Tempest::Encoder<Tempest::CommandBuffer>& cmd, const SceneGlobals &scene, uint8_t fId,
                                                const PubDraw& pub);
    void                        drawTranslucent(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const SceneGlobals &scene, uint8_t fId,
                                                const PubDraw& pub);
    void                        drawHaze       (Tempest::Encoder<Tempest::CommandBuffer>& cmd, const SceneGlobals &scene, uint8_t fId,
                                                const PubDraw& pub);
    bool                        hasHaze        (uint8_t fId) const;

    size_t                      allocEmitter();
    void                        freeEmitter(size_t& id);
    bool                        setEmitterActive(size_t id, bool act);

    ImplEmitter&                get(size_t id) { return impl[id]; }
    void                        tick(uint64_t dt, const Tempest::Vec3& viewPos);
    void                        buildSsbo(bool readOnlyLights = false);

  private:
    enum UboLinkpackage : uint8_t {
      L_Scene    = 0,
      L_Payload  = 1,
      L_Instance = 2,
      L_Pfx      = L_Instance,
      L_Bucket   = 3,
      L_Ibo      = 4,
      L_Vbo      = 5,
      L_Diffuse  = 6,
      L_Sampler  = 7,
      L_Shadow0  = 8,
      L_Shadow1  = 9,
      L_MorphId  = 10,
      L_Morph    = 11,
      L_SceneClr = 12,
      L_GDepth   = 13,
      L_Normal   = 15, // 6-Way volumetric lightmap (+X/+Y/+Z, mv.x)
      L_Orm      = 16, // 6-Way volumetric lightmap (-X/-Y/-Z, mv.y)
      L_VsmPageTbl   = 19, // materials_common.glsl
      L_VsmPageAtlas = 20,
      L_FogLut   = 17,
      L_FogLutMs = 18,
      L_FogOcc     = 22, // materials_common.glsl: the sun's bits along the fog's ray
      L_Irradiance = 25, // sky irradiance LUT (3x2 RGBA32F, disjoint with GBUFFER L_FringeOrm)
      };

    struct Block final {
      bool          allocated = false;
      uint32_t      activePos = kInvalidLivePos; // intrusive index in PfxBucket::activeBlocks
      uint64_t      timeTotal = 0;

      size_t        offset    = 0;
      size_t        count     = 0;

      Tempest::Vec3 pos       = {};
      float         flicker   = 1.f;  // the emitter's brightness this frame (ImplEmitter::flicker)
      Tempest::Vec3 lean      = {0,1,0}; // a leaning card's lower edge to its upper, in card heights (pfx.vert)
      float         grow      = 1.f;     // the share of its size a new emitter's card has grown to ("lean.grow")
      };

    using Trail = PfxTrailPoint;

    struct ParState final {
      uint16_t      life=0, maxLife=1;
      Tempest::Vec3 pos, dir;
      uint16_t      seed   = 0;     // stable per-particle flipbook seed (invariant across swap-tail moves)
      bool          landed = false; // met the ground (particles.d "land"): stays, no sprite, its trail draws in

      float         lifeTime() const;
      };
    static_assert(sizeof(ParState) <= 32, "PfxBucket::ParState must stay <= 32 bytes");
    static_assert(std::is_trivially_destructible_v<ParState>, "PfxBucket::ParState must stay trivially destructible");

    // Fast deterministic per-bucket PCG32 PRNG (thread-safe for parallel bucket ticking, no global mt19937).
    struct PfxRng final {
      uint64_t state = 0x853c49e6748fea9bULL;
      uint64_t inc   = 0xda3e39cb94b95bdbULL;

      void seed(uint64_t s, uint64_t seq = 1u) noexcept {
        state = 0u;
        inc   = (seq << 1u) | 1u;
        (void)nextU32();
        state += s;
        (void)nextU32();
        }

      uint32_t nextU32() noexcept {
        const uint64_t old = state;
        state = old * 6364136223846793005ULL + inc;
        const uint32_t xorshifted = uint32_t(((old >> 18u) ^ old) >> 27u);
        const uint32_t rot        = uint32_t(old >> 59u);
        return (xorshifted >> rot) | (xorshifted << ((0u - rot) & 31u));
        }

      // Strict [0.f, 1.f) matching randf() contract (never returns 1.f).
      float nextFloat() noexcept {
        return float(nextU32() >> 8u) * (1.f / 16777216.f);
        }
      };

    // Persistent per-bucket SoA light scratch padded to 4-wide lanes for SIMD pointLightAt in buildSsbo().
    struct PfxPointLightsSoA final {
      std::vector<float> px, py, pz;
      std::vector<float> invRangeSq;
      std::vector<float> cr, cg, cb;
      size_t             count = 0;

      void          pack(const std::vector<LightGroup::Near>& lights);
      Tempest::Vec3 evalScalar(const Tempest::Vec3& at) const noexcept;
      Tempest::Vec3 evalSimd(const Tempest::Vec3& at) const noexcept;
      };

    // Pure CPU helpers shared directly between PfxBucket production paths and gothic-pfx-perf-contract.
    static bool   emitterNeedsTick(const ImplEmitter& e, bool isDecal, size_t blockCount) noexcept;
    static void   syncLiveList(std::vector<uint32_t>& liveList, uint32_t id, uint32_t& posSlot, bool needLive,
                               std::vector<ImplEmitter>& allEmitters);
    static void   swapTailKillParticle(std::vector<ParState>& particles, PfxTrailPool* trails,
                                       size_t offset, size_t& count, size_t& liveTotal, size_t localIdx) noexcept;

    struct Draw {
      const Tempest::RenderPipeline* pMain    = nullptr;
      const Tempest::RenderPipeline* pShadow  = nullptr;
      const Tempest::RenderPipeline* pHistory = nullptr;

      Tempest::StorageBuffer         pfxGpu;
      size_t                         count     = 0;
      uint64_t                       timeShift = 0;

      bool                           isEmpty() const;
      };

    void                        drawCommon(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const SceneGlobals &scene, const Draw& itm,
                                           SceneGlobals::VisCamera view, Material::AlphaFunc func, bool trl, const PubDraw& pub,
                                           bool historyOwner = false);
    void                        drawCommonBatched(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const SceneGlobals& scene,
                                                  uint8_t fId, bool trl, SceneGlobals::VisCamera view,
                                                  Material::AlphaFunc func, const PubDraw& pub,
                                                  PfxBindState& st, bool historyOwner = false) const;

    void                        tickEmit(Block& p, ImplEmitter& emitter, uint64_t emited);
    bool                        shrink();
    void                        updateTextureDemand(size_t id);
    void                        setTextureDemand(ImplEmitter& emitter, bool active);
    void                        syncEmitterLive(size_t id);
    void                        syncBlockActive(Block& b);
    void                        killParticle(Block& p, size_t localIdx) noexcept;
    void                        clearBlockParticles(Block& p) noexcept;

    size_t                      allocBlock();
    void                        releaseEmitter(ImplEmitter& e);
    void                        freeBlock(size_t& s);

    float                       randf() noexcept;
    float                       randf(float base, float var) noexcept;

    Block&                      getBlock(ImplEmitter& emitter);
    Block&                      getBlock(PfxSlot&     emitter);

    void                        init     (Block& block, ImplEmitter& emitter, size_t particle);
    bool                        tick     (Block& sys, ImplEmitter& emitter, size_t particle, uint64_t dt);
    void                        tickTrail(size_t particleIdx, const ParState& ps, ImplEmitter& emitter, uint64_t dt);

    void                        implTickCommon(uint64_t dt, const Tempest::Vec3& viewPos);
    void                        implTickDecals(uint64_t dt, const Tempest::Vec3& viewPos);

    void                        buildSsboTrails();
    void                        buildBilboard(PfxState& v, const Block& p, const ParState& ps, const uint32_t color,
                                              float szX, float szY, float szZ);
    void                        buildTrailSegment(PfxState& v, const Trail& a, const Trail& b, float maxT);
    uint32_t                    mkTrailColor(float clA) const;

    VisualObjects&              visual;
    ChunkResidency*             textureResidency = nullptr;
    uint64_t                    textureSubscription = 0;
    std::map<std::pair<int32_t,int32_t>,std::unordered_set<size_t>> textureChunks;

    Draw                        item  [ResourceTypes::MaxFramesInFlight];
    std::vector<PfxState>       pfxCpu;

    Draw                        itemTrl[ResourceTypes::MaxFramesInFlight];
    std::vector<PfxState>       trlCpu;

    uint64_t                    maxTrlTime = 0;
    size_t                      blockSize = 0;

    std::vector<ParState>       particles;
    std::unique_ptr<PfxTrailPool> trails;
    std::vector<ImplEmitter>    impl;
    std::vector<Block>          block;
    std::vector<uint32_t>       liveEmitters;
    std::vector<uint32_t>       activeBlocks;
    size_t                      liveParticlesCount  = 0;
    PfxSlots::Lowest            freeEmitters;
    PfxSlots::Lowest            freeBlocks;
    std::vector<LightGroup::Near> scratchNearLights;
    PfxPointLightsSoA           scratchLightsSoA;
    PfxRng                      rng;
    bool                        forceUpdate[ResourceTypes::MaxFramesInFlight] = {};
    uint32_t                    dirtyGpuMask        = (1u << ResourceTypes::MaxFramesInFlight) - 1u;
    bool                        decalSsboDirty      = true;
    bool                        isAutoHaze          = false;
    bool                        isFireEmitter       = false;
    bool                        emitsAutoFireEmbers = false;
    bool                        meshBornBias        = false;
    float                       fireSizeScale       = 1.f;
    float                       fireRateScale       = 0.5f;
    FireHaze::Scale             fireHazeScale       = FireHaze::Scale::None;
    uint32_t                    bits0Base           = 0;

    friend class PfxSlot;
    friend class PfxObjects;
    friend struct PfxPerfContractAccess;
  };

