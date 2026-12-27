#pragma once

#include <functional>
#include <optional>
#include <Tempest/Matrix4x4>
#include <Tempest/UniformBuffer>

#include <array>
#include <mutex>
#include <memory>
#include <list>
#include <unordered_map>
#include <vector>

#include "resourcetypes.h"
#include "graphics/encodebatch.h"
#include "graphics/visualobjects.h"
#include "graphics/pfx/firehaze.h"
#include "graphics/pfx/pfxslot.h"
#include "graphics/pfx/pfxbucket.h"
#include "physics/elementalfield.h"

class SceneGlobals;
class ParticleFx;
class WorldView;

class PfxObjects final {
  public:
    PfxObjects(WorldView& world, const SceneGlobals& scene, VisualObjects& visual);
    ~PfxObjects();

    static constexpr const float viewRage = 4000.f;

    void       setViewerPos(const Tempest::Vec3& pos);
    // the world's wind this frame, cm/ms, and how open a place is to it (0..1; nullptr: open) - particles.d "wind"
    void       setWind(const Tempest::Vec3& wind);
    // No sample yet when the emitter is outside prepared physics coverage.
    using Shelter = std::function<std::optional<float>(const Tempest::Vec3&,const Tempest::Vec3&)>;
    void       setShelter(Shelter open);
    // where the way from one point to another first meets the world's static geometry (particles.d "land");
    // nullptr: particles meet nothing
    void       setGround(std::function<bool(const Tempest::Vec3& from, const Tempest::Vec3& to, Tempest::Vec3& hit)> ray);

    void       resetTicks();
    void       tick(uint64_t ticks);
    bool       tickEmitters(uint64_t ticks);
    void       buildAllSsbo(bool parallel);
    bool       worthParallelTick() const { return lastLiveParticles >= 200; }
    bool       isInPfxRange(const Tempest::Vec3& pos) const;

    void       preFrameUpdate(uint8_t fId);

    void       drawGBuffer    (Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId, bool historyOwner = false);
    void       drawShadow     (Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId, int layer);
    void       drawMultiply   (Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId);
    void       drawTranslucent(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId);
    bool       hasHaze        (uint8_t fId) const;
    void       drawHaze       (Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId);
    FireHaze::Stats fireHazeStats(uint8_t fId = 0) const;

    // Published buckets of the frame being recorded: tick writes `bucket`, recording reads pubBucket.
    // Rebuilt at the end of preFrameUpdate.
    struct PubBucket {
      PfxBucket*         b = nullptr;
      PfxBucket::PubDraw d;
      };
    const std::vector<PubBucket>& published() const { return pubBucket; }

  private:
    struct SpriteEmitter {
      asset::SpriteAlignment     visualCamAlign = asset::SpriteAlignment::NONE;
      int32_t                     zBias          = 0;
      Tempest::Vec2               decalDim = {};
      std::unique_ptr<ParticleFx> pfx;
      };

    PfxBucket&                    getBucket(const ParticleFx& decl);
    PfxBucket&                    getBucket(const Material& mat, const asset::VisualDecal& decal, asset::SpriteAlignment facing, int32_t bias);

    WorldView&                    world;
    const SceneGlobals&           scene;
    VisualObjects&                visual;
    std::recursive_mutex          sync;

    struct PassDrawEntry final {
      PfxBucket*                     bucket     = nullptr;
      uint32_t                       pubIndex   = 0u;
      const Tempest::RenderPipeline* pMain      = nullptr;
      const Tempest::RenderPipeline* pShadow    = nullptr;
      const Tempest::RenderPipeline* pHistory   = nullptr;
      Material::AlphaFunc            alpha      = Material::AlphaTest;
      bool                           trl        = false;
      bool                           isAutoHaze = false;
      };

    struct FrameWorklist final {
      EncodeBatchOpt::PfxPassMask activePassMask = EncodeBatchOpt::PfxPassMask::None;
      std::vector<PassDrawEntry>  gbufDraws;
      std::vector<PassDrawEntry>  shadowDraws;
      std::vector<PassDrawEntry>  mulDraws;
      std::vector<PassDrawEntry>  transDraws;
      std::vector<PassDrawEntry>  hazeDraws;
      };

    std::list<PfxBucket>          bucket;
    std::unordered_map<const ParticleFx*,PfxBucket*> bucketOf; // by PfxBucket::decl
    std::vector<PfxBucket*>       ssboBuckets;
    std::vector<PubBucket>        pubBucket;
    std::array<FrameWorklist, ResourceTypes::MaxFramesInFlight> passWorklists = {};
    std::vector<SpriteEmitter>    spriteEmit;

    Tempest::Vec3                 viewerPos={};
    Tempest::Vec3                 wind={};
    Shelter shelter;
    std::function<bool(const Tempest::Vec3&,const Tempest::Vec3&,Tempest::Vec3&)> ground;

    // particles.d "land": a particle that met the ground asks for its effect there; the effects are put after the
    // tick of all buckets, and their emitters go when they have emitted (their particles live on)
    struct Landing {
      PfxSlot  slot;
      uint64_t until = 0;
      };
    std::vector<std::pair<const ParticleFx*,Tempest::Vec3>> landAsked;
    std::vector<Landing>          landings;
    void       putLandings();

    // Automatic refractive heat haze over active open fires (FireHaze, reports/render-features/2026-12-03-world-cloth-fire).
    struct AutoHazeSlot {
      PfxSlot         slot;
      FireHaze::Scale scale = FireHaze::Scale::None;
      };
    std::unique_ptr<ParticleFx>   autoHazeSmallFx;
    std::unique_ptr<ParticleFx>   autoHazeLargeFx;
    std::vector<AutoHazeSlot>     autoHazeSlots;
    std::vector<ElementalField::FireLight> elemFires; // syncAutoHaze, here only to keep its memory
    std::vector<FireHaze::Source> autoHazeCandidates;
    std::vector<FireHaze::Source> autoHazeSelected;
    std::vector<Tempest::Vec3>    explicitHazePos;
    uint32_t                      autoHazeActiveCount = 0u;
    uint32_t                      autoHazeLastCandCount = 0u;
    uint32_t                      autoHazeLastExplicitCount = 0u;
    void       syncAutoHaze();

    uint64_t                      lastUpdate=0;
    uint64_t                      now=0;  // the world tick of the update: the curl field's clock and the flicker's
    size_t                        lastLiveParticles=0;

  friend class PfxSlot;
  friend class PfxBucket;
  friend class TrlObjects;
  };
