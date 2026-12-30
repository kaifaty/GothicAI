#pragma once

#include <cstdint>
#include <limits>
#include <memory>

#include "asset/material.h"

#include <Tempest/Point>

#include "physics/dynamicworldtypes.h"
#include "graphics/mesh/animationsolver.h"
#include "bumpsignal.h"
#include "reachsignal.h"
#include "traversalsignal.h"

class Npc;
class World;
class WayPoint;
class Serialize;
struct MoveAlgoLazyContractAccess;

class MoveAlgo final {
  public:
    static const float closeToPointThreshold;
    static const float climbMove;

    MoveAlgo(Npc& unit);

    // What the body shows at an obstacle it runs at (game/reachsignal): seen only, transient
    struct WallReach final {
      float         press     = 0;      // 0..1: held by an obstacle while asking to move, the legs stand
      bool          warn      = false;  // an obstacle ahead is a quarter of a second away: the hands go out
      bool          hands     = false;  // warned or held: the free hands are on the obstacle
      float         timeToHit = -1;     // s
      bool          person    = false;  // held by a person: no hands on them
      Tempest::Vec3 normal;             // of the obstacle ahead or the one that holds, along the ground
      bool          flat      = false;  // what holds is a wall that stands flat to both sides of the body
      bool          plant     = false;  // the body is still or on its way: a palm's point is kept in the world
      bool          stop      = false;  // the wall stop holds the hero: his move asks only the way into the wall
      bool          waist     = false;  // waist-high obstacle (60..105 cm table/rail) with horizontal top
      float         waistHeight = 0;    // cm top surface height above feet (60..105)
      float         avgSpeed  = 0;      // cm/s forward over the last 300 ms (Reach v2 / Wall-Stop v2)
      float         radius    = 0;      // cm capsule radius
      uint64_t      tick      = 0;
      };
    WallReach wallReach(uint64_t now) const;
    // The wall stop (GAME wall_stop, game/reachsignal): the hero held nearly head on by a flat wall asks only the
    // way into it - he does not creep along the wall with the key held. Turned further than 25 degrees off, at a
    // door's jamb or a corner he slides as before
    Tempest::Vec3 wallStop(const Tempest::Vec3& displacement);

    struct JumpStatus {
      AnimationSolver::Anim anim    = AnimationSolver::Anim::Jump;
      float                 height  = 0;
      bool                  noClimb = false;
      };

    enum MvFlags {
      NoFlag   = 0,
      FaiMove  = 1,
      WaitMove = 1<<1,
      };

    enum State : uint32_t {
      Run = 0,
      InAir,
      Falling,
      Slide,
      Jump,
      JumpUp,
      ClimbUp,
      InWater,
      Swim,
      Dive,
      };

    struct NavTolerances {
      float maxStepHeightCm  = 0.f; // 0 = use guild STEP_HEIGHT
      float maxSlideAngleDeg = 0.f; // 0 = use guild SLIDE_ANGLE
      float ledgeDropCm      = 0.f; // 0 = use guild FALLDOWN_HEIGHT
      };
    static void                 setNavTolerances(const NavTolerances& t);
    static void                 resetNavTolerances();
    static const NavTolerances& navTolerances();

    static bool isClose(const Npc& npc, const Npc& p, float dist);
    static bool isClose(const Npc& npc, const WayPoint& p);
    static bool isClose(const Npc& npc, const WayPoint& p, float dist);
    static bool isClose(const Npc& npc, const Tempest::Vec3& p, float dist);

    void    load(Serialize& fin);
    void    save(Serialize& fout) const;

    void    tick(uint64_t dt, MvFlags fai=NoFlag);

    void    multSpeed(float s){ mulSpeed=s; }
    // Read-only mapping of previewed MAN root motion through native rotation/speed.
    void    applyRotation(Tempest::Vec3& out, const Tempest::Vec3& in) const;
    void    clearSpeed();
    void    resetCharacterVirtual(bool mobTransition=false);
    void    carryCharacterVirtual(uint64_t dt);
    void    takeRagdollControl();
    void    enterWaterSwim(float waterY);
    static bool chestUnderWater(float feetY,float chest,float waterY) {
      return feetY+chest<=waterY+.01f;
      }
    bool    accessDamFly(float dx, float dz, char hitType);
    bool    addSpellImpulse(const Tempest::Vec3& impulseNs, float massKg, bool reaction);
    Tempest::Vec3 spellVelocity() const { return fallSpeed*1000.f; } // cm/s

    bool    testSlide(const Tempest::Vec3& p, DynamicWorldTypes::CollisionTest& out) const;
    bool    testSlide(const Tempest::Vec3& pos, const Tempest::Vec3& norm, DynamicWorldTypes::CollisionTest& out) const;

    bool    startClimb(JumpStatus ani);
    void    startDive();
    void    bufferTraversalJump();
    bool    hasBufferedTraversalJump() const;
    bool    tryStartTraversal(bool running);
    void    bufferTraversalRoll();
    bool    hasBufferedTraversalRoll() const;
    bool    tryStartTraversalRoll(bool running);
    bool    isTraversalActive() const { return traversal && traversal->active; }
    bool    isTraversalRoll() const { return traversal && traversal->active && traversal->plan.kind == TraversalSignal::Kind::RollForward; }
    const TraversalSignal::Plan& traversalPlan() const {
      static const TraversalSignal::Plan empty{};
      return traversal ? traversal->plan : empty;
      }
    float   traversalPhase() const;
    TraversalSignal::HandTargets traversalHandTargets() const;
    void    cancelTraversal();

    bool    isFalling() const;
    bool    isSlide()   const;
    bool    isInAir()   const;
    bool    isJumpUp()  const;
    bool    isClimb()   const;
    bool    isInWater() const;
    bool    isSwim()    const;
    bool    isDive()    const;

    auto    state() const { return flags; }
    // Telemetry counter only: records real MoveAlgo invocations, never advances simulation.
    uint64_t traceTickSerial() const { return movementTraceSerial; }
    bool    characterVirtualActive() const { return virtualMovementActive; }
    bool    characterVirtualReady();
    auto    characterVirtualGroundVelocity() const -> Tempest::Vec3 { return virtualGroundVelocity; }

    asset::MaterialGroup groundMaterial() const;
    auto    groundNormal() const -> Tempest::Vec3;

    auto    portalName() -> std::string_view;
    auto    formerPortalName() -> std::string_view;
    int32_t diveTime() const;

    float   waterDepthKnee()  const;
    float   waterDepthChest() const;
    // How much of the body is under water [0..1].
    float   immersion() const;
    float   waterLevel() const; // over the feet, cm
    float   wadingDepth() const; // from the soles up to the water, as its last step found it, cm
    float   falldownHeight()  const;
    bool    canFlyOverWater() const;
    bool    canFallByGravity() const;

    bool    checkLastBounce() const;
    // A short virtual step keeps an edge stop active even when the legs no longer produce root motion.
    bool    isEdgeMoveBlocked(const Tempest::Vec3& modelDirection) const;
    struct EdgeProbe final {
      bool  found = false;
      float distance = 0;
      float drop = 0;
      float supportY = 0;
      };
    // Read-only support query along a world-space direction, without the movement guard's margin.
    EdgeProbe edgeAhead(const Tempest::Vec3& direction, float range) const;

    struct MovePrefetch {
      uint64_t                                 epoch = 0;
      DynamicWorldTypes::NpcItem::MoveWorldPrefetch world;
      Tempest::Vec3                            landPos{};
      float                                    landDy = 0.f;
      DynamicWorldTypes::RayLandResult              land;
      bool                                     hasLand = false;
      Tempest::Vec3                            waterPos{};
      float                                    waterStepHeight = 0.f;
      DynamicWorldTypes::RayWaterResult             water;
      bool                                     hasWater = false;
      };
    // Thread-safe read-only pre-query of static Jolt collision, landRay and waterRay.
    bool    prefetchMoveQueries(uint64_t dt, MovePrefetch& out) const;
    void    setMovePrefetch(const MovePrefetch* p) { movePrefetch = p; }

    float   stepHeight() const; // of the guild, cm

  private:
    friend struct MoveAlgoLazyContractAccess;
    friend struct TraversalInterruptContractAccess;

    // Opt-in native movement observation, scoped to one tick; absent outside a body trace.
    struct MovementTrace;
    struct LegacyTickCtx;
    enum class TickStep : uint8_t {
      Continue,
      ReturnFalse,
      ReturnTrue,
      };

    void     applyWaterFlow(LegacyTickCtx& ctx);
    void     guardBowEdgeMove(const LegacyTickCtx& ctx);
    bool     tickVirtualWalking(LegacyTickCtx& ctx, const Tempest::Vec3& assist);
    TickStep tryLegacyStationaryFastPath(const LegacyTickCtx& ctx);
    TickStep stepLegacyMove(LegacyTickCtx& ctx);
    TickStep sampleLegacySurfaceAndJump(LegacyTickCtx& ctx);
    TickStep resolveLegacyWater(LegacyTickCtx& ctx);
    TickStep resolveLegacyAirborne(LegacyTickCtx& ctx);
    bool     resolveLegacyGround(LegacyTickCtx& ctx);

    void    tickMobsi (uint64_t dt);
    void    tickClimb (uint64_t dt);
    void    tickTraversal(uint64_t dt);
    void    followTraversal(const Tempest::Vec3& target);
    bool    holdsLedge(float u) const;
    void    releaseTraversal(bool ledge);
    TraversalSignal::Plan planTraversal(bool running, float& speedCmS); // over what is ahead, with room for it now
    void    tickJumpup(uint64_t dt);
    bool    implTick  (uint64_t dt, MvFlags fai);
    bool    tickCharacterVirtual(uint64_t dt, const Tempest::Vec3& displacement, bool standing = false,
                                 bool meleeStep = false);
    void    tickBumpSignal(uint64_t dt, const Tempest::Vec3& origin, const Tempest::Vec3& displacement,
                           const DynamicWorldTypes::NpcItem::VirtualMoveResult& moved, bool meleeStep);
    void    tickReachSignal(uint64_t dt, const Tempest::Vec3& origin, const Tempest::Vec3& displacement,
                            const DynamicWorldTypes::NpcItem::VirtualMoveResult& moved, const BumpSignal::Result& bump);
    bool    useCharacterVirtual();
    bool    preserveMovementImpulse(uint64_t generation, State previousState, std::string_view backend);

    bool    tryMove   (float x, float y, float z);
    bool    tryMove   (float x, float y, float z, DynamicWorldTypes::CollisionTest& out);
    bool    tryMove   (const Tempest::Vec3& dp, DynamicWorldTypes::CollisionTest& out);

    void    setState(State f);
    void    assertStateChange(State f);

    bool    slideDir() const;
    bool    isForward(const Tempest::Vec3& dp) const;
    bool    isBackward(const Tempest::Vec3& dp) const;
    bool    testMoveDirection(const Tempest::Vec3& dp, const Tempest::Vec3& dir) const;
    void    applyRotation(Tempest::Vec3& out, const Tempest::Vec3& in, float radians) const;
    auto    animMoveSpeed(uint64_t dt) const -> Tempest::Vec3;
    auto    npcMoveSpeed (uint64_t dt, MvFlags moveFlg) -> Tempest::Vec3;
    auto    npcFallSpeed (uint64_t dt) -> Tempest::Vec3;
    auto    go2NpcMoveSpeed (const Tempest::Vec3& dp, const Npc &tg) -> Tempest::Vec3;
    auto    go2WpMoveSpeed  (Tempest::Vec3 dp, const Tempest::Vec3& to) -> Tempest::Vec3;

    void    onMoveFailed(const Tempest::Vec3& dp, const DynamicWorldTypes::CollisionTest& info, uint64_t dt);
    void    onGravityFailed(const DynamicWorldTypes::CollisionTest& info, uint64_t dt);

    float   slideAngle()  const;
    float   slideAngle2() const;
    float   edgeMoveFraction(const Tempest::Vec3& from, const Tempest::Vec3& to) const;

    void    emitWaterSound();

    void    rayMain  (const Tempest::Vec3& pos) const;
    float   dropRay  (const Tempest::Vec3& pos, bool& hasCol) const;
    float   waterRay (const Tempest::Vec3& pos) const;
    auto    normalRay(const Tempest::Vec3& pos) const -> Tempest::Vec3;

    struct CacheLand : DynamicWorldTypes::RayLandResult {
      float         x=0, y=0, z=std::numeric_limits<float>::infinity();
      float         dy=-1.f;
      Tempest::Vec3 rayN={};
      uint64_t      epoch=0;
      uint64_t      geomEpoch=0;
      };
    struct CacheWater : DynamicWorldTypes::RayWaterResult {
      float x=0, y=0, z=std::numeric_limits<float>::infinity();
      uint64_t streamedEpoch=0;
      uint32_t liveRevision=0;
      };
    struct GuildCache {
      uint32_t guild          = uint32_t(-1);
      uint64_t navGen         = 0;
      float    stepHeight     = 50.f;
      float    slideAngle     = 0.f;
      float    slideAngle2    = 0.f;
      float    maxSlope       = 0.f;
      float    waterKnee      = 0.f;
      float    waterChest     = 0.f;
      float    falldownHeight = 0.f;
      bool     flyOverWater   = false;
      };
    const GuildCache& guildMetrics() const;

    Npc&                npc;
    const MovePrefetch* movePrefetch = nullptr;
    MovementTrace*      movementTrace = nullptr;
    uint64_t            movementTraceSerial = 0;
    // Transient: projectile callbacks may accept a new impulse during a move.
    uint64_t            movementImpulseGeneration = 0;
    mutable CacheLand   cache;
    mutable CacheWater  cacheW;
    mutable GuildCache  guildCache;

    std::string_view    portal;
    std::string_view    formerPortal;
    State               flags = Run;

    float               mulSpeed  =1.f;
    Tempest::Vec3       fallSpeed ={};
    float               fallCount=0.f;

    // Controller contacts are transient: the saved origin and movement state stay unchanged.
    bool                virtualMovementActive = false;
    bool                virtualBodyOwned = false;
    bool                npcVirtualInRange = false;
    bool                npcVirtualMobTransition = false;
    Tempest::Vec3       virtualGroundVelocity = {}; // cm/s
    Tempest::Vec3       virtualJumpVelocity = {};   // cm/ms, inherited during jump root motion
    uint64_t            itemEnableVersion = 0;
    bool                itemEnableSkipPlaced = false;
    Tempest::Vec3       itemEnableOrigin = {};
    struct BumpReachState final {
      BumpSignal::State  bump;
      ReachSignal::State reachSignal;
      WallReach          reach;
      };

    struct TraversalState final {
      TraversalSignal::JumpBuffer  jumpBuffer;
      TraversalSignal::JumpBuffer  rollBuffer;
      TraversalSignal::Plan        plan;
      TraversalSignal::HandTargets hands;
      bool                         active      = false;
      bool                         hangStarted = false;
      uint64_t                     elapsedMs   = 0;
      uint32_t                     lastRays    = 0;
      };

    BumpReachState& ensureBumpReach();
    TraversalState& ensureTraversal();

    std::unique_ptr<BumpReachState> bumpReach;

    uint64_t            climbStart=0;
    Tempest::Vec3       climbPos0={};
    float               climbHeight=0.f;
    uint8_t             jmp=0;
    bool                wallStopping = false;

    std::unique_ptr<TraversalState> traversal;

    uint64_t            diveStart  = 0;
    uint64_t            lastBounce = 0;

    static const float   gravity;
    static const float   eps;
    static const int32_t flyOverWaterHint;
    static const float   waterPadd;
  };
