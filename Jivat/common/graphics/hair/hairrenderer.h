#pragma once

#include "hairasset.h"
#include "hairlod.h"
#include "hairphysics.h"
#include "hairskin.h"
#include "hairwetness.h"
#include "graphics/lightgroup.h"
#include "graphics/visualobjects.h"
#include "resourcetypes.h"

#include <Tempest/Attachment>
#include <Tempest/CommandBuffer>
#include <Tempest/Encoder>
#include <Tempest/Matrix4x4>
#include <Tempest/StorageBuffer>
#include <Tempest/StorageImage>

#include <cstdint>
#include <functional>
#include <vector>

class SceneGlobals;

// Manages all active GRM2 hair instances in a WorldView: per-frame 2D-LOD, shared SSBO vertex-pulling draws
// into the main G-buffer and cascade shadow maps, and automatic LOD3 Cap Mesh visibility switching.
class HairRenderer final {
  public:
    class Item final {
      public:
        Item() = default;
        Item(HairRenderer& owner, uint32_t id) : owner(&owner), id(id) {}
        Item(Item&& other) noexcept : owner(other.owner), id(other.id) {
          other.owner = nullptr;
          other.id    = 0;
          }
        Item& operator=(Item&& other) noexcept {
          if(this != &other) {
            reset();
            owner       = other.owner;
            id          = other.id;
            other.owner = nullptr;
            other.id    = 0;
            }
          return *this;
          }
        Item(const Item&) = delete;
        Item& operator=(const Item&) = delete;
        ~Item() { reset(); }

        bool isEmpty() const { return owner == nullptr; }
        void reset();

        void setObjMatrix(const Tempest::Matrix4x4& mat);
        void setVisible(bool visible);
        void setScalpHidden(bool hidden);
        void setAsGhost(bool ghost);
        void setWetness(float wetness);
        void clearWetnessOverride();
        void setWaterImmersion(float immersion);
        float effectiveWetness() const;
        void setRampOverride(const Tempest::Texture2d* ramp);
        void setSkinDeformation(const std::vector<Tempest::Vec3>& restPositions,
                                const std::vector<Tempest::Vec3>& currPositions);
        void clearSkinDeformation();
        bool hasGuides() const;
        void setPhysicsCapsules(const HairCapsuleGpu* caps, uint32_t count);
        void resetPhysics();
        const Tempest::StorageBuffer* guideStateBuffer() const;
        bool capVisible() const;

      private:
        HairRenderer* owner = nullptr;
        uint32_t      id    = 0;
      };

    struct Stats final {
      size_t activeInstances = 0;
      size_t drawnGroups     = 0;
      size_t drawnStrands    = 0;
      size_t drawnTriangles  = 0;
      size_t shadowTriangles = 0;
      size_t capActiveCount  = 0;
      size_t skinActiveCount = 0;
      size_t skinTriangles   = 0;
      size_t simInstances    = 0;
      size_t simGuides       = 0;
      size_t simTier0        = 0;
      size_t simTier1        = 0;
      size_t simTier2        = 0;
      size_t shelterQueries  = 0;
      size_t wetInstances    = 0;
      };

    HairRenderer(const SceneGlobals& scene, VisualObjects& visuals, const LightGroup* lights = nullptr);
    ~HairRenderer();

    static bool  oitEnabled();
    bool         hasOitDraws() const;

    Item         add(const HairAsset* asset, const Tempest::Texture2d* rampOverride = nullptr);
    void         setWindOverride(const Tempest::Vec3& windMs);
    void         clearWindOverride();
    void         setShelter(std::function<float(const Tempest::Vec3& headPos)> open);
    void         setWeatherWetness(const Wetness::State& state, bool instantOverride, float sunY);
    void         prepare(uint8_t fId);
    void         simulate(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId);
    void         drawGBuffer(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId, bool historyOwner);
    void         drawOitDepth(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId);
    void         drawOitAccum(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId,
                              const Tempest::StorageImage& skyIrradiance,
                              const Tempest::Attachment& skyViewLut,
                              const Tempest::Sampler& skySampler,
                              const Tempest::ZBuffer& hairDepth);
    static void  drawOitResolve(Tempest::Encoder<Tempest::CommandBuffer>& cmd,
                                const Tempest::Attachment& accum,
                                const Tempest::Attachment& tau);
    void         drawShadow (Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId, uint8_t layer);
    bool         empty() const { return activeCount == 0; }
    const Stats& stats() const { return lastStats; }

  private:
    static constexpr uint32_t InvalidSkinOffset = 0xFFFFFFFFu;

    struct InstanceGpu final {
      Tempest::Matrix4x4 currMat;
      Tempest::Matrix4x4 prevMat;
      Tempest::Vec4      bboxCenterWet; // xyz = bboxCenterCm, w = wetness
      Tempest::Vec4      params;        // x = debugMode, y = baseRoughness, z = headDistM, w = localLightCount
      uint32_t           skinCurrOff   = InvalidSkinOffset;
      uint32_t           skinPrevOff   = InvalidSkinOffset;
      uint32_t           skinTriCount  = 0;
      uint32_t           skinFlags     = 0;
      uint32_t           guideCount    = 0;
      uint32_t           totalGuidePts = 0;
      uint32_t           simTier       = HairPhysics::Tier2;
      uint32_t           guideFlags    = 0;
      Tempest::Vec4      lightPosR[4];  // xyz = pos (cm), w = range (cm, <= 0 unused)
      Tempest::Vec4      lightCol[4];   // rgb = color, w = 0
      };
    static_assert(sizeof(InstanceGpu) == 320, "InstanceGpu must match HairInstanceGpu in hair_common.glsl");

    struct DrawPush final {
      uint32_t instanceId      = 0;
      uint32_t firstStrand     = 0;
      uint32_t firstPoint      = 0;
      uint32_t pointsPerStrand = 0;
      uint32_t strideAndEffK   = 0;
      float    wider           = 1.f;
      float    fadeAlpha       = 1.f;
      float    shadowWidthCm   = 0.f;
      };
    static_assert(sizeof(DrawPush) == 32, "DrawPush must match Push in hair_strand.vert");

    struct DrawCall final {
      const HairAsset*              asset       = nullptr;
      const Tempest::Texture2d*     ramp        = nullptr;
      Tempest::StorageBuffer        guideState; // shared, as SimDispatch::guideState
      uint32_t                      guideKey    = 0; // equal keys: the same buffer
      DrawPush                      push;
      uint32_t                      vertexCount = 0;
      };

    struct SimDispatch final {
      const HairAsset*        asset      = nullptr;
      Tempest::StorageBuffer  guideState; // shared: a tick may free or move the slot while the frame is recorded
      uint32_t                guideCount = 0;
      uint32_t                paramIdx   = 0;
      };

    struct Slot final {
      bool                             alive          = false;
      bool                             visible        = true;
      bool                             scalpHidden    = false;
      bool                             ghost          = false;
      bool                             hasPrevMat     = false;
      bool                             capActive      = false;
      bool                             skinCurrActive = false;
      bool                             skinPrevActive = false;
      bool                             skinChanged    = false;
      bool                             forceSimReset  = false;
      const HairAsset*                 asset          = nullptr;
      const Tempest::Texture2d*        rampOverride   = nullptr;
      Tempest::Matrix4x4               currMat        = Tempest::Matrix4x4::mkIdentity();
      Tempest::Matrix4x4               prevMat        = Tempest::Matrix4x4::mkIdentity();
      float                            wetness        = 0.f;
      bool                             manualWetness  = false;
      float                            waterImmersion = 0.f;
      HairWetness::State               wetState;
      std::vector<VisualObjects::Item> capItems;
      std::vector<HairSkinTriGpu>      skinCurr;
      std::vector<HairSkinTriGpu>      skinPrev;
      Tempest::StorageBuffer           guideStateSsbo;
      HairMotionState                  motion;
      HairCapsuleGpu                   capsules[HairSimParamsGpu::MaxCapsules];
      uint32_t                         capsuleCount   = 0;
      uint32_t                         simTier        = HairPhysics::Tier2;
      };

    void freeSlot(uint32_t id);
    void setSlotMatrix(uint32_t id, const Tempest::Matrix4x4& mat);
    void setSlotVisible(uint32_t id, bool visible);
    void setSlotScalpHidden(uint32_t id, bool hidden);
    void setSlotGhost(uint32_t id, bool ghost);
    void setSlotWetness(uint32_t id, float wetness);
    void clearSlotWetnessOverride(uint32_t id);
    void setSlotWaterImmersion(uint32_t id, float immersion);
    float slotEffectiveWetness(uint32_t id) const;
    void setSlotRamp(uint32_t id, const Tempest::Texture2d* ramp);
    void setSlotSkinDeformation(uint32_t id,
                                const std::vector<Tempest::Vec3>& restPositions,
                                const std::vector<Tempest::Vec3>& currPositions);
    void clearSlotSkinDeformation(uint32_t id);
    bool isSlotHasGuides(uint32_t id) const;
    void setSlotCapsules(uint32_t id, const HairCapsuleGpu* caps, uint32_t count);
    void resetSlotPhysics(uint32_t id);
    const Tempest::StorageBuffer* slotGuideState(uint32_t id) const;
    bool isSlotCapVisible(uint32_t id) const;

    const SceneGlobals&    scene;
    VisualObjects&         visuals;
    const LightGroup*      lights = nullptr;
    std::vector<LightGroup::Near> nearLightsBuf;
    std::vector<Slot>      slots;
    std::vector<uint32_t>  freeIds;
    size_t                 activeCount = 0;

    bool                         hasLastTick        = false;
    uint64_t                     lastTickMs         = 0;
    bool                         windOverrideActive = false;
    Tempest::Vec3                windOverrideMs     = Tempest::Vec3(0.f);
    std::function<float(const Tempest::Vec3&)> shelter;
    Wetness::State               weatherWet;
    bool                         weatherInstant     = false;
    float                        weatherSunY        = 0.f;
    std::vector<InstanceGpu>     instCpu;
    std::vector<HairSkinTriGpu>  skinCpu;
    std::vector<HairSimParamsGpu> simParamsCpu;
    std::vector<SimDispatch>     simDispatches;
    std::vector<DrawCall>        gbufDraws;
    std::vector<DrawCall>        shadowDraws;
    Tempest::StorageBuffer       instSsbo[ResourceTypes::MaxFramesInFlight];
    Tempest::StorageBuffer       skinSsbo[ResourceTypes::MaxFramesInFlight];
    Tempest::StorageBuffer       simParamsSsbo[ResourceTypes::MaxFramesInFlight];
    Tempest::StorageBuffer       dummyGuideStateSsbo;
    Stats                        lastStats;
  };
