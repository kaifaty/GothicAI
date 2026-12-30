// Headless asset-free contract test and paired 1k/10k CI benchmark for
// lazy Inventory::EquipState & ExtraSlots optimization (zero Gothic II data, zero GPU/window).

#include "commandline.h"
#include "game/gamerules.h"
#include "game/gamesession.h"
#include "game/inventory.h"
#include "game/rpgvocabulary.h"
#include "game/serialize.h"
#include "gothic.h"
#include "graphics/effect.h"
#include "graphics/itemview.h"
#include "graphics/visualfx.h"
#include "modkit/contentregistry.h"
#include "modkit/modgamerules.h"
#include "records/definitions.h"
#include "resources.h"
#include "world/chunkresidency.h"
#include "world/objects/interactive.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/records/liveinstances.h"
#include "world/residentdistrict_internal.h"
#include "world/world.h"
#include "world_placement_fixture.h"
#include "worldchunks.h"

#include <Tempest/MemReader>
#include <Tempest/MemWriter>
#include <Tempest/Pixmap>

#include <miniz.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <future>
#include <limits>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <malloc.h>
#include <random>
#else
#include <unistd.h>
#endif

namespace fs = std::filesystem;

#if defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define GOTHIC_INVENTORY_LAZY_HAS_ASAN 1
#  endif
#endif
#if !defined(GOTHIC_INVENTORY_LAZY_HAS_ASAN) && defined(__SANITIZE_ADDRESS__)
#  define GOTHIC_INVENTORY_LAZY_HAS_ASAN 1
#endif
#if !defined(GOTHIC_INVENTORY_LAZY_HAS_ASAN)
#  define GOTHIC_INVENTORY_LAZY_HAS_ASAN 0
#endif

namespace {

constexpr bool kCanCountAllocs = (GOTHIC_INVENTORY_LAZY_HAS_ASAN == 0);

#if !GOTHIC_INVENTORY_LAZY_HAS_ASAN
struct AllocTrackerState final {
  bool     active = false;
  uint64_t count  = 0;
  uint64_t bytes  = 0;
  };

thread_local AllocTrackerState g_allocTracker{};

void* trackedMallocNoThrow(std::size_t size) noexcept {
  if(size == 0)
    size = 1;
  void* p = std::malloc(size);
  if(p != nullptr && g_allocTracker.active) {
    ++g_allocTracker.count;
    g_allocTracker.bytes += uint64_t(size);
    }
  return p;
  }

void* trackedMalloc(std::size_t size) {
  void* p = trackedMallocNoThrow(size);
  if(p == nullptr)
    throw std::bad_alloc();
  return p;
  }

void* trackedAlignedMallocNoThrow(std::size_t size, std::align_val_t al) noexcept {
  if(size == 0)
    size = 1;
  const std::size_t align = std::max(static_cast<std::size_t>(al), sizeof(void*));
  if(size > std::numeric_limits<std::size_t>::max() - align + 1u)
    return nullptr;
  const std::size_t padded = ((size + align - 1u) / align) * align;
#if defined(_WIN32)
  void* p = _aligned_malloc(padded, align);
#else
  void* p = std::aligned_alloc(align, padded);
#endif
  if(p != nullptr && g_allocTracker.active) {
    ++g_allocTracker.count;
    g_allocTracker.bytes += uint64_t(size);
    }
  return p;
  }

void* trackedAlignedMalloc(std::size_t size, std::align_val_t al) {
  void* p = trackedAlignedMallocNoThrow(size, al);
  if(p == nullptr)
    throw std::bad_alloc();
  return p;
  }

void trackedFree(void* ptr) noexcept {
  std::free(ptr);
  }

void trackedAlignedFree(void* ptr) noexcept {
#if defined(_WIN32)
  _aligned_free(ptr);
#else
  std::free(ptr);
#endif
  }

struct ScopedAllocCounter final {
  uint64_t& outCount;
  uint64_t& outBytes;

  ScopedAllocCounter(uint64_t& countDst, uint64_t& bytesDst) noexcept
    : outCount(countDst), outBytes(bytesDst) {
    g_allocTracker.count = 0;
    g_allocTracker.bytes = 0;
    std::atomic_signal_fence(std::memory_order_acq_rel);
    g_allocTracker.active = true;
    }

  ~ScopedAllocCounter() noexcept {
    g_allocTracker.active = false;
    std::atomic_signal_fence(std::memory_order_acq_rel);
    outCount = g_allocTracker.count;
    outBytes = g_allocTracker.bytes;
    }

  ScopedAllocCounter(const ScopedAllocCounter&)            = delete;
  ScopedAllocCounter& operator=(const ScopedAllocCounter&) = delete;
  };
#else
struct ScopedAllocCounter final {
  uint64_t& outCount;
  uint64_t& outBytes;

  ScopedAllocCounter(uint64_t& countDst, uint64_t& bytesDst) noexcept
    : outCount(countDst), outBytes(bytesDst) {
    outCount = 0;
    outBytes = 0;
    }

  ~ScopedAllocCounter() noexcept = default;
  ScopedAllocCounter(const ScopedAllocCounter&)            = delete;
  ScopedAllocCounter& operator=(const ScopedAllocCounter&) = delete;
  };
#endif

} // namespace

#if !GOTHIC_INVENTORY_LAZY_HAS_ASAN
void* operator new(std::size_t size) { return trackedMalloc(size); }
void* operator new[](std::size_t size) { return trackedMalloc(size); }
void* operator new(std::size_t size, const std::nothrow_t&) noexcept { return trackedMallocNoThrow(size); }
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept { return trackedMallocNoThrow(size); }
void* operator new(std::size_t size, std::align_val_t al) { return trackedAlignedMalloc(size, al); }
void* operator new[](std::size_t size, std::align_val_t al) { return trackedAlignedMalloc(size, al); }
void* operator new(std::size_t size, std::align_val_t al, const std::nothrow_t&) noexcept {
  return trackedAlignedMallocNoThrow(size, al);
  }
void* operator new[](std::size_t size, std::align_val_t al, const std::nothrow_t&) noexcept {
  return trackedAlignedMallocNoThrow(size, al);
  }

void operator delete(void* ptr) noexcept { trackedFree(ptr); }
void operator delete[](void* ptr) noexcept { trackedFree(ptr); }
void operator delete(void* ptr, std::size_t) noexcept { trackedFree(ptr); }
void operator delete[](void* ptr, std::size_t) noexcept { trackedFree(ptr); }
void operator delete(void* ptr, const std::nothrow_t&) noexcept { trackedFree(ptr); }
void operator delete[](void* ptr, const std::nothrow_t&) noexcept { trackedFree(ptr); }
void operator delete(void* ptr, std::align_val_t) noexcept { trackedAlignedFree(ptr); }
void operator delete[](void* ptr, std::align_val_t) noexcept { trackedAlignedFree(ptr); }
void operator delete(void* ptr, std::size_t, std::align_val_t) noexcept { trackedAlignedFree(ptr); }
void operator delete[](void* ptr, std::size_t, std::align_val_t) noexcept { trackedAlignedFree(ptr); }
void operator delete(void* ptr, std::align_val_t, const std::nothrow_t&) noexcept { trackedAlignedFree(ptr); }
void operator delete[](void* ptr, std::align_val_t, const std::nothrow_t&) noexcept { trackedAlignedFree(ptr); }
#endif

namespace {

int failCount = 0;

void expect(bool cond, const char* what, int line) {
  if(cond)
    return;
  std::fprintf(stderr, "FAIL line %d: %s\n", line, what);
  ++failCount;
  }

#define CHECK(expr) expect(bool(expr), #expr, __LINE__)

template <class T>
inline void doNotOptimize(const T& value) {
#if defined(__clang__) || defined(__GNUC__)
  asm volatile("" : : "g"(&value) : "memory");
#else
  std::atomic_signal_fence(std::memory_order_seq_cst);
  (void)value;
#endif
  }

// ============================================================================
// Baseline Pre-Optimization Inline Inventory Oracle (288 B on LP64 x86_64)
// ============================================================================

class BaselineInlineInventory final {
  public:
    BaselineInlineInventory() = default;
    BaselineInlineInventory(BaselineInlineInventory&&) noexcept = default;
    BaselineInlineInventory& operator=(BaselineInlineInventory&& other) noexcept {
      if(this == &other)
        return *this;
      items         = std::move(other.items);
      sorted        = std::exchange(other.sorted, false);
      armor         = std::exchange(other.armor, nullptr);
      belt          = std::exchange(other.belt, nullptr);
      amulet        = std::exchange(other.amulet, nullptr);
      ringL         = std::exchange(other.ringL, nullptr);
      ringR         = std::exchange(other.ringR, nullptr);
      melee         = std::exchange(other.melee, nullptr);
      range         = std::exchange(other.range, nullptr);
      shield        = std::exchange(other.shield, nullptr);
      for(size_t i = 0; i < 8; ++i)
        numslot[i] = std::exchange(other.numslot[i], nullptr);
      active = nullptr;
      if(other.active == &other.melee)
        active = &melee;
      else if(other.active == &other.range)
        active = &range;
      else {
        for(size_t i = 0; i < 8; ++i)
          if(other.active == &other.numslot[i]) {
            active = &numslot[i];
            break;
            }
        }
      other.active  = nullptr;
      mdlSlots      = std::move(other.mdlSlots);
      ammotSlot     = std::move(other.ammotSlot);
      stateSlot     = std::move(other.stateSlot);
      curItem       = std::exchange(other.curItem, 0);
      stateItem     = std::exchange(other.stateItem, 0);
      changeVersion = std::exchange(other.changeVersion, 1u);
      return *this;
      }
    ~BaselineInlineInventory() = default;

    bool     isEmpty() const { return items.empty() && active == nullptr; }
    uint32_t version() const { return changeVersion; }

    Item*       currentArmor() { return armor; }
    Item*       currentMeleeWeapon() { return melee; }
    Item*       currentRangedWeapon() { return range; }
    Item*       currentShield() { return shield; }
    Item*       currentSpell(uint8_t s) { return numslot[s]; }
    const Item* currentSpell(uint8_t s) const { return numslot[s]; }
    Item*       activeWeapon() { return active != nullptr ? *active : nullptr; }
    const Item* activeWeapon() const { return active != nullptr ? *active : nullptr; }
    uint8_t     currentSpellSlot() const {
      for(uint8_t i = 0; i < 8; ++i)
        if(active == &numslot[i])
          return static_cast<uint8_t>(3u + i);
      return Item::NSLOT;
      }
    bool        hasStateItem() const { return stateSlot.item != nullptr || stateItem != 0; }
    const Item* slotItem(std::string_view slot) const {
      for(const auto& i : mdlSlots)
        if(i.slot == slot)
          return i.item;
      return nullptr;
      }
    const Item* stateSlotItem() const { return stateSlot.item; }

    Item* addItem(std::unique_ptr<Item>&& p) {
      if(p == nullptr)
        return nullptr;
      sorted = false;
      ++changeVersion;
      const auto cls = p->clsId();
      p->clearView();
      for(auto& i : items) {
        if(i->clsId() == cls && modkit::ItemInstanceProps::canStack(i->props(), p->props())) {
          i->setCount(i->count() + p->count());
          if(i->handle().owner != p->handle().owner || i->handle().owner_guild != p->handle().owner_guild) {
            auto& dst = i->mutableHandle();
            dst.owner       = p->handle().owner;
            dst.owner_guild = p->handle().owner_guild;
            }
          return i.get();
          }
        }
      items.emplace_back(std::move(p));
      return items.back().get();
      }

    Item* addItem(size_t itemSymbol, size_t count, World& owner) {
      if(count == 0)
        return nullptr;
      const modkit::ItemArchetype* arch = nullptr;
      if(itemSymbol <= std::numeric_limits<uint32_t>::max())
        arch = owner.contentRegistry().findItemByRuntimeId(uint32_t(itemSymbol));
      sorted = false;
      ++changeVersion;
      const bool stackable = (arch == nullptr) ? true : arch->stackable;
      const modkit::ItemInstanceProps* defProps =
          (arch != nullptr && arch->defaultProps.has_value() && !arch->defaultProps->empty())
              ? &(*arch->defaultProps)
              : nullptr;
      if(stackable) {
        for(auto& i : items) {
          if(i->clsId() == itemSymbol && modkit::ItemInstanceProps::canStack(i->props(), defProps)) {
            i->setCount(i->count() + count);
            return i.get();
            }
          }
        }
      if(!stackable && count > 1) {
        Item* last = nullptr;
        for(size_t n = 0; n < count; ++n) {
          auto ptr = std::make_unique<Item>(owner, itemSymbol, Item::T_Inventory);
          ptr->setCount(1);
          if(defProps != nullptr)
            ptr->setProps(*defProps);
          ptr->mutableProps().unique = true;
          items.emplace_back(std::move(ptr));
          last = items.back().get();
          }
        return last;
        }
      auto ptr = std::make_unique<Item>(owner, itemSymbol, Item::T_Inventory);
      ptr->setCount(count);
      if(defProps != nullptr)
        ptr->setProps(*defProps);
      if(!stackable)
        ptr->mutableProps().unique = true;
      items.emplace_back(std::move(ptr));
      return items.back().get();
      }

    Item* findByClass(size_t cls) {
      for(auto& i : items)
        if(i->clsId() == cls)
          return i.get();
      return nullptr;
      }

    Item* itemByIndex(uint32_t idx) const {
      return idx < items.size() ? items[idx].get() : nullptr;
      }

    uint32_t indexOf(const Item* it) const {
      if(it == nullptr)
        return uint32_t(-1);
      for(size_t i = 0; i < items.size(); ++i)
        if(items[i].get() == it)
          return uint32_t(i);
      return uint32_t(-1);
      }

    bool use(size_t cls, Npc& owner, uint8_t slotHint, bool force) {
      Item* it = findByClass(cls);
      if(it == nullptr)
        return false;
      auto& itData   = it->handle();
      auto  mainflag = ItmFlags(itData.main_flag);
      auto  flag     = ItmFlags(itData.flags);
      if(flag & ITM_SHIELD)
        return setSlot(shield, it, owner, force);
      if(mainflag & ITM_CAT_NF)
        return setSlot(melee, it, owner, force);
      if(mainflag & ITM_CAT_FF)
        return setSlot(range, it, owner, force);
      if(mainflag & ITM_CAT_RUNE) {
        if(it->isEquipped() && slotHint == it->slot())
          return false;
        if(it->isEquipped())
          unequip(it, owner);
        return equipNumSlot(it, slotHint, owner, force);
        }
      if(mainflag & ITM_CAT_ARMOR)
        return setSlot(armor, it, owner, force);
      if(flag & ITM_BELT)
        return setSlot(belt, it, owner, force);
      if(flag & ITM_AMULET)
        return setSlot(amulet, it, owner, force);
      if(flag & ITM_RING) {
        if(ringL == nullptr)
          return setSlot(ringL, it, owner, force);
        if(ringR == nullptr)
          return setSlot(ringR, it, owner, force);
        return false;
        }
      setCurrentItem(it->clsId());
      return true;
      }

    bool equip(size_t cls, Npc& owner, bool force) {
      Item* it = findByClass(cls);
      if(it == nullptr || it->isEquipped())
        return false;
      return use(cls, owner, Item::NSLOT, force);
      }

    void unequip(Item* it, Npc& owner) {
      if(armor == it)  { setSlot(armor,  nullptr, owner, false); return; }
      if(belt == it)   { setSlot(belt,   nullptr, owner, false); return; }
      if(amulet == it) { setSlot(amulet, nullptr, owner, false); return; }
      if(ringL == it)  { setSlot(ringL,  nullptr, owner, false); return; }
      if(ringR == it)  { setSlot(ringR,  nullptr, owner, false); return; }
      if(melee == it)  { setSlot(melee,  nullptr, owner, false); return; }
      if(range == it)  { setSlot(range,  nullptr, owner, false); return; }
      if(shield == it) { setSlot(shield, nullptr, owner, false); return; }
      for(auto& i : numslot)
        if(i == it)
          setSlot(i, nullptr, owner, false);
      }

    void unequipWeapons(GameRules&, Npc& owner) {
      setSlot(melee,  nullptr, owner, false);
      setSlot(range,  nullptr, owner, false);
      setSlot(shield, nullptr, owner, false);
      }

    void unequipArmor(GameRules&, Npc& owner) {
      setSlot(armor, nullptr, owner, false);
      }

    void switchActiveWeaponFist() {
      if(active == &melee)
        active = nullptr;
      else
        active = &melee;
      }

    void switchActiveWeapon(Npc& owner, uint8_t slot) {
      if(active != nullptr && *active != nullptr)
        applyWeaponStats(owner, **active, -1);
      active = nullptr;
      if(slot == Item::NSLOT)
        return;
      Item** next = nullptr;
      if(slot == 1)
        next = &melee;
      if(slot == 2)
        next = &range;
      if(3 <= slot && slot <= 10)
        next = &numslot[slot - 3];
      if(next == active)
        return;
      if(next != nullptr && *next != nullptr)
        active = next;
      if(active != nullptr && *active != nullptr)
        applyWeaponStats(owner, **active, 1);
      }

    void switchActiveSpell(int32_t spell, Npc& owner) {
      for(uint8_t i = 0; i < 8; ++i) {
        auto s = numslot[i];
        if(s != nullptr && s->isSpellOrRune() && s->spellId() == spell) {
          switchActiveWeapon(owner, static_cast<uint8_t>(i + 3u));
          updateRuneView(owner);
          return;
          }
        }
      for(auto& i : items) {
        if(i->spellId() == spell) {
          setSlot(numslot[0], i.get(), owner, true);
          switchActiveWeapon(owner, 3);
          updateRuneView(owner);
          return;
          }
        }
      }

    void updateArmorView(Npc& owner) {
      if(armor == nullptr)
        return;

      auto& itData = armor->handle();
      auto  flag   = ItmFlags(itData.main_flag);
      if(flag & ITM_CAT_ARMOR)
        owner.updateArmor();
      }

    void updateSwordView(Npc& owner) {
      const auto* residency       = owner.world().chunkResidency();
      const auto  texturePosition = owner.position();
      Resources::TextureLoadScope textureLoadScope(!owner.isPlayer() && residency &&
          residency->textureDistance(ChunkId::fromPosition(texturePosition.x, texturePosition.z)) > 2);
      if(melee == nullptr) {
        owner.setSword(ItemView());
        return;
        }

      auto vbody = ItemView(owner.world(), melee->handle());
      owner.setSword(std::move(vbody));
      }

    void updateBowView(Npc& owner) {
      const auto* residency       = owner.world().chunkResidency();
      const auto  texturePosition = owner.position();
      Resources::TextureLoadScope textureLoadScope(!owner.isPlayer() && residency &&
          residency->textureDistance(ChunkId::fromPosition(texturePosition.x, texturePosition.z)) > 2);
      if(range == nullptr) {
        owner.setRangedWeapon(ItemView());
        return;
        }

      auto flag = range->mainFlag();
      if(flag & ITM_CAT_FF) {
        auto vbody = ItemView(owner.world(), range->handle());
        owner.setRangedWeapon(std::move(vbody));
        }
      }

    void updateShieldView(Npc& owner) {
      const auto* residency       = owner.world().chunkResidency();
      const auto  texturePosition = owner.position();
      Resources::TextureLoadScope textureLoadScope(!owner.isPlayer() && residency &&
          residency->textureDistance(ChunkId::fromPosition(texturePosition.x, texturePosition.z)) > 2);
      if(shield == nullptr) {
        owner.setShield(ItemView());
        return;
        }

      auto flag = ItmFlags(shield->itemFlag());
      if(flag & ITM_SHIELD) {
        auto vbody = ItemView(owner.world(), shield->handle());
        owner.setShield(std::move(vbody));
        }
      }

    void updateRuneView(Npc& owner) {
      if(active == nullptr || *active == nullptr)
        return;

      auto* sp = *active;
      if(!sp->isSpellOrRune())
        return;

      const VisualFx* vfx = owner.world().rules().spellVfx(sp->spellId());
      if(vfx != nullptr)
        owner.setMagicWeapon(Effect(*vfx, owner.world(), owner, SpellFxKey::Init));
      else
        owner.setMagicWeapon(Effect());
      }

    void putToSlot(Npc& owner, size_t cls, std::string_view slot) {
      clearSlot(owner, slot, false);
      Item* it = findByClass(cls);
      if(it == nullptr)
        it = addItem(cls, 1, owner.world());
      for(auto& i : mdlSlots) {
        if(i.slot == slot) {
          i.item = it;
          return;
          }
        }
      mdlSlots.emplace_back();
      mdlSlots.back().slot = std::string(slot);
      mdlSlots.back().item = it;
      }

    bool clearSlot(Npc& owner, std::string_view slot, bool remove) {
      uint32_t count = 0;
      const bool all = slot.empty();
      for(size_t i = 0; i < mdlSlots.size(); ) {
        if(all || mdlSlots[i].slot == slot) {
          owner.clearSlotItem(slot);
          auto* last = mdlSlots[i].item;
          mdlSlots[i] = std::move(mdlSlots.back());
          mdlSlots.pop_back();
          if(remove && last != nullptr) {
            for(size_t j = 0; j < items.size(); ++j) {
              if(items[j].get() == last) {
                items.erase(items.begin() + static_cast<std::ptrdiff_t>(j));
                break;
                }
              }
            }
          ++count;
          } else {
          ++i;
          }
        }
      if(all || stateSlot.slot == slot) {
        if(stateSlot.item != nullptr)
          ++count;
        implPutState(owner, 0, stateSlot.slot);
        }
      return count > 0;
      }

    void putAmmunition(Npc& owner, size_t cls, std::string_view slot) {
      Item* it = (cls == 0 ? nullptr : findByClass(cls));
      if(it == nullptr) {
        ammotSlot.slot.clear();
        ammotSlot.item = nullptr;
        owner.setAmmoItem(ItemView(), "");
        return;
        }
      ammotSlot.slot = std::string(slot);
      ammotSlot.item = it;
      }

    bool putState(Npc& owner, size_t cls, int state) {
      Item* it = (cls == 0 ? nullptr : findByClass(cls));
      if(it == nullptr) {
        setStateItem(0);
        return owner.stopItemStateAnim();
        }
      if(!owner.setAnimItem(it->handle().scheme_name, state))
        return false;
      setCurrentItem(0);
      setStateItem(cls);
      return true;
      }

    void putCurrentToSlot(Npc& owner, std::string_view slot) {
      if(curItem > 0) {
        putToSlot(owner, size_t(curItem), slot);
        curItem = 0;
        return;
        }
      if(stateItem > 0)
        implPutState(owner, size_t(stateItem), slot);
      }

    void implPutState(Npc& owner, size_t cls, std::string_view slot) {
      Item* it = (cls == 0 ? nullptr : findByClass(cls));
      if(it == nullptr) {
        stateSlot.slot.clear();
        stateSlot.item = nullptr;
        owner.setStateItem(ItemView(), "");
        return;
        }
      stateSlot.slot = std::string(slot);
      stateSlot.item = it;
      }

    void setCurrentItem(size_t cls) { curItem   = int32_t(cls); }
    void setStateItem  (size_t cls) { stateItem = int32_t(cls); }

    void save(Serialize& fout) const {
      const uint32_t sz = uint32_t(items.size());
      fout.write(sz);
      for(const auto& i : items)
        i->save(fout);

      const uint32_t msz = uint32_t(mdlSlots.size());
      fout.write(msz);
      for(const auto& i : mdlSlots)
        fout.write(i.slot, indexOf(i.item));
      fout.write(ammotSlot.slot, indexOf(ammotSlot.item));
      fout.write(stateSlot.slot, indexOf(stateSlot.item));

      fout.write(indexOf(armor));
      fout.write(indexOf(belt));
      fout.write(indexOf(amulet));
      fout.write(indexOf(ringL));
      fout.write(indexOf(ringR));
      fout.write(indexOf(melee));
      fout.write(indexOf(range));
      fout.write(indexOf(shield));
      for(const auto& i : numslot)
        fout.write(indexOf(i));

      uint8_t id = 255;
      if(active == &melee)
        id = 1;
      else if(active == &range)
        id = 2;
      for(uint8_t i = 0; i < 8; ++i)
        if(active == &numslot[i])
          id = static_cast<uint8_t>(3u + i);
      fout.write(id);
      fout.write(curItem, stateItem);
      }

  private:
    struct MdlSlot final {
      std::string slot;
      Item*       item = nullptr;
      };

    static bool checkSlotConditions(Item* next, Npc& owner, bool force) {
      if(next == nullptr)
        return true;
      GameRules& vm = owner.world().rules();
      int32_t    atr = 0, nValue = 0, plMag = 0, itMag = 0;
      if(!force && !next->checkCondUse(owner, atr, nValue)) {
        vm.printCannotUseError(owner, atr, nValue);
        return false;
        }
      if(!force && !next->checkCondRune(owner, plMag, itMag)) {
        vm.printCannotCastError(owner, plMag, itMag);
        return false;
        }
      return true;
      }

    bool setSlot(Item*& slot, Item* next, Npc& owner, bool force) {
      if(!checkSlotConditions(next, owner, force))
        return false;

      GameRules& vm = owner.world().rules();

      if(slot != nullptr) {
        Item* prev     = slot;
        auto& itData   = prev->handle();
        auto  mainFlag = ItmFlags(itData.main_flag);
        auto  flag     = ItmFlags(itData.flags);

        applyArmor(*prev, owner, -1);
        if(prev->isEquipped())
          prev->setAsEquipped(false);
        if(&slot == active)
          applyWeaponStats(owner, *prev, -1);
        slot = nullptr;

        if(flag & ITM_SHIELD) {
          owner.setShield(ItemView());
          }
        else if(mainFlag & ITM_CAT_ARMOR) {
          owner.updateArmor();
          }
        else if(mainFlag & ITM_CAT_NF) {
          owner.setSword(ItemView());
          }
        else if(mainFlag & ITM_CAT_FF) {
          owner.setRangedWeapon(ItemView());
          }
        vm.invokeItem(&owner, uint32_t(itData.on_unequip));
        vm.onEquipItem(owner, *prev, false);
        }

      if(next == nullptr)
        return false;

      auto& itData = next->handle();
      slot = next;
      slot->setAsEquipped(true);
      slot->setSlot(slotId(slot));
      applyArmor(*slot, owner, 1);

      updateArmorView (owner);
      updateSwordView (owner);
      updateBowView   (owner);
      updateShieldView(owner);
      if(&slot == active) {
        updateRuneView  (owner);
        applyWeaponStats(owner, *slot, 1);
        }
      vm.invokeItem(&owner, uint32_t(itData.on_equip));
      vm.onEquipItem(owner, *slot, true);
      return true;
      }

    bool equipNumSlot(Item* next, uint8_t slotHint, Npc& owner, bool force) {
      if(slotHint != Item::NSLOT) {
        if(slotHint < 3 || slotHint > 10)
          return false;
        return setSlot(numslot[slotHint - 3], next, owner, force);
        }
      for(auto& i : numslot) {
        if(i == nullptr)
          return setSlot(i, next, owner, force);
        }
      return false;
      }

    static void applyArmor(Item& it, Npc& owner, int32_t sgn) {
      for(size_t i = 0; i < PROT_MAX; ++i) {
        const auto v = owner.protection(Protection(i));
        owner.changeProtection(Protection(i), v + it.handle().protection[i] * sgn);
        }
      }

    static void applyWeaponStats(Npc& owner, const Item& weapon, int sgn) {
      auto& hnpc = owner.mutableHandle();
      for(size_t i = 0; i < DamageType::NUM; ++i) {
        hnpc.damage[i] += sgn * weapon.handle().damage[i];
        if(uint32_t(weapon.handle().damage_type) & (1u << i))
          hnpc.damage[i] += sgn * weapon.handle().damage_total;
        }
      for(size_t i = 0; i < DamageType::NUM; ++i)
        assert(hnpc.damage[i] >= 0);
      }

    uint8_t slotId(Item*& slt) const {
      if(&slt == &melee)
        return 1;
      if(&slt == &range)
        return 2;
      uint8_t id = 3;
      for(const auto& i : numslot) {
        if(&i == &slt)
          return id;
        ++id;
        }
      return 255;
      }

    mutable std::vector<std::unique_ptr<Item>> items;
    mutable bool                               sorted        = false;
    Item*                                      armor         = nullptr;
    Item*                                      belt          = nullptr;
    Item*                                      amulet        = nullptr;
    Item*                                      ringL         = nullptr;
    Item*                                      ringR         = nullptr;
    Item**                                     active        = nullptr;
    Item*                                      melee         = nullptr;
    Item*                                      range         = nullptr;
    Item*                                      shield        = nullptr;
    Item*                                      numslot[8]    = {};
    std::vector<MdlSlot>                       mdlSlots;
    MdlSlot                                    ammotSlot, stateSlot;
    int32_t                                    curItem       = 0;
    int32_t                                    stateItem     = 0;
    uint32_t                                   changeVersion = 1;
  };

#if defined(__GNUC__) || defined(__clang__)
[[gnu::noinline]]
#endif
void moveAssignInventory(Inventory& dst, Inventory& src) noexcept {
  dst = std::move(src);
  }

} // namespace

// ============================================================================
// Friend Hook for Private Inventory Layout & State Inspection
// ============================================================================

struct InventoryLazyContract final {
  static constexpr size_t equipStateBytes() noexcept { return sizeof(Inventory::EquipState); }
  static constexpr size_t extraSlotsBytes() noexcept { return sizeof(Inventory::ExtraSlots); }

  static bool hasEquipState(const Inventory& inv) noexcept {
    return inv.equipState != nullptr;
    }

  static bool hasExtraSlots(const Inventory& inv) noexcept {
    return inv.equipState != nullptr && inv.equipState->extra != nullptr;
    }

  static Item* const* activePtr(const Inventory& inv) noexcept {
    return inv.equipState ? inv.equipState->active : nullptr;
    }

  static Item* const* meleeSlotAddr(const Inventory& inv) noexcept {
    return inv.equipState ? &inv.equipState->melee : nullptr;
    }

  static Item* const* rangeSlotAddr(const Inventory& inv) noexcept {
    return inv.equipState ? &inv.equipState->range : nullptr;
    }

  static Item* const* numSlotAddr(const Inventory& inv, size_t i) noexcept {
    return (inv.equipState && inv.equipState->extra && i < 8) ? &inv.equipState->extra->numslot[i] : nullptr;
    }

  static Item* belt(const Inventory& inv) noexcept {
    return inv.equipState ? inv.equipState->belt : nullptr;
    }

  static Item* amulet(const Inventory& inv) noexcept {
    return inv.equipState ? inv.equipState->amulet : nullptr;
    }

  static Item* ringL(const Inventory& inv) noexcept {
    return inv.equipState ? inv.equipState->ringL : nullptr;
    }

  static Item* ringR(const Inventory& inv) noexcept {
    return inv.equipState ? inv.equipState->ringR : nullptr;
    }

  static int32_t curItem(const Inventory& inv) noexcept {
    return inv.equipState ? inv.equipState->curItem : 0;
    }

  static int32_t stateItem(const Inventory& inv) noexcept {
    return inv.equipState ? inv.equipState->stateItem : 0;
    }

  static size_t mdlSlotsCount(const Inventory& inv) noexcept {
    return (inv.equipState && inv.equipState->extra) ? inv.equipState->extra->mdlSlots.size() : 0;
    }

  static std::string_view ammotSlotName(const Inventory& inv) noexcept {
    return (inv.equipState && inv.equipState->extra) ? std::string_view(inv.equipState->extra->ammotSlot.slot) : std::string_view{};
    }

  static const Item* ammotSlotItem(const Inventory& inv) noexcept {
    return (inv.equipState && inv.equipState->extra) ? inv.equipState->extra->ammotSlot.item : nullptr;
    }

  static std::string_view stateSlotName(const Inventory& inv) noexcept {
    return (inv.equipState && inv.equipState->extra) ? std::string_view(inv.equipState->extra->stateSlot.slot) : std::string_view{};
    }

  static bool equipNumSlot(Inventory& inv, Item* next, uint8_t slotHint, Npc& owner, bool force) {
    return inv.equipNumSlot(next, slotHint, owner, force);
    }

  static void testLayoutAndTraits() {
    // The two embedded MdlSlot names each take 24 bytes on libc++ and 32 on libstdc++.
    constexpr size_t slotNames = 2 * sizeof(std::string);
    static_assert(sizeof(Inventory) <= 40, "Inventory must be compact (<= 40 B)");
    static_assert(sizeof(Inventory::EquipState) <= 96, "Inventory::EquipState must be <= 96 B");
    static_assert(sizeof(Inventory::ExtraSlots) <= 176, "Inventory::ExtraSlots must be <= 176 B");
    static_assert(sizeof(PlacedObject) <= 216, "PlacedObject must lazy-box physicsPos (<= 216 B)");
    static_assert(sizeof(Item) <= 344, "Item must lazy-box ObjVisual and PlacedObject::physicsPos (<= 344 B)");
#if defined(__x86_64__) && defined(__LP64__)
    static_assert(sizeof(Inventory) == 40, "Unexpected Inventory size on LP64 x86_64");
    static_assert(sizeof(Inventory::EquipState) == 88, "Unexpected EquipState size on LP64 x86_64");
    static_assert(sizeof(Inventory::ExtraSlots) == 104 + slotNames, "Unexpected ExtraSlots size on LP64 x86_64");
    static_assert(sizeof(BaselineInlineInventory) == 224 + slotNames, "Unexpected BaselineInlineInventory size on LP64 x86_64");
#endif
    static_assert(std::is_nothrow_move_constructible_v<Inventory>,
                  "Inventory must be nothrow move constructible");
    static_assert(std::is_nothrow_move_assignable_v<Inventory>,
                  "Inventory must be nothrow move assignable");
    static_assert(!std::is_copy_constructible_v<Inventory>,
                  "Inventory must not be copy constructible");
    static_assert(!std::is_copy_assignable_v<Inventory>,
                  "Inventory must not be copy assignable");

    const size_t savedBytes = (sizeof(BaselineInlineInventory) > sizeof(Inventory))
                                  ? (sizeof(BaselineInlineInventory) - sizeof(Inventory))
                                  : 0u;
    std::printf(
        "Inventory lazy footprint: sizeof(Inventory)=%zu B (baseline=%zu B, saved=%zu B) | "
        "sizeof(EquipState)=%zu B | sizeof(ExtraSlots)=%zu B | sizeof(Npc)=%zu B | sizeof(Interactive)=%zu B | "
        "sizeof(PlacedObject)=%zu B | sizeof(Item)=%zu B | sizeof(ObjVisual)=%zu B\n",
        sizeof(Inventory), sizeof(BaselineInlineInventory), savedBytes,
        equipStateBytes(), extraSlotsBytes(), sizeof(Npc), sizeof(Interactive),
        sizeof(PlacedObject), sizeof(Item), sizeof(ObjVisual));

    CHECK(sizeof(Inventory) <= 40);
    CHECK(equipStateBytes() <= 96);
    CHECK(extraSlotsBytes() <= 176);
    CHECK(savedBytes >= 184 + slotNames);
    }
  };

namespace {

struct TempDirGuard final {
  fs::path path;

  TempDirGuard() = default;
  explicit TempDirGuard(fs::path p) noexcept : path(std::move(p)) {}
  TempDirGuard(const TempDirGuard&)            = delete;
  TempDirGuard& operator=(const TempDirGuard&) = delete;
  TempDirGuard(TempDirGuard&& other) noexcept : path(std::move(other.path)) {
    other.path.clear();
    }
  TempDirGuard& operator=(TempDirGuard&& other) noexcept {
    if(this != &other) {
      cleanup();
      path = std::move(other.path);
      other.path.clear();
      }
    return *this;
    }
  ~TempDirGuard() { cleanup(); }

  void cleanup() noexcept {
    if(path.empty())
      return;
    std::error_code       ec;
    const fs::file_status st = fs::symlink_status(path, ec);
    if(!ec && fs::is_directory(st) && !fs::is_symlink(st))
      fs::remove_all(path, ec);
    path.clear();
    }

  static TempDirGuard create() {
    const fs::path base = fs::temp_directory_path();
#if !defined(_WIN32)
    std::string       tmpl = (base / "gothic_inventory_lazy_contract_XXXXXX").string();
    std::vector<char> buf(tmpl.begin(), tmpl.end());
    buf.push_back('\0');
    char* created = ::mkdtemp(buf.data());
    if(created == nullptr)
      throw std::runtime_error(std::string("mkdtemp failed: ") + std::strerror(errno));
    fs::path p(created);
#else
    std::random_device rd;
    fs::path           p;
    bool               ok = false;
    for(int attempt = 0; attempt < 64; ++attempt) {
      const uint64_t  suffix = (static_cast<uint64_t>(rd()) << 32) ^ static_cast<uint64_t>(rd());
      fs::path        cand   = base / ("gothic_inventory_lazy_contract_" + std::to_string(suffix));
      std::error_code ec;
      if(fs::create_directory(cand, ec)) {
        p  = std::move(cand);
        ok = true;
        break;
        }
      }
    if(!ok)
      throw std::runtime_error("Failed to create unique temporary test directory");
#endif
    std::error_code       ec;
    const fs::file_status st = fs::symlink_status(p, ec);
    if(ec || !fs::is_directory(st) || fs::is_symlink(st)) {
      if(!ec && fs::is_directory(st) && !fs::is_symlink(st))
        fs::remove_all(p, ec);
      throw std::runtime_error("Created temp workspace is not a real directory");
      }
    return TempDirGuard(std::move(p));
    }
  };

asset::WorldMesh buildMeadowMesh() {
  asset::WorldMesh mesh;
  mesh.name = "MEADOW.ZEN";

  asset::Material grass{};
  grass.name              = "MEADOW_GRASS";
  grass.group             = asset::MaterialGroup::EARTH;
  grass.color             = asset::Color{76, 118, 62, 255};
  grass.texture           = "DEFAULT.TGA";
  grass.disable_collision = false;
  mesh.materials.push_back(grass);

  constexpr int   N    = 32;
  constexpr float Half = 6400.f;
  constexpr float Step = (2.f * Half) / float(N);

  mesh.vertices.reserve(size_t((N + 1) * (N + 1)));
  mesh.features.reserve(size_t((N + 1) * (N + 1)));

  asset::Vec3 bmin{ 1e9f,  1e9f,  1e9f};
  asset::Vec3 bmax{-1e9f, -1e9f, -1e9f};

  for(int iz = 0; iz <= N; ++iz) {
    for(int ix = 0; ix <= N; ++ix) {
      const float x = -Half + float(ix) * Step;
      const float z = -Half + float(iz) * Step;
      const float y = 40.f * std::sin(x * 0.0007f) * std::cos(z * 0.0007f);
      mesh.vertices.push_back(asset::Vec3{x, y, z});
      bmin.x = std::min(bmin.x, x); bmin.y = std::min(bmin.y, y); bmin.z = std::min(bmin.z, z);
      bmax.x = std::max(bmax.x, x); bmax.y = std::max(bmax.y, y); bmax.z = std::max(bmax.z, z);

      asset::VertexFeature f{};
      f.texture = asset::Vec2{float(ix) * 0.5f, float(iz) * 0.5f};
      f.light   = 0xFFFFFFFFu;
      f.normal  = asset::Vec3{0.f, 1.f, 0.f};
      mesh.features.push_back(f);
      }
    }

  mesh.bbox = asset::Aabb{bmin, bmax};

  const int stride = N + 1;
  for(int iz = 0; iz < N; ++iz) {
    for(int ix = 0; ix < N; ++ix) {
      const uint32_t v00 = uint32_t(iz * stride + ix);
      const uint32_t v10 = uint32_t(iz * stride + ix + 1);
      const uint32_t v01 = uint32_t((iz + 1) * stride + ix);
      const uint32_t v11 = uint32_t((iz + 1) * stride + ix + 1);

      auto addTri = [&](uint32_t a, uint32_t b, uint32_t c) {
        mesh.polygons.vertex_indices.push_back(a);
        mesh.polygons.vertex_indices.push_back(b);
        mesh.polygons.vertex_indices.push_back(c);
        mesh.polygons.feature_indices.push_back(a);
        mesh.polygons.feature_indices.push_back(b);
        mesh.polygons.feature_indices.push_back(c);
        mesh.polygons.material_indices.push_back(0);
        mesh.polygons.lightmap_indices.push_back(-1);
        asset::PolygonFlagSet flg{};
        flg.is_outdoor   = 1;
        flg.sector_index = -1;
        mesh.polygons.flags.push_back(flg);
        };
      addTri(v00, v11, v01);
      addTri(v00, v10, v11);
      }
    }

  return mesh;
  }

void prepareStandalonePackage(const fs::path& repoRoot, const fs::path& outDir) {
  std::error_code       ec;
  const fs::file_status outSt = fs::symlink_status(outDir, ec);
  if(ec || !fs::is_directory(outSt) || fs::is_symlink(outSt))
    throw std::runtime_error("Invalid temporary workspace directory: " + outDir.string());

  auto ensureNotSymlink = [](const fs::path& p) {
    std::error_code       stEc;
    const fs::file_status st = fs::symlink_status(p, stEc);
    if(!stEc && fs::is_symlink(st))
      throw std::runtime_error("Refusing symlink path in test workspace: " + p.string());
    };

  const fs::path srcDir = repoRoot / "mods" / "examples" / "empty_game";
  ensureNotSymlink(srcDir);
  for(const auto& entry : fs::recursive_directory_iterator(srcDir, fs::directory_options::skip_permission_denied)) {
    if(entry.is_symlink())
      throw std::runtime_error("Refusing symlink in empty_game template: " + entry.path().string());
    }

  fs::copy(srcDir, outDir, fs::copy_options::recursive | fs::copy_options::skip_symlinks, ec);
  if(ec)
    throw std::runtime_error("Failed to copy empty_game template: " + ec.message());

  const fs::path dataDir = outDir / "data";
  ensureNotSymlink(dataDir);
  if(!fs::exists(dataDir, ec)) {
    if(ec)
      throw std::runtime_error("Failed to inspect data directory: " + ec.message());
    if(!fs::create_directories(dataDir, ec) || ec)
      throw std::runtime_error("Failed to create data directory: " + ec.message());
    }
  const fs::file_status dataSt = fs::symlink_status(dataDir, ec);
  if(ec || !fs::is_directory(dataSt) || fs::is_symlink(dataSt))
    throw std::runtime_error("Invalid data directory in test workspace: " + dataDir.string());

  const fs::path itemsPath = dataDir / "items.json";
  ensureNotSymlink(itemsPath);

  // Augment data/items.json with test items (IDs <= 15 chars for GCC SSO zero-alloc hooks),
  // test NPCs (human, wolf monster, sheep transform), test chest mob, and test spells.
  // Runtime IDs for items start at ModItemIdBase (0x10000000 = 268435456):
  //   0: empty_game:traveler_blade (268435456)
  //   1: empty_game:meadow_herb    (268435457)
  //   2: empty_game:arw            (268435458)
  //   3: empty_game:bow            (268435459, munition=268435458)
  const std::string dataJson = R"JSON({
  "items": [
    {
      "id": "empty_game:traveler_blade",
      "name": "Traveler's Blade",
      "description": "A simple iron blade forged for testing standalone RPG worlds.",
      "category": "weapon_1h",
      "value": 60,
      "damage_total": 25,
      "damage_type": "edge",
      "range": 95,
      "stackable": false
    },
    {
      "id": "empty_game:meadow_herb",
      "name": "Meadow Herb",
      "description": "Restores vitality on the road.",
      "category": "food",
      "value": 12,
      "stackable": true
    },
    {
      "id": "empty_game:arw",
      "name": "Arrow",
      "main_flag": 8,
      "flags": 0,
      "value": 2,
      "stackable": true
    },
    {
      "id": "empty_game:bow",
      "name": "Short Bow",
      "category": "bow",
      "value": 75,
      "damage": { "point": 30 },
      "munition": 268435458,
      "stackable": false
    },
    {
      "id": "empty_game:swd",
      "name": "Short Sword",
      "category": "weapon_1h",
      "value": 55,
      "damage": { "edge": 20 },
      "range": 90,
      "stackable": false
    },
    {
      "id": "empty_game:arm",
      "name": "Leather Armor",
      "category": "armor",
      "value": 120,
      "protection": { "edge": 15, "blunt": 10 },
      "stackable": false
    },
    {
      "id": "empty_game:blt",
      "name": "Belt",
      "category": "belt",
      "value": 30,
      "stackable": false
    },
    {
      "id": "empty_game:amu",
      "name": "Amulet",
      "category": "amulet",
      "value": 50,
      "stackable": false
    },
    {
      "id": "empty_game:rng",
      "name": "Ring",
      "category": "ring",
      "value": 40,
      "stackable": false
    },
    {
      "id": "empty_game:shd",
      "name": "Shield",
      "main_flag": 1,
      "flags": ["shield"],
      "value": 65,
      "protection": { "edge": 8 },
      "stackable": false
    },
    {
      "id": "empty_game:hvy",
      "name": "Heavy Blade",
      "category": "weapon_1h",
      "value": 200,
      "damage": { "edge": 50 },
      "cond_atr": ["strength"],
      "cond_value": [250],
      "stackable": false
    },
    {
      "id": "empty_game:pot",
      "name": "Test Potion",
      "category": "potion",
      "value": 25,
      "stackable": true
    },
    {
      "id": "empty_game:stp",
      "name": "State Potion",
      "category": "potion",
      "scheme_name": "POTIONFAST",
      "value": 30,
      "stackable": true
    },
    {
      "id": "empty_game:gld",
      "name": "Gold",
      "main_flag": 1,
      "flags": 0,
      "value": 1,
      "stackable": true
    },
    {
      "id": "empty_game:r1",
      "name": "Rune 1",
      "category": "rune",
      "spell": 1000,
      "value": 100,
      "stackable": false
    },
    {
      "id": "empty_game:r2",
      "name": "Rune 2",
      "category": "rune",
      "spell": 1001,
      "value": 100,
      "stackable": false
    },
    {
      "id": "empty_game:r3",
      "name": "Rune 3",
      "category": "rune",
      "spell": 1002,
      "value": 100,
      "stackable": false
    },
    {
      "id": "empty_game:r4",
      "name": "Rune 4",
      "category": "rune",
      "spell": 1003,
      "value": 100,
      "stackable": false
    },
    {
      "id": "empty_game:r5",
      "name": "Rune 5",
      "category": "rune",
      "spell": 1004,
      "value": 100,
      "stackable": false
    },
    {
      "id": "empty_game:r6",
      "name": "Rune 6",
      "category": "rune",
      "spell": 1005,
      "value": 100,
      "stackable": false
    },
    {
      "id": "empty_game:r7",
      "name": "Rune 7",
      "category": "rune",
      "spell": 1006,
      "value": 100,
      "stackable": false
    },
    {
      "id": "empty_game:r8",
      "name": "Rune 8",
      "category": "rune",
      "spell": 1007,
      "value": 100,
      "stackable": false
    },
    {
      "id": "empty_game:r9",
      "name": "Rune 9",
      "category": "rune",
      "spell": 1008,
      "value": 100,
      "stackable": false
    },
    {
      "id": "empty_game:rh",
      "name": "High Rune",
      "category": "rune",
      "spell": 1009,
      "mag_circle": 5,
      "value": 300,
      "stackable": false
    }
  ],
  "spells": [
    { "id": "empty_game:sp0", "name": "S0", "cost_mana": 5, "damage": 10 },
    { "id": "empty_game:sp1", "name": "S1", "cost_mana": 5, "damage": 12 },
    { "id": "empty_game:sp2", "name": "S2", "cost_mana": 5, "damage": 14 },
    { "id": "empty_game:sp3", "name": "S3", "cost_mana": 5, "damage": 16 },
    { "id": "empty_game:sp4", "name": "S4", "cost_mana": 5, "damage": 18 },
    { "id": "empty_game:sp5", "name": "S5", "cost_mana": 5, "damage": 20 },
    { "id": "empty_game:sp6", "name": "S6", "cost_mana": 5, "damage": 22 },
    { "id": "empty_game:sp7", "name": "S7", "cost_mana": 5, "damage": 24 },
    { "id": "empty_game:sp8", "name": "S8", "cost_mana": 5, "damage": 26 },
    { "id": "empty_game:sp9", "name": "S9", "cost_mana": 5, "damage": 28 }
  ],
  "npcs": [
    {
      "id": "empty_game:test_human",
      "name": "Test Guard",
      "guild": 1,
      "is_monster": false,
      "level": 5,
      "attrs": { "hp": 100, "hp_max": 100, "mana": 50, "mana_max": 50, "str": 30, "dex": 30 }
    },
    {
      "id": "empty_game:test_wolf",
      "name": "Test Wolf",
      "guild": 27,
      "is_monster": true,
      "level": 3,
      "attrs": { "hp": 80, "hp_max": 80, "str": 20, "dex": 20 }
    },
    {
      "id": "empty_game:test_sheep",
      "name": "Test Sheep",
      "guild": 22,
      "is_monster": true,
      "level": 1,
      "attrs": { "hp": 20, "hp_max": 20, "str": 5, "dex": 5 }
    }
  ],
  "mobs": [
    {
      "id": "empty_game:test_chest",
      "name": "Test Chest",
      "scheme": "CHEST",
      "loot": [
        { "item": "empty_game:meadow_herb", "count": 4 },
        { "item": "empty_game:gld", "count": 50 }
      ]
    }
  ],
  "worlds": [
    {
      "id": "empty_game:meadow",
      "world_file": "meadow.zen",
      "mobs": [
        { "mob_id": "empty_game:test_chest", "pos": [150, 0, 0], "yaw": 0 }
      ]
    }
  ]
})JSON";

  {
    std::ofstream ofs(itemsPath, std::ios::binary | std::ios::trunc);
    if(!ofs)
      throw std::runtime_error("failed to write augmented items.json");
    ofs.write(dataJson.data(), static_cast<std::streamsize>(dataJson.size()));
    if(!ofs)
      throw std::runtime_error("failed to flush augmented items.json");
  }

  const fs::path worldDir = outDir / "content" / "worlds" / "meadow";
  ensureNotSymlink(outDir / "content");
  ensureNotSymlink(outDir / "content" / "worlds");
  ensureNotSymlink(worldDir);
  const auto     mesh     = buildMeadowMesh();
  const auto     manifest = writeWorldChunks(mesh, WorldChunkSource{"MEADOW.ZEN", 0, 0}, worldDir, 6400);
  if(manifest.chunks.empty())
    throw std::runtime_error("writeWorldChunks produced zero chunks");
  }

struct TestSymbols final {
  size_t blade = size_t(-1);
  size_t herb  = size_t(-1);
  size_t arw   = size_t(-1);
  size_t bow   = size_t(-1);
  size_t swd   = size_t(-1);
  size_t arm   = size_t(-1);
  size_t blt   = size_t(-1);
  size_t amu   = size_t(-1);
  size_t rng   = size_t(-1);
  size_t shd   = size_t(-1);
  size_t hvy   = size_t(-1);
  size_t pot   = size_t(-1);
  size_t stp   = size_t(-1);
  size_t gld   = size_t(-1);
  std::array<size_t, 9> runes{};
  size_t rh    = size_t(-1);

  size_t humanNpc = size_t(-1);
  size_t wolfNpc  = size_t(-1);
  size_t sheepNpc = size_t(-1);
  };

size_t mustFindSym(World& world, std::string_view name) {
  const size_t s = world.rules().findSymbolIndex(name);
  CHECK(s != size_t(-1));
  return s;
  }

TestSymbols resolveSymbols(World& world) {
  TestSymbols syms;
  syms.blade    = mustFindSym(world, "empty_game:traveler_blade");
  syms.herb     = mustFindSym(world, "empty_game:meadow_herb");
  syms.arw      = mustFindSym(world, "empty_game:arw");
  syms.bow      = mustFindSym(world, "empty_game:bow");
  syms.swd      = mustFindSym(world, "empty_game:swd");
  syms.arm      = mustFindSym(world, "empty_game:arm");
  syms.blt      = mustFindSym(world, "empty_game:blt");
  syms.amu      = mustFindSym(world, "empty_game:amu");
  syms.rng      = mustFindSym(world, "empty_game:rng");
  syms.shd      = mustFindSym(world, "empty_game:shd");
  syms.hvy      = mustFindSym(world, "empty_game:hvy");
  syms.pot      = mustFindSym(world, "empty_game:pot");
  syms.stp      = mustFindSym(world, "empty_game:stp");
  syms.gld      = mustFindSym(world, "empty_game:gld");
  for(size_t i = 0; i < syms.runes.size(); ++i) {
    const std::string name = "empty_game:r" + std::to_string(i + 1u);
    syms.runes[i] = mustFindSym(world, name);
    }
  syms.rh       = mustFindSym(world, "empty_game:rh");
  syms.humanNpc = mustFindSym(world, "empty_game:test_human");
  syms.wolfNpc  = mustFindSym(world, "empty_game:test_wolf");
  syms.sheepNpc = mustFindSym(world, "empty_game:test_sheep");
  CHECK(syms.arw == size_t(modkit::ContentRegistry::ModItemIdBase + 2u));
  return syms;
  }

void addContainer(World& world,uint32_t handle,float x,float y,float z) {
  auto row=WorldFixture::makeMob(world,handle,"SYNTH_CHEST",x,y,z,true,30.f);
  world.mechanism(*row)->interaction->name="Synthetic Chest";
  world.addPlacement(row,true);
  }

struct ZipEntry final {
  std::string          name;
  std::vector<uint8_t> payload;
  };

struct ZipReaderGuard final {
  mz_zip_archive zip{};
  bool           active = false;
  ~ZipReaderGuard() {
    if(active)
      mz_zip_reader_end(&zip);
    }
  };

std::vector<ZipEntry> extractZipEntries(const std::vector<uint8_t>& zipBytes, std::string_view prefixFilter) {
  ZipReaderGuard guard;
  if(!mz_zip_reader_init_mem(&guard.zip, zipBytes.data(), zipBytes.size(), 0))
    throw std::runtime_error("mz_zip_reader_init_mem failed");
  guard.active = true;

  const mz_uint         numFiles = mz_zip_reader_get_num_files(&guard.zip);
  std::vector<ZipEntry> entries;
  entries.reserve(numFiles);

  for(mz_uint i = 0; i < numFiles; ++i) {
    if(mz_zip_reader_is_file_a_directory(&guard.zip, i))
      continue;
    mz_zip_archive_file_stat st{};
    if(!mz_zip_reader_file_stat(&guard.zip, i, &st))
      throw std::runtime_error("mz_zip_reader_file_stat failed");
    std::string entryName(st.m_filename);
    if(!prefixFilter.empty() && entryName.find(prefixFilter) == std::string::npos)
      continue;
    if(st.m_uncomp_size > uint64_t(std::numeric_limits<size_t>::max()))
      throw std::runtime_error("ZIP entry exceeds size_t");

    ZipEntry entry;
    entry.name = std::move(entryName);
    entry.payload.resize(size_t(st.m_uncomp_size));
    if(!entry.payload.empty() &&
       !mz_zip_reader_extract_to_mem(&guard.zip, i, entry.payload.data(), entry.payload.size(), 0))
      throw std::runtime_error("mz_zip_reader_extract_to_mem failed");
    entries.push_back(std::move(entry));
    }

  std::sort(entries.begin(), entries.end(), [](const ZipEntry& a, const ZipEntry& b) {
    return a.name < b.name;
    });
  return entries;
  }

// ============================================================================
// 2. Zero-Allocation Invariants
// ============================================================================

void testZeroAllocInvariants(GameSession& session, World& world, const TestSymbols& syms) {
  auto* humanNpc = world.addNpc(syms.humanNpc, Tempest::Vec3{100.f, 0.f, 100.f});
  auto* farNpc   = world.addNpc(syms.humanNpc, Tempest::Vec3{3000.f, 0.f, 3000.f});
  auto* wolfNpc  = world.addNpc(syms.wolfNpc,  Tempest::Vec3{300.f, 0.f, 100.f});
  CHECK(humanNpc != nullptr && farNpc != nullptr && wolfNpc != nullptr);
  if(humanNpc == nullptr || farNpc == nullptr || wolfNpc == nullptr)
    return;
  CHECK(!humanNpc->isPlayer());
  CHECK(!farNpc->isPlayer());
  CHECK(wolfNpc->isMonster());
  farNpc->setProcessPolicy(NpcProcessPolicy::AiFar);

  CHECK(!InventoryLazyContract::hasEquipState(humanNpc->inventory()));
  CHECK(!InventoryLazyContract::hasExtraSlots(humanNpc->inventory()));
  CHECK(!InventoryLazyContract::hasEquipState(farNpc->inventory()));
  CHECK(!InventoryLazyContract::hasExtraSlots(farNpc->inventory()));
  CHECK(!InventoryLazyContract::hasEquipState(wolfNpc->inventory()));
  CHECK(!InventoryLazyContract::hasExtraSlots(wolfNpc->inventory()));

  // Create synthetic Interactive container via addPlacement.
  uint32_t mobIdx = 0;
  while(world.mobsiById(mobIdx) != nullptr)
    ++mobIdx;
  addContainer(world, 0x73000001u, 180.f, 0.f, 80.f);
  Interactive* chest = world.mobsiById(mobIdx);
  CHECK(chest != nullptr);
  if(chest == nullptr)
    return;
  CHECK(chest->isContainer());
  CHECK(!InventoryLazyContract::hasEquipState(chest->inventory()));

  // Pre-warm save archive outside alloc scope for empty-inventory save check.
  std::vector<uint8_t> saveBuf;
  saveBuf.reserve(65536);

  // 2a. Empty standalone Inventory: construction, move, getters, no-op mutators, save, destruction -> 0 allocs.
  {
    uint64_t allocs = 0, bytes = 0;
    {
      Tempest::MemWriter writer(saveBuf);
      Serialize          fout(writer);
      fout.setContext(&world);
      fout.setEntry("inventory");

      ScopedAllocCounter c(allocs, bytes);
      Inventory          inv;
      Inventory          moved(std::move(inv));
      inv = std::move(moved);

      const Inventory& cinv = inv;
      CHECK(cinv.isEmpty());
      CHECK(cinv.version() >= 1u);
      CHECK(cinv.goldCount() == 0u);
      CHECK(cinv.itemCount(syms.swd) == 0u);
      CHECK(cinv.countByUid(modkit::ItemUid{}) == 0u);
      CHECK(cinv.priceOf(syms.swd) == 0);
      CHECK(cinv.buyPriceOf(syms.swd) == 0);
      CHECK(cinv.sellPriceOf(syms.swd) == 0);
      CHECK(cinv.priceOfUid(modkit::ItemUid{}) == 0);
      CHECK(cinv.buyPriceOfUid(modkit::ItemUid{}) == 0);
      CHECK(cinv.sellPriceOfUid(modkit::ItemUid{}) == 0);
      CHECK(inv.getItem(syms.swd) == nullptr);
      CHECK(inv.findByUid(modkit::ItemUid{}) == nullptr);
      CHECK(cinv.findByUid(modkit::ItemUid{}) == nullptr);
      CHECK(cinv.itemByIndex(0) == nullptr);
      CHECK(cinv.indexOf(nullptr) == uint32_t(-1));
      CHECK(!cinv.hasSpell(1000));
      CHECK(!cinv.hasMissionItems());
      CHECK(!cinv.hasRangedWeaponWithAmmo());
      CHECK(cinv.findByFlags(ITM_CAT_NF, 1) == nullptr);
      CHECK(inv.itemOfClass(syms.swd) == nullptr);
      CHECK(inv.currentArmor() == nullptr);
      CHECK(inv.currentMeleeWeapon() == nullptr);
      CHECK(inv.currentRangedWeapon() == nullptr);
      CHECK(inv.currentShield() == nullptr);
      for(uint8_t s = 0; s < 8; ++s)
        CHECK(cinv.currentSpell(s) == nullptr);
      CHECK(inv.activeWeapon() == nullptr);
      CHECK(cinv.activeWeapon() == nullptr);
      CHECK(cinv.currentSpellSlot() == Item::NSLOT);
      CHECK(!cinv.hasStateItem());
      CHECK(cinv.slotItem("ZS_RIGHTHAND") == nullptr);
      CHECK(cinv.stateSlotItem() == nullptr);
      auto it = cinv.iterator(Inventory::T_Inventory);
      CHECK(!it.isValid());

      inv.updateView(*humanNpc);
      inv.updateArmorView(*humanNpc);
      inv.updateSwordView(*humanNpc);
      inv.updateBowView(*humanNpc);
      inv.updateShieldView(*humanNpc);
      inv.updateRuneView(*humanNpc);
      inv.unequipWeapons(world.rules(), *humanNpc);
      inv.unequipArmor(world.rules(), *humanNpc);
      inv.unequip(static_cast<Item*>(nullptr), *humanNpc);
      CHECK(!inv.unequip(syms.swd, *humanNpc));
      CHECK(!inv.unequipByUid(modkit::ItemUid{}, *humanNpc));
      inv.invalidateCond(*humanNpc);
      inv.switchActiveWeapon(*humanNpc, Item::NSLOT);
      inv.switchActiveWeapon(*humanNpc, 1);
      inv.switchActiveWeapon(*humanNpc, 2);
      inv.switchActiveWeapon(*humanNpc, 3);
      inv.switchActiveSpell(99999, *humanNpc);
      inv.putCurrentToSlot(*humanNpc, "ZS_RIGHTHAND");
      CHECK(!inv.clearSlot(*humanNpc, "", false));
      CHECK(!inv.clearSlot(*humanNpc, "ZS_RIGHTHAND", false));
      inv.putAmmunition(*humanNpc, 0, "");
      inv.putAmmunition(*humanNpc, syms.arw, "ZS_RIGHTHAND");
      CHECK(inv.putState(*humanNpc, 0, 0));
      CHECK(inv.putState(*humanNpc, syms.pot, 0));
      inv.setCurrentItem(0);
      inv.setStateItem(0);
      Inventory::moveItem(*humanNpc, inv, *chest);
      CHECK(!InventoryLazyContract::hasEquipState(inv));
      CHECK(!InventoryLazyContract::hasExtraSlots(inv));
      inv.save(fout);
    }
    if constexpr(kCanCountAllocs)
      CHECK(allocs == 0 && bytes == 0);
  }

  // 2b. Empty load path on unequipped standalone Inventory -> 0 heap allocs.
  {
    std::vector<uint8_t> emptySave;
    emptySave.reserve(65536);
    {
      Tempest::MemWriter writer(emptySave);
      Serialize          fout(writer);
      fout.setContext(&world);
      fout.setEntry("inventory");
      Inventory src;
      src.save(fout);
    }
    Tempest::MemReader reader(emptySave);
    Serialize          fin(reader);
    fin.setContext(&world);
    CHECK(fin.setEntry("inventory"));
    Inventory dst;
    uint64_t  allocs = 0, bytes = 0;
    {
      ScopedAllocCounter c(allocs, bytes);
      dst.load(fin, *humanNpc);
    }
    if constexpr(kCanCountAllocs)
      CHECK(allocs == 0 && bytes == 0);
    CHECK(!InventoryLazyContract::hasEquipState(dst));
    CHECK(!InventoryLazyContract::hasExtraSlots(dst));
  }

  // 2c. Interactive container populated with items, transfer, clear, save/load -> equip == nullptr.
  {
    auto& chestInv = chest->inventory();
    chestInv.addItem(syms.herb, 5, world);
    chestInv.addItem(syms.gld, 25, world);
    chestInv.addItem(syms.swd, 1, world);
    CHECK(chestInv.itemCount(syms.herb) == 5u);
    CHECK(!InventoryLazyContract::hasEquipState(chestInv));

    Inventory otherInv;
    const size_t moved = Inventory::transfer(otherInv, chestInv, nullptr, syms.herb, 2, world);
    CHECK(moved == 2u);
    CHECK(!InventoryLazyContract::hasEquipState(chestInv));
    CHECK(!InventoryLazyContract::hasEquipState(otherInv));

    std::vector<uint8_t> chestSave;
    chestSave.reserve(65536);
    uint64_t saveAllocs = 0, saveBytes = 0;
    {
      Tempest::MemWriter writer(chestSave);
      Serialize          fout(writer);
      fout.setContext(&world);
      fout.setEntry("chest_inv");
      ScopedAllocCounter c(saveAllocs, saveBytes);
      chestInv.save(fout);
    }
    if constexpr(kCanCountAllocs)
      CHECK(saveAllocs == 0 && saveBytes == 0);
    CHECK(!InventoryLazyContract::hasEquipState(chestInv));

    {
      Tempest::MemReader reader(chestSave);
      Serialize          fin(reader);
      fin.setContext(&world);
      CHECK(fin.setEntry("chest_inv"));
      Inventory reloadedChest;
      reloadedChest.load(fin, *chest, world);
      CHECK(reloadedChest.itemCount(syms.herb) == 3u);
      CHECK(reloadedChest.itemCount(syms.gld) == 25u);
      CHECK(reloadedChest.itemCount(syms.swd) == 1u);
      CHECK(!InventoryLazyContract::hasEquipState(reloadedChest));
      CHECK(!InventoryLazyContract::hasExtraSlots(reloadedChest));
    }

    chestInv.clear(world.rules(), *chest, false);
    CHECK(chestInv.isEmpty());
    CHECK(!InventoryLazyContract::hasEquipState(chestInv));
  }

  // 2d. Unequipped human, AiFar human, and monster NPC (including autoEquipWeapons, updateView, tick, save/load).
  {
    humanNpc->addItem(syms.herb, 3);
    farNpc->addItem(syms.herb, 2);
    wolfNpc->addItem(syms.swd, 1); // Monster must ignore autoEquipWeapons even with weapon in inventory!
    wolfNpc->addItem(syms.arm, 1);

    Inventory& humanInv = const_cast<Inventory&>(humanNpc->inventory());
    Inventory& farInv   = const_cast<Inventory&>(farNpc->inventory());
    Inventory& wolfInv  = const_cast<Inventory&>(wolfNpc->inventory());

    uint64_t allocs = 0, bytes = 0;
    {
      ScopedAllocCounter c(allocs, bytes);
      humanInv.autoEquipWeapons(*humanNpc);
      farInv.autoEquipWeapons(*farNpc);
      wolfInv.autoEquipWeapons(*wolfNpc);
      humanInv.equipBestArmor(*humanNpc); // no armor in humanInv
      humanInv.equipBestMeleeWeapon(*humanNpc);
      humanInv.equipBestRangedWeapon(*humanNpc);
      humanInv.equipArmor(0, *humanNpc);
      humanInv.equipArmor(-1, *humanNpc);
      humanInv.equipArmor(int32_t(syms.herb), *humanNpc); // not armor
      humanInv.equipArmor(int32_t(syms.arm), *humanNpc);  // missing in humanInv
      humanInv.updateView(*humanNpc);
      farInv.updateView(*farNpc);
      wolfInv.updateView(*wolfNpc);
    }
    if constexpr(kCanCountAllocs)
      CHECK(allocs == 0 && bytes == 0);
    CHECK(!InventoryLazyContract::hasEquipState(humanInv));
    CHECK(!InventoryLazyContract::hasEquipState(farInv));
    CHECK(!InventoryLazyContract::hasEquipState(wolfInv));

    // Tick world a few idle frames and verify no equip allocation happens.
    for(int t = 0; t < 4; ++t)
      session.tick(16);
    CHECK(!InventoryLazyContract::hasEquipState(humanInv));
    CHECK(!InventoryLazyContract::hasEquipState(farInv));
    CHECK(!InventoryLazyContract::hasEquipState(wolfInv));
  }

  // 2e. Failed use() / equip() / equipNumSlot() when checkCondUse / checkCondRune / bounds fail -> 0 allocs!
  {
    Inventory  condInv;
    Item*      hvyItem  = condInv.addItem(syms.hvy, 1, world);
    Item*      rhItem   = condInv.addItem(syms.rh, 1, world);
    CHECK(hvyItem != nullptr && rhItem != nullptr);
    const auto hvyUid   = hvyItem->uid();
    const auto rhUid    = rhItem->uid();

    // Also add a non-equip consumable with clsId() == 0 (ItemInstance includes RecordInstance prefix).
    auto dummyRec       = std::make_shared<ItemInstance>();
    dummyRec->main_flag = int32_t(ITM_CAT_FOOD);
    dummyRec->flags     = ItemFlag(0);
    Item* zeroClsItem   = condInv.addItem(std::make_unique<Item>(world, dummyRec, 0u));
    CHECK(zeroClsItem != nullptr);

    // Note: hvy triggers ModGameRules::printCannotUseError -> uiText -> RpgStoryRuntime::resolveString,
    // which heap-allocates >15-char std::string messages even on non-player NPCs; keep equip-state invariant
    // check outside ScopedAllocCounter, and measure strictly zero-alloc paths inside ScopedAllocCounter.
    CHECK(!condInv.use(syms.hvy, *humanNpc, Item::NSLOT, false));
    CHECK(!condInv.useByUid(hvyUid, *humanNpc, Item::NSLOT, false));
    CHECK(!condInv.equip(syms.hvy, *humanNpc, false));
    CHECK(!InventoryLazyContract::hasEquipState(condInv));
    CHECK(!InventoryLazyContract::hasExtraSlots(condInv));

    uint64_t allocs = 0, bytes = 0;
    {
      ScopedAllocCounter c(allocs, bytes);
      CHECK(!condInv.use(syms.rh, *humanNpc, Item::NSLOT, false));
      CHECK(!condInv.use(syms.rh, *humanNpc, 3, false));
      CHECK(!condInv.useByUid(rhUid, *humanNpc, 4, false));
      CHECK(!condInv.equip(syms.rh, *humanNpc, false));
      CHECK(!InventoryLazyContract::equipNumSlot(condInv, rhItem, 2, *humanNpc, false));  // out-of-bounds low
      CHECK(!InventoryLazyContract::equipNumSlot(condInv, rhItem, 11, *humanNpc, false)); // out-of-bounds high
      CHECK(!condInv.use(999999999u, *humanNpc, Item::NSLOT, false));                     // missing item
      // Non-equip consumable with clsId() == 0 keeps curItem == 0 -> 0 EquipState allocs.
      condInv.use(0u, *humanNpc, Item::NSLOT, false);
    }
    if constexpr(kCanCountAllocs)
      CHECK(allocs == 0 && bytes == 0);
    CHECK(!InventoryLazyContract::hasEquipState(condInv));
    CHECK(!InventoryLazyContract::hasExtraSlots(condInv));

    // Verify putState with non-empty scheme fails cleanly with 0 allocs.
    Item* stp = condInv.addItem(syms.stp, 1, world);
    CHECK(stp != nullptr);
    allocs = bytes = 0;
    {
      ScopedAllocCounter c(allocs, bytes);
      CHECK(!condInv.putState(*humanNpc, syms.stp, 0));
    }
    if constexpr(kCanCountAllocs)
      CHECK(allocs == 0 && bytes == 0);
    CHECK(!InventoryLazyContract::hasEquipState(condInv));
  }
  }

// ============================================================================
// 3. Two-Tier Lazy Allocation & Steady-State Reuse
// ============================================================================

void testTwoTierAllocationAndReuse(World& world, const TestSymbols& syms) {
  auto* armedNpc = world.addNpc(syms.humanNpc, Tempest::Vec3{200.f, 0.f, 200.f});
  auto* mageNpc  = world.addNpc(syms.humanNpc, Tempest::Vec3{250.f, 0.f, 200.f});
  CHECK(armedNpc != nullptr && mageNpc != nullptr);
  if(armedNpc == nullptr || mageNpc == nullptr)
    return;
  (void)armedNpc->mutableHandle();

  uint32_t mobIdx = 0;
  while(world.mobsiById(mobIdx) != nullptr)
    ++mobIdx;
  addContainer(world, 0x73000002u, 260.f, 0.f, 200.f);
  Interactive* mobsi = world.mobsiById(mobIdx);
  CHECK(mobsi != nullptr);
  if(mobsi == nullptr)
    return;

  // 3a. Armed NPC tier: equip armor..shield & switch active melee/range/fist -> ONLY EquipState (extra == nullptr)!
  {
    Inventory& inv = const_cast<Inventory&>(armedNpc->inventory());
    inv.addItem(syms.arm, 1, world);
    inv.addItem(syms.blt, 1, world);
    inv.addItem(syms.amu, 1, world);
    inv.addItem(syms.rng, 2, world);
    inv.addItem(syms.swd, 1, world);
    inv.addItem(syms.bow, 1, world);
    inv.addItem(syms.arw, 10, world);
    inv.addItem(syms.shd, 1, world);
    CHECK(!InventoryLazyContract::hasEquipState(inv));

    // Pre-warm world.rules() (makeEffectEnv / stateSymbolBridge) outside ScopedAllocCounter
    // so firstAllocs strictly measures Inventory::EquipState allocation.
    if(auto* warmNpc = world.addNpc(syms.humanNpc, Tempest::Vec3{900.f, 0.f, 900.f})) {
      Inventory warmInv;
      warmInv.addItem(syms.arm, 1, world);
      warmInv.addItem(syms.blt, 1, world);
      warmInv.addItem(syms.amu, 1, world);
      warmInv.addItem(syms.rng, 2, world);
      warmInv.addItem(syms.swd, 1, world);
      warmInv.addItem(syms.bow, 1, world);
      warmInv.addItem(syms.shd, 1, world);
      warmInv.addItem(syms.runes[0], 1, world);
      CHECK(warmInv.use(syms.arm, *warmNpc, Item::NSLOT, true));
      CHECK(warmInv.use(syms.blt, *warmNpc, Item::NSLOT, true));
      CHECK(warmInv.use(syms.amu, *warmNpc, Item::NSLOT, true));
      CHECK(warmInv.use(syms.rng, *warmNpc, Item::NSLOT, true));
      CHECK(warmInv.use(syms.swd, *warmNpc, Item::NSLOT, true));
      CHECK(warmInv.use(syms.bow, *warmNpc, Item::NSLOT, true));
      CHECK(warmInv.use(syms.shd, *warmNpc, Item::NSLOT, true));
      CHECK(warmInv.use(syms.runes[0], *warmNpc, Item::NSLOT, true));
      warmInv.unequipWeapons(world.rules(), *warmNpc);
      warmInv.unequipArmor(world.rules(), *warmNpc);
      }

    uint64_t firstAllocs = 0, firstBytes = 0;
    {
      ScopedAllocCounter c(firstAllocs, firstBytes);
      CHECK(inv.use(syms.arm, *armedNpc, Item::NSLOT, true));
    }
    if constexpr(kCanCountAllocs) {
      CHECK(firstAllocs == 1u);
      CHECK(firstBytes == uint64_t(InventoryLazyContract::equipStateBytes()));
      }
    CHECK(InventoryLazyContract::hasEquipState(inv));
    CHECK(!InventoryLazyContract::hasExtraSlots(inv));

    uint64_t restAllocs = 0, restBytes = 0;
    {
      ScopedAllocCounter c(restAllocs, restBytes);
      CHECK(inv.use(syms.blt, *armedNpc, Item::NSLOT, true));
      CHECK(inv.use(syms.amu, *armedNpc, Item::NSLOT, true));
      CHECK(inv.use(syms.rng, *armedNpc, Item::NSLOT, true));
      CHECK(inv.use(syms.rng, *armedNpc, Item::NSLOT, true));
      CHECK(inv.use(syms.swd, *armedNpc, Item::NSLOT, true));
      CHECK(inv.use(syms.bow, *armedNpc, Item::NSLOT, true));
      CHECK(inv.use(syms.shd, *armedNpc, Item::NSLOT, true));
      CHECK(inv.currentArmor() != nullptr);
      CHECK(InventoryLazyContract::belt(inv) != nullptr);
      CHECK(InventoryLazyContract::amulet(inv) != nullptr);
      CHECK(InventoryLazyContract::ringL(inv) != nullptr);
      CHECK(InventoryLazyContract::ringR(inv) != nullptr);
      CHECK(inv.currentMeleeWeapon() != nullptr);
      CHECK(inv.currentRangedWeapon() != nullptr);
      CHECK(inv.currentShield() != nullptr);
      CHECK(!InventoryLazyContract::hasExtraSlots(inv));

      // 20+ steady-state active switches, unequips, re-equips & updateView -> 0 heap allocs & extra == nullptr.
      for(int k = 0; k < 10; ++k) {
        inv.switchActiveWeapon(*armedNpc, 1);
        CHECK(inv.activeWeapon() == inv.currentMeleeWeapon());
        inv.switchActiveWeapon(*armedNpc, 2);
        CHECK(inv.activeWeapon() == inv.currentRangedWeapon());
        inv.switchActiveWeapon(*armedNpc, Item::NSLOT);
        CHECK(inv.activeWeapon() == nullptr);
        inv.switchActiveWeaponFist();
        CHECK(InventoryLazyContract::activePtr(inv) == InventoryLazyContract::meleeSlotAddr(inv));
        inv.switchActiveWeaponFist();
        CHECK(InventoryLazyContract::activePtr(inv) == nullptr);
        }
      for(int k = 0; k < 5; ++k) {
        CHECK(inv.unequip(syms.swd, *armedNpc));
        CHECK(inv.equip(syms.swd, *armedNpc, true));
        inv.updateView(*armedNpc);
        }
      // Checking slots 3..10 on armed NPC without ExtraSlots must stay 0-alloc & extra == nullptr!
      inv.switchActiveWeapon(*armedNpc, 3);
      inv.switchActiveWeapon(*armedNpc, 10);
      CHECK(!inv.clearSlot(*armedNpc, "", false));
      inv.putAmmunition(*armedNpc, 0, "");
      inv.setCurrentItem(0);
      inv.setStateItem(0);
    }
    if constexpr(kCanCountAllocs)
      CHECK(restAllocs == 0 && restBytes == 0);
    CHECK(InventoryLazyContract::hasEquipState(inv));
    CHECK(!InventoryLazyContract::hasExtraSlots(inv));
  }

  // 3b. Caster / model-slot tier: numslot[0..7], 9th rune rejection, putToSlot, putAmmunition, putState, moveItem.
  {
    Inventory& inv = const_cast<Inventory&>(mageNpc->inventory());
    for(size_t r : syms.runes)
      inv.addItem(r, 1, world);
    inv.addItem(syms.arw, 5, world);
    inv.addItem(syms.pot, 3, world);
    CHECK(!InventoryLazyContract::hasEquipState(inv));

    uint64_t firstExtraAllocs = 0, firstExtraBytes = 0;
    {
      ScopedAllocCounter c(firstExtraAllocs, firstExtraBytes);
      CHECK(inv.use(syms.runes[0], *mageNpc, Item::NSLOT, true));
    }
    if constexpr(kCanCountAllocs) {
      CHECK(firstExtraAllocs == 2u); // EquipState (88 B) + ExtraSlots (168 B)
      CHECK(firstExtraBytes == uint64_t(InventoryLazyContract::equipStateBytes() +
                                        InventoryLazyContract::extraSlotsBytes()));
      }
    CHECK(InventoryLazyContract::hasEquipState(inv));
    CHECK(InventoryLazyContract::hasExtraSlots(inv));
    CHECK(inv.currentSpell(0) != nullptr);

    // Fill slots 4..10 (numslot[1..7]) and verify 9th rune is rejected with 0 allocs.
    uint64_t steadyAllocs = 0, steadyBytes = 0;
    {
      ScopedAllocCounter c(steadyAllocs, steadyBytes);
      CHECK(inv.use(syms.runes[1], *mageNpc, 4, true));
      CHECK(inv.use(syms.runes[2], *mageNpc, 10, true));
      CHECK(inv.use(syms.runes[3], *mageNpc, Item::NSLOT, true));
      CHECK(inv.use(syms.runes[4], *mageNpc, Item::NSLOT, true));
      CHECK(inv.use(syms.runes[5], *mageNpc, Item::NSLOT, true));
      CHECK(inv.use(syms.runes[6], *mageNpc, Item::NSLOT, true));
      CHECK(inv.use(syms.runes[7], *mageNpc, Item::NSLOT, true));
      // All 8 slots now occupied; 9th rune must fail with 0 allocs.
      CHECK(!inv.use(syms.runes[8], *mageNpc, Item::NSLOT, true));

      for(int k = 0; k < 20; ++k) {
        const uint8_t s = static_cast<uint8_t>(3u + static_cast<unsigned>(k % 8));
        inv.switchActiveWeapon(*mageNpc, s);
        CHECK(inv.currentSpellSlot() == s);
        CHECK(inv.activeWeapon() == inv.currentSpell(static_cast<uint8_t>(s - 3u)));
        }
      inv.switchActiveSpell(1001, *mageNpc);
      CHECK(inv.currentSpellSlot() == 4);
      CHECK(inv.unequip(syms.runes[1], *mageNpc));
      CHECK(inv.use(syms.runes[1], *mageNpc, 4, true));
      inv.updateView(*mageNpc);
    }
    if constexpr(kCanCountAllocs)
      CHECK(steadyAllocs == 0 && steadyBytes == 0);

    // Model slots, ammo slot, state slot & moveItem to Interactive mobsi.
    inv.putToSlot(*mageNpc, syms.pot, "ZS_RIGHTHAND");
    CHECK(inv.slotItem("ZS_RIGHTHAND") != nullptr);
    inv.putAmmunition(*mageNpc, syms.arw, "ZS_RIGHTHAND");
    CHECK(InventoryLazyContract::ammotSlotItem(inv) != nullptr);
    inv.putAmmunition(*mageNpc, 0, "");
    CHECK(InventoryLazyContract::ammotSlotItem(inv) == nullptr);

    // putState with empty-scheme pot succeeds and sets stateItem -> putCurrentToSlot fills stateSlot.
    CHECK(inv.putState(*mageNpc, syms.pot, 0));
    CHECK(inv.hasStateItem());
    CHECK(InventoryLazyContract::stateItem(inv) == int32_t(syms.pot));
    inv.putCurrentToSlot(*mageNpc, "ZS_LEFTHAND");
    CHECK(inv.stateSlotItem() != nullptr);
    CHECK(InventoryLazyContract::stateSlotName(inv) == "ZS_LEFTHAND");
    CHECK(inv.clearSlot(*mageNpc, "ZS_LEFTHAND", false));
    CHECK(inv.stateSlotItem() == nullptr);

    // moveItem moves from inv's mdlSlots to mobsi's mdlSlots (allocating ExtraSlots on mobsi).
    CHECK(!InventoryLazyContract::hasEquipState(mobsi->inventory()));
    Inventory::moveItem(*mageNpc, inv, *mobsi);
    CHECK(InventoryLazyContract::mdlSlotsCount(inv) == 0u);
    CHECK(InventoryLazyContract::hasExtraSlots(mobsi->inventory()));
    CHECK(InventoryLazyContract::mdlSlotsCount(mobsi->inventory()) == 1u);
  }
  }

// ============================================================================
// 4. Move Safety, Active Pointer Invariance & TransformBack Lifecycle
// ============================================================================

struct TransformBackSaveArtifact final {
  std::vector<uint8_t> sessionBytes;
  uint32_t             npcId = uint32_t(-1);
  };

TransformBackSaveArtifact testMoveSafetyAndLifecycle(GameSession& session, World& world, const TestSymbols& syms) {
  TransformBackSaveArtifact tfArtifact;
  auto* ownerNpc = world.addNpc(syms.humanNpc, Tempest::Vec3{400.f, 0.f, 200.f});
  CHECK(ownerNpc != nullptr);
  if(ownerNpc == nullptr)
    return tfArtifact;

  // 4a. Move-construct and move-assign across active == &melee, fist, &range, and &numslot[k].
  {
    Inventory src;
    Item* armIt  = src.addItem(syms.arm, 1, world);
    Item* bltIt  = src.addItem(syms.blt, 1, world);
    Item* amuIt  = src.addItem(syms.amu, 1, world);
    Item* rngIt  = src.addItem(syms.rng, 2, world);
    Item* swdIt  = src.addItem(syms.swd, 1, world);
    Item* bowIt  = src.addItem(syms.bow, 1, world);
    Item* arwIt  = src.addItem(syms.arw, 5, world);
    Item* shdIt  = src.addItem(syms.shd, 1, world);
    Item* r2It   = src.addItem(syms.runes[2], 1, world);
    Item* potIt  = src.addItem(syms.pot, 2, world);
    CHECK(armIt && bltIt && amuIt && rngIt && swdIt && bowIt && arwIt && shdIt && r2It && potIt);

    CHECK(src.use(syms.arm, *ownerNpc, Item::NSLOT, true));
    CHECK(src.use(syms.blt, *ownerNpc, Item::NSLOT, true));
    CHECK(src.use(syms.amu, *ownerNpc, Item::NSLOT, true));
    CHECK(src.use(syms.rng, *ownerNpc, Item::NSLOT, true));
    CHECK(src.use(syms.rng, *ownerNpc, Item::NSLOT, true));
    CHECK(src.use(syms.swd, *ownerNpc, Item::NSLOT, true));
    CHECK(src.use(syms.bow, *ownerNpc, Item::NSLOT, true));
    CHECK(src.use(syms.shd, *ownerNpc, Item::NSLOT, true));
    CHECK(src.use(syms.runes[2], *ownerNpc, 5, true));
    src.putToSlot(*ownerNpc, syms.pot, "ZS_RIGHTHAND");
    src.putAmmunition(*ownerNpc, syms.arw, "ZS_RIGHTHAND");
    CHECK(src.putState(*ownerNpc, syms.pot, 0));
    src.putCurrentToSlot(*ownerNpc, "ZS_LEFTHAND");
    src.setCurrentItem(syms.pot);

    // Activate melee weapon -> move-construct -> verify active == &dst.equip->melee.
    src.switchActiveWeapon(*ownerNpc, 1);
    const Item* const expectedSwd = src.activeWeapon();
    CHECK(expectedSwd == swdIt);
    const int32_t edgeBeforeMove = ownerNpc->handle().damage[DamageType::EDGE];
    CHECK(edgeBeforeMove > 0);

    Inventory movedCtor(std::move(src));
    CHECK(!InventoryLazyContract::hasEquipState(src));
    CHECK(src.isEmpty());
    CHECK(src.activeWeapon() == nullptr);
    CHECK(src.currentArmor() == nullptr);
    CHECK(src.currentMeleeWeapon() == nullptr);
    CHECK(src.currentRangedWeapon() == nullptr);
    CHECK(src.currentShield() == nullptr);
    CHECK(src.currentSpell(2) == nullptr);
    CHECK(src.currentSpellSlot() == Item::NSLOT);
    CHECK(!src.hasStateItem());
    CHECK(src.slotItem("ZS_RIGHTHAND") == nullptr);
    CHECK(src.stateSlotItem() == nullptr);

    CHECK(InventoryLazyContract::hasEquipState(movedCtor));
    CHECK(InventoryLazyContract::hasExtraSlots(movedCtor));
    CHECK(movedCtor.activeWeapon() == expectedSwd);
    CHECK(InventoryLazyContract::activePtr(movedCtor) == InventoryLazyContract::meleeSlotAddr(movedCtor));
    CHECK(movedCtor.currentArmor() == armIt);
    CHECK(movedCtor.currentShield() == shdIt);
    CHECK(movedCtor.slotItem("ZS_RIGHTHAND") != nullptr);
    CHECK(movedCtor.stateSlotItem() != nullptr);
    CHECK(InventoryLazyContract::ammotSlotItem(movedCtor) == arwIt);
    CHECK(InventoryLazyContract::curItem(movedCtor) == int32_t(syms.pot));

    // Switch to ranged weapon -> move-assign -> verify active == &dst.equip->range.
    movedCtor.switchActiveWeapon(*ownerNpc, 2);
    CHECK(movedCtor.activeWeapon() == bowIt);
    Inventory movedAssign;
    movedAssign = std::move(movedCtor);
    CHECK(!InventoryLazyContract::hasEquipState(movedCtor));
    CHECK(movedCtor.isEmpty());
    CHECK(movedAssign.activeWeapon() == bowIt);
    CHECK(InventoryLazyContract::activePtr(movedAssign) == InventoryLazyContract::rangeSlotAddr(movedAssign));

    // Switch to rune slot 5 (numslot[2]) -> move-construct -> verify currentSpellSlot() == 5.
    movedAssign.switchActiveWeapon(*ownerNpc, 5);
    CHECK(movedAssign.currentSpellSlot() == 5);
    CHECK(movedAssign.activeWeapon() == r2It);

    Inventory movedSpell(std::move(movedAssign));
    CHECK(!InventoryLazyContract::hasEquipState(movedAssign));
    CHECK(movedSpell.currentSpellSlot() == 5);
    CHECK(movedSpell.activeWeapon() == r2It);
    CHECK(InventoryLazyContract::activePtr(movedSpell) == InventoryLazyContract::numSlotAddr(movedSpell, 2));

    // Self-move check on populated inventory preserves all slots & active pointer.
    moveAssignInventory(movedSpell, movedSpell);
    CHECK(InventoryLazyContract::hasEquipState(movedSpell));
    CHECK(InventoryLazyContract::hasExtraSlots(movedSpell));
    CHECK(movedSpell.currentArmor() == armIt);
    CHECK(movedSpell.currentSpellSlot() == 5);
    CHECK(movedSpell.activeWeapon() == r2It);
    CHECK(InventoryLazyContract::activePtr(movedSpell) == InventoryLazyContract::numSlotAddr(movedSpell, 2));

    // Test fist mode across move (active == &melee while melee == nullptr).
    movedSpell.unequip(swdIt, *ownerNpc);
    movedSpell.switchActiveWeapon(*ownerNpc, Item::NSLOT);
    movedSpell.switchActiveWeaponFist();
    CHECK(!movedSpell.isEmpty());
    CHECK(movedSpell.activeWeapon() == nullptr);
    CHECK(InventoryLazyContract::activePtr(movedSpell) == InventoryLazyContract::meleeSlotAddr(movedSpell));

    Inventory movedFist(std::move(movedSpell));
    CHECK(InventoryLazyContract::activePtr(movedFist) == InventoryLazyContract::meleeSlotAddr(movedFist));
    CHECK(movedFist.activeWeapon() == nullptr);
    movedFist.switchActiveWeaponFist(); // toggles back to nullptr
    CHECK(InventoryLazyContract::activePtr(movedFist) == nullptr);

    // Unequip remaining items cleanly on movedFist and verify stats restore to 0.
    movedFist.unequipWeapons(world.rules(), *ownerNpc);
    movedFist.unequipArmor(world.rules(), *ownerNpc);
    movedFist.unequip(r2It, *ownerNpc);
    CHECK(ownerNpc->protection(PROT_EDGE) == 0);
    CHECK(ownerNpc->handle().damage[DamageType::EDGE] == 0);
    CHECK(ownerNpc->handle().damage[DamageType::POINT] == 0);

    // Self-move check & empty save on moved-from src.
    moveAssignInventory(src, src);
    CHECK(!InventoryLazyContract::hasEquipState(src));
    CHECK(src.isEmpty());
    std::vector<uint8_t> buf;
    buf.reserve(16384);
    Tempest::MemWriter w(buf);
    Serialize          fout(w);
    fout.setContext(&world);
    fout.setEntry("empty_moved_from");
    src.save(fout);
  }

  // 4b. Npc::TransformBack round-trip via public Npc::transformInto / transformBack & GameSession save/load.
  // Path A: Equipped melee + switchActiveWeapon(1) with weaponState() == NoWeapon preserves activeWeapon() across transformBack.
  {
    auto* tfNpcA = world.addNpc(syms.humanNpc, Tempest::Vec3{450.f, 0.f, 200.f});
    CHECK(tfNpcA != nullptr);
    if(tfNpcA == nullptr)
      return tfArtifact;
    tfNpcA->addItem(syms.arm, 1);
    tfNpcA->addItem(syms.swd, 1);
    tfNpcA->useItem(syms.arm, Item::NSLOT, true);
    tfNpcA->useItem(syms.swd, Item::NSLOT, true);
    const_cast<Inventory&>(tfNpcA->inventory()).switchActiveWeapon(*tfNpcA, 1);
    CHECK(tfNpcA->weaponState() == WeaponState::NoWeapon);
    CHECK(tfNpcA->currentArmor() != nullptr);
    CHECK(tfNpcA->currentMeleeWeapon() != nullptr);
    CHECK(tfNpcA->activeWeapon() == tfNpcA->currentMeleeWeapon());

    // Local transformInto -> transformBack round-trip (Path A).
    CHECK(tfNpcA->transformInto(syms.sheepNpc));
    CHECK(tfNpcA->isTransformed());
    CHECK(!InventoryLazyContract::hasEquipState(tfNpcA->inventory()));
    CHECK(tfNpcA->activeWeapon() == nullptr);

    tfNpcA->transformBack();
    CHECK(!tfNpcA->isTransformed());
    CHECK(InventoryLazyContract::hasEquipState(tfNpcA->inventory()));
    CHECK(tfNpcA->weaponState() == WeaponState::NoWeapon);
    CHECK(tfNpcA->currentArmor() != nullptr);
    CHECK(tfNpcA->currentMeleeWeapon() != nullptr);
    CHECK(tfNpcA->activeWeapon() == tfNpcA->currentMeleeWeapon());

    // Transform again and save entire GameSession while transformed; reload runs after session.reset() so only one GameSession lives at a time.
    CHECK(tfNpcA->transformInto(syms.sheepNpc));
    CHECK(tfNpcA->isTransformed());
    tfArtifact.npcId = world.npcId(tfNpcA);
    CHECK(tfArtifact.npcId != uint32_t(-1));

    {
      Tempest::MemWriter writer(tfArtifact.sessionBytes);
      Serialize          fout(writer);
      Tempest::Pixmap    emptyThumb;
      session.save(fout, "TransformBack Inventory Save", emptyThumb);
    }
    CHECK(!tfArtifact.sessionBytes.empty());

    // Restore original session NPC state.
    tfNpcA->transformBack();
    CHECK(tfNpcA->activeWeapon() == tfNpcA->currentMeleeWeapon());
  }

  // Path B: setToFightMode(syms.swd) sets W1H; transformBack() calls closeWeapon(true) -> clears active & melee damage.
  {
    auto* tfNpcB = world.addNpc(syms.humanNpc, Tempest::Vec3{465.f, 0.f, 200.f});
    CHECK(tfNpcB != nullptr);
    if(tfNpcB == nullptr)
      return tfArtifact;
    tfNpcB->addItem(syms.arm, 1);
    tfNpcB->addItem(syms.swd, 1);
    tfNpcB->useItem(syms.arm, Item::NSLOT, true);
    tfNpcB->setToFightMode(syms.swd);
    CHECK(tfNpcB->weaponState() == WeaponState::W1H);
    CHECK(tfNpcB->currentArmor() != nullptr);
    CHECK(tfNpcB->currentMeleeWeapon() != nullptr);
    CHECK(tfNpcB->activeWeapon() == tfNpcB->currentMeleeWeapon());
    CHECK(tfNpcB->handle().damage[DamageType::EDGE] > 0);

    CHECK(tfNpcB->transformInto(syms.sheepNpc));
    CHECK(tfNpcB->isTransformed());
    CHECK(!InventoryLazyContract::hasEquipState(tfNpcB->inventory()));
    CHECK(tfNpcB->activeWeapon() == nullptr);

    tfNpcB->transformBack();
    CHECK(!tfNpcB->isTransformed());
    CHECK(InventoryLazyContract::hasEquipState(tfNpcB->inventory()));
    CHECK(tfNpcB->weaponState() == WeaponState::NoWeapon);
    CHECK(tfNpcB->currentArmor() != nullptr);
    CHECK(tfNpcB->currentMeleeWeapon() != nullptr);
    CHECK(tfNpcB->activeWeapon() == nullptr);
    CHECK(tfNpcB->handle().damage[DamageType::EDGE] == 0);
  }

  // 4c. delItem / delItemByUid & Inventory::transfer / transferByUid on equipped NPCs into Interactive container.
  {
    auto* delNpc = world.addNpc(syms.humanNpc, Tempest::Vec3{480.f, 0.f, 200.f});
    CHECK(delNpc != nullptr);
    if(delNpc != nullptr) {
      Inventory& delInv = const_cast<Inventory&>(delNpc->inventory());
      Item* dArm  = delInv.addItem(syms.arm, 1, world);
      Item* dSwd  = delInv.addItem(syms.swd, 1, world);
      Item* dRune = delInv.addItem(syms.runes[2], 1, world);
      Item* dPot  = delInv.addItem(syms.pot, 1, world);
      CHECK(dArm != nullptr && dSwd != nullptr && dRune != nullptr && dPot != nullptr);
      if(dArm != nullptr && dSwd != nullptr && dRune != nullptr && dPot != nullptr) {
        const modkit::ItemUid armUid  = dArm->uid();
        const modkit::ItemUid runeUid = dRune->uid();
        const modkit::ItemUid potUid  = dPot->uid();

        delNpc->useItem(syms.arm, Item::NSLOT, true);
        delNpc->useItem(syms.swd, Item::NSLOT, true);
        delInv.switchActiveWeapon(*delNpc, 1);
        delNpc->useItem(syms.runes[2], 5, true);
        delInv.putToSlot(*delNpc, syms.pot, "ZS_RIGHTHAND");

        CHECK(delNpc->currentArmor() == dArm);
        CHECK(delNpc->currentMeleeWeapon() == dSwd);
        CHECK(delNpc->activeWeapon() == dSwd);
        CHECK(delInv.currentSpell(2) == dRune);
        CHECK(delInv.slotItem("ZS_RIGHTHAND") == dPot);
        CHECK(delNpc->protection(PROT_EDGE) > 0);
        CHECK(delNpc->handle().damage[DamageType::EDGE] > 0);

        delInv.delItem(syms.swd, 1, *delNpc);
        CHECK(delNpc->currentMeleeWeapon() == nullptr);
        CHECK(delNpc->activeWeapon() == nullptr);
        CHECK(delNpc->handle().damage[DamageType::EDGE] == 0);
        CHECK(delInv.itemCount(syms.swd) == 0u);

        delInv.delItemByUid(armUid, 1, *delNpc);
        CHECK(delNpc->currentArmor() == nullptr);
        CHECK(delNpc->protection(PROT_EDGE) == 0);
        CHECK(delInv.itemCount(syms.arm) == 0u);

        delInv.switchActiveWeapon(*delNpc, 5);
        CHECK(delInv.activeWeapon() == dRune);
        delInv.delItemByUid(runeUid, 1, *delNpc);
        CHECK(delInv.currentSpell(2) == nullptr);
        CHECK(delInv.activeWeapon() == nullptr);
        CHECK(delInv.itemCount(syms.runes[2]) == 0u);

        delInv.delItemByUid(potUid, 1, *delNpc);
        CHECK(delInv.slotItem("ZS_RIGHTHAND") == nullptr);
        CHECK(InventoryLazyContract::mdlSlotsCount(delInv) == 0u);
        CHECK(delInv.itemCount(syms.pot) == 0u);

        std::vector<uint8_t> delSave;
        Tempest::MemWriter   w(delSave);
        Serialize            fout(w);
        fout.setContext(&world);
        fout.setEntry("post_del_inv");
        delInv.save(fout);
        }
      }

    Interactive* dstChest = world.mobsiById(0);
    auto*        xferNpc  = world.addNpc(syms.humanNpc, Tempest::Vec3{510.f, 0.f, 200.f});
    CHECK(dstChest != nullptr && dstChest->isContainer() && xferNpc != nullptr);
    if(dstChest != nullptr && dstChest->isContainer() && xferNpc != nullptr) {
      Inventory& dstInv  = const_cast<Inventory&>(dstChest->inventory());
      Inventory& xferInv = const_cast<Inventory&>(xferNpc->inventory());
      CHECK(!InventoryLazyContract::hasEquipState(dstInv));

      Item* xSwd = xferInv.addItem(syms.swd, 1, world);
      Item* xArm = xferInv.addItem(syms.arm, 1, world);
      CHECK(xSwd != nullptr && xArm != nullptr);
      if(xSwd != nullptr && xArm != nullptr) {
        const modkit::ItemUid xArmUid = xArm->uid();
        xferNpc->useItem(syms.swd, Item::NSLOT, true);
        xferNpc->useItem(syms.arm, Item::NSLOT, true);
        xferInv.switchActiveWeapon(*xferNpc, 1);
        CHECK(xferNpc->activeWeapon() == xSwd);
        CHECK(xferNpc->handle().damage[DamageType::EDGE] > 0);
        CHECK(xferNpc->protection(PROT_EDGE) > 0);

        CHECK(Inventory::transfer(dstInv, xferInv, xferNpc, syms.swd, 1, world) == 1u);
        CHECK(xferNpc->currentMeleeWeapon() == nullptr);
        CHECK(xferNpc->activeWeapon() == nullptr);
        CHECK(xferNpc->handle().damage[DamageType::EDGE] == 0);
        CHECK(dstInv.itemCount(syms.swd) == 1u);
        CHECK(dstInv.getItem(syms.swd) != nullptr && !dstInv.getItem(syms.swd)->isEquipped());
        CHECK(!InventoryLazyContract::hasEquipState(dstInv));

        CHECK(Inventory::transferByUid(dstInv, xferInv, xferNpc, xArmUid, 1, world) == 1u);
        CHECK(xferNpc->currentArmor() == nullptr);
        CHECK(xferNpc->protection(PROT_EDGE) == 0);
        CHECK(dstInv.itemCount(syms.arm) == 1u);
        CHECK(dstInv.getItem(syms.arm) != nullptr && !dstInv.getItem(syms.arm)->isEquipped());
        CHECK(!InventoryLazyContract::hasEquipState(dstInv));
        }
      }
  }
  return tfArtifact;
  }

void verifyTransformBackReload(Gothic& gothic, const TransformBackSaveArtifact& tfArtifact) {
  CHECK(!tfArtifact.sessionBytes.empty());
  CHECK(tfArtifact.npcId != uint32_t(-1));
  if(tfArtifact.sessionBytes.empty() || tfArtifact.npcId == uint32_t(-1))
    return;
  Tempest::MemReader reader(tfArtifact.sessionBytes);
  Serialize          fin(reader);
  auto               reloaded = std::make_unique<GameSession>(fin, gothic.createStandaloneRules());
  World*             rw       = reloaded->world();
  CHECK(rw != nullptr);
  if(rw == nullptr)
    return;
  Npc* rTf = rw->npcById(tfArtifact.npcId);
  CHECK(rTf != nullptr);
  if(rTf != nullptr) {
    CHECK(rTf->isTransformed());
    CHECK(!InventoryLazyContract::hasEquipState(rTf->inventory()));
    rTf->transformBack();
    CHECK(!rTf->isTransformed());
    CHECK(rTf->weaponState() == WeaponState::NoWeapon);
    CHECK(rTf->currentArmor() != nullptr);
    CHECK(rTf->currentMeleeWeapon() != nullptr);
    CHECK(rTf->activeWeapon() == rTf->currentMeleeWeapon());
    }
  }

// ============================================================================
// 5. Binary Save-Format & End-to-End GameSession Functional Parity
// ============================================================================

void testSaveFormatAndFunctionalParity(World& world, const TestSymbols& syms) {
  auto* lazyNpc = world.addNpc(syms.humanNpc, Tempest::Vec3{600.f, 0.f, 200.f});
  auto* baseNpc = world.addNpc(syms.humanNpc, Tempest::Vec3{640.f, 0.f, 200.f});
  CHECK(lazyNpc != nullptr && baseNpc != nullptr);
  if(lazyNpc == nullptr || baseNpc == nullptr)
    return;

  auto compareBinarySaves = [&](const char* label, const Inventory& lazyInv, const BaselineInlineInventory& baseInv) {
    std::vector<uint8_t> lazyZip, baseZip;
    {
      Tempest::MemWriter w(lazyZip);
      Serialize          fout(w);
      fout.setContext(&world);
      fout.setEntry("inventory");
      lazyInv.save(fout);
    }
    {
      Tempest::MemWriter w(baseZip);
      Serialize          fout(w);
      fout.setContext(&world);
      fout.setEntry("inventory");
      baseInv.save(fout);
    }
    const auto lazyEntries = extractZipEntries(lazyZip, "inventory");
    const auto baseEntries = extractZipEntries(baseZip, "inventory");
    CHECK(lazyEntries.size() == 1u && baseEntries.size() == 1u);
    if(lazyEntries.size() == 1u && baseEntries.size() == 1u) {
      if(lazyEntries[0].payload != baseEntries[0].payload) {
        std::fprintf(stderr, "Binary save mismatch for case '%s' (lazy=%zu B, base=%zu B)\n",
                     label, lazyEntries[0].payload.size(), baseEntries[0].payload.size());
        CHECK(false);
        }
      }
    };

  // (a) Empty inventory.
  {
    Inventory               lazyEmpty;
    BaselineInlineInventory baseEmpty;
    compareBinarySaves("empty", lazyEmpty, baseEmpty);
  }

  // (b) Container with items (equip == nullptr).
  {
    Inventory               lazyChest;
    BaselineInlineInventory baseChest;
    Item* lh = lazyChest.addItem(syms.herb, 4, world);
    Item* lg = lazyChest.addItem(syms.gld, 33, world);
    Item* bh = baseChest.addItem(syms.herb, 4, world);
    Item* bg = baseChest.addItem(syms.gld, 33, world);
    CHECK(lh && lg && bh && bg);
    bh->setUid(lh->uid());
    bg->setUid(lg->uid());
    CHECK(!InventoryLazyContract::hasEquipState(lazyChest));
    compareBinarySaves("container_items", lazyChest, baseChest);
  }

  // (c) Armed NPC (equip != nullptr, extra == nullptr): active melee, active fist, active range.
  {
    Inventory               lazyArmed;
    BaselineInlineInventory baseArmed;
    auto addPair = [&](size_t sym, size_t cnt) {
      Item* li = lazyArmed.addItem(sym, cnt, world);
      Item* bi = baseArmed.addItem(sym, cnt, world);
      CHECK(li != nullptr && bi != nullptr);
      if(li != nullptr && bi != nullptr)
        bi->setUid(li->uid());
      };
    addPair(syms.arm, 1);
    addPair(syms.blt, 1);
    addPair(syms.amu, 1);
    addPair(syms.rng, 1);
    addPair(syms.swd, 1);
    addPair(syms.bow, 1);
    addPair(syms.shd, 1);

    for(size_t sym : {syms.arm, syms.blt, syms.amu, syms.rng, syms.swd, syms.bow, syms.shd}) {
      CHECK(lazyArmed.use(sym, *lazyNpc, Item::NSLOT, true));
      CHECK(baseArmed.use(sym, *baseNpc, Item::NSLOT, true));
      }
    CHECK(!InventoryLazyContract::hasExtraSlots(lazyArmed));

    lazyArmed.switchActiveWeapon(*lazyNpc, 1);
    baseArmed.switchActiveWeapon(*baseNpc, 1);
    compareBinarySaves("armed_melee", lazyArmed, baseArmed);

    lazyArmed.switchActiveWeapon(*lazyNpc, 2);
    baseArmed.switchActiveWeapon(*baseNpc, 2);
    compareBinarySaves("armed_range", lazyArmed, baseArmed);

    lazyArmed.switchActiveWeapon(*lazyNpc, Item::NSLOT);
    baseArmed.switchActiveWeapon(*baseNpc, Item::NSLOT);
    lazyArmed.switchActiveWeaponFist();
    baseArmed.switchActiveWeaponFist();
    compareBinarySaves("armed_fist", lazyArmed, baseArmed);
  }

  // (d) Full-slot NPC (equip != nullptr, extra != nullptr): active rune, mdlSlots, ammotSlot, stateSlot, curItem, stateItem.
  {
    Inventory               lazyFull;
    BaselineInlineInventory baseFull;
    auto addPair = [&](size_t sym, size_t cnt) {
      Item* li = lazyFull.addItem(sym, cnt, world);
      Item* bi = baseFull.addItem(sym, cnt, world);
      CHECK(li != nullptr && bi != nullptr);
      if(li != nullptr && bi != nullptr)
        bi->setUid(li->uid());
      };
    addPair(syms.arm, 1);
    addPair(syms.swd, 1);
    addPair(syms.bow, 1);
    addPair(syms.arw, 12);
    addPair(syms.runes[0], 1);
    addPair(syms.runes[4], 1);
    addPair(syms.pot, 3);

    CHECK(lazyFull.use(syms.arm, *lazyNpc, Item::NSLOT, true));
    CHECK(baseFull.use(syms.arm, *baseNpc, Item::NSLOT, true));
    CHECK(lazyFull.use(syms.swd, *lazyNpc, Item::NSLOT, true));
    CHECK(baseFull.use(syms.swd, *baseNpc, Item::NSLOT, true));
    CHECK(lazyFull.use(syms.bow, *lazyNpc, Item::NSLOT, true));
    CHECK(baseFull.use(syms.bow, *baseNpc, Item::NSLOT, true));
    CHECK(lazyFull.use(syms.runes[0], *lazyNpc, 3, true));
    CHECK(baseFull.use(syms.runes[0], *baseNpc, 3, true));
    CHECK(lazyFull.use(syms.runes[4], *lazyNpc, 6, true));
    CHECK(baseFull.use(syms.runes[4], *baseNpc, 6, true));

    lazyFull.switchActiveWeapon(*lazyNpc, 6);
    baseFull.switchActiveWeapon(*baseNpc, 6);
    lazyFull.putToSlot(*lazyNpc, syms.pot, "ZS_RIGHTHAND");
    baseFull.putToSlot(*baseNpc, syms.pot, "ZS_RIGHTHAND");
    lazyFull.putAmmunition(*lazyNpc, syms.arw, "ZS_RIGHTHAND");
    baseFull.putAmmunition(*baseNpc, syms.arw, "ZS_RIGHTHAND");
    CHECK(lazyFull.putState(*lazyNpc, syms.pot, 0));
    CHECK(baseFull.putState(*baseNpc, syms.pot, 0));
    lazyFull.putCurrentToSlot(*lazyNpc, "ZS_LEFTHAND");
    baseFull.putCurrentToSlot(*baseNpc, "ZS_LEFTHAND");
    lazyFull.setCurrentItem(syms.herb);
    baseFull.setCurrentItem(syms.herb);

    compareBinarySaves("full_slot_npc", lazyFull, baseFull);
  }

  // (e) Current save layout and corrupt mdlSlots null-item filtering parity.
  {
    // Empty/unequipped save -> must load with !hasEquipState and !hasExtraSlots.
    std::vector<uint8_t> emptyZip;
    {
      BaselineInlineInventory baseCurrentEmpty;
      baseCurrentEmpty.addItem(syms.herb, 2, world);
      Tempest::MemWriter w(emptyZip);
      Serialize          fout(w);
      fout.setContext(&world);
      fout.setEntry("inventory");
      baseCurrentEmpty.save(fout);
    }
    {
      Tempest::MemReader r(emptyZip);
      Serialize          fin(r);
      fin.setContext(&world);
      CHECK(fin.setEntry("inventory"));
      Inventory loaded;
      loaded.load(fin, *lazyNpc);
      CHECK(loaded.itemCount(syms.herb) == 2u);
      CHECK(loaded.currentShield() == nullptr);
      CHECK(!InventoryLazyContract::hasEquipState(loaded));
      CHECK(!InventoryLazyContract::hasExtraSlots(loaded));
    }

    // Equipped save (armor + melee + active rune slot 4) -> loads cleanly with shield == nullptr.
    std::vector<uint8_t> armedZip;
    {
      BaselineInlineInventory baseCurrent;
      baseCurrent.addItem(syms.arm, 1, world);
      baseCurrent.addItem(syms.swd, 1, world);
      baseCurrent.addItem(syms.runes[1], 1, world);
      CHECK(baseCurrent.use(syms.arm, *baseNpc, Item::NSLOT, true));
      CHECK(baseCurrent.use(syms.swd, *baseNpc, Item::NSLOT, true));
      CHECK(baseCurrent.use(syms.runes[1], *baseNpc, 4, true));
      baseCurrent.switchActiveWeapon(*baseNpc, 4);

      Tempest::MemWriter w(armedZip);
      Serialize          fout(w);
      fout.setContext(&world);
      fout.setEntry("inventory");
      baseCurrent.save(fout);
    }
    {
      Tempest::MemReader r(armedZip);
      Serialize          fin(r);
      fin.setContext(&world);
      CHECK(fin.setEntry("inventory"));
      Inventory loaded;
      loaded.load(fin, *lazyNpc);
      CHECK(loaded.currentArmor() != nullptr);
      CHECK(loaded.currentMeleeWeapon() != nullptr);
      CHECK(loaded.currentShield() == nullptr);
      CHECK(loaded.currentSpell(1) != nullptr);
      CHECK(loaded.currentSpellSlot() == 4);
      CHECK(loaded.activeWeapon() == loaded.currentSpell(1));
    }

    // Corrupt mdlSlots null-item filtering (1 null + 1 valid -> keeps valid).
    auto writeCorruptMdlSlotsZip = [&](bool includeValidEntry) -> std::vector<uint8_t> {
      std::vector<uint8_t> zipBytes;
      Tempest::MemWriter   w(zipBytes);
      Serialize            fout(w);
      fout.setContext(&world);
      fout.setEntry("inventory");

      auto item0 = std::make_unique<Item>(world, syms.pot, Item::T_Inventory);
      fout.write(uint32_t(1));
      item0->save(fout);

      const uint32_t msz = 2u;
      fout.write(msz);
      fout.write(std::string("ZS_LEFTHAND"), uint32_t(-1)); // null item -> must be filtered
      if(includeValidEntry)
        fout.write(std::string("ZS_RIGHTHAND"), uint32_t(0));
      else
        fout.write(std::string("ZS_RIGHTHAND"), uint32_t(-1));

      fout.write(std::string(""), uint32_t(-1)); // ammotSlot
      fout.write(std::string(""), uint32_t(-1)); // stateSlot
      for(int k = 0; k < 16; ++k)                // armor..shield (8) + numslot[0..7] (8)
        fout.write(uint32_t(-1));
      fout.write(uint8_t(255));                  // active
      fout.write(int32_t(0), int32_t(0));        // curItem, stateItem
      return zipBytes;
      };

    {
      const auto bytesMixed = writeCorruptMdlSlotsZip(true);
      Tempest::MemReader r(bytesMixed);
      Serialize          fin(r);
      fin.setContext(&world);
      CHECK(fin.setEntry("inventory"));
      Inventory loaded;
      loaded.load(fin, *lazyNpc);
      CHECK(InventoryLazyContract::hasExtraSlots(loaded));
      CHECK(InventoryLazyContract::mdlSlotsCount(loaded) == 1u);
      CHECK(loaded.slotItem("ZS_LEFTHAND") == nullptr);
      CHECK(loaded.slotItem("ZS_RIGHTHAND") == loaded.itemByIndex(0));
    }
    {
      const auto bytesAllNull = writeCorruptMdlSlotsZip(false);
      Tempest::MemReader r(bytesAllNull);
      Serialize          fin(r);
      fin.setContext(&world);
      CHECK(fin.setEntry("inventory"));
      Inventory loaded;
      loaded.load(fin, *lazyNpc);
      CHECK(InventoryLazyContract::mdlSlotsCount(loaded) == 0u);
      CHECK(!InventoryLazyContract::hasExtraSlots(loaded));
      CHECK(!InventoryLazyContract::hasEquipState(loaded));
    }

    // implLoad exception safety: truncated stream mid-read leaves equip == nullptr and items.empty().
    {
      std::vector<uint8_t> truncZip;
      {
        Tempest::MemWriter w(truncZip);
        Serialize          fout(w);
        fout.setContext(&world);
        fout.setEntry("inventory");
        fout.write(uint32_t(1)); // declares 1 item, then truncates before Item payload
        fout.write(uint32_t(0));
      }
      if(auto* excNpc = world.addNpc(syms.humanNpc, Tempest::Vec3{620.f, 0.f, 200.f})) {
        Inventory corrupted;
        corrupted.addItem(syms.arm, 1, world);
        CHECK(corrupted.use(syms.arm, *excNpc, Item::NSLOT, true));
        CHECK(InventoryLazyContract::hasEquipState(corrupted));
        CHECK(!corrupted.isEmpty());

        Tempest::MemReader r(truncZip);
        Serialize          fin(r);
        fin.setContext(&world);
        CHECK(fin.setEntry("inventory"));
        bool threw = false;
        try {
          corrupted.load(fin, *excNpc);
        } catch(const std::exception&) {
          threw = true;
        }
        CHECK(threw);
        CHECK(!InventoryLazyContract::hasEquipState(corrupted));
        CHECK(corrupted.isEmpty());
        }
    }

    // Loading id == 1 with melee == nullptr (fist mode) and id == 3 with numslot[0] == nullptr.
    auto writeActiveNullSlotZip = [&](uint8_t activeId) -> std::vector<uint8_t> {
      std::vector<uint8_t> zipBytes;
      Tempest::MemWriter   w(zipBytes);
      Serialize            fout(w);
      fout.setContext(&world);
      fout.setEntry("inventory");
      fout.write(uint32_t(0));                     // items
      fout.write(uint32_t(0));                     // mdlSlots
      fout.write(std::string(""), uint32_t(-1));   // ammotSlot
      fout.write(std::string(""), uint32_t(-1));   // stateSlot
      for(int k = 0; k < 16; ++k)                  // armor..shield + numslot[0..7]
        fout.write(uint32_t(-1));
      fout.write(activeId);                        // active id
      fout.write(int32_t(0), int32_t(0));          // curItem, stateItem
      return zipBytes;
      };

    {
      const auto id1Zip = writeActiveNullSlotZip(uint8_t(1));
      Inventory  loadedId1;
      {
        Tempest::MemReader r(id1Zip);
        Serialize          fin(r);
        fin.setContext(&world);
        CHECK(fin.setEntry("inventory"));
        loadedId1.load(fin, *lazyNpc);
      }
      CHECK(InventoryLazyContract::hasEquipState(loadedId1));
      CHECK(!InventoryLazyContract::hasExtraSlots(loadedId1));
      CHECK(loadedId1.activeWeapon() == nullptr);
      CHECK(InventoryLazyContract::activePtr(loadedId1) == InventoryLazyContract::meleeSlotAddr(loadedId1));
      CHECK(!loadedId1.isEmpty());

      std::vector<uint8_t> rtBytes;
      {
        Tempest::MemWriter w(rtBytes);
        Serialize          fout(w);
        fout.setContext(&world);
        fout.setEntry("inventory");
        loadedId1.save(fout);
      }
      Inventory rtId1;
      {
        Tempest::MemReader r(rtBytes);
        Serialize          fin(r);
        fin.setContext(&world);
        CHECK(fin.setEntry("inventory"));
        rtId1.load(fin, *lazyNpc);
      }
      CHECK(InventoryLazyContract::hasEquipState(rtId1));
      CHECK(!InventoryLazyContract::hasExtraSlots(rtId1));
      CHECK(rtId1.activeWeapon() == nullptr);
      CHECK(InventoryLazyContract::activePtr(rtId1) == InventoryLazyContract::meleeSlotAddr(rtId1));
    }

    {
      const auto id3Zip = writeActiveNullSlotZip(uint8_t(3));
      Inventory  loadedId3;
      {
        Tempest::MemReader r(id3Zip);
        Serialize          fin(r);
        fin.setContext(&world);
        CHECK(fin.setEntry("inventory"));
        loadedId3.load(fin, *lazyNpc);
      }
      CHECK(InventoryLazyContract::hasEquipState(loadedId3));
      CHECK(InventoryLazyContract::hasExtraSlots(loadedId3));
      CHECK(loadedId3.activeWeapon() == nullptr);
      CHECK(loadedId3.currentSpellSlot() == 3);
      CHECK(InventoryLazyContract::activePtr(loadedId3) == InventoryLazyContract::numSlotAddr(loadedId3, 0));

      std::vector<uint8_t> rtBytes;
      {
        Tempest::MemWriter w(rtBytes);
        Serialize          fout(w);
        fout.setContext(&world);
        fout.setEntry("inventory");
        loadedId3.save(fout);
      }
      Inventory rtId3;
      {
        Tempest::MemReader r(rtBytes);
        Serialize          fin(r);
        fin.setContext(&world);
        CHECK(fin.setEntry("inventory"));
        rtId3.load(fin, *lazyNpc);
      }
      CHECK(InventoryLazyContract::hasEquipState(rtId3));
      CHECK(InventoryLazyContract::hasExtraSlots(rtId3));
      CHECK(rtId3.activeWeapon() == nullptr);
      CHECK(rtId3.currentSpellSlot() == 3);
      CHECK(InventoryLazyContract::activePtr(rtId3) == InventoryLazyContract::numSlotAddr(rtId3, 0));
    }
  }
  }

// (f) End-to-end GameSession ZIP save/load round-trip (hero + armed NPC + caster NPC + monster + spawned chest),
// run after session.reset() so at most one GameSession exists at any time.
void testEndToEndGameSessionParity(Gothic& gothic, const TestSymbols& syms) {
  {
    auto freshSession = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
    World* fw = freshSession->world();
    Npc*   fh = freshSession->player();
    CHECK(fw != nullptr && fh != nullptr);
    if(fw == nullptr || fh == nullptr)
      return;

    fh->addItem(syms.arm, 1);
    fh->addItem(syms.swd, 1);
    fh->useItem(syms.arm, Item::NSLOT, true);
    fh->setToFightMode(syms.swd);

    Npc* fArmed  = fw->addNpc(syms.humanNpc, Tempest::Vec3{100.f, 0.f, 120.f});
    Npc* fCaster = fw->addNpc(syms.humanNpc, Tempest::Vec3{140.f, 0.f, 120.f});
    Npc* fWolf   = fw->addNpc(syms.wolfNpc,  Tempest::Vec3{220.f, 0.f, 120.f});
    CHECK(fArmed != nullptr && fCaster != nullptr && fWolf != nullptr);
    if(fArmed == nullptr || fCaster == nullptr || fWolf == nullptr)
      return;

    fArmed->addItem(syms.arm, 1);
    fArmed->addItem(syms.swd, 1);
    fArmed->useItem(syms.arm, Item::NSLOT, true);
    fArmed->setToFightMode(syms.swd);
    CHECK(InventoryLazyContract::hasEquipState(fArmed->inventory()));
    CHECK(!InventoryLazyContract::hasExtraSlots(fArmed->inventory()));

    fCaster->addItem(syms.runes[2], 1);
    fCaster->useItem(syms.runes[2], 5, true);
    const_cast<Inventory&>(fCaster->inventory()).switchActiveWeapon(*fCaster, 5);
    CHECK(InventoryLazyContract::hasExtraSlots(fCaster->inventory()));

    fWolf->addItem(syms.herb, 2);
    CHECK(!InventoryLazyContract::hasEquipState(fWolf->inventory()));

    Interactive* fChest = fw->mobsiById(0);
    CHECK(fChest != nullptr && fChest->isContainer());
    if(fChest != nullptr) {
      auto& fChestInv = const_cast<Inventory&>(fChest->inventory());
      CHECK(fChestInv.addItem(syms.herb, 4u, *fw) != nullptr);
      CHECK(fChestInv.addItem(syms.gld, 50u, *fw) != nullptr);
      CHECK(fChest->inventory().itemCount(syms.herb) == 4u);
      CHECK(fChest->inventory().itemCount(syms.gld) == 50u);
      CHECK(!InventoryLazyContract::hasEquipState(fChest->inventory()));
      }

    const uint32_t armedId  = fw->npcId(fArmed);
    const uint32_t casterId = fw->npcId(fCaster);
    const uint32_t wolfId   = fw->npcId(fWolf);

    std::vector<uint8_t> zipSave;
    {
      Tempest::MemWriter w(zipSave);
      Serialize          fout(w);
      Tempest::Pixmap    thumb;
      freshSession->save(fout, "Inventory Lazy Parity Save", thumb);
    }
    freshSession.reset();

    {
      Tempest::MemReader r(zipSave);
      Serialize          fin(r);
      auto               reloaded = std::make_unique<GameSession>(fin, gothic.createStandaloneRules());
      World*             rw       = reloaded->world();
      Npc*               rh       = reloaded->player();
      CHECK(rw != nullptr && rh != nullptr);
      if(rw == nullptr || rh == nullptr)
        return;

      CHECK(rh->currentArmor() != nullptr);
      CHECK(rh->activeWeapon() == rh->currentMeleeWeapon());
      CHECK(!InventoryLazyContract::hasExtraSlots(rh->inventory()));

      Npc* rArmed  = rw->npcById(armedId);
      Npc* rCaster = rw->npcById(casterId);
      Npc* rWolf   = rw->npcById(wolfId);
      CHECK(rArmed != nullptr && rCaster != nullptr && rWolf != nullptr);
      if(rArmed != nullptr) {
        CHECK(rArmed->currentArmor() != nullptr);
        CHECK(rArmed->activeWeapon() == rArmed->currentMeleeWeapon());
        CHECK(InventoryLazyContract::hasEquipState(rArmed->inventory()));
        CHECK(!InventoryLazyContract::hasExtraSlots(rArmed->inventory()));
        }
      if(rCaster != nullptr) {
        CHECK(rCaster->inventory().currentSpellSlot() == 5);
        CHECK(rCaster->activeWeapon() != nullptr);
        CHECK(InventoryLazyContract::hasExtraSlots(rCaster->inventory()));
        }
      if(rWolf != nullptr) {
        CHECK(rWolf->isMonster());
        CHECK(rWolf->itemCount(syms.herb) == 2u);
        CHECK(!InventoryLazyContract::hasEquipState(rWolf->inventory()));
        }
      Interactive* rChest = rw->mobsiById(0);
      CHECK(rChest != nullptr && rChest->isContainer());
      if(rChest != nullptr) {
        CHECK(rChest->inventory().itemCount(syms.herb) == 4u);
        CHECK(rChest->inventory().itemCount(syms.gld) == 50u);
        CHECK(!InventoryLazyContract::hasEquipState(rChest->inventory()));
        CHECK(!InventoryLazyContract::hasExtraSlots(rChest->inventory()));
        }

      // invalidateCond(*hero) on player NPC (owner.isPlayer() == true) unequips items whose conditions drop below requirement.
      CHECK(rh->isPlayer());
      CHECK(rh->attribute(ATR_STRENGTH) < 250);
      rh->addItem(syms.hvy, 1);
      rh->mutableHandle().attribute[ATR_STRENGTH] = 260;
      rh->useItem(syms.hvy, Item::NSLOT, false);
      const_cast<Inventory&>(rh->inventory()).switchActiveWeapon(*rh, 1);
      CHECK(rh->currentMeleeWeapon() != nullptr);
      CHECK(rh->currentMeleeWeapon()->clsId() == syms.hvy);
      CHECK(rh->activeWeapon() == rh->currentMeleeWeapon());
      CHECK(rh->handle().damage[DamageType::EDGE] > 0);
      rh->mutableHandle().attribute[ATR_STRENGTH] = 10;
      CHECK(rh->attribute(ATR_STRENGTH) < 250);
      const_cast<Inventory&>(rh->inventory()).invalidateCond(*rh);
      CHECK(rh->currentMeleeWeapon() == nullptr);
      CHECK(rh->activeWeapon() == nullptr);
      CHECK(rh->handle().damage[DamageType::EDGE] == 0);
      CHECK(rh->currentArmor() != nullptr);
    }
  }
  }

// ============================================================================
// 6. Paired Before/After Benchmarks (N = 1000 and N = 10000)
// ============================================================================

struct BenchStats final {
  double p50Us = 0.0;
  double p95Us = 0.0;
  };

BenchStats computeStatsUs(std::vector<double> samples) {
  std::sort(samples.begin(), samples.end());
  const size_t n = samples.size();
  BenchStats   s{};
  if(n == 0)
    return s;
  s.p50Us = (n % 2 == 1) ? samples[n / 2] : 0.5 * (samples[n / 2 - 1] + samples[n / 2]);
  const size_t idx95 = std::min(n - 1, size_t(double(n - 1) * 0.95));
  s.p95Us = samples[idx95];
  return s;
  }

void runPairedSuiteForN(World& world, const TestSymbols& syms, size_t n) {
  using Clock = std::chrono::steady_clock;
  constexpr size_t Rounds = 11;

  auto* benchNpc = world.addNpc(syms.humanNpc, Tempest::Vec3{800.f, 0.f, 200.f});
  CHECK(benchNpc != nullptr);
  if(benchNpc == nullptr)
    return;

  // Pre-build reusable non-inventory Item handles (ItemInstance includes RecordInstance prefix).
  auto armRec = std::make_shared<ItemInstance>();
  armRec->main_flag            = int32_t(ITM_CAT_ARMOR);
  armRec->protection[PROT_EDGE] = 15;
  auto swdRec = std::make_shared<ItemInstance>();
  swdRec->main_flag            = int32_t(ITM_CAT_NF);
  swdRec->flags                = ItemFlag::SWORD;
  swdRec->damage[DamageType::EDGE] = 20;
  swdRec->damage_type          = 1 << DamageType::EDGE;
  swdRec->damage_total         = 20;
  auto runeRec = std::make_shared<ItemInstance>();
  runeRec->main_flag           = int32_t(ITM_CAT_RUNE);
  runeRec->spell               = 1000;

  std::unique_ptr<Item> armProto = std::make_unique<Item>(world, armRec, uint32_t(syms.arm));
  std::unique_ptr<Item> swdProto = std::make_unique<Item>(world, swdRec, uint32_t(syms.swd));
  std::unique_ptr<Item> runProto = std::make_unique<Item>(world, runeRec, uint32_t(syms.runes[0]));
  armProto->setCount(200);
  swdProto->setCount(200);
  runProto->setCount(200);

  auto wrapSingleItem = [&](std::unique_ptr<Item>& proto) -> std::unique_ptr<Item> {
    auto it = std::make_unique<Item>(world, proto->handlePtr(), uint32_t(proto->clsId()));
    it->setCount(1);
    return it;
    };

  // --- Workload 1: Empty / Container / Unequipped population ---
  {
    auto benchEmpty = [&](auto& pool) -> double {
      const auto t0 = Clock::now();
      for(size_t i = 0; i < n; ++i) {
        using InvT = typename std::decay_t<decltype(pool)>::value_type;
        InvT tmp;
        bool acc = tmp.isEmpty();
        acc = acc && (tmp.currentArmor() == nullptr);
        acc = acc && (tmp.activeWeapon() == nullptr);
        acc = acc && (tmp.slotItem("ZS_RIGHTHAND") == nullptr);
        (void)tmp.clearSlot(*benchNpc, "", false);
        pool[i] = std::move(tmp);
        doNotOptimize(acc);
        doNotOptimize(pool[i]);
        }
      for(size_t i = 0; i < n; ++i)
        pool[i] = typename std::decay_t<decltype(pool)>::value_type{};
      std::atomic_signal_fence(std::memory_order_seq_cst);
      const auto t1 = Clock::now();
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      };

    uint64_t bAllocs = 0, bBytes = 0, aAllocs = 0, aBytes = 0;
    {
      std::vector<BaselineInlineInventory> bPool(n);
      ScopedAllocCounter c(bAllocs, bBytes);
      doNotOptimize(benchEmpty(bPool));
    }
    {
      std::vector<Inventory> aPool(n);
      ScopedAllocCounter c(aAllocs, aBytes);
      doNotOptimize(benchEmpty(aPool));
    }

    std::vector<BaselineInlineInventory> bPool(n);
    std::vector<Inventory>               aPool(n);
    std::vector<double>                  bSamples(Rounds), aSamples(Rounds);
    doNotOptimize(benchEmpty(bPool));
    doNotOptimize(benchEmpty(aPool));
    for(size_t r = 0; r < Rounds; ++r) {
      if((r % 2) == 0) {
        aSamples[r] = benchEmpty(aPool);
        bSamples[r] = benchEmpty(bPool);
        } else {
        bSamples[r] = benchEmpty(bPool);
        aSamples[r] = benchEmpty(aPool);
        }
      }
    const auto sb = computeStatsUs(bSamples);
    const auto sa = computeStatsUs(aSamples);
    const size_t beforeInlineBytes = n * sizeof(BaselineInlineInventory);
    const size_t afterInlineBytes  = n * sizeof(Inventory);
    std::printf("[bench N=%zu empty_unequipped] before: inline=%zu B, alloc=%llu/%llu B, p50=%.1f us (p95=%.1f us) | "
                "after: inline=%zu B, alloc=%llu/%llu B, p50=%.1f us (p95=%.1f us)\n",
                n, beforeInlineBytes,
                static_cast<unsigned long long>(bAllocs), static_cast<unsigned long long>(bBytes),
                sb.p50Us, sb.p95Us,
                afterInlineBytes,
                static_cast<unsigned long long>(aAllocs), static_cast<unsigned long long>(aBytes),
                sa.p50Us, sa.p95Us);
    if constexpr(kCanCountAllocs)
      CHECK(aAllocs == 0 && aBytes == 0);
  }

  // --- Workload 2: Armed NPC population (armor + melee + active weapon, extra == nullptr) ---
  {
    auto setupArmedPool = [&](auto& pool) {
      for(size_t i = 0; i < n; ++i) {
        pool[i].addItem(wrapSingleItem(armProto));
        pool[i].addItem(wrapSingleItem(swdProto));
        }
      };

    auto runArmed = [&](auto& pool) -> double {
      const auto t0 = Clock::now();
      for(size_t i = 0; i < n; ++i) {
        auto& inv = pool[i];
        inv.use(syms.arm, *benchNpc, Item::NSLOT, true);
        inv.use(syms.swd, *benchNpc, Item::NSLOT, true);
        inv.switchActiveWeapon(*benchNpc, 1);
        inv.switchActiveWeapon(*benchNpc, Item::NSLOT);
        inv.switchActiveWeapon(*benchNpc, 1);
        doNotOptimize(inv.activeWeapon());
        doNotOptimize(inv.currentArmor());
        inv.unequipWeapons(world.rules(), *benchNpc);
        inv.unequipArmor(world.rules(), *benchNpc);
        }
      std::atomic_signal_fence(std::memory_order_seq_cst);
      const auto t1 = Clock::now();
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      };

    std::vector<BaselineInlineInventory> bPool(n);
    std::vector<Inventory>               aPool(n);
    setupArmedPool(bPool);
    setupArmedPool(aPool);

    uint64_t bAllocs = 0, bBytes = 0, aAllocs = 0, aBytes = 0;
    {
      ScopedAllocCounter c(bAllocs, bBytes);
      doNotOptimize(runArmed(bPool));
    }
    {
      ScopedAllocCounter c(aAllocs, aBytes);
      doNotOptimize(runArmed(aPool));
    }
    for(size_t i = 0; i < n; ++i)
      CHECK(InventoryLazyContract::hasEquipState(aPool[i]) && !InventoryLazyContract::hasExtraSlots(aPool[i]));

    // Steady-state reuse after EquipState is already allocated (0 allocs on both!).
    uint64_t aSteadyAllocs = 0, aSteadyBytes = 0;
    {
      ScopedAllocCounter c(aSteadyAllocs, aSteadyBytes);
      doNotOptimize(runArmed(aPool));
    }

    std::vector<double> bSamples(Rounds), aSamples(Rounds);
    for(size_t r = 0; r < Rounds; ++r) {
      if((r % 2) == 0) {
        aSamples[r] = runArmed(aPool);
        bSamples[r] = runArmed(bPool);
        } else {
        bSamples[r] = runArmed(bPool);
        aSamples[r] = runArmed(aPool);
        }
      }
    const auto sb = computeStatsUs(bSamples);
    const auto sa = computeStatsUs(aSamples);
    const size_t beforeFootprint = n * sizeof(BaselineInlineInventory);
    const size_t afterFootprint  = n * (sizeof(Inventory) + InventoryLazyContract::equipStateBytes());
    std::printf("[bench N=%zu armed_npc] before: footprint=%zu B, first_alloc=%llu/%llu B, p50=%.1f us (p95=%.1f us) | "
                "after: footprint=%zu B, first_alloc=%llu/%llu B, steady_alloc=%llu/%llu B, p50=%.1f us (p95=%.1f us)\n",
                n, beforeFootprint,
                static_cast<unsigned long long>(bAllocs), static_cast<unsigned long long>(bBytes),
                sb.p50Us, sb.p95Us,
                afterFootprint,
                static_cast<unsigned long long>(aAllocs), static_cast<unsigned long long>(aBytes),
                static_cast<unsigned long long>(aSteadyAllocs), static_cast<unsigned long long>(aSteadyBytes),
                sa.p50Us, sa.p95Us);
    if constexpr(kCanCountAllocs) {
      CHECK(aAllocs == uint64_t(n));
      CHECK(aBytes == uint64_t(n) * uint64_t(InventoryLazyContract::equipStateBytes()));
      CHECK(aSteadyAllocs == 0 && aSteadyBytes == 0);
      }
  }

  // --- Workload 3: Mixed realistic world (70% unequipped/containers/monsters, 25% armed, 5% casters/slots) ---
  {
    auto setupMixed = [&](auto& pool) {
      for(size_t i = 0; i < n; ++i) {
        const size_t bucket = i % 20u;
        if(bucket < 14u) {
          // 70% unequipped / containers / monsters
          } else if(bucket < 19u) {
          // 25% armed NPCs
          pool[i].addItem(wrapSingleItem(armProto));
          pool[i].addItem(wrapSingleItem(swdProto));
          } else {
          // 5% casters / slot users
          pool[i].addItem(wrapSingleItem(armProto));
          pool[i].addItem(wrapSingleItem(runProto));
          }
        }
      };

    auto runMixed = [&](auto& pool) -> double {
      const auto t0 = Clock::now();
      for(size_t i = 0; i < n; ++i) {
        auto&        inv    = pool[i];
        const size_t bucket = i % 20u;
        if(bucket < 14u) {
          bool q = inv.isEmpty() && inv.currentArmor() == nullptr && inv.activeWeapon() == nullptr &&
                   inv.slotItem("ZS_RIGHTHAND") == nullptr;
          doNotOptimize(q);
          } else if(bucket < 19u) {
          inv.use(syms.arm, *benchNpc, Item::NSLOT, true);
          inv.use(syms.swd, *benchNpc, Item::NSLOT, true);
          inv.switchActiveWeapon(*benchNpc, 1);
          doNotOptimize(inv.activeWeapon());
          inv.unequipWeapons(world.rules(), *benchNpc);
          inv.unequipArmor(world.rules(), *benchNpc);
          } else {
          inv.use(syms.arm, *benchNpc, Item::NSLOT, true);
          inv.use(syms.runes[0], *benchNpc, 3, true);
          inv.switchActiveWeapon(*benchNpc, 3);
          doNotOptimize(inv.activeWeapon());
          inv.switchActiveWeapon(*benchNpc, Item::NSLOT);
          inv.unequip(inv.currentSpell(0), *benchNpc);
          inv.unequipArmor(world.rules(), *benchNpc);
          }
        }
      std::atomic_signal_fence(std::memory_order_seq_cst);
      const auto t1 = Clock::now();
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      };

    std::vector<BaselineInlineInventory> bPool(n);
    std::vector<Inventory>               aPool(n);
    setupMixed(bPool);
    setupMixed(aPool);

    uint64_t bAllocs = 0, bBytes = 0, aAllocs = 0, aBytes = 0;
    {
      ScopedAllocCounter c(bAllocs, bBytes);
      doNotOptimize(runMixed(bPool));
    }
    {
      ScopedAllocCounter c(aAllocs, aBytes);
      doNotOptimize(runMixed(aPool));
    }

    const size_t nArmed  = (n / 20u) * 5u;
    const size_t nCaster = (n / 20u) * 1u;
    const size_t expectedAllocs = nArmed + nCaster * 2u;
    const size_t expectedHeapBytes =
        (nArmed + nCaster) * InventoryLazyContract::equipStateBytes() +
        nCaster * InventoryLazyContract::extraSlotsBytes();

    std::vector<double> bSamples(Rounds), aSamples(Rounds);
    for(size_t r = 0; r < Rounds; ++r) {
      if((r % 2) == 0) {
        aSamples[r] = runMixed(aPool);
        bSamples[r] = runMixed(bPool);
        } else {
        bSamples[r] = runMixed(bPool);
        aSamples[r] = runMixed(aPool);
        }
      }
    const auto sb = computeStatsUs(bSamples);
    const auto sa = computeStatsUs(aSamples);
    const size_t beforeFootprint = n * sizeof(BaselineInlineInventory);
    const size_t afterFootprint  = n * sizeof(Inventory) + expectedHeapBytes;
    std::printf("[bench N=%zu mixed_70_25_5] before: footprint=%zu B, alloc=%llu/%llu B, p50=%.1f us (p95=%.1f us) | "
                "after: footprint=%zu B (saved=%zu B), alloc=%llu/%llu B, p50=%.1f us (p95=%.1f us)\n",
                n, beforeFootprint,
                static_cast<unsigned long long>(bAllocs), static_cast<unsigned long long>(bBytes),
                sb.p50Us, sb.p95Us,
                afterFootprint, beforeFootprint - afterFootprint,
                static_cast<unsigned long long>(aAllocs), static_cast<unsigned long long>(aBytes),
                sa.p50Us, sa.p95Us);
    if constexpr(kCanCountAllocs) {
      CHECK(aAllocs == uint64_t(expectedAllocs));
      CHECK(aBytes == uint64_t(expectedHeapBytes));
      }
  }
  }

void testItemVisualAndPlacedPhysicsPosContract(World& world, const TestSymbols& syms) {
  auto makeMat = [](float x, float y, float z) {
    Tempest::Matrix4x4 m = Tempest::Matrix4x4::mkIdentity();
    m.translate(x, y, z);
    return m;
    };

  // 1. Lazy Item::visual: T_Inventory stays unallocated across transforms/moves/reload; T_World allocates, moves, clears, and reloads.
  {
    const auto m1 = makeMat(11.f, 22.f, 33.f);
    const auto m2 = makeMat(44.f, 55.f, 66.f);
    Item invItem(world, syms.swd, Item::T_Inventory, m1);
    CHECK(!invItem.hasVisualAllocated() && !invItem.hasPhysicsTransform());

    invItem.setPosition(15.f, 25.f, 35.f);
    invItem.setObjMatrix(m1);
    invItem.setPhysicsMatrix(m2);
    invItem.clearView();
    CHECK(!invItem.hasVisualAllocated() && !invItem.hasPhysicsTransform());

    Item movedInv(std::move(invItem));
    CHECK(!movedInv.hasVisualAllocated() && !movedInv.hasPhysicsTransform());
    CHECK(std::abs(movedInv.position().x - 44.f) < 1e-4f);

    std::vector<uint8_t> bytes;
    {
      Tempest::MemWriter writer(bytes);
      Serialize          fout(writer);
      fout.setEntry("item_inv");
      movedInv.save(fout);
    }
    Tempest::MemReader reader(bytes);
    Serialize          fin(reader);
    CHECK(fin.setEntry("item_inv"));
    Item reloadedInv(world, fin, Item::T_Inventory);
    CHECK(!reloadedInv.hasVisualAllocated() && !reloadedInv.hasPhysicsTransform());
    CHECK(reloadedInv.clsId() == syms.swd);
    CHECK(std::abs(reloadedInv.position().x - 44.f) < 1e-4f);
  }
  {
    const auto mWorld = makeMat(100.f, 10.f, 200.f);
    Item worldItem(world, syms.swd, Item::T_World, mWorld);
    CHECK(worldItem.hasVisualAllocated() && !worldItem.hasPhysicsTransform());

    Item movedWorld(std::move(worldItem));
    CHECK(movedWorld.hasVisualAllocated() && !worldItem.hasVisualAllocated());

    std::vector<uint8_t> bytes;
    {
      Tempest::MemWriter writer(bytes);
      Serialize          fout(writer);
      fout.setEntry("item_world");
      movedWorld.save(fout);
    }
    movedWorld.clearView();
    CHECK(!movedWorld.hasVisualAllocated());
    movedWorld.setObjMatrix(makeMat(120.f, 12.f, 220.f));
    CHECK(!movedWorld.hasVisualAllocated());

    Tempest::MemReader reader(bytes);
    Serialize          fin(reader);
    CHECK(fin.setEntry("item_world"));
    Item reloadedWorld(world, fin, Item::T_World);
    CHECK(reloadedWorld.hasVisualAllocated() && !reloadedWorld.hasPhysicsTransform());
    CHECK(std::abs(reloadedWorld.position().x - 100.f) < 1e-4f);
  }

  // 2. Lazy PlacedObject::physicsPos: 0-alloc reuse and strict separation between saved pos/local and live physics override.
  {
    struct ProbePlacedObject final : PlacedObject {
      explicit ProbePlacedObject(World& w) : PlacedObject(w) { placement.path = "probe/physics_pos"; }
      void applyPhysics(const Tempest::Matrix4x4& m) { setPhysicsTransform(m); }
      };

    auto obj = std::make_unique<ProbePlacedObject>(world);
    const auto authored1 = makeMat(1.f, 2.f, 3.f);
    const auto authored2 = makeMat(4.f, 5.f, 6.f);
    const auto phys1     = makeMat(70.f, 80.f, 90.f);
    const auto phys2     = makeMat(71.f, 82.f, 93.f);

    CHECK(!obj->hasPhysicsTransform());
    obj->setLocalTransform(authored1);
    CHECK(!obj->hasPhysicsTransform());
    const size_t bytesWithoutPhys = obj->probeBaseBytes();

    obj->applyPhysics(phys1);
    CHECK(obj->hasPhysicsTransform());
    CHECK(std::abs(obj->position().x - 70.f) < 1e-4f);
    CHECK(std::abs(obj->localTransform().at(3, 0) - 1.f) < 1e-4f);
    CHECK(obj->probeBaseBytes() >= bytesWithoutPhys + sizeof(Tempest::Matrix4x4));

    uint64_t reuseAllocs = 0, reuseBytes = 0;
    {
      ScopedAllocCounter counter(reuseAllocs, reuseBytes);
      obj->applyPhysics(phys2);
    }
    CHECK(obj->hasPhysicsTransform());
    CHECK(std::abs(obj->position().x - 71.f) < 1e-4f);
    CHECK(std::abs(obj->localTransform().at(3, 0) - 1.f) < 1e-4f);
    if constexpr(kCanCountAllocs) {
      CHECK(reuseAllocs == 0u && reuseBytes == 0u);
      }

    // Saving while a live physics override is active must persist authored pos/local (not phys2) without disturbing live state.
    std::vector<uint8_t> bytes;
    {
      Tempest::MemWriter writer(bytes);
      Serialize          fout(writer);
      fout.setContext(&world);
      obj->save(fout);
    }
    CHECK(obj->hasPhysicsTransform());
    CHECK(std::abs(obj->position().x - 71.f) < 1e-4f);

    // Loading restores saved authored pos/local and clears any active live physics override.
    {
      Tempest::MemReader reader(bytes);
      Serialize          fin(reader);
      fin.setContext(&world);
      obj->load(fin);
    }
    CHECK(!obj->hasPhysicsTransform());
    CHECK(std::abs(obj->position().x - 1.f) < 1e-4f);
    CHECK(std::abs(obj->position().y - 2.f) < 1e-4f);
    CHECK(std::abs(obj->position().z - 3.f) < 1e-4f);
    CHECK(std::abs(obj->localTransform().at(3, 0) - 1.f) < 1e-4f);
    CHECK(obj->probeBaseBytes() == bytesWithoutPhys);

    // Authored transform updates clear physicsPos and restore authored pose.
    obj->applyPhysics(phys1);
    CHECK(obj->hasPhysicsTransform());
    obj->setGlobalTransform(authored2);
    CHECK(!obj->hasPhysicsTransform());
    CHECK(std::abs(obj->position().x - 4.f) < 1e-4f);
    CHECK(obj->probeBaseBytes() == bytesWithoutPhys);

    // Promoting a live pose to the authored pose preserves its matrix value.
    obj->applyPhysics(phys2);
    obj->setGlobalTransform(obj->transform());
    CHECK(!obj->hasPhysicsTransform());
    CHECK(std::abs(obj->position().x - 71.f) < 1e-4f);
    CHECK(std::abs(obj->position().y - 82.f) < 1e-4f);
    CHECK(std::abs(obj->position().z - 93.f) < 1e-4f);
    CHECK(obj->localTransform().at(3, 0) == 71.f);

    obj->applyPhysics(phys1);
    obj->setLocalTransform(authored1);
    CHECK(!obj->hasPhysicsTransform());
    CHECK(std::abs(obj->position().x - 1.f) < 1e-4f);
  }
  }

void testItemRecordCowContract(World& world, const TestSymbols& syms) {
  static_assert(sizeof(RecordInstance) <= 32, "RecordInstance must keep immutableTemplate inside existing padding");

  const auto identity = Tempest::Matrix4x4::mkIdentity();

  // 1. Sharing & 0-alloc warm creation on T_Inventory items.
  {
    Item warmSwd(world, syms.swd, Item::T_Inventory, identity);
    Item warmGld(world, syms.gld, Item::T_Inventory, identity);
    CHECK(warmSwd.isSharedRecord());
    CHECK(warmGld.isSharedRecord());
    CHECK(static_cast<const ItemInstance*>(&warmSwd.handle())->user_ptr == nullptr);

    Item sharedSwd(world, syms.swd, Item::T_Inventory, identity);
    CHECK(sharedSwd.isSharedRecord());
    CHECK(&sharedSwd.handle() == &warmSwd.handle());

    uint64_t warmAllocs = 0, warmBytes = 0;
    {
      ScopedAllocCounter counter(warmAllocs, warmBytes);
      Item zeroAllocSwd(world, syms.swd, Item::T_Inventory, identity);
      CHECK(zeroAllocSwd.isSharedRecord());
      CHECK(&zeroAllocSwd.handle() == &warmSwd.handle());
    }
    if constexpr(kCanCountAllocs) {
      CHECK(warmAllocs == 0u && warmBytes == 0u);
      }

    // 2. No-detach invariants: setCount, move construction, equal-owner stacking, ownerless addItemDyn.
    sharedSwd.setCount(42u);
    CHECK(sharedSwd.isSharedRecord());
    const ItemRecord* tmplPtr = &sharedSwd.handle();

    Item movedShared(std::move(sharedSwd));
    CHECK(movedShared.isSharedRecord());
    CHECK(&movedShared.handle() == tmplPtr);
    CHECK(static_cast<const ItemInstance*>(&movedShared.handle())->user_ptr == nullptr);

    Inventory inv;
    Item* g1 = inv.addItem(syms.gld, 10u, world);
    CHECK(g1 != nullptr && g1->isSharedRecord());
    auto g2 = std::make_unique<Item>(world, syms.gld, Item::T_Inventory, identity);
    g2->setCount(5u);
    Item* stacked = inv.addItem(std::move(g2));
    CHECK(stacked == g1 && stacked->count() == 15u && stacked->isSharedRecord());

    auto* dynOwnerless = world.addItemDyn(syms.swd, identity, size_t(-1));
    CHECK(dynOwnerless != nullptr);
    if(dynOwnerless != nullptr) {
      CHECK(dynOwnerless->isSharedRecord() && &dynOwnerless->handle() == tmplPtr);
      world.removeItem(*dynOwnerless);
      }
  }

  // 3. COW detach & mutation isolation (addItemDyn with owner, differing-owner stacking, move user_ptr update).
  {
    Item sibling(world, syms.swd, Item::T_Inventory, identity);
    const ItemRecord* tmplPtr = &sibling.handle();
    CHECK(sibling.isSharedRecord() && sibling.handle().owner == 0);

    auto* dynOwned = world.addItemDyn(syms.swd, identity, 77u);
    CHECK(dynOwned != nullptr);
    if(dynOwned != nullptr) {
      CHECK(!dynOwned->isSharedRecord());
      CHECK(&dynOwned->handle() != tmplPtr);
      CHECK(dynOwned->handle().owner == 77);
      CHECK(static_cast<const ItemInstance*>(&dynOwned->handle())->user_ptr == dynOwned);
      CHECK(sibling.isSharedRecord() && sibling.handle().owner == 0);
      world.removeItem(*dynOwned);
      }

    Inventory inv;
    Item* baseGold = inv.addItem(syms.gld, 10u, world);
    CHECK(baseGold != nullptr && baseGold->isSharedRecord());
    const ItemRecord* gldTmpl = &baseGold->handle();
    auto ownedGold = std::make_unique<Item>(world, syms.gld, Item::T_Inventory, identity);
    ownedGold->setCount(3u);
    ownedGold->mutableHandle().owner       = 42;
    ownedGold->mutableHandle().owner_guild = 5;
    Item* merged = inv.addItem(std::move(ownedGold));
    CHECK(merged == baseGold && !merged->isSharedRecord());
    CHECK(merged->handle().owner == 42 && merged->handle().owner_guild == 5);
    CHECK(gldTmpl->owner == 0 && gldTmpl->owner_guild == 0);

    Item detached(world, syms.swd, Item::T_Inventory, identity);
    detached.mutableHandle().value = 321;
    CHECK(!detached.isSharedRecord());
    CHECK(static_cast<const ItemInstance*>(&detached.handle())->user_ptr == &detached);
    Item movedDetached(std::move(detached));
    CHECK(!movedDetached.isSharedRecord());
    CHECK(movedDetached.handle().value == 321);
    CHECK(static_cast<const ItemInstance*>(&movedDetached.handle())->user_ptr == &movedDetached);
  }

  // 4. World::itmId() & handlePtr() StoryGraph detach / alias preservation.
  {
    auto* w1 = world.addItem(syms.swd, Tempest::Vec3(10.f, 0.f, 10.f));
    auto* w2 = world.addItem(syms.swd, Tempest::Vec3(20.f, 0.f, 10.f));
    CHECK(w1 != nullptr && w2 != nullptr);
    if(w1 != nullptr && w2 != nullptr) {
      CHECK(w1->isSharedRecord() && w2->isSharedRecord());
      CHECK(&w1->handle() == &w2->handle());
      const uint32_t id1 = world.itmId(w1);
      const uint32_t id2 = world.itmId(w2);
      CHECK(id1 != uint32_t(-1) && id2 != uint32_t(-1) && id1 != id2);

      const int32_t origVal = w1->handle().value;
      auto sp = w2->handlePtr();
      CHECK(sp != nullptr);
      CHECK(!w2->isSharedRecord() && w1->isSharedRecord());
      CHECK(static_cast<const ItemInstance*>(sp.get())->user_ptr == w2);
      CHECK(world.itmId(sp.get()) == id2);

      // Mutating after handlePtr() must preserve the StoryGraph shared_ptr alias without re-cloning.
      w2->mutableHandle().value = origVal + 777;
      CHECK(&w2->handle() == sp.get());
      CHECK(sp->value == origVal + 777);
      CHECK(w1->handle().value == origVal);
      }
    if(w2 != nullptr)
      world.removeItem(*w2);
    if(w1 != nullptr)
      world.removeItem(*w1);
  }

  // 5. Save/load deduplication (unmodified items re-attach with 0 allocs; mutated items stay detached with exact fidelity).
  {
    Item cleanItem(world, syms.swd, Item::T_Inventory, identity);
    Item dirtyItem(world, syms.swd, Item::T_Inventory, identity);
    dirtyItem.mutableHandle().value = 7777;
    dirtyItem.mutableHandle().owner = 123;
    dirtyItem.mutableHandle().name  = "Custom Forged Blade";
    const ItemRecord* tmplPtr = &cleanItem.handle();

    std::vector<uint8_t> bytes;
    {
      Tempest::MemWriter writer(bytes);
      Serialize          fout(writer);
      fout.setEntry("cow_items");
      cleanItem.save(fout);
      dirtyItem.save(fout);
      cleanItem.save(fout);
    }

    Tempest::MemReader reader(bytes);
    Serialize          fin(reader);
    CHECK(fin.setEntry("cow_items"));

    // First clean reload warms loadItemScratch string capacities.
    Item reloadedClean1(world, fin, Item::T_Inventory);
    CHECK(reloadedClean1.isSharedRecord() && &reloadedClean1.handle() == tmplPtr);

    Item reloadedDirty(world, fin, Item::T_Inventory);
    CHECK(!reloadedDirty.isSharedRecord() && &reloadedDirty.handle() != tmplPtr);
    CHECK(reloadedDirty.handle().value == 7777);
    CHECK(reloadedDirty.handle().owner == 123);
    CHECK(reloadedDirty.handle().name == "Custom Forged Blade");
    CHECK(static_cast<const ItemInstance*>(&reloadedDirty.handle())->user_ptr == &reloadedDirty);

    // Second clean reload after scratch warmup must perform 0 heap allocations.
    uint64_t loadAllocs = 0, loadBytes = 0;
    {
      ScopedAllocCounter counter(loadAllocs, loadBytes);
      Item reloadedClean2(world, fin, Item::T_Inventory);
      CHECK(reloadedClean2.isSharedRecord() && &reloadedClean2.handle() == tmplPtr);
    }
    if constexpr(kCanCountAllocs) {
      CHECK(loadAllocs == 0u && loadBytes == 0u);
      }
  }

  // 6. Hot-reload (setContentRegistry clears template cache): live items keep immutableTemplate=true and still detach cleanly.
  if(auto* modRules = dynamic_cast<modkit::ModGameRules*>(&world.rules())) {
    Item liveBeforeReload(world, syms.swd, Item::T_Inventory, identity);
    CHECK(liveBeforeReload.isSharedRecord());
    const ItemRecord* oldTmpl = &liveBeforeReload.handle();
    modRules->setContentRegistry(modRules->contentRegistry());
    CHECK(liveBeforeReload.isSharedRecord() && &liveBeforeReload.handle() == oldTmpl);
    liveBeforeReload.mutableHandle().value = 555;
    CHECK(!liveBeforeReload.isSharedRecord());
    CHECK(liveBeforeReload.handle().value == 555);
    CHECK(static_cast<const ItemInstance*>(&liveBeforeReload.handle())->user_ptr == &liveBeforeReload);
    }

  // 7. Measured actual memory & allocation savings across 1,000 items (baseline eager per-item ItemInstance vs COW).
  {
    constexpr size_t kCount = 1000u;
    const std::array<size_t, 4> classes = {syms.swd, syms.arm, syms.bow, syms.gld};
    // Warm shared templates once per archetype.
    for(size_t cls : classes) {
      Item warm(world, cls, Item::T_Inventory, identity);
      CHECK(warm.isSharedRecord());
      }

    // Baseline: eager per-item make_shared<ItemInstance>() deep copy (pre-COW behavior).
    std::vector<std::shared_ptr<ItemInstance>> baselineRecs;
    baselineRecs.reserve(kCount);
    uint64_t baseAllocs = 0, baseBytes = 0;
    const auto tBase0 = std::chrono::steady_clock::now();
    {
      ScopedAllocCounter counter(baseAllocs, baseBytes);
      for(size_t i = 0; i < kCount; ++i) {
        const size_t cls = classes[i % classes.size()];
        auto tmpl = world.rules().createItem(cls);
        auto copy = std::make_shared<ItemInstance>();
        static_cast<ItemRecord&>(*copy) = *tmpl;
        copy->setRecordIdentity(uint32_t(cls));
        baselineRecs.push_back(std::move(copy));
        }
    }
    const double baseUs = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - tBase0).count();

    // COW: production Item creation sharing immutable templates.
    std::vector<std::shared_ptr<ItemRecord>> cowRecs;
    cowRecs.reserve(kCount);
    uint64_t cowAllocs = 0, cowBytes = 0;
    const auto tCow0 = std::chrono::steady_clock::now();
    {
      ScopedAllocCounter counter(cowAllocs, cowBytes);
      for(size_t i = 0; i < kCount; ++i) {
        const size_t cls = classes[i % classes.size()];
        cowRecs.push_back(world.rules().createItem(cls));
        }
    }
    const double cowUs = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - tCow0).count();

    CHECK(baselineRecs.size() == kCount && cowRecs.size() == kCount);
    if constexpr(kCanCountAllocs) {
      CHECK(baseAllocs >= kCount);
      CHECK(baseBytes >= kCount * sizeof(ItemInstance));
      CHECK(cowAllocs == 0u && cowBytes == 0u);
      }
    const double savedPerItem = double(baseBytes - std::min(baseBytes, cowBytes)) / double(kCount);
    std::printf(
        "ItemRecord COW measured (N=%zu, 4 empty_game archetypes): sizeof(RecordInstance)=%zu B | "
        "sizeof(ItemRecord)=%zu B | sizeof(ItemInstance)=%zu B | "
        "baseline=%llu allocs (%llu B, %.1f us) | cow=%llu allocs (%llu B, %.1f us) | "
        "saved=%.1f B/item\n",
        kCount, sizeof(RecordInstance), sizeof(ItemRecord), sizeof(ItemInstance),
        static_cast<unsigned long long>(baseAllocs), static_cast<unsigned long long>(baseBytes), baseUs,
        static_cast<unsigned long long>(cowAllocs), static_cast<unsigned long long>(cowBytes), cowUs,
        savedPerItem);
    std::printf("Scope note: ItemRecord COW numbers are measured on isolated synthetic empty_game items; "
                "do not extrapolate directly to full-game RSS.\n");
    std::fflush(stdout);
  }
  }

void testPairedBenchmarks1kAnd10k(World& world, const TestSymbols& syms) {
  runPairedSuiteForN(world, syms, 1000u);
  runPairedSuiteForN(world, syms, 10000u);
  std::printf("Scope note: metrics apply strictly to Inventory::EquipState/ExtraSlots lazy allocation, "
              "Inventory footprint, and isolated 1k/10k empty/armed/mixed population microbenchmarks; "
              "do not extrapolate to full-game FPS or total engine RSS.\n");
  }

// ============================================================================
// 7. Frozen ContentRegistry Zero-Alloc Lookups & Inventory::addItem Short-Circuit
// ============================================================================

void testContentRegistryZeroAllocLookups() {
  using namespace modkit;

  auto populateRegistry = [](ContentRegistry& reg, bool includeExtraReloaded) {
    std::string err;
    std::vector<std::string> warnings;

    auto mkItem = [](const char* name, int32_t val = 10) {
      ItemRecord rec{};
      rec.name      = name;
      rec.main_flag = int32_t(ITM_CAT_NONE);
      rec.value     = val;
      return rec;
      };

    CHECK(reg.registerStockItem("base_gothic:itmi_gold", 10u, mkItem("Gold", 1), err));
    CHECK(reg.registerStockItem("gothic:itmi_legacy", 11u, mkItem("Legacy", 2), err));
    CHECK(reg.registerStockItem("base_gothic:itmi_disabled", 12u, mkItem("Disabled", 3), err));
    CHECK(reg.registerStockItem("base_gothic:itmi_removed", 13u, mkItem("Removed", 4), err));
    CHECK(reg.registerStockItem("gothic:itmi_removed_legacy", 14u, mkItem("RemovedLegacy", 5), err));

    if(includeExtraReloaded) {
      ItemArchetype extraItem;
      extraItem.id       = "custom_mod:reloaded_gem";
      extraItem.ownerMod = "custom_mod";
      extraItem.record   = mkItem("Reloaded Gem", 77);
      CHECK(reg.registerItem(std::move(extraItem), err));
      }
    {
      ItemArchetype modItem;
      modItem.id          = "custom_mod:relic";
      modItem.ownerMod    = "custom_mod";
      modItem.record      = mkItem("Mod Relic", 50);
      CHECK(reg.registerItem(std::move(modItem), err));
    }
    {
      ItemArchetype emptyItem;
      emptyItem.id        = "empty_game:herb_x";
      emptyItem.ownerMod  = "empty_game";
      emptyItem.record    = mkItem("Empty Herb", 8);
      CHECK(reg.registerItem(std::move(emptyItem), err));
    }
    {
      ItemArchetype longItem;
      longItem.id         = std::string(64u, 'a') + ":" + std::string(128u, 'b');
      longItem.ownerMod   = std::string(64u, 'a');
      longItem.record     = mkItem("Oversized Item", 99);
      CHECK(reg.registerItem(std::move(longItem), err));
    }

    auto mkNpc = [](std::string id, std::string name) {
      NpcArchetypeDef npc{};
      npc.id    = std::move(id);
      npc.name  = std::move(name);
      npc.guild = 1;
      return npc;
      };
    CHECK(reg.registerStockNpc("base_gothic:vlk_413_bosper", 413u, mkNpc("base_gothic:vlk_413_bosper", "Bosper"), err));
    CHECK(reg.registerStockNpc("gothic:vlk_legacy", 414u, mkNpc("gothic:vlk_legacy", "LegacyNpc"), err));
    CHECK(reg.registerStockNpc("base_gothic:vlk_disabled", 415u, mkNpc("base_gothic:vlk_disabled", "DisabledNpc"), err));
    CHECK(reg.registerNpc(mkNpc("custom_mod:scout", "ModScout"), err));

    auto mkSpell = [](std::string id, std::string name, int32_t mana) {
      SpellDef sp{};
      sp.id       = std::move(id);
      sp.name     = std::move(name);
      sp.costMana = mana;
      return sp;
      };
    CHECK(reg.registerStockSpell("base_gothic:spell_firebolt", 1, mkSpell("base_gothic:spell_firebolt", "Firebolt", 5), err));
    CHECK(reg.registerStockSpell("base_gothic:spl_icebolt", 2, mkSpell("base_gothic:spl_icebolt", "Icebolt", 6), err));
    CHECK(reg.registerStockSpell("gothic:spell_legacy", 3, mkSpell("gothic:spell_legacy", "LegacySpell", 7), err));
    CHECK(reg.registerStockSpell("base_gothic:direct_spell", 4, mkSpell("base_gothic:direct_spell", "DirectSpell", 8), err));
    CHECK(reg.registerStockSpell("base_gothic:spell_spl_echo", 5, mkSpell("base_gothic:spell_spl_echo", "EchoSpell", 9), err));
    CHECK(reg.registerStockSpell("base_gothic:spell_disabled", 6, mkSpell("base_gothic:spell_disabled", "DisabledSpell", 10), err));
    CHECK(reg.registerSpell(mkSpell("custom_mod:spark", "ModSpark", 4), err));

    CHECK(!reg.hasRemovedItems());
    CHECK(reg.applyPatchesJson("patch_test", R"({
      "patches": [
        { "domain": "items",  "target": "base_gothic:itmi_disabled",       "op": "disable" },
        { "domain": "items",  "target": "base_gothic:itmi_removed",        "op": "remove"  },
        { "domain": "items",  "target": "gothic:itmi_removed_legacy",      "op": "remove"  },
        { "domain": "npcs",   "target": "base_gothic:vlk_disabled",        "op": "disable" },
        { "domain": "spells", "target": "base_gothic:spell_disabled",      "op": "disable" }
      ]
    })", warnings, err));
    CHECK(err.empty());
    CHECK(reg.hasRemovedItems());
    CHECK(reg.freeze(err));
    CHECK(err.empty());
    CHECK(reg.isFrozen());
    CHECK(reg.hasRemovedItems());
    CHECK(reg.hasDisabledItems());
    };

  auto verifyFrozenZeroAlloc = [](ContentRegistry& reg) {
    const ItemArchetype* goldIt   = reg.findItem("base_gothic:itmi_gold");
    const ItemArchetype* legIt    = reg.findItem("gothic:itmi_legacy");
    const ItemArchetype* modIt    = reg.findItem("custom_mod:relic");
    const ItemArchetype* emptyIt  = reg.findItem("empty_game:herb_x");
    const ItemArchetype* disIt    = reg.findItem("base_gothic:itmi_disabled");
    const NpcArchetypeDef* bosper = reg.findNpc("base_gothic:vlk_413_bosper");
    const NpcArchetypeDef* legNpc = reg.findNpc("gothic:vlk_legacy");
    const NpcArchetypeDef* modNpc = reg.findNpc("custom_mod:scout");
    const NpcArchetypeDef* disNpc = reg.findNpc("base_gothic:vlk_disabled");
    const SpellDef* spFire        = reg.findSpell("base_gothic:spell_firebolt");
    const SpellDef* spIce         = reg.findSpell("base_gothic:spl_icebolt");
    const SpellDef* spLegacy      = reg.findSpell("gothic:spell_legacy");
    const SpellDef* spDirect      = reg.findSpell("base_gothic:direct_spell");
    const SpellDef* spEcho        = reg.findSpell("base_gothic:spell_spl_echo");
    const SpellDef* spDis         = reg.findSpell("base_gothic:spell_disabled");
    const SpellDef* spMod         = reg.findSpell("custom_mod:spark");

    CHECK(goldIt && legIt && modIt && emptyIt && disIt && disIt->disabled);
    CHECK(bosper && legNpc && modNpc && disNpc && disNpc->disabled);
    CHECK(spFire && spIce && spLegacy && spDirect && spEcho && spDis && spDis->disabled && spMod);

    // 1. Default namespace ("base_gothic"): stock, legacy, mod, bidirectional aliases, mixed-case, bare, disabled, removed, unknown.
    reg.setActiveGameId("");
    CHECK(reg.activeGameNamespace() == "base_gothic");
    {
      uint64_t allocs = 0, bytes = 0;
      {
        ScopedAllocCounter c(allocs, bytes);

        // isItemDisabled
        CHECK(!reg.isItemDisabled("base_gothic:itmi_gold"));
        CHECK(!reg.isItemDisabled("GOTHIC:ITMI_GOLD"));
        CHECK(!reg.isItemDisabled("itmi_gold"));
        CHECK(!reg.isItemDisabled("ITMI_LEGACY"));
        CHECK(!reg.isItemDisabled("base_gothic:itmi_legacy"));
        CHECK(!reg.isItemDisabled("custom_mod:relic"));
        CHECK(!reg.isItemDisabled("CUSTOM_MOD:RELIC"));
        CHECK(reg.isItemDisabled("base_gothic:itmi_disabled"));
        CHECK(reg.isItemDisabled("GOTHIC:ITMI_DISABLED"));
        CHECK(reg.isItemDisabled("ITMI_DISABLED"));
        CHECK(reg.isItemDisabled("base_gothic:itmi_removed"));
        CHECK(reg.isItemDisabled("gothic:itmi_removed"));
        CHECK(reg.isItemDisabled("GOTHIC:ITMI_REMOVED"));
        CHECK(reg.isItemDisabled("ITMI_REMOVED"));
        CHECK(reg.isItemDisabled("gothic:itmi_removed_legacy"));
        CHECK(reg.isItemDisabled("BASE_GOTHIC:ITMI_REMOVED_LEGACY"));
        CHECK(reg.isItemDisabled("itmi_removed_legacy"));
        CHECK(!reg.isItemDisabled("itmi_unknown_item"));
        CHECK(!reg.isItemDisabled("custom_mod:unknown_item"));

        // findItemBySymbolOrId
        CHECK(reg.findItemBySymbolOrId("base_gothic:itmi_gold") == goldIt);
        CHECK(reg.findItemBySymbolOrId("GOTHIC:ITMI_GOLD") == goldIt);
        CHECK(reg.findItemBySymbolOrId("ITMI_GOLD") == goldIt);
        CHECK(reg.findItemBySymbolOrId("gothic:itmi_legacy") == legIt);
        CHECK(reg.findItemBySymbolOrId("BASE_GOTHIC:ITMI_LEGACY") == legIt);
        CHECK(reg.findItemBySymbolOrId("ITMI_LEGACY") == legIt);
        CHECK(reg.findItemBySymbolOrId("custom_mod:relic") == modIt);
        CHECK(reg.findItemBySymbolOrId("CUSTOM_MOD:RELIC") == modIt);
        CHECK(reg.findItemBySymbolOrId("base_gothic:itmi_disabled") == disIt);
        CHECK(reg.findItemBySymbolOrId("ITMI_DISABLED") == disIt);
        CHECK(reg.findItemBySymbolOrId("base_gothic:itmi_removed") == nullptr);
        CHECK(reg.findItemBySymbolOrId("gothic:itmi_removed") == nullptr);
        CHECK(reg.findItemBySymbolOrId("ITMI_REMOVED") == nullptr);
        CHECK(reg.findItemBySymbolOrId("unknown_bare_item") == nullptr);

        // findNpcBySymbolOrId
        CHECK(reg.findNpcBySymbolOrId("base_gothic:vlk_413_bosper") == bosper);
        CHECK(reg.findNpcBySymbolOrId("GOTHIC:VLK_413_BOSPER") == bosper);
        CHECK(reg.findNpcBySymbolOrId("VLK_413_BOSPER") == bosper);
        CHECK(reg.findNpcBySymbolOrId("gothic:vlk_legacy") == legNpc);
        CHECK(reg.findNpcBySymbolOrId("BASE_GOTHIC:VLK_LEGACY") == legNpc);
        CHECK(reg.findNpcBySymbolOrId("vlk_legacy") == legNpc);
        CHECK(reg.findNpcBySymbolOrId("custom_mod:scout") == modNpc);
        CHECK(reg.findNpcBySymbolOrId("CUSTOM_MOD:SCOUT") == modNpc);
        CHECK(reg.findNpcBySymbolOrId("VLK_DISABLED") == disNpc);
        CHECK(reg.findNpcBySymbolOrId("GOTHIC:VLK_DISABLED") == disNpc);
        CHECK(reg.findNpcBySymbolOrId("VLK_UNKNOWN") == nullptr);
        CHECK(reg.findNpcBySymbolOrId("custom_mod:unknown") == nullptr);

        // findSpellBySymbolOrId
        CHECK(reg.findSpellBySymbolOrId("SPL_FIREBOLT") == spFire);
        CHECK(reg.findSpellBySymbolOrId("spl_firebolt") == spFire);
        CHECK(reg.findSpellBySymbolOrId("FIREBOLT") == spFire);
        CHECK(reg.findSpellBySymbolOrId("gothic:spell_firebolt") == spFire);
        CHECK(reg.findSpellBySymbolOrId("SPL_ICEBOLT") == spIce);
        CHECK(reg.findSpellBySymbolOrId("GOTHIC:SPL_ICEBOLT") == spIce);
        CHECK(reg.findSpellBySymbolOrId("SPL_LEGACY") == spLegacy);
        CHECK(reg.findSpellBySymbolOrId("BASE_GOTHIC:SPELL_LEGACY") == spLegacy);
        CHECK(reg.findSpellBySymbolOrId("DIRECT_SPELL") == spDirect);
        CHECK(reg.findSpellBySymbolOrId("GOTHIC:DIRECT_SPELL") == spDirect);
        CHECK(reg.findSpellBySymbolOrId("spl_spl_echo") == spEcho);
        CHECK(reg.findSpellBySymbolOrId("SPL_DISABLED") == spDis);
        CHECK(reg.findSpellBySymbolOrId("custom_mod:spark") == spMod);
        CHECK(reg.findSpellBySymbolOrId("CUSTOM_MOD:SPARK") == spMod);
        CHECK(reg.findSpellBySymbolOrId("SPL_NONEXISTENT") == nullptr);
        CHECK(reg.findSpellBySymbolOrId("unknown_spell") == nullptr);
      }
      if constexpr(kCanCountAllocs)
        CHECK(allocs == 0 && bytes == 0);
    }

    // 2. activeGameNamespace() = "gothic": bare lookups resolve bidirectional base_gothic <-> gothic aliases.
    reg.setActiveGameId("gothic");
    CHECK(reg.activeGameNamespace() == "gothic");
    {
      uint64_t allocs = 0, bytes = 0;
      {
        ScopedAllocCounter c(allocs, bytes);
        CHECK(reg.findItemBySymbolOrId("ITMI_GOLD") == goldIt);
        CHECK(reg.findItemBySymbolOrId("itmi_legacy") == legIt);
        CHECK(!reg.isItemDisabled("itmi_gold"));
        CHECK(reg.isItemDisabled("ITMI_DISABLED"));
        CHECK(reg.isItemDisabled("itmi_removed"));
        CHECK(reg.isItemDisabled("ITMI_REMOVED_LEGACY"));
        CHECK(reg.findItemBySymbolOrId("itmi_removed") == nullptr);
        CHECK(reg.findNpcBySymbolOrId("VLK_413_BOSPER") == bosper);
        CHECK(reg.findSpellBySymbolOrId("SPL_FIREBOLT") == spFire);
      }
      if constexpr(kCanCountAllocs)
        CHECK(allocs == 0 && bytes == 0);
    }

    // 3. activeGameNamespace() = "empty_game": bare lookups resolve empty_game:* without leaking base_gothic:* bare items.
    reg.setActiveGameId("empty_game");
    CHECK(reg.activeGameNamespace() == "empty_game");
    {
      uint64_t allocs = 0, bytes = 0;
      {
        ScopedAllocCounter c(allocs, bytes);
        CHECK(reg.findItemBySymbolOrId("HERB_X") == emptyIt);
        CHECK(reg.findItemBySymbolOrId("itmi_gold") == nullptr);
        CHECK(!reg.isItemDisabled("itmi_removed"));
        CHECK(reg.findItemBySymbolOrId("base_gothic:itmi_gold") == goldIt);
        CHECK(reg.isItemDisabled("gothic:itmi_removed"));
        CHECK(reg.findNpcBySymbolOrId("VLK_413_BOSPER") == bosper);
        CHECK(reg.findSpellBySymbolOrId("SPL_FIREBOLT") == spFire);
      }
      if constexpr(kCanCountAllocs)
        CHECK(allocs == 0 && bytes == 0);
    }
    reg.setActiveGameId("");

    // 4. Oversized (>192-byte) key fallback correctness (heap fallback permitted, no truncation or crash).
    {
      const std::string longNs(64u, 'a');
      const std::string longCanonical      = longNs + ":" + std::string(128u, 'b');
      const std::string longCanonicalMixed = longNs + ":" + std::string(128u, 'B');
      const std::string longUnknown        = std::string(256u, 'x');
      const std::string longSplUnknown     = "SPL_" + std::string(220u, 'z');
      CHECK(longCanonical.size() == 193u);

      const ItemArchetype* longIt = reg.findItem(longCanonical);
      CHECK(longIt != nullptr);
      CHECK(reg.findItemBySymbolOrId(longCanonical) == longIt);
      CHECK(reg.findItemBySymbolOrId(longCanonicalMixed) == longIt);
      CHECK(!reg.isItemDisabled(longCanonicalMixed));
      CHECK(reg.findItemBySymbolOrId(longUnknown) == nullptr);
      CHECK(!reg.isItemDisabled(longUnknown));
      CHECK(reg.findNpcBySymbolOrId(longUnknown) == nullptr);
      CHECK(reg.findSpellBySymbolOrId(longUnknown) == nullptr);
      CHECK(reg.findSpellBySymbolOrId(longSplUnknown) == nullptr);
    }
    };

  ContentRegistry reg;
  populateRegistry(reg, false);
  verifyFrozenZeroAlloc(reg);

  const auto prevRelicRtId = reg.runtimeIdOfItem("custom_mod:relic");
  const auto prevScoutRtId = reg.runtimeIdOfNpc("custom_mod:scout");
  CHECK(prevRelicRtId.has_value() && prevScoutRtId.has_value());

  // Verify clear() + re-freeze()
  reg.clear();
  CHECK(!reg.isFrozen());
  CHECK(!reg.hasRemovedItems());
  CHECK(!reg.hasDisabledItems());
  CHECK(reg.activeGameNamespace() == "base_gothic");
  CHECK(reg.findItemBySymbolOrId("base_gothic:itmi_gold") == nullptr);
  CHECK(!reg.isItemDisabled("itmi_removed"));
  CHECK(reg.findNpcBySymbolOrId("VLK_413_BOSPER") == nullptr);
  CHECK(reg.findSpellBySymbolOrId("SPL_FIREBOLT") == nullptr);

  populateRegistry(reg, false);
  verifyFrozenZeroAlloc(reg);

  // Verify reloadDataPreservingRuntimeIds() preserves runtime IDs, removed/disabled flags, and zero-alloc lookups.
  {
    ContentRegistry staged;
    populateRegistry(staged, true);
    DataReloadResult reloadOut;
    CHECK(reg.reloadDataPreservingRuntimeIds(std::move(staged), reloadOut));
    CHECK(reloadOut.ok);
    CHECK(reg.isFrozen());
    CHECK(reg.hasRemovedItems());
    CHECK(reg.hasDisabledItems());
    CHECK(reg.runtimeIdOfItem("custom_mod:relic") == prevRelicRtId);
    CHECK(reg.runtimeIdOfNpc("custom_mod:scout") == prevScoutRtId);
    verifyFrozenZeroAlloc(reg);

    const ItemArchetype* gem = reg.findItem("custom_mod:reloaded_gem");
    CHECK(gem != nullptr);
    uint64_t allocs = 0, bytes = 0;
    {
      ScopedAllocCounter c(allocs, bytes);
      CHECK(reg.findItemBySymbolOrId("CUSTOM_MOD:RELOADED_GEM") == gem);
    }
    if constexpr(kCanCountAllocs)
      CHECK(allocs == 0 && bytes == 0);
  }
  }

void testInventoryAddItemCleanContract(World& world, const TestSymbols& syms) {
  const auto& reg = world.contentRegistry();
  CHECK(reg.isFrozen());
  CHECK(!reg.hasRemovedItems());
  CHECK(!reg.hasDisabledItems());

  // 1. Enabled item (arch != nullptr && !arch->disabled): 10,000 calls -> 0 heap allocs.
  {
    Inventory inv;
    CHECK(inv.addItem(syms.herb, 1u, world) != nullptr);

    uint64_t allocs = 0, bytes = 0;
    size_t   nullCount = 0;
    {
      ScopedAllocCounter c(allocs, bytes);
      for(size_t i = 0; i < 10000u; ++i) {
        if(inv.addItem(syms.herb, 1u, world) == nullptr)
          ++nullCount;
        }
    }
    CHECK(nullCount == 0u);
    CHECK(inv.itemCount(syms.herb) == 10001u);
    if constexpr(kCanCountAllocs)
      CHECK(allocs == 0 && bytes == 0);
  }

  // 2. Unregistered arch == nullptr non-removed item (!hasRemovedItems() && !hasDisabledItems()):
  //    pre-warm 1 stackable Item outside ScopedAllocCounter -> 10,000 calls -> 0 heap allocs.
  {
    constexpr size_t kUnknownSym = 0x1FFFFFFFu;
    CHECK(reg.findItemByRuntimeId(uint32_t(kUnknownSym)) == nullptr);

    Inventory inv;
    auto prewarm = std::make_unique<Item>(world, std::make_shared<ItemInstance>(), uint32_t(kUnknownSym));
    CHECK(inv.addItem(std::move(prewarm)) != nullptr);
    CHECK(inv.itemCount(kUnknownSym) == 1u);

    uint64_t allocs = 0, bytes = 0;
    size_t   nullCount = 0;
    {
      ScopedAllocCounter c(allocs, bytes);
      for(size_t i = 0; i < 10000u; ++i) {
        if(inv.addItem(kUnknownSym, 1u, world) == nullptr)
          ++nullCount;
        }
    }
    CHECK(nullCount == 0u);
    CHECK(inv.itemCount(kUnknownSym) == 10001u);
    if constexpr(kCanCountAllocs)
      CHECK(allocs == 0 && bytes == 0);
  }
  }

void testInventoryAddItemPatchedContract(Gothic& gothic, const TestSymbols& syms) {
  auto probeSession = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  World* pw = probeSession->world();
  auto*  modRules = dynamic_cast<modkit::ModGameRules*>(probeSession->rules());
  CHECK(pw != nullptr && modRules != nullptr);
  if(pw == nullptr || modRules == nullptr)
    return;

  modkit::ContentRegistry patchedReg;
  patchedReg.setActiveGameId("empty_game");
  {
    std::string err;
    std::vector<std::string> warnings;
    ItemRecord potRec{};
    potRec.name      = "Disabled Potion";
    potRec.main_flag = int32_t(ITM_CAT_POTION);
    potRec.value     = 25;
    ItemRecord heroRec{};
    heroRec.name      = "Removed Hero Marker";
    heroRec.main_flag = int32_t(ITM_CAT_NONE);

    CHECK(patchedReg.registerStockItem("empty_game:pot", uint32_t(syms.pot), std::move(potRec), err));
    CHECK(patchedReg.registerStockItem("empty_game:pc_hero", 9999u, std::move(heroRec), err));
    CHECK(patchedReg.applyPatchesJson("probe_patch", R"({
      "patches": [
        { "domain": "items", "target": "empty_game:pot",     "op": "disable" },
        { "domain": "items", "target": "empty_game:pc_hero", "op": "remove"  }
      ]
    })", warnings, err));
    CHECK(err.empty());
    CHECK(patchedReg.freeze(err));
    CHECK(err.empty());
  }

  probeSession->contentRegistry() = std::move(patchedReg);
  modRules->setContentRegistry(&pw->contentRegistry());

  const auto& reg = pw->contentRegistry();
  CHECK(&reg == &probeSession->contentRegistry());
  CHECK(reg.isFrozen());
  CHECK(reg.hasRemovedItems());
  CHECK(reg.hasDisabledItems());
  CHECK(reg.findItemByRuntimeId(uint32_t(syms.pot)) != nullptr);
  CHECK(reg.findItemByRuntimeId(uint32_t(syms.pot))->disabled);
  CHECK(reg.findItemByRuntimeId(1u) == nullptr);
  CHECK(pw->rules().symbolName(1u) == "PC_HERO");
  CHECK(reg.isItemDisabled("PC_HERO"));

  constexpr size_t kUnknownSym = 0x1FFFFFFFu;
  Inventory inv;
  auto prewarm = std::make_unique<Item>(*pw, std::make_shared<ItemInstance>(), uint32_t(kUnknownSym));
  CHECK(inv.addItem(std::move(prewarm)) != nullptr);

  // 1. Disabled item (arch != nullptr && arch->disabled): 10,000 calls -> nullptr, 0 heap allocs.
  {
    uint64_t allocs = 0, bytes = 0;
    size_t   nonNull = 0;
    {
      ScopedAllocCounter c(allocs, bytes);
      for(size_t i = 0; i < 10000u; ++i) {
        if(inv.addItem(syms.pot, 1u, *pw) != nullptr)
          ++nonNull;
        }
    }
    CHECK(nonNull == 0u);
    CHECK(inv.itemCount(syms.pot) == 0u);
    if constexpr(kCanCountAllocs)
      CHECK(allocs == 0 && bytes == 0);
  }

  // 2. Patch-removed item (arch == nullptr && hasRemovedItems() == true, symbolName(1u) == "PC_HERO"):
  //    10,000 calls -> nullptr, 0 heap allocs.
  {
    uint64_t allocs = 0, bytes = 0;
    size_t   nonNull = 0;
    {
      ScopedAllocCounter c(allocs, bytes);
      for(size_t i = 0; i < 10000u; ++i) {
        if(inv.addItem(1u, 1u, *pw) != nullptr)
          ++nonNull;
        }
    }
    CHECK(nonNull == 0u);
    CHECK(inv.itemCount(1u) == 0u);
    if constexpr(kCanCountAllocs)
      CHECK(allocs == 0 && bytes == 0);
  }

  // 3. Unknown non-removed item (arch == nullptr && hasRemovedItems() == true):
  //    10,000 calls -> pre-warmed stackable succeeds with 0 heap allocs.
  {
    uint64_t allocs = 0, bytes = 0;
    size_t   nullCount = 0;
    {
      ScopedAllocCounter c(allocs, bytes);
      for(size_t i = 0; i < 10000u; ++i) {
        if(inv.addItem(kUnknownSym, 1u, *pw) == nullptr)
          ++nullCount;
        }
    }
    CHECK(nullCount == 0u);
    CHECK(inv.itemCount(kUnknownSym) == 10001u);
    if constexpr(kCanCountAllocs)
      CHECK(allocs == 0 && bytes == 0);
  }
  }

} // namespace

// The stock of a resident is the same whether it has a body or not when it is given and robbed (issue #2415).
struct ResidentItemsContract final {
  static constexpr const char* Meadow = R"({"format":"society-world","version":3,"world":"MEADOW","data_fingerprint":"x",
"engine_commit":"x","start":{"day":0,"minute":480},"clock":{"game_seconds_per_real_second":1.0},
"movement":{"walk_cm_per_s":100.0,"run_cm_per_s":300.0,"source":"test"},"rooms":[],
"waypoints":[{"id":0,"name":"HOME","pos":[0,0,0],"freepoint":false,"near_waypoint":null,"room":null}],
"edges":[],"objects":[],
"npcs":[{"id":"empty_game:test_human","key":"T1","name":"t","guild":1,"person":true,"start_waypoint":0,"start_aistate":null,
  "walk_cm_per_s":100.0,"mm_schedule":null,
  "routine":[{"start":480,"end":1200,"state":"ZS_STAND","waypoint":0,"waypoint_name":"HOME"},
             {"start":1200,"end":480,"state":"ZS_STAND","waypoint":0,"waypoint_name":"HOME"}]}]})";
  static constexpr const char* Item = "empty_game:gld";

  World&                            world;
  size_t                            cls, human;
  uint32_t                          first; // what the resident is born with
  std::unique_ptr<ResidentDistrict> it;

  ResidentItemsContract(World& w, const TestSymbols& syms, uint32_t first)
    : world(w), cls(syms.gld), human(syms.humanNpc), first(first), it(build()) {}
  ~ResidentItemsContract() { leave(); }

  static std::unique_ptr<ResidentDistrict> build() {
    std::vector<std::shared_ptr<const ResidentDistrict::WorldTemplate>> tpl{ResidentDistrict::WorldTemplate::parse(Meadow,{},{})};
    std::vector<ResidentDistrict::LoadedRegionSpec> specs;
    specs.push_back({0,"A","a:",1,{}});
    return std::unique_ptr<ResidentDistrict>(new ResidentDistrict(std::move(tpl),std::move(specs),false));
    }

  // as materializeResident and dematerializeResident do, without the place and the routine
  void enter() {
    auto* npc = world.addNpc(human,Tempest::Vec3(500.f,0.f,500.f));
    if(npc==nullptr)
      throw std::runtime_error("the resident has no body");
    if(first>0)
      npc->addItem(cls,first);
    std::vector<std::pair<std::string,uint32_t>> base;
    it->applyMaterializedOverrides(world,0,*npc,base);
    it->registerBody(0,npc,world.tickCount(),false,std::move(base));
    }
  void leave() {
    const auto at = it->bodies.find(0);
    if(at==it->bodies.end())
      return;
    const auto body = std::move(at->second);
    it->bodies.erase(at);
    it->bodyByNpc.erase(body.npc);
    it->recordDematerializedOverride(world,0,body,*body.npc);
    world.removeNpc(*body.npc);
    }

  // plainItems: what a save of version 10 or 11 kept
  void saveAndLoad(bool plainItems = false) {
    CHECK(it->bodies.empty());
    std::vector<uint8_t> bytes;
    {
      Tempest::MemWriter writer(bytes);
      Serialize          out(writer);
      out.setEntry("items");
      if(plainItems) {
        const auto& ov = it->overrides.at(0);
        out.write(uint32_t(0),Society::NoNpc,false,uint32_t(0),uint32_t(1),uint32_t(0),ov.hp,ov.dead,uint32_t(ov.inventoryDelta.size()));
        for(const auto& [sym,c]:ov.inventoryDelta)
          out.write(sym,c.delta);
        out.write(ov.statusSavedAtMs,uint32_t(0));
        } else {
        it->saveBodiesAndOverrides(out);
        }
    }
    it = build();
    Tempest::MemReader reader(bytes);
    Serialize          in(reader);
    CHECK(in.setEntry("items"));
    it->loadBodiesAndOverrides(in,world,!plainItems);
    }

  void     give(int32_t n) { CHECK(it->modifyInventory(world,0,Item,n)); }
  uint32_t count() const   { return uint32_t(it->body(0)->itemCount(cls)); }
  uint32_t look()          { enter(); const uint32_t n = count(); leave(); return n; }

  static void test(World& world, const TestSymbols& syms) {
    // the example of the issue: nothing there, two taken, one given
    for(uint32_t first:{0u,1u,2u,5u}) {
      ResidentItemsContract scene(world,syms,first), away(world,syms,first);
      scene.enter();
      for(auto* r:{&scene,&away}) {
        r->give(-2);
        r->give(1);
        }
      const uint32_t want = (first>2u ? first-2u : 0u)+1u;
      CHECK(scene.count()==want);
      CHECK(away.look()==want);
      }

    // the same orders to one that never leaves, one that never comes before the end and one that comes and goes
    std::mt19937 rng(2415);
    size_t       shortages = 0;
    for(uint32_t round=0; round<40; ++round) {
      const uint32_t first = round%4u;
      ResidentItemsContract scene(world,syms,first), away(world,syms,first), both(world,syms,first);
      scene.enter();
      uint32_t have = first;
      for(uint32_t step=0; step<24; ++step) {
        int32_t n = int32_t(rng()%9u)-4;
        if(n==0)
          n = -20; // far more than there is
        shortages += n<0 && uint32_t(-n)>have;
        have = n>0 ? have+uint32_t(n) : have-std::min(have,uint32_t(-n));
        for(auto* r:{&scene,&away,&both})
          r->give(n);
        CHECK(scene.count()==have);
        away.saveAndLoad();
        if(step%5u==1u) { // orders reach it with a body and without one
          both.enter();
          CHECK(both.count()==have);
          }
        if(step%5u==3u) {
          both.leave();
          both.saveAndLoad();
          }
        }
      both.leave();
      for(int cycle=0; cycle<2; ++cycle) {
        CHECK(both.look()==have);
        CHECK(away.look()==have);
        }
      }
    CHECK(shortages>100);

    // an older save knows only the sum; what it knew is read as before
    ResidentItemsContract old(world,syms,3);
    old.give(-2);
    old.saveAndLoad(true);
    CHECK(old.look()==1u);

    // back at the first number nothing is kept, a shortage is
    ResidentItemsContract kept(world,syms,0);
    kept.give(3);
    kept.give(-3);
    CHECK(kept.it->overrides.empty());
    kept.give(-3);
    kept.give(3);
    CHECK(!kept.it->overrides.empty() && kept.it->itemCorrection(0,Item)==(ItemCorrection{0,3}) && kept.look()==3u);

    // the numbers against counting, the largest ones too
    for(int i=0; i<20000; ++i) {
      ItemCorrection c;
      const uint32_t start = uint32_t(rng()%8u);
      uint32_t       n     = start;
      for(uint32_t k=uint32_t(rng()%12u); k-->0;) {
        const int32_t d = int32_t(rng()%13u)-6;
        n = uint32_t(std::max(int32_t(n)+d,0));
        c.add(d);
        }
      CHECK(c.apply(start)==n);
      }
    ItemCorrection big;
    big.add(std::numeric_limits<int32_t>::min());
    CHECK(big.apply(7)==0u);
    big.add(std::numeric_limits<int32_t>::max());
    CHECK(big.apply(0)==uint32_t(std::numeric_limits<int32_t>::max()));

    // Narrow ResidentDistrict::nearby() exclusion parity across bodies, dead overrides, and shared-clock migrated residents.
    testNearbyExclusions(world,syms);
    }

  static void testNearbyExclusions(World& world, const TestSymbols& syms) {
    static constexpr const char* TwoGroups = R"({"format":"society-world","version":3,"world":"MEADOW","data_fingerprint":"x",
"engine_commit":"x","start":{"day":0,"minute":480},"clock":{"game_seconds_per_real_second":1.0},
"movement":{"walk_cm_per_s":100.0,"run_cm_per_s":300.0,"source":"test"},"rooms":[],
"waypoints":[
  {"id":0,"name":"W0","pos":[200,0,0],"freepoint":false,"near_waypoint":null,"room":null},
  {"id":1,"name":"W1","pos":[1200,0,0],"freepoint":false,"near_waypoint":null,"room":null}],
"edges":[[0,1,1000],[1,0,1000]],"objects":[],
"npcs":[
  {"id":"empty_game:test_human","key":"A0","name":"a","guild":1,"person":true,"start_waypoint":0,"start_aistate":null,"walk_cm_per_s":100.0,"mm_schedule":null,"routine":[{"start":480,"end":1200,"state":"ZS_STAND","waypoint":0,"waypoint_name":"W0"},{"start":1200,"end":480,"state":"ZS_STAND","waypoint":0,"waypoint_name":"W0"}]},
  {"id":"empty_game:test_human","key":"A1","name":"a","guild":1,"person":true,"start_waypoint":0,"start_aistate":null,"walk_cm_per_s":100.0,"mm_schedule":null,"routine":[{"start":480,"end":1200,"state":"ZS_STAND","waypoint":0,"waypoint_name":"W0"},{"start":1200,"end":480,"state":"ZS_STAND","waypoint":0,"waypoint_name":"W0"}]},
  {"id":"empty_game:test_human","key":"A2","name":"a","guild":1,"person":true,"start_waypoint":0,"start_aistate":null,"walk_cm_per_s":100.0,"mm_schedule":null,"routine":[{"start":480,"end":1200,"state":"ZS_STAND","waypoint":0,"waypoint_name":"W0"},{"start":1200,"end":480,"state":"ZS_STAND","waypoint":0,"waypoint_name":"W0"}]},
  {"id":"empty_game:test_human","key":"A3","name":"a","guild":1,"person":true,"start_waypoint":0,"start_aistate":null,"walk_cm_per_s":100.0,"mm_schedule":null,"routine":[{"start":480,"end":1200,"state":"ZS_STAND","waypoint":0,"waypoint_name":"W0"},{"start":1200,"end":480,"state":"ZS_STAND","waypoint":0,"waypoint_name":"W0"}]},
  {"id":"empty_game:test_human","key":"B0","name":"b","guild":1,"person":true,"start_waypoint":1,"start_aistate":null,"walk_cm_per_s":100.0,"mm_schedule":null,"routine":[{"start":480,"end":1200,"state":"ZS_STAND","waypoint":1,"waypoint_name":"W1"},{"start":1200,"end":480,"state":"ZS_STAND","waypoint":1,"waypoint_name":"W1"}]},
  {"id":"empty_game:test_human","key":"B1","name":"b","guild":1,"person":true,"start_waypoint":1,"start_aistate":null,"walk_cm_per_s":100.0,"mm_schedule":null,"routine":[{"start":480,"end":1200,"state":"ZS_STAND","waypoint":1,"waypoint_name":"W1"},{"start":1200,"end":480,"state":"ZS_STAND","waypoint":1,"waypoint_name":"W1"}]},
  {"id":"empty_game:test_human","key":"B2","name":"b","guild":1,"person":true,"start_waypoint":1,"start_aistate":null,"walk_cm_per_s":100.0,"mm_schedule":null,"routine":[{"start":480,"end":1200,"state":"ZS_STAND","waypoint":1,"waypoint_name":"W1"},{"start":1200,"end":480,"state":"ZS_STAND","waypoint":1,"waypoint_name":"W1"}]}]})";

    auto parsed = ResidentDistrict::WorldTemplate::parse(TwoGroups,{},{});
    std::fill(parsed->wayPoints.begin(),parsed->wayPoints.end(),&world.startPoint());
    std::vector<std::shared_ptr<const ResidentDistrict::WorldTemplate>> tpl{std::move(parsed)};
    std::vector<ResidentDistrict::LoadedRegionSpec> specs;
    specs.push_back({0,"A","a:",1,{}});
    specs.push_back({0,"B","b:",2,{}});
    std::unique_ptr<ResidentDistrict> d(new ResidentDistrict(std::move(tpl),std::move(specs),false));

    // Baseline: 2 regions x (4 + 3) = 14 residents, nearest is id 0 at W0.
    const auto base = d->nearby(world,{200.f,0.f,0.f},2000.f);
    CHECK(base.residents==14u && base.nearest==0u);

    // Non-overlapping query skips exclusion bucketing cleanly.
    const auto far = d->nearby(world,{90000.f,0.f,90000.f},100.f);
    CHECK(far.residents==0u && far.nearest==Society::NoNpc);

    // Combine live bodies, dead overrides (with and without body), and migrated shared-clock residents across both regions.
    Npc* npc0 = world.addNpc(syms.humanNpc,Tempest::Vec3(200.f,0.f,0.f));
    Npc* npc1 = world.addNpc(syms.humanNpc,Tempest::Vec3(8000.f,0.f,8000.f));
    CHECK(npc0!=nullptr && npc1!=nullptr);
    struct BodyCleanup final {
      World&            w;
      ResidentDistrict& dist;
      Npc*              n0;
      Npc*              n1;
      ~BodyCleanup() {
        dist.bodies.clear();
        dist.bodyByNpc.clear();
        if(n0!=nullptr) w.removeNpc(*n0);
        if(n1!=nullptr) w.removeNpc(*n1);
        }
      } cleanup{world,*d,npc0,npc1};
    if(npc0==nullptr || npc1==nullptr)
      return;

    d->registerBody(0u,npc0,world.tickCount(),false,{});
    d->registerBody(1u,npc1,world.tickCount(),false,{});
    d->overrides[1u].dead = true; // already has body -> must not double-exclude
    d->overrides[2u].dead = true; // no body -> excluded once

    // Load-bearing no-double-exclusion check: reg0_g0 has 3/4 excluded (ids 0, 1, 2), leaving id 3 active -> total = 12.
    const auto partial = d->nearby(world,{200.f,0.f,0.f},2000.f);
    CHECK(partial.residents==12u && partial.nearest==0u);

    d->migrated[3u]       = {1u,Society::NoNpc,true}; // completes exclusion of region 0 group 0 (4/4)
    d->migrated[4u]       = {1u,Society::NoNpc,true}; // excludes 1 from region 0 group 1 (1/3)
    d->overrides[7u].dead = true;                     // excludes id 7 from region 1 group 0 (1/4)
    d->migrated[11u]      = {0u,Society::NoNpc,true}; // excludes 1 from region 1 group 1 (1/3)

    // Expected: live(1: id 0) + reg0_g0(0) + reg0_g1(2) + reg1_g0(3: ids 8,9,10) + reg1_g1(2) = 8; nearest = 0.
    const auto mixed = d->nearby(world,{200.f,0.f,0.f},2000.f);
    CHECK(mixed.residents==8u && mixed.nearest==0u);

    // Move live body 0 outside radius: reg0_g0 stays fully excluded (0), reg1_g0 skips dead id 7 -> nearest must be 8.
    npc0->setPosition(8000.f,0.f,8000.f);
    const auto movedOut = d->nearby(world,{200.f,0.f,0.f},2000.f);
    CHECK(movedOut.residents==7u && movedOut.nearest==8u);
    }
  };

// Fights of residents without bodies: who may start one, with what, and what is left of them after it.
struct ResidentFightContract final {
  using Start = ResidentDistrict::FightStart;
  enum Who : uint32_t { Smith, Guard, Near, Far, Sleeper, Walker, Size }; // the same people live in region B at Size+...

  static std::string town() {
    const auto person = [](const char* key, const char* place, const std::string& routine) {
      return R"({"id":"empty_game:test_human","key":")"+std::string(key)+R"(","name":"t","guild":1,"person":true,"start_waypoint":)"+place+
             R"(,"start_aistate":null,"walk_cm_per_s":100.0,"mm_schedule":null,"routine":[)"+routine+"]}";
      };
    const auto entry = [](int from, int to, const char* state, const char* place, const char* name) {
      return R"({"start":)"+std::to_string(from)+R"(,"end":)"+std::to_string(to)+R"(,"state":")"+state+R"(","waypoint":)"+place+
             R"(,"waypoint_name":")"+name+R"("})";
      };
    const auto stays = [&](const char* state, const char* place, const char* name) {
      return entry(480,1200,state,place,name)+","+entry(1200,480,state,place,name);
      };
    return R"({"format":"society-world","version":3,"world":"MEADOW","data_fingerprint":"x",
"engine_commit":"x","start":{"day":0,"minute":480},"clock":{"game_seconds_per_real_second":1.0},
"movement":{"walk_cm_per_s":100.0,"run_cm_per_s":300.0,"source":"test"},"rooms":[],
"waypoints":[{"id":0,"name":"HOME","pos":[0,0,0],"freepoint":false,"near_waypoint":null,"room":null},
             {"id":1,"name":"NEAR","pos":[1400,0,0],"freepoint":false,"near_waypoint":null,"room":null},
             {"id":2,"name":"FAR","pos":[10000,0,0],"freepoint":false,"near_waypoint":null,"room":null}],
"edges":[[0,1,1400],[1,0,1400],[1,2,8600],[2,1,8600]],"objects":[],"npcs":[)"+
      person("SMITH","0",stays("ZS_STAND","0","HOME"))+","+
      person("GUARD","0",stays("ZS_STAND","0","HOME"))+","+
      person("NEAR","1",stays("ZS_STAND","1","NEAR"))+","+
      person("FAR","2",stays("ZS_STAND","2","FAR"))+","+
      person("SLEEPER","0",stays("ZS_SLEEP","0","HOME"))+","+
      person("WALKER","0",entry(480,490,"ZS_STAND","0","HOME")+","+entry(490,480,"ZS_STAND","2","FAR"))+"]}";
    }

  GameSession&                      session;
  World&                            world;
  const TestSymbols&                syms;
  std::unique_ptr<ResidentDistrict> it;

  ResidentFightContract(GameSession& session, World& world, const TestSymbols& syms)
    : session(session), world(world), syms(syms), it(build()) {}
  ~ResidentFightContract() { leave(); }

  std::unique_ptr<ResidentDistrict> build() const {
    auto place = ResidentDistrict::WorldTemplate::parse(town(),{},{});
    std::ranges::fill(place->clockInstanceSymbols,syms.humanNpc);
    std::vector<std::shared_ptr<const ResidentDistrict::WorldTemplate>> tpl{std::move(place)};
    std::vector<ResidentDistrict::LoadedRegionSpec> specs;
    specs.push_back({0,"A","a:",1,{}});
    specs.push_back({0,"B","b:",2,{}});
    auto ret = std::unique_ptr<ResidentDistrict>(new ResidentDistrict(std::move(tpl),std::move(specs),false));
    const uint32_t gate = ret->regions[0]->tpl->findPointId("FAR");
    ret->links.push_back({0,gate,1,gate,60});
    ret->rebuildLinkIndex();
    return ret;
    }

  // seconds after eight in the morning
  void at(int64_t second, int64_t ms = 0) {
    gtime t(8,0);
    t.addMilis(uint64_t(second*1000+ms));
    session.setTime(t);
    }
  int64_t nowMs() const { return int64_t(world.time().toInt()); }
  void    arm(uint32_t id, size_t weapon) { CHECK(it->modifyInventory(world,id,world.rules().symbolName(weapon),1)); }
  void    arm() { arm(Smith,syms.blade); arm(Guard,syms.swd); }

  Npc& enter(uint32_t id, float x) {
    auto* npc = world.addNpc(syms.humanNpc,Tempest::Vec3(x,0.f,0.f));
    CHECK(npc!=nullptr);
    npc->setPosition(x,0.f,0.f);
    std::vector<std::pair<std::string,uint32_t>> base;
    it->applyMaterializedOverrides(world,id,*npc,base);
    npc->autoEquipWeapons();
    it->registerBody(id,npc,world.tickCount(),false,std::move(base));
    return *npc;
    }
  void leave() {
    while(!it->bodies.empty()) {
      const auto body = std::move(it->bodies.begin()->second);
      it->bodies.erase(it->bodies.begin());
      it->bodyByNpc.erase(body.npc);
      it->recordDematerializedOverride(world,body.residentId,body,*body.npc);
      world.removeNpc(*body.npc);
      }
    }

  void saveAndLoad() {
    std::vector<uint8_t> bytes;
    {
      Tempest::MemWriter writer(bytes);
      Serialize          out(writer);
      out.setEntry("fight");
      it->saveBodiesAndOverrides(out);
      it->saveCombatState(out,nowMs());
    }
    it = build();
    Tempest::MemReader reader(bytes);
    Serialize          in(reader);
    CHECK(in.setEntry("fight"));
    it->loadBodiesAndOverrides(in,world,true);
    it->loadCombatState(in);
    it->advance(Society::Time(nowMs()/1000));
    }

  // the fighters, their weapons and the dice of the only fight
  std::vector<uint8_t> fight() const {
    CHECK(it->activeEncounterCount()==1);
    return Society::Combat::save(it->combat->encounters.at(*it->combat->activeIds.begin()));
    }
  std::string left() const {
    std::string ret;
    for(uint32_t id=0; id<2*Size; ++id) {
      const auto ov = it->overrides.find(id);
      ret += std::to_string(id)+":";
      if(ov!=it->overrides.end()) {
        ret += std::to_string(ov->second.hp)+(ov->second.dead ? " dead" : "");
        for(const auto& [sym,c]:ov->second.inventoryDelta)
          ret += " "+sym+" "+std::to_string(c.delta)+"/"+std::to_string(c.atLeast);
        }
      ret += "\n";
      }
    return ret;
    }

  void refused(uint32_t a, uint32_t b, Start why) {
    const auto before = left();
    const auto fights = it->activeEncounterCount();
    for(const auto& [x,y]:{std::pair{a,b},std::pair{b,a}}) {
      const auto got = it->startEncounter(world,x,y,true);
      if(got!=why)
        std::printf("fight of %u and %u: %s, not %s\n",x,y,std::string(ResidentDistrict::name(got)).c_str(),
                    std::string(ResidentDistrict::name(why)).c_str());
      CHECK(got==why);
      }
    it->tickCombat(nowMs());
    CHECK(left()==before && it->activeEncounterCount()==fights);
    }

  static void test(GameSession& session, World& world, const TestSymbols& syms) {
    const auto was = world.time();
    // an actor of the same name, hurt, with a coat of mail and no weapon: not one of the residents
    auto* named = world.addNpc(syms.humanNpc,Tempest::Vec3(500.f,0.f,500.f));
    CHECK(named!=nullptr);
    named->addItem(syms.arm,1);
    named->useItem(syms.arm,Item::NSLOT,true);
    named->changeAttribute(ATR_HITPOINTS,-70,false);
    CHECK(named->attribute(ATR_HITPOINTS)==30);

    // one name, two weapons: without bodies they start the very fight they start with them
    const auto start = [&](size_t smith, size_t guard, bool bodies, int32_t hurt) {
      ResidentFightContract d(session,world,syms);
      d.at(60,250);
      d.it->advance(Society::Time(d.nowMs()/1000));
      if(smith!=size_t(-1))
        d.arm(Smith,smith);
      if(guard!=size_t(-1))
        d.arm(Guard,guard);
      if(hurt>0)
        d.it->overrides[Guard].hp = 100-hurt;
      if(bodies) {
        d.enter(Smith,0.f);
        d.enter(Guard,0.f);
        d.refused(Smith,Guard,Start::HasBody);
        CHECK(d.it->beginEncounter(world,Smith,Guard,true,false)==Start::Started);
        } else {
        CHECK(d.it->startEncounter(world,Smith,Guard,true)==Start::Started);
        }
      const auto& enc = d.it->combat->encounters.at(1);
      CHECK(enc.actors()[0].hp==100 && enc.actors()[1].hp==100-hurt);
      CHECK(enc.actors()[0].strength==30 && enc.actors()[0].protection==enc.actors()[1].protection);
      CHECK(d.it->combat->activeIds.size()==1);
      d.refused(Smith,Guard,Start::InFight);
      d.refused(Smith,Near,Start::InFight);
      return d.fight();
      };
    std::vector<std::vector<uint8_t>> fights;
    const size_t None = size_t(-1);
    for(const auto& [smith,guard]:{std::pair{syms.blade,syms.swd},std::pair{syms.swd,syms.blade},std::pair{syms.blade,syms.blade},
                                   std::pair{syms.blade,None},std::pair{None,None}})
      for(const int32_t hurt:{0,40}) {
        const auto away = start(smith,guard,false,hurt);
        CHECK(away==start(smith,guard,true,hurt));
        CHECK(std::ranges::find(fights,away)==fights.end());
        fights.push_back(away);
        }
    CHECK(named->attribute(ATR_HITPOINTS)==30 && named->itemCount(syms.arm)==1);

    // who has not met does not fight
    {
      ResidentFightContract d(session,world,syms);
      d.at(300);
      d.refused(Smith,Smith,Start::Unknown);
      d.refused(Smith,2*Size,Start::Unknown);
      d.refused(Smith,Far,Start::Apart);
      d.refused(Smith,Size+Guard,Start::Apart); // the same place of another region
      d.refused(Smith,Sleeper,Start::Asleep);
      d.it->overrides[Guard].hp = 1;
      d.refused(Smith,Guard,Start::Down);
      d.it->overrides[Guard] = {0,true,{},0,{}};
      d.refused(Smith,Guard,Start::Dead);
      d.it->overrides.erase(Guard);
      CHECK(d.it->startEncounter(world,Near,Walker,true)==Start::Started); // 14 m, still at home
      const auto actors = d.it->combat->encounters.at(1).actors();
      CHECK(actors[0].position.x==1400 && actors[1].position.x==0); // they begin where they are
      }
    {
      // The walker leaves 20 s after 8:10 and is there 100 s later. Nothing ticks in between.
      for(const int64_t second:{620,650,719}) {
        ResidentFightContract d(session,world,syms);
        d.at(300);
        d.it->advance(Society::Time(d.nowMs()/1000));
        d.at(second);
        d.refused(Smith,Walker,Start::OnTheWay);
        }
      ResidentFightContract d(session,world,syms);
      d.at(300);
      d.it->advance(Society::Time(d.nowMs()/1000));
      d.at(720);
      d.refused(Smith,Walker,Start::Apart);
      CHECK(d.it->startEncounter(world,Far,Walker,true)==Start::Started);
      }
    // The same with the workers busy since an earlier tick, so the tick of the fight leaves the region behind.
    for(const auto& [second,why]:{std::pair{int64_t(650),Start::OnTheWay},std::pair{int64_t(720),Start::Apart}}) {
      ResidentFightContract d(session,world,syms);
      d.at(300);
      d.it->advance(Society::Time(d.nowMs()/1000));
      d.it->syncBgWave();
      d.it->bgWave->jobs.push_back(std::async(std::launch::deferred,[] {})); // never ready by itself
      d.at(second);
      d.it->advance(Society::Time(d.nowMs()/1000));
      CHECK(!d.it->regions[0]->isBusy() && d.it->regions[0]->front->nextEventTime()<=d.nowMs()/1000);
      d.refused(Smith,Walker,why);
      CHECK(d.it->startEncounter(world,Smith,Guard,true)==Start::Started);
      }
    {
      // at the border, not let through yet
      ResidentFightContract d(session,world,syms);
      d.at(60);
      const auto now = Society::Time(d.nowMs()/1000);
      d.it->advance(now);
      CHECK(d.it->startTravelInternal(Far,1,d.it->regions[1]->tpl->findPointId("FAR"),now,0,Society::NoNpc,false));
      CHECK((d.it->regions[0]->front->sim.s.flags[Far]&Society::Moving)==0 && d.it->activeJourneys.contains(Far));
      CHECK(d.it->fightObstacle(world,Far)==Start::OnTheWay);
      }
    {
      // between two regions, and in the next one
      ResidentFightContract d(session,world,syms);
      d.at(60);
      const auto now = Society::Time(d.nowMs()/1000);
      d.it->advance(now);
      CHECK(d.it->startTravelInternal(Far,1,d.it->regions[1]->tpl->findPointId("FAR"),now,0,Society::NoNpc,true));
      d.at(90);
      d.refused(Far,Smith,Start::OnTheWay);
      d.refused(Far,Size+Far,Start::OnTheWay);
      for(int64_t second=91; second<200; ++second) {
        d.at(second);
        d.it->advance(Society::Time(d.nowMs()/1000));
        }
      d.refused(Far,Smith,Start::Apart);
      CHECK(d.it->startEncounter(world,Far,Size+Far,true)==Start::Started);
      }

    // the bench may still order any two to fight
    for(const auto& [a,b]:{std::pair<uint32_t,uint32_t>{Smith,Far},{Smith,Size+Guard},{Smith,Sleeper}}) {
      ResidentFightContract d(session,world,syms);
      d.at(300);
      CHECK(d.it->startTrainingEncounter(world,a,b,false)==Start::Started);
      const auto actors = d.it->combat->encounters.at(1).actors();
      CHECK(std::abs(actors[0].position.x-actors[1].position.x)<=200);
      }

    // a fight already going on between two bodies far from the hero goes on without them
    for(const bool attack:{true,false}) {
      ResidentFightContract d(session,world,syms);
      d.at(60);
      d.arm();
      const float x = world.player()->position().x+3.f*residentdistrict_detail::DematerializeRadius;
      Npc& smith = d.enter(Smith,x);
      Npc& guard = d.enter(Guard,x+150.f);
      smith.changeAttribute(ATR_HITPOINTS,-25,false);
      for(auto& [id,body]:d.it->bodies)
        body.spawnedAtTick = world.tickCount()-residentdistrict_detail::MinBodyLifetimeMs;
      smith.setTarget(&guard);
      guard.setTarget(&smith);
      if(attack)
        smith.startState(world.rules().findFunction("ZS_ATTACK"),"",gtime::endOfTime(),true);
      CHECK(smith.isAttack()==attack);
      std::vector<uint32_t> gone;
      d.it->tryHandoffDistantFights(world,gone);
      CHECK(gone.size()==(attack ? 2u : 0u) && d.it->activeEncounterCount()==(attack ? 1u : 0u) &&
            d.it->liveToFarCombatCount()==(attack ? 1u : 0u));
      if(!attack)
        continue;
      const auto actors = d.it->combat->encounters.at(1).actors();
      for(const auto& a:actors)
        CHECK(a.hp==(a.id==Smith ? 75 : 100));
      CHECK(std::abs(actors[0].position.x-actors[1].position.x)==150);
      }

    // to the end, with a save at every second and without one; then the bodies come with what is left
    size_t deaths = 0, downs = 0, blows = 0;
    for(const bool lethal:{true,false})
      for(int64_t begin=60; begin<72; ++begin) {
        ResidentFightContract plain(session,world,syms), saved(session,world,syms);
        for(auto* d:{&plain,&saved}) {
          d->at(begin);
          d->arm();
          CHECK(d->it->startEncounter(world,Smith,Guard,lethal)==Start::Started);
          }
        int64_t second = begin;
        while(plain.it->activeEncounterCount()>0) {
          CHECK(++second<begin+2000);
          for(auto* d:{&plain,&saved}) {
            d->at(second);
            const auto before = d->left();
            d->it->tickCombat(d->nowMs());
            blows += d==&plain && d->left()!=before;
            }
          saved.saveAndLoad();
          CHECK(plain.left()==saved.left() && plain.it->activeEncounterCount()==saved.it->activeEncounterCount());
          }
        for(const uint32_t id:{uint32_t(Smith),uint32_t(Guard)}) {
          CHECK(plain.it->isDeadResident(id)==saved.it->isDeadResident(id));
          if(plain.it->isDeadResident(id)) {
            ++deaths;
            continue;
            }
          const int32_t hp = plain.it->residentOverrideHp(id);
          downs += hp==1;
          for(auto* d:{&plain,&saved})
            for(int cycle=0; cycle<2; ++cycle) {
              auto& npc = d->enter(id,0.f);
              CHECK(npc.attribute(ATR_HITPOINTS)==(hp<0 ? 100 : hp));
              CHECK(npc.itemCount(syms.blade)==(id==Smith ? 1u : 0u) && npc.itemCount(syms.swd)==(id==Guard ? 1u : 0u));
              d->leave();
              }
          }
        }
    CHECK(deaths==12 && downs>0 && blows>24);
    std::printf("fights of residents without bodies: %zu deaths, %zu knocked out, %zu blows\n",deaths,downs,blows);

    // the price of two fighters
    {
      ResidentFightContract d(session,world,syms);
      d.at(60);
      d.arm();
      const auto t0 = std::chrono::steady_clock::now();
      for(int i=0; i<200; ++i)
        CHECK(d.it->makeFighter(world,Smith,{0.f,0.f,0.f})!=nullptr);
      std::printf("a fighter without a body: %.1f us\n",std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-t0).count()/200.0);
      }
    world.removeNpc(*named);
    session.setTime(was);
    }
  };

namespace {

#include "inventory_hotpath_contract.h"

void runAllContracts(const fs::path& repoRoot, const fs::path& tmpGameDir) {
  InventoryLazyContract::testLayoutAndTraits();
  std::fflush(stdout);

  const std::string gameArg = tmpGameDir.string();
  const std::string coreArg = (repoRoot / "assets" / "engine-core").string();
  const char*       argv[]  = {
    "gothic-inventory-lazy-contract",
    "--game", gameArg.c_str(),
    "--engine-core", coreArg.c_str(),
    "-nomenu",
    "-nointro",
    };

  CommandLine cmd(int(sizeof(argv) / sizeof(argv[0])), argv);
  CHECK(cmd.isStandaloneGame());

  Resources resources;
  Gothic    gothic;
  gothic.setupGlobalScripts();
  CHECK(gothic.isStandaloneGame());

  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  CHECK(session->world() != nullptr && session->player() != nullptr);
  World* world = session->world();
  Npc*   hero  = session->player();
  if(world == nullptr || hero == nullptr)
    return;

  CHECK(!InventoryLazyContract::hasEquipState(hero->inventory()));
  CHECK(!InventoryLazyContract::hasExtraSlots(hero->inventory()));

  const TestSymbols syms = resolveSymbols(*world);

  // Save the original scene before allocation tests inject temporary chests.
  // Restoring v64 requires the same placements as the world on disk.
  const TransformBackSaveArtifact tfArtifact = testMoveSafetyAndLifecycle(*session, *world, syms);
  std::printf("PASS: section 4 (move safety & lifecycle)\n");
  std::fflush(stdout);

  testZeroAllocInvariants(*session, *world, syms);
  std::printf("PASS: section 2 (zero-alloc invariants)\n");
  std::fflush(stdout);
  testTwoTierAllocationAndReuse(*world, syms);
  std::printf("PASS: section 3 (two-tier allocation & reuse)\n");
  std::fflush(stdout);
  testSaveFormatAndFunctionalParity(*world, syms);
  std::printf("PASS: section 5a-e (save format & corrupt/current/truncation)\n");
  std::fflush(stdout);
  testItemVisualAndPlacedPhysicsPosContract(*world, syms);
  std::printf("PASS: section 5i (lazy Item::visual & PlacedObject::physicsPos)\n");
  std::fflush(stdout);
  testItemRecordCowContract(*world, syms);
  std::printf("PASS: section 5j (ItemRecord COW sharing, mutation, save/load & measured savings)\n");
  std::fflush(stdout);
  ResidentItemsContract::test(*world, syms);
  std::printf("PASS: section 5g (items of residents with and without a body)\n");
  std::fflush(stdout);
  ResidentFightContract::test(*session, *world, syms);
  std::printf("PASS: section 5h (fights of residents without a body)\n");
  std::fflush(stdout);
  testPairedBenchmarks1kAnd10k(*world, syms);
  std::printf("PASS: section 6 (paired 1k/10k benchmarks)\n");
  std::fflush(stdout);
  testContentRegistryZeroAllocLookups();
  std::printf("PASS: section 7a (frozen ContentRegistry zero-alloc lookups)\n");
  std::fflush(stdout);
  testInventoryAddItemCleanContract(*world, syms);
  std::printf("PASS: section 7b (Inventory::addItem clean 10k zero-alloc)\n");
  std::fflush(stdout);
  testInventoryHotPathContract(*world, syms);
  std::printf("PASS: section 7d (Inventory hot-path parity, 0-alloc & micro-benchmark)\n");
  std::fflush(stdout);

  // Release the primary GameSession before reloading saved sessions so two GameSessions never coexist.
  session.reset();
  verifyTransformBackReload(gothic, tfArtifact);
  std::printf("PASS: section 4b-reload (TransformBack GameSession reload)\n");
  std::fflush(stdout);
  testEndToEndGameSessionParity(gothic, syms);
  std::printf("PASS: section 5f (end-to-end GameSession parity & invalidateCond)\n");
  std::fflush(stdout);
  testInventoryAddItemPatchedContract(gothic, syms);
  std::printf("PASS: section 7c (Inventory::addItem disabled/removed 10k zero-alloc)\n");
  std::fflush(stdout);
  }

} // namespace

int main() {
  const fs::path repoRoot(MODKIT_REPO_ROOT);

  try {
    const TempDirGuard tmpGuard = TempDirGuard::create();
    prepareStandalonePackage(repoRoot, tmpGuard.path);
    runAllContracts(repoRoot, tmpGuard.path);
    }
  catch(const std::exception& e) {
    std::fprintf(stderr, "UNCAUGHT EXCEPTION: %s\n", e.what());
    ++failCount;
    }

  if(failCount != 0) {
    std::fprintf(stderr, "gothic-inventory-lazy-contract: %d failure(s)\n", failCount);
    return 1;
    }
  std::printf("gothic-inventory-lazy-contract: ALL PASSED\n");
  return 0;
  }
