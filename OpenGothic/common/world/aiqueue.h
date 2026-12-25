#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "game/scripttypes.h"
#include "game/rpgvocabulary.h"

class Npc;
class Item;
class WayPoint;
class Serialize;
class World;

class AiQueue {
  public:
    AiQueue();

    struct AiAction final {
      static constexpr int SavedGuardCommand = -1; // unused i1 of a guard's walk, alignment or animation
      static constexpr int ExternalPointWalk = -2; // saved as a positive point ordinal, with an empty s0
      Action            act   =AI_None;
      Npc*              target=nullptr;
      Npc*              victim=nullptr;
      const WayPoint*   point =nullptr;
      Item*             item  =nullptr;
      ScriptFn          func  =0;
      int               i0    =0;
      int               i1    =0;
      std::string       s0;
      // Extended section, only for print-screen
      int               i2    =0;
      std::string       s1;
      // Transient provenance, deliberately absent from saves. Only the actor's own
      // ZS_ATTACK callback may mark actions as replaceable by body authority.
      Npc*              nativeCombatTarget=nullptr;
      // Transient: only state changes queued by the physical-noise callback.
      bool              physicsNoiseState=false;
      // Set by an event activity. The point executor also marks its own commands in the saved queue.
      bool              activity=false;
      bool hasExactPoint() const {
        return act==AI_GoToPoint && (i1==ExternalPointWalk || (i1==SavedGuardCommand && !s0.empty()));
        }
      };

    void     save(Serialize& fout, const World& world) const;
    void     load(Serialize& fin, const World& world);
    static void saveLazy(const std::unique_ptr<AiQueue>& src, Serialize& fout, const World& world);
    static void loadLazy(std::unique_ptr<AiQueue>& dst, Serialize& fin, const World& world);

    size_t   size() const { return count; }
    size_t   capacity() const noexcept { return buf.capacity(); }
    bool     hasItemRefs() const noexcept { return itemRefs != 0; }
    uint32_t itemRefCount() const noexcept { return itemRefs; }
    const AiAction* front() const { return count==0 ? nullptr : &buf[head]; }
    void     clear();
    void     pushBack (AiAction&& a, const Npc* actor);
    void     pushFront(AiAction&& a);
    AiAction pop();
    AiAction popPhysicsNoiseState();
    void     removeActivity();
    int      aiOutputOrderId() const;
    bool     hasItemUse() const;
    bool     hasMovement() const;
    bool     nativeCombatOnly(const Npc* target) const;

    void     onWldItemRemoved(const Item& itm);

    static const char* actionName(uint32_t action);

    static AiAction aiLookAt(const WayPoint* to);
    static AiAction aiLookAtNpc(Npc* other);
    static AiAction aiStopLookAt();
    static AiAction aiRemoveWeapon();
    static AiAction aiTurnAway (Npc *other);
    static AiAction aiTurnToNpc(Npc *other);
    static AiAction aiWhirlToNpc(Npc *other);
    static AiAction aiGoToNpc  (Npc *other, int distance = 0);
    static AiAction aiGoToNextFp(std::string_view fp);
    static AiAction aiStartState(ScriptFn stateFn, int behavior, Npc *other, Npc* victim, std::string_view wp);
    static AiAction aiPlayAnim(std::string_view ani);
    static AiAction aiPlayAnimBs(std::string_view ani, BodyState bs);
    static AiAction aiWait(uint64_t dt);
    static AiAction aiStandup();
    static AiAction aiStandupQuick();
    static AiAction aiGoToPoint(const WayPoint &to);
    static AiAction aiEquipArmor(int32_t id);
    static AiAction aiEquipBestArmor();
    static AiAction aiEquipBestMeleeWeapon();
    static AiAction aiEquipBestRangedWeapon();
    static AiAction aiUseMob(std::string_view name,int st);
    static AiAction aiUseItem(int32_t id);
    static AiAction aiUseItemToState(int32_t id, int32_t state);
    static AiAction aiTeleport(const WayPoint& to);
    static AiAction aiDrawWeapon();
    static AiAction aiReadyMeleeWeapon();
    static AiAction aiReadyRangedWeapon();
    static AiAction aiReadySpell(int32_t spell, int32_t mana);
    static AiAction aiAttack();
    static AiAction aiFlee();
    static AiAction aiDodge();
    static AiAction aiUnEquipWeapons();
    static AiAction aiUnEquipArmor();
    static AiAction aiProcessInfo(Npc& other);
    static AiAction aiOutput(Npc &to, std::string_view text, int order);
    static AiAction aiOutputSvm(Npc &to, std::string_view text, int order);
    static AiAction aiOutputSvmOverlay(Npc &to, std::string_view text, int order);
    static AiAction aiStopProcessInfo(int order);
    static AiAction aiContinueRoutine();
    static AiAction aiAlignToFp();
    static AiAction aiAlignToWp();
    static AiAction aiSetNpcsToState(ScriptFn func, int32_t radius);
    static AiAction aiSetWalkMode(WalkBit w);
    static AiAction aiFinishingMove(Npc& other);
    static AiAction aiTakeItem(Item& item);
    static AiAction aiGotoItem(Item& item);
    static AiAction aiPointAt(const WayPoint &to);
    static AiAction aiPointAtNpc(Npc& other);
    static AiAction aiStopPointAt();
    static AiAction aiPrintScreen(int time, std::string_view font, int x,int y, std::string_view msg);

  private:
    void            ensureCapacity(size_t needed);
    void            loadElements(uint32_t sz, Serialize& fin, const World& world);
    AiAction&       at(uint32_t index) noexcept { return buf[(head + index) & uint32_t(buf.size() - 1)]; }
    const AiAction& at(uint32_t index) const noexcept { return buf[(head + index) & uint32_t(buf.size() - 1)]; }

    std::vector<AiAction> buf;
    uint32_t              head     = 0;
    uint32_t              count    = 0;
    uint32_t              itemRefs = 0;
  };

