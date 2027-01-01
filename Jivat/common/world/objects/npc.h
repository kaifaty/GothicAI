#pragma once

#include <functional>
#include <map>
#include "animationsound.h"
#include "particletarget.h"
#include "cameratarget.h"
#include "graphics/mesh/pose.h"
#include "graphics/mesh/animation.h"
#include "graphics/meshobjects.h"
#include "graphics/mdlvisual.h"
#include "game/gametime.h"
#include "game/movealgo.h"
#include "game/inventory.h"
#include "modkit/entityid.h"
#include "game/fightalgo.h"
#include "game/aistatetraits.h"
#include "game/damagetypes.h"
#include "game/scripttypes.h"
#include "game/rpgvocabulary.h"
#include "game/guildtraits.h"
#include "game/ragdollsave.h"
#include "game/meleedodge.h"
#include "game/meleeai.h"
#include "game/meleeimpact.h"
#include "game/meleestamina.h"
#include "game/healing.h"
#include "game/meleefighter.h"
#include "physics/dynamicworldtypes.h"
#include "physics/fracture.h"
#include "physics/ragdollstate.h"
struct PhysicsHandoffState;
#include "world/activityevents.h"
#include "world/aiqueue.h"
#include "world/npclogicalstate.h"
#include "world/actorcomponents.h"
#include "physics/npcwalkcursor.h"
#include "world/objects/attention.h"
#include "world/objects/archer.h"
#include "world/objects/npc_tables.h"
#include "world/objects/npcroutinetable.h"
#include "world/fplock.h"
#include "world/waypath.h"
#include "world/wayheights.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "world/records/npcrecord.h"

class AiOuputPipe;
struct AiState;
class VisualFx;
class Ragdoll;
class Interactive;
class ArcherAi;
class Bullet;
class WayPoint;
struct PhysicsNoise;

struct HeroDeed;
struct WorldNpcIdContract;
struct WorldDeadNpcsContract;
struct WorldMobsiIdContract;
struct MobReservationsContract;
struct WorldItemRemovedContract;

namespace modkit { class RpgRoutineRuntime; }
namespace AnimationLod { class View; }

class Npc final : public AnimationGroundSound, public ParticleTarget, public CameraTarget {
  public:
    using JumpStatus = MoveAlgo::JumpStatus;

    enum GoToHint : uint8_t {
      GT_No,
      GT_Way,
      GT_NextFp,
      GT_Enemy,
      GT_Item,
      GT_Point,
      GT_EnemyG, //deprecated
      GT_Flee,
      };

    enum HitSound : uint8_t {
      HS_NoSound = 0,
      HS_Dead    = 1
      };

    enum CastState : uint8_t {
      CS_NoCast      = 0,
      CS_Finalize    = 1,

      CS_Invest_0    = 16,
      CS_Invest_1    = 17,
      CS_Invest_2    = 18,
      CS_Invest_3    = 19,
      CS_Invest_4    = 20,
      CS_Invest_5    = 21,
      CS_Invest_6    = 22,
      CS_Invest_Last = 31,

      CS_Cast_0      = 32,
      CS_Cast_1      = 33,
      CS_Cast_2      = 34,
      CS_Cast_3      = 35,
      CS_Cast_Last   = 47,

      CS_Emit_0      = 48,
      CS_Emit_Last   = 63,
      };

    enum BeginCastResult : uint8_t {
      BC_No,
      BC_NoMana,
      BC_Cast,
      BC_Invest,
      };

    using Anim = AnimationSolver::Anim;

    Npc(World &owner, size_t instance, std::string_view waypoint, NpcProcessPolicy aiPolicy = NpcProcessPolicy::AiNormal);
    Npc(const Npc&)=delete;
    ~Npc();

    void       save(Serialize& fout, size_t id, std::string_view directory);
    void       load(Serialize& fout, size_t id, std::string_view directory);
    void       postValidate();

    void       drawVobBox(DbgPainter& p) const;
    void       drawVobRay(DbgPainter& p, const Npc& npc) const;
    // Debug overlay of the shadow melee blade: its pose during a swing and the latest contacts.
    void       drawMeleeShadow(DbgPainter& p, uint64_t now) const;
    void       updateMeleeShadow();
    // Poses the melee shadow body that updateMeleeShadow will publish. Reads and
    // writes this NPC only: the parallel animation pass calls it after the pose.
    void       prepareMeleeShadowBody();
    void       resolveMeleeContacts();
    bool       hasMeleeWindow() const;
    // Which steps after the animation pass can change this NPC (world/animationtail.h), decided by the pass.
    // shadowSkipped: the shadow loop passes it over (frozen world, JIVAT_ANIM_SKIP_FAR); keepShadow: it
    // runs for every body (bench body tracing, JIVAT_MELEE_SHADOW_CHECK).
    uint8_t    animationTailPlan(bool shadowSkipped, bool keepShadow) const;
    // JIVAT_ANIM_TAIL_CHECK: runs a step the plan skipped the old way and reports whether it changed anything.
    void       checkSkippedTailStep(uint8_t step);
    static bool skipMeleeAlly(bool player, bool selectedTarget, bool sameGuild, bool sameParty, bool enemy) {
      return !player && !selectedTarget && (sameGuild || sameParty || !enemy);
      }

    bool       setPosition (float x,float y,float z);
    bool       setPosition (const Tempest::Vec3& pos);
    void       setDirection(const Tempest::Vec3& pos);
    void       setDirection(float rotation);
    void       setDirectionY(float rotation);
    void       setRunAngle  (float angle);

    auto       transform()  const -> Tempest::Matrix4x4 override;
    auto       position()   const -> Tempest::Vec3 { return walkInterval ? walkInterval->read().position : Tempest::Vec3{x,y,z}; }
    auto       cameraBone(bool isFirstPerson = false) const -> Tempest::Vec3;
    auto       cameraMatrix(bool isFirstPerson = false) const -> Tempest::Matrix4x4;
    auto       cameraTargetBone() const -> Tempest::Vec3 override { return cameraBone(); }
    float      cameraTargetRotation() const override { return rotation(); }
    float      cameraTargetRotationRad() const override { return rotationRad(); }
    auto       cameraTargetMatrix(bool firstPerson) const -> Tempest::Matrix4x4 override { return cameraMatrix(firstPerson); }
    bool       cameraTargetSwim() const override { return isSwim(); }
    bool       cameraTargetInAir() const override { return isInAir(); }
    bool       cameraTargetJump() const override { return isJump(); }
    bool       cameraTargetDead() const override { return isDead(); }
    std::string_view cameraTargetScheme() const override;
    std::string_view cameraTargetPosScheme() const override;
    float      rotation() const;
    float      rotationRad() const;
    float      rotationY() const;
    float      rotationYRad() const;
    float      runAngle() const { return runAng; }
    float      fatness() const { return bdFatness; }
    const Bounds& bounds() const { return visual.bounds(); }
    auto       bBox() const -> const Tempest::Vec3*;
    auto       bBoxCol() const -> const Tempest::Vec3*;

    void       stopDlgAnim(bool atEase=false);  // atEase: its line is over, the hands come to rest slowly
    void       clearSpeed();
    bool       resetPositionToTA();
    // Construction order of this process's NPCs (game/gamescript_startupfloor.h hides newer bodies while replaying a fix).
    uint32_t   creationSeq() const { return creationSeqValue; }
    // The insert-time floor fix of a fresh world start is still pending (game/gamescript_startupfloor.h). Runtime only.
    bool       startupFloorPending() const { return startupFloorPendingValue; }
    void       setStartupFloorPending(bool p) { startupFloorPendingValue = p; }
    // Final position, rotation, point and body transform as text; the load probe compares runs with it.
    std::string startupFloorDigest() const;
    // Stand-only reuse after death or an airborne/climbing episode timeout.
    void       resetNavigationEpisode();

    void       setProcessPolicy(NpcProcessPolicy t);
    auto       processPolicy() const -> NpcProcessPolicy { return aiPolicy; }
    // Simulation tier (world/npcsimtier.h), separate from processPolicy. Runtime only, not saved.
    NpcSimTier simTier() const { return actorSimulation.tier; }
    bool       hasSimTier() const { return actorSimulation.assigned; }
    void       setSimTier(NpcSimTier t);
    void       setSimTierOverride(std::optional<NpcSimTier> t);
    auto       simTierOverride() const -> std::optional<NpcSimTier> { return actorSimulation.overrideTier; }

    bool       hasStatusEffects() const noexcept { return hasStatusEffectsFlag; }
    void       setHasStatusEffects(bool hasAny) noexcept { hasStatusEffectsFlag = hasAny; }
    bool       isFleeing() const noexcept { return go2.flag == GT_Flee || statusFleeActive; }
    bool       isPlayer() const;
    bool       inTransit() const;
    void       setWalkMode(WalkBit m);
    WalkBit    walkMode() const;
    bool       usesSimplifiedMovement() const {
      return physic.isLogical() || usesGraphMovement();
      }
    // A logical actor can still be timed by the action's animation, e.g.
    // turning into a chair or finishing a swing. Only routes use graph speed.
    bool       usesGraphMovement() const {
      return actorSimulation.tier==NpcSimTier::Simplified && !simpleMovement.nativeFallback &&
             aiPolicy!=NpcProcessPolicy::Player && implUsesSimplifiedMovement();
      }
    bool       canDeferIdleMonsterTick() const;
    bool       graphMovementFallback() const { return simpleMovement.nativeFallback; }
    bool       nativeCombatMovement() const;
    bool       nativeMobsiApproach() const;
    bool       nativeMobsiTransition() const;
    auto       simplifiedBodyState() const -> std::optional<BodyState>;
    float      simplifiedMoveSpeed() const;
    // The same in another walk mode (WM_Walk, WM_Run), cm per ms of world time: the society export.
    float      simplifiedMoveSpeed(WalkBit mode) const;
    bool       hasCampfireActivity() const;
    bool       canSuspendCampfireBody() const;
    bool       hasRestingBodyActivity() const;
    bool       canSuspendRestingBody() const;
    bool       bodySuspended() const { return physic.bodySuspended(); }
    bool       logicalPhysics() const { return physic.isLogical(); }
    bool       restingBodySuspended() const { return restingBody && bodySuspended(); }
    bool       suspendDistantBody(bool resting);
    void       resumeBody(PhysicsDemand::Site site=PhysicsDemand::Site::current());

    void       tick(uint64_t dt);
    const NpcLogicalState& logicalBodyState() const { return logicalBody; }
    void       syncLogicalBodyState(bool rebuild=false);
    void       suspendLogicalBodyState();
    void       tickAnimationTags();
    bool       startClimb(JumpStatus jump);
    void       bufferTraversalJump() { mvAlgo.bufferTraversalJump(); }
    bool       hasBufferedTraversalJump() const { return mvAlgo.hasBufferedTraversalJump(); }
    bool       tryStartTraversal(bool running) { return mvAlgo.tryStartTraversal(running); }
    void       bufferTraversalRoll() { mvAlgo.bufferTraversalRoll(); }
    bool       hasBufferedTraversalRoll() const { return mvAlgo.hasBufferedTraversalRoll(); }
    bool       tryStartTraversalRoll(bool running) { return mvAlgo.tryStartTraversalRoll(running); }
    bool       isTraversalActive() const { return mvAlgo.isTraversalActive(); }
    bool       isTraversalRoll() const { return mvAlgo.isTraversalRoll(); }
    bool       isInParkourTraversal() const;
    bool       startTraversalXsomaClip(const char* clipName);
    void       stopTraversalXsomaClip(bool immediate = false);
    bool       updateTraversalXsomaVisual(uint64_t nowTick);
    bool       interruptTraversalToRagdoll(Npc* attacker, const Bullet* b, int32_t splId,
                                           const Tempest::Vec3* contactVelCmS = nullptr,
                                           const Tempest::Vec3* impulseNs = nullptr);
    TraversalSignal::HandTargets traversalHandTargets() const { return mvAlgo.traversalHandTargets(); }

    auto       world() -> World&;
    auto       world() const -> const World&;

    modkit::EntityId entityId() const { return actorSimulation.id; }
    void             setEntityId(modkit::EntityId id) { actorSimulation.id = id; }

    auto       centerPosition() const -> Tempest::Vec3;
    auto       collosionCenter() const -> Tempest::Vec3;
    Npc*       lookAtTarget() const;
    auto       portalName() -> std::string_view;
    auto       formerPortalName() -> std::string_view;

    float      qDistTo(const Tempest::Vec3 pos) const;
    float      qDistTo(const WayPoint* p) const;
    float      qDistTo(const Npc& p) const;
    float      qDistTo(const Interactive& p) const;
    float      qDistTo(const Item& p) const;
    auto       fightDistanceTo(const Npc& npc) const -> Tempest::Vec3;

    void       updateAnimation(uint64_t dt, bool force = false, const AnimationLod::View* coverageView = nullptr);
    // the own head's face and eyes, after the pose of the frame (main thread: it uploads the deformation)
    void       updateFace() { visual.updateFace(*this); }
    void       updateTransform();
    // Animation LOD (world/animationlod.h): an NPC outside the frustum keeps the
    // skipped frames' dt here; the next updateAnimation of any caller applies it.
    void       deferAnimation(uint64_t dt);
    void       deferDistantAnimation(uint64_t dt, uint64_t now) {
      deferAnimation(dt);
      visual.skipAnimationSoundsThrough(now);
      }
    bool       hasDeferredAnimation() const { return actorAnimation.pending>0; }
    void       deferSocietyAnimation(uint64_t dt);
    bool       hasSocietyAnimationDebt() const { return actorAnimation.societyDebt || societyPoseSuspended; }
    bool       needsLayerPoseUpdate() const { return visual.pose().needsLayerPoseUpdate(); }
    bool       canPauseDistantPose(uint64_t gestureLead) const;
    bool       settledFurniturePose() const;
    // Logic is about to read this NPC's bones: apply the deferred frames now.
    // Main thread only, outside the parallel pass; a no-op otherwise.
    void       syncDeferredAnimation() const;
    // Whose pose the world logic reads every frame: never deferred.
    bool       animationLodPinned(bool allowSettledFurniture=false) const;
    void       setAnimationLodTargeted(bool t) { animLodTargeted = t; }
    uint32_t   animationLodSeed() const { return animLodSeed; }
    // Far NPC tick (world/npcsimtick.h): world time not yet handed to tick(), its rhythm. Runtime only, not saved.
    auto       simTick() -> NpcSimTick::State& { return actorSimulation.clock; }
    auto       simTick() const -> const NpcSimTick::State& { return actorSimulation.clock; }
    uint64_t   pendingSimTick() const;

    std::string_view displayName() const;
    auto       displayPosition() const -> Tempest::Vec3;
    void       setVisual    (std::string_view visual);
    void       setVisual    (const Skeleton*  visual);
    bool       hasOverlay   (std::string_view sk) const;
    bool       hasOverlay   (const Skeleton*  sk) const;
    void       addOverlay   (std::string_view sk, uint64_t time);
    void       addOverlay   (const Skeleton*  sk, uint64_t time);
    void       delOverlay   (std::string_view sk);
    void       delOverlay   (const Skeleton*  sk);

    bool       toggleTorch();
    void       setTorch(bool use);
    bool       isUsingTorch() const;

    void       setVisualBody (int32_t headTexNr, int32_t teethTexNr,
                              int32_t bodyVer, int32_t bodyColor,
                              std::string_view body, std::string_view head);
    void       updateArmor   ();
    std::string bodyVisual   () const;
    void       setSword      (ItemView&& sword);
    void       setRangedWeapon(ItemView&& bow);
    void       setShield     (ItemView&& shield);
    void       setMagicWeapon(Effect&& spell);
    void       setSlotItem   (ItemView&& itm, std::string_view slot);
    void       setStateItem  (ItemView&& itm, std::string_view slot);
    void       setAmmoItem   (ItemView&& itm, std::string_view slot);
    void       clearSlotItem (std::string_view slot);
    // the quiver on the right hip while a bow (not a crossbow) is equipped, with the carried arrows in it
    // by steps (graphics/mesh/quiver); cheap when nothing changed: called every tick and on the view's update
    void       updateQuiver  ();
    // the reload's hook: n arrows taken out of the quiver and held, shown that many less
    void       setQuiverTaken(int n);
    // fitted anew (the test bench's quiver place)
    void       refitQuiver();
    Quiver::Probe quiverProbe() const { return visual.quiverProbe(); }
    float      quiverCostUs() const { return visual.quiverCostUs(); }
    float      quiverCpuUs() const { return visual.quiverCpu(); }
    int        quiverRays() const { return visual.quiverRayCount(); }
    float      quiverRayUs() const { return visual.quiverRayCost(); }
    float      quiverClearance() const { return visual.quiverClearance(); }
    std::vector<Tempest::Vec3> quiverSurface(int rings, int around) const { return visual.quiverSurface(rings,around); }
    void       setPhysic     (DynamicWorldTypes::NpcItem&& item);
    void       setFatness    (float f);
    void       setScale      (float x,float y,float z);

    bool       setAnim(Anim a);
    auto       setAnimAngGet(Anim a) -> const Animation::Sequence*;
    auto       setAnimAngGet(Anim a, uint8_t comb) -> const Animation::Sequence*;
    void       setAnimRotate(int rot);
    bool       setAnimItem(std::string_view scheme, int state, bool allowMissing = false);
    void       stopAnim(std::string_view ani);
    void       startFaceAnim(std::string_view anim, float intensity, uint64_t duration);
    float      faceWeight(std::string_view anim);  // how much of the face anim shows now, 0..1 (test bench)
    // the facial gestures of the line it starts to say (say.cues); a gesture by hand: side 'L'/'R', 0 - by the seed
    void       startCues(std::shared_ptr<const SpeechCues::Plan> plan, bool voiced);
    bool       startCue(std::string_view name, char side);
    float      cueWeight(std::string_view name);   // how much of the gesture shows now, 0..1 (test bench)
    // a leak of a felt emotion (say.leak) by hand, with the liar's blinks; its strongest weight as shown now
    bool       startLeak(std::string_view felt, bool lower);
    float      leakWeight();
    // a voiced line starts: the mouth follows the voice (LipSync)
    void       startSpeech(const Tempest::Sound& voice, std::string_view name = {});  // name: of the line (the seed of the face)
    void       startSpeech(std::shared_ptr<LipSync::Track> voice);
    // its voice sounds now: a voiced line moves its mouth or holds its output (a head without mouth shapes)
    bool       isVoiceSounding() const;
    // the face track of a line of the AI (say_face): the voice of the line `line` plays it, in any order with it
    void       setFaceTrack(std::shared_ptr<const SpeechFace::Track> track, std::string_view line);
    // of the line it starts to say: its gestures follow it; line: its id of the AI (its brows follow the mood too);
    // holdMs: the mood stays its own that long (the face of the line held, the face it listens with)
    void       setTalkMood(std::string_view mood, std::string_view line = {}, uint64_t holdMs = 0);
    // the hero (or an npc: speaker) speaks to it for the next `ms` - its attitude to the speaker is the face it
    // listens with; words of him came; it thinks of an answer for the next `ms` (0: it answers now)
    void       listenTo(uint64_t ms, const Npc* speaker = nullptr);
    void       stopListening();
    void       heardWords();
    void       thinkOfAnswer(uint64_t ms);
    // the accents of its voice of the line `line` (an id of the AI) said so far, for `listener` it says it to (its
    // nods on them): -1 - not that line, or neither of them has speech_brows to find them by
    int32_t    voiceAccents(std::string_view line, const Npc& listener);
    void       stopSpeech();
    bool       stopItemStateAnim();
    bool       hasAnim(std::string_view scheme) const;
    bool       hasAnim(Anim a) const;
    bool       waitingForAttack(Anim a);
    bool       hasSwimAnimations() const;
    bool       isFinishingMove() const;

    auto       animMoveSpeed(uint64_t dt) const -> Tempest::Vec3;

    bool       isJumpAnim() const;
    bool       isFlyAnim() const;
    bool       isFalling() const;
    bool       isFallingDeep() const;
    bool       isSlide() const;
    bool       isInAir() const override;
    bool       isJump() const;
    bool       isJumpUp() const;
    bool       isStanding() const;
    bool       isSwim() const;
    bool       isInWater() const;
    bool       isDive() const;
    float      waterImmersion() const; // share of the body under water
    Tempest::Vec2 bodyWetness() const; // of its clothes: 0..1, up to which height, cm
    float      waterLevel() const;     // of the water over the feet, cm
    void       touchWater();           // its feet are in the water: the clothes get wet
    float      wadingDepth() const;    // of the feet under the water, 0 on the dry, casts no ray
    // Passive navigation-dataset readout; no movement or gaze state is changed.
    Tempest::Vec3 navigationGroundNormal() const { return mvAlgo.groundNormal(); }
    bool navigationClimbing() const { return mvAlgo.isClimb(); }
    bool       isCasting() const;

    void       setTalentSkill(Talent t,int32_t lvl);
    int32_t    talentSkill(Talent t) const;

    void       invalidateTalentOverlays(Talent t);
    void       invalidateTalentOverlays();

    void       setTalentValue(Talent t,int32_t lvl);
    int32_t    talentValue(Talent t) const;
    int32_t    hitChance(Talent t) const;

    void       setRefuseTalkSeconds(int32_t seconds);
    bool       isRefuseTalk() const;

    int32_t    mageCycle() const;
    bool       canSneak() const;
    int32_t    attribute (Attribute a) const;
    void       changeAttribute(Attribute a, int32_t val, bool allowUnconscious);
    int32_t    protection(Protection p) const;
    void       changeProtection(Protection p, int32_t val);

    uint32_t   instanceSymbol() const;
    uint32_t   guild() const;
    bool       isMonster() const;
    bool       isHuman() const;
    void       setTrueGuild(int32_t g);
    int32_t    trueGuild() const;
    int32_t    magicCyrcle() const;
    int32_t    level() const;
    int32_t    experience() const;
    int32_t    experienceNext() const;
    int32_t    learningPoints() const;
    int32_t    diveTime() const;

    void      setAttitude(Attitude att);
    Attitude  attitude() const { return permAttitude; }

    bool      isFriend() const;

    void      setTempAttitude(Attitude att);
    Attitude  tempAttitude() const { return tmpAttitude; }

    void      startDialog(Npc& other);
    bool      startState(ScriptFn id, std::string_view wp);
    bool      startState(ScriptFn id, std::string_view wp, gtime endTime, bool noFinalize);
    void      clearState(bool noFinalize);
    BodyState bodyState() const;
    BodyState bodyStateMasked() const;
    bool      hasState(BodyState s) const;
    bool      hasStateFlag(BodyState flg) const;
    bool      spellFrozen() const;

    void      setToFightMode(const size_t item);
    void      setToFistMode();
    void      setToBowMode(const size_t item);

    void      aiPush(AiQueue::AiAction&& a);
    void      resumeAiRoutine();
    // A routine activity run by events (world/activityevents.h): a wake for its automaton, ignored
    // when the state polls its Loop; stopping it gives its object's reservation up.
    void      wakeActivity(uint16_t wakes);
    void      stopActivityEvents(uint16_t why);
    // MobReservations: the reservation of a use not yet attached expired or another NPC took the object.
    void      loseActivityReservation();
    ActivityEvents::Stage activityStage() const { return activityEvents.stage; }
    // external AI control (ai_bridge): routines and script perceptions are paused
    void      setExternalControl(bool e);
    bool      isExternalControl() const  { return externalCtrl; }

    bool      canSwitchWeapon() const;
    bool      closeWeapon(bool noAnim);
    bool      drawWeaponFist();
    bool      drawWeaponMelee();
    bool      drawWeaponBow();
    bool      drawMage(uint8_t slot);
    bool      drawSpell(int32_t spell);
    void      emitDrawWeapon();
    auto      weaponState() const -> WeaponState;

    bool      canFinish(Npc &oth);
    void      fistShoot();
    bool      blockFist();
    bool      finishingMove();
    bool      isMeleeDownStrike(Anim anim, WeaponState ws) const;
    // Frames of the finishing chop's stroke down: from the top the blade's tip falls from to where it rests at its lowest.
    static std::optional<std::pair<uint32_t,uint32_t>> meleeFinishStroke(const std::vector<float>& tipHeight);
    static bool isFinishSequence(const Animation::Sequence& seq);
    void      swingSword();
    bool      swingSwordL();
    bool      swingSwordR();
    bool      blockSword();
    bool      hasStamina() const;
    float     stamina() const;
    float     staminaMax() const;
    float     staminaFraction() const;
    bool      isStaminaExhausted() const;
    bool      isMeleeStunned() const { return meleeCombat && meleeCombat->stunUntil!=0 && implIsMeleeStunned(); }
    bool      meleeStunSecondBeat() const { return !meleeCombat || meleeCombat->stunBeat; }
    void      startMeleeStun(Npc& by, std::string_view reason);
    void      endMeleeAiSpecial();
    // Charged forward strike: transient windup/hold and an ordinary event-driven release.
    bool      canMeleeCharge() const;
    bool      beginMeleeCharge();
    void      releaseMeleeCharge();
    void      cancelMeleeCharge(std::string_view reason);
    bool      isMeleeCharging() const;
    bool      isMeleeChargeReleasing() const;
    float     meleeChargeMultiplier() const;
    void      meleeChargeTap(uint64_t heldMs);
    // The melee dodge ([GAME] melee_dodge, game/meleedodge): that way relative to the facing, the move by the
    // armour, its stamina, its window without incoming harm. Any npc may call it; the hero's input does
    // (PlayerControl). false: refused, no animation, or the pose did not take it. The playing dodge is told by
    // its animation (a BS_PARADE layer named T_<1H|2H|FIST><DASH|ROLL|ROLLHEAVY><B|L|R|F>); saves keep nothing.
    bool      meleeDodge(MeleeDodge::Direction direction);
    bool      isMeleeDodging() const;
    bool      isMeleeDodgeRoll() const;    // a roll or a heavy roll plays: foot IK off, as in a jump
    bool      isMeleeDodgeInvulnerable() const;
    // ms until its own blow's next contact (the optimal frame, after its speed and hit stop); none: no blow
    std::optional<uint64_t> nextMeleeContactMs() const;
    auto      beginCastSpell() -> BeginCastResult;
    void      endCastSpell(bool playerCtrl = false);
    void      setActiveSpellInfo(int32_t info);
    int32_t   activeSpellLevel() const;
    bool      aimBow();
    bool      shootBow(Interactive* focOverride = nullptr);
    bool      hasAmmunition() const;
    // an arrow (a bolt) is put in, ready to shoot
    bool      isBowLoaded() const;

    // the bow aimed by hand (game/archery): the hero's input drives it (PlayerControl)
    Archer&        archer();
    const Archer*  archerPtr() const;
    Archer::Stage  archerStage() const;
    bool           archerAiIdle() const;
    void           setManualAim(bool on, const Tempest::Vec3& point = {}, const Tempest::Vec2& sway = {},
                                const Tempest::Vec2& tremor = {}, const Tempest::Vec3& shake = {});
    bool           hasManualAim() const;
    // the stance aiming by hand: crouched 0..1, leaning out sideways -1 (left)..1 (right), the bow canted
    // for a quick shot 0..1, as smooth as whoever drives it makes it (PlayerControl); stepping -1 (back)..1
    // (forward)
    void           setAimStance(float crouch, float peek, float cant = 0, float walk = 0, bool stopWalk = false);
    float          aimCrouch() const;
    float          aimPeek()   const;
    float          aimCant()   const;
    float          aimWalk()   const;
    bool           isAimWalkStopped() const;
    bool           isEdgeMoveBlocked(const Tempest::Vec3& modelDirection) const {
      return mvAlgo.isEdgeMoveBlocked(modelDirection);
      }
    // Passive stand measurement; never advances the actor or changes its guard.
    MoveAlgo::EdgeProbe navigationEdgeAhead(const Tempest::Vec3& direction,float range) const {
      return mvAlgo.edgeAhead(direction,range);
      }
    // The manual stance looks from the hero's shoulder toward the crosshair, independently of the camera.
    auto           aimLookAt(const Tempest::Vec3& target) const -> Tempest::Vec3;
    void           setAimLook(const Tempest::Vec3& dir);
    auto           aimLook()   const -> Tempest::Vec3;
    // the animation of that name plays k times as fast from its next start (the reload by dexterity)
    void           setAnimSpeed(std::string_view name, float k) { if(walkInterval) wakeSociety(); visual.setAnimSpeed(name,k); }
    // how far the animation of that name has played, 0..1; -1: it does not play
    float          animProgress(std::string_view name) const;
    auto           manualAimPoint() const -> Tempest::Vec3;
    auto           manualAimSway() const -> Tempest::Vec2;
    auto           manualAimTremor() const -> Tempest::Vec2;
    auto           manualAimShake() const -> Tempest::Vec3;
    bool           isAimSteady() const;
    float          aimTrackError() const { return visual.aimTrackError(); }
    // the arrow on the string as posed: its nock, where it points (the crosshair, the shot)
    bool           arrowRay(Tempest::Vec3& pos, Tempest::Vec3& dir) const;
    bool           aimAttachmentBounds(bool ammo, Tempest::Matrix4x4& matrix, Tempest::Vec3 (&bounds)[2]) const {
      return visual.aimAttachmentBounds(ammo,matrix,bounds);
      }
    // lets the arrow go along the arrow: drawn that far, thrown off by the release
    bool           releaseArrow(float draw, const Archery::Stats& st);
    // one frame of the bow aimed by hand at `at`, the hero's (PlayerControl) or an npc's (ArcherAi): the
    // caller fills draw, breath, the stance and dt; the turn, ready, reload and loaded are measured here,
    // the reload plays as fast as the stats say; true: an arrow left
    bool           tickManualAim(const Tempest::Vec3& at, Archer::Input in, const Archery::Stats& st);
    // the upper body can aim by hand (Aim on, the bones there): else an npc shoots by the dice
    bool           canAimByHand() const { return visual.isAimValid(); }
    ArcherAi&      archerAi();
    // the bow aimed by hand no more: the reload's tempo back, the string let down, no aim point; idle: back
    // to standing with the bow (the hero; an npc's fight plays its own animation)
    void      endManualAim(bool idle);
    // where an arrow passing from-to hits this one, t: how far from 'from'
    auto      rayHitZone(const Tempest::Vec3& from, const Tempest::Vec3& to, float& t, size_t* bone = nullptr) const -> HitZones::Zone;
    bool      hitZoneCenter(HitZones::Zone z, Tempest::Vec3& at) const;
    std::string hitZonesDump() const { return visual.hitZonesDump(); }
    void        hitZonesPosed(std::vector<HitZones::Posed>& out) const { visual.hitZonesPosed(out); }
    void        fitHitZones() { visual.fitHitZones(); }
    std::string bowDump() const { return visual.bowDump(); }
    std::string animInfo(std::string_view name) const { return visual.animInfo(name); }
    std::string bladePath(std::string_view name, float length) const { return visual.bladePath(name,length); }
    // ms the animation of that name takes as this one plays it (its overlays: the trained archers' reload)
    float       animTime(std::string_view name) const { return visual.animTime(name); }
    float       animTime(const Animation::Sequence* sq) const { return visual.animTime(sq); }
    // the test bench: hit, it neither stumbles nor flinches (a target that keeps its pose)
    void        setBenchStill(bool s) { benchStill = s; }
    bool        isBenchStill() const { return benchStill; }

    bool      isEnemy(const Npc& other) const;
    bool      isDead() const { return aiState.traits.has(AiStateTraits::Dead); }
    bool      isLie() const;
    bool      isUnconscious() const { return aiState.traits.has(AiStateTraits::Unconscious); }
    bool      isDown() const { return isDead() || isUnconscious(); }
    bool      isMeleeKnockedDown() const { return meleeCombat && meleeCombat->knockdown; }
    bool      isHighFallRagdoll() const { return highFallRagdoll; }
    bool      isLiveRagdollFall() const { return isMeleeKnockedDown() || highFallRagdoll; }
    bool      isParkourSkillpacksActive() const;
    void      setParkourControlInput(float forwardInput, float strafeInput, bool walkModeFlag, float facingRotRad);
    void      setParkourSkillEnabled(uint8_t skillBit, bool enabled);
    bool      isParkourSkillEnabled(uint8_t skillBit) const;
    bool      triggerParkourPushRecovery(const Tempest::Vec3& impulseNs);
    void      stopParkourSkillpacks(bool blend = true);
    bool      isMotionMatchEnabled() const;
    bool      isMotionMatchActive() const;
    bool      isFreeLocomotionForMotionMatch() const;
    void      applyMotionMatchControl(uint64_t dt, float forwardInput, float strafeInput,
                                      bool walkModeFlag, bool sneakModeFlag, bool sprintModeFlag,
                                      float turnYawDeltaRad);
    bool      updateMotionMatchVisual(uint64_t dt, bool force = false);
    void      deactivateMotionMatch(bool immediate = false);
    bool      canHandoffPhysicsToMotionMatch() const;
    bool      handoffPhysicsToMotionMatch(const PhysicsHandoffState& handoff, float groundYCm);
    Tempest::Vec3 motionMatchMoveDelta(uint64_t dt) const;
    struct BodyImpactWindow final {
      uint64_t until = 0;
      float speed = 0; // centimetres per millisecond, as damageFall expects
      bool add(uint64_t now, float incoming) {
        if(incoming<=0.f) return false;
        if(speed==0.f) until=now+300;
        if(incoming<=speed) return false;
        speed=incoming;
        return true;
        }
      float take(uint64_t now) {
        if(speed==0.f || now<until) return 0.f;
        const float result=speed;
        clear();
        return result;
        }
      void clear() { until=0;speed=0; }
      };
    static bool canTakeBodyImpact(bool enabled, bool unconscious, bool dead, bool immortal) {
      return enabled && !unconscious && !dead && !immortal;
      }
    Npc* bodyImpactCulprit() const;
    bool hasBodyImpactSpellFlight() const { return ragdollState && ragdollState->bodyImpactSpellFlight; }
    void recordBodyImpact(float speedCmMs, Npc* culprit, const char* source);
    static bool canAccumulateMeleePosture(bool enabled, bool blocked, bool knockedDown, bool down) {
      return enabled && !blocked && !knockedDown && !down;
      }
    bool      isAttack() const { return aiState.traits.has(AiStateTraits::Attack); }
    bool      isTalk() const { return aiState.traits.has(AiStateTraits::Talk); }
    // whom this npc talks or listens to, for a while: it looks at them (gaze)
    void      setTalkPartner(Npc* other, uint64_t ms);
    Npc*      talkPartner() const;
    // it looks at a point until then, before anything else (the test bench)
    void      lookAtPoint(const Tempest::Vec3& at, uint64_t until) { lookPoint = at; lookPointUntil = until; }
    // where the gaze looks: the partner, where a script says, the hero's focus, what caught the eye; whom: the npc
    // whose head it is, if it is one
    auto      gazeTarget(Tempest::Vec3& at, const Npc** whom = nullptr) const -> Gaze::Source;
    Npc*      attentionTarget() const { return attentionState ? attentionState->target() : nullptr; }

    bool      isAttackAnim() const;
    auto      animNames() const -> std::string; // the playing animations, for debugging
    void      flinch(const Flinch::Hit& hit); // the upper body gives way to a blow (also the test bench)
    void      bumpReaction(const BumpHit& hit);
    // the hands to a wall ahead, the stand of a body pressed into it (game/reachsignal): seen only
    MoveAlgo::WallReach wallReach() const;
    float     haltShown() const; // 0..1 of the stand shown instead of the run (the bench)
    bool      queueBumpChain(const Tempest::Vec3& thrown, float strength, float height);
    bool      isPrehit() const;
    bool      isImmortal() const;

    // Pure native state for the passive body observer. No queue materialization, RNG, animation
    // start or perception callback is performed by these probes.
    struct BodyObservationState final {
      uint32_t bodyState = 0;
      uint8_t weaponState = 0;
      uint32_t weaponSymbol = 0;
      int32_t weaponLength = 0;
      int32_t skill = 0;
      uint8_t skillTalent = 0;
      int32_t fightTactic = 0;
      int32_t primitive = 0;
      uint64_t choiceId = 0;
      uint64_t faiWaitMs = 0, aniWaitMs = 0, aiWaitMs = 0, outputWaitMs = 0, segmentRemainingMs = 0;
      bool faiGate = false, aniGate = false, aiGate = false, outputGate = false;
      bool attackAnim = false, prehit = false, defence = false, jumpBack = false;
      bool defWindow = false, parWindow = false, interruptible = false;
      bool nativeEligible = false;
      bool hasMove = false, hasLeft = false, hasRight = false, hasBack = false;
      bool hasAttack = false, hasAttackLeft = false, hasAttackRight = false, hasBlock = false;
      };
    struct BodyObservationTarget final {
      float fightDistanceCm = 0, attackRangeCm = 0, gRangeCm = 0, closeupRangeCm = 0;
      bool inWRange = false, inGRange = false, inCloseup = false, focus30 = false, focus5 = false;
      bool meleeLineClear = false;
      };
    auto      bodyObservationState() const -> BodyObservationState;
    auto      bodyObservationTarget(const Npc& target) const -> BodyObservationTarget;
    // Read-only debugging evidence; these privileged ray/pose fields are never actor inputs.
    void      traceVisibilityDiagnostic(std::string_view sourcePhase, bool force=false) noexcept;

    void      setPerceptionTime   (uint64_t time);
    void      setPerceptionEnable (PercType t, size_t fn);
    void      setPerceptionDisable(PercType t);

    bool      perceptionProcess(Npc* pl, SensesBit sensedPlayer);
    bool      perceptionProcess(Npc& pl, Npc *victim, float quadDist, PercType perc, const std::shared_ptr<HeroDeed>& deed = {});
    // a perception held back by GameHost::takePerception, given to the scripts after all
    bool      passPerception(Npc& other, Npc* victim, PercType perc);
    // A physical impact has a location, independent of a known actor.
    bool      hearPhysicsNoise(const PhysicsNoise& noise);
    // A free NPC's brief investigation; normal perceptions and dialogue retain priority.
    bool      startPhysicsInvestigation(const Tempest::Vec3& at, uint64_t scanMs);
    bool      isPhysicsInvestigating() const { return physicsNoise && physicsNoise->investigationUntil!=0; }
    std::string_view physicsInvestigationResult() const { return physicsNoise ? physicsNoise->investigationReason : std::string_view{}; }
    void      stopPhysicsInvestigation(bool resume, std::string_view reason="interrupted");
    bool      canHearPhysicsNoise() const;
    bool      hasPerc(PercType perc) const;
    float     perceptionRange(PercType perc) const;
    bool      canWitnessDeed(const Npc& culprit, const Npc* victim, PercType perc) const;
    // Transient command scope, deliberately absent from saves. Native NPC fights
    // and ordinary item transfers do not acquire a crime mark.
    void      setServerDeed(std::string_view kind, Npc* victim = nullptr, size_t count = 0,
                           std::string_view owner = {});
    void      clearServerDeed();
    bool      isServerDeed(std::string_view kind, const Npc* victim = nullptr) const;
    const char* serverDeedSimulationError();
    void      consumeServerAttack();
    bool      hasServerDeedAllocated() const noexcept { return bool(serverDeed); }
    bool      hasPhysicsNoiseAllocated() const noexcept { return bool(physicsNoise); }
    bool      hasBodyBloodAllocated() const noexcept { return bool(bodyBlood); }
    bool      hasItemUseFoodAllocated() const noexcept { return bool(itemUseFood); }
    bool      hasCharacterVisualAllocated() const noexcept { return bool(characterVisual); }
    bool      hasAttentionAllocated() const noexcept { return bool(attentionState); }
    bool      hasAiQueueOverlayAllocated() const noexcept { return bool(aiQueueOverlay); }
    bool      hasParkourInputAllocated() const noexcept { return bool(parkourInput); }
    bool      hasRangedAllocated() const noexcept { return bool(ranged); }
    bool      hasRagdollStateAllocated() const noexcept { return bool(ragdollState); }
    bool      hasMeleeCombatAllocated() const noexcept { return bool(meleeCombat); }
    uint32_t  perceptionTableIdForContract() const noexcept { return perceptionTableId; }
    uint32_t  talentTableIdForContract() const noexcept { return talentTableId; }
    uint32_t  protectionTableIdForContract() const noexcept { return protectionTableId; }
    void      setNonlethalFight(Npc& target);
    bool      isNonlethalFight(const Npc& other) const;
    uint64_t  percNextTime() const;

    auto      interactive() const -> Interactive* { return currentInteract; }
    bool      setInteraction(Interactive* id, bool quick=false);
    void      quitInteraction();
    void      processDefInvTorch();

    auto      detectedMob() const -> Interactive*;
    void      setDetectedMob(Interactive* id);

    bool      isInState  (ScriptFn stateFn) const;
    bool      isInRoutine(ScriptFn stateFn) const;
    bool      wasInState (ScriptFn stateFn) const;
    uint64_t  stateTime() const;
    void      setStateTime(int64_t time);

    void      addRoutine(gtime s, gtime e, uint32_t callback, std::string_view point);
    // a day the scripts did not give (ai_bridge, the director's npc's): entries added after this replace it
    void      clearRoutine();
    const std::vector<NpcRoutineTable::Row>& routineRows() const noexcept;
    bool      isSharedRoutines() const noexcept { return routines && routines->immutable; }
    void      setRoutines(std::shared_ptr<NpcRoutineTable::SharedTable> shared);
    void      ensureUniqueRoutines();

    // the daily routine, read-only: for tools outside the scripts (the AI bridge)
    struct RoutineInfo final {
      gtime            start;
      gtime            end;
      ScriptFn         state;
      std::string_view point;
      const WayPoint*  waypoint = nullptr;  // the point the engine resolved (World::findPoint), null if none
      };
    void      forEachRoutine(const std::function<void(const RoutineInfo&)>& f) const;
    // Index (in forEachRoutine order) of the entry in force now, -1 without routines: diagnostics only.
    int       currentRoutineIndex() const;
    ScriptFn  currentState() const { return aiState.funcIni; }
    // Re-reads the cached dead/unconscious/talk/attack answers; also needed when the rules' state tables change.
    void      refreshAiStateStatus();
    static bool supportsSocietyActivity(const ActivityEvents::Record& activity);
    const WayPoint* societyWaitingPoint() const;
    bool      societyFurnitureHold() const;
    bool      isSettledSleep() const;
    bool      societyGestureNeedsPose(uint64_t leadMs) const;
    std::string_view societyRoutineBlocker(std::string_view state, bool groupPilot, bool wide) const;
    std::string_view societyRoutineBlocker(std::string_view state, bool groupPilot, bool wide,
                                           const WayPoint* routinePoint, std::optional<bool> furnitureHold) const;
    bool      trySocietyEarlyTick(bool standalone = false);
    bool      tryFarNativeIdle(uint64_t& nextActionMs);
    bool      tryFarMonsterSleep(gtime& windowEnd);
    bool      societyWalkReady() const;
    void      stepSocietyWalk(uint64_t dt);
    bool      societyWalkOwned() const { return societyWalkOwnedValue; }
    void      holdSocietyWalk();
    void      releaseSocietyWalk();
    void      applySimTier(NpcSimTier t);
    void      publishSimTier(NpcSimTier next,bool streamPhysics);
    void      setLogicalPhysics(bool logical);
    bool      createLogicalBody() const;
    bool      canDeferIdleMonsterBody() const;
    bool      canSleepMonsterRest() const;
    void      wakeSociety();
    // The initializer has run; installing funcIni alone does not start the state.
    bool      isStateStarted() const { return aiState.started; }
    Npc*      stateOther() const { return currentOther; }  // ai_bridge: whom the script state is about
    void      multSpeed(float s);

    bool      testMove(const Tempest::Vec3& pos);
    bool      tryMove(const Tempest::Vec3& dp);
    bool      tryMove     (const Tempest::Vec3& dp, DynamicWorldTypes::CollisionTest& out,
                           const DynamicWorldTypes::NpcItem::MoveWorldPrefetch* prefetch = nullptr);
    bool      tryTranslate(const Tempest::Vec3& to);
    bool      tryTranslate(const Tempest::Vec3&         to,
                           DynamicWorldTypes::CollisionTest& out,
                           const DynamicWorldTypes::NpcItem::MoveWorldPrefetch* prefetch = nullptr);

    JumpStatus tryJump();
    bool      hasCollision() const { return physic.hasCollision(); }
    bool      hasRagdoll() const { return ragdoll!=nullptr; }
    bool      isRagdollBlending() const { return visual.pose().isRagdollBlending(); }
    const Skeleton* visualSkeleton() const { return visual.visualSkeleton(); }
    const Ragdoll* ragdollBody() const { return ragdoll.get(); }
    const Ragdoll* livingBody() const { return living.get(); }
    enum class MeleeBenchMode : uint8_t { Off, Base, Full, Chain, Blade };
    void configureMeleeBench(MeleeBenchMode mode, bool dynamicPelvis);
    struct ArrowPhysicsProbe {
      size_t bone = size_t(-1);
      Tempest::Vec3 point, impulseNs;
      float strength = 0;
      uint32_t hits = 0, applied = 0, corpseImpulses = 0;
      };
    const ArrowPhysicsProbe& arrowPhysicsProbe() const {
      static const ArrowPhysicsProbe empty;
      return ragdollState ? ragdollState->arrowPhysics : empty;
      }
    // the last blade or fist blow handed to the living rig
    const ArrowPhysicsProbe& meleeReactionProbe() const {
      static const ArrowPhysicsProbe empty;
      return ragdollState ? ragdollState->meleeReaction : empty;
      }
    const Tempest::Matrix4x4& animationBone(size_t bone) const { return visual.pose().bone(bone); }
    const Tempest::Matrix4x4& renderedBone(size_t bone) const { return visual.renderedBone(bone); }
    using ArrowPinProbe = MdlVisual::ArrowPinProbe;
    size_t stuckArrowCount() const { return visual.stuckArrowCount(); }
    bool stuckArrowProbe(size_t index, ArrowPinProbe& out) const { return visual.stuckArrowProbe(index,out); }
    // an unknown bone is the one closest to `boneAt`, else to the matrix's origin
    bool stickArrow(ItemView&& arrow, size_t bone, const Tempest::Matrix4x4& worldMatrix,
                    std::string_view visualName={}, const Tempest::Vec3* boneAt=nullptr);
    void addCorpseArrowImpulse(const Bullet& bullet);
    const RagdollSave::QuestReturn& ragdollQuestReturnState() const {
      static const RagdollSave::QuestReturn empty{};
      return ragdollState ? ragdollState->questReturn : empty;
      }
    uint32_t ragdollQuestReturnCount() const { return ragdollState ? ragdollState->questReturns : 0; }
    const Tempest::Vec3& ragdollQuestReturnFrom() const {
      static const Tempest::Vec3 empty{};
      return ragdollState ? ragdollState->questFrom : empty;
      }
    void      prepareRagdoll();
    void      prepareLivingBody();
    void      prepareRagdollAndLiving();
    bool      canParkRagdollPrepare() const;
    void      refreshMeleeFighter();
    bool      isMeleeFighter() const;
    void      syncRagdoll();
    void      suspendRagdoll();
    void      finishMeleeShadowSwing(bool remove=true, bool discard=false);
    bool      setRagdollDown(bool death);
    void      addRagdollImpulse(const Tempest::Vec3& impulse);
    float     physicsMass() const;
    bool      characterVirtualActive() const { return mvAlgo.characterVirtualActive(); }
    Tempest::Vec3 characterVirtualGroundVelocity() const { return mvAlgo.characterVirtualGroundVelocity(); }
    void      finishCharacterVirtualSupport(uint64_t dt) { mvAlgo.carryCharacterVirtual(dt); }
    void      setCharacterVirtualDiagnosticsEnabled(bool enabled) { physic.setVirtualDiagnosticsEnabled(enabled); }
    bool      characterVirtualDiagnostics(CharacterVirtualDiagnostics& out) const { return physic.virtualDiagnostics(out); }
    Tempest::Vec3 characterVisualPosition() const;
    bool      addSpellImpulse(const Tempest::Vec3& impulseNs, bool reaction=true, Npc* culprit=nullptr);
    Tempest::Vec3 spellVelocity() const { return mvAlgo.spellVelocity(); }
    bool      spellWhirling() const;

    void      startDive();
    bool      transformInto(size_t instance); // shape change spell: another creature until transformBack
    void      transformBack();
    bool      isTransformed() const noexcept { return transformSpl != nullptr; }

    auto      dialogChoices(Npc &player, const std::vector<uint32_t> &except, bool includeImp) -> std::vector<::DlgChoice>;

    const NpcRecord&                  handle() const { return *hnpc; }
    NpcRecord&                        mutableHandle();
    const std::shared_ptr<NpcRecord>& handlePtr();
    bool                              isSharedRecord() const noexcept;
    bool                              hasExternalRecordRefs() const noexcept;

    std::string_view                  waypointName() const noexcept;
    void                              setWaypointName(std::string_view wpName);
    int32_t                           aivar(size_t idx) const noexcept;
    void                              setAivar(size_t idx, int32_t v);
    int32_t                           senses() const noexcept;
    void                              setSenses(int32_t v);
    int32_t                           sensesRange() const noexcept;
    void                              setSensesRange(int32_t v);
    int32_t                           weaponFlags() const noexcept;
    void                              setWeaponFlags(int32_t v);

    auto      inventory() const -> const Inventory& { return invent; }
    size_t    itemCount  (size_t id) const;
    size_t    itemCountByUid(modkit::ItemUid uid) const;
    Item*     activeWeapon();
    Item*     getItem    (size_t id);
    Item*     getItemByUid(modkit::ItemUid uid);
    Item*     addItem    (size_t id, size_t amount);
    Item*     addItem    (std::unique_ptr<Item>&& i);
    Item*     takeItem   (Item& i);
    void      onWldItemRemoved(const Item& itm);
    bool      hasWorldItemRefs() const noexcept {
      return simpleMovement.nativeItem!=nullptr || aiQueue.hasItemRefs() ||
             (aiQueueOverlay && aiQueueOverlay->hasItemRefs());
      }
    void      delItem    (size_t id, uint32_t amount);
    void      delItemByUid(modkit::ItemUid uid, uint32_t amount);
    void      autoEquipWeapons();
    void      useItem    (size_t item);
    void      useItem    (size_t item, uint8_t slotHint, bool force);
    void      useItemByUid(modkit::ItemUid uid);
    void      useItemByUid(modkit::ItemUid uid, uint8_t slotHint, bool force);
    void      beginItemUseEffect(const Item& item);
    bool      startItemUse(const Item& item, bool allowMissing);
    std::string itemUseInHandAnimation(const Item& item) const;
    bool      isUsingItemInHand() const;
    void      setCurrentItem(size_t item);
    void      unequipItem(size_t item);
    void      unequipItemByUid(modkit::ItemUid uid);
    void      addItem    (size_t id, Interactive& chest, size_t count=1);
    void      addItem    (size_t id, Npc& from,          size_t count=1);
    void      moveItem   (size_t id, Interactive& to,    size_t count=1);
    void      sellItem   (size_t id, Npc& to,            size_t count=1);
    void      buyItem    (size_t id, Npc& from,          size_t count=1);
    void      dropItem   (size_t id,                     size_t count=1);
    void      addItemByUid (modkit::ItemUid uid, Interactive& chest, size_t count=1);
    void      addItemByUid (modkit::ItemUid uid, Npc& from,          size_t count=1);
    void      moveItemByUid(modkit::ItemUid uid, Interactive& to,    size_t count=1);
    void      sellItemByUid(modkit::ItemUid uid, Npc& to,            size_t count=1);
    void      buyItemByUid (modkit::ItemUid uid, Npc& from,          size_t count=1);
    void      dropItemByUid(modkit::ItemUid uid,                     size_t count=1);
    void      clearInventory();
    Item*     currentArmor();
    Item*     currentMeleeWeapon();
    Item*     currentRangedWeapon();
    Item*     currentShield();
    auto      mapWeaponBone() const -> Tempest::Vec3;
    auto      mapHeadBone() const -> Tempest::Vec3;
    // where its eyes are (world): the centres of its own head's eyes, else above the head bone along its up
    auto      mapEyes() const -> Tempest::Vec3;
    struct EyePose {
      Tempest::Vec3 origin = {}, forward = {1,0,0}, right = {0,0,1}, up = {0,1,0};
      bool animatedHead = false;
      };
    // Reads the applied head bone, including animation, gaze and physical pose corrections.
    EyePose   navigationEyePose() const;
    auto      aimDirection(const Tempest::Vec3& target) const -> Tempest::Vec3;
    auto      aimLeanDirection(const Tempest::Vec3& target) const -> Tempest::Vec3;
    auto      aimHead(const Tempest::Vec3& target, float angle) const -> Tempest::Vec3;
    auto      aimCurrentHead() const -> Tempest::Vec3;
    auto      aimLeanShift() const -> Tempest::Vec3;
    auto      aimArrow(const Tempest::Vec3& target, float angle) const -> Tempest::Vec3;
    auto      aimEdge(const Tempest::Vec3& direction, float range=100.f) const -> Aim::LeanEdge;
    auto      aimLean(const Tempest::Vec3& target, bool manual=false) const -> Aim::LeanResult;
    auto      mapBone(std::string_view bone) const -> Tempest::Vec3;

    bool      turnTo  (float dx, float dz, bool noAnim, uint64_t dt);
    bool      rotateTo(float dx, float dz, float speed, AnimationSolver::TurnType anim, uint64_t dt);
    bool      whirlTo(float dx, float dz, float step, uint64_t dt);
    bool      isRotationAllowed() const;
    auto      playAnimByName(std::string_view name, BodyState bs, bool force = false) -> const Animation::Sequence*;
    bool      setPlayerPose(bool kneel, std::string_view reason);
    void      tickPeeStream();
    bool      tickPlayerPose();
    bool      isPlayerKneeling() const { return playerKneeling; }

    bool      checkGoToNpcdistance(const Npc& other);

    bool      isAiQueueEmpty() const;
    bool      isAiBusy() const;
    size_t    aiQueueSize() const { return aiQueue.size(); }
    auto      aiQueueFront() const -> const AiQueue::AiAction* { return aiQueue.front(); }
    bool      hasQueuedItemUse() const { return aiQueue.hasItemUse(); }
    void      clearAiQueue();

    auto      currentWayPoint() const -> const WayPoint* { return currentFp; }
    auto      lockedWayPoint() const -> const WayPoint* { return currentFpLock.point(); }
    auto      currentGoToPoint() const -> const WayPoint* { return go2.wp; }
    auto      navigationPath() const -> const WayPath& { return wayPath; }
    auto      currentTaPoint() const -> const WayPoint*;
    void      attachToPoint(const WayPoint* p);
    bool      isOnFreePoint(std::string_view name) const;
    GoToHint  moveHint() const { return go2.flag; }
    // Passive navigation telemetry: reads the active destination or a ready go-to queue head.
    struct NavigationGoal final {
      bool active = false;
      const WayPoint* point = nullptr;
      const Npc* npc = nullptr;
      Tempest::Vec3 position;
      std::string_view kind;
      std::string_view name;
      };
    auto      navigationGoal() const -> NavigationGoal;
    // Called by World for an admitted society route. Steps the existing waypoint walk once.
    bool      stepSocietyWaypoint(uint64_t dt, float destDist);
    // Radius and full height of the landscape-query capsule, in game centimeters.
    auto      navigationCapsule() const -> Tempest::Vec2 {
      return {physic.capsuleRadius(),physic.capsuleHeight()};
      }
    float     navigationClearance() const {
      return physic.groundOffset()+physic.capsuleHeight()*0.5f;
      }
    auto      navigationPhysicsPosition() const -> Tempest::Vec3 { return physic.position(); }
    // Direct, owned ground-position target for bench-controlled walks; no waypoint graph lookup.
    // Uses a 20 cm arrival radius even after a collision, to preserve navmesh corners.
    // Returns false while airborne or while leaving an interaction, so the caller can retry.
    bool      goToPosition(const Tempest::Vec3& position);
    void      clearGoTo();
    void      stopWalking();

    bool      canSeeNpc(const Npc& oth, bool freeLos) const;
    // with a bow, a crossbow, a spell drawn: one steeply below seen when leaning over an edge (the aim
    // leans the body that far), for the focus
    bool      canSeeNpcOverEdge(const Npc& oth) const;
    bool      canSeeItem(const Item& it, bool freeLos) const;
    bool      canSeeSource() const;
    bool      canReachFreePoint(const WayPoint& point) const;
    bool      canRayHitPoint(const Tempest::Vec3 pos, bool freeLos = true, float extRange=0.f) const;
    bool      canRayHitPoint(const Tempest::Vec3 pos, float angOverride, float extRange=0.f) const;
    bool      canRayHitPoint(const Tempest::Vec3 self, const Tempest::Vec3 pos, float angOverride, float extRange=0.f) const;

    auto      canSenseNpc(const Npc& oth, bool freeLos, float extRange=0.f) const -> SensesBit;
    auto      canSenseNpc(const Tempest::Vec3 pos, bool freeLos, bool isNoisy, float extRange=0.f) const -> SensesBit;

    void      setTarget(Npc* t);
    Npc*      target() const;

    void      clearNearestEnemy();
    int32_t   lastHitSpellId() const { return lastHitSpell; }
    Npc*      lastHitBy() const { return lastHit; }  // who hit this npc last (ai_bridge: who killed it)
    void      setLastHitBy(Npc* by) { lastHit = by; }  // ai_bridge's debug kill: the killer it names

    // A body as a physical trace (physics stage 8, step 4b): stamped at death, saved
    // with the NPC in an optional entry. The culprit is engine truth and never leaves it.
    struct BodyTrace {
      uint32_t    id        = 0;  // per world, never reused; 0: none yet
      int64_t     diedAt    = -1; // game minutes; -1: unknown (a body from an older save)
      int64_t     clockFrom = -1; // game minute its three-day lifetime started
      std::string culprit;        // "PLAYER" or the killer's instance symbol
      };
    const BodyTrace& bodyTrace() const;
    // Blood (physics stage 8, step 4c): game ms of the last bleeding hit, -1: none.
    // The wound's bone: the pool of a body forms under it, not under the trunk's centre.
    void      setBloodHit(int64_t gameMs, const Tempest::Vec3& wound);
    int64_t   bloodHitAt() const { return bodyBlood ? bodyBlood->bloodHit : -1; }
    auto      bloodWound() const -> Tempest::Vec3;
    void      setBodyTrace(BodyTrace trace);

    void      setOther(Npc* ot);
    void      setVictim(Npc* ot);

    bool      haveOutput() const;
    uint64_t  speechLeft() const;      // ms of the line it says now (0: none)
    bool      hasOutputQueued() const; // a line waits in its ai queue
    bool      isPlayingQueuedAnim() const; // AI_PlayAni: a nod, a shrug...
    void      setAiOutputBarrier(uint64_t dt, bool overlay);

    bool      doAttack(Anim anim, BodyState bs);
    void      commitSpell();
    std::optional<Damage> commitFarSpellCast(Npc* target, Item& rune, int32_t manaCost);
    // Confirmed npc_hit contacts bypass defence.
    void      takeDamage(Npc& other, const Bullet* b, bool ignoreDefence = false, float meleeScale = 1.f, const MeleeBladeContact* contact = nullptr);
    void      takeDamage(Npc& other, const Bullet* b, const VisualFx* vfx, int32_t splId);
    bool      applyFarCombatHit(Npc& attacker, const Damage& damage, CollideMask mask, int32_t spellId,
                                bool isSpell, bool isRanged, int critRoll,
                                const std::function<void()>& onBeforeLethal = {});
    bool      isTargetableBySpell(TargetType t) const;

    void      emitSoundEffect(std::string_view sound, float range, bool freeSlot) override;
    void      prefetchAnimationSounds(uint64_t now);
    void      emitSoundGround(std::string_view sound, float range, bool freeSlot) override;
    void      emitSoundSVM   (std::string_view sound);

    void      startEffect(Npc& to, const VisualFx& vfx);
    void      stopEffect (const VisualFx& vfx);
    void      runEffect  (Effect&& e);

  private:
    using Routine = NpcRoutineTable::Row;

    enum TransformBit : uint8_t {
      TR_Pos  =1,
      TR_Rot  =1<<1,
      TR_Scale=1<<2,
      };

    struct AiState final {
      ScriptFn funcIni;
      ScriptFn funcLoop;
      ScriptFn funcEnd;
      uint64_t sTime   =0;
      gtime    eTime   =gtime::endOfTime();
      bool     started =false;
      uint64_t loopNextTime=0;
      const char*   hint=""; // name for logs and records
      AiStateTraits traits;
      };

    struct GoTo final {
      GoToHint         flag = GoToHint::GT_No;
      Npc*             npc  = nullptr;
      const WayPoint*  wp   = nullptr;
      Tempest::Vec3    pos  = {};
      float            pointDistance = 0.f; // transient bench precision; zero keeps normal tolerance
      Npc*             nativeCombatTarget = nullptr; // transient provenance; not a script goto
      bool             activity = false; // transient provenance: the walk of an activity's own command

      void             save(Serialize& fout) const;
      void             load(Serialize&  fin);
      Tempest::Vec3    target() const;
      bool             isClose(const Npc& self, float dist) const;

      bool             empty() const;
      void             clear();
      void             set(Npc* to, GoToHint hnt = GoToHint::GT_Way);
      void             set(const WayPoint* to, GoToHint hnt = GoToHint::GT_Way);
      void             set(const Item* to);
      void             set(const Tempest::Vec3& to);
      void             setFlee();
      };

    void      updateWeaponSkeleton();
    void      tickTimedEvt(Animation::EvCount &ev);
    void      tickRegen(Attribute attr, Attribute maxAttr, const int32_t chg, const uint64_t dt);
    bool      implSetPosition(const Tempest::Vec3& pos, bool keepBodySuspended);
    void      setViewPosition(const Tempest::Vec3& pos);
    void      syncCharacterVirtualSupport(const Tempest::Vec3& pos);
    bool      tickCast(uint64_t dt);
    bool      tickPhysicsInvestigation(uint64_t dt);

    int       aiOutputOrderId() const;
    bool      performOutput(const AiQueue::AiAction &ai);

    auto      currentRoutine(bool assertWp = false) const -> const Routine&;
    gtime     endTime(const Routine& r) const;

    bool      implPointAt(const Tempest::Vec3& to);
    bool      implLookAtWp(uint64_t dt);
    bool      implLookAtNpc(uint64_t dt);
    void      implHeadBack(uint64_t dt);
    bool      implLookAt (float dx, float dy, float dz, uint64_t dt);
    bool      implTurnAway(const Npc& oth, uint64_t dt);
    bool      implTurnToFai(const Npc& oth, uint64_t dt);
    bool      implTurnTo (const Npc& oth, uint64_t dt);
    bool      implTurnTo (const Npc& oth, AnimationSolver::TurnType anim, uint64_t dt);
    bool      implTurnTo (const WayPoint* wp, AnimationSolver::TurnType anim, uint64_t dt);
    bool      implTurnTo (float dx, float dz, AnimationSolver::TurnType anim, uint64_t dt);
    bool      implWhirlTo(const Npc& oth, uint64_t dt);
    bool      implGoTo   (uint64_t dt);
    bool      implGoTo   (uint64_t dt, float destDist);
    bool      implSimpleGoTo(uint64_t dt, float destDist);
    bool      advanceSimpleEdge(uint64_t dt, const Tempest::Vec3& target);
    auto      societyRouteDestination() const -> const WayPoint*;
    bool      nativeBodyAction() const;
    bool      hasNativeCombatActivity() const;
    auto      pendingSimpleGoTo() const -> const AiQueue::AiAction*;
    static bool simplifiedMovementEnabled();
    void      fallbackSimpleMovement(std::string_view reason, bool ground = false);
    WayPath   simpleWayTo(const WayPoint& point);
    void      beginSimpleGoTo(AiQueue::AiAction&& action, const WayPoint& point);
    bool      finishSimpleGoTo(uint64_t dt);
    void      refreshSimpleGoTo();
    void      updateSimpleMovement();
    bool      implAttack (uint64_t dt, bool bodyOverride=false, FightAlgo::Action bodyAction=FightAlgo::MV_NULL);
    bool      isMeleeStrikeClear() const;
    void      consumeAttackAction(bool bodyOverride);
    std::optional<bool> implAttackPreGates(uint64_t dt, bool bodyOverride, WeaponState& ws, BodyState& bs,
                                           bool& dodgeAi, bool& parryAi, bool& downTactics,
                                           bool& targetKnockdown, bool& targetStunned);
    void      implAttackDownOrStunned(uint64_t dt, WeaponState ws, bool downTactics, bool parryAi, bool targetStunned);
    bool      implAttackBlock(uint64_t dt, WeaponState ws, bool parryAi, bool bodyOverride);
    std::optional<bool> implAttackAvoidRangedObstacle(bool bodyOverride);
    bool      implAttackStrike(uint64_t dt, FightAlgo::Action act, WeaponState ws, BodyState bs,
                               bool bodyOverride, FightAlgo::ResolverState nativeResolution);
    bool      implAttackStrafeOrTurn(FightAlgo::Action act, uint64_t dt, bool bodyOverride);
    std::optional<bool> implAttackAiDodge(uint64_t dt, FightAlgo::Action act, WeaponState ws, bool bodyOverride);
    bool      implAttackJumpBack(uint64_t dt, FightAlgo::Action act, WeaponState ws,
                                 bool bodyOverride, bool dodgeAi, bool jmp);
    bool      implAttackMove(uint64_t dt, BodyState bs, bool bodyOverride);
    void      traceCombatSnapshot();
    struct BodyMovementTrace;
    friend struct NpcLogicalState;
    friend struct MeshGltfTest;
    friend class NpcLogicalStateContract;
    friend struct NpcDefinitionContract;
    friend struct NpcServerDeedContract;
    friend struct WorldDeferredAnimContract;
    friend struct WorldNpcCellsContract;
    friend struct WorldNpcIdContract;
    friend struct WorldDeadNpcsContract;
    friend struct WorldMobsiIdContract;
    friend struct MobReservationsContract;
    void      traceCombatGate(std::string_view reason);
    void      traceCombatAttempt(Anim requested, bool accepted, const std::string& before, std::string_view hook);
    std::string combatPoseIdentity() const;
    std::string combatPoseLayers() const;
    bool      implAiTick (uint64_t dt);
    void      implAiWait (uint64_t dt);
    void      implAniWait(uint64_t dt);
    void      implFaiWait(uint64_t dt);
    void      implSetFightMode(const Animation::EvCount& ev);
    bool      implAiFlee(uint64_t dt);

    bool      setGoToLadder();

    bool      implUsesSimplifiedMovement() const;
    bool      implIsMeleeStunned() const;
    void      noteFarIdleVisible();

    bool      isPlayerEnabledState(const ::AiState& st) const;
    void      tickRoutine();
    bool      routineEndDue(bool loopDue) const;
    void      finishState(bool noFinalize, uint16_t reason);
    void      runStateInit();
    void      startActivityEvents(const ActivityEvents::Record* activity);
    void      restoreActivityEvents(const ActivityEvents::Record* activity);
    void      tickActivityEvents(bool runLoop);
    void      tickActivityDeadline();
    bool      tickBenchOverride(uint64_t dt);
    void      fireActivityWatchdog();
    void      dropActivityCommand();
    void      stepActivityEvents(uint16_t wakes);
    void      seekActivityPoint(uint16_t wakes);
    bool      isActivityPoint(const WayPoint* point) const;
    void      stopWaitingForPoints();
    bool      pointGestureDue(uint64_t leadMs=0) const;
    void      tickPointGesture();
    bool      mobGestureDue(uint64_t leadMs=0) const;
    void      tickMobTimer();
    void      playActivityGesture();
    void      pushActivityCommand(AiQueue::AiAction&& action);
    void      seekActivityPlace();
    int       invokeRoutine(ScriptFn function);
    void      nextAiAction(AiQueue& queue, uint64_t dt);
    void      aiActionLookAndTurn(AiQueue& queue, AiQueue::AiAction& act, uint64_t dt);
    void      aiActionMovement(AiQueue& queue, AiQueue::AiAction& act);
    void      aiActionGoToPoint(AiQueue& queue, AiQueue::AiAction& act);
    void      aiActionAnim(AiQueue& queue, AiQueue::AiAction& act, NpcLogicalState::Admission& logicalAdmission);
    void      aiActionEquip(AiQueue& queue, AiQueue::AiAction& act);
    void      aiActionCombat(AiQueue& queue, AiQueue::AiAction& act, uint64_t dt);
    void      aiActionInteractAndItem(AiQueue& queue, AiQueue::AiAction& act);
    void      aiActionDialogAndState(AiQueue& queue, AiQueue::AiAction& act);
    bool      startQueuedState(const AiQueue::AiAction& act);
    void      commitDamage();
    void      changeAttribute(Attribute a, int32_t val, bool allowUnconscious, bool fromFarFight);
    // The blow a destructible movable vob takes from this NPC's current melee weapon.
    struct MeleeDestructionBlow final {
      FractureRule::Melee kind = FractureRule::Melee::Fist;
      float rangeCm = 0, weaponDamage = 0, strength = 0;
      };
    bool      meleeDestructionBlow(MeleeDestructionBlow& blow) const;
    Npc*      updateNearestEnemy();
    Npc*      updateNearestBody();
    bool      checkHealth(bool onChange, bool forceKill);
    void      onNoHealth(bool death, HitSound sndMask);
    bool      hasAutoroll() const;
    bool      prepareTurn();
    void      stopWalkAnimation();
    void      takeDamage(Npc& other, const Bullet* b, const CollideMask bMask, int32_t splId, bool isSpell, float meleeScale = 1.f, const MeleeBladeContact* contact = nullptr);
    void      hitReaction(Npc& other, const Bullet* b, int32_t damage, bool stumble, const MeleeBladeContact* contact = nullptr);
    void      takeFallDamage(const Tempest::Vec3& fallSpeed);
    bool      tryStartHighFallRagdoll(const Tempest::Vec3& fallSpeed, float heightCm);
    bool      tickHighFallRagdoll(uint64_t dt);
    bool      tickParkourSkillpacks(uint64_t dt);
    void      takeDrownDamage();

    void      dropTorch(bool burnout = false);

    void      saveAiState(Serialize& fout) const;
    void      loadAiState(Serialize& fin);
    void      saveTrState(Serialize& fout) const;
    void      loadTrState(Serialize& fin);

    static float angleDir(float x,float z);

    uint8_t   calcAniComb() const;
    uint64_t  perceptionTimeClampt() const;

    bool               isAlignedToGround() const;
    Tempest::Vec3      groundNormal() const;
    Tempest::Matrix4x4 mkPositionMatrix() const;
    void               resetCharacterVisualHeight();
    void               updateCharacterVisualHeight();
    bool               updateLyingVisualHeight();
    void               releaseRagdoll(bool blend);
    bool               recoverRagdoll(bool force = false);
    float              standingHeight() const; // npc_getup.cpp
    std::vector<Tempest::Vec3> getupLimbs(bool onBack) const;
    bool               createRagdoll(const Tempest::Vec3* overrideVelocityCmS = nullptr);
    bool               attachParkourSkillpacks(const Tempest::Vec3* overrideVelocityCmS = nullptr);
    void               exitParkourToLocomotion(bool blend);
    void               updateRagdollQuestAnchor(bool checkedNotSimplified = false);
    void               prepareRagdollImpl();
    void               prepareLivingBodyImpl();
    void               checkRagdollQuestHazard();
    bool               needsRagdollQuestReturn() const;
    bool               recoverSpellThrow();
    void               queueArrowPhysics(const Bullet& bullet);
    void               dispatchArrowPhysics(Ragdoll& body);
    bool               queueMeleeReaction(Npc& other, const Tempest::Vec3& at, const MeleeBladeContact* contact);
    Tempest::Vec3      meleeImpulse(const Npc& attacker, const MeleeBladeContact* contact) const;
    bool               hasQueuedPhysicalSpellState(const AiQueue& queue) const;
    void               syncWorldItemRefTracking() {
      const bool want = inNpcArr && hasWorldItemRefs();
      const bool have = worldItemRefIdx != uint32_t(-1);
      if(want != have) [[unlikely]]
        syncWorldItemRefTrackingImpl(want);
      }
    void               syncWorldItemRefTrackingImpl(bool want);
    void               clearAiQueuesForBodyControl(bool clearOverlay);

    World&                         owner;
    // Debug trace cache only: neither serialized nor used by native AI/animation decisions.
    struct BodyTraceDiagState final {
      std::string              bodyTraceState, bodyTraceGate;
      uint64_t                 bodyTraceSampleTime = 0;
      uint64_t                 visibilityDiagnosticGeneration = 0, visibilityDiagnosticCount = 0;
      std::array<uint64_t,2>   visibilityDiagnosticTime = {};
      std::array<std::string,2> visibilityDiagnosticKey;
      };
    BodyTraceDiagState&            ensureBodyTraceDiag();
    std::unique_ptr<BodyTraceDiagState> bodyTraceDiag;
    bool                           bodyTraceMovementActive = false;
    void               ensureUniqueRecord();
    void               clearRecordOverrides() noexcept;
    bool               hasAnyRecordOverride() const noexcept;
    void               materializeRecordOverrides(NpcRecord& dst) const;
    void               applyLoadedRecordOverrides(const NpcRecord& loaded);

    // main props
    std::shared_ptr<NpcRecord>      hnpc={};
    uint32_t                       npcInstanceSymbol=uint32_t(-1);
    enum RecordOverrideBit : uint8_t {
      OVR_WP           = 1 << 0,
      OVR_AIVAR19      = 1 << 1,
      OVR_SENSES       = 1 << 2,
      OVR_SENSES_RANGE = 1 << 3,
      OVR_WEAPON       = 1 << 4,
      };
    uint8_t                        recordOverrideFlags = 0;
    std::string                    wpOverride;
    int32_t                        aivar19Override     = 0;
    int32_t                        sensesOverride      = 0;
    int32_t                        sensesRangeOverride = 0;
    int32_t                        weaponOverride      = 0;
    uint32_t                       protectionTableId   = NpcProtectionTables::InvalidId;
    float                          x=0.f;
    float                          y=0.f;
    float                          z=0.f;
    float                          angle    = 0.f;
    float                          sz[3]={1.f,1.f,1.f};

    // visual props
    std::string                    body,head;
    int32_t                        vHead = 0, vTeeth = 0, vColor = 0;
    int32_t                        bdColor = 0;
    float                          bdFatness = 0;
    MdlVisual                      visual;

    // visual props (cache)
    uint8_t                        durtyTranform=0;
    Tempest::Vec3                  lastGroundNormal;
    // Transient presentation only: unexplained grounded height changes fade in 100 ms.
    struct CharacterVisualStep {
      uint64_t tick = 0;
      float    offset = 0;
      };
    struct CharacterVisualState final {
      std::vector<CharacterVisualStep> steps;
      float         yOffset = 0;
      Tempest::Vec3 samplePosition;
      Tempest::Vec3 sampleNormal;
      uint64_t      sampleTick = 0;
      bool          hasSample = false;
      bool          groundSample = false;
      };
    CharacterVisualState&          ensureCharacterVisual();
    float                          characterVisualOffset() const noexcept { return characterVisual ? characterVisual->yOffset : 0.f; }
    std::unique_ptr<CharacterVisualState> characterVisual;
    // Transient placement of an animated lying mesh; never changes the walking root.
    float                          lieVisualYOffset = 0;
    WorldEntities::ActorAnimation  actorAnimation;
    bool                           societySleeping = false;
    bool                           societyPoseSuspended = false;
    uint32_t                       nativePoseSlot = uint32_t(-1);
    uint64_t                       farIdleVisibleGen = 0;
    Tempest::Vec3                  farIdleVisiblePos{};
    uint32_t                       farIdleVisibleBounds = 0;
    Npc*                           farOpponent = nullptr; // Held target in far-fight queue (directed, N-vs-M safe).
    uint16_t                       farAttackers = 0;      // Active far-fight queue entries targeting this NPC.
    bool                           farFightApplying = false;
    uint32_t                       farFightRandom = 0;
    uint32_t                       farStrikeHandle = ~uint32_t(0);
    bool                           societyWalkOwnedValue = false, societyWalkApplying = false;
    std::unique_ptr<NpcWalkCursor> walkInterval;
    uint32_t                       walkEndHandle = ~uint32_t(0);
    uint32_t                       walkWorldEndHandle = ~uint32_t(0);
    uint64_t                       societyWalkPoseClock = 0;
    uint32_t                       societyDispatchIndex = uint32_t(-1);
    uint32_t                       worldItemRefIdx = uint32_t(-1);
    uint32_t                       deadNpcIdx = uint32_t(-1); // slot in WorldObjects::deadNpcArr
    uint64_t                       npcOrderSeq = 0;
    uint32_t                       deferredAnimIdx = uint32_t(-1);
    std::atomic<bool>              deferredAnimPendingChange{false};
    std::atomic<bool>              npcCellChangePending{false};
    bool                           npcPassCellChange = false;
    bool                           inNpcArr = false;
    bool                           inNpcCellMembers = false;
    bool                           cellDeferred = false;
    bool                           inNpcTierChanges = false;
    bool                           inNpcPolicyChanges = false;
    bool                           inActiveRagdolls = false;
    bool                           inActiveMeleeWindows = false;
    bool                           hasStatusEffectsFlag = false;
    bool                           statusFleeActive     = false;
    int32_t                        npcCellKeyX = 0, npcCellKeyZ = 0;
    Tempest::Vec3                  npcCellPosition{};
    std::optional<NpcSimTier>      npcCellTierOverride;
    NpcProcessPolicy               npcCellPolicy = NpcProcessPolicy::AiFar2;
    uint32_t                       npcCellPoolIdx = uint32_t(-1);
    uint32_t                       npcCellActorSlot = uint32_t(-1);
    uint32_t                       societyPoseDebtSlot = uint32_t(-1);
    uint32_t                       npcCombatSlot = uint32_t(-1);
    uint32_t                       npcBodyCandidateSlot = uint32_t(-1);
    uint32_t                       npcNearMemberSlot = uint32_t(-1);
    bool                           inSocietyPoseDebts()  const noexcept { return societyPoseDebtSlot  != uint32_t(-1); }
    bool                           inNpcCombat()         const noexcept { return npcCombatSlot        != uint32_t(-1); }
    bool                           inNpcBodyCandidates() const noexcept { return npcBodyCandidateSlot != uint32_t(-1); }
    bool                           inNpcNearMembers()    const noexcept { return npcNearMemberSlot    != uint32_t(-1); }
    Tempest::Vec3                  cellLo{}, cellHi{};
    bool                           animLodTargeted = false;
    uint32_t                       animLodSeed = 0;
    WorldEntities::ActorSimulation actorSimulation;
    bool                           monsterRestSleeping = false;
    bool                           restingBody = false;

    DynamicWorldTypes::NpcItem          physic;
    std::unique_ptr<Ragdoll>       living;
    MeleeBenchMode                meleeBench = MeleeBenchMode::Off;
    bool                          meleeBenchDynamicPelvis = false;
    uint32_t                      ragdollPrepareIdx = uint32_t(-1);
    uint64_t                      livingRetryTick = 0;
    bool                          livingNeedsRebuild = false;
    bool                          livingWasFrozen = false;
    bool                          livingWasInteracting = false;
    MeleeBenchMode meleeBenchMode() const;
    void updateMeleeBenchBlade();
    struct MeleeShadow;
    struct MeleeReach;
    mutable std::unique_ptr<MeleeShadow> meleeShadow;
    bool                          meleeShadowBody = false;
    bool                          meleeShadowSuspended = false;
    // The shadow body posed last and what it was posed from. Equal inputs pose
    // bit-identical capsules, so a body posed in the parallel pass is published
    // as is unless something moved the bones since (a script, a sync on read).
    struct MeleeShadowPose final {
      std::vector<HitZones::Posed> zones;
      MeleeShadowBody              body;
      const Pose*                  pose  = nullptr;
      uint64_t                     bones = 0, shape = 0;
      uint32_t                     scale = 0; // the bits of the visual's scale
      size_t                       slot  = size_t(-1); // in the published bodies, a hint
      uint64_t                     published = 0; // the serial this NPC published last; only it publishes its body
      };
    struct MeleeShadowMark final {
      Tempest::Vec3 point;
      uint64_t      time  = 0;
      bool          world = false;
      std::string   label;
      };
    struct MeleeShadowState final {
      MeleeShadowPose                pose;
      std::vector<MeleeBladeSegment> drawPose;
      std::vector<MeleeShadowMark>   marks;
      };
    MeleeShadowState&              ensureMeleeShadowState();
    std::unique_ptr<MeleeShadowState> meleeShadowState;
    bool          wantsMeleeShadowBody() const;
    bool          meleeShadowPoseCurrent(uint32_t& scale, uint64_t& shape) const;
    bool          meleeShadowSettled() const;
    void          poseMeleeShadowBody();
    bool                          meleeShadowDrawActive = false;
    void          noteMeleeShadowMarks(const std::vector<MeleeBladeContact>& contacts);
    void syncMeleeShadowSwing();
    bool cacheMeleeShadowWindows(const Animation::Sequence* sequence, float length, bool normalY) const;
    MeleeReach sampleMeleeReach(const Npc& target, Pose& sampled, const Pose::CombatLayer& attack, float yawDelta) const;
    void consumeMeleeContacts();
    void meleeHitStop(Npc& target, const MeleeBladeContact& hit, float multiplier, bool blocked);
    void stopMeleeSwing();
    void noteMeleeStep(const Tempest::Vec3& root, const Tempest::Vec3& offered, const Tempest::Vec3& moved, uint64_t dt);
    auto meleeStep(uint64_t dt) -> Tempest::Vec3;
    void clearMeleeShadow();
    struct ArrowImpact {
      size_t bone;
      Tempest::Vec3 point, impulseNs;
      float strength;
      std::weak_ptr<NpcRecord> culprit;
      bool melee = false;
      float stiffness = 1.f;
      };
    struct RagdollRuntimeState final {
      struct HighFall final {
        Tempest::Vec3 entrySpeed   = {};
        float         entryY       = 0.f;
        float         entryPelvisY = 0.f;
        Tempest::Vec3 savePosition = {};
        uint64_t      startTick    = 0;
        uint64_t      landTick     = 0;
        uint64_t      riseTick     = 0;
        uint64_t      slowSince    = 0;
        bool          landed       = false;
        bool          getupForced  = false;
        };
      ArrowPhysicsProbe               arrowPhysics;
      ArrowPhysicsProbe               meleeReaction;
      std::vector<ArrowImpact>        arrowImpacts;
      std::vector<Tempest::Matrix4x4> arrowPhysicalPose;
      std::optional<RagdollState>     dormant;
      std::vector<Tempest::Matrix4x4> ragdollPose;
      Tempest::Matrix4x4              objectMatrix;
      HighFall                        highFall;
      uint64_t                        getupBlockedTick = 0; // no room to stand up since then
      uint64_t                        getupCheckTick   = 0;
      Tempest::Vec3                   pendingSpellImpulse = {};
      std::weak_ptr<NpcRecord>        spellImpulseCulprit;
      BodyImpactWindow                bodyImpactWindow;
      std::weak_ptr<NpcRecord>        bodyImpactLaunchCulprit;
      std::weak_ptr<NpcRecord>        bodyImpactPendingCulprit;
      const char*                     bodyImpactSource = "ragdoll";
      bool                            bodyImpactSpellFlight = false;
      Tempest::Vec3                   lastPosition = {};
      Tempest::Vec3                   lastVelocity = {};
      uint64_t                        lastTick = 0;
      bool                            hasLastPosition = false;
      uint64_t                        startTick = 0;
      bool                            legacyDown = false;
      bool                            recovering = false;
      RagdollSave::QuestReturn        questReturn;
      bool                            questSpellThrow = false;
      uint64_t                        questSampleTick = 0;
      Tempest::Vec3                   questSamplePos = {};
      bool                            questHasSamplePos = false;
      uint32_t                        questReturns = 0;
      Tempest::Vec3                   questFrom = {};
      };
    RagdollRuntimeState&           ensureRagdollState();
    bool                           hasRagdollDormant() const noexcept { return ragdollState && ragdollState->dormant.has_value(); }
    bool                           hasArrowImpacts() const noexcept { return ragdollState && !ragdollState->arrowImpacts.empty(); }
    bool                           hasBodyImpactPending() const noexcept {
      return ragdollState && (ragdollState->bodyImpactWindow.speed!=0.f || ragdollState->bodyImpactSpellFlight);
      }
    bool                           isRagdollLegacyDown() const noexcept { return ragdollState && ragdollState->legacyDown; }
    bool                           isRagdollRecovering() const noexcept { return ragdollState && ragdollState->recovering; }
    bool                           isRagdollQuestArmed() const noexcept { return ragdollState && ragdollState->questReturn.armed; }
    bool                           isRagdollQuestSpellThrow() const noexcept { return ragdollState && ragdollState->questSpellThrow; }
    void                           clearArrowImpacts() noexcept { if(ragdollState) ragdollState->arrowImpacts.clear(); }
    void                           clearRagdollDormant() noexcept { if(ragdollState) ragdollState->dormant.reset(); }
    std::unique_ptr<RagdollRuntimeState> ragdollState;
    void                          applyBodyImpact();
    void                          tickBodyImpact();
    std::unique_ptr<Ragdoll>       ragdoll;
    void                          applyMeleePosture(Npc& attacker, const MeleeBladeContact* contact, bool blocked, float before);
    bool                          tickMeleePosture(uint64_t dt);
    struct ItemUse final {
      size_t item = 0;
      uint64_t started = 0;
      bool food = false;
      };
    struct ItemUseFoodState final {
      ItemUse       itemUse;
      Healing::Pool foodPool;
      uint64_t      foodPoolTick = 0;
      bool          collectingFood = false;
      int32_t       foodHp = 0, foodMana = 0;
      };
    ItemUseFoodState&             ensureItemUseFood();
    bool                          hasPendingItemUse() const noexcept { return itemUseFood && itemUseFood->itemUse.item!=0; }
    bool                          hasActiveFoodPool() const noexcept { return itemUseFood && itemUseFood->foodPool.remaining!=0; }
    void                          syncFoodPoolTick(uint64_t tick) noexcept { if(itemUseFood) itemUseFood->foodPoolTick = tick; }
    std::unique_ptr<ItemUseFoodState> itemUseFood;
    bool                          hasItemUseAnimation() const;
    void                          finishItemUseEffect(const char* moment);
    void                          finishItemUseEffect(ItemUse use, const char* moment);
    void                          interruptItemUse(std::string_view cause);
    void                          tickFoodPool();
    bool                          knockDownMelee(Npc& attacker, const Tempest::Vec3& impulse, std::string_view reason);
    // A protective fall (npc_brace.cpp): the knocked-off body's motors take the S_BRACE_* pose.
    void                          startRagdollBrace(const Tempest::Vec3& thrown);
    void                          finishRagdollBrace(std::string_view end);
    std::string                   ragdollBraceField() const;
    enum class ChargePhase : uint8_t { None, Windup, Hold, Release };
    void                          tickMeleeCharge();
    void                          meleeChargeNote(const std::string& text, std::string_view phase, const std::string& fields = {});
    void                          tickMeleeStamina();
    float                         meleeAttackCost() const;
    bool                          canActWithStamina(float cost, bool fullCost) const;
    bool                          allowStaminaAction(std::string_view action, float cost, bool fullCost = false);
    void                          spendStamina(std::string_view action, float cost);
    void                          waitForMeleeStamina(uint64_t dt);
    bool                          allowMeleeStunAction(std::string_view action);
    void                          endMeleeStun(std::string_view reason);
    void                          meleeStunLook(Npc& by);
    void                          tickMeleeStunLook();
    void                          tickMeleeParry();
    void                          applyMeleeParry(Npc& attacker, const MeleeBladeContact* contact);
    float                         meleePostureSkillScale(const Npc& attacker) const;
    bool                          hasMeleeBeastPoise() const;
    bool                          hasMeleeSuperArmor() const;
    float                         meleeStunBonus(const Npc& attacker) const;
    MeleeImpact::BackstabKind      meleeBackstabKind(const Npc& attacker) const;
    float                         meleeBackstabMultiplier(MeleeImpact::BackstabKind kind) const;
    struct MeleeDodgeLayer final {
      MeleeDodge::Move move;
      uint64_t         origin = 0; // the layer's start as it began: a hit stop moves its start, not this
      };
    std::optional<MeleeDodgeLayer> meleeDodgeLayer() const;
    // An incoming blow, arrow or spell inside the dodge's window (meleeGuard): true, it does not pass (logged)
    bool                          meleeDodgeEvades(Npc& other, std::string_view kind);
    // Its dodge, jump back and parade against this attacker's melee blow, by MeleeDodge::guard
    MeleeDodge::Guard             meleeGuard(const Npc& attacker) const;
    void                          meleeDodgeNote(const std::string& text, std::string_view phase, const std::string& fields);
    struct MeleeAiDodgeTiming final {
      const Npc* target = nullptr;
      const Animation::Sequence* sequence = nullptr;
      uint64_t origin = 0, began = 0, contact = 0;
      float errorMs = 0;
      MeleeDodge::Move move;
      };
    struct MeleeParadeTiming final {
      const Npc*                 target = nullptr;
      const Animation::Sequence* sequence = nullptr;
      uint64_t                   origin = 0, began = 0, contact = 0;
      float                      errorMs = 0;
      };
    struct MeleeCombatState final {
      MeleeFighter::State                         fighter;
      MeleeImpact::Posture                        posture;
      MeleeStamina::State                         stamina;
      uint64_t                                    dodgeOverrideOrigin = 0;
      std::optional<uint64_t>                     dodgeIFrameEndOverride;
      ChargePhase                                 chargePhase = ChargePhase::None;
      uint64_t                                    chargeStart = 0;
      float                                       chargeMult = 1.f;
      bool                                        chargeReleased = false;
      // Transient per-attacker awareness, sampled before damage perception changes combat state.
      std::vector<std::pair<const Npc*,uint64_t>> recentHits;
      std::string                                 stunReason;
      bool                                        stunBeat = true; // the second beat of a lost balance is played
      uint64_t                                    stunUntil = 0;
      std::unique_ptr<MeleeAiDodgeTiming>         aiDodgeTiming;
      MeleeAi::DodgeStreak                        aiDodgeStreak;
      MeleeAi::SpecialSlot                        aiSpecialSlot; // held by an attacker of this NPC
      std::weak_ptr<NpcRecord>                    aiSpecialTarget;
      MeleeAi::Special                            aiSpecial = MeleeAi::Special::None;
      std::optional<uint64_t>                     aiSpecialEnded;
      uint64_t                                    aiChargeHold = 0;
      float                                       aiChargeYaw = 0.f, aiChargeTurn = 0.f;
      std::optional<uint64_t>                     paradeOrigin;
      uint64_t                                    paradeEnd = 0;
      bool                                        paradeContact = false;
      std::unique_ptr<MeleeParadeTiming>          paradeTiming; // native AI only, transient
      bool                                        knockdown = false;
      bool                                        downStrike = false; // the chop from above at one lying is playing
      bool                                        getupForced = false;
      uint64_t                                    fallTick = 0, riseTick = 0;
      uint64_t                                    slowSince = 0;
      uint32_t                                    returnCount = 0;
      Tempest::Vec3                               savePosition = {};
      FightAlgo                                   fghAlgo;
      };
    MeleeCombatState&             ensureMeleeCombat();
    const FightAlgo&              fightAlgo() const noexcept {
      static const FightAlgo empty{};
      return meleeCombat ? meleeCombat->fghAlgo : empty;
      }
    FightAlgo&                    ensureFightAlgo() { return ensureMeleeCombat().fghAlgo; }
    void                          clearFightAlgoTarget() noexcept { if(meleeCombat) meleeCombat->fghAlgo.onClearTarget(); }
    bool                          hasActiveStaminaDrain() const {
      return meleeCombat && meleeCombat->stamina.initialized && hasStamina() &&
             (meleeCombat->stamina.exhausted || stamina()<staminaMax());
      }
    void                          syncMeleeStaminaTick(uint64_t tick) noexcept {
      if(meleeCombat && meleeCombat->stamina.initialized)
        meleeCombat->stamina.lastUpdate = tick;
      }
    bool                          isMeleeDownStrikeActive() const noexcept { return meleeCombat && meleeCombat->downStrike; }
    bool                          hasMeleePostureValue() const noexcept { return meleeCombat && meleeCombat->posture.value!=0.f; }
    bool                          hasMeleePostureWork() const noexcept {
      return meleeCombat && (meleeCombat->knockdown || meleeCombat->posture.value!=0.f || meleeCombat->posture.lastHitMs!=0);
      }
    bool                          hasMeleeChargeActive() const noexcept {
      return meleeCombat && meleeCombat->chargePhase!=ChargePhase::None;
      }
    bool                          hasMeleeAiSpecial() const noexcept {
      return meleeCombat && meleeCombat->aiSpecial!=MeleeAi::Special::None;
      }
    bool                          isMeleeAiCharge() const noexcept {
      return meleeCombat && meleeCombat->aiSpecial==MeleeAi::Special::Charge;
      }
    bool                          hasMeleeParryState() const noexcept {
      return meleeCombat && (meleeCombat->stunUntil!=0 || meleeCombat->paradeTiming || meleeCombat->paradeOrigin);
      }
    std::unique_ptr<MeleeCombatState> meleeCombat;
    bool                          tryMeleeAiCharge();
    bool                          meleeAiSpecialBusy(std::string_view move);
    void                          beginMeleeAiSpecial(MeleeAi::Special move);
    void                          tickMeleeAiSpecial();
    bool                          highFallRagdoll = false;
    bool                          parkourActive = false;
    struct ParkourInputState final {
      uint64_t enabledSkills = 0x1ull; // Layer 5 Push-Recovery (Loco)
      float    desiredVelX   = 0.f;
      float    desiredVelY   = 0.f;
      float    desiredYaw    = 0.f;
      bool     hasDesiredYaw = false;
      uint64_t lastInputTick = 0;
      };
    ParkourInputState&            ensureParkourInput();
    std::unique_ptr<ParkourInputState> parkourInput;
    struct MotionMatchState;
    struct MotionMatchDeleter { void operator()(MotionMatchState* p) const; };
    std::unique_ptr<MotionMatchState, MotionMatchDeleter> motionMatch;
    struct TraversalXsomaState;
    struct TraversalXsomaDeleter { void operator()(TraversalXsomaState* p) const; };
    std::unique_ptr<TraversalXsomaState, TraversalXsomaDeleter> traversalXsoma;

    WalkBit                        wlkMode                 =WalkBit::WM_Run;
    int32_t                        trGuild                 =GuildNone;
    uint32_t                       perceptionTableId       =0;
    uint32_t                       talentTableId           =0;
    uint64_t                       refuseTalkMilis         =0;

    // attitude
    Attitude                       permAttitude=ATT_NULL;
    Attitude                       tmpAttitude =ATT_NULL;

    // perception
    uint64_t                       perceptionTime    =0;
    uint64_t                       perceptionNextTime=0;
    void                           clearPerceptions() noexcept { perceptionTableId = 0; }
    ScriptFn                       perceptionFn(PercType t) const;
    // Transient: hearing neither changes save format nor needs to survive a load.
    struct PhysicsNoiseState final {
      Tempest::Vec3    noisePosition;
      uint64_t         noiseUntil = 0;
      uint64_t         noiseNextTime = 0;
      bool             noiseCallback = false;
      Tempest::Vec3    investigationPosition;
      uint64_t         investigationUntil = 0;
      uint64_t         investigationScanUntil = 0;
      uint64_t         investigationScanMs = 0;
      float            investigationFacing = 0;
      bool             investigationWalking = false;
      std::string_view investigationReason;
      };
    PhysicsNoiseState&             ensurePhysicsNoise();
    uint64_t                       physicsNoiseUntilTime() const noexcept { return physicsNoise ? physicsNoise->noiseUntil : 0; }
    bool                           isPhysicsNoiseCallback() const noexcept { return physicsNoise && physicsNoise->noiseCallback; }
    std::unique_ptr<PhysicsNoiseState> physicsNoise;

    // inventory
    Inventory                      invent;
    bool                           invTorch = false;

    // last hit
    Npc*                           lastHit          = nullptr;
    struct BodyBloodState final {
      BodyTrace trace;
      bool      traceEntered   = false; // the record's death reached ZS_Dead
      int64_t   bloodHit       = -1;    // game ms of the last bleeding hit
      size_t    bloodBone      = size_t(-1); // skeleton node nearest to that wound
      uint64_t  bloodDeathTick = 0;     // real ms of death: the pool waits for the body to settle
      bool      bloodPoolDone  = true;  // false only between a death and its pool
      };
    BodyBloodState&                ensureBodyBlood();
    std::unique_ptr<BodyBloodState> bodyBlood;
    char                           lastHitType      = 'A';
    int32_t                        lastHitSpell     = 0;

    // spell cast
    CastState                      castLevel        = CS_NoCast;
    int32_t                        manaInvested     = 0;
    int32_t                        aiExpectedInvest = 1;
    size_t                         currentSpellCast = size_t(-1);
    uint64_t                       castNextTime     = 0;
    int32_t                        spellInfo        = 0;

    // transform-backshape
    struct TransformBack;
    std::unique_ptr<TransformBack> transformSpl;

    // ai state
    uint64_t                       aniWaitTime=0;
    uint64_t                       waitTime=0;
    uint64_t                       faiWaitTime=0;
    uint64_t                       outWaitTime=0;

    uint64_t                       aiOutputBarrier=0;
    NpcProcessPolicy               aiPolicy=NpcProcessPolicy::AiNormal;
    uint32_t                       creationSeqValue=0;            // transient, not serialized
    bool                           startupFloorPendingValue=false; // transient, not serialized
    bool                           loadedFpReferences=false;
    Tempest::Vec3                  loadedFpPosition;
    NpcLogicalState                logicalBody;
    AiState                        aiState;
    ActivityEvents::State          activityEvents; // transient, not serialized
    bool                           activityCommands=false; // transient: the commands queued now are the activity's
    ScriptFn                       aiPrevState;
    AiQueue                        aiQueue;
    AiQueue&                       ensureAiQueueOverlay();
    bool                           hasAiQueueOverlay() const noexcept { return aiQueueOverlay && aiQueueOverlay->size()!=0; }
    std::unique_ptr<AiQueue>       aiQueueOverlay;
    Npc*                           nativeCombatQueueTarget=nullptr; // only during this actor's ZS_ATTACK callback
    bool                           playerKneeling=false;
    std::unique_ptr<Effect>        peeStream;
    bool                           playerPoseExiting=false;
    bool                           externalCtrl=false; // transient, not serialized
    bool                           percPassThrough=false; // passPerception: no interception
    std::shared_ptr<NpcRoutineTable::SharedTable> routines;

    Interactive*                   currentInteract=nullptr;
    Npc*                           currentOther   =nullptr;
    Npc*                           currentVictim  =nullptr;

    const WayPoint*                currentLookAt=nullptr;
    Npc*                           currentLookAtNpc=nullptr;
    Npc*                           talkWith        =nullptr;
    uint64_t                       talkUntil       =0;
    Attention&                     ensureAttention();
    void                           tickFace(uint64_t dt);
    void                           tickAttention();
    std::unique_ptr<Attention>     attentionState;
    std::optional<Tempest::Vec2>    headInput; // transient yaw/pitch for this tick, no AI ownership
    Tempest::Vec3                  lookPoint;
    uint64_t                       lookPointUntil  =0;
    struct RangedState;
    RangedState&                   ensureRanged();
    std::unique_ptr<RangedState>   ranged;
    bool                           benchStill   = false;
    Npc*                           currentTarget  =nullptr;
    struct ServerDeedState final {
      std::string kind;
      const Npc*  victim         = nullptr;
      bool        attackRecorded = false;
      bool        simulationLost = false;
      size_t      count          = 0;
      std::string owner;
      };
    ServerDeedState&                 ensureServerDeed();
    std::unique_ptr<ServerDeedState> serverDeed;
    size_t                         nonlethalTarget = size_t(-1);
    uint64_t                       nonlethalUntil = 0;
    Npc*                           nearestEnemy   =nullptr;
    AiOuputPipe*                   outputPipe     =nullptr;

    Tempest::Vec3                  moveMobCacheKey={};
    Interactive*                   moveMob        =nullptr;

    GoTo                           go2;
    const WayPoint*                currentFp      =nullptr;
    FpLock                         currentFpLock;
    WayPath                        wayPath;

    // The path and transform are already serialized. Reconstruct the edge on
    // load/tier entry instead of adding another saved movement cursor.
    struct SimpleMovement {
      bool active = false;
      bool nativeFallback = false;
      const WayPoint* edgeTo = nullptr;
      Tempest::Vec3 edgeFrom;
      const WayHeights::Profile* ground = nullptr;
      std::optional<BodyState> body;
      Item* nativeItem = nullptr;
      } simpleMovement;

    MoveAlgo                       mvAlgo;
    uint64_t                       lastEventTime=0;

    float                          angleY   = 0.f;
    float                          runAng   = 0.f;

    Sound                          sfxWeapon;
    Anim                           kinematicAnim = Anim::Idle;

  friend class modkit::RpgRoutineRuntime;
  friend class SocietyProjection;
  friend class World;
  friend class WorldObjects;
  friend struct WorldDeferredAnimContract;
  friend struct WorldItemRemovedContract;
  friend class MoveAlgo;
  friend class BodyController;
  friend class BodyArena;
  friend class BodyTrajectory;
  friend class NpcKeys;
  friend bool TestBench::ragdollBodyDrawable(const Npc& npc);
  };

FootIk::Input mkFootIkInput(const FootIk& ik, const Npc& npc, World& world, const Tempest::Matrix4x4& obj,
                           bool alignedToGround, uint64_t dt, const AimWalk* walk);
