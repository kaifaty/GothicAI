#pragma once

#include <Tempest/Matrix4x4>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "engineconstants.h"
#include "animation.h"
#include "animblend.h"
#include "animationsolver.h"
#include "footik.h"
#include "gaze.h"
#include "lean.h"
#include "aim.h"
#include "aimwalk.h"
#include "bowdraw.h"
#include "quiverhand.h"
#include "flinch.h"
#include "reach.h"

class Skeleton;
class SaveArchive;
class AnimationSolver;
class RenderRig;
class BowDrawContract;
struct PoseMeshSboContract;

class Pose final {
  public:
    Pose();
    ~Pose();
    Pose(const Pose&);
    Pose& operator=(const Pose&);
    Pose(Pose&&) noexcept;
    Pose& operator=(Pose&&) noexcept;

    struct LogicEventObserver final {
      void* context = nullptr;
      void (*fired)(void*, const Animation::Sequence*, uint64_t origin,
                    const Animation::LogicEvent&, uint64_t now) = nullptr;
      };

    enum Flags {
      NoFlags       = 0,
      NoTranslation = 1, // useful for mobsi
      };

    enum StartHint : uint8_t {
      NoHint     = 0x0,
      Force      = 0x1,
      };

    static uint8_t     calcAniComb(const Tempest::Vec3& dpos, float rotation);
    static uint8_t     calcAniCombVert(const Tempest::Vec3& dpos);

    void               save(SaveArchive& fout);
    void               load(SaveArchive& fin, const AnimationSolver &solver);

    void               setFlags(Flags f);
    BodyState          bodyState() const { return cachedBodyState; }
    bool               hasState(BodyState s) const {
      switch(s) {
        case BS_MOBINTERACT: return (cachedStateMask & StateMobInteract)!=0;
        case BS_CLIMB:       return (cachedStateMask & StateClimb)!=0;
        case BS_HIT:         return (cachedStateMask & StateHit)!=0;
        case BS_PARADE:      return (cachedStateMask & StateParade)!=0;
        default:             return hasStateSlow(s);
        }
      }
    bool               hasStateFlag(BodyState f) const;
    void               setSkeleton(const Skeleton *sk);
    void               releaseSamples();
    bool               pinAttack(const Animation::Sequence& seq);
    void               setUseXsomaSidecars(bool enable);
    bool               usesXsomaSidecars() const { return useXsomaSidecars; }
    void               setXsomaShadowRig(const RenderRig* rig, const Skeleton* xsomaSkel);
    const Animation::AnimData& seqData(const Animation::Sequence* seq) const { return seq->timingData(useXsomaSidecars); }
    void               applyShadowTransforms(const Tempest::Matrix4x4* shadowTr, size_t count);
    bool               startAnim(const AnimationSolver &solver, const Animation::Sequence* sq,
                                 uint8_t comb, BodyState bs,
                                 StartHint hint, uint64_t tickCount);
    // atEase: its bones come to rest slowly (AnimBlend::easeOut: the hands of one whose voice is over)
    bool               stopAnim(std::string_view name, bool atEase=false);
    bool               stopWalkAnim();
    void               interrupt();
    void               stopAllAnim();

    void               setObjectMatrix(const Tempest::Matrix4x4& obj, bool sync);
    void               beginSkeletonBatch() { deferSkeleton = true; skeletonDirty = false; sampledLayers = false; }
    // Evaluates only the leg-chain ancestor bones into tr[] and captures FootIk pre-IK leg metrics
    // while keeping skeletonDirty set so endSkeletonBatch() builds the full skeleton once.
    void               prepareFootIkCapture();
    void               flushSkeleton();
    void               endSkeletonBatch();
    bool               update(uint64_t tickCount, bool force, const AnimationSolver* solver = nullptr);
    bool               hasSampledPose() const { return sampledLayers && !deferSkeleton && !skeletonDirty && numBones>0; }
    bool               needsLayerPoseUpdate() const { return pendingLayerPose || blendingLayerPose; }
    bool               needsPoseUpdate() const { return lastUpdate==0 || needToUpdate || pendingLayerPose || blendingLayerPose; }
    bool               isSettledStatic() const;
    bool               hasLayerTransitions() const { return hasTransitions!=0; }
    bool               hasLayerTickWork() const { return hasEvents!=0 || hasTransitions!=0; }

    void               processLayers(AnimationSolver &solver, uint64_t tickCount);
    bool               processEvents(uint64_t& barrier, uint64_t now, Animation::EvCount &ev, const LogicEventObserver* logic=nullptr) const;
    bool               hasAnimEvents() const { return hasEvents!=0; }
    bool               hasNonGroundAnimEvents() const { return hasNonGroundEvents!=0; }
    bool               hasAnimTransitions() const { return hasTransitions!=0; }
    bool               hasAnimSfx() const { return hasSfx!=0; }
    bool               hasAnimPfx() const { return hasPfx!=0; }
    bool               hasHalt() const { return haltSeq!=nullptr; }
    const Animation::Sequence* haltSequence() const { return haltSeq; }

    Tempest::Vec3      animMoveSpeed(uint64_t tickCount, uint64_t dt) const;
    // the clip that moves the body has not advanced within this step (it plays slower than the game)
    bool               isMoveHeld(uint64_t tickCount, uint64_t dt) const;
    void               processSfx(AnimationGroundSound &npc, uint64_t tickCount, uint64_t notBefore=0);
    void               processSfx(AnimationSound& mob, uint64_t tickCount);
    void               processPfx(AnimationPfx& world, uint64_t tickCount);
    bool               isDefParWindow(uint64_t tickCount) const;
    bool               isDefWindow(uint64_t tickCount) const;
    bool               isDefence(uint64_t tickCount) const;
    bool               isJumpBack(uint64_t tickCount) const;
    bool               isJumpAnim() const;
    bool               isFlyAnim() const { return isFlyCombined>0; }
    bool               isStanding() const { return cachedStanding; }
    bool               isUsingItemInHand() const { return cachedItemInHand; }
    bool               isPrehit(uint64_t now) const;
    bool               isAttackAnim() const { return cachedAttackAnim; }
    bool               isIdle() const { return cachedIdle; }
    bool               isInAnim(std::string_view           sq) const;
    bool               isInAnim(const Animation::Sequence* sq) const;
    std::string        animNames() const; // the playing layers, for debugging
    bool               hasAnim() const;
    uint64_t           animationTotalTime() const;
    uint64_t           atkTotalTime() const;

    auto               continueCombo(const AnimationSolver &solver, const Animation::Sequence *sq, BodyState bs, uint64_t tickCount) -> const Animation::Sequence*;
    uint16_t           comboLength() const;

    float              translateY() const { return trY; }
    auto               rootNode() const -> const Tempest::Matrix4x4;
    auto               rootBone() const -> const Tempest::Matrix4x4;
    auto               bone(size_t id) const -> const Tempest::Matrix4x4&;
    size_t             boneCount() const;
    size_t             findNode(std::string_view b) const;

    void               setHeadRotation(float dx, float dz);
    Tempest::Vec2      headRotation() const { return {headRotX,headRotY}; }
    const FootIk&      footIk() const;
    bool               isFootIkValid() const;
    bool               isFootIkQuadruped() const;
    void               setFootIkCaptureAnkles(bool v);
    void               probeFootIk(FootIk::Probe& p, const FootIk::Input& in) const;
    void               debugLogFootIk(std::string_view name, const FootIk::Input& in, bool verbose);
    const FootIk&      ensureFootIk();
    bool               updateFootIk(const FootIk::Input& in);
    const Gaze&        gazeIk() const;
    bool               isGazeValid() const;
    void               clearGaze();
    void               probeGaze(Gaze::Probe& p) const;
    void               probeGaze(Gaze::Probe& p, const Tempest::Vec3& forward) const;
    bool               updateGaze(const Gaze::Input& in);
    const Lean&        leanIk() const;
    bool               isLeanValid() const;
    void               probeLean(Lean::Probe& p) const;
    const Aim&         aimIk() const;
    bool               isAimValid() const;
    void               setAimTrackMetrics(bool v);
    void               probeAim(Aim::Probe& p) const;
    Tempest::Vec3      aimHeadAt(const Tempest::Vec3& origin, const Tempest::Vec3& facing,
                                 const Tempest::Vec3& dir, float angle) const;
    Tempest::Vec3      aimArrowAt(const Tempest::Vec3& origin, const Tempest::Vec3& facing,
                                  const Tempest::Vec3& dir, float angle) const;
    Aim::LeanResult    aimLeanNeeded(const DynamicWorld* physics, const Tempest::Vec3& origin, float rotation,
                                     const Tempest::Vec3& lookDirection, const Tempest::Vec3& shotDirection,
                                     float down, const Aim::LeanEdge& edge) const;
    bool               updateAim(const Aim::Input& in);
    // How far the animation of that name has played, 0..1; -1: it does not play
    float              animProgress(std::string_view name, uint64_t tickCount) const;
    // Seconds the animation of that name takes at its speed; 0: it does not play
    float              animDuration(std::string_view name) const;
    // The animation of that name as it is at `at` (0..1 of it): bone `to` relative to its ancestor `from`;
    // false: it does not play
    bool               animRelative(std::string_view name, float at, size_t from, size_t to, Tempest::Matrix4x4& out) const;
    // the reload from the quiver plays (its own clip as T_BOWRELOAD, BowDraw::QuiverReloadAnim)
    bool               isOwnReload() const;
    // The animation of that name plays k times as fast, from its next start on (1: as it is)
    void               setAnimSpeed(std::string_view name, float k);
    // the playing layer of seq goes on k times as fast from now, without a jump
    void               setLayerSpeed(const Animation::Sequence* seq, float k, uint64_t now);
    // hit stop: the layers playing now go on k times as fast from the last shown frame until `until`;
    // their events, windows and root motion hold with them. Then the rest of a one-off animation
    // plays a little faster and ends when it would have without the hold
    void               hitStop(uint64_t until, float k);
    const BowDraw&     bowDrawIk() const;
    bool               isBowDrawValid() const;
    void               setBowDrawTrackMetrics(bool v);
    void               probeBowDraw(BowDraw::Probe& p) const;
    const AimWalk&     aimWalk() const;
    bool               isAimWalkValid() const;
    void               probeAimWalk(AimWalk::Probe& p) const;
    bool               updateAimWalk(const AimWalk::Input& in);
    bool               updateBowDraw(const BowDraw::Input& in);
    const QuiverHand&  quiverHandIk() const;
    bool               isQuiverHandValid() const;
    bool               updateQuiverHand(const QuiverHand::Input& in);
    bool               hasArcheryIkAllocated() const noexcept { return bool(archery); }
    bool               hasGroundIkAllocated() const noexcept { return bool(groundIk); }
    bool               hasReactionIkAllocated() const noexcept { return bool(reactionIk); }
    const Flinch&      flinchIk() const;
    bool               isFlinchValid() const;
    void               flinchHit(const Flinch::Hit& hit, const Tempest::Vec3& forward);
    void               flinchBump(const Flinch::Bump& hit, const Tempest::Vec3& forward);
    void               probeFlinch(Flinch::Probe& p) const;
    bool               updateFlinch(const Flinch::Input& in);
    const Reach&       reachIk() const;
    bool               isReachValid() const;
    Reach::RigMetrics  reachMetrics() const;
    void               probeReach(Reach::Probe& p) const;
    bool               updateReach(const Reach::Input& in);
    // A body pressed into an obstacle stands (reports/physics/2026-11-15-reach-wall): the pose shown goes over to
    // `stand` by `weight`, the animation under it plays on and asks its move. nullptr or 0: the animation alone
    void               setHalt(const Animation::Sequence* stand, float weight);
    float              haltWeight() const { return haltSeq!=nullptr ? haltK : 0.f; }
    bool               updateLean(const Lean::Input& in);
    // Physical bone frames are world-space, in centimetres, indexed by the same skeleton as tr.
    // Only mapped bones are replaced; their unmapped children retain the animated local relation.
    bool               setRagdollPose(const Skeleton* expected, const std::vector<Tempest::Matrix4x4>& worldBones,
                                     const std::vector<size_t>& physicalBones, float weight=1.f);
    void               clearRagdollPose(bool blendFromPhysical=false, uint64_t tickCount=0);
    bool               hasRagdollPose() const;
    bool               isRagdollBlending() const;
    bool               hasRagdollStateAllocated() const { return bool(ragdoll); }
    bool               hasBlendAllocated() const noexcept { return bool(blend); }
    bool               isBlendPrepared() const noexcept { return blend.prepared; }
    size_t             boneSlabBytes() const { return bones.byteSize(); }
    size_t             blendSlabBytes() const noexcept { return blend ? blend->slabBytes() : 0; }
    size_t             blendOffsetCapacity() const noexcept { return blend ? blend->offsetCapacity() : 0; }
    void               saveRagdollRecovery(SaveArchive& fout) const;
    void               loadRagdollRecovery(SaveArchive& fin);
    void               setAnimRotate(const AnimationSolver &solver, WalkBit walkMode, uint64_t tickCount, WeaponState fightMode, AnimationSolver::TurnType turn, int dir);
    auto               setAnimItem(const AnimationSolver &solver, uint64_t tickCount, std::string_view scheme, int state) -> const Animation::Sequence*;
    bool               stopItemStateAnim(const AnimationSolver &solver, uint64_t tickCount);
    void               interruptItemUse();

    const Tempest::Matrix4x4* transform() const;
    // Changes whenever transform() or boneCount() may have changed: equal
    // revisions of one Pose mean the same world-space bones.
    uint64_t           revision() const { return trRevision; }

    // The animated pose for the test bench: joints in the model space, before the post-passes
    // (lean, foot IK, gaze), and what plays
    struct Probe final {
      bool            valid    = false;
      const Skeleton* skeleton = nullptr;
      size_t          numBones = 0;
      Tempest::Vec3   joint[MaxSkeletalNodes] = {};
      std::string     layers;  // the playing animations, 'name:blendIn/blendOut' (ms), '+' between layers
      AnimBlend::Probe blend;
      };
    void               probe(Probe& p);
    void               setBlendLog(bool l) { blend.log = l; if(blend) blend->setLog(l); }
    static Probe       playerProbe;   // filled every frame for the hero, on the test bench
    static Probe       subjectProbe;  // and for the npc the test bench watches
    static const void* probeNpc;

    // Read-only layer identity/timing for the native combat baseline; only queried by opted-in tracing.
    struct CombatLayer final {
      const Animation::Sequence* sequence = nullptr;
      uint64_t start = 0;
      uint64_t origin = 0; // the start as the animation began: a hit stop moves `start`, not this
      uint64_t time = 0;
      float speed = 1;
      uint8_t combination = 0;
      BodyState state = BS_NONE;
      };
    auto               combatLayers(uint64_t tickCount) const -> std::vector<CombatLayer>;
    size_t             combatLayerCount() const noexcept { return lay.size(); }
    CombatLayer        combatLayer(size_t index, uint64_t tickCount) const;
    size_t             logicalLayerCount() const { return lay.size(); }
    bool               isRotationLayer(const Animation::Sequence* sequence) const { return sequence!=nullptr && rotation==sequence; }
    CombatLayer        logicalLayer(size_t index) const;
    const auto&        logicalDefaultSpeeds() const noexcept { return speeds.readOrEmpty(); }

    // NPC-owned poses retain mutation inputs until the main-thread audit.
    // Natural layer/weapon changes are observations, not predictor inputs.
    struct LogicalInput final {
      enum class Kind : uint8_t { LayerSet, LayerRemove, Speed, HitStop, HitStopEnd, Combo, Weapon };
      enum class Cause : uint8_t { Explicit, Natural };
      Kind kind = Kind::LayerSet;
      Cause cause = Cause::Explicit;
      const Animation::Sequence* sequence = nullptr;
      uint64_t at=0, start=0, origin=0, until=0;
      float speed=1;
      BodyState state=BS_NONE;
      uint16_t combo=0;
      WeaponState weapon=WeaponState::NoWeapon;
      std::string name;
      };
    void               enableLogicalInputs() noexcept { logicalInputEnabled=true; }
    void               disableLogicalInputs() noexcept { logicalInputEnabled=false; logicalInputQueue.reset(); }
    const auto&        logicalInputs() const noexcept { return logicalInputQueue.readOrEmpty(); }
    void               clearLogicalInputs() noexcept { logicalInputQueue.clear(); }
    void               recordLogicalWeapon(WeaponState weapon, bool natural);

    struct MeleeContact final {
      const Animation::Sequence* sequence = nullptr;
      uint64_t origin = 0;
      uint64_t contact = 0; // game time, after the current layer's speed and hit stop
      };
    auto               nextMeleeContact(uint64_t tickCount) const -> std::optional<MeleeContact>;

  private:
    friend class PoseOriginReplayContract;
    friend class BowDrawContract;
    friend class PoseAnimBlendLazyContract;
    friend struct PoseMeshSboContract;
    // This tag is intentionally not defaulted: the ordinary public copy constructor
    // still copies the complete animation/recovery state.
    struct OriginReplayTag {};
    Pose(const Pose& source, OriginReplayTag);
    void copyOriginReplayFrom(const Pose& source);

    enum SampleStatus : uint8_t {
      S_None  = 0,
      S_Valid = 2,
      };

    struct Layer final {
      const Animation::Sequence* seq      = nullptr;
      uint64_t                   sAnim    = 0;
      uint64_t                   sOrigin  = 0;  // sAnim as it began; a speed change moves sAnim only
      float                      speed    = 1;  // plays that many times as fast, from its start (setAnimSpeed)
      float                      stopFrom = 0;  // its speed before a hit stop; 0: not held
      float                      catchFrom = 0; // its own speed while it makes up a hit stop; 0: on time
      uint64_t                   dueStart = 0;  // the start it keeps to at its own speed, without the hold
      uint8_t                    comb     = 0;
      BodyState                  bs       = BS_NONE;

      const Animation::Sequence* sampleSequence() const {
        if(comb>0 && comb<=seq->comb.size() && seq->comb[comb-1]!=nullptr)
          return seq->comb[comb-1];
        return seq;
        }
      };

    struct LayerVec final {
      static constexpr uint32_t InlineCap = 1;
      static_assert(std::is_trivially_copyable_v<Layer> && std::is_trivially_destructible_v<Layer>,
                    "Pose::Layer must remain trivially copyable and trivially destructible");

      uint32_t count = 0;
      uint32_t cap   = InlineCap;
      union Storage {
        Layer  inlineLayer{};
        Layer* heapPtr;
        Storage() noexcept : inlineLayer{} {}
        } storage;

      LayerVec() noexcept = default;
      ~LayerVec() {
        if(cap > InlineCap)
          delete[] storage.heapPtr;
        }

      LayerVec(const LayerVec& other) {
        if(other.count <= InlineCap) {
          count = other.count;
          if(count == 1)
            storage.inlineLayer = *other.data();
          return;
          }
        const uint32_t newCap = std::max<uint32_t>(4u, other.count);
        Layer* buf = new Layer[newCap];
        std::copy_n(other.data(), other.count, buf);
        std::construct_at(&storage.heapPtr, buf);
        count = other.count;
        cap   = newCap;
        }

      LayerVec& operator=(const LayerVec& other) {
        if(this == &other)
          return *this;
        if(other.count <= cap) {
          if(other.count > 0)
            std::copy_n(other.data(), other.count, data());
          count = other.count;
          return *this;
          }
        const uint32_t newCap = std::max<uint32_t>(4u, other.count);
        Layer* buf = new Layer[newCap];
        std::copy_n(other.data(), other.count, buf);
        if(cap > InlineCap)
          delete[] storage.heapPtr;
        std::construct_at(&storage.heapPtr, buf);
        count = other.count;
        cap   = newCap;
        return *this;
        }

      LayerVec(LayerVec&& other) noexcept {
        if(other.cap > InlineCap) {
          std::construct_at(&storage.heapPtr, other.storage.heapPtr);
          count = other.count;
          cap   = other.cap;
          std::construct_at(&other.storage.inlineLayer);
          other.count = 0;
          other.cap   = InlineCap;
          } else {
          count = other.count;
          if(count == 1)
            storage.inlineLayer = other.storage.inlineLayer;
          other.count = 0;
          }
        }

      LayerVec& operator=(LayerVec&& other) noexcept {
        if(this == &other)
          return *this;
        if(cap > InlineCap)
          delete[] storage.heapPtr;
        if(other.cap > InlineCap) {
          std::construct_at(&storage.heapPtr, other.storage.heapPtr);
          count = other.count;
          cap   = other.cap;
          std::construct_at(&other.storage.inlineLayer);
          other.count = 0;
          other.cap   = InlineCap;
          } else {
          if(cap > InlineCap) {
            if(other.count == 1)
              std::construct_at(&storage.inlineLayer, other.storage.inlineLayer);
            else
              std::construct_at(&storage.inlineLayer);
            cap = InlineCap;
            } else {
            if(other.count == 1)
              storage.inlineLayer = other.storage.inlineLayer;
            }
          count       = other.count;
          other.count = 0;
          }
        return *this;
        }

      size_t size()     const noexcept { return count; }
      bool   empty()    const noexcept { return count == 0; }
      size_t capacity() const noexcept { return cap; }

      Layer*       data()       noexcept { return cap > InlineCap ? storage.heapPtr : &storage.inlineLayer; }
      const Layer* data() const noexcept { return cap > InlineCap ? storage.heapPtr : &storage.inlineLayer; }

      Layer&       operator[](size_t i)       noexcept { return data()[i]; }
      const Layer& operator[](size_t i) const noexcept { return data()[i]; }

      Layer&       front()       noexcept { return data()[0]; }
      const Layer& front() const noexcept { return data()[0]; }
      Layer&       back()        noexcept { return data()[count - 1]; }
      const Layer& back()  const noexcept { return data()[count - 1]; }

      Layer*       begin()       noexcept { return data(); }
      const Layer* begin() const noexcept { return data(); }
      Layer*       end()         noexcept { return data() + count; }
      const Layer* end()   const noexcept { return data() + count; }

      void clear() noexcept { count = 0; }

      void reserve(size_t minCap) {
        if(minCap <= cap)
          return;
        const size_t grown = std::max<size_t>(cap > InlineCap ? size_t(cap) * 2u : size_t(4u), minCap);
        const uint32_t newCap = uint32_t(grown);
        Layer* buf = new Layer[newCap];
        if(count > 0)
          std::copy_n(data(), count, buf);
        if(cap > InlineCap)
          delete[] storage.heapPtr;
        std::construct_at(&storage.heapPtr, buf);
        cap = newCap;
        }

      void resize(size_t n) {
        if(n <= count) {
          count = uint32_t(n);
          return;
          }
        if(n > cap)
          reserve(n);
        Layer* p = data();
        for(size_t i = count; i < n; ++i)
          p[i] = Layer{};
        count = uint32_t(n);
        }

      void push_back(const Layer& l) {
        if(count < cap) {
          data()[count++] = l;
          return;
          }
        const Layer copy = l;
        reserve(size_t(count) + 1u);
        data()[count++] = copy;
        }

      Layer* erase(const Layer* pos) noexcept {
        Layer* base = data();
        if(pos < base || pos >= base + count)
          return base + count;
        const size_t idx = size_t(pos - base);
        for(size_t i = idx + 1u; i < count; ++i)
          base[i - 1u] = base[i];
        --count;
        return base + idx;
        }
      };

    template<class T>
    struct LazyBox final {
      std::unique_ptr<T> ptr;

      LazyBox() noexcept = default;
      ~LazyBox() = default;
      LazyBox(const LazyBox& other)
        :ptr((other.ptr && !other.ptr->empty()) ? std::make_unique<T>(*other.ptr) : nullptr) {
        }
      LazyBox& operator=(const LazyBox& other) {
        if(this == &other)
          return *this;
        if(!other.ptr || other.ptr->empty()) {
          ptr.reset();
          } else if(ptr) {
          *ptr = *other.ptr;
          } else {
          ptr = std::make_unique<T>(*other.ptr);
          }
        return *this;
        }
      LazyBox(LazyBox&&) noexcept = default;
      LazyBox& operator=(LazyBox&&) noexcept = default;

      explicit operator bool() const noexcept { return ptr != nullptr; }
      T*       get()        const noexcept { return ptr.get(); }
      T*       operator->() const noexcept { return ptr.get(); }
      T&       operator*()  const noexcept { return *ptr; }

      const T& readOrEmpty() const noexcept {
        static const T empty{};
        return ptr ? *ptr : empty;
        }

      T& ensure() {
        if(!ptr)
          ptr = std::make_unique<T>();
        return *ptr;
        }

      void clear() noexcept {
        if(ptr)
          ptr->clear();
        }

      void reset() noexcept {
        ptr.reset();
        }
      };

    using SpeedVec        = std::vector<std::pair<std::string,float>>;
    using LogicalInputVec = std::vector<LogicalInput>;

    // the layer's own clock at the time t: its animation plays `speed` times as fast from its start
    static uint64_t layerTime(const Layer& l, uint64_t t);
    const Layer*    rootLayer() const; // the upper layer whose clip moves the body
    // the transition out of a moving loop from its right foot (stopfoot.h); null: the usual one
    const Animation::Sequence* footTransition(const AnimationSolver& solver, const Layer& l,
                                              const Animation::Sequence& to, uint64_t tickCount) const;
    // from `at` on the layer plays k times as fast, without a jump: the time it has played stays
    static bool     rebaseLayer(Layer& l, float k, uint64_t at);
    void            endHitStop();
    float           speedOf(const Animation::Sequence* seq) const;
    bool            isLoopSeq(const Animation::Sequence* seq) const;
    bool            isTransitionSeq(const Animation::Sequence* seq) const;

    struct ComboState {
      uint16_t bits = 0;
      uint16_t len()     const { return bits & 0x7FFF; }
      void     incLen()        { bits = (bits+1)&0x7FFF; };
      bool     isBreak() const { return bits & 0x8000; }
      void     setBreak()      { bits |=0x8000; }
      };

    auto mkBaseTranslation() -> Tempest::Vec3;
    void mkSkeleton(const Tempest::Matrix4x4 &mt);
    void mkSkeleton(const Tempest::Matrix4x4 &mt, float ikFloorY);
    void implMkSkeleton(const Tempest::Matrix4x4 &mt);
    void implMkSkeleton(const Tempest::Matrix4x4 &mt, size_t parent);
    void applyRagdollPose();
    void applyRagdollPose(size_t bone, const Tempest::Matrix4x4* animated, uint8_t* done);
    void applyRagdollReturn();

    // sOrigin names the play for AnimBlend: a speed change moves sTime, it is no switch
    bool updateFrame(const Animation::Sequence &s, BodyState bs, uint64_t sTime, uint64_t sOrigin, uint64_t now,
                     bool skipBlendDrive=false);
    // The root of a clip sampled on a curve (animsample.h) against the straight line the body travels by: what
    // drives the root this frame and how far its curve is off that line, along the ground
    struct RootDriver final {
      const Animation::Sequence* seq    = nullptr;
      uint64_t                   origin = 0;
      Tempest::Vec3              shift;
      };
    // rootShift from this frame's root; true if it changed
    bool settleRootShift(uint64_t now);
    bool applyHalt(uint64_t now);
    struct SampleState {
      bool retry = false;
      bool fallback = false;
      };
    SampleState prepareSamples(const AnimationSolver* solver);
    const Animation::SampleLease* pinnedSamples(const Animation::AnimData& data) const;
    Animation::SampleLease samplesFor(const Animation::AnimData& data) const;

    const Animation::Sequence* solveNext(const AnimationSolver& solver, const Layer& lay);

    void addLayer(const Animation::Sequence* seq, BodyState bs, uint8_t comb, uint64_t tickCount);
    void onAddLayer   (Layer& l, LogicalInput::Cause cause=LogicalInput::Cause::Explicit, uint64_t at=uint64_t(-1));
    void onRemoveLayer(const Layer& l, LogicalInput::Cause cause=LogicalInput::Cause::Explicit, uint64_t at=uint64_t(-1));
    void updateLayerCache();
    bool hasStateSlow(BodyState s) const;
    void recordLogicalInput(LogicalInput::Kind kind, const Layer* layer, uint64_t at,
                            LogicalInput::Cause cause=LogicalInput::Cause::Explicit, uint64_t until=0);

    bool hasLayerEvents(const Layer& l) const;
    bool hasLayerNonGroundEvents(const Layer& l) const;

    template<class T,class F>
    void removeIf(T& t,F f);

    const Skeleton*                 skeleton=nullptr;
    const RenderRig*                xsomaShadowRig=nullptr;
    const Skeleton*                 xsomaShadowSkel=nullptr;
    bool                            useXsomaSidecars=false;
    bool                            trackAimMetrics=true;
    bool                            trackBowDrawMetrics=true;
    bool                            captureFootIkAnkles=true;
    bool                            logicalInputEnabled=false;
    LayerVec                        lay;
    const Animation::Sequence*      rotation=nullptr;
    int32_t                         itemUseSt     = 0;
    int32_t                         itemUseDestSt = 0;
    float                           trY=0;
    Flags                           flag=NoFlags;
    uint64_t                        lastUpdate=0;
    uint64_t                        stopUntil=0; // hitStop
    ComboState                      combo;
    bool                            needToUpdate = true;
    bool                            pendingLayerPose = false;
    bool                            blendingLayerPose = false;
    bool                            deferSkeleton = false;
    bool                            skeletonDirty = false;
    bool                            sampledLayers = false;
    enum CachedStateBit : uint8_t {
      StateMobInteract = 1u<<0,
      StateClimb       = 1u<<1,
      StateHit         = 1u<<2,
      StateParade      = 1u<<3,
      };
    uint8_t                         hasEvents = 0;
    uint8_t                         hasNonGroundEvents = 0;
    uint8_t                         isFlyCombined = 0;
    uint8_t                         hasTransitions = 0;
    uint8_t                         hasPfx = 0;
    uint8_t                         hasSfx = 0;
    uint8_t                         cachedStateMask = 0;
    bool                            cachedStanding = false;
    bool                            cachedAttackAnim = false;
    bool                            cachedIdle = true;
    bool                            cachedItemInHand = false;
    BodyState                       cachedBodyState = BS_NONE;
    LazyBox<SpeedVec>               speeds; // setAnimSpeed
    LazyBox<LogicalInputVec>        logicalInputQueue;
    struct SamplePin final {
      const Animation::AnimData* data;
      Animation::SampleLease     lease;
      };
    LazyBox<std::vector<SamplePin>> samplePins;

    float                           headRotX = 0, headRotY = 0;
    RootDriver                      rootNow, rootShown;  // sampled this frame; the one rootShift was made from
    Tempest::Vec3                   rootShift;           // shown: the pose's root off the body, x and z
    Tempest::Vec3                   rootCarry;           // what is left of the last root's shift after a switch
    uint64_t                        rootCarryStart = 0;
    struct BlendPtr final {
      std::unique_ptr<AnimBlend> ptr;
      bool                       prepared   = false;
      bool                       log        = false;
      bool                       weaponBody = false;

      BlendPtr() = default;
      ~BlendPtr();
      BlendPtr(const BlendPtr& other);
      BlendPtr& operator=(const BlendPtr& other);
      BlendPtr(BlendPtr&& other) noexcept;
      BlendPtr& operator=(BlendPtr&& other) noexcept;

      explicit operator bool() const noexcept { return ptr!=nullptr; }
      AnimBlend* get() const noexcept { return ptr.get(); }
      AnimBlend* operator->() const noexcept { return ptr.get(); }
      AnimBlend& operator*() const noexcept { return *ptr; }
      void reset() noexcept;
      AnimBlend& ensure();
      };

    AnimBlend& ensureBlend();

    BlendPtr                        blend;
    const Animation::Sequence*      haltSeq = nullptr;
    float                           haltK   = 0;

    struct GroundIkState;
    struct GroundIkPtr final {
      std::unique_ptr<GroundIkState> ptr;

      GroundIkPtr() = default;
      ~GroundIkPtr();
      GroundIkPtr(const GroundIkPtr& other);
      GroundIkPtr& operator=(const GroundIkPtr& other);
      GroundIkPtr(GroundIkPtr&& other) noexcept;
      GroundIkPtr& operator=(GroundIkPtr&& other) noexcept;

      explicit operator bool() const noexcept { return ptr!=nullptr; }
      GroundIkState* get() const noexcept { return ptr.get(); }
      GroundIkState* operator->() const noexcept { return ptr.get(); }
      GroundIkState& operator*() const noexcept { return *ptr; }
      void reset() noexcept;
      GroundIkState& ensure();
      };

    struct ReactionIkState;
    struct ReactionIkPtr final {
      std::unique_ptr<ReactionIkState> ptr;

      ReactionIkPtr() = default;
      ~ReactionIkPtr();
      ReactionIkPtr(const ReactionIkPtr& other);
      ReactionIkPtr& operator=(const ReactionIkPtr& other);
      ReactionIkPtr(ReactionIkPtr&& other) noexcept;
      ReactionIkPtr& operator=(ReactionIkPtr&& other) noexcept;

      explicit operator bool() const noexcept { return ptr!=nullptr; }
      ReactionIkState* get() const noexcept { return ptr.get(); }
      ReactionIkState* operator->() const noexcept { return ptr.get(); }
      ReactionIkState& operator*() const noexcept { return *ptr; }
      void reset() noexcept;
      ReactionIkState& ensure();
      };

    GroundIkState&   ensureGroundIk();
    ReactionIkState& ensureReactionIk();

    struct ArcheryIkState;
    struct ArcheryIkPtr final {
      std::unique_ptr<ArcheryIkState> ptr;

      ArcheryIkPtr() = default;
      ~ArcheryIkPtr();
      ArcheryIkPtr(const ArcheryIkPtr& other);
      ArcheryIkPtr& operator=(const ArcheryIkPtr& other);
      ArcheryIkPtr(ArcheryIkPtr&& other) noexcept;
      ArcheryIkPtr& operator=(ArcheryIkPtr&& other) noexcept;

      explicit operator bool() const noexcept { return ptr!=nullptr; }
      ArcheryIkState* get() const noexcept { return ptr.get(); }
      ArcheryIkState* operator->() const noexcept { return ptr.get(); }
      ArcheryIkState& operator*() const noexcept { return *ptr; }
      void reset() noexcept;
      ArcheryIkState& ensure();
      };

    ArcheryIkState& ensureArchery();
    BowDraw&        mutableBowDrawForContract();

    struct RagdollState;
    struct RagdollPtr final {
      std::unique_ptr<RagdollState> ptr;

      RagdollPtr() = default;
      ~RagdollPtr();
      RagdollPtr(const RagdollPtr& other);
      RagdollPtr& operator=(const RagdollPtr& other);
      RagdollPtr(RagdollPtr&& other) noexcept;
      RagdollPtr& operator=(RagdollPtr&& other) noexcept;

      explicit operator bool() const noexcept { return ptr!=nullptr; }
      RagdollState* get() const noexcept { return ptr.get(); }
      RagdollState* operator->() const noexcept { return ptr.get(); }
      RagdollState& operator*() const noexcept { return *ptr; }
      void reset() noexcept;
      RagdollState& ensure();
      };

    struct BoneSlab final {
      static constexpr size_t Align = std::max<size_t>(size_t(16), alignof(Tempest::Matrix4x4));

      BoneSlab() = default;
      ~BoneSlab();
      BoneSlab(const BoneSlab& other);
      BoneSlab& operator=(const BoneSlab& other);
      BoneSlab(BoneSlab&& other) noexcept;
      BoneSlab& operator=(BoneSlab&& other) noexcept;

      void   clear() noexcept;
      void   reset(size_t newCount);
      void   growPreserve(size_t newCount);
      void   copyOriginReplayFrom(const BoneSlab& other);
      size_t byteSize() const noexcept { return bytes; }

      size_t                  count      = 0;
      size_t                  capacity   = 0;
      size_t                  bytes      = 0;
      void*                   storage    = nullptr;
      Tempest::Matrix4x4*     tr         = nullptr;
      asset::AnimationSample* base       = nullptr;
      asset::AnimationSample* raw        = nullptr;
      SampleStatus*           hasSamples = nullptr;

    private:
      void allocate(size_t cap);
      };

    GroundIkPtr                     groundIk;
    ReactionIkPtr                   reactionIk;
    ArcheryIkPtr                    archery;
    RagdollPtr                      ragdoll;

    size_t                          numBones = 0;
    BoneSlab                        bones;
    uint64_t                        trRevision = 0;
    Tempest::Matrix4x4              pos;
  };
