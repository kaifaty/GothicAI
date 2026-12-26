#pragma once

#include <unordered_set>
#include <utility>
#include <vector>

#include "modkit/entityid.h"
#include "world/objects/npc.h"
#include "world/world.h"

// Deaths in the world since the last drain: feeds the director's news (npc_died, storyworld.h)
// and trigger events (storytriggers.h). The bridge records deaths in O(1) via GameHost::onNpcDied
// (`noteDeath`) and drains them on tick (`drain`) via O(1) EntityId lookup. `look(World&)` remains
// for standalone callers/tests; the dead of a world that was just loaded are not news.
class DeathScan final {
  public:
    struct Death final {
      Npc* npc    = nullptr;
      Npc* killer = nullptr;  // whose hit was the last, if anybody's
      };

    bool noteDeath(const Npc& npc, const Npc* killer) {
      if(npc.isPlayer())
        return false;
      const auto id = npc.entityId();
      if(!id.valid() || !dead.insert(id).second)
        return false;
      pending.push_back(Pending{id, killer!=nullptr ? killer->entityId() : modkit::EntityId{}});
      return true;
      }

    bool hasPending() const { return !pending.empty(); }

    std::vector<Death> drain(World& world) {
      std::vector<Death> ret;
      if(pending.empty())
        return ret;
      ret.reserve(pending.size());
      auto queued = std::exchange(pending,{});
      for(const auto& item : queued) {
        Npc* n = world.findNpcByEntityId(item.npcId);
        if(n==nullptr || !n->isDead() || n->isPlayer())
          continue;
        Npc* by = item.killerId.valid() ? world.findNpcByEntityId(item.killerId) : nullptr;
        ret.push_back(Death{n,by});
        }
      return ret;
      }

    std::vector<Death> look(World& world) {
      std::vector<Death> ret;
      for(uint32_t i=0; i<world.npcCount(); ++i) {
        Npc* n = world.npcById(i);
        if(n==nullptr || !n->isDead() || n->isPlayer() || !dead.insert(n->entityId()).second || !primed)
          continue;
        ret.push_back(Death{n,n->lastHitBy()});
        }
      primed = true;
      return ret;
      }

    bool isPrimed() const { return primed; }

    // a load or a new world: its dead are not news
    void clear() {
      dead.clear();
      pending.clear();
      primed = false;
      }

  private:
    struct Pending final {
      modkit::EntityId npcId;
      modkit::EntityId killerId;
      };

    std::unordered_set<modkit::EntityId> dead;    // deaths already known (EntityId avoids pointer ABA)
    std::vector<Pending>                 pending; // push-notified deaths waiting for tick drain
    bool                                 primed = false;
  };
