// Headless contract test, allocation/probe audit, save/load parity check, and
// paired 5k/2k before/after benchmarks for:
//   - WorldObjects::itmId(const Item*), itmId(std::nullptr_t), and SaveItemRecordIndex
//   - WorldObjects::hasItems(tag, itemCls) & InteractivesByTagIndex
//   - Item::unenabledSlot & WorldObjects::untrackUnenabledNonPlacedItem
// (zero Gothic II assets, zero GPU/window).

#include "commandline.h"
#include "game/gamerules.h"
#include "game/gamesession.h"
#include "game/savegameheader.h"
#include "game/serialize.h"
#include "graphics/bounds.h"
#include "graphics/mesh/protomesh.h"
#include "graphics/mesh/submesh/packedmesh.h"
#include "gothic.h"
#include "modkit/modgamerules.h"
#include "modkit/rpg_story_programs.h"
#include "resources.h"
#include "utils/hotpath.h"
#include "world/aiqueue.h"
#include "physics/dynamicworld.h"
#include "world/objects/interactive.h"
#include "world/objects/item.h"
#include "world/objects/itemtorchburning.h"
#include "world/objects/npc.h"
#include "world/world.h"
#include "world/worldsaveitemindex.h"
#include "world/worldobjects.h"
#include "world_placement_fixture.h"
#include "worldchunks.h"

#include <Tempest/MemReader>
#include <Tempest/MemWriter>
#include <Tempest/ODevice>
#include <Tempest/Pixmap>
#include <Tempest/Vec>

#include <miniz.h>

#include <algorithm>
#include <array>
#include <atomic>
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
#include <limits>
#include <memory>
#include <new>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#if !defined(_WIN32)
#include <unistd.h>
#endif

namespace fs = std::filesystem;

#if defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define GOTHIC_WORLD_ITMID_HAS_ASAN 1
#  endif
#endif
#if !defined(GOTHIC_WORLD_ITMID_HAS_ASAN) && defined(__SANITIZE_ADDRESS__)
#  define GOTHIC_WORLD_ITMID_HAS_ASAN 1
#endif
#if !defined(GOTHIC_WORLD_ITMID_HAS_ASAN)
#  define GOTHIC_WORLD_ITMID_HAS_ASAN 0
#endif

namespace {

constexpr bool kCanCountAllocs = (GOTHIC_WORLD_ITMID_HAS_ASAN == 0);

#if !GOTHIC_WORLD_ITMID_HAS_ASAN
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
    g_allocTracker.bytes += static_cast<uint64_t>(size);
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
    g_allocTracker.bytes += static_cast<uint64_t>(size);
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
    g_allocTracker.count  = 0;
    g_allocTracker.bytes  = 0;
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

#if !GOTHIC_WORLD_ITMID_HAS_ASAN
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

struct WorldItmIdContract final {
  using ItmIdProbe               = WorldObjects::ItmIdProbe;
  using SaveItemRecordIndex      = WorldObjects::SaveItemRecordIndex;
  using SaveItemRecordIndexScope = WorldObjects::SaveItemRecordIndexScope;
  using InteractivesByTagIndex   = WorldObjects::InteractivesByTagIndex;
  using NpcInstanceIndex         = WorldObjects::NpcInstanceIndex;
  using ItemInstanceIndex        = WorldObjects::ItemInstanceIndex;
  using HasItemsProbe            = WorldObjects::HasItemsProbe;

  static WorldObjects&       wobj(World& w) noexcept { return w.wobj(); }
  static const WorldObjects& wobj(const World& w) noexcept { return w.wobj(); }

  static const std::vector<std::unique_ptr<Npc>>& npcArr(const WorldObjects& wo) noexcept {
    return wo.npcArr;
    }
  static const NpcInstanceIndex& npcInstanceIndex(const WorldObjects& wo) noexcept {
    return wo.npcInstanceIndex;
    }
  static const ItemInstanceIndex& itemInstanceIndex(const WorldObjects& wo) noexcept {
    return wo.itemInstanceIndex;
    }
  static std::unique_ptr<Npc> takeNpc(WorldObjects& wo, const Npc* ptr) {
    return wo.takeNpc(ptr);
    }
  static void refreshSocietyDispatch(WorldObjects& wo) {
    wo.refreshSocietyDispatch();
    }
  static bool npcDispatchDirty(const WorldObjects& wo) noexcept {
    return wo.npcDispatchDirty;
    }
  static void updateSimTiersBeforeTick(WorldObjects& wo) {
    wo.updateSimTiers(true);
    }
  static void resetPositionToTA(WorldObjects& wo, bool restoringWorld) {
    wo.resetPositionToTA(restoringWorld);
    }

  static std::vector<std::unique_ptr<Item>>& itemArr(WorldObjects& wo) noexcept {
    return wo.itemArr;
    }
  static const std::vector<std::unique_ptr<Item>>& itemArr(const WorldObjects& wo) noexcept {
    return wo.itemArr;
    }

  static std::vector<Interactive*>& interactiveObj(WorldObjects& wo) noexcept {
    return wo.interactiveObj;
    }
  static const std::vector<Interactive*>& interactiveObj(const WorldObjects& wo) noexcept {
    return wo.interactiveObj;
    }

  static std::vector<Item*>& unenabledNonPlacedItems(WorldObjects& wo) noexcept {
    return wo.unenabledNonPlacedItems;
    }
  static const std::vector<Item*>& unenabledNonPlacedItems(const WorldObjects& wo) noexcept {
    return wo.unenabledNonPlacedItems;
    }

  static void setItmIdProbe(const WorldObjects& wo, ItmIdProbe* probe) noexcept {
    wo.itmIdProbe = probe;
    }
  static const SaveItemRecordIndex* activeSaveItemRecordIndex(const WorldObjects& wo) noexcept {
    return wo.activeSaveItemRecordIndex;
    }
  static bool saveItemRecordIndexBypass(const WorldObjects& wo) noexcept {
    return wo.saveItemRecordIndexBypass;
    }
  static void setSaveItemRecordIndexBypass(const WorldObjects& wo, bool bypass) noexcept {
    wo.saveItemRecordIndexBypass = bypass;
    }

  static void setHasItemsProbe(WorldObjects& wo, HasItemsProbe* probe) noexcept {
    wo.hasItemsProbe = probe;
    }
  static bool hasItemsIndexBypass(const WorldObjects& wo) noexcept {
    return wo.hasItemsIndexBypass;
    }
  static void setHasItemsIndexBypass(WorldObjects& wo, bool bypass) noexcept {
    wo.hasItemsIndexBypass = bypass;
    }
  static const InteractivesByTagIndex& interactivesByTag(const WorldObjects& wo) noexcept {
    return wo.interactivesByTag;
    }

  static void addInteractive(WorldObjects& wo, Interactive* obj) {
    wo.addInteractive(obj);
    }
  static void removeInteractive(WorldObjects& wo, Interactive* obj) {
    wo.removeInteractive(obj);
    }

  static void trackUnenabledNonPlacedItem(WorldObjects& wo, Item& it) {
    wo.trackUnenabledNonPlacedItem(it);
    }
  static void untrackUnenabledNonPlacedItem(WorldObjects& wo, Item& it) {
    wo.untrackUnenabledNonPlacedItem(it);
    }
  static void onItemPhysicsEnabled(WorldObjects& wo, Item& it) {
    wo.onItemPhysicsEnabled(it);
    }

  static uint32_t itemArrIdx(const Item& it) noexcept { return it.itemArrIdx; }
  static uint32_t unenabledSlot(const Item& it) noexcept { return it.unenabledSlot; }
  static bool inWorldItems(const Item& it) noexcept { return it.inWorldItems; }
  static const std::shared_ptr<ItemRecord>& hitemShared(const Item& it) noexcept { return it.hitem; }

  static void setProtoAndEnablePhysics(Item& it, World& world, const ProtoMesh* mesh) {
    it.proto = mesh;
    it.setPhysicsEnable(world);
    }

  // Give a dynamic body without calling onItemPhysicsEnabled, to exercise enableCharacterItems compaction.
  static void giveBodyWithoutHook(World& w, Item& it) {
    Bounds box;
    box.assign(std::pair(Tempest::Vec3(-5.f, -5.f, -5.f), Tempest::Vec3(5.f, 5.f, 5.f)));
    it.physic = w.physic()->addDynamicObj(it.transform(), box, asset::MaterialGroup::WOOD);
    it.physic.setItem(&it);
    it.physic.restorePhysics(it.transform(), true);
    }

#if defined(__GNUC__) || defined(__clang__)
  [[gnu::noinline]]
#endif
  static uint32_t baselineItmIdPtr(const WorldObjects& wo, const Item* ptr, uint64_t& visited) noexcept {
    if(ptr == nullptr)
      return uint32_t(-1);
    const size_t n = wo.itemArr.size();
    for(size_t i = 0; i < n; ++i) {
      ++visited;
      if(wo.itemArr[i].get() == ptr)
        return static_cast<uint32_t>(i);
      }
    return uint32_t(-1);
    }

#if defined(__GNUC__) || defined(__clang__)
  [[gnu::noinline]]
#endif
  static size_t baselineHasItems(const WorldObjects& wo, std::string_view tag, size_t itemCls, uint64_t& visited) {
    for(auto* i : wo.interactiveObj) {
      ++visited;
      if(i != nullptr && i->tag() == tag)
        return std::as_const(*i).inventory().itemCount(itemCls);
      }
    return 0;
    }

#if defined(__GNUC__) || defined(__clang__)
  [[gnu::noinline]]
#endif
  static void baselineUntrackErase(WorldObjects& wo, Item& item) {
    if(item.unenabledSlot == uint32_t(-1))
      return;
    item.unenabledSlot = uint32_t(-1);
    std::erase(wo.unenabledNonPlacedItems, &item);
    }

  static uint32_t baselineItmId(const WorldObjects& wo, const void* ptr) noexcept {
    const size_t n = wo.itemArr.size();
    for(size_t i = 0; i < n; ++i)
      if(wo.itemArr[i].get() == ptr || &wo.itemArr[i]->handle() == ptr)
        return static_cast<uint32_t>(i);
    return uint32_t(-1);
    }

  static void syncUnenabledSlots(WorldObjects& wo) noexcept {
    for(size_t i = 0; i < wo.unenabledNonPlacedItems.size(); ++i)
      if(wo.unenabledNonPlacedItems[i] != nullptr)
        wo.unenabledNonPlacedItems[i]->unenabledSlot = static_cast<uint32_t>(i);
    }

#if defined(__GNUC__) || defined(__clang__)
  [[gnu::noinline]]
#endif
  static Npc* baselineFindNpcByInstance(const WorldObjects& wo, size_t instance, size_t n) noexcept {
    if(!wo.npcDispatchDirty && wo.npcSpatial.size() == wo.npcArr.size() && instance <= size_t(uint32_t(-1))) {
      const size_t idx = wo.npcSpatial.findByInstance(uint32_t(instance), n);
      return idx < wo.npcArr.size() ? wo.npcArr[idx].get() : nullptr;
      }
    for(const auto& i : wo.npcArr) {
      if(i->instanceSymbol() == instance) {
        if(n == 0)
          return i.get();
        --n;
        }
      }
    return nullptr;
    }

#if defined(__GNUC__) || defined(__clang__)
  [[gnu::noinline]]
#endif
  static Npc* baselineInvokeRefreshAtInsert(modkit::ModGameRules& rules, const WorldObjects& wo,
                                            Npc& npc, std::string_view playerArchetype) {
    HotPath::Event event;
    const auto& record = npc.handle();
    if(record.attribute[ATR_HITPOINTS] <= 0)
      return nullptr;
    const size_t heroSym = rules.findSymbolIndex(playerArchetype);
    Npc* hero = (heroSym != size_t(-1)) ? baselineFindNpcByInstance(wo, heroSym, 0) : npc.world().player();
    if(auto* runner = rules.storyPrograms(); runner != nullptr && runner->isLoaded())
      runner->setActor("B_REFRESHATINSERT.HER", hero);
    if(&npc == hero || npc.isPlayer() || !rules.isHumanGuild(uint32_t(record.guild)))
      return hero;
    if(record.attribute[ATR_HITPOINTS] != record.attribute[ATR_HITPOINTSMAX])
      npc.mutableHandle().attribute[ATR_HITPOINTS] = record.attribute[ATR_HITPOINTSMAX];
    if(npc.currentMeleeWeapon() != nullptr || npc.currentRangedWeapon() != nullptr)
      return hero;
    switch(record.guild) {
      case 1:
      case 2:
      case 5:
      case 7:
      case 8: {
        const size_t clubId = rules.findSymbolIndex("ITMW_1H_BAU_MACE");
        if(clubId != size_t(-1))
          npc.addItem(clubId, 1);
        break;
        }
      default:
        break;
      }
    return hero;
    }

#if defined(__GNUC__) || defined(__clang__)
  [[gnu::noinline]]
#endif
  static Item* baselineFindItemByInstance(const WorldObjects& wo, size_t instance, size_t n) noexcept {
    size_t count = 0;
    for(const auto& i : wo.itemArr) {
      if(i->clsId() == instance) {
        if(count == n)
          return i.get();
        ++count;
        }
      }
    return nullptr;
    }
  };

// Static & layout contract checks.
#if defined(__x86_64__) && defined(__LP64__)
static_assert(sizeof(Item) == 312, "Unexpected Item size on x86_64 LP64");
static_assert(sizeof(ItemTorchBurning) == 648, "Unexpected ItemTorchBurning size on x86_64 LP64");
#endif
static_assert(sizeof(Item) <= 344, "Item grew beyond inventory-lazy contract ceiling");

static_assert(!std::is_copy_constructible_v<WorldObjects::SaveItemRecordIndexScope>);
static_assert(!std::is_copy_assignable_v<WorldObjects::SaveItemRecordIndexScope>);
static_assert(!std::is_move_constructible_v<WorldObjects::SaveItemRecordIndexScope>);
static_assert(!std::is_move_assignable_v<WorldObjects::SaveItemRecordIndexScope>);
static_assert(!std::is_constructible_v<WorldObjects::SaveItemRecordIndexScope, const WorldObjects&&>);
static_assert(!std::is_constructible_v<WorldObjects::SaveItemRecordIndexScope, WorldObjects&&>);

static_assert(!std::is_copy_constructible_v<World::SaveItemRecordIndexScope>);
static_assert(!std::is_copy_assignable_v<World::SaveItemRecordIndexScope>);
static_assert(!std::is_move_constructible_v<World::SaveItemRecordIndexScope>);
static_assert(!std::is_move_assignable_v<World::SaveItemRecordIndexScope>);
static_assert(!std::is_constructible_v<World::SaveItemRecordIndexScope, const World&&>);
static_assert(!std::is_constructible_v<World::SaveItemRecordIndexScope, World&&>);

#if INTPTR_MAX == INT64_MAX
static_assert(sizeof(WorldItmIdContract::SaveItemRecordIndex::Entry) == 16);
#if !defined(_MSC_VER) || !defined(_DEBUG)
static_assert(sizeof(WorldItmIdContract::SaveItemRecordIndex) <= 48);
#endif
#endif

namespace {

using Clock = std::chrono::steady_clock;

int failCount = 0;

void expect(bool cond, const char* what, int line) {
  if(!cond) {
    std::fprintf(stderr, "FAIL line %d: %s\n", line, what);
    ++failCount;
    }
  }

#define CHECK(expr) expect(bool(expr), #expr, __LINE__)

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
    std::string       tmpl = (base / "gothic_world_itmid_contract_XXXXXX").string();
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
      fs::path        cand   = base / ("gothic_world_itmid_contract_" + std::to_string(suffix));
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

struct ItmIdProbeGuard final {
  const WorldObjects&              wobj;
  WorldItmIdContract::ItmIdProbe   probe;

  explicit ItmIdProbeGuard(const WorldObjects& wo) noexcept : wobj(wo) {
    WorldItmIdContract::setItmIdProbe(wobj, &probe);
    }
  ~ItmIdProbeGuard() noexcept {
    WorldItmIdContract::setItmIdProbe(wobj, nullptr);
    }
  ItmIdProbeGuard(const ItmIdProbeGuard&)            = delete;
  ItmIdProbeGuard& operator=(const ItmIdProbeGuard&) = delete;
  };

struct SaveItemRecordIndexBypassGuard final {
  const WorldObjects& wobj;
  bool                prev = false;

  SaveItemRecordIndexBypassGuard(const WorldObjects& wo, bool bypass) noexcept
    : wobj(wo), prev(WorldItmIdContract::saveItemRecordIndexBypass(wo)) {
    WorldItmIdContract::setSaveItemRecordIndexBypass(wobj, bypass);
    }
  ~SaveItemRecordIndexBypassGuard() noexcept {
    WorldItmIdContract::setSaveItemRecordIndexBypass(wobj, prev);
    }
  SaveItemRecordIndexBypassGuard(const SaveItemRecordIndexBypassGuard&)            = delete;
  SaveItemRecordIndexBypassGuard& operator=(const SaveItemRecordIndexBypassGuard&) = delete;
  };

struct HasItemsProbeGuard final {
  WorldObjects&                      wobj;
  WorldItmIdContract::HasItemsProbe  probe;

  explicit HasItemsProbeGuard(WorldObjects& wo) noexcept : wobj(wo) {
    WorldItmIdContract::setHasItemsProbe(wobj, &probe);
    }
  ~HasItemsProbeGuard() noexcept {
    WorldItmIdContract::setHasItemsProbe(wobj, nullptr);
    }
  HasItemsProbeGuard(const HasItemsProbeGuard&)            = delete;
  HasItemsProbeGuard& operator=(const HasItemsProbeGuard&) = delete;
  };

struct HasItemsIndexBypassGuard final {
  WorldObjects& wobj;
  bool          prev = false;

  HasItemsIndexBypassGuard(WorldObjects& wo, bool bypass) noexcept
    : wobj(wo), prev(WorldItmIdContract::hasItemsIndexBypass(wo)) {
    WorldItmIdContract::setHasItemsIndexBypass(wobj, bypass);
    }
  ~HasItemsIndexBypassGuard() noexcept {
    WorldItmIdContract::setHasItemsIndexBypass(wobj, prev);
    }
  HasItemsIndexBypassGuard(const HasItemsIndexBypassGuard&)            = delete;
  HasItemsIndexBypassGuard& operator=(const HasItemsIndexBypassGuard&) = delete;
  };

// Fails ODevice::write() once SaveItemRecordIndex has been built (or after failAfterBytes)
// so SaveArchive::closeEntry() throws std::runtime_error mid-save cleanly.
class ThrowingODevice final : public Tempest::ODevice {
  public:
    ThrowingODevice(const WorldObjects& wo, const WorldItmIdContract::ItmIdProbe& p, size_t failAfter) noexcept
      : wobj(wo), probe(p), failAfterBytes(failAfter) {}

    size_t write(const void*, size_t sz) override {
      if(WorldItmIdContract::activeSaveItemRecordIndex(wobj) != nullptr &&
         (probe.indexBuilds > 0 || bytesWritten >= failAfterBytes)) {
        triggered = true;
        return 0;
        }
      bytesWritten += sz;
      return sz;
      }

    bool flush() override { return true; }

    bool didTrigger() const noexcept { return triggered; }

  private:
    const WorldObjects&                   wobj;
    const WorldItmIdContract::ItmIdProbe& probe;
    size_t                                bytesWritten   = 0;
    size_t                                failAfterBytes = 0;
    bool                                  triggered      = false;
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
  const fs::path mobsPath  = dataDir / "mobs.json";
  const fs::path modPath   = outDir / "mod.json";
  ensureNotSymlink(itemsPath);
  ensureNotSymlink(mobsPath);
  ensureNotSymlink(modPath);

  {
    std::ofstream itemsOut(itemsPath, std::ios::binary | std::ios::trunc);
    itemsOut << R"({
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
    }
  ]
}
)";
    if(!itemsOut.good())
      throw std::runtime_error("Failed to write synthetic items.json");
  }

  {
    std::ofstream mobsOut(mobsPath, std::ios::binary | std::ios::trunc);
    mobsOut << R"({
  "mobs": [
    {
      "id": "empty_game:test_anvil",
      "name": "Test Anvil",
      "scheme": "BSANVIL"
    }
  ]
}
)";
    if(!mobsOut.good())
      throw std::runtime_error("Failed to write synthetic mobs.json");
  }

  {
    std::ofstream modOut(modPath, std::ios::binary | std::ios::trunc);
    modOut << R"({
  "id": "empty_game",
  "version": "0.1.0",
  "kind": "game",
  "title": "Empty RPG Template",
  "description": "Minimal standalone Action-RPG package running on engine-core + engine-rpg with zero Gothic II files.",
  "author": "GothicAI",
  "sdk_api": "^4.0",
  "state_schema": 1,
  "game": {
    "title": "Empty RPG Template",
    "entry_world": "meadow.zen",
    "start_waypoint": "START",
    "player_archetype": "PC_HERO"
  },
  "data": [
    "data/items.json",
    "data/mobs.json"
  ],
  "patches": []
}
)";
    if(!modOut.good())
      throw std::runtime_error("Failed to write synthetic mod.json");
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

std::unique_ptr<ProtoMesh> buildSyntheticItemProto() {
  asset::StaticMesh sm;
  sm.sub_meshes.resize(1);
  auto& sub = sm.sub_meshes[0];
  sub.mat.group = asset::MaterialGroup::WOOD;
  const std::array<Tempest::Vec3, 8> pts = {{
    {-5.f, -5.f, -5.f}, {5.f, -5.f, -5.f}, {5.f, 5.f, -5.f}, {-5.f, 5.f, -5.f},
    {-5.f, -5.f,  5.f}, {5.f, -5.f,  5.f}, {5.f, 5.f,  5.f}, {-5.f, 5.f,  5.f},
    }};
  for(size_t i = 0; i < pts.size(); ++i) {
    sub.wedges.push_back({{0.f, 1.f, 0.f}, {0.f, 0.f}, static_cast<uint16_t>(i)});
    sm.positions.push_back({pts[i].x, pts[i].y, pts[i].z});
    }
  constexpr uint16_t faces[12][3] = {
    {0, 2, 1}, {0, 3, 2}, {4, 5, 6}, {4, 6, 7},
    {0, 4, 7}, {0, 7, 3}, {1, 2, 6}, {1, 6, 5},
    {0, 1, 5}, {0, 5, 4}, {3, 7, 6}, {3, 6, 2},
    };
  for(const auto& f : faces)
    sub.triangles.push_back({{f[0], f[1], f[2]}});
  sm.bbox = {{-5.f, -5.f, -5.f}, {5.f, 5.f, 5.f}};
  return std::make_unique<ProtoMesh>(PackedMesh(std::move(sm), PackedMesh::PK_Visual), "ITMID_TEST_ITEM.MRM");
  }

struct TimingStats final {
  double medianUs = 0.0;
  double p95Us    = 0.0;
  double totalMs  = 0.0;
  };

TimingStats summarizeTimingsUs(std::vector<double>& samplesUs) {
  TimingStats stats;
  if(samplesUs.empty())
    return stats;
  double sumUs = 0.0;
  for(double x : samplesUs)
    sumUs += x;
  stats.totalMs = sumUs * 0.001;
  std::sort(samplesUs.begin(), samplesUs.end());
  const size_t n      = samplesUs.size();
  stats.medianUs      = (n % 2 == 1) ? samplesUs[n / 2] : 0.5 * (samplesUs[n / 2 - 1] + samplesUs[n / 2]);
  const size_t p95Idx = std::min((n * 95) / 100, n - 1);
  stats.p95Us         = samplesUs[p95Idx];
  return stats;
  }

size_t resolveSymbol(World& world, std::string_view name) {
  const size_t sym = world.rules().findSymbolIndex(name);
  CHECK(sym != size_t(-1));
  return sym;
  }

void populateItems(World& world, size_t targetCount, size_t bladeSym, size_t herbSym, bool detachHalf) {
  auto& wobj = WorldItmIdContract::wobj(world);
  for(size_t i = wobj.itmCount(); i < targetCount; ++i) {
    const float x   = -3000.f + static_cast<float>(i % 100) * 60.f;
    const float z   = -3000.f + static_cast<float>(i / 100) * 60.f;
    const size_t sym = (i % 3 == 0) ? herbSym : bladeSym;
    Item* it = nullptr;
    if((i % 7) == 0) {
      Tempest::Matrix4x4 m = Tempest::Matrix4x4::mkIdentity();
      m.translate(x, 80.f, z);
      it = world.addItemDyn(sym, m, size_t(-1));
      } else {
      it = world.addItem(sym, Tempest::Vec3{x, 80.f, z});
      }
    CHECK(it != nullptr);
    if(it != nullptr && detachHalf && (i % 2 == 1)) {
      auto& rec = it->mutableHandle();
      rec.value = static_cast<int32_t>(100 + i);
      CHECK(!it->isSharedRecord());
      }
    }
  CHECK(wobj.itmCount() == targetCount);
  }

void assertUnenabledBijection(const WorldObjects& wo) {
  const auto& vec = WorldItmIdContract::unenabledNonPlacedItems(wo);
  for(size_t i = 0; i < vec.size(); ++i) {
    const Item* it = vec[i];
    CHECK(it != nullptr);
    if(it != nullptr) {
      CHECK(WorldItmIdContract::unenabledSlot(*it) == static_cast<uint32_t>(i));
      CHECK(WorldItmIdContract::inWorldItems(*it));
      CHECK(!it->isPlacedItem());
      CHECK(!it->isDynamic());
      }
    }
  const auto& arr = WorldItmIdContract::itemArr(wo);
  size_t expectedTracked = 0;
  for(const auto& up : arr) {
    if(up == nullptr)
      continue;
    const bool tracked = (WorldItmIdContract::unenabledSlot(*up) != uint32_t(-1));
    const bool shouldBeTracked =
        WorldItmIdContract::inWorldItems(*up) && !up->isPlacedItem() && !up->isDynamic();
    CHECK(tracked == shouldBeTracked);
    if(tracked) {
      const uint32_t slot = WorldItmIdContract::unenabledSlot(*up);
      CHECK(static_cast<size_t>(slot) < vec.size() && vec[slot] == up.get());
      ++expectedTracked;
      }
    }
  CHECK(expectedTracked == vec.size());
  }

void verifyZipArchivesByteEqual(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
  mz_zip_archive za{};
  mz_zip_archive zb{};
  CHECK(mz_zip_reader_init_mem(&za, a.data(), a.size(), 0) != 0);
  CHECK(mz_zip_reader_init_mem(&zb, b.data(), b.size(), 0) != 0);
  const mz_uint numA = mz_zip_reader_get_num_files(&za);
  const mz_uint numB = mz_zip_reader_get_num_files(&zb);
  CHECK(numA > 0);
  CHECK(numA == numB);
  std::string          nameA;
  std::string          nameB;
  std::vector<uint8_t> bufA;
  std::vector<uint8_t> bufB;
  for(mz_uint i = 0; i < std::min(numA, numB); ++i) {
    mz_zip_archive_file_stat stA{};
    mz_zip_archive_file_stat stB{};
    CHECK(mz_zip_reader_file_stat(&za, i, &stA) != 0);
    CHECK(mz_zip_reader_file_stat(&zb, i, &stB) != 0);
    const mz_uint lenA = mz_zip_reader_get_filename(&za, i, nullptr, 0);
    const mz_uint lenB = mz_zip_reader_get_filename(&zb, i, nullptr, 0);
    nameA.assign(lenA, '\0');
    nameB.assign(lenB, '\0');
    if(lenA > 0)
      mz_zip_reader_get_filename(&za, i, nameA.data(), lenA);
    if(lenB > 0)
      mz_zip_reader_get_filename(&zb, i, nameB.data(), lenB);
    CHECK(nameA == nameB);
    CHECK(stA.m_uncomp_size == stB.m_uncomp_size);
    CHECK(stA.m_crc32 == stB.m_crc32);
    bufA.resize(static_cast<size_t>(stA.m_uncomp_size));
    bufB.resize(static_cast<size_t>(stB.m_uncomp_size));
    if(stA.m_uncomp_size > 0) {
      CHECK(mz_zip_reader_extract_to_mem(&za, i, bufA.data(), bufA.size(), 0) != 0);
      CHECK(mz_zip_reader_extract_to_mem(&zb, i, bufB.data(), bufB.size(), 0) != 0);
      CHECK(bufA == bufB);
      }
    }
  mz_zip_reader_end(&za);
  mz_zip_reader_end(&zb);
  }

// ============================================================================
// 1. itmId(const Item*), itmId(nullptr), and SaveItemRecordIndex (5,000 items)
// ============================================================================

void testItmIdAndSaveIndex(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* world  = session->world();
  auto* hero   = session->player();
  CHECK(world != nullptr && hero != nullptr);
  if(world == nullptr || hero == nullptr)
    return;

  auto& wobj     = WorldItmIdContract::wobj(*world);
  const size_t bladeSym = resolveSymbol(*world, "empty_game:traveler_blade");
  const size_t herbSym  = resolveSymbol(*world, "empty_game:meadow_herb");

  CHECK(WorldItmIdContract::activeSaveItemRecordIndex(wobj) == nullptr);

  // 1a. SmallSaveThreshold = 64 boundary (0, 1, 64 -> 0 allocs & 0 builds; 65 -> 1 build).
  {
    auto verifySmallBoundary = [&](size_t count, bool expectBuild) {
      populateItems(*world, count, bladeSym, herbSym, true);
      const uint32_t expectedLastHandleId = (count > 0)
          ? WorldItmIdContract::baselineItmId(wobj, static_cast<const void*>(&wobj.itm(count - 1).handle()))
          : uint32_t(-1);
      uint64_t allocCnt = 0;
      uint64_t allocByt = 0;
      ItmIdProbeGuard probeGuard(wobj);
      {
        WorldItmIdContract::SaveItemRecordIndexScope scope(wobj);
        ScopedAllocCounter alloc(allocCnt, allocByt);
        CHECK(world->itmId(nullptr) == uint32_t(-1));
        CHECK(world->itmId(static_cast<const Item*>(nullptr)) == uint32_t(-1));
        CHECK(world->itmId(static_cast<const void*>(nullptr)) == uint32_t(-1));
        CHECK(wobj.itmId(nullptr) == uint32_t(-1));
        CHECK(wobj.itmId(static_cast<const Item*>(nullptr)) == uint32_t(-1));
        CHECK(wobj.itmId(static_cast<const void*>(nullptr)) == uint32_t(-1));
        if(count > 0) {
          const Item* lastItem = &wobj.itm(count - 1);
          CHECK(world->itmId(lastItem) == static_cast<uint32_t>(count - 1));
          CHECK(world->itmId(static_cast<const void*>(lastItem)) == static_cast<uint32_t>(count - 1));
          CHECK(world->itmId(static_cast<const void*>(&lastItem->handle())) == expectedLastHandleId);
          }
      }
      if(expectBuild) {
        CHECK(probeGuard.probe.indexBuilds == 1);
        if(kCanCountAllocs)
          CHECK(allocCnt >= 1);
        } else {
        CHECK(probeGuard.probe.indexBuilds == 0);
        if(kCanCountAllocs) {
          CHECK(allocCnt == 0);
          CHECK(allocByt == 0);
          }
        }
      };

    verifySmallBoundary(0, false);
    verifySmallBoundary(1, false);
    verifySmallBoundary(WorldItmIdContract::SaveItemRecordIndex::SmallSaveThreshold, false);
    verifySmallBoundary(WorldItmIdContract::SaveItemRecordIndex::SmallSaveThreshold + 1, true);
  }

  // 1b. Populate 5,000 items mixing shared template ItemRecord* and unique detached ItemRecord*.
  constexpr size_t kItems = 5000;
  populateItems(*world, kItems, bladeSym, herbSym, true);

  // Verify O(1) itmId(const Item*) on all 5,000 items, nullptr, T_Inventory, takeItem'd, and foreign collision.
  {
    Item invItem(*world, bladeSym, Item::T_Inventory);
    Item invUniqueItem(*world, bladeSym, Item::T_Inventory);
    (void)invUniqueItem.mutableHandle();
    CHECK(world->itmId(&invItem) == uint32_t(-1));
    CHECK(world->itmId(&invUniqueItem) == uint32_t(-1));
    const uint32_t expectedSharedInvHandleId =
        WorldItmIdContract::baselineItmId(wobj, static_cast<const void*>(&invItem.handle()));
    CHECK(expectedSharedInvHandleId != uint32_t(-1));

    auto foreignSession = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
    auto* foreignWorld  = foreignSession->world();
    CHECK(foreignWorld != nullptr);
    Item* foreignColliding = nullptr;
    const void* foreignRec = nullptr;
    if(foreignWorld != nullptr) {
      populateItems(*foreignWorld, 10, bladeSym, herbSym, true);
      foreignColliding = &WorldItmIdContract::wobj(*foreignWorld).itm(5); // itemArrIdx == 5 (in-bounds in target world!)
      foreignRec       = &foreignColliding->handle();
      CHECK(WorldItmIdContract::itemArrIdx(*foreignColliding) == 5u);
      }

    {
      ItmIdProbeGuard probeGuard(wobj);
      uint64_t allocCnt = 0;
      uint64_t allocByt = 0;
      {
        ScopedAllocCounter alloc(allocCnt, allocByt);
        CHECK(world->itmId(nullptr) == uint32_t(-1));
        CHECK(world->itmId(static_cast<const Item*>(nullptr)) == uint32_t(-1));
        CHECK(world->itmId(static_cast<const void*>(nullptr)) == uint32_t(-1));
        for(size_t i = 0; i < kItems; ++i) {
          const Item* it = &wobj.itm(i);
          CHECK(world->itmId(it) == static_cast<uint32_t>(i));
          }
        CHECK(world->itmId(&invItem) == uint32_t(-1));
        CHECK(world->itmId(&invUniqueItem) == uint32_t(-1));
        if(foreignColliding != nullptr)
          CHECK(world->itmId(foreignColliding) == uint32_t(-1));
      }
      if(kCanCountAllocs) {
        CHECK(allocCnt == 0);
        CHECK(allocByt == 0);
        }
      CHECK(probeGuard.probe.indexBuilds == 0);
      // 3 nullptr calls (0 visits) + 5000 valid + 2 inv + 1 foreign = 5003 visits.
      CHECK(probeGuard.probe.visited == kItems + (foreignColliding != nullptr ? 3u : 2u));
    }

    // 1c. SaveItemRecordIndex at 5,000 items: nullptr 0-alloc/0-visit, single build, 0-alloc warm queries,
    // exact parity with linear scan (shared first-match, unique, Item*, nullptr, foreign, bogus stack/arbitrary).
    int               stackDummy   = 42;
    auto              heapDummy    = std::make_unique<int>(99);
    const void* const arbitraryPtr = reinterpret_cast<const void*>(static_cast<uintptr_t>(0xCAFEBABE12340000ULL));

    // Destroy foreignSession BEFORE looking up foreignColliding/foreignRec to verify no dereferencing.
    foreignSession.reset();

    std::vector<uint32_t> indexedIds;
    std::vector<uint32_t> linearIds;
    indexedIds.reserve(16384);
    linearIds.reserve(16384);

    {
      ItmIdProbeGuard probeGuard(wobj);
      probeGuard.probe.recordedIds = &indexedIds;
      World::SaveItemRecordIndexScope scope(*world);

      // 1,000 nullptr calls before any non-null query must do 0 allocations & 0 builds & 0 visits.
      uint64_t nullAllocCnt = 0;
      uint64_t nullAllocByt = 0;
      {
        ScopedAllocCounter alloc(nullAllocCnt, nullAllocByt);
        for(int k = 0; k < 1000; ++k) {
          CHECK(world->itmId(nullptr) == uint32_t(-1));
          CHECK(world->itmId(static_cast<const void*>(nullptr)) == uint32_t(-1));
          }
      }
      if(kCanCountAllocs) {
        CHECK(nullAllocCnt == 0);
        CHECK(nullAllocByt == 0);
        }
      CHECK(probeGuard.probe.indexBuilds == 0);
      CHECK(probeGuard.probe.visited == 0);

      // First non-null lookup triggers exactly 1 build (1 allocation).
      uint64_t buildAllocCnt = 0;
      uint64_t buildAllocByt = 0;
      {
        ScopedAllocCounter alloc(buildAllocCnt, buildAllocByt);
        CHECK(world->itmId(static_cast<const void*>(&wobj.itm(kItems - 1).handle())) == static_cast<uint32_t>(kItems - 1));
      }
      CHECK(probeGuard.probe.indexBuilds == 1);
      CHECK(probeGuard.probe.indexBytes >= kItems * sizeof(WorldItmIdContract::SaveItemRecordIndex::Entry));
      if(kCanCountAllocs)
        CHECK(buildAllocCnt == 1);

      // 5,000 ItemRecord* + 5,000 Item* as void* + sentinels -> 0 allocations, indexBuilds stays 1.
      uint64_t warmAllocCnt = 0;
      uint64_t warmAllocByt = 0;
      {
        ScopedAllocCounter alloc(warmAllocCnt, warmAllocByt);
        for(size_t i = 0; i < kItems; ++i) {
          const Item& it = wobj.itm(i);
          (void)world->itmId(static_cast<const void*>(&it.handle()));
          (void)world->itmId(static_cast<const void*>(&it));
          }
        CHECK(world->itmId(nullptr) == uint32_t(-1));
        CHECK(world->itmId(static_cast<const void*>(&stackDummy)) == uint32_t(-1));
        CHECK(world->itmId(static_cast<const void*>(heapDummy.get())) == uint32_t(-1));
        if(foreignColliding != nullptr)
          CHECK(world->itmId(static_cast<const void*>(foreignColliding)) == uint32_t(-1));
        if(foreignRec != nullptr)
          CHECK(world->itmId(foreignRec) == uint32_t(-1));
        CHECK(world->itmId(arbitraryPtr) == uint32_t(-1));
        CHECK(world->itmId(static_cast<const void*>(&invItem)) == uint32_t(-1));
        CHECK(world->itmId(static_cast<const void*>(&invItem.handle())) == expectedSharedInvHandleId);
        CHECK(world->itmId(static_cast<const void*>(&invUniqueItem)) == uint32_t(-1));
        CHECK(world->itmId(static_cast<const void*>(&invUniqueItem.handle())) == uint32_t(-1));
      }
      if(kCanCountAllocs) {
        CHECK(warmAllocCnt == 0);
        CHECK(warmAllocByt == 0);
        }
      CHECK(probeGuard.probe.indexBuilds == 1);
      CHECK(indexedIds.size() <= 16384u);
    }
    CHECK(WorldItmIdContract::activeSaveItemRecordIndex(wobj) == nullptr);

    // Compare exact recorded ID sequence against bypassed linear scan.
    {
      SaveItemRecordIndexBypassGuard bypassGuard(wobj, true);
      ItmIdProbeGuard                probeGuard(wobj);
      probeGuard.probe.bypassNullFastPath = true;
      probeGuard.probe.recordedIds        = &linearIds;
      World::SaveItemRecordIndexScope scope(*world);
      CHECK(WorldItmIdContract::activeSaveItemRecordIndex(wobj) == nullptr);

      for(int k = 0; k < 1000; ++k) {
        CHECK(world->itmId(nullptr) == uint32_t(-1));
        CHECK(world->itmId(static_cast<const void*>(nullptr)) == uint32_t(-1));
        }
      (void)world->itmId(static_cast<const void*>(&wobj.itm(kItems - 1).handle()));
      for(size_t i = 0; i < kItems; ++i) {
        const Item& it = wobj.itm(i);
        (void)world->itmId(static_cast<const void*>(&it.handle()));
        (void)world->itmId(static_cast<const void*>(&it));
        }
      (void)world->itmId(nullptr);
      (void)world->itmId(static_cast<const void*>(&stackDummy));
      (void)world->itmId(static_cast<const void*>(heapDummy.get()));
      if(foreignColliding != nullptr)
        (void)world->itmId(static_cast<const void*>(foreignColliding));
      if(foreignRec != nullptr)
        (void)world->itmId(foreignRec);
      (void)world->itmId(arbitraryPtr);
      (void)world->itmId(static_cast<const void*>(&invItem));
      (void)world->itmId(static_cast<const void*>(&invItem.handle()));
      (void)world->itmId(static_cast<const void*>(&invUniqueItem));
      (void)world->itmId(static_cast<const void*>(&invUniqueItem.handle()));
      CHECK(probeGuard.probe.indexBuilds == 0);
    }
    CHECK(indexedIds == linearIds);

    // Specifically verify shared template ItemRecord* returns the FIRST matching slot!
    size_t firstSharedBladeSlot = size_t(-1);
    size_t lastSharedBladeSlot  = size_t(-1);
    for(size_t i = 0; i < kItems; ++i) {
      const Item& it = wobj.itm(i);
      if(it.clsId() == bladeSym && it.isSharedRecord()) {
        if(firstSharedBladeSlot == size_t(-1))
          firstSharedBladeSlot = i;
        lastSharedBladeSlot = i;
        }
      }
    CHECK(firstSharedBladeSlot != size_t(-1) && lastSharedBladeSlot > firstSharedBladeSlot);
    if(firstSharedBladeSlot != size_t(-1)) {
      const void* sharedRec = &wobj.itm(lastSharedBladeSlot).handle();
      WorldItmIdContract::SaveItemRecordIndexScope scope(wobj);
      CHECK(wobj.itmId(sharedRec) == static_cast<uint32_t>(firstSharedBladeSlot));
      }
  }

  // 1d. Mid-scope churn: takeItem swap-remove (head/mid/tail), addItem/addItemDyn, ABA same-size,
  // and mutableHandle() clone invalidation.
  {
    ItmIdProbeGuard probeGuard(wobj);
    WorldItmIdContract::SaveItemRecordIndexScope scope(wobj);
    const auto* active = WorldItmIdContract::activeSaveItemRecordIndex(wobj);
    CHECK(active != nullptr);

    // Warm build.
    CHECK(wobj.itmId(static_cast<const void*>(&wobj.itm(10).handle())) <= 10u);
    CHECK(probeGuard.probe.indexBuilds == 1);
    CHECK(active->built);

    // (i) takeItem head, middle, tail.
    Item* headPtr = &wobj.itm(0);
    auto takenHead = wobj.takeItem(*headPtr);
    CHECK(takenHead != nullptr);
    CHECK(!active->built);
    CHECK(wobj.itmId(takenHead.get()) == uint32_t(-1));
    CHECK(wobj.itmId(static_cast<const void*>(takenHead.get())) == uint32_t(-1));
    CHECK(probeGuard.probe.indexBuilds == 2);

    Item* midPtr = &wobj.itm(wobj.itmCount() / 2);
    auto takenMid = wobj.takeItem(*midPtr);
    CHECK(takenMid != nullptr);
    CHECK(!active->built);
    CHECK(wobj.itmId(static_cast<const void*>(&wobj.itm(wobj.itmCount() / 2).handle())) != uint32_t(-1));
    CHECK(probeGuard.probe.indexBuilds == 3);

    Item* tailPtr = &wobj.itm(wobj.itmCount() - 1);
    auto takenTail = wobj.takeItem(*tailPtr);
    CHECK(takenTail != nullptr);
    CHECK(!active->built);
    CHECK(wobj.itmId(static_cast<const void*>(tailPtr)) == uint32_t(-1));
    CHECK(probeGuard.probe.indexBuilds == 4);

    // (ii) addItem & addItemDyn invalidate.
    Item* added1 = wobj.addItem(bladeSym, Tempest::Vec3{10.f, 80.f, 10.f});
    CHECK(added1 != nullptr && !active->built);
    CHECK(wobj.itmId(static_cast<const void*>(added1)) == static_cast<uint32_t>(wobj.itmCount() - 1));
    CHECK(probeGuard.probe.indexBuilds == 5);

    Item* addedDyn = wobj.addItemDyn(herbSym, Tempest::Matrix4x4::mkIdentity(), size_t(-1));
    CHECK(addedDyn != nullptr && !active->built);
    CHECK(wobj.itmId(static_cast<const void*>(addedDyn)) == static_cast<uint32_t>(wobj.itmCount() - 1));
    CHECK(probeGuard.probe.indexBuilds == 6);

    // (iii) Same-size ABA churn (takeItem + addItem leaves itemArr.size() identical!).
    const size_t sizeBeforeAba = wobj.itmCount();
    Item* abaVictim = &wobj.itm(100);
    auto takenAba = wobj.takeItem(*abaVictim);
    CHECK(takenAba != nullptr);
    Item* abaNew = wobj.addItem(herbSym, Tempest::Vec3{25.f, 80.f, 25.f});
    CHECK(abaNew != nullptr && wobj.itmCount() == sizeBeforeAba);
    CHECK(!active->built);
    CHECK(wobj.itmId(static_cast<const void*>(abaVictim)) == uint32_t(-1));
    CHECK(wobj.itmId(static_cast<const void*>(abaNew)) == static_cast<uint32_t>(sizeBeforeAba - 1));
    CHECK(probeGuard.probe.indexBuilds == 7);

    // (iv) mutableHandle() mid-scope clone invalidates SaveItemRecordIndex.
    size_t sharedSlot = size_t(-1);
    for(size_t i = 0; i < wobj.itmCount(); ++i) {
      if(wobj.itm(i).isSharedRecord()) {
        sharedSlot = i;
        break;
        }
      }
    CHECK(sharedSlot != size_t(-1));
    if(sharedSlot != size_t(-1)) {
      Item& sharedItem = wobj.itm(sharedSlot);
      const ItemRecord* oldSharedRec = &sharedItem.handle();
      const uint32_t oldExpected = wobj.itmId(static_cast<const void*>(oldSharedRec));
      CHECK(oldExpected == static_cast<uint32_t>(sharedSlot));
      CHECK(active->built);

      ItemRecord& clonedRec = sharedItem.mutableHandle();
      CHECK(&clonedRec != oldSharedRec);
      CHECK(!sharedItem.isSharedRecord());
      CHECK(!active->built);

      CHECK(wobj.itmId(static_cast<const void*>(&clonedRec)) == static_cast<uint32_t>(sharedSlot));
      CHECK(probeGuard.probe.indexBuilds == 8);

      // Verify oldSharedRec now matches linear scan (either a later shared item or -1).
      uint32_t linearOld = uint32_t(-1);
      {
        SaveItemRecordIndexBypassGuard bypassGuard(wobj, true);
        linearOld = wobj.itmId(static_cast<const void*>(oldSharedRec));
      }
      CHECK(wobj.itmId(static_cast<const void*>(oldSharedRec)) == linearOld);
      }
  }
  CHECK(WorldItmIdContract::activeSaveItemRecordIndex(wobj) == nullptr);

  // 1e. Nested SaveItemRecordIndexScope, bypass, and ThrowingODevice exception-unwind cleanup.
  {
    ItmIdProbeGuard probeGuard(wobj);
    WorldObjects::SaveItemRecordIndexScope outer(wobj);
    const auto* outerPtr = WorldItmIdContract::activeSaveItemRecordIndex(wobj);
    CHECK(outerPtr != nullptr);
    CHECK(wobj.itmId(static_cast<const void*>(&wobj.itm(0))) == 0u);
    CHECK(probeGuard.probe.indexBuilds == 1);
    {
      World::SaveItemRecordIndexScope inner(*world);
      CHECK(WorldItmIdContract::activeSaveItemRecordIndex(wobj) == outerPtr);
      CHECK(wobj.itmId(static_cast<const void*>(&wobj.itm(wobj.itmCount() - 1))) ==
            static_cast<uint32_t>(wobj.itmCount() - 1));
      CHECK(probeGuard.probe.indexBuilds == 1);
    }
    CHECK(WorldItmIdContract::activeSaveItemRecordIndex(wobj) == outerPtr);
  }
  CHECK(WorldItmIdContract::activeSaveItemRecordIndex(wobj) == nullptr);

  {
    SaveItemRecordIndexBypassGuard          bypassGuard(wobj, true);
    WorldItmIdContract::SaveItemRecordIndexScope skipped(wobj);
    CHECK(WorldItmIdContract::activeSaveItemRecordIndex(wobj) == nullptr);
  }
  CHECK(WorldItmIdContract::activeSaveItemRecordIndex(wobj) == nullptr);

  // Exception unwind during GameSession::save + standalone RpgStoryProgramRunner::saveRuntimeState parity.
  auto* modRules = dynamic_cast<modkit::ModGameRules*>(session->rules());
  CHECK(modRules != nullptr);
  if(modRules != nullptr) {
    Item& sharedIt = wobj.itm(10);
    Item& uniqueIt = wobj.itm(kItems - 10);
    (void)uniqueIt.mutableHandle();

    // Attach Npc pending AI_GotoItem pointing to items at slots 0 and uniqueIt.
    const WayPoint* startWp = world->findPoint("START");
    CHECK(startWp != nullptr);
    Npc* npcA = world->addNpc(hero->instanceSymbol(), hero->position() + Tempest::Vec3{150.f, 0.f, 0.f});
    Npc* npcB = world->addNpc(hero->instanceSymbol(), hero->position() + Tempest::Vec3{200.f, 0.f, 0.f});
    CHECK(npcA != nullptr && npcB != nullptr);
    if(npcA != nullptr && npcB != nullptr && startWp != nullptr) {
      auto actA  = AiQueue::aiGotoItem(wobj.itm(0));
      actA.point = startWp;
      npcA->aiPush(std::move(actA));
      auto actB  = AiQueue::aiGotoItem(uniqueIt);
      actB.point = startWp;
      npcB->aiPush(std::move(actB));
      }

    // ThrowingODevice mid-save must cleanly pop WorldObjects::save's SaveItemRecordIndexScope.
    {
      ItmIdProbeGuard probeGuard(wobj);
      ThrowingODevice dev(wobj, probeGuard.probe, 4096);
      bool caught = false;
      try {
        Serialize fout(dev);
        Tempest::Pixmap emptyThumb;
        session->save(fout, "ItmId Exception Safety", emptyThumb);
        }
      catch(const std::runtime_error&) {
        caught = true;
        }
      CHECK(caught);
      CHECK(dev.didTrigger());
      CHECK(WorldItmIdContract::activeSaveItemRecordIndex(wobj) == nullptr);
    }

    // Also verify exception-unwind cleanup after SaveItemRecordIndex has been built (indexBuilds == 1).
    {
      ItmIdProbeGuard probeGuard(wobj);
      bool caught = false;
      try {
        World::SaveItemRecordIndexScope scope(*world);
        CHECK(WorldItmIdContract::activeSaveItemRecordIndex(wobj) != nullptr);
        CHECK(world->itmId(static_cast<const void*>(&sharedIt.handle())) <= 10u);
        CHECK(probeGuard.probe.indexBuilds == 1);
        throw std::runtime_error("synthetic SaveItemRecordIndexScope unwind");
        }
      catch(const std::runtime_error&) {
        caught = true;
        }
      CHECK(caught);
      CHECK(probeGuard.probe.indexBuilds == 1);
      CHECK(WorldItmIdContract::activeSaveItemRecordIndex(wobj) == nullptr);
    }

    // 1f. End-to-end GameSession::save / load round-trip parity (indexed vs saveItemRecordIndexBypass).
    std::vector<uint8_t> indexedSessionBytes;
    std::vector<uint8_t> linearSessionBytes;

    {
      ItmIdProbeGuard probeGuard(wobj);
      Tempest::MemWriter writer(indexedSessionBytes);
      Serialize          fout(writer);
      Tempest::Pixmap    emptyThumb;
      session->save(fout, "ItmId Parity", emptyThumb);
      CHECK(WorldItmIdContract::activeSaveItemRecordIndex(wobj) == nullptr);
      CHECK(probeGuard.probe.indexBuilds == 0);
      CHECK(probeGuard.probe.calls >= 2);
    }
    {
      SaveItemRecordIndexBypassGuard bypassGuard(wobj, true);
      ItmIdProbeGuard                probeGuard(wobj);
      Tempest::MemWriter writer(linearSessionBytes);
      Serialize          fout(writer);
      Tempest::Pixmap    emptyThumb;
      session->save(fout, "ItmId Parity", emptyThumb);
      CHECK(WorldItmIdContract::activeSaveItemRecordIndex(wobj) == nullptr);
      CHECK(probeGuard.probe.indexBuilds == 0);
      CHECK(probeGuard.probe.calls >= 2);
    }

    // Deterministic World::save byte-for-byte parity (excluding wall-clock header/thumbnail).
    std::vector<uint8_t> indexedWorldBytes;
    std::vector<uint8_t> linearWorldBytes;
    {
      Tempest::MemWriter writer(indexedWorldBytes);
      Serialize          fout(writer);
      world->save(fout);
    }
    {
      SaveItemRecordIndexBypassGuard bypassGuard(wobj, true);
      Tempest::MemWriter writer(linearWorldBytes);
      Serialize          fout(writer);
      world->save(fout);
    }
    verifyZipArchivesByteEqual(indexedWorldBytes, linearWorldBytes);

    // Standalone RpgStoryProgramRunner::saveRuntimeState parity (exercises World::SaveItemRecordIndexScope
    // without calling ModGameRules::ensureStoryPrograms() on the standalone GameSession).
    modkit::RpgStoryProgramRunner storyRunner(*modRules);
    NativeBaseCatalog::Selection  sel;
    sel.identities.items = {
      {9001u, "STORY_ITEM_SHARED"},
      {9002u, "STORY_ITEM_UNIQUE"},
      {9003u, "STORY_ITEM_NULL"},
      };
    storyRunner.initFromCatalog({}, sel);
    storyRunner.setWorld(world);
    if(auto* s0 = storyRunner.storyOwnedInstance("STORY_ITEM_SHARED"))
      *s0 = std::static_pointer_cast<ItemInstance>(WorldItmIdContract::hitemShared(sharedIt));
    if(auto* s1 = storyRunner.storyOwnedInstance("STORY_ITEM_UNIQUE"))
      *s1 = std::static_pointer_cast<ItemInstance>(WorldItmIdContract::hitemShared(uniqueIt));

    std::vector<uint8_t>  indexedRuntimeBytes;
    std::vector<uint8_t>  linearRuntimeBytes;
    std::vector<uint32_t> indexedStoryIds;
    std::vector<uint32_t> linearStoryIds;
    {
      ItmIdProbeGuard probeGuard(wobj);
      probeGuard.probe.recordedIds = &indexedStoryIds;
      Tempest::MemWriter writer(indexedRuntimeBytes);
      Serialize          fout(writer);
      fout.setEntry(ScriptVars::StateEntry);
      storyRunner.saveRuntimeState(fout);
      CHECK(probeGuard.probe.indexBuilds == 1);
      CHECK(WorldItmIdContract::activeSaveItemRecordIndex(wobj) == nullptr);
    }
    {
      SaveItemRecordIndexBypassGuard bypassGuard(wobj, true);
      ItmIdProbeGuard                probeGuard(wobj);
      probeGuard.probe.bypassNullFastPath = true;
      probeGuard.probe.recordedIds        = &linearStoryIds;
      Tempest::MemWriter writer(linearRuntimeBytes);
      Serialize          fout(writer);
      fout.setEntry(ScriptVars::StateEntry);
      storyRunner.saveRuntimeState(fout);
      CHECK(probeGuard.probe.indexBuilds == 0);
      CHECK(WorldItmIdContract::activeSaveItemRecordIndex(wobj) == nullptr);
    }
    CHECK(!indexedStoryIds.empty());
    CHECK(indexedStoryIds == linearStoryIds);
    verifyZipArchivesByteEqual(indexedRuntimeBytes, linearRuntimeBytes);

    const uint32_t expectedItemCount = static_cast<uint32_t>(wobj.itmCount());
    const uint32_t expectedSlotA = world->itmId(&wobj.itm(0));
    const uint32_t expectedSlotB = world->itmId(&uniqueIt);
    storyRunner.setWorld(nullptr);
    session.reset();

    // Reload GameSession and verify AI_GotoItem targets are restored identically.
    Tempest::MemReader reader(indexedSessionBytes);
    Serialize          fin(reader);
    auto               reloaded = std::make_unique<GameSession>(fin, gothic.createStandaloneRules());
    auto*              rw       = reloaded->world();
    CHECK(rw != nullptr);
    if(rw != nullptr) {
      auto& rwo = WorldItmIdContract::wobj(*rw);
      CHECK(rwo.itmCount() == expectedItemCount);
      CHECK(rw->npcCount() >= 3);
      if(rw->npcCount() >= 3) {
        const auto* fA = rw->npcById(1)->aiQueueFront();
        const auto* fB = rw->npcById(2)->aiQueueFront();
        CHECK(fA != nullptr && fA->act == AI_GotoItem && fA->item == rw->itmById(expectedSlotA));
        CHECK(fB != nullptr && fB->act == AI_GotoItem && fB->item == rw->itmById(expectedSlotB));
        }
      }
    }
  }

// ============================================================================
// 2. hasItems(tag, itemCls) & interactivesByTag (2,000 interactives)
// ============================================================================

void testHasItemsAndInteractivesByTag(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* world  = session->world();
  CHECK(world != nullptr);
  if(world == nullptr)
    return;

  auto&        wobj     = WorldItmIdContract::wobj(*world);
  const size_t bladeSym = resolveSymbol(*world, "empty_game:traveler_blade");
  const size_t herbSym  = resolveSymbol(*world, "empty_game:meadow_herb");

  uint32_t nextZenId = 10000u;
  auto addTaggedChest = [&](std::string_view tag, size_t blades, size_t herbs) -> Interactive* {
    const uint32_t id = nextZenId++;
    const float    x  = -4000.f + static_cast<float>(id % 100u) * 80.f;
    const float    z  = -4000.f + static_cast<float>((id / 100u) % 100u) * 80.f;
    world->addPlacement(WorldFixture::makeMob(*world, id, tag, x, 100.f, z, true), true);
    Interactive* mob = &wobj.mobsi(wobj.mobsiCount() - 1);
    if(blades > 0)
      mob->inventory().addItem(bladeSym, blades, *world);
    if(herbs > 0)
      mob->inventory().addItem(herbSym, herbs, *world);
    return mob;
    };

  auto oracleHasItems = [&](std::string_view tag, size_t cls) -> size_t {
    uint64_t vis = 0;
    return WorldItmIdContract::baselineHasItems(wobj, tag, cls, vis);
    };

  // 2a. SmallThreshold = 64 boundary: 0 allocs, no index build.
  for(size_t i = 0; i < WorldItmIdContract::InteractivesByTagIndex::SmallThreshold; ++i)
    addTaggedChest("SMALL_" + std::to_string(i), i % 3, (i + 1) % 2);
  CHECK(wobj.mobsiCount() == WorldItmIdContract::InteractivesByTagIndex::SmallThreshold);
  {
    HasItemsProbeGuard probeGuard(wobj);
    uint64_t allocCnt = 0;
    uint64_t allocByt = 0;
    {
      ScopedAllocCounter alloc(allocCnt, allocByt);
      CHECK(world->hasItems("SMALL_0", bladeSym) == oracleHasItems("SMALL_0", bladeSym));
      CHECK(world->hasItems("SMALL_63", bladeSym) == oracleHasItems("SMALL_63", bladeSym));
      CHECK(world->hasItems("MISSING_TAG", bladeSym) == 0);
    }
    if(kCanCountAllocs) {
      CHECK(allocCnt == 0);
      CHECK(allocByt == 0);
      }
    CHECK(probeGuard.probe.indexBuilds == 0);
    CHECK(WorldItmIdContract::interactivesByTag(wobj).byTag.empty());
  }

  // 2b. Populate to 2,000 interactives including duplicate tags & empty "" tags.
  Interactive* dupA0 = addTaggedChest("DUP_A", 0, 2); // head: 0 blades, 2 herbs!
  Interactive* dupA1 = addTaggedChest("DUP_A", 5, 1); // 2nd: 5 blades, 1 herb
  Interactive* dupA2 = addTaggedChest("DUP_A", 9, 4); // 3rd: 9 blades, 4 herbs

  Interactive* empty0 = addTaggedChest("", 0, 3);
  Interactive* empty1 = addTaggedChest("", 7, 0);
  CHECK(dupA0 && dupA1 && dupA2 && empty0 && empty1);

  std::vector<std::string> uniqueTags;
  uniqueTags.reserve(2000);
  while(wobj.mobsiCount() < 2000) {
    std::string tag = "TAG_" + std::to_string(wobj.mobsiCount());
    addTaggedChest(tag, wobj.mobsiCount() % 7, wobj.mobsiCount() % 5);
    uniqueTags.push_back(std::move(tag));
    }
  CHECK(wobj.mobsiCount() == 2000);

  // Lazy build on first > 64 query, then 0 allocs & visited == 1 on warm queries.
  {
    HasItemsProbeGuard probeGuard(wobj);
    // First query builds index once.
    CHECK(world->hasItems("DUP_A", bladeSym) == 0); // MUST return dupA0's 0, NOT dupA1's 5 or sum!
    CHECK(probeGuard.probe.indexBuilds == 1);
    CHECK(probeGuard.probe.visited == 1);

    // Warm queries: 0 allocations, visited == 1 each.
    probeGuard.probe.visited = 0;
    uint64_t allocCnt = 0;
    uint64_t allocByt = 0;
    {
      ScopedAllocCounter alloc(allocCnt, allocByt);
      CHECK(world->hasItems("DUP_A", bladeSym) == 0);
      CHECK(world->hasItems("DUP_A", herbSym) == 2);
      CHECK(world->hasItems("", bladeSym) == 0);
      CHECK(world->hasItems("", herbSym) == 3);
      CHECK(world->hasItems(uniqueTags.back(), bladeSym) == oracleHasItems(uniqueTags.back(), bladeSym));
      CHECK(world->hasItems("NONEXISTENT_TAG_XYZ", bladeSym) == 0);
    }
    if(kCanCountAllocs) {
      CHECK(allocCnt == 0);
      CHECK(allocByt == 0);
      }
    CHECK(probeGuard.probe.indexBuilds == 1);
    CHECK(probeGuard.probe.visited == 6);

    // 2c. removeInteractive of non-head duplicate (dupA2) -> O(1), NO rebuild, parity preserved.
    WorldItmIdContract::removeInteractive(wobj, dupA2);
    CHECK(!WorldItmIdContract::interactivesByTag(wobj).dirty);
    CHECK(world->hasItems("DUP_A", bladeSym) == 0);
    CHECK(world->hasItems("DUP_A", herbSym) == 2);
    CHECK(probeGuard.probe.indexBuilds == 1);

    // 2d. removeInteractive of head duplicate (dupA0) -> promotes dupA1 cleanly without full rebuild.
    WorldItmIdContract::removeInteractive(wobj, dupA0);
    CHECK(!WorldItmIdContract::interactivesByTag(wobj).dirty);
    CHECK(world->hasItems("DUP_A", bladeSym) == 5);
    CHECK(world->hasItems("DUP_A", herbSym) == 1);
    CHECK(probeGuard.probe.indexBuilds == 1);

    // 2e. removeInteractive of last interactive of tag (dupA1) -> erases bucket, returns 0.
    WorldItmIdContract::removeInteractive(wobj, dupA1);
    CHECK(!WorldItmIdContract::interactivesByTag(wobj).dirty);
    CHECK(world->hasItems("DUP_A", bladeSym) == 0);
    CHECK(world->hasItems("DUP_A", herbSym) == 0);
    CHECK(probeGuard.probe.indexBuilds == 1);

    // Remove head of empty "" tag -> promotes empty1.
    WorldItmIdContract::removeInteractive(wobj, empty0);
    CHECK(world->hasItems("", bladeSym) == 7);
    CHECK(world->hasItems("", herbSym) == 0);
    CHECK(probeGuard.probe.indexBuilds == 1);

    // 2f. addInteractive of existing tag ("") keeps earlier rep (empty1); new tag is immediately indexed.
    Interactive* empty2 = addTaggedChest("", 42, 42);
    Interactive* newTag = addTaggedChest("BRAND_NEW_TAG", 13, 7);
    CHECK(empty2 != nullptr && newTag != nullptr);
    CHECK(!WorldItmIdContract::interactivesByTag(wobj).dirty);
    CHECK(world->hasItems("", bladeSym) == 7);
    CHECK(world->hasItems("BRAND_NEW_TAG", bladeSym) == 13);
    CHECK(world->hasItems("BRAND_NEW_TAG", herbSym) == 7);
    CHECK(probeGuard.probe.indexBuilds == 1);
  }

  // 2g. 500-op randomized addInteractive / removeInteractive / hasItems churn vs linear-scan oracle.
  {
    std::mt19937_64 rng(0x2676A11CEULL);
    const std::array<std::string_view, 8> poolTags = {
      "", "CHURN_A", "CHURN_B", "CHURN_C", "DUP_X", "DUP_Y", "TAG_100", "MISSING"
      };
    std::vector<Interactive*> churned;
    for(size_t i = 0; i < 40; ++i) {
      std::string_view t = poolTags[i % (poolTags.size() - 1)];
      churned.push_back(addTaggedChest(t, (i * 3) % 11, (i * 5) % 9));
      }

    for(int step = 0; step < 500; ++step) {
      const uint64_t r = rng();
      if((r % 3) == 0) {
        std::string_view t = poolTags[static_cast<size_t>((r >> 4) % (poolTags.size() - 1))];
        churned.push_back(addTaggedChest(t, static_cast<size_t>(r % 17), static_cast<size_t>((r >> 8) % 13)));
        } else if((r % 3) == 1 && !churned.empty()) {
        const size_t idx = static_cast<size_t>((r >> 4) % churned.size());
        WorldItmIdContract::removeInteractive(wobj, churned[idx]);
        churned[idx] = churned.back();
        churned.pop_back();
        }
      for(std::string_view qTag : poolTags) {
        const size_t cls = ((r & 1u) == 0u) ? bladeSym : herbSym;
        CHECK(world->hasItems(qTag, cls) == oracleHasItems(qTag, cls));
        }
      }
  }

  // 2h. Shrink back <= SmallThreshold clears byTag & falls back to zero-alloc linear scan.
  {
    auto smallSess = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
    auto* sw       = smallSess->world();
    CHECK(sw != nullptr);
    if(sw != nullptr) {
      auto& swo = WorldItmIdContract::wobj(*sw);
      std::vector<Interactive*> mobs;
      for(size_t i = 0; i < 70; ++i) {
        sw->addPlacement(WorldFixture::makeMob(*sw, 50000u + static_cast<uint32_t>(i),
                                               "SHRINK_" + std::to_string(i),
                                               static_cast<float>(i) * 10.f, 100.f, 0.f, true),
                         true);
        mobs.push_back(&swo.mobsi(swo.mobsiCount() - 1));
        }
      CHECK(sw->hasItems("SHRINK_69", bladeSym) == 0);
      CHECK(!WorldItmIdContract::interactivesByTag(swo).byTag.empty());
      for(size_t i = 0; i < 20; ++i) {
        WorldItmIdContract::removeInteractive(swo, mobs.back());
        mobs.pop_back();
        }
      CHECK(swo.mobsiCount() == 50);
      CHECK(sw->hasItems("SHRINK_49", bladeSym) == 0);
      CHECK(WorldItmIdContract::interactivesByTag(swo).byTag.empty());
      }
  }
  }

// ============================================================================
// 3. untrackUnenabledNonPlacedItem & unenabledSlot (5,000 items)
// ============================================================================

void testUnenabledNonPlacedTracking(Gothic& gothic) {
  auto proto   = buildSyntheticItemProto();
  CHECK(proto != nullptr);
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* world  = session->world();
  CHECK(world != nullptr);
  if(world == nullptr)
    return;

  auto&        wobj     = WorldItmIdContract::wobj(*world);
  const size_t bladeSym = resolveSymbol(*world, "empty_game:traveler_blade");
  const size_t herbSym  = resolveSymbol(*world, "empty_game:meadow_herb");

  // 3a. Populate 5,000 non-placed unenabled items & verify bijection.
  constexpr size_t kCount = 5000;
  populateItems(*world, kCount, bladeSym, herbSym, false);
  CHECK(WorldItmIdContract::unenabledNonPlacedItems(wobj).size() == kCount);
  assertUnenabledBijection(wobj);

  // 3b. Untrack head (0), middle, tail via untrackUnenabledNonPlacedItem and takeItem with 0 allocs.
  {
    const auto& vec = WorldItmIdContract::unenabledNonPlacedItems(wobj);
    Item* headIt = vec.front();
    Item* tailBeforeHead = vec.back();
    uint64_t allocCnt = 0;
    uint64_t allocByt = 0;
    {
      ScopedAllocCounter alloc(allocCnt, allocByt);
      WorldItmIdContract::untrackUnenabledNonPlacedItem(wobj, *headIt);
      // Idempotent second untrack.
      WorldItmIdContract::untrackUnenabledNonPlacedItem(wobj, *headIt);
    }
    if(kCanCountAllocs) {
      CHECK(allocCnt == 0);
      CHECK(allocByt == 0);
      }
    CHECK(WorldItmIdContract::unenabledSlot(*headIt) == uint32_t(-1));
    CHECK(vec.front() == tailBeforeHead);
    CHECK(WorldItmIdContract::unenabledSlot(*tailBeforeHead) == 0u);
    CHECK(vec.size() == kCount - 1);

    Item* midIt = vec[vec.size() / 2];
    WorldItmIdContract::untrackUnenabledNonPlacedItem(wobj, *midIt);
    CHECK(WorldItmIdContract::unenabledSlot(*midIt) == uint32_t(-1));

    Item* tailIt = vec.back();
    WorldItmIdContract::untrackUnenabledNonPlacedItem(wobj, *tailIt);
    CHECK(WorldItmIdContract::unenabledSlot(*tailIt) == uint32_t(-1));

    // Re-track all three to keep bijection intact before takeItem test.
    WorldItmIdContract::trackUnenabledNonPlacedItem(wobj, *headIt);
    WorldItmIdContract::trackUnenabledNonPlacedItem(wobj, *midIt);
    WorldItmIdContract::trackUnenabledNonPlacedItem(wobj, *tailIt);
    CHECK(vec.size() == kCount);
    assertUnenabledBijection(wobj);

    // takeItem untracks head/middle/tail cleanly.
    Item* take0 = vec.front();
    Item* takeM = vec[vec.size() / 2];
    Item* takeL = vec.back();
    auto u0 = world->takeItem(*take0);
    auto uM = world->takeItem(*takeM);
    auto uL = world->takeItem(*takeL);
    CHECK(u0 && WorldItmIdContract::unenabledSlot(*u0) == uint32_t(-1));
    CHECK(uM && WorldItmIdContract::unenabledSlot(*uM) == uint32_t(-1));
    CHECK(uL && WorldItmIdContract::unenabledSlot(*uL) == uint32_t(-1));
    assertUnenabledBijection(wobj);
  }

  // 3c. Physics enable / disable transitions & enableCharacterItems(..., skipPlaced=true) compaction.
  {
    Item* phys0 = wobj.addItem(bladeSym, Tempest::Vec3{0.f, 80.f, 0.f});
    Item* phys1 = wobj.addItem(bladeSym, Tempest::Vec3{50.f, 80.f, 0.f});
    Item* farIt = wobj.addItem(bladeSym, Tempest::Vec3{5000.f, 80.f, 5000.f});
    Item* stale = wobj.addItem(bladeSym, Tempest::Vec3{5000.f, 80.f, 5100.f});
    CHECK(phys0 && phys1 && farIt && stale);

    // Direct setPhysicsEnable -> untrackUnenabledNonPlacedItem via onItemPhysicsEnabled; setPhysicsDisable -> re-track.
    WorldItmIdContract::setProtoAndEnablePhysics(*phys0, *world, proto.get());
    CHECK(phys0->isDynamic());
    CHECK(WorldItmIdContract::unenabledSlot(*phys0) == uint32_t(-1));
    assertUnenabledBijection(wobj);

    phys0->setPhysicsDisable();
    CHECK(!phys0->isDynamic());
    CHECK(WorldItmIdContract::unenabledSlot(*phys0) != uint32_t(-1));
    assertUnenabledBijection(wobj);

    // enableCharacterItems(center, r, true): enables phys0 & phys1 (within 200 cm), compacts stale dynamic body, keeps farIt.
    WorldItmIdContract::setProtoAndEnablePhysics(*phys1, *world, proto.get());
    phys1->setPhysicsDisable();
    WorldItmIdContract::giveBodyWithoutHook(*world, *stale);
    CHECK(stale->isDynamic() && WorldItmIdContract::unenabledSlot(*stale) != uint32_t(-1));

    wobj.enableCharacterItems(Tempest::Vec3{0.f, 80.f, 0.f}, 200.f, true);
    CHECK(phys0->isDynamic() && WorldItmIdContract::unenabledSlot(*phys0) == uint32_t(-1));
    CHECK(phys1->isDynamic() && WorldItmIdContract::unenabledSlot(*phys1) == uint32_t(-1));
    CHECK(WorldItmIdContract::unenabledSlot(*stale) == uint32_t(-1));
    CHECK(!farIt->isDynamic() && WorldItmIdContract::unenabledSlot(*farIt) != uint32_t(-1));
    assertUnenabledBijection(wobj);
  }

  // 3d. Item(Item&&) and ItemTorchBurning(Item&&) leave unenabledSlot == uint32_t(-1).
  {
    Item src(*world, bladeSym, Item::T_Inventory);
    Item moved(std::move(src));
    CHECK(WorldItmIdContract::unenabledSlot(moved) == uint32_t(-1));

    Item torchSrc(*world, bladeSym, Item::T_Inventory);
    ItemTorchBurning movedTorch(std::move(torchSrc));
    CHECK(WorldItmIdContract::unenabledSlot(movedTorch) == uint32_t(-1));
  }

  // 3e. World::save / World::load resets unenabledSlot & rebuilds unenabledNonPlacedItems bijection.
  {
    std::vector<uint8_t> bytes;
    {
      Tempest::MemWriter writer(bytes);
      Serialize          fout(writer);
      Tempest::Pixmap    emptyThumb;
      session->save(fout, "Unenabled Load", emptyThumb);
    }
    Tempest::MemReader reader(bytes);
    Serialize          fin(reader);
    const auto         hdr = SaveGameHeader::load(fin, nullptr);
    CHECK(hdr.isCompatible());
    world->load(fin);
    assertUnenabledBijection(wobj);
  }
  }

// ============================================================================
// 4. Paired A/B/B/A Benchmarks (5,000 items + 2,000 interactives)
// ============================================================================

void runPairedBenchmarks(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* world  = session->world();
  CHECK(world != nullptr);
  if(world == nullptr)
    return;

  auto&        wobj     = WorldItmIdContract::wobj(*world);
  const size_t bladeSym = resolveSymbol(*world, "empty_game:traveler_blade");
  const size_t herbSym  = resolveSymbol(*world, "empty_game:meadow_herb");

  constexpr size_t kItems = 5000;
  constexpr size_t kMobs  = 2000;
  populateItems(*world, kItems, bladeSym, herbSym, true);

  for(size_t i = 0; i < kMobs; ++i) {
    const std::string tag = "BENCH_TAG_" + std::to_string(i);
    const float       x   = -4000.f + static_cast<float>(i % 100) * 80.f;
    const float       z   = -4000.f + static_cast<float>(i / 100) * 80.f;
    world->addPlacement(WorldFixture::makeMob(*world, 70000u + static_cast<uint32_t>(i), tag, x, 100.f, z, true), true);
    if((i % 2) == 0)
      wobj.mobsi(i).inventory().addItem(bladeSym, (i % 5) + 1, *world);
    }
  CHECK(wobj.itmCount() == kItems);
  CHECK(wobj.mobsiCount() == kMobs);

  constexpr size_t kWarmup = 3;
  constexpr size_t kRounds = 12;

  // (a) itmId(const Item*) vs linear scan (5,000 items).
  {
    std::vector<const Item*> queries(kItems);
    for(size_t i = 0; i < kItems; ++i)
      queries[i] = &wobj.itm((i * 131u) % kItems);

    uint64_t beforeVis = 0;
    uint64_t afterVis  = 0;
    uint32_t sinkAcc   = 0;
    std::vector<double> beforeUs, afterUs;
    beforeUs.reserve(kRounds);
    afterUs.reserve(kRounds);

    for(size_t r = 0; r < kWarmup + kRounds; ++r) {
      auto runBefore = [&]() -> double {
        uint64_t vis = 0;
        uint32_t acc = 0;
        const auto t0 = Clock::now();
        for(const Item* q : queries)
          acc ^= WorldItmIdContract::baselineItmIdPtr(wobj, q, vis);
        const auto t1 = Clock::now();
        sinkAcc ^= acc;
        beforeVis = vis;
        return std::chrono::duration<double, std::micro>(t1 - t0).count();
        };
      auto runAfter = [&]() -> double {
        uint32_t acc = 0;
        const auto t0 = Clock::now();
        for(const Item* q : queries)
          acc ^= wobj.itmId(q);
        const auto t1 = Clock::now();
        sinkAcc ^= acc;
        return std::chrono::duration<double, std::micro>(t1 - t0).count();
        };

      double b = 0.0, a = 0.0;
      if((r & 1u) == 0u) {
        b = runBefore();
        a = runAfter();
        } else {
        a = runAfter();
        b = runBefore();
        }
      if(r >= kWarmup) {
        beforeUs.push_back(b);
        afterUs.push_back(a);
        }
      }
    {
      ItmIdProbeGuard probeGuard(wobj);
      for(const Item* q : queries)
        sinkAcc ^= wobj.itmId(q);
      afterVis = probeGuard.probe.visited;
    }
    volatile uint32_t sink = sinkAcc;
    (void)sink;
    CHECK(afterVis == kItems);
    CHECK(beforeVis > kItems * 100);
    const TimingStats bs = summarizeTimingsUs(beforeUs);
    const TimingStats as = summarizeTimingsUs(afterUs);
    std::printf("BENCH itmId_ptr_5k N=%zu rounds=%zu before_visited=%llu after_visited=%llu "
                "before_median_us=%.3f before_p95_us=%.3f after_median_us=%.3f after_p95_us=%.3f\n",
                kItems, kRounds,
                static_cast<unsigned long long>(beforeVis),
                static_cast<unsigned long long>(afterVis),
                bs.medianUs, bs.p95Us, as.medianUs, as.p95Us);
  }

  // (b) itmId(const void*) indexed (SaveItemRecordIndexScope) vs saveItemRecordIndexBypass (5,000 items).
  {
    std::vector<const void*> queries(kItems);
    for(size_t i = 0; i < kItems; ++i)
      queries[i] = &wobj.itm((i * 131u) % kItems).handle();

    uint64_t beforeVis = 0;
    uint64_t afterVis  = 0;
    uint64_t afterBuilds = 0;
    uint32_t sinkAcc = 0;
    std::vector<double> beforeUs, afterUs;
    beforeUs.reserve(kRounds);
    afterUs.reserve(kRounds);

    for(size_t r = 0; r < kWarmup + kRounds; ++r) {
      auto runBefore = [&]() -> double {
        SaveItemRecordIndexBypassGuard bypassGuard(wobj, true);
        uint32_t acc = 0;
        const auto t0 = Clock::now();
        WorldItmIdContract::SaveItemRecordIndexScope scope(wobj);
        for(const void* q : queries)
          acc ^= wobj.itmId(q);
        const auto t1 = Clock::now();
        sinkAcc ^= acc;
        return std::chrono::duration<double, std::micro>(t1 - t0).count();
        };
      auto runAfter = [&]() -> double {
        uint32_t acc = 0;
        const auto t0 = Clock::now();
        WorldItmIdContract::SaveItemRecordIndexScope scope(wobj);
        for(const void* q : queries)
          acc ^= wobj.itmId(q);
        const auto t1 = Clock::now();
        sinkAcc ^= acc;
        return std::chrono::duration<double, std::micro>(t1 - t0).count();
        };

      double b = 0.0, a = 0.0;
      if((r & 1u) == 0u) {
        b = runBefore();
        a = runAfter();
        } else {
        a = runAfter();
        b = runBefore();
        }
      if(r >= kWarmup) {
        beforeUs.push_back(b);
        afterUs.push_back(a);
        }
      }
    {
      SaveItemRecordIndexBypassGuard bypassGuard(wobj, true);
      ItmIdProbeGuard                probeGuard(wobj);
      WorldItmIdContract::SaveItemRecordIndexScope scope(wobj);
      for(const void* q : queries)
        sinkAcc ^= wobj.itmId(q);
      beforeVis = probeGuard.probe.visited;
    }
    {
      ItmIdProbeGuard probeGuard(wobj);
      WorldItmIdContract::SaveItemRecordIndexScope scope(wobj);
      for(const void* q : queries)
        sinkAcc ^= wobj.itmId(q);
      afterVis    = probeGuard.probe.visited;
      afterBuilds = probeGuard.probe.indexBuilds;
    }
    volatile uint32_t sink = sinkAcc;
    (void)sink;
    CHECK(afterBuilds == 1);
    CHECK(afterVis < beforeVis / 10);
    const TimingStats bs = summarizeTimingsUs(beforeUs);
    const TimingStats as = summarizeTimingsUs(afterUs);
    std::printf("BENCH itmId_void_saveindex_5k N=%zu rounds=%zu before_visited=%llu after_visited=%llu after_builds=%llu "
                "before_median_us=%.3f before_p95_us=%.3f after_median_us=%.3f after_p95_us=%.3f\n",
                kItems, kRounds,
                static_cast<unsigned long long>(beforeVis),
                static_cast<unsigned long long>(afterVis),
                static_cast<unsigned long long>(afterBuilds),
                bs.medianUs, bs.p95Us, as.medianUs, as.p95Us);
  }

  // (c) hasItems(tag, itemCls) indexed vs hasItemsIndexBypass (2,000 interactives).
  {
    std::vector<std::string> queries(kMobs);
    for(size_t i = 0; i < kMobs; ++i)
      queries[i] = "BENCH_TAG_" + std::to_string((i * 131u) % kMobs);

    // Warm the tag index before steady-state queries.
    (void)wobj.hasItems(queries.front(), bladeSym);

    uint64_t beforeVis = 0;
    uint64_t afterVis  = 0;
    size_t   sinkAcc   = 0;
    std::vector<double> beforeUs, afterUs;
    beforeUs.reserve(kRounds);
    afterUs.reserve(kRounds);

    for(size_t r = 0; r < kWarmup + kRounds; ++r) {
      auto runBefore = [&]() -> double {
        HasItemsIndexBypassGuard bypassGuard(wobj, true);
        size_t acc = 0;
        const auto t0 = Clock::now();
        for(const auto& q : queries)
          acc += wobj.hasItems(q, bladeSym);
        const auto t1 = Clock::now();
        sinkAcc += acc;
        return std::chrono::duration<double, std::micro>(t1 - t0).count();
        };
      auto runAfter = [&]() -> double {
        size_t acc = 0;
        const auto t0 = Clock::now();
        for(const auto& q : queries)
          acc += wobj.hasItems(q, bladeSym);
        const auto t1 = Clock::now();
        sinkAcc += acc;
        return std::chrono::duration<double, std::micro>(t1 - t0).count();
        };

      double b = 0.0, a = 0.0;
      if((r & 1u) == 0u) {
        b = runBefore();
        a = runAfter();
        } else {
        a = runAfter();
        b = runBefore();
        }
      if(r >= kWarmup) {
        beforeUs.push_back(b);
        afterUs.push_back(a);
        }
      }
    {
      HasItemsIndexBypassGuard bypassGuard(wobj, true);
      HasItemsProbeGuard       probeGuard(wobj);
      for(const auto& q : queries)
        sinkAcc += wobj.hasItems(q, bladeSym);
      beforeVis = probeGuard.probe.visited;
    }
    {
      HasItemsProbeGuard probeGuard(wobj);
      for(const auto& q : queries)
        sinkAcc += wobj.hasItems(q, bladeSym);
      afterVis = probeGuard.probe.visited;
    }
    volatile size_t sink = sinkAcc;
    (void)sink;
    CHECK(afterVis == kMobs);
    CHECK(beforeVis > kMobs * 100);
    const TimingStats bs = summarizeTimingsUs(beforeUs);
    const TimingStats as = summarizeTimingsUs(afterUs);
    std::printf("BENCH hasItems_2k M=%zu rounds=%zu before_visited=%llu after_visited=%llu "
                "before_median_us=%.3f before_p95_us=%.3f after_median_us=%.3f after_p95_us=%.3f\n",
                kMobs, kRounds,
                static_cast<unsigned long long>(beforeVis),
                static_cast<unsigned long long>(afterVis),
                bs.medianUs, bs.p95Us, as.medianUs, as.p95Us);
  }

  // (d) untrackUnenabledNonPlacedItem O(1) swap-pop vs std::erase linear scan (5,000 items, batch of 64 untracks).
  {
    auto& vec = WorldItmIdContract::unenabledNonPlacedItems(wobj);
    CHECK(vec.size() == kItems);
    const std::vector<Item*> snapshot = vec;

    constexpr size_t kBatch = 64;
    std::vector<Item*> victims(kBatch);
    for(size_t i = 0; i < kBatch; ++i)
      victims[i] = snapshot[(i * 73u) % kItems];

    std::vector<double> beforeUs, afterUs;
    beforeUs.reserve(kRounds);
    afterUs.reserve(kRounds);

    auto resetPool = [&]() {
      for(Item* it : snapshot)
        WorldItmIdContract::untrackUnenabledNonPlacedItem(wobj, *it);
      CHECK(vec.empty());
      for(Item* it : snapshot)
        WorldItmIdContract::trackUnenabledNonPlacedItem(wobj, *it);
      assertUnenabledBijection(wobj);
      };

    for(size_t r = 0; r < kWarmup + kRounds; ++r) {
      auto runBefore = [&]() -> double {
        const auto t0 = Clock::now();
        for(Item* v : victims)
          WorldItmIdContract::baselineUntrackErase(wobj, *v);
        const auto t1 = Clock::now();
        WorldItmIdContract::syncUnenabledSlots(wobj);
        for(Item* v : victims)
          WorldItmIdContract::trackUnenabledNonPlacedItem(wobj, *v);
        return std::chrono::duration<double, std::micro>(t1 - t0).count();
        };
      auto runAfter = [&]() -> double {
        const auto t0 = Clock::now();
        for(Item* v : victims)
          WorldItmIdContract::untrackUnenabledNonPlacedItem(wobj, *v);
        const auto t1 = Clock::now();
        for(Item* v : victims)
          WorldItmIdContract::trackUnenabledNonPlacedItem(wobj, *v);
        return std::chrono::duration<double, std::micro>(t1 - t0).count();
        };

      double b = 0.0, a = 0.0;
      if((r & 1u) == 0u) {
        b = runBefore();
        if(r == 0)
          assertUnenabledBijection(wobj);
        a = runAfter();
        } else {
        a = runAfter();
        b = runBefore();
        }
      if(r >= kWarmup) {
        beforeUs.push_back(b);
        afterUs.push_back(a);
        }
      if((r % 4u) == 3u)
        resetPool();
      }
    assertUnenabledBijection(wobj);
    const TimingStats bs = summarizeTimingsUs(beforeUs);
    const TimingStats as = summarizeTimingsUs(afterUs);
    std::printf("BENCH untrack_unenabled_64_of_5k N=%zu batch=%zu rounds=%zu "
                "before_median_us=%.3f before_p95_us=%.3f after_median_us=%.3f after_p95_us=%.3f\n",
                kItems, kBatch, kRounds,
                bs.medianUs, bs.p95Us, as.medianUs, as.p95Us);
  }
  std::fflush(stdout);
  }

// 5. WorldObjects::NpcInstanceIndex (findNpcByInstance), ItemInstanceIndex (findItemByInstance),
//    and ModGameRules::invokeRefreshAtInsert cached symbol resolution & paired A/B/B/A benchmarks.
void testInstanceIndexParityZeroAllocAndBench(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  CHECK(session->world() != nullptr && session->player() != nullptr);
  auto* world = session->world();
  auto* hero  = session->player();
  if(world == nullptr || hero == nullptr)
    return;

  auto&       wobj     = WorldItmIdContract::wobj(*world);
  const auto& bladeOpt = world->rules().findItemInstance("empty_game:traveler_blade");
  const auto& herbOpt  = world->rules().findItemInstance("empty_game:meadow_herb");
  CHECK(bladeOpt.has_value() && herbOpt.has_value());
  if(!bladeOpt || !herbOpt)
    return;

  const size_t bladeSym = *bladeOpt;
  const size_t herbSym  = *herbOpt;
  const size_t extraSym = 77701u;
  const size_t missSym  = 77999u;

  auto verifyAllItemParity = [&](const std::vector<size_t>& classes) {
    for(size_t cls : classes) {
      size_t count = 0;
      for(const auto& ptr : WorldItmIdContract::itemArr(wobj))
        if(ptr->clsId() == cls)
          ++count;
      for(size_t n = 0; n <= count + 1u; ++n) {
        Item* expected = WorldItmIdContract::baselineFindItemByInstance(wobj, cls, n);
        Item* actual   = wobj.findItemByInstance(cls, n);
        CHECK(actual == expected);
        }
      }
    CHECK(wobj.findItemByInstance(missSym, 0) == nullptr);
    };

  auto verifyAllNpcParity = [&](const std::vector<size_t>& syms) {
    for(size_t sym : syms) {
      size_t count = 0;
      for(const auto& ptr : WorldItmIdContract::npcArr(wobj))
        if(ptr->instanceSymbol() == sym)
          ++count;
      for(size_t n = 0; n <= count + 1u; ++n) {
        Npc* expected = WorldItmIdContract::baselineFindNpcByInstance(wobj, sym, n);
        Npc* actual   = wobj.findNpcByInstance(sym, n);
        CHECK(actual == expected);
        }
      }
    CHECK(wobj.findNpcByInstance(999991u, 0) == nullptr);
    };

  // --- 5a. ItemInstanceIndex parity: empty, addItem/addItemDyn, swap-and-pop (tail, cross-class, same-class, >MaxIncrementalShift), save/load, 0-alloc ---
  {
    const std::vector<size_t> classes = {bladeSym, herbSym, extraSym};
    CHECK(WorldItmIdContract::itemInstanceIndex(wobj).dirty);
    CHECK(wobj.findItemByInstance(bladeSym, 0) == nullptr);
    CHECK(!WorldItmIdContract::itemInstanceIndex(wobj).dirty);

    // Build controlled layout: [0]=B0, [1]=H0, [2]=B1, [3]=E0, [4]=H1, [5]=B2, [6]=H2, [7]=B3
    // Exercises addItem + addItemDyn incremental onAppend (index must stay clean).
    auto addAt = [&](size_t cls, float x, bool dyn) -> Item* {
      if(dyn) {
        Tempest::Matrix4x4 m = Tempest::Matrix4x4::mkIdentity();
        m.translate(x, 50.f, 0.f);
        return world->addItemDyn(cls, m, size_t(-1));
        }
      return world->addItem(cls, Tempest::Vec3{x, 50.f, 0.f});
      };

    Item* b0 = addAt(bladeSym, 10.f, false);
    Item* h0 = addAt(herbSym,  20.f, true);
    Item* b1 = addAt(bladeSym, 30.f, false);
    Item* e0 = addAt(extraSym, 40.f, true);
    Item* h1 = addAt(herbSym,  50.f, false);
    Item* b2 = addAt(bladeSym, 60.f, false);
    Item* h2 = addAt(herbSym,  70.f, true);
    Item* b3 = addAt(bladeSym, 80.f, false);
    CHECK(b0 && h0 && b1 && e0 && h1 && b2 && h2 && b3);
    CHECK(!WorldItmIdContract::itemInstanceIndex(wobj).dirty);
    verifyAllItemParity(classes);

    // Case 1: Same-class head swap-pop: takeItem(b0 at idx 0) swaps b3 (same class!) from tail into idx 0 -> B order becomes [b3, b1, b2].
    {
      auto taken = world->takeItem(*b0);
      CHECK(taken.get() == b0);
      CHECK(!WorldItmIdContract::itemInstanceIndex(wobj).dirty);
      CHECK(wobj.findItemByInstance(bladeSym, 0) == b3);
      CHECK(wobj.findItemByInstance(bladeSym, 1) == b1);
      CHECK(wobj.findItemByInstance(bladeSym, 2) == b2);
      verifyAllItemParity(classes);
    }

    // Case 2: Cross-class middle swap-pop: tail is h2 (herbSym); takeItem(b1 at idx 2) swaps h2 into idx 2 (between h0@1 and h1@4!).
    {
      auto taken = world->takeItem(*b1);
      CHECK(taken.get() == b1);
      CHECK(!WorldItmIdContract::itemInstanceIndex(wobj).dirty);
      CHECK(wobj.findItemByInstance(herbSym, 0) == h0);
      CHECK(wobj.findItemByInstance(herbSym, 1) == h2);
      CHECK(wobj.findItemByInstance(herbSym, 2) == h1);
      verifyAllItemParity(classes);
    }

    // Case 3: Cross-class swap where swapped jumps BEFORE bucket.first: tail is b2 (bladeSym); takeItem(h0 at idx 1) swaps b2 into idx 1 (after b3@0),
    // then add a new extraSym tail e1 and takeItem(b3 at idx 0) -> e1 jumps ahead of e0@3!
    {
      auto taken = world->takeItem(*h0);
      CHECK(taken.get() == h0);
      CHECK(!WorldItmIdContract::itemInstanceIndex(wobj).dirty);
      verifyAllItemParity(classes);

      Item* e1 = addAt(extraSym, 90.f, false);
      CHECK(e1 != nullptr);
      CHECK(!WorldItmIdContract::itemInstanceIndex(wobj).dirty);
      auto taken2 = world->takeItem(*b3);
      CHECK(taken2.get() == b3);
      CHECK(!WorldItmIdContract::itemInstanceIndex(wobj).dirty);
      CHECK(wobj.findItemByInstance(extraSym, 0) == e1);
      CHECK(wobj.findItemByInstance(extraSym, 1) == e0);
      verifyAllItemParity(classes);
    }

    // Case 4: Tail removal (swapped == nullptr) and draining last item of a class.
    {
      Item* tailIt = WorldItmIdContract::itemArr(wobj).back().get();
      auto taken = world->takeItem(*tailIt);
      CHECK(taken != nullptr);
      CHECK(!WorldItmIdContract::itemInstanceIndex(wobj).dirty);
      verifyAllItemParity(classes);
    }

    // Case 5: Large bucket (> MaxIncrementalShift = 64): O(1) tail-pop stays clean, middle swap-pop invalidates & rebuilds cleanly.
    {
      std::vector<Item*> bulkHerbs;
      const size_t bulkCount = WorldItmIdContract::ItemInstanceIndex::MaxIncrementalShift + 12u;
      bulkHerbs.reserve(bulkCount);
      for(size_t i = 0; i < bulkCount; ++i)
        bulkHerbs.push_back(addAt(herbSym, 200.f + float(i) * 5.f, false));
      CHECK(!WorldItmIdContract::itemInstanceIndex(wobj).dirty);
      verifyAllItemParity(classes);

      // Tail-pop from >64 bucket stays O(1) and clean.
      {
        Item* tailHerb = bulkHerbs.back();
        bulkHerbs.pop_back();
        auto takenTail = world->takeItem(*tailHerb);
        CHECK(takenTail.get() == tailHerb);
        CHECK(!WorldItmIdContract::itemInstanceIndex(wobj).dirty);
        verifyAllItemParity(classes);
      }

      auto takenMid = world->takeItem(*bulkHerbs[5]);
      CHECK(takenMid != nullptr);
      CHECK(WorldItmIdContract::itemInstanceIndex(wobj).dirty);
      verifyAllItemParity(classes);
      CHECK(!WorldItmIdContract::itemInstanceIndex(wobj).dirty);

      // Warm findItemByInstance must perform 0 heap allocations for hits (n=0, n>0) and misses.
      uint64_t allocCnt = 0, allocByt = 0;
      {
        ScopedAllocCounter alloc(allocCnt, allocByt);
        for(size_t k = 0; k < 64; ++k) {
          CHECK(wobj.findItemByInstance(herbSym, 0) != nullptr);
          CHECK(wobj.findItemByInstance(herbSym, 20) != nullptr);
          CHECK(wobj.findItemByInstance(herbSym, bulkCount + 50u) == nullptr);
          CHECK(wobj.findItemByInstance(missSym, 0) == nullptr);
          }
      }
      if(kCanCountAllocs) {
        CHECK(allocCnt == 0);
        CHECK(allocByt == 0);
        }
    }
  }

  // --- 5b. NpcInstanceIndex parity: >UINT32_MAX guard, bulk onAppend, tail/middle takeNpc (<=64 & >64),
  //         insertPlayer, updateSimTiers sort, transformInto/transformBack, resetPositionToTA, save/load, 0-alloc ---
  {
    const size_t heroSym = hero->instanceSymbol();
    const size_t symA    = 61001u;
    const size_t symB    = 61002u;
    const size_t symT    = 61003u;
    const std::vector<size_t> syms = {heroSym, symA, symB, symT};

    // Overflow (> UINT32_MAX) guard must return nullptr with 0 allocations and without forcing a rebuild.
    if constexpr (sizeof(size_t) > sizeof(uint32_t)) {
      const size_t over32 = size_t(uint32_t(-1)) + 1u;
      uint64_t allocCnt = 0, allocByt = 0;
      {
        ScopedAllocCounter alloc(allocCnt, allocByt);
        CHECK(wobj.findNpcByInstance(over32, 0) == nullptr);
        CHECK(wobj.findNpcByInstance(size_t(-1), 0) == nullptr);
      }
      if(kCanCountAllocs) {
        CHECK(allocCnt == 0);
        CHECK(allocByt == 0);
        }
      }

    // Warm index on initial world (contains hero).
    CHECK(wobj.findNpcByInstance(heroSym, 0) == hero);
    CHECK(!WorldItmIdContract::npcInstanceIndex(wobj).dirty);

    // Spawn mixed NPCs across symA, symB, and > MaxIncrementalShift (74) of symA; onAppend keeps index clean.
    std::vector<Npc*> aNpcs;
    std::vector<Npc*> bNpcs;
    const size_t kBulkA = WorldItmIdContract::NpcInstanceIndex::MaxIncrementalShift + 10u;
    for(size_t i = 0; i < 6; ++i) {
      Npc* nb = world->addNpc(symB, Tempest::Vec3{300.f + float(i) * 40.f, 50.f, 200.f});
      CHECK(nb != nullptr);
      if(nb != nullptr)
        bNpcs.push_back(nb);
      }
    for(size_t i = 0; i < kBulkA; ++i) {
      Npc* na = world->addNpc(symA, Tempest::Vec3{400.f + float(i) * 20.f, 50.f, -200.f});
      CHECK(na != nullptr);
      if(na != nullptr)
        aNpcs.push_back(na);
      }
    CHECK(!WorldItmIdContract::npcInstanceIndex(wobj).dirty);
    verifyAllNpcParity(syms);

    // Tail takeNpc (onPopTail) on >64 bucket stays O(1) and clean!
    {
      Npc* tailA = aNpcs.back();
      aNpcs.pop_back();
      auto taken = WorldItmIdContract::takeNpc(wobj, tailA);
      CHECK(taken.get() == tailA);
      CHECK(!WorldItmIdContract::npcInstanceIndex(wobj).dirty);
      verifyAllNpcParity(syms);
    }

    // Middle takeNpc on small bucket (symB, size 6 <= 64) stays incremental & clean!
    {
      Npc* headB = bNpcs[0];
      Npc* midB  = bNpcs[3];
      auto t1 = WorldItmIdContract::takeNpc(wobj, headB);
      CHECK(t1.get() == headB);
      CHECK(!WorldItmIdContract::npcInstanceIndex(wobj).dirty);
      auto t2 = WorldItmIdContract::takeNpc(wobj, midB);
      CHECK(t2.get() == midB);
      CHECK(!WorldItmIdContract::npcInstanceIndex(wobj).dirty);
      verifyAllNpcParity(syms);
    }

    // Middle takeNpc on large bucket (symA, size > 64) invalidates cleanly and rebuilds on next query.
    {
      Npc* midA = aNpcs[10];
      aNpcs.erase(aNpcs.begin() + 10);
      auto taken = WorldItmIdContract::takeNpc(wobj, midA);
      CHECK(taken.get() == midA);
      CHECK(WorldItmIdContract::npcInstanceIndex(wobj).dirty);
      verifyAllNpcParity(syms);
      CHECK(!WorldItmIdContract::npcInstanceIndex(wobj).dirty);
    }

    // Npc::transformInto / transformBack -> noteNpcInstanceChange invalidates and reflects new & restored symbols.
    {
      Npc* morphTarget = aNpcs[0];
      CHECK(morphTarget->transformInto(symT));
      CHECK(WorldItmIdContract::npcInstanceIndex(wobj).dirty);
      CHECK(wobj.findNpcByInstance(symT, 0) == morphTarget);
      verifyAllNpcParity(syms);

      morphTarget->transformBack();
      CHECK(WorldItmIdContract::npcInstanceIndex(wobj).dirty);
      CHECK(wobj.findNpcByInstance(symT, 0) == nullptr);
      verifyAllNpcParity(syms);
    }

    // updateSimTiers(true) re-sorting npcArr -> invalidateNpcOrder invalidates and preserves exact post-sort order.
    {
      // Reverse handle().id among aNpcs so sort reorders them dramatically.
      for(size_t i = 0; i < aNpcs.size(); ++i)
        aNpcs[i]->mutableHandle().id = int32_t(10000 - int32_t(i));
      WorldItmIdContract::updateSimTiersBeforeTick(wobj);
      CHECK(WorldItmIdContract::npcInstanceIndex(wobj).dirty);
      verifyAllNpcParity(syms);
      CHECK(!WorldItmIdContract::npcInstanceIndex(wobj).dirty);
    }

    // takeNpc(hero) + World::insertPlayer -> invalidates cleanly and restores World::player() & lookup.
    {
      auto takenHero = WorldItmIdContract::takeNpc(wobj, hero);
      CHECK(takenHero.get() == hero);
      CHECK(wobj.findNpcByInstance(heroSym, 0) == nullptr);
      world->insertPlayer(std::move(takenHero), "START");
      hero = world->player();
      CHECK(hero != nullptr);
      CHECK(WorldItmIdContract::npcInstanceIndex(wobj).dirty);
      CHECK(wobj.findNpcByInstance(heroSym, 0) == hero);
      verifyAllNpcParity(syms);
    }

    // Warm findNpcByInstance must perform 0 heap allocations for hits (n=0, n>0) and misses.
    {
      uint64_t allocCnt = 0, allocByt = 0;
      {
        ScopedAllocCounter alloc(allocCnt, allocByt);
        for(size_t k = 0; k < 64; ++k) {
          CHECK(wobj.findNpcByInstance(heroSym, 0) == hero);
          CHECK(wobj.findNpcByInstance(symA, 0) != nullptr);
          CHECK(wobj.findNpcByInstance(symA, 25) != nullptr);
          CHECK(wobj.findNpcByInstance(symA, 9999) == nullptr);
          CHECK(wobj.findNpcByInstance(999991u, 0) == nullptr);
          }
      }
      if(kCanCountAllocs) {
        CHECK(allocCnt == 0);
        CHECK(allocByt == 0);
        }
    }

    // Save/load round-trip parity for both NpcInstanceIndex (with populated symA/symB) and ItemInstanceIndex.
    {
      std::vector<uint8_t> saveBytes;
      {
        Tempest::MemWriter writer(saveBytes);
        Serialize          fout(writer);
        Tempest::Pixmap    emptyThumb;
        session->save(fout, "InstanceIndex RoundTrip", emptyThumb);
      }
      Tempest::MemReader reader(saveBytes.data(), saveBytes.size());
      Serialize          fin(reader);
      auto reloaded = std::make_unique<GameSession>(fin, gothic.createStandaloneRules());
      CHECK(reloaded->world() != nullptr);
      if(reloaded->world() != nullptr) {
        auto& rwo = WorldItmIdContract::wobj(*reloaded->world());
        CHECK(WorldItmIdContract::npcInstanceIndex(rwo).dirty);
        CHECK(WorldItmIdContract::itemInstanceIndex(rwo).dirty);
        CHECK(WorldItmIdContract::npcArr(rwo).size() == WorldItmIdContract::npcArr(wobj).size());
        for(size_t sym : syms) {
          size_t count = 0;
          for(const auto& ptr : WorldItmIdContract::npcArr(rwo))
            if(ptr->instanceSymbol() == sym)
              ++count;
          for(size_t n = 0; n <= count + 1u; ++n)
            CHECK(rwo.findNpcByInstance(sym, n) == WorldItmIdContract::baselineFindNpcByInstance(rwo, sym, n));
          }
        for(size_t cls : {bladeSym, herbSym, extraSym}) {
          size_t count = 0;
          for(const auto& ptr : WorldItmIdContract::itemArr(rwo))
            if(ptr->clsId() == cls)
              ++count;
          for(size_t n = 0; n <= count + 1u; ++n)
            CHECK(rwo.findItemByInstance(cls, n) == WorldItmIdContract::baselineFindItemByInstance(rwo, cls, n));
          }
        }
    }

    // resetPositionToTA(false) retires NPCs with invalid waypoints into npcInvalid and keeps exact index parity
    // even while valid NPCs call invokeRefreshAtInsert -> findNpcByInstance mid-loop.
    {
      Npc* retireNpc = world->addNpc(symT, Tempest::Vec3{600.f, 50.f, 600.f});
      CHECK(retireNpc != nullptr);
      if(retireNpc != nullptr) {
        retireNpc->setWaypointName("NONEXISTENT_WP_RESET_TEST");
        CHECK(wobj.findNpcByInstance(symT, 0) == retireNpc);
        WorldItmIdContract::resetPositionToTA(wobj, false);
        CHECK(wobj.findNpcByInstance(symT, 0) == nullptr);
        CHECK(wobj.findNpcByInstance(heroSym, 0) == hero);
        CHECK(wobj.findNpcByInstance(symA, 0) != nullptr);
        verifyAllNpcParity(syms);
        }
    }
  }

  // --- 5c. ModGameRules::invokeRefreshAtInsert cached symbols, catalog auto-invalidation & hero-ID semantics ---
  {
    auto refreshSession = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
    CHECK(refreshSession->world() != nullptr && refreshSession->player() != nullptr);
    auto* rWorld   = refreshSession->world();
    auto* rHero    = refreshSession->player();
    auto* modRules = dynamic_cast<modkit::ModGameRules*>(refreshSession->rules());
    CHECK(modRules != nullptr);
    if(rWorld != nullptr && rHero != nullptr && modRules != nullptr) {
      auto& rWobj  = WorldItmIdContract::wobj(*rWorld);
      auto& runner = modRules->ensureStoryPrograms();
      runner.setWorld(rWorld);

      // Catalog v1: define ITMW_1H_BAU_MACE = 55001 directly via initFromCatalog (WITHOUT calling syncPatchCaches).
      {
        StockStoryPrograms::Catalog  prep;
        NativeBaseCatalog::Selection cat;
        cat.identities.items.push_back({55001u, "ITMW_1H_BAU_MACE"});
        cat.initialState.push_back({55100u, "B_REFRESHATINSERT.HER", NativeBaseCatalog::Alias::Npc});
        runner.initFromCatalog(std::move(prep), std::move(cat));
      }

      // addNpc invokes invokeRefreshAtInsert with default human guild 1 (GIL_PAL), granting club v1 automatically.
      Npc* sld1 = rWorld->addNpc(62001u, Tempest::Vec3{100.f, 50.f, 100.f});
      CHECK(sld1 != nullptr);
      if(sld1 != nullptr) {
        CHECK(sld1->itemCount(55001u) == 1u);
        CHECK(runner.resolveNpc(runner.actorSlot("B_REFRESHATINSERT.HER")) == rHero);
        sld1->clearInventory();
        sld1->mutableHandle().guild = 7; // GIL_SLD (standalone human [0..7] & in club switch)
        sld1->mutableHandle().attribute[ATR_HITPOINTSMAX] = 100;
        sld1->mutableHandle().attribute[ATR_HITPOINTS]    = 40;
        modRules->invokeRefreshAtInsert(*sld1);
        CHECK(sld1->attribute(ATR_HITPOINTS) == 100);
        CHECK(sld1->itemCount(55001u) == 1u);
        CHECK(runner.resolveNpc(runner.actorSlot("B_REFRESHATINSERT.HER")) == rHero);
        }

      // Catalog v2: reload directly with ITMW_1H_BAU_MACE = 55002 (again WITHOUT calling syncPatchCaches).
      {
        StockStoryPrograms::Catalog  prep;
        NativeBaseCatalog::Selection cat;
        cat.identities.items.push_back({55002u, "ITMW_1H_BAU_MACE"});
        cat.initialState.push_back({55100u, "B_REFRESHATINSERT.HER", NativeBaseCatalog::Alias::Npc});
        runner.initFromCatalog(std::move(prep), std::move(cat));
      }

      Npc* sld2 = rWorld->addNpc(62002u, Tempest::Vec3{150.f, 50.f, 100.f});
      CHECK(sld2 != nullptr);
      if(sld2 != nullptr) {
        CHECK(sld2->itemCount(55001u) == 0u);
        CHECK(sld2->itemCount(55002u) == 1u);
        CHECK(runner.resolveNpc(runner.actorSlot("B_REFRESHATINSERT.HER")) == rHero);
        }

      // Known hero ID with no matching NPC while another live player() exists MUST clear B_REFRESHATINSERT.HER (no fallback).
      // Conversely, ONLY an unknown hero ID (cachedPlayerSymbolId == -1) falls back to world.player().
      if(sld2 != nullptr) {
        CHECK(rHero->transformInto(62999u));
        CHECK(rWorld->player() == rHero);
        CHECK(rWorld->findNpcByInstance(modRules->findSymbolIndex("PC_HERO")) == nullptr);
        sld2->mutableHandle().guild = 20; // skip extra club grant; focus on actor-slot resolution
        modRules->invokeRefreshAtInsert(*sld2);
        CHECK(runner.actorSlot("B_REFRESHATINSERT.HER") == nullptr);

        modkit::ModGameRules::Config unknownHeroCfg;
        unknownHeroCfg.playerArchetype.clear();
        modkit::ModGameRules unknownRules(unknownHeroCfg);
        auto& unknownRunner = unknownRules.ensureStoryPrograms();
        unknownRunner.setWorld(rWorld);
        {
          StockStoryPrograms::Catalog  prep;
          NativeBaseCatalog::Selection cat;
          cat.initialState.push_back({55100u, "B_REFRESHATINSERT.HER", NativeBaseCatalog::Alias::Npc});
          unknownRunner.initFromCatalog(std::move(prep), std::move(cat));
        }
        unknownRules.invokeRefreshAtInsert(*sld2);
        CHECK(unknownRunner.resolveNpc(unknownRunner.actorSlot("B_REFRESHATINSERT.HER")) == rHero);

        rHero->transformBack();
        modRules->invokeRefreshAtInsert(*sld2);
        CHECK(runner.resolveNpc(runner.actorSlot("B_REFRESHATINSERT.HER")) == rHero);
        }

      // Hero absent from world: B_REFRESHATINSERT.HER clears to null and unarmed human still receives club v2.
      auto takenHero = WorldItmIdContract::takeNpc(rWobj, rHero);
      CHECK(takenHero.get() == rHero);
      Npc* mil3 = rWorld->addNpc(62003u, Tempest::Vec3{200.f, 50.f, 100.f});
      CHECK(mil3 != nullptr);
      if(mil3 != nullptr) {
        CHECK(mil3->itemCount(55002u) == 1u);
        CHECK(runner.actorSlot("B_REFRESHATINSERT.HER") == nullptr);
        }

      // Reinsert hero via World::insertPlayer: hero itself is never granted a club, and warm invokeRefreshAtInsert allocates 0 bytes.
      rWorld->insertPlayer(std::move(takenHero), "START");
      rHero = rWorld->player();
      CHECK(rHero != nullptr);
      if(rHero != nullptr) {
        rHero->clearInventory();
        rHero->mutableHandle().guild = 7;
        modRules->invokeRefreshAtInsert(*rHero);
        CHECK(rHero->itemCount(55002u) == 0u);

        Npc* wolf = rWorld->addNpc(62004u, Tempest::Vec3{250.f, 50.f, 100.f});
        CHECK(wolf != nullptr);
        if(wolf != nullptr) {
          wolf->mutableHandle().guild = 20;
          modRules->invokeRefreshAtInsert(*wolf);
          uint64_t allocCnt = 0, allocByt = 0;
          {
            ScopedAllocCounter alloc(allocCnt, allocByt);
            for(int i = 0; i < 64; ++i) {
              modRules->invokeRefreshAtInsert(*wolf);
              modRules->invokeRefreshAtInsert(*rHero);
              }
          }
          if(kCanCountAllocs) {
            CHECK(allocCnt == 0);
            CHECK(allocByt == 0);
            }
          }
        }
      }
  }

  // --- 5d. Paired microbenchmarks (isolated lookup/spawn scaling; not full-frame FPS) ---
  // (i) Cold bulk insert + per-insert hero lookup scaling at two sizes (N = 256 and N = 1024, hero absent, npcDispatchDirty == true).
  for(const size_t kScaleN : {size_t(256), size_t(1024)}) {
    auto coldSession = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
    auto* cWorld     = coldSession->world();
    auto* cHero      = coldSession->player();
    auto* cRules     = dynamic_cast<modkit::ModGameRules*>(coldSession->rules());
    if(cWorld == nullptr || cHero == nullptr || cRules == nullptr)
      continue;
    auto& cWobj = WorldItmIdContract::wobj(*cWorld);
    auto  taken = WorldItmIdContract::takeNpc(cWobj, cHero);
    CHECK(taken.get() == cHero);
    CHECK(WorldItmIdContract::npcDispatchDirty(cWobj));

    const size_t heroSym = cRules->findSymbolIndex("PC_HERO");
    CHECK(heroSym != size_t(-1));

    // Measure incremental indexed bulk addNpc (which calls invokeRefreshAtInsert -> findNpcByInstance + onAppend)
    // alongside the equivalent legacy O(N^2) linear-scan cost across prefixes 0..kScaleN-1.
    const auto tOpt0 = Clock::now();
    for(size_t i = 0; i < kScaleN; ++i)
      (void)cWorld->addNpc(85000u + i, Tempest::Vec3{float(i % 32) * 50.f, 50.f, float(i / 32) * 50.f});
    const auto tOpt1 = Clock::now();
    const double addNpcOptUs = std::chrono::duration<double, std::micro>(tOpt1 - tOpt0).count();

    // Isolated per-insert lookup component only (prefix 0..i linear npcArr scan vs indexed O(1) lookup).
    const auto& arr = WorldItmIdContract::npcArr(cWobj);
    CHECK(arr.size() == kScaleN);
    uintptr_t coldSink = 0;
    const auto tBase0 = Clock::now();
    for(size_t i = 0; i < kScaleN; ++i) {
      Npc* found = nullptr;
      for(size_t j = 0; j < i; ++j) {
        if(arr[j]->instanceSymbol() == heroSym) {
          found = arr[j].get();
          break;
          }
        }
      coldSink ^= reinterpret_cast<uintptr_t>(found);
      }
    const auto tBase1 = Clock::now();
    const double legacyPrefixLookupUs = std::chrono::duration<double, std::micro>(tBase1 - tBase0).count();

    const auto tIdx0 = Clock::now();
    for(size_t i = 0; i < kScaleN; ++i)
      coldSink ^= reinterpret_cast<uintptr_t>(cWobj.findNpcByInstance(heroSym, 0));
    const auto tIdx1 = Clock::now();
    const double indexedLookupUs = std::chrono::duration<double, std::micro>(tIdx1 - tIdx0).count();
    volatile uintptr_t sink = coldSink;
    (void)sink;

    const double lookupSpeedup = indexedLookupUs > 0.0 ? legacyPrefixLookupUs / indexedLookupUs : 0.0;
    std::printf("BENCH cold_insert_lookup_scaling N=%zu add_npc_total_us=%.2f "
                "legacy_prefix_lookup_us=%.2f indexed_lookup_us=%.2f lookup_speedup=%.2fx\n",
                kScaleN, addNpcOptUs, legacyPrefixLookupUs, indexedLookupUs, lookupSpeedup);
    cWorld->insertPlayer(std::move(taken), "START");
    }

  // (ii) Warm lookups (NpcSpatialTable fast path vs NpcInstanceIndex; linear itemArr vs ItemInstanceIndex)
  //      and equal-work invokeRefreshAtInsert (known missing hero ID, warm NpcSpatialTable baseline).
  {
    auto benchSession = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
    CHECK(benchSession->world() != nullptr && benchSession->player() != nullptr);
    auto* bWorld   = benchSession->world();
    auto* bHero    = benchSession->player();
    auto* modRules = dynamic_cast<modkit::ModGameRules*>(benchSession->rules());
    if(bWorld == nullptr || bHero == nullptr || modRules == nullptr)
      return;

    auto& bWobj = WorldItmIdContract::wobj(*bWorld);
    constexpr size_t kN      = 1000;
    constexpr size_t kWarmup = 3;
    constexpr size_t kRounds = 15;

    std::vector<size_t> npcQueries;
    npcQueries.reserve(kN);
    for(size_t i = 0; i < kN; ++i) {
      const size_t sym = 80000u + i;
      Npc* n = bWorld->addNpc(sym, Tempest::Vec3{float(i % 40) * 50.f, 50.f, float(i / 40) * 50.f});
      if(n != nullptr)
        n->mutableHandle().guild = 20;
      npcQueries.push_back(sym);
      }
    std::vector<size_t> itemQueries;
    itemQueries.reserve(kN);
    for(size_t i = 0; i < kN; ++i) {
      const size_t cls = 90000u + i;
      (void)bWorld->addItem(cls, Tempest::Vec3{float(i % 40) * 50.f, 50.f, float(i / 40) * 50.f});
      itemQueries.push_back(cls);
      }

    // Build NpcSpatialTable so baselineFindNpcByInstance exercises its real pre-PR fast path (!npcDispatchDirty).
    WorldItmIdContract::refreshSocietyDispatch(bWobj);
    CHECK(!WorldItmIdContract::npcDispatchDirty(bWobj));
    CHECK(bWobj.findNpcByInstance(npcQueries.back(), 0) != nullptr);
    CHECK(bWobj.findItemByInstance(itemQueries.back(), 0) != nullptr);

    uintptr_t sinkAcc = 0;
    // Warm findNpcByInstance: old NpcSpatialTable::findByInstance vs NpcInstanceIndex::find.
    {
      std::vector<double> baseUs, optUs;
      baseUs.reserve(kRounds);
      optUs.reserve(kRounds);
      auto runBase = [&]() -> double {
        const auto t0 = Clock::now();
        uintptr_t acc = 0;
        for(size_t sym : npcQueries)
          acc ^= reinterpret_cast<uintptr_t>(WorldItmIdContract::baselineFindNpcByInstance(bWobj, sym, 0));
        const auto t1 = Clock::now();
        sinkAcc ^= acc;
        return std::chrono::duration<double, std::micro>(t1 - t0).count();
        };
      auto runOpt = [&]() -> double {
        const auto t0 = Clock::now();
        uintptr_t acc = 0;
        for(size_t sym : npcQueries)
          acc ^= reinterpret_cast<uintptr_t>(bWobj.findNpcByInstance(sym, 0));
        const auto t1 = Clock::now();
        sinkAcc ^= acc;
        return std::chrono::duration<double, std::micro>(t1 - t0).count();
        };
      for(size_t r = 0; r < kWarmup + kRounds; ++r) {
        double b = 0.0, o = 0.0;
        if((r & 1u) == 0u) { b = runBase(); o = runOpt(); }
        else               { o = runOpt();  b = runBase(); }
        if(r >= kWarmup) { baseUs.push_back(b); optUs.push_back(o); }
        }
      const TimingStats bs = summarizeTimingsUs(baseUs);
      const TimingStats os = summarizeTimingsUs(optUs);
      const double speedup = os.medianUs > 0.0 ? bs.medianUs / os.medianUs : 0.0;
      std::printf("BENCH warm_find_npc_spatial_1k N=%zu rounds=%zu base_p50_us=%.2f base_p95_us=%.2f "
                  "opt_p50_us=%.2f opt_p95_us=%.2f speedup=%.2fx\n",
                  kN, kRounds, bs.medianUs, bs.p95Us, os.medianUs, os.p95Us, speedup);
    }

    // Warm findItemByInstance: linear itemArr scan vs ItemInstanceIndex::find.
    {
      std::vector<double> baseUs, optUs;
      baseUs.reserve(kRounds);
      optUs.reserve(kRounds);
      auto runBase = [&]() -> double {
        const auto t0 = Clock::now();
        uintptr_t acc = 0;
        for(size_t cls : itemQueries)
          acc ^= reinterpret_cast<uintptr_t>(WorldItmIdContract::baselineFindItemByInstance(bWobj, cls, 0));
        const auto t1 = Clock::now();
        sinkAcc ^= acc;
        return std::chrono::duration<double, std::micro>(t1 - t0).count();
        };
      auto runOpt = [&]() -> double {
        const auto t0 = Clock::now();
        uintptr_t acc = 0;
        for(size_t cls : itemQueries)
          acc ^= reinterpret_cast<uintptr_t>(bWobj.findItemByInstance(cls, 0));
        const auto t1 = Clock::now();
        sinkAcc ^= acc;
        return std::chrono::duration<double, std::micro>(t1 - t0).count();
        };
      for(size_t r = 0; r < kWarmup + kRounds; ++r) {
        double b = 0.0, o = 0.0;
        if((r & 1u) == 0u) { b = runBase(); o = runOpt(); }
        else               { o = runOpt();  b = runBase(); }
        if(r >= kWarmup) { baseUs.push_back(b); optUs.push_back(o); }
        }
      const TimingStats bs = summarizeTimingsUs(baseUs);
      const TimingStats os = summarizeTimingsUs(optUs);
      const double speedup = os.medianUs > 0.0 ? bs.medianUs / os.medianUs : 0.0;
      std::printf("BENCH warm_find_item_1k N=%zu rounds=%zu base_p50_us=%.2f base_p95_us=%.2f "
                  "opt_p50_us=%.2f opt_p95_us=%.2f speedup=%.2fx\n",
                  kN, kRounds, bs.medianUs, bs.p95Us, os.medianUs, os.p95Us, speedup);
    }

    // Equal-work invokeRefreshAtInsert over 1,000 NPCs with known missing hero ID (hero absent, warm NpcSpatialTable baseline).
    {
      auto takenHero = WorldItmIdContract::takeNpc(bWobj, bHero);
      CHECK(takenHero.get() == bHero);
      WorldItmIdContract::refreshSocietyDispatch(bWobj);
      CHECK(!WorldItmIdContract::npcDispatchDirty(bWobj));
      CHECK(modRules->findSymbolIndex("PC_HERO") != size_t(-1));
      CHECK(bWobj.findNpcByInstance(modRules->findSymbolIndex("PC_HERO"), 0) == nullptr);

      const auto& npcs = WorldItmIdContract::npcArr(bWobj);
      std::vector<double> baseUs, optUs;
      baseUs.reserve(kRounds);
      optUs.reserve(kRounds);
      auto runBase = [&]() -> double {
        const auto t0 = Clock::now();
        uintptr_t acc = 0;
        for(const auto& ptr : npcs)
          acc ^= reinterpret_cast<uintptr_t>(
              WorldItmIdContract::baselineInvokeRefreshAtInsert(*modRules, bWobj, *ptr, "PC_HERO"));
        const auto t1 = Clock::now();
        sinkAcc ^= acc;
        return std::chrono::duration<double, std::micro>(t1 - t0).count();
        };
      auto runOpt = [&]() -> double {
        const auto t0 = Clock::now();
        for(const auto& ptr : npcs)
          modRules->invokeRefreshAtInsert(*ptr);
        const auto t1 = Clock::now();
        return std::chrono::duration<double, std::micro>(t1 - t0).count();
        };
      for(size_t r = 0; r < kWarmup + kRounds; ++r) {
        double b = 0.0, o = 0.0;
        if((r & 1u) == 0u) { b = runBase(); o = runOpt(); }
        else               { o = runOpt();  b = runBase(); }
        if(r >= kWarmup) { baseUs.push_back(b); optUs.push_back(o); }
        }
      const TimingStats bs = summarizeTimingsUs(baseUs);
      const TimingStats os = summarizeTimingsUs(optUs);
      const double speedup = os.medianUs > 0.0 ? bs.medianUs / os.medianUs : 0.0;
      std::printf("BENCH refresh_at_insert_equal_work_1k N=%zu rounds=%zu base_p50_us=%.2f base_p95_us=%.2f "
                  "opt_p50_us=%.2f opt_p95_us=%.2f speedup=%.2fx\n",
                  npcs.size(), kRounds, bs.medianUs, bs.p95Us, os.medianUs, os.p95Us, speedup);
      bWorld->insertPlayer(std::move(takenHero), "START");
    }

    volatile uintptr_t sink = sinkAcc;
    (void)sink;
    std::fflush(stdout);
  }
  }

} // namespace

int main() {
  const fs::path repoRoot(MODKIT_REPO_ROOT);

  try {
    const TempDirGuard tmpGuard = TempDirGuard::create();
    prepareStandalonePackage(repoRoot, tmpGuard.path);

    const std::string gameArg = tmpGuard.path.string();
    const std::string coreArg = (repoRoot / "assets" / "engine-core").string();
    const char*       argv[]  = {
      "gothic-world-itmid-contract",
      "--game", gameArg.c_str(),
      "--engine-core", coreArg.c_str(),
      "-nomenu",
      "-nointro",
      };

    CommandLine cmd(int(sizeof(argv) / sizeof(argv[0])), argv);
    CHECK(cmd.isStandaloneGame());
    CHECK(cmd.rootPath().empty());

    Resources resources;
    Gothic    gothic;
    gothic.setupGlobalScripts();
    CHECK(gothic.isStandaloneGame());

    testItmIdAndSaveIndex(gothic);
    testHasItemsAndInteractivesByTag(gothic);
    testUnenabledNonPlacedTracking(gothic);
    testInstanceIndexParityZeroAllocAndBench(gothic);
    runPairedBenchmarks(gothic);
    }
  catch(const std::exception& e) {
    std::fprintf(stderr, "UNCAUGHT EXCEPTION: %s\n", e.what());
    ++failCount;
    }

  if(failCount != 0) {
    std::fprintf(stderr, "gothic-world-itmid-contract: %d failure(s)\n", failCount);
    return 1;
    }
  std::printf("gothic-world-itmid-contract: ALL PASSED\n");
  return 0;
  }
