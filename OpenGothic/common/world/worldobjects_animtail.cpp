#include "worldobjects.h"

#include <algorithm>
#include "world/animationlod.h"
#include "world/animationtail.h"
#include "world/benchhooks.h"
#include "world/npclogicalstate.h"
#include "world/objects/interactive.h"
#include "world/objects/npc.h"
#include "world/objects/npc_melee_shadow.h"
#include "world/world.h"
#include "physics/dynamicworld.h"
#include "frameprofile.h"

// The steps of WorldObjects::updateAnimation after its parallel pass over the NPCs, in their order: faces,
// melee shadow bodies, melee contacts, interactive objects, logical bodies. Each loop runs on this thread in
// the order of npcArr; the pass's plan lets it pass over the NPCs it has nothing to do with (animationtail.h).

bool WorldObjects::animationTailKeepsShadow() {
  // Both look at every published body, every frame.
  return Bench::bodyTracing() || NpcMeleeShadow::checking();
  }

void WorldObjects::updateAnimationTail(uint64_t dt, const Npc* player, bool skipFar, bool frozen, bool sparse) {
  using namespace AnimationTail;
  struct Watch final {
    Watch()  { begin(); }
    ~Watch() { end();   }
    } watch;
  // A damage script can invalidate the plan. Even a full tail pass must leave
  // the actors owned by the far fight alone, including in check mode.
  const auto nativeStep = [&](Step step, auto run, auto check) {
    auto runWrapped = [&](Npc& npc,bool planned,size_t idx) {
      if(!npc.farOpponent) {
        if constexpr(std::is_invocable_v<decltype(run),Npc&,bool,size_t>)
          run(npc,planned,idx);
        else
          run(npc,planned);
        }
      };
    auto checkWrapped = [&](Npc& npc) {
      if(!npc.farOpponent) check(npc);
      };
    const uint8_t any = tailAnyStep.load(std::memory_order_relaxed);
    if(sparse) {
      struct NativePoseIterGuard final {
        uint32_t& depth;
        explicit NativePoseIterGuard(uint32_t& d) noexcept : depth(d) { ++depth; }
        ~NativePoseIterGuard() noexcept { --depth; }
        } guard(nativePoseIterDepth);
      loopSparse(npcArr,nativePoseIndices,tailPlan,step,runWrapped,checkWrapped,any);
      } else {
      loop(npcArr,tailPlan,step,runWrapped,checkWrapped,any);
      }
    };
  uint64_t shadows = 0, logical = 0;

  // the own heads' faces: the eyes aim from the heads as posed now; the deformation goes out on this thread
  FrameProfile::Scope faces(FrameProfile::Zone::NpcFaces);
  nativeStep(Face,[](Npc& npc,bool) {
    npc.updateFace();
    },[](Npc& npc) {
    npc.checkSkippedTailStep(Face);
    });
  faces.finish();

  // Retiring a shadow window can also run damage scripts here. Scripts may
  // append or remove NPCs, so retain neither vector iterators nor references.
  // Routine swing frames publish only this NPC's blade; real hits/stops call
  // AnimationTail::touch() at the mutation site (npc_melee_shadow.cpp).
  FrameProfile::Scope meleeShadow(FrameProfile::Zone::MeleeShadow);
  nativeStep(Shadow,[&](Npc& npc,bool planned,size_t idx) {
    if(!planned && animationPassSkips(npc,player,skipFar,frozen))
      return;
    ++shadows;
    const bool window = npc.hasMeleeWindow();
    npc.updateMeleeShadow();
    if(!window && npc.hasMeleeWindow()) {
      if(!stale() && idx<tailPlan.size() && npcArr[idx].get()==&npc) {
        tailPlan[idx] |= Contacts;
        tailAnyStep.fetch_or(Contacts,std::memory_order_relaxed);
        } else {
        touch();
        }
      }
    },[&](Npc& npc) {
    if(animationPassSkips(npc,player,skipFar,frozen))
      return; // the full loop passes it over as well
    const bool window = npc.hasMeleeWindow();
    npc.checkSkippedTailStep(Shadow);
    if(!window && npc.hasMeleeWindow())
      touch();
    });
  // Query the final published interval before callers can decide a terminal
  // combat outcome. The flush does not advance physics, animation or clocks.
  meleeShadow.finish();

  FrameProfile::Scope meleeContacts(FrameProfile::Zone::MeleeContacts);
  owner.physic()->flushShadowBlades();
  nativeStep(Contacts,[](Npc& npc,bool) {
    npc.resolveMeleeContacts();
    },[](Npc& npc) {
    npc.checkSkippedTailStep(Contacts);
    });
  meleeContacts.finish();

  if(!frozen) {
    FrameProfile::Scope interactive(FrameProfile::Zone::InteractiveAnimation);
    bool added = false;
    if(hasPendingWakeAnim.load(std::memory_order_acquire)) {
      std::lock_guard guard(interactiveWakeLock);
      if(!pendingWakeAnim.empty()) {
        activeAnimInteractives.insert(activeAnimInteractives.end(),pendingWakeAnim.begin(),pendingWakeAnim.end());
        pendingWakeAnim.clear();
        added = true;
        }
      hasPendingWakeAnim.store(false,std::memory_order_release);
      }
    if(added && activeAnimInteractives.size()>1) {
      std::sort(activeAnimInteractives.begin(),activeAnimInteractives.end(),[](const Interactive* a,const Interactive* b){
        return a->interactiveOrderIndex<b->interactiveOrderIndex;
        });
      }
    const size_t n = activeAnimInteractives.size();
    bool anyStatic = false;
    if(n!=0) {
      AnimationLod::beginPass();
      for(size_t idx=0; idx<n; ++idx) {
        auto* i = activeAnimInteractives[idx];
        if(!i->isAnimStatic())
          i->updateAnimation(dt);
        if(i->isAnimStatic())
          anyStatic = true;
        }
      AnimationLod::endPass();
      }
    if(anyStatic) {
      size_t write = 0;
      for(size_t idx=0; idx<activeAnimInteractives.size(); ++idx) {
        auto* i = activeAnimInteractives[idx];
        if(i->isAnimStatic()) {
          i->inActiveAnim.store(false,std::memory_order_release);
          if(!i->isAnimStatic() && !i->inActiveAnim.exchange(true,std::memory_order_acq_rel))
            activeAnimInteractives[write++] = i;
          continue;
          }
        activeAnimInteractives[write++] = i;
        }
      activeAnimInteractives.resize(write);
      }
    }

  // Audit the previous prediction after the body has advanced, then consume
  // this tick's mutation inputs on the main thread (including worker speed changes).
  const auto& logic = NpcLogicAudit::stats();
  const uint64_t logicBefore[] = {logic.ticks,logic.bodyMismatch,logic.weaponMismatch,
                                 logic.early,logic.late,logic.events,logic.eventMismatch,
                                 logic.waitEarly,logic.waitLate,logic.reanchoredCount(),logic.bodySamples,logic.weaponSamples};
  {
  FrameProfile::Scope logicalBodies(FrameProfile::Zone::LogicalBodySync);
  nativeStep(Logic,[&](Npc& npc,bool) {
    ++logical;
    npc.syncLogicalBodyState();
    },[](Npc& npc) {
    npc.checkSkippedTailStep(Logic);
    });
  }
  FrameProfile::add(FrameProfile::Amount::NpcLogicSamples,logic.ticks-logicBefore[0]);
  FrameProfile::add(FrameProfile::Amount::NpcLogicBodyMismatch,logic.bodyMismatch-logicBefore[1]);
  FrameProfile::add(FrameProfile::Amount::NpcLogicWeaponMismatch,logic.weaponMismatch-logicBefore[2]);
  FrameProfile::add(FrameProfile::Amount::NpcLogicEarly,logic.early-logicBefore[3]);
  FrameProfile::add(FrameProfile::Amount::NpcLogicLate,logic.late-logicBefore[4]);
  FrameProfile::add(FrameProfile::Amount::NpcLogicEvents,logic.events-logicBefore[5]);
  FrameProfile::add(FrameProfile::Amount::NpcLogicEventMismatch,logic.eventMismatch-logicBefore[6]);
  FrameProfile::add(FrameProfile::Amount::NpcLogicWaitEarly,logic.waitEarly-logicBefore[7]);
  FrameProfile::add(FrameProfile::Amount::NpcLogicWaitLate,logic.waitLate-logicBefore[8]);
  FrameProfile::add(FrameProfile::Amount::NpcLogicReanchored,logic.reanchoredCount()-logicBefore[9]);
  FrameProfile::add(FrameProfile::Amount::NpcLogicBodySamples,logic.bodySamples-logicBefore[10]);
  FrameProfile::add(FrameProfile::Amount::NpcLogicWeaponSamples,logic.weaponSamples-logicBefore[11]);
  FrameProfile::add(FrameProfile::Amount::NpcTailShadow,shadows);
  FrameProfile::add(FrameProfile::Amount::NpcTailLogic,logical);
  FrameProfile::add(FrameProfile::Amount::NpcTailFull,stale() ? 1 : 0);
  }
