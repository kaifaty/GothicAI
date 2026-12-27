// Ring-buffer AiQueue contract (common/world/aiqueue.*): zero heap allocation when empty,
// FIFO/pushFront wraparound across growth boundaries, AI_LookAtNpc coalescing, activity/noise removal,
// and exact non-null item reference counting (hasItemRefs / itemRefCount).
#include "game/serialize.h"
#include "world/aiqueue.h"
#include "world/world.h"

#include <Tempest/MemReader>
#include <Tempest/MemWriter>

#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
void require(bool ok, const char* msg) {
  if(!ok)
    throw std::runtime_error(msg);
  }
}

int main() {
  try {
    // 1. Default-constructed AiQueue allocates zero heap storage.
    AiQueue q;
    require(q.size()==0 && q.front()==nullptr, "empty queue has size 0 and null front");
    require(q.capacity()==0, "empty AiQueue must allocate zero heap capacity");
    require(!q.hasItemRefs() && q.itemRefCount()==0, "empty AiQueue has 0 item refs");

    // 2. PushBack/Pop FIFO + wraparound across multiple growth boundaries (4 -> 8 -> 16 -> 32).
    for(int i=0; i<3; ++i)
      q.pushBack(AiQueue::aiWait(uint64_t(100 + i)), nullptr);
    require(q.size()==3 && q.front()->i0==100, "initial 3 pushes preserve FIFO front");
    require(q.pop().i0==100, "first pop returns 100");
    require(q.pop().i0==101, "second pop returns 101");

    // Push 20 items while head != 0 to force wrapped resizes.
    for(int i=0; i<20; ++i)
      q.pushBack(AiQueue::aiWait(uint64_t(200 + i)), nullptr);
    require(q.size()==21, "wrapped growth preserves exact count");
    require(q.pop().i0==102, "first surviving item after wrapped resize");
    for(int i=0; i<20; ++i)
      require(q.pop().i0==200+i, "wrapped FIFO order preserved");
    require(q.size()==0 && q.front()==nullptr, "drained queue is empty");

    // 3. PushFront wraparound + interleaved PushBack.
    for(int i=1; i<=10; ++i)
      q.pushFront(AiQueue::aiWait(uint64_t(i)));
    q.pushBack(AiQueue::aiWait(999), nullptr);
    require(q.size()==11 && q.front()->i0==10, "pushFront places latest item at front");
    for(int i=10; i>=1; --i)
      require(q.pop().i0==i, "pushFront LIFO order preserved across resize");
    require(q.pop().i0==999, "trailing pushBack item preserved");
    require(q.size()==0, "queue drained cleanly");

    // 4. AI_LookAtNpc coalescing.
    auto* npcA = reinterpret_cast<Npc*>(uintptr_t(0x1000));
    auto* npcB = reinterpret_cast<Npc*>(uintptr_t(0x2000));
    q.pushBack(AiQueue::aiLookAtNpc(npcA), nullptr);
    q.pushBack(AiQueue::aiLookAtNpc(npcB), nullptr);
    require(q.size()==1 && q.front()->target==npcB, "consecutive AI_LookAtNpc coalesce to latest target");
    q.clear();
    require(q.size()==0 && q.front()==nullptr, "clear empties queue");

    // 5. removeActivity(), popPhysicsNoiseState(), queries, and onWldItemRemoved().
    auto* itemPtr = reinterpret_cast<Item*>(uintptr_t(0x3000));
    q.pushBack(AiQueue::aiWait(1), nullptr);
    q.pop(); // advance head non-zero before wrapping
    auto actA = AiQueue::aiWait(10);
    actA.activity = true;
    auto actB = AiQueue::aiStartState(42, 0, nullptr, nullptr, "");
    actB.physicsNoiseState = true;
    auto actC = AiQueue::aiUseItem(77);
    auto actD = AiQueue::aiGotoItem(*itemPtr);
    actD.activity = true;
    auto actE = AiQueue::aiOutput(*npcA, "hello", 55);
    q.pushBack(std::move(actA), nullptr);
    q.pushBack(std::move(actB), nullptr);
    q.pushBack(std::move(actC), nullptr);
    q.pushBack(std::move(actD), nullptr);
    q.pushBack(std::move(actE), nullptr);

    require(q.hasItemUse(), "hasItemUse detects AI_UseItem");
    require(q.hasMovement(), "hasMovement detects AI_GotoItem");
    require(q.aiOutputOrderId()==55, "aiOutputOrderId returns minimum output order");
    require(q.hasItemRefs() && q.itemRefCount()==1, "single AI_GotoItem increments itemRefCount to 1");

    q.onWldItemRemoved(*itemPtr);
    require(!q.hasItemRefs() && q.itemRefCount()==0, "onWldItemRemoved clears itemRefCount to 0");
    const auto poppedNoise = q.popPhysicsNoiseState();
    require(poppedNoise.act==AI_StartState && poppedNoise.func==42 && poppedNoise.physicsNoiseState,
            "popPhysicsNoiseState extracts matching state");
    require(q.popPhysicsNoiseState().act==AI_None, "second popPhysicsNoiseState returns AI_None");
    require(q.size()==4, "size decremented after popPhysicsNoiseState");

    q.removeActivity();
    require(q.size()==2, "removeActivity removes both activity items");
    require(!q.hasMovement(), "movement item removed with activity");
    require(q.pop().act==AI_UseItem, "first surviving item is AI_UseItem");
    const auto out = q.pop();
    require(out.act==AI_Output && out.i0==55 && out.s0=="hello", "second surviving item is AI_Output");
    require(q.size()==0, "all items popped");
    require(!q.hasItemRefs() && q.itemRefCount()==0, "drained queue keeps 0 item refs");

    // 6. nativeCombatOnly check.
    auto atk = AiQueue::aiAttack();
    atk.nativeCombatTarget = npcA;
    auto turn = AiQueue::aiTurnToNpc(npcA);
    turn.nativeCombatTarget = npcA;
    q.pushBack(std::move(atk), nullptr);
    q.pushBack(std::move(turn), nullptr);
    require(q.nativeCombatOnly(npcA), "nativeCombatOnly true for matching target");
    require(!q.nativeCombatOnly(npcB), "nativeCombatOnly false for different target");
    require(!q.nativeCombatOnly(nullptr), "nativeCombatOnly false for null target");
    require(!q.hasItemRefs() && q.itemRefCount()==0, "nativeCombatOnly actions hold 0 item refs");
    q.clear();

    // 7. Exhaustive hasItemRefs() / itemRefCount() checks across all mutation, coalesce, load, and removal paths.
    auto* itemA = reinterpret_cast<Item*>(uintptr_t(0x3000));
    auto* itemB = reinterpret_cast<Item*>(uintptr_t(0x4000));
    auto* itemC = reinterpret_cast<Item*>(uintptr_t(0x5000));

    // 7a. pushBack null vs non-null, and AI_LookAtNpc coalescing (null -> non-null -> non-null -> null).
    q.pushBack(AiQueue::aiWait(5), nullptr);
    require(!q.hasItemRefs() && q.itemRefCount()==0, "aiWait leaves itemRefCount at 0");
    q.pushBack(AiQueue::aiLookAtNpc(npcA), nullptr);
    require(!q.hasItemRefs() && q.itemRefCount()==0, "aiLookAtNpc with null item keeps 0 item refs");

    auto lookWithItemA = AiQueue::aiLookAtNpc(npcB);
    lookWithItemA.item = itemA;
    q.pushBack(std::move(lookWithItemA), nullptr);
    require(q.size()==2 && q.hasItemRefs() && q.itemRefCount()==1,
            "AI_LookAtNpc coalesce null -> non-null increments itemRefCount to 1");

    auto lookWithItemB = AiQueue::aiLookAtNpc(npcA);
    lookWithItemB.item = itemB;
    q.pushBack(std::move(lookWithItemB), nullptr);
    require(q.size()==2 && q.hasItemRefs() && q.itemRefCount()==1,
            "AI_LookAtNpc coalesce non-null -> non-null keeps itemRefCount at 1");

    q.pushBack(AiQueue::aiLookAtNpc(npcB), nullptr);
    require(q.size()==2 && !q.hasItemRefs() && q.itemRefCount()==0,
            "AI_LookAtNpc coalesce non-null -> null decrements itemRefCount to 0");

    // Fast skip when itemRefCount == 0 must preserve non-empty queue without touching elements.
    q.onWldItemRemoved(*itemA);
    require(q.size()==2 && !q.hasItemRefs() && q.itemRefCount()==0,
            "onWldItemRemoved fast-skip preserves queue when itemRefCount == 0");
    q.clear();
    require(!q.hasItemRefs() && q.itemRefCount()==0, "clear resets itemRefCount to 0");

    // 7b. pushFront + pop across wraparound.
    q.pushBack(AiQueue::aiWait(1), nullptr);
    q.pop(); // head != 0
    q.pushFront(AiQueue::aiGotoItem(*itemA));
    q.pushFront(AiQueue::aiWait(2));
    q.pushFront(AiQueue::aiTakeItem(*itemB));
    q.pushBack(AiQueue::aiGotoItem(*itemC), nullptr);
    require(q.size()==4 && q.hasItemRefs() && q.itemRefCount()==3,
            "pushFront + pushBack track exact itemRefCount across wraparound");
    require(q.pop().item==itemB && q.itemRefCount()==2, "pop non-null decrements itemRefCount (3 -> 2)");
    require(q.pop().item==nullptr && q.itemRefCount()==2, "pop null leaves itemRefCount unchanged (2)");
    require(q.pop().item==itemA && q.itemRefCount()==1, "pop non-null decrements itemRefCount (2 -> 1)");
    require(q.pop().item==itemC && q.itemRefCount()==0 && !q.hasItemRefs(),
            "pop last non-null drops itemRefCount to 0");

    // 7c. removeActivity() with mixed activity/non-activity and null/non-null items.
    auto a1 = AiQueue::aiGotoItem(*itemA);
    a1.activity = true;
    auto a2 = AiQueue::aiWait(7);
    a2.activity = true;
    auto a3 = AiQueue::aiTakeItem(*itemB); // non-activity
    auto a4 = AiQueue::aiTakeItem(*itemC);
    a4.activity = true;
    q.pushBack(std::move(a1), nullptr);
    q.pushBack(std::move(a2), nullptr);
    q.pushBack(std::move(a3), nullptr);
    q.pushBack(std::move(a4), nullptr);
    require(q.itemRefCount()==3, "4 actions with 3 item refs");
    q.removeActivity();
    require(q.size()==1 && q.hasItemRefs() && q.itemRefCount()==1,
            "removeActivity decrements only removed activity item refs (3 -> 1)");
    require(q.pop().item==itemB && !q.hasItemRefs() && q.itemRefCount()==0,
            "surviving non-activity item ref preserved and popped cleanly");

    // 7d. popPhysicsNoiseState() with null vs non-null item.
    auto nNull = AiQueue::aiStartState(10, 0, nullptr, nullptr, "");
    nNull.physicsNoiseState = true;
    q.pushBack(AiQueue::aiGotoItem(*itemA), nullptr);
    q.pushBack(std::move(nNull), nullptr);
    require(q.itemRefCount()==1, "1 item ref before null-item noise pop");
    require(q.popPhysicsNoiseState().act==AI_StartState, "popped null-item noise state");
    require(q.itemRefCount()==1 && q.hasItemRefs(), "null-item noise pop leaves itemRefCount unchanged");

    auto nWithItem = AiQueue::aiStartState(11, 0, nullptr, nullptr, "");
    nWithItem.physicsNoiseState = true;
    nWithItem.item              = itemB;
    q.pushBack(std::move(nWithItem), nullptr);
    require(q.itemRefCount()==2, "2 item refs before item-bearing noise pop");
    const auto poppedWithItem = q.popPhysicsNoiseState();
    require(poppedWithItem.act==AI_StartState && poppedWithItem.item==itemB,
            "popped item-bearing noise state");
    require(q.itemRefCount()==1 && q.hasItemRefs(), "item-bearing noise pop decrements itemRefCount (2 -> 1)");
    require(q.popPhysicsNoiseState().act==AI_None && q.itemRefCount()==1,
            "no-op popPhysicsNoiseState preserves itemRefCount");
    q.clear();
    require(q.itemRefCount()==0 && !q.hasItemRefs(), "clear resets itemRefCount to 0");

    // 7e. onWldItemRemoved() with multiple matching & non-matching refs across wrapped ring buffer.
    q.pushBack(AiQueue::aiWait(1), nullptr);
    q.pushBack(AiQueue::aiWait(2), nullptr);
    q.pop();
    q.pop(); // head == 2
    q.pushBack(AiQueue::aiGotoItem(*itemA), nullptr);
    q.pushBack(AiQueue::aiTakeItem(*itemB), nullptr);
    q.pushBack(AiQueue::aiTakeItem(*itemA), nullptr);
    q.pushFront(AiQueue::aiGotoItem(*itemA));
    q.pushBack(AiQueue::aiGotoItem(*itemB), nullptr);
    require(q.size()==5 && q.itemRefCount()==5 && q.hasItemRefs(),
            "wrapped queue holds 3x itemA + 2x itemB");

    q.onWldItemRemoved(*itemC);
    require(q.itemRefCount()==5 && q.hasItemRefs(), "unrelated item removal preserves all 5 item refs");

    q.onWldItemRemoved(*itemA);
    require(q.size()==5 && q.itemRefCount()==2 && q.hasItemRefs(),
            "removing itemA clears all 3 itemA refs and leaves 2x itemB");
    q.onWldItemRemoved(*itemA);
    require(q.itemRefCount()==2 && q.hasItemRefs(), "repeat removal of itemA is idempotent");

    q.onWldItemRemoved(*itemB);
    require(q.size()==5 && q.itemRefCount()==0 && !q.hasItemRefs(),
            "removing itemB clears remaining 2 refs and drops hasItemRefs to false");
    for(size_t i=0; i<5; ++i)
      require(q.pop().item==nullptr, "all cleared actions have item == nullptr");

    // 7f. clear() and load() reset itemRefs to 0 (no AI_GoToPoint so World storage is never read).
    alignas(World) unsigned char rawWorldStorage[sizeof(World)]{};
    const auto& dummyWorld = *reinterpret_cast<const World*>(rawWorldStorage);
    AiQueue srcQueue;
    srcQueue.pushBack(AiQueue::aiWait(12), nullptr);
    srcQueue.pushBack(AiQueue::aiGotoItem(*itemA), nullptr);
    require(srcQueue.itemRefCount()==1, "srcQueue holds 1 item ref prior to save");

    std::vector<uint8_t> bytes;
    {
      Tempest::MemWriter writer(bytes);
      Serialize          fout(writer);
      fout.setEntry("aiqueue");
      srcQueue.save(fout, dummyWorld);
    }

    q.pushBack(AiQueue::aiGotoItem(*itemA), nullptr);
    q.pushBack(AiQueue::aiTakeItem(*itemB), nullptr);
    require(q.itemRefCount()==2 && q.hasItemRefs(), "destination queue holds 2 refs before load()");
    {
      Tempest::MemReader reader(bytes);
      Serialize          fin(reader);
      require(fin.setEntry("aiqueue"), "saved aiqueue entry exists");
      q.load(fin, dummyWorld);
    }
    require(q.size()==2 && q.itemRefCount()==0 && !q.hasItemRefs(),
            "AiQueue::load clears prior itemRefs to 0 (restored later by Npc::postValidate)");
    require(q.pop().act==AI_Wait, "loaded first action is AI_Wait");
    const auto loadedGoto = q.pop();
    require(loadedGoto.act==AI_GotoItem && loadedGoto.item==nullptr,
            "loaded AI_GotoItem has item == nullptr until postValidate");
    q.clear();
    require(q.size()==0 && q.itemRefCount()==0 && !q.hasItemRefs(), "final clear keeps 0 item refs");

    // 8. AI_GoToPoint exact-point metadata, saveLazy/loadLazy, SavedGuardCommand activity restoration,
    //    and AI_PrintScreen extended fields (point == nullptr never dereferences World::wmatrix).
    {
      AiQueue::AiAction extWalk;
      extWalk.act = AI_GoToPoint;
      extWalk.i1  = AiQueue::AiAction::ExternalPointWalk;
      require(extWalk.hasExactPoint(), "ExternalPointWalk AI_GoToPoint reports hasExactPoint()");

      AiQueue::AiAction guardWalk;
      guardWalk.act      = AI_GoToPoint;
      guardWalk.i1       = AiQueue::AiAction::SavedGuardCommand;
      guardWalk.s0       = "GUARD_POST";
      guardWalk.activity = true;
      require(guardWalk.hasExactPoint(), "SavedGuardCommand AI_GoToPoint with non-empty s0 reports hasExactPoint()");

      AiQueue::AiAction plainWalk;
      plainWalk.act = AI_GoToPoint;
      require(!plainWalk.hasExactPoint(), "plain AI_GoToPoint reports !hasExactPoint()");

      AiQueue::AiAction guardAlign = AiQueue::aiAlignToFp();
      guardAlign.i1       = AiQueue::AiAction::SavedGuardCommand;
      guardAlign.activity = true;

      AiQueue::AiAction printAct = AiQueue::aiPrintScreen(3, "FONT_OLD_10_WHITE.TGA", 10, 20, "hello");

      auto srcLazy = std::make_unique<AiQueue>();
      srcLazy->pushBack(std::move(extWalk), nullptr);
      srcLazy->pushBack(std::move(guardWalk), nullptr);
      srcLazy->pushBack(std::move(plainWalk), nullptr);
      srcLazy->pushBack(std::move(guardAlign), nullptr);
      srcLazy->pushBack(std::move(printAct), nullptr);

      std::unique_ptr<AiQueue> emptyLazy;
      std::vector<uint8_t>     lazyBytes;
      {
        Tempest::MemWriter writer(lazyBytes);
        Serialize          fout(writer);
        fout.setEntry("lazy_empty");
        AiQueue::saveLazy(emptyLazy, fout, dummyWorld);
        fout.setEntry("lazy_full");
        AiQueue::saveLazy(srcLazy, fout, dummyWorld);
      }

      std::unique_ptr<AiQueue> loadedEmpty = std::make_unique<AiQueue>();
      loadedEmpty->pushBack(AiQueue::aiWait(9), nullptr);
      std::unique_ptr<AiQueue> loadedFull;
      {
        Tempest::MemReader reader(lazyBytes);
        Serialize          fin(reader);
        require(fin.setEntry("lazy_empty"), "lazy_empty entry exists");
        AiQueue::loadLazy(loadedEmpty, fin, dummyWorld);
        require(fin.setEntry("lazy_full"), "lazy_full entry exists");
        AiQueue::loadLazy(loadedFull, fin, dummyWorld);
      }

      require(!loadedEmpty, "loadLazy resets destination unique_ptr when saved count == 0");
      require(loadedFull && loadedFull->size()==5, "loadLazy restores all 5 actions");

      const auto r0 = loadedFull->pop();
      require(r0.act==AI_GoToPoint && r0.point==nullptr && r0.i1==AiQueue::AiAction::ExternalPointWalk && !r0.activity,
              "ExternalPointWalk with null point round-trips without touching World");
      const auto r1 = loadedFull->pop();
      require(r1.act==AI_GoToPoint && r1.point==nullptr && r1.i1==AiQueue::AiAction::SavedGuardCommand &&
              r1.s0=="GUARD_POST" && r1.activity,
              "SavedGuardCommand AI_GoToPoint restores activity flag and s0");
      const auto r2 = loadedFull->pop();
      require(r2.act==AI_GoToPoint && r2.point==nullptr && r2.i1==0 && !r2.activity,
              "plain AI_GoToPoint preserves i1==0 and activity==false");
      const auto r3 = loadedFull->pop();
      require(r3.act==AI_AlignToFp && r3.i1==AiQueue::AiAction::SavedGuardCommand && r3.activity,
              "SavedGuardCommand AI_AlignToFp restores activity==true");
      const auto r4 = loadedFull->pop();
      require(r4.act==AI_PrintScreen && r4.i0==10 && r4.i1==20 && r4.s0=="hello" &&
              r4.i2==3 && r4.s1=="FONT_OLD_10_WHITE.TGA" && !r4.activity,
              "AI_PrintScreen restores all base and extended fields");
    }

    std::printf("AiQueue ring-buffer contracts passed\n");
    return 0;
    }
  catch(const std::exception& e) {
    std::fprintf(stderr, "FAIL: %s\n", e.what());
    return 1;
    }
  }
