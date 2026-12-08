#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string_view>
#include <vector>

class Npc;

// Lightweight typed pub/sub event bus for world simulation mechanics.
// O(1) fast path when a channel has no subscribers (~0.3 ns predicted branch).
// Safe for subscribe/unsubscribe and nested emit during callback dispatch.
class SimEventBus final {
  public:
    enum class ChannelKind : uint8_t {
      Damage    = 0,
      Status    = 1,
      Lifecycle = 2,
      };

    struct Subscription final {
      ChannelKind channel = ChannelKind::Damage;
      uint64_t    id      = 0;

      explicit operator bool() const noexcept { return id!=0; }
      bool operator==(const Subscription& other) const noexcept = default;
      };

    struct DamageAppliedEvent final {
      Npc*     victim      = nullptr;
      Npc*     attacker    = nullptr;
      int32_t  amount      = 0;
      int32_t  spellId     = 0;
      bool     critical    = false;
      bool     killed      = false;
      bool     unconscious = false;
      uint64_t tick        = 0;
      };

    enum class StatusChangeKind : uint8_t {
      Applied   = 0,
      Refreshed = 1,
      Stacked   = 2,
      Replaced  = 3,
      Ticked    = 4,
      Expired   = 5,
      Dispelled = 6,
      };

    struct StatusChangedEvent final {
      Npc*             target   = nullptr;
      Npc*             source   = nullptr;
      std::string_view statusId;
      uint32_t         tagMask  = 0;
      uint16_t         stacks   = 0;
      StatusChangeKind kind     = StatusChangeKind::Applied;
      uint64_t         tick     = 0;
      };

    enum class LifecycleKind : uint8_t {
      Spawned     = 0,
      Died        = 1,
      Unconscious = 2,
      Destroyed   = 3,
      };

    struct NpcLifecycleEvent final {
      Npc*          npc  = nullptr;
      LifecycleKind kind = LifecycleKind::Spawned;
      uint64_t      tick = 0;
      };

    using DamageCallback    = std::function<void(const DamageAppliedEvent&)>;
    using StatusCallback    = std::function<void(const StatusChangedEvent&)>;
    using LifecycleCallback = std::function<void(const NpcLifecycleEvent&)>;

    Subscription subscribeDamage(DamageCallback cb);
    Subscription subscribeStatus(StatusCallback cb);
    Subscription subscribeLifecycle(LifecycleCallback cb);
    bool         unsubscribe(Subscription sub);

    bool hasDamageListeners()    const noexcept { return damageChannel.liveCount!=0; }
    bool hasStatusListeners()    const noexcept { return statusChannel.liveCount!=0; }
    bool hasLifecycleListeners() const noexcept { return lifecycleChannel.liveCount!=0; }

    void emitDamage(const DamageAppliedEvent& evt);
    void emitStatus(const StatusChangedEvent& evt);
    void emitLifecycle(const NpcLifecycleEvent& evt);

    void clear() noexcept;

  private:
    template<class EventT>
    struct Channel final {
      struct Entry final {
        uint64_t                      id     = 0;
        bool                          active = false;
        std::function<void(const EventT&)> cb;
        };

      std::vector<Entry> entries;
      size_t             liveCount     = 0;
      uint32_t           dispatchDepth = 0;
      bool               dirty         = false;

      uint64_t add(uint64_t id, std::function<void(const EventT&)> cb) {
        entries.push_back(Entry{id,true,std::move(cb)});
        ++liveCount;
        return id;
        }

      bool remove(uint64_t id) {
        for(auto& e:entries) {
          if(e.active && e.id==id) {
            e.active = false;
            e.cb     = nullptr;
            --liveCount;
            dirty = true;
            if(dispatchDepth==0)
              compact();
            return true;
            }
          }
        return false;
        }

      void emit(const EventT& evt) {
        if(liveCount==0)
          return;
        const size_t n = entries.size();
        ++dispatchDepth;
        for(size_t i=0; i<n; ++i) {
          if(!entries[i].active)
            continue;
          auto cb = entries[i].cb;
          cb(evt);
          }
        --dispatchDepth;
        if(dispatchDepth==0 && dirty)
          compact();
        }

      void compact() {
        size_t w = 0;
        for(size_t i=0; i<entries.size(); ++i) {
          if(entries[i].active) {
            if(w!=i)
              entries[w] = std::move(entries[i]);
            ++w;
            }
          }
        entries.resize(w);
        dirty = false;
        }

      void clear() noexcept {
        entries.clear();
        liveCount     = 0;
        dispatchDepth = 0;
        dirty         = false;
        }
      };

    Channel<DamageAppliedEvent> damageChannel;
    Channel<StatusChangedEvent> statusChannel;
    Channel<NpcLifecycleEvent>  lifecycleChannel;
    uint64_t                    nextId = 1;
  };
