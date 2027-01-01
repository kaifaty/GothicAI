#include "mdlvisual.h"
#include "mdlvisual_internal.h"
#include "animationpfx.h"
#include "frameprofile.h"
#include "loadprobe.h"

#include "graphics/mesh/skeleton.h"
#include "world/npclogicalstate.h"
#include "world/objects/interactive.h"
#include "world/objects/npc.h"
#include "world/world.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

using namespace Tempest;

namespace {
class VisualAnimationPfx final : public AnimationPfx {
  public:
    VisualAnimationPfx(World& world, MdlVisual& visual, bool inRange) : world(world), visual(visual), inRange(inRange) {}

    void animationPfx(const Animation::MdsParticleEffect& event) override {
      world.animationPfx(event,visual,inRange);
      }

  private:
    World& world;
    MdlVisual& visual;
    bool   inRange = true;
  };
}


bool MdlVisual::hasOverlay(const Skeleton* sk) const {
  return solver.hasOverlay(sk);
  }

// Mdl_ApplyOverlayMdsTimed, Mdl_ApplyOverlayMds
void MdlVisual::addOverlay(const Skeleton *sk, uint64_t time) {
  solver.addOverlay(sk,time);
  }

// Mdl_RemoveOverlayMDS
void MdlVisual::delOverlay(std::string_view sk) {
  solver.delOverlay(sk);
  }

// Mdl_RemoveOverlayMDS
void MdlVisual::delOverlay(const Skeleton *sk) {
  solver.delOverlay(sk);
  }

void MdlVisual::clearOverlays() {
  solver.clearOverlays();
  }

bool MdlVisual::canPauseAnimation() const {
  if(aux) {
    const auto& a = *aux;
    if(!a.effects.empty() || (a.pfx && a.pfx->handle()!=nullptr) ||
       (a.hnpcVisual && a.hnpcVisual->handle()!=nullptr) ||
       a.torch.view!=nullptr || !a.stuckArrows.empty())
      return false;
    for(const auto* part:{&a.ammunition,&a.stateItm})
      if(part->view && part->view->hasEffect())
        return false;
    for(const auto& part:a.item)
      if(part.view.hasEffect())
        return false;
    }
  for(const auto* part:{&sword,&shield,&bow})
    if(part->view && part->view->hasEffect())
      return false;
  // Let active transitions and particle events keep their ordinary pose samples.
  for(size_t i=0; i<skInst->logicalLayerCount(); ++i) {
    const auto* sequence = skInst->logicalLayer(i).sequence;
    if(sequence->animCls==Animation::Transition || !skInst->seqData(sequence).pfx.empty())
      return false;
    }
  return true;
  }

bool MdlVisual::needsPoseUpdate() const {
  return skInst->needsPoseUpdate();
  }

bool MdlVisual::isStaticIdle() const {
  if(bodyRig!=nullptr || solver.hasAnyOverlay() || !skInst->isSettledStatic())
    return false;
  if(aux) {
    const auto& a = *aux;
    if((a.pfx && a.pfx->handle()!=nullptr) || (a.hnpcVisual && a.hnpcVisual->handle()!=nullptr) ||
       a.torch.view!=nullptr || !a.stuckArrows.empty())
      return false;
    for(const auto& e:a.effects)
      if(!e.untilStop || !e.view.isStatic())
        return false;
    for(const auto* part:{&a.ammunition,&a.stateItm})
      if(part->view && part->view->hasEffect())
        return false;
    for(const auto& part:a.item)
      if(part.view.hasEffect())
        return false;
    }
  for(const auto* part:{&sword,&shield,&bow})
    if(part->view && part->view->hasEffect())
      return false;
  return true;
  }

bool MdlVisual::updateAnimation(Npc* npc, Interactive* mobsi, World& world, uint64_t dt, bool force, bool pausePose) {
  Pose&    pose      = *skInst;
  uint64_t tickCount = world.tickCount();
  auto     pos3      = Vec3{pos.at(3,0), pos.at(3,1), pos.at(3,2)};

  if(!pausePose && npc!=nullptr && pose.hasAnimSfx() && world.isInSfxRange(pos3)) {
    FrameProfile::Scope timing(FrameProfile::Zone::NpcSfx);
    pose.processSfx(*npc,tickCount,skippedAnimationSoundUntil);
    }
  if(!pausePose && mobsi!=nullptr && pose.hasAnimSfx() && world.isInSfxRange(pos3))
    pose.processSfx(*mobsi,tickCount);
  if(!pausePose) {
    skippedAnimationSoundUntil = 0;
    if(pose.hasAnimPfx()) {
      // out of the particles' range stops and looped effects still come (World::animationPfx)
      FrameProfile::Scope timing(FrameProfile::Zone::NpcPfx,npc!=nullptr);
      VisualAnimationPfx pfx(world,*this,world.isInPfxRange(pos3));
      pose.processPfx(pfx,tickCount);
      }
    }

  for(auto* i:{&sword,&shield,&bow})
    if(i->view)
      i->view->tick(dt);
  if(aux) {
    auto& a = *aux;
    bool effectsEmptied = false;
    for(size_t i=0;i<a.effects.size();) {
      if(!a.effects[i].untilStop && a.effects[i].timeUntil<tickCount) {
        a.effects[i] = std::move(a.effects.back());
        a.effects.pop_back();
        effectsEmptied = a.effects.empty();
        } else {
        a.effects[i].view.tick(dt);
        ++i;
        }
      }
    for(auto* i:{&a.ammunition,&a.stateItm})
      if(i->view)
        i->view->tick(dt);
    for(auto& i:a.item)
      i.view.tick(dt);
    // a stuck arrow's effect fades, the arrow stays
    for(auto& pin:a.stuckArrows)
      pin.view.tick(dt);
    if(effectsEmptied)
      pruneAuxIfUnused();
    }

  // Effects retain their world-clock lifetime while the actor's solved bones hold still.
  if(pausePose)
    return false;

  if(solver.hasAnyOverlay())
    solver.update(tickCount);
  // Direct equips and restored actors can enter combat without a draw clip.
  const auto weapon = npc && !npc->logicalPhysics() ? fgtMode : WeaponState::NoWeapon;
  if(prefetchedWeapon!=weapon) {
    solver.prefetchWeapon(weapon,pose);
    prefetchedWeapon = weapon;
    }
  pose.setObjectMatrix(pos,false);
  if(npc!=nullptr) {
    // pressed into an obstacle the body stands, the run under the stand plays on (reports/physics/2026-11-15-reach-wall)
    const float halt = npc->wallReach().press;
    if(halt>0.f || pose.hasHalt())
      pose.setHalt(halt>0.f ? solver.solveAnim(AnimationSolver::Idle,npc->weaponState(),npc->walkMode(),pose) : nullptr,halt);
    }
  if(npc!=nullptr) {
    pose.setBowDrawTrackMetrics(npc->isPlayer());
    pose.setAimTrackMetrics(npc->isPlayer() || npc==Aim::probeNpc);
    pose.setFootIkCaptureAnkles(!npc->usesSimplifiedMovement());
    if(groomRig && !groomRig->hairV2.view.isEmpty())
      groomRig->hairV2.view.setWaterImmersion(npc->isDive() ? 1.f : (npc->isSwim() ? 0.9f : 0.f));
    }
  if(wetBody && npc!=nullptr)
    updateWetness(*npc,tickCount);
  prepareXsomaPose(npc, pausePose);
  bool changed=[&] { FrameProfile::Scope timing(FrameProfile::Zone::PoseCpu,FrameProfile::watchedActor(npc));
    return pose.update(tickCount, force, &solver); }();
  changed |= updateXsomaAnimation(npc, dt, force, pausePose, tickCount);
  if(changed && npc!=nullptr && LoadProbe::enabled() && view.protoMesh()!=nullptr) {
    static std::once_flag first;
    std::call_once(first,[] {
      Tempest::Log::i("[loadprobe-ready] name=npc_pose t_ms=",LoadProbe::msSince(LoadProbe::origin()));
      });
    }
  if(npc!=nullptr && npc->isPlayer()) {
    static const bool log = std::getenv("JIVAT_ANIBLEND_LOG")!=nullptr;
    pose.setBlendLog(log);
    }
  // the animated pose for the test bench (it probes the feet too)
  if(npc!=nullptr && npc->isPlayer() && FootIk::isProbing())
    pose.probe(Pose::playerProbe);
  if(npc!=nullptr && npc==Pose::probeNpc)
    pose.probe(Pose::subjectProbe);

  // the render rig's arms: one thing in both hands (a 2H weapon, a bow, a crossbow, a spell) - the left hand holds on
  // to the right as Gothic's does; at a mob (a ladder, a workbench) - the hands go onto Gothic's
  // the render rig's legs: this frame steps from what the last one left
  if(bodyRig!=nullptr && groomRig) {
    groomRig->rigGait = groomRig->rigGaitNow;
    rigStep = float(dt)/1000.f;
    }
  bool handsMoved = false;
  if(bodyRig!=nullptr && npc!=nullptr) {
    const auto  ws    = npc->weaponState();
    const float hold  = (ws==WeaponState::W2H || ws==WeaponState::Bow || ws==WeaponState::CBow ||
                         ws==WeaponState::Mage) ? 1.f : 0.f;
    const float world = npc->interactive()!=nullptr ? 1.f : 0.f;
    if(rigHold!=hold || rigWorld!=world) {
      const float ease  = 1.f - std::exp(-float(dt)/150.f);
      const float h = rigHold  + (hold -rigHold )*ease;
      const float w = rigWorld + (world-rigWorld)*ease;
      auto settle = [](float v, float goal) { return std::abs(v-goal)<1e-3f ? goal : v; };
      handsMoved = settle(h,hold)!=rigHold || settle(w,world)!=rigWorld;
      rigHold    = settle(h,hold);
      rigWorld   = settle(w,world);
      }
    }

  if(changed || handsMoved) {
    if(deferBodyPose) {
      bodyPoseDirty = true;
      } else {
      FrameProfile::Scope timing(FrameProfile::Zone::PaletteCpu,FrameProfile::watchedActor(npc));
      pushBodyPose();
      }
    }
  return changed || handsMoved;
  }

bool MdlVisual::hasQuadrupedIk() const {
  return FootIk::isEnabled() && skInst->isFootIkQuadruped();
  }

void MdlVisual::processLayers(World& world) {
  Pose&    pose      = *skInst;
  uint64_t tickCount = world.tickCount();
  pose.processLayers(solver,tickCount);
  }

bool MdlVisual::processEvents(World& world, uint64_t &barrier, Animation::EvCount &ev, NpcLogicalState* logic) {
  Pose&    pose      = *skInst;
  uint64_t tickCount = world.tickCount();
  Pose::LogicEventObserver observer;
  if(logic!=nullptr && NpcLogicAudit::enabled()) {
    observer.context=logic;
    observer.fired=[](void* opaque, const Animation::Sequence* sequence, uint64_t origin,
                      const Animation::LogicEvent& event, uint64_t now) {
      static_cast<NpcLogicalState*>(opaque)->eventFired(sequence,origin,event,now);
      };
    }
  return pose.processEvents(barrier,tickCount,ev,&observer);
  }

void MdlVisual::setLayerSpeed(const Animation::Sequence* seq, float k, uint64_t now) {
  skInst->setLayerSpeed(seq,k,now);
  }

void MdlVisual::hitStop(uint64_t until, float k) {
  skInst->hitStop(until,k);
  }

void MdlVisual::setAnimSpeed(std::string_view name, float k) {
  skInst->setAnimSpeed(name,k);
  }

float MdlVisual::animTime(std::string_view name) const {
  return animTime(solver.solveFrm(name));
  }


void MdlVisual::stopAnim(Npc& npc, std::string_view anim) {
  skInst->stopAnim(anim);
  // Avoid issues with pfx on/off events within looped animations. Such as for Rupert and Bulko.
  if(anim.empty() && aux && !aux->effects.empty()) {
    aux->effects.clear();
    pruneAuxIfUnused();
    }
  if(!skInst->hasAnim())
    startAnimAndGet(npc,AnimationSolver::Idle,0,fgtMode,npc.walkMode());
  }

bool MdlVisual::stopItemStateAnim(Npc& npc) {
  if(!skInst->stopItemStateAnim(solver,npc.world().tickCount()))
    return false;
  if(!skInst->hasAnim())
    startAnimAndGet(npc,AnimationSolver::Idle,0,fgtMode,npc.walkMode());
  return true;
  }

void MdlVisual::stopWalkAnim(Npc &npc) {
  skInst->stopWalkAnim();
  if(!skInst->hasAnim())
    startAnimAndGet(npc,AnimationSolver::Idle,0,fgtMode,npc.walkMode());
  }

bool MdlVisual::isStanding() const {
  return skInst->isStanding();
  }

bool MdlVisual::hasAnim(std::string_view scheme) const {
  return solver.solveFrm(scheme)!=nullptr;
  }

bool MdlVisual::hasAnim(AnimationSolver::Anim a, WeaponState st, WalkBit wlk) const {
  return solver.solveAnim(a,st,wlk,*skInst)!=nullptr;
  }

bool MdlVisual::waitingForAttack(const Npc& npc, AnimationSolver::Anim a, WeaponState st) {
  if(npc.logicalPhysics())
    return false;
  const auto* sq = solver.solveAnim(a,st,npc.walkMode(),*skInst,&npc);
  return sq && !skInst->pinAttack(*sq) && !sq->data->failed();
  }

const Animation::Sequence* MdlVisual::movementSequence(WalkBit mode, WeaponState weapon, const Npc& npc) const {
  return solver.solveAnim(AnimationSolver::Move,weapon,mode,*skInst,&npc);
  }

const Animation::Sequence* MdlVisual::idleSequence(WalkBit mode, WeaponState weapon, const Npc& npc) const {
  return solver.solveAnim(AnimationSolver::Idle,weapon,mode,*skInst,&npc);
  }

const Animation::Sequence* MdlVisual::startAnimAndGet(std::string_view name, uint64_t tickCount, bool forceAnim) {
  auto sq = solver.solveFrm(name);
  if(sq!=nullptr) {
    const Pose::StartHint hint = Pose::StartHint(forceAnim  ? Pose::Force : Pose::NoHint);
    if(skInst->startAnim(solver,sq,0,BS_NONE,hint,tickCount)) {
      return sq;
      }
    }
  return nullptr;
  }

const Animation::Sequence* MdlVisual::startAnimAndGet(Npc &npc, std::string_view name, uint8_t comb, BodyState bs, bool force) {
  const Animation::Sequence* sq  = solver.solveFrm(name);
  if(sq && (bs==BS_HIT || sq->isAttackAnim()) && !npc.logicalPhysics() && !skInst->pinAttack(*sq))
    return nullptr;
  if(skInst->startAnim(solver,sq,comb,bs,force ? Pose::Force : Pose::NoHint,npc.world().tickCount()))
    return sq;
  return nullptr;
  }

const Animation::Sequence* MdlVisual::startAnimAndGet(Npc& npc, AnimationSolver::Anim a,
                                                      uint8_t comb,
                                                      WeaponState st, WalkBit wlk) {
  // for those use MdlVisual::setRotation
  assert(a!=AnimationSolver::Anim::RotL && a!=AnimationSolver::Anim::RotR &&
         a!=AnimationSolver::Anim::WhirlL && a!=AnimationSolver::Anim::WhirlR);

  if(a==AnimationSolver::InteractIn ||
     a==AnimationSolver::InteractOut ||
     a==AnimationSolver::InteractToStand ||
     a==AnimationSolver::InteractFromStand) {
    auto inter = npc.interactive();
    const Animation::Sequence *sq = solver.solveAnim(inter,a,*skInst);
    if(sq!=nullptr){
      auto bs=inter->isLadder() ? BS_CLIMB : BS_MOBINTERACT;
      if(skInst->startAnim(solver,sq,comb,bs,Pose::NoHint,npc.world().tickCount()))
        return sq;
      }
    return nullptr;
    }

  if(a==AnimationSolver::Anim::NoAnim) {
    skInst->stopAllAnim();
    return nullptr;
    }

  const Animation::Sequence *sq = solver.solveAnim(a,st,wlk,*skInst,&npc);
  if(sq==nullptr)
    return nullptr;

  bool forceAnim=false;
  if(a==AnimationSolver::Anim::DeadA        || a==AnimationSolver::Anim::DeadB ||
     a==AnimationSolver::Anim::UnconsciousA || a==AnimationSolver::Anim::UnconsciousB ||
     a==AnimationSolver::Anim::FallDeepA    || a==AnimationSolver::Anim::FallDeepB) {
    skInst->stopAllAnim();
    forceAnim = true;
    }
  if(a==AnimationSolver::Anim::JumpHang) {
    forceAnim = true;
    }

  BodyState bs = BS_NONE;
  switch(a) {
    case AnimationSolver::Anim::NoAnim:
      bs = BS_NONE;
      break;
    case AnimationSolver::Anim::Fallen:
    case AnimationSolver::Anim::FallenA:
    case AnimationSolver::Anim::FallenB:
      bs = BS_LIE;
      break;
    case AnimationSolver::Anim::Idle:
    case AnimationSolver::Anim::MagNoMana:
      bs = BS_STAND;
      break;
    case AnimationSolver::Anim::Move:
    case AnimationSolver::Anim::MoveL:
    case AnimationSolver::Anim::MoveR:
      if(npc.isUsingItemInHand() || bool(wlk & WalkBit::WM_Walk))
        bs = BS_WALK; else
        bs = BS_RUN;
      break;
    case AnimationSolver::Anim::MoveBack:
      if(npc.isUsingItemInHand())
        bs = BS_WALK;
      else if(st==WeaponState::Fist || st==WeaponState::W1H || st==WeaponState::W2H)
        bs = BS_PARADE; else
        bs = BS_RUN;
    case AnimationSolver::Anim::RotL:
    case AnimationSolver::Anim::RotR:
    case AnimationSolver::Anim::WhirlL:
    case AnimationSolver::Anim::WhirlR:
      break;
    case AnimationSolver::Anim::Fall:
    case AnimationSolver::Anim::FallDeep:
    case AnimationSolver::Anim::FallDeepA:
    case AnimationSolver::Anim::FallDeepB:
      bs = BS_FALL;
      break;
    case AnimationSolver::Anim::Jump:
    case AnimationSolver::Anim::JumpUp:
      bs = BS_JUMP;
      break;
    case AnimationSolver::Anim::JumpUpLow:
    case AnimationSolver::Anim::JumpUpMid:
    case AnimationSolver::Anim::JumpHang:
      bs = BS_CLIMB;
      break;
    case AnimationSolver::Anim::SlideA:
    case AnimationSolver::Anim::SlideB:
      bs = BS_NONE;
      break;
    case AnimationSolver::Anim::DeadA:
    case AnimationSolver::Anim::DeadB:
      bs = BS_DEAD;
      break;
    case AnimationSolver::Anim::UnconsciousA:
    case AnimationSolver::Anim::UnconsciousB:
      bs = BS_UNCONSCIOUS;
      break;
    case AnimationSolver::Anim::InteractIn:
    case AnimationSolver::Anim::InteractOut:
    case AnimationSolver::Anim::InteractToStand:
    case AnimationSolver::Anim::InteractFromStand:
      bs = BS_MOBINTERACT;
      break;
    case AnimationSolver::Anim::Attack:
    case AnimationSolver::Anim::AttackL:
    case AnimationSolver::Anim::AttackR:
    case AnimationSolver::Anim::AttackFinish:
      if((st==WeaponState::Fist || st==WeaponState::W1H || st==WeaponState::W2H) &&
         !npc.logicalPhysics() && !skInst->pinAttack(*sq))
        return nullptr;
      bs = BS_HIT;
      break;
    case AnimationSolver::Anim::AttackBlock:
      bs = BS_PARADE;
      break;
    case AnimationSolver::Anim::StumbleA:
    case AnimationSolver::Anim::StumbleB:
      bs = BS_STUMBLE;
      break;
    case AnimationSolver::Anim::AimBow:
    case AnimationSolver::Anim::ReloadBow:
      bs = BS_AIMNEAR; //TODO: BS_AIMFAR
      break;
    case AnimationSolver::Anim::ItmGet:
      bs = BS_TAKEITEM;
      break;
    case AnimationSolver::Anim::ItmDrop:
      bs = BS_DROPITEM;
      break;
    case AnimationSolver::Anim::PointAt:
      bs = BS_STAND;
      break;
    }

  if(bool(wlk & WalkBit::WM_Dive))
    bs = BS_DIVE;
  else if(bool(wlk & WalkBit::WM_Swim))
    bs = BS_SWIM;
  else if(bool(wlk & WalkBit::WM_Sneak) && (st!=WeaponState::Bow && st!=WeaponState::CBow))
    bs = BS_SNEAK;

  Pose::StartHint hint = (forceAnim ? Pose::Force : Pose::NoHint);

  if(skInst->startAnim(solver,sq,comb,bs,hint,npc.world().tickCount()))
    return sq;
  return nullptr;
  }

bool MdlVisual::startAnim(Npc &npc, WeaponState st) {
  const bool run = (skInst->bodyState()&BS_MAX)==BS_RUN;

  if(st==fgtMode)
    return true;
  const Animation::Sequence *sq = solver.solveAnim(st,fgtMode,run);
  if(sq==nullptr)
    return false;
  if(skInst->startAnim(solver,sq,0,run ? BS_RUN : BS_STAND,Pose::NoHint,npc.world().tickCount())) {
    if(!npc.logicalPhysics())
      solver.prefetchWeapon(st,*skInst);
    return true;
    }
  return false;
  }

void MdlVisual::setAnimRotate(Npc &npc, int dir) {
  skInst->setAnimRotate(solver,npc.walkMode(),npc.world().tickCount(),fgtMode,AnimationSolver::TurnType::Std,dir);
  }

void MdlVisual::setAnimWhirl(Npc &npc, int dir) {
  skInst->setAnimRotate(solver,npc.walkMode(),npc.world().tickCount(),fgtMode,AnimationSolver::TurnType::Whirl,dir);
  }

void MdlVisual::interrupt() {
  skInst->interrupt();
  if(aux && !aux->item.empty()) {
    aux->item.clear();
    pruneAuxIfUnused();
    }
  setStateItem(ItemView(),"");
  }

const Animation::Sequence* MdlVisual::continueCombo(Npc& npc, AnimationSolver::Anim a, BodyState bs,
                                                    WeaponState st, WalkBit wlk)  {
  if(st==WeaponState::Fist || st==WeaponState::W1H || st==WeaponState::W2H) {
    const Animation::Sequence *sq = solver.solveAnim(a,st,wlk,*skInst,&npc);
    if(sq && bs==BS_HIT && !npc.logicalPhysics() && !skInst->pinAttack(*sq))
      return nullptr;
    if(auto ret = skInst->continueCombo(solver,sq,bs,npc.world().tickCount()))
      return ret;
    }
  return startAnimAndGet(npc,a,0,st,wlk);
  }

uint16_t MdlVisual::comboLength() const {
  return skInst->comboLength();
  }

const Animation::Sequence* MdlVisual::startAnimItem(Npc &npc, std::string_view scheme, int state) {
  return skInst->setAnimItem(solver,npc.world().tickCount(),scheme,state);
  }

const Animation::Sequence* MdlVisual::startAnimSpell(Npc &npc, std::string_view scheme, bool invest) {
  const bool run = (skInst->bodyState()&BS_MAX)==BS_RUN; // not really the case, as in Gothic player can't cast spell, while running

  const Animation::Sequence *sq = solver.solveAnim(scheme,run,invest);
  if(skInst->startAnim(solver,sq,0,BS_CASTING,Pose::NoHint,npc.world().tickCount())) {
    return sq;
    }
  return nullptr;
  }
