#pragma once

#include "hairasset.h"
#include "hairlod.h"
#include "hairskin.h"
#include "graphics/visualobjects.h"
#include "resources.h"

#include <Tempest/CommandBuffer>
#include <Tempest/Encoder>
#include <Tempest/Matrix4x4>
#include <Tempest/StorageBuffer>

#include <cstdint>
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
        void setAsGhost(bool ghost);
        void setWetness(float wetness);
        void setRampOverride(const Tempest::Texture2d* ramp);
        void setSkinDeformation(const std::vector<Tempest::Vec3>& restPositions,
                                const std::vector<Tempest::Vec3>& currPositions);
        void clearSkinDeformation();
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
      };

    HairRenderer(const SceneGlobals& scene, VisualObjects& visuals);
    ~HairRenderer();

    Item         add(const HairAsset* asset, const Tempest::Texture2d* rampOverride = nullptr);
    void         prepare(uint8_t fId);
    void         drawGBuffer(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId, bool historyOwner);
    void         drawShadow (Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId, uint8_t layer);
    bool         empty() const { return activeCount == 0; }
    const Stats& stats() const { return lastStats; }

  private:
    static constexpr uint32_t InvalidSkinOffset = 0xFFFFFFFFu;

    struct InstanceGpu final {
      Tempest::Matrix4x4 currMat;
      Tempest::Matrix4x4 prevMat;
      Tempest::Vec4      bboxCenterWet; // xyz = bboxCenterCm, w = wetness
      Tempest::Vec4      params;        // x = debugMode, y = baseRoughness
      uint32_t           skinCurrOff  = InvalidSkinOffset;
      uint32_t           skinPrevOff  = InvalidSkinOffset;
      uint32_t           skinTriCount = 0;
      uint32_t           skinFlags    = 0;
      };
    static_assert(sizeof(InstanceGpu) == 176, "InstanceGpu must match HairInstanceGpu in hair_common.glsl");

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
      const HairAsset*          asset       = nullptr;
      const Tempest::Texture2d* ramp        = nullptr;
      DrawPush                  push;
      uint32_t                  vertexCount = 0;
      };

    struct Slot final {
      bool                             alive          = false;
      bool                             visible        = true;
      bool                             ghost          = false;
      bool                             hasPrevMat     = false;
      bool                             capActive      = false;
      bool                             skinCurrActive = false;
      bool                             skinPrevActive = false;
      bool                             skinChanged    = false;
      const HairAsset*                 asset          = nullptr;
      const Tempest::Texture2d*        rampOverride   = nullptr;
      Tempest::Matrix4x4               currMat        = Tempest::Matrix4x4::mkIdentity();
      Tempest::Matrix4x4               prevMat        = Tempest::Matrix4x4::mkIdentity();
      float                            wetness        = 0.f;
      std::vector<VisualObjects::Item> capItems;
      std::vector<HairSkinTriGpu>      skinCurr;
      std::vector<HairSkinTriGpu>      skinPrev;
      };

    void freeSlot(uint32_t id);
    void setSlotMatrix(uint32_t id, const Tempest::Matrix4x4& mat);
    void setSlotVisible(uint32_t id, bool visible);
    void setSlotGhost(uint32_t id, bool ghost);
    void setSlotWetness(uint32_t id, float wetness);
    void setSlotRamp(uint32_t id, const Tempest::Texture2d* ramp);
    void setSlotSkinDeformation(uint32_t id,
                                const std::vector<Tempest::Vec3>& restPositions,
                                const std::vector<Tempest::Vec3>& currPositions);
    void clearSlotSkinDeformation(uint32_t id);
    bool isSlotCapVisible(uint32_t id) const;

    const SceneGlobals&    scene;
    VisualObjects&         visuals;
    std::vector<Slot>      slots;
    std::vector<uint32_t>  freeIds;
    size_t                 activeCount = 0;

    std::vector<InstanceGpu>    instCpu;
    std::vector<HairSkinTriGpu> skinCpu;
    std::vector<DrawCall>       gbufDraws;
    std::vector<DrawCall>       shadowDraws;
    Tempest::StorageBuffer      instSsbo[Resources::MaxFramesInFlight];
    Tempest::StorageBuffer      skinSsbo[Resources::MaxFramesInFlight];
    Stats                       lastStats;
  };
