#include "npc.h"

#include "game/bodyobservations.h"
#include "game/gamerules.h"
#include "game/healing.h"
#include "modkit/modhost.h"
#include "modkit/worldadapter.h"
#include "physics/ragdoll.h"
#include "settings.h"
#include "utils/hotpath.h"
#include "world/benchhooks.h"
#include "world/bodytraces.h"
#include "world/objects/item.h"
#include "world/world.h"

#include <algorithm>
#include <string>
#include <utility>

bool Npc::checkHealth(bool onChange, bool allowUnconscious) {
  if(isDead()) {
    return false;
    }
  if(isUnconscious() && allowUnconscious) {
    return false;
    }

  const int minHp = isMonster() ? 0 : 1;
  if(hnpc->attribute[ATR_HITPOINTS]<=minHp) {
    if(currentOther==nullptr || !allowUnconscious || !isHuman() ||
       (owner.rules().personAttitude(*this,*currentOther)==ATT_HOSTILE && !isNonlethalFight(*currentOther))){
      if(hnpc->attribute[ATR_HITPOINTS]<=0)
        onNoHealth(true,HS_Dead);
      return false;
      }

    if(onChange) {
      onNoHealth(false,HS_Dead);
      return false;
      }
    }
  if(!farOpponent)
    physic.setEnable(ragdoll==nullptr);
  return true;
  }

void Npc::onNoHealth(bool death, HitSound sndMask) {
  HotPath::Event event;
  interruptItemUse(death ? "death" : "unconscious");
  finishRagdollBrace(death ? "death" : "unconscious");
  if(itemUseFood) {
    Healing::clear(itemUseFood->foodPool);
    if(itemUseFood->itemUse.item==0 && !itemUseFood->collectingFood)
      itemUseFood.reset();
    }
  endMeleeAiSpecial();
  const bool wasDead = isDead();
  endMeleeStun("death");
  if(meleeCombat) {
    meleeCombat->chargePhase = ChargePhase::None;
    meleeCombat->chargeMult = 1.f;
    meleeCombat->chargeReleased = false;
    meleeCombat->paradeOrigin.reset();
    meleeCombat->knockdown = false;
    meleeCombat->slowSince = 0;
    meleeCombat->posture.reset();
    }
  highFallRagdoll = false;
  mvAlgo.cancelTraversal();
  living.reset();
  if(ragdollState)
    ragdollState->questSpellThrow = false;
  if(!isDown()) {
    updateRagdollQuestAnchor();
    if(ragdollState) {
      auto& qr = ragdollState->questReturn;
      const auto hazards = qr.armed ? qr.hazards : uint8_t(0);
      qr.armed = !death && !isPlayer() && isHuman() &&
          Settings::physicsFlags().questGuard && qr.hasAnchor;
      qr.hazards = qr.armed ? hazards : 0;
      ragdollState->dormant.reset();
      }
    }
  owner.noteNpcRagdollPrepare(*this);
  if(ragdollState) {
    ragdollState->legacyDown = false;
    ragdollState->recovering = false;
    }
  invent.switchActiveWeapon(*this,Item::NSLOT);
  visual.dropWeapon(*this);
  visual.dropShield(*this);
  dropTorch();
  visual.setToFightMode(WeaponState::NoWeapon);
  updateWeaponSkeleton();

  setOther(lastHit);
  clearAiQueue();
  attachToPoint(nullptr);

  const char* svm   = death ? "SVM_%d_DEAD" : "SVM_%d_AARGH";
  const char* state = death ? "ZS_Dead"     : "ZS_Unconscious";

  if(!death)
    mutableHandle().attribute[ATR_HITPOINTS]=1;

  ScriptFn fdead=owner.rules().findFunction(state);
  startState(fdead,"",gtime::endOfTime(),true);
  const uint32_t curTraceId = bodyBlood ? bodyBlood->trace.id : 0;
  const bool curTraceEntered = bodyBlood ? bodyBlood->traceEntered : false;
  if(BodyTraces::stampsDeath(death,wasDead,curTraceId,curTraceEntered)) {
    // Engine truth of the body trace: kept whatever [GAME] body_traces says, so the
    // age and lifetime are right when the flag is turned on later. A deferred ZS_Dead
    // (BodyController) keeps the first fatal blow's record: see BodyTraces::stampsDeath.
    BodyTrace trace;
    trace.id        = owner.allocBodyTraceId();
    trace.diedAt    = owner.gameMinute();
    trace.clockFrom = trace.diedAt;
    if(lastHit!=nullptr && lastHit!=this) {
      if(lastHit->isPlayer())
        trace.culprit = "PLAYER";
      else if(auto symbol = owner.rules().symbolName(lastHit->instanceSymbol()); !symbol.empty())
        trace.culprit = symbol;
      }
    auto& bb = ensureBodyBlood();
    bb.trace          = std::move(trace);
    bb.traceEntered   = isDead();
    // One pool per death: later blows on a body a BodyController still owns don't restart it.
    bb.bloodDeathTick = owner.tickCount();
    bb.bloodPoolDone  = false;
    }
  // Note: clear perceptions for William in Jarkentar
  clearPerceptions();
  if(hnpc->voice>0 && sndMask!=HS_NoSound && !isDive()) {
    emitSoundSVM(svm);
    }

  setInteraction(nullptr,true);
  invent.clearSlot(*this,"",false);

  if(death)
    physic.setEnable(false);

  if(death && !wasDead) {
    if(auto* mh = owner.modHost(); mh != nullptr && mh->hasLootRollHook()) {
      modkit::LootRollInput lin;
      lin.victim       = entityId();
      lin.victimSymbol = std::string(owner.npcSymbolName(this));
      if(lastHit != nullptr) {
        lin.killer       = lastHit->entityId();
        lin.killerSymbol = std::string(owner.npcSymbolName(lastHit));
        }
      lin.isMonster = isMonster();
      modkit::RealWorldAdapter adapter(owner);
      const auto drops = mh->evaluateLootRoll(adapter, lin);
      for(const auto& d : drops)
        adapter.giveItem(entityId(), d.itemId, d.count, d.props);
      }
    }

  if(death)
    setAnim(lastHitType=='A' ? Anim::DeadA        : Anim::DeadB); else
    setAnim(lastHitType=='A' ? Anim::UnconsciousA : Anim::UnconsciousB);
  BodyObservations::noteEvent(*this,lastHit,death ? "dead" : "unconscious",owner.tickCount());
  if(Bench::bodyTracing())
    Bench::bodyEvent(*this,lastHit,"termination",owner.tickCount(),
                        "\"reason\":" + Bench::bodyJson(death ? "dead" : "unconscious") +
                        ",\"hp\":" + std::to_string(attribute(ATR_HITPOINTS)) +
                        ",\"down\":" + (isDown() ? "true" : "false") + ",\"dead\":" + (isDead() ? "true" : "false"));
  }

void Npc::tickRegen(Attribute attr, Attribute maxAttr, const int32_t chg, const uint64_t dt) {
  uint64_t tick = owner.tickCount();
  if(tick<dt || chg==0)
    return;
  const int32_t v   = attribute(attr);
  const int32_t max = attribute(maxAttr);
  int32_t time0 = int32_t(tick%1000);
  int32_t time1 = time0+int32_t(dt);

  int32_t val0 = (time0*chg)/1000;
  int32_t val1 = (time1*chg)/1000;

  int32_t nextV = std::max(0,std::min(v+val1-val0,max));
  if(v!=nextV) {
    if(attr==ATR_HITPOINTS && nextV<v)
      interruptItemUse("regeneration");
    mutableHandle().attribute[attr] = nextV;
    // check health, in case of negative chg
    checkHealth(true,false);
    }
  }
