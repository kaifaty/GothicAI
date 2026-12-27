// Headless contract test and paired 1k/10k CI before/after benchmark for
// WorldObjects::takeItem() slot-indexed itemArr lookup (zero Gothic II files, zero GPU/window).

#include "commandline.h"
#include "game/gamerules.h"
#include "game/gamesession.h"
#include "game/savegameheader.h"
#include "game/serialize.h"
#include "graphics/bounds.h"
#include "graphics/mesh/animation.h"
#include "graphics/mesh/skeleton.h"
#include "gothic.h"
#include "resources.h"
#include "physics/dynamicworld.h"
#include "world/objects/item.h"
#include "world/objects/itemtorchburning.h"
#include "world/objects/npc.h"
#include "world/world.h"
#include "world/worldobjects.h"
#include "worldchunks.h"

#include <Tempest/MemReader>
#include <Tempest/MemWriter>
#include <Tempest/Pixmap>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

struct WorldTakeItemContract final {
  using PlacedItem = WorldObjects::PlacedItem;

  static WorldObjects& wobj(World& w) noexcept { return w.wobj(); }
  static const WorldObjects& wobj(const World& w) noexcept { return w.wobj(); }

  static std::vector<std::unique_ptr<Item>>& itemArr(WorldObjects& wo) noexcept {
    return wo.itemArr;
    }
  static const std::vector<std::unique_ptr<Item>>& itemArr(const WorldObjects& wo) noexcept {
    return wo.itemArr;
    }

  static std::vector<PlacedItem>& placedItems(WorldObjects& wo) noexcept {
    return wo.placedItems;
    }
  static const std::vector<PlacedItem>& placedItems(const WorldObjects& wo) noexcept {
    return wo.placedItems;
    }

  static uint32_t itemArrIdx(const Item& it) noexcept { return it.itemArrIdx; }
  static bool inWorldItems(const Item& it) noexcept { return it.inWorldItems; }
  static bool inUnenabledNonPlaced(const Item& it) noexcept { return it.unenabledSlot != uint32_t(-1); }
  static uint32_t placedZenId(const Item& it) noexcept { return it.placedZenId; }
  static bool placedAllowed(const Item& it) noexcept { return it.placedAllowed; }

  static GameRules* swapGameRules(World& w, GameRules* next) noexcept {
    GameRules* prev = w.gameRules;
    w.gameRules     = next;
    return prev;
    }

  static void restoreItem(WorldObjects& wo, std::unique_ptr<Item> taken, modkit::EntityId savedEntId) {
    Item* ptr = taken.get();
    if(ptr == nullptr)
      return;
    wo.itemArr.emplace_back(std::move(taken));
    ptr->itemArrIdx   = uint32_t(wo.itemArr.size() - 1);
    ptr->inWorldItems = true;
    wo.items.add(ptr);
    if(!ptr->isPlacedItem() && !ptr->isDynamic())
      wo.trackUnenabledNonPlacedItem(*ptr);
    if(savedEntId.valid()) {
      ptr->setEntityId(savedEntId);
      wo.registerItemEntity(*ptr);
      }
    }

  static void restoreItemAtSlot(WorldObjects& wo,
                                std::unique_ptr<Item> taken,
                                size_t targetSlot,
                                modkit::EntityId savedEntId,
                                size_t placedSlotToRelink,
                                uint32_t savedPlacedZenId,
                                bool savedPlacedAllowed) {
    Item* ptr = taken.get();
    if(ptr == nullptr)
      return;
    if(placedSlotToRelink != size_t(-1)) {
      ptr->placedZenId        = savedPlacedZenId;
      ptr->placedAllowed      = savedPlacedAllowed;
      ptr->placedItemIdx      = uint32_t(placedSlotToRelink);
      wo.placedItems[placedSlotToRelink].item = ptr;
      wo.placedItemCellsDirty = false;
      }
    wo.itemArr.emplace_back(std::move(taken));
    const size_t backSlot = wo.itemArr.size() - 1;
    if(targetSlot < backSlot) {
      std::swap(wo.itemArr[targetSlot], wo.itemArr[backSlot]);
      wo.itemArr[backSlot]->itemArrIdx = uint32_t(backSlot);
      }
    wo.itemArr[targetSlot]->itemArrIdx = uint32_t(targetSlot);
    ptr->inWorldItems                  = true;
    wo.items.add(ptr);
    if(!ptr->isPlacedItem() && !ptr->isDynamic())
      wo.trackUnenabledNonPlacedItem(*ptr);
    if(savedEntId.valid()) {
      ptr->setEntityId(savedEntId);
      wo.registerItemEntity(*ptr);
      }
    }

#if defined(__GNUC__) || defined(__clang__)
  [[gnu::noinline]]
#endif
  static Item* baselineLookupItem(const WorldObjects& wo, const Item& it, size_t& visited) {
    size_t v = 0;
    for(const auto& i : wo.itemArr) {
      ++v;
      if(i.get() == &it) {
        visited = v;
        return i.get();
        }
      }
    visited = v;
    return nullptr;
    }

#if defined(__GNUC__) || defined(__clang__)
  [[gnu::noinline]]
#endif
  static Item* indexedLookupItem(const WorldObjects& wo, const Item& it, size_t& visited) {
    visited = 1;
    const uint32_t idx = it.itemArrIdx;
    if(idx == uint32_t(-1) || size_t(idx) >= wo.itemArr.size() || wo.itemArr[idx].get() != &it)
      return nullptr;
    return wo.itemArr[idx].get();
    }

#if defined(__GNUC__) || defined(__clang__)
  [[gnu::noinline]]
#endif
  static std::unique_ptr<Item> baselineTakeItem(WorldObjects& wo, Item& it, size_t& visited) {
    size_t v = 0;
    for(auto& i : wo.itemArr) {
      ++v;
      if(i.get() == &it) {
        visited = v;
        auto ret = std::move(i);
        const size_t slot    = size_t(&i - wo.itemArr.data());
        const size_t lastIdx = wo.itemArr.size() - 1;
        if(slot != lastIdx) {
          i = std::move(wo.itemArr[lastIdx]);
          i->itemArrIdx = uint32_t(slot);
          }
        wo.itemArr.pop_back();
        ret->itemArrIdx = uint32_t(-1);
        wo.items.del(ret.get());
        ret->inWorldItems = false;
        wo.untrackUnenabledNonPlacedItem(*ret);
        wo.unregisterItemEntity(*ret);
        ret->setEntityId({});
        ret->setPhysicsDisable();
        if(ret->isPlacedItem()) {
          for(auto& source : wo.placedItems) {
            if(source.item == ret.get()) {
              source.item = nullptr;
              break;
              }
            }
          ret->placedZenId        = uint32_t(-1);
          ret->placedAllowed      = true;
          wo.placedItemCellsDirty = true;
          }
        wo.onItemRemoved(*ret);
        return ret;
        }
      }
    visited = v;
    return nullptr;
    }

  static void allowPlaced(WorldObjects& wo, Item& it, bool allowed) {
    wo.placedItems[it.placedItemIdx].validation.enabled = allowed;
    it.placedAllowed = allowed;
    }

  // Item meshes need a device; a plain box is enough for the bookkeeping of a body.
  static void giveBody(World& w, Item& it, bool sleeping) {
    Bounds box;
    box.assign(std::pair(Tempest::Vec3(-10.f,-10.f,-10.f), Tempest::Vec3(10.f,10.f,10.f)));
    it.physic = w.physic()->addDynamicObj(it.transform(), box, asset::MaterialGroup::WOOD);
    it.physic.setItem(&it);
    it.physic.restorePhysics(it.transform(), sleeping);
    w.onPlacedItemPhysicsEnabled(it);
    }

  static void tickPlaced(WorldObjects& wo) { wo.tickPlacedItems(); }
  static void invalidateCells(WorldObjects& wo) { wo.placedItemCellsDirty = true; }
  static size_t dynamicCount(const WorldObjects& wo) { return wo.placedDynamicItems.size(); }
  static bool wakeCandidate(const WorldObjects& wo, const Item& it) {
    return std::any_of(wo.placedWakeScratch.begin(), wo.placedWakeScratch.end(),
                       [&](const auto& e) { return e.second == &it; });
    }

  // A full rebuild drops every cell, this one included.
  static constexpr int64_t kSentinelCell = std::numeric_limits<int64_t>::min();
  static void plantSentinel(WorldObjects& wo) { wo.placedItemCells[kSentinelCell]; }
  static bool rebuilt(const WorldObjects& wo) { return !wo.placedItemCells.contains(kSentinelCell); }

  // The cells and the dynamic list as a scan of placedItems would give them.
  static bool placedIndexesMatch(const WorldObjects& wo) {
    size_t inCells = 0, linked = 0, dynamics = 0;
    for(auto& [key, cell] : wo.placedItemCells)
      inCells += cell.size();
    for(size_t i = 0; i < wo.placedItems.size(); ++i) {
      const auto& src = wo.placedItems[i];
      if(src.item == nullptr) {
        if(src.cellSlot != uint32_t(-1) || src.dynamicSlot != uint32_t(-1))
          return false;
        continue;
        }
      if(src.item->placedItemIdx != i)
        return false;
      if(src.item->inPlacedDynamic != (src.dynamicSlot != uint32_t(-1)))
        return false;
      if(src.dynamicSlot != uint32_t(-1)) {
        ++dynamics;
        if(src.dynamicSlot >= wo.placedDynamicItems.size() || wo.placedDynamicItems[src.dynamicSlot] != src.item)
          return false;
        }
      if(!src.validation.enabled) {
        if(src.cellSlot != uint32_t(-1))
          return false;
        continue;
        }
      ++linked;
      const auto cell = wo.placedItemCells.find(src.cellKey);
      if(cell == wo.placedItemCells.end() || src.cellSlot >= cell->second.size())
        return false;
      const auto& entry = cell->second[src.cellSlot];
      if(entry.item != src.item || entry.order != i)
        return false;
      if(src.item->isDynamic())
        continue; // its entry is refreshed when the body goes away
      const auto    pos = src.item->position();
      const int32_t cx  = int32_t(std::floor(pos.x / 2200.f));
      const int32_t cz  = int32_t(std::floor(pos.z / 2200.f));
      if((entry.pos - pos).quadLength() > 0.f || src.cellKey != ((int64_t(cx) << 32) | uint32_t(cz)))
        return false;
      }
    return inCells == linked && dynamics == wo.placedDynamicItems.size();
    }

  static void touchItemArrIdx(WorldObjects& wo) noexcept {
    const size_t n = wo.itemArr.size();
    for(size_t i = 0; i < n; ++i)
      wo.itemArr[i]->itemArrIdx = uint32_t(i);
    }
  };

namespace {

using Clock = std::chrono::steady_clock;

// Pre-itemArrIdx fields and padding outside the platform-specific base and lazy visual pointer.
constexpr size_t kBaselineItemSize = sizeof(PlacedObject) + sizeof(std::unique_ptr<ObjVisual>) + 96;

static_assert(sizeof(Item) > sizeof(PlacedObject), "Item must extend PlacedObject");
static_assert(sizeof(ItemTorchBurning) == sizeof(Item) + sizeof(ObjVisual),
              "ItemTorchBurning adds exactly one ObjVisual");
#if defined(__x86_64__) && defined(__LP64__)
static_assert(sizeof(PlacedObject) == 200, "Unexpected PlacedObject size on x86_64 LP64");
static_assert(sizeof(ObjVisual) == 336, "Unexpected ObjVisual size on x86_64 LP64");
static_assert(sizeof(Item) == kBaselineItemSize + 8, "Item layout grew beyond expected +8 bytes for itemArrIdx");
static_assert(sizeof(ItemTorchBurning) == 648, "Unexpected ItemTorchBurning size on x86_64 LP64");
#endif

volatile uintptr_t benchPtrSink = 0;
volatile uint32_t  benchU32Sink = 0;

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
  ~TempDirGuard() {
    std::error_code ec;
    fs::remove_all(path, ec);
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
  std::error_code ec;
  fs::remove_all(outDir, ec);
  fs::create_directories(outDir);
  fs::copy(repoRoot / "mods" / "examples" / "empty_game", outDir,
           fs::copy_options::recursive | fs::copy_options::overwrite_existing);

  // Add a synthetic torch item in the temp copy so SpyGameRules can alias
  // "ItLsTorchburning" to exercise ItemTorchBurning paths headlessly.
  {
    std::ofstream itemsOut(outDir / "data" / "items.json", std::ios::binary | std::ios::trunc);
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
    },
    {
      "id": "empty_game:torch_burning",
      "name": "Burning Torch",
      "description": "Synthetic torch item for headless ItemTorchBurning contract checks.",
      "category": "misc",
      "value": 5,
      "stackable": false
    }
  ]
}
)";
    if(!itemsOut.good())
      throw std::runtime_error("Failed to write synthetic items.json");
  }

  const fs::path worldDir = outDir / "content" / "worlds" / "meadow";
  const auto     mesh     = buildMeadowMesh();
  const auto     manifest = writeWorldChunks(mesh, WorldChunkSource{"MEADOW.ZEN", 0, 0}, worldDir, 6400);
  if(manifest.chunks.empty())
    throw std::runtime_error("writeWorldChunks produced zero chunks");
  }

Item* placeItem(World& world,uint32_t handle,std::string_view instance,float x,float y,float z) {
  WorldEntities::SceneEntry row;
  row.role=WorldEntities::Role::Pickup;
  row.handle=handle;
  row.placement=WorldEntities::Key::placed(world.name(),"fixture",std::to_string(handle));
  row.position=asset::Vec3{x,y,z};
  return world.addItem(row,WorldEntities::Pickup{std::string(instance)});
  }

class SpyGameRules final : public GameRules {
  public:
    explicit SpyGameRules(GameRules& innerRules, bool aliasTorchFlag = false)
      : inner(innerRules), aliasTorch(aliasTorchFlag) {}

    size_t                             removedCalls = 0;
    const Item*                        lastRemoved  = nullptr;
    std::function<void(const Item&)>   onRemovedHook;

    size_t findSymbolIndex(std::string_view name) override {
      if(aliasTorch && name == "ItLsTorchburning")
        return inner.findSymbolIndex("empty_game:torch_burning");
      return inner.findSymbolIndex(name);
      }
    std::optional<size_t> findNpcInstance(std::string_view name) override { return inner.findNpcInstance(name); }
    std::optional<size_t> findItemInstance(std::string_view name) override { return inner.findItemInstance(name); }
    std::string_view symbolName(size_t id) override { return inner.symbolName(id); }
    ScriptFn findFunction(std::string_view name) override { return inner.findFunction(name); }
    int32_t intSymbol(std::string_view name, int32_t fallback) override { return inner.intSymbol(name, fallback); }
    std::optional<int32_t> intConstant(std::string_view name) const override { return inner.intConstant(name); }
    std::string_view stringSymbol(std::string_view name) override { return inner.stringSymbol(name); }
    const OwnSymbols* ownSymbols() const override { return inner.ownSymbols(); }
    Npc* directorNpc(std::string_view name) override { return inner.directorNpc(name); }
    std::string_view menuMain() const override { return inner.menuMain(); }
    bool isNpcInstance(size_t id) override { return inner.isNpcInstance(id); }
    std::shared_ptr<NpcRecord> npcRecord(size_t id) override { return inner.npcRecord(id); }
    size_t goldItemId() const override { return inner.goldItemId(); }
    std::string_view currencyName() const override { return inner.currencyName(); }
    uint32_t lockPickId() const override { return inner.lockPickId(); }

    std::shared_ptr<NpcRecord> createNpc(Npc& owner, size_t instance, std::string_view waypoint, uint32_t& kind) override {
      return inner.createNpc(owner, instance, waypoint, kind);
      }
    uint32_t initializeInstanceNpc(Npc& npc, size_t instance) override {
      return inner.initializeInstanceNpc(npc, instance);
      }
    std::shared_ptr<NpcRecord> loadNpc(Serialize& fin, Npc* owner, uint32_t& kind) override {
      return inner.loadNpc(fin, owner, kind);
      }
    std::shared_ptr<NpcRecord> cloneNpc(const NpcRecord& src, Npc& owner, uint32_t kind) override {
      return inner.cloneNpc(src, owner, kind);
      }
    const NpcRecord* lastLoadedNpcScratch() const override {
      return inner.lastLoadedNpcScratch();
      }
    void bindNpc(const std::shared_ptr<NpcRecord>& npc) override { inner.bindNpc(npc); }
    std::shared_ptr<NpcRecord> copyNpc(const std::shared_ptr<NpcRecord>& npc) override { return inner.copyNpc(npc); }
    void restoreNpc(const std::shared_ptr<NpcRecord>& dst, const std::shared_ptr<NpcRecord>& src, Npc& owner) override {
      inner.restoreNpc(dst, src, owner);
      }
    void detachNpc(const std::shared_ptr<NpcRecord>& npc, Npc& owner) override { inner.detachNpc(npc, owner); }
    Npc* findNpc(NpcRecord* npc) override { return inner.findNpc(npc); }
    std::shared_ptr<ItemRecord> createItem(Item& owner, size_t instance, uint32_t& kind) override {
      return inner.createItem(owner, instance, kind);
      }
    std::shared_ptr<ItemRecord> createItem(size_t instance) override { return inner.createItem(instance); }
    std::shared_ptr<ItemRecord> loadItem(Serialize& fin, Item& owner, uint32_t& kind) override {
      return inner.loadItem(fin, owner, kind);
      }
    std::shared_ptr<ItemRecord> cloneItem(const ItemRecord& src, Item& owner, uint32_t kind) override {
      return inner.cloneItem(src, owner, kind);
      }
    void attachItem(const std::shared_ptr<ItemRecord>& item, Item& owner) override { inner.attachItem(item, owner); }
    void setInstanceNPC(std::string_view name, Npc& npc) override { inner.setInstanceNPC(name, npc); }
    void setInstanceItem(Npc& holder, size_t itemId) override { inner.setInstanceItem(holder, itemId); }

    const AiState& aiState(ScriptFn id) override { return inner.aiState(id); }
    void invokeState(const std::shared_ptr<NpcRecord>& npc, const std::shared_ptr<NpcRecord>& other, const char* name) override {
      inner.invokeState(npc, other, name);
      }
    int invokeState(Npc* npc, Npc* other, Npc* victim, ScriptFn fn) override {
      return inner.invokeState(npc, other, victim, fn);
      }
    const ActivityEvents::Record* eventActivity(ScriptFn init) override { return inner.eventActivity(init); }
    void runActivityGesture(Npc& npc, const ActivityEvents::Record& activity) override {
      inner.runActivityGesture(npc, activity);
      }
    bool routineTimerDue(const Npc& npc, ScriptFn loop) const override { return inner.routineTimerDue(npc, loop); }
    std::optional<gtime> monsterRoutineWindowEnd(const Npc& npc, ScriptFn loop, gtime now) const override {
      return inner.monsterRoutineWindowEnd(npc, loop, now);
      }
    bool exchangeNpcRoutine(Npc& npc, std::string_view routineName) override {
      return inner.exchangeNpcRoutine(npc, routineName);
      }
    void invokeItem(Npc* npc, ScriptFn fn) override { inner.invokeItem(npc, fn); }
    void onUseItem(Npc& npc, Item& item) override { inner.onUseItem(npc, item); }
    void onEquipItem(Npc& npc, Item& item, bool equip) override { inner.onEquipItem(npc, item, equip); }
    int invokeCond(Npc& npc, std::string_view func) override { return inner.invokeCond(npc, func); }
    void invokePickLock(Npc& npc, int success, int brokenOpen) override { inner.invokePickLock(npc, success, brokenOpen); }
    void invokeRefreshAtInsert(Npc& npc) override { inner.invokeRefreshAtInsert(npc); }
    void invokeWorldTrigger(std::string_view fn) override { inner.invokeWorldTrigger(fn); }
    void useInteractive(const std::shared_ptr<NpcRecord>& npc, std::string_view func) override {
      inner.useInteractive(npc, func);
      }
    AiStateTraits aiStateTraits(ScriptFn init) const override { return inner.aiStateTraits(init); }
    ScriptFn playerPercAssessMagic() override { return inner.playerPercAssessMagic(); }
    const PerDist& percRanges() const override { return inner.percRanges(); }
    bool usesNativeQuietSound(ScriptFn fn) const override { return inner.usesNativeQuietSound(fn); }

    const GuildTraits& guildTraits() const override { return inner.guildTraits(); }
    const GuildRecord& guildVal() const override { return inner.guildVal(); }
    Attitude personAttitude(const Npc& a, const Npc& b) const override { return inner.personAttitude(a, b); }
    Attitude guildAttitude(const Npc& a, const Npc& b) const override { return inner.guildAttitude(a, b); }
    bool isFriendlyFire(const Npc& src, const Npc& dst) const override { return inner.isFriendlyFire(src, dst); }
    bool isGuildWolf(uint32_t guild) const override { return inner.isGuildWolf(guild); }
    bool isHumanGuild(uint32_t guild) const override { return inner.isHumanGuild(guild); }
    bool isBanditGuild(uint32_t guild) const override { return inner.isBanditGuild(guild); }
    std::string_view guildName(uint32_t guild) const override { return inner.guildName(guild); }

    DamageValue damageValue(Npc& src, Npc& other, const Bullet* bullet, bool isSpell, const Damage& spellDamage, CollideMask mask, int critRoll = -1) override {
      return inner.damageValue(src, other, bullet, isSpell, spellDamage, mask, critRoll);
      }
    DamageValue damageValueWithSpell(Npc& src, Npc& other, const Bullet* bullet, bool isSpell, const Damage& spellDamage, CollideMask mask, int critRoll, int32_t spellId) override {
      return inner.damageValueWithSpell(src, other, bullet, isSpell, spellDamage, mask, critRoll, spellId);
      }
    float meleeMultiplier(float speedCmS, float typicalCmS, float bladeFraction, float surfaceAngleDeg, size_t targetIndex) override {
      return inner.meleeMultiplier(speedCmS, typicalCmS, bladeFraction, surfaceAngleDeg, targetIndex);
      }
    DamageValue damageFall(Npc& npc, float speed) override { return inner.damageFall(npc, speed); }
    int32_t vanillaChance(int32_t hitChance, float distance) override { return inner.vanillaChance(hitChance, distance); }
    Damage rangeDamageValue(Npc& npc) override { return inner.rangeDamageValue(npc); }
    int32_t damageTypeMask(Npc& npc) override { return inner.damageTypeMask(npc); }
    const FightTactic& fightAi(size_t tactic) override { return inner.fightAi(tactic); }
    float attackFinishDistance() override { return inner.attackFinishDistance(); }

    const SpellRecord& spellDesc(int32_t spellId) override { return inner.spellDesc(spellId); }
    const VisualFx* spellVfx(int32_t spellId) override { return inner.spellVfx(spellId); }
    PhysicalSpell physicalSpell(int32_t spellId) const override { return inner.physicalSpell(spellId); }
    std::string_view spellTag(int32_t spellId) const override { return inner.spellTag(spellId); }
    int32_t directRuneManaCost(int32_t spellId) override { return inner.directRuneManaCost(spellId); }
    int invokeMana(Npc& npc, Npc* target, int mana) override { return inner.invokeMana(npc, target, mana); }
    int invokeManaRelease(Npc& npc, Npc* target, int mana) override { return inner.invokeManaRelease(npc, target, mana); }
    void invokeSpell(Npc& npc, Npc* target, Item& item) override { inner.invokeSpell(npc, target, item); }
    CollideMask canNpcCollideWithSpell(Npc& npc, Npc* shooter, int32_t spellId) override {
      return inner.canNpcCollideWithSpell(npc, shooter, spellId);
      }
    std::string_view spellCastAnim(Npc& npc, Item& item) override { return inner.spellCastAnim(npc, item); }
    int whirlwindDuration() override { return inner.whirlwindDuration(); }

    AiOuputPipe* openAiOuput() override { return inner.openAiOuput(); }
    AiOuputPipe* openDlgOuput(Npc& player, Npc& npc) override { return inner.openDlgOuput(player, npc); }
    std::vector<DlgChoice> dialogChoices(std::shared_ptr<NpcRecord> self, std::shared_ptr<NpcRecord> npc, const std::vector<uint32_t>& except, bool includeImp) override {
      return inner.dialogChoices(std::move(self), std::move(npc), except, includeImp);
      }
    void skipImportantInfos(Npc& npc, Npc& player) override { inner.skipImportantInfos(npc, player); }
    std::string_view messageFromSvm(std::string_view id, int voice) const override { return inner.messageFromSvm(id, voice); }
    std::string_view messageByName(std::string_view id) const override { return inner.messageByName(id); }
    uint32_t messageTime(std::string_view id) const override { return inner.messageTime(id); }
    std::string resolveOutputAudioCue(std::string_view id) const override { return inner.resolveOutputAudioCue(id); }
    void printCannotUseError(Npc& npc, int32_t attribute, int32_t value) override { inner.printCannotUseError(npc, attribute, value); }
    void printCannotCastError(Npc& npc, int32_t playerMagic, int32_t itemMagic) override { inner.printCannotCastError(npc, playerMagic, itemMagic); }
    void printCannotBuyError(Npc& npc) override { inner.printCannotBuyError(npc); }
    void printMobMissingItem(Npc& npc) override { inner.printMobMissingItem(npc); }
    void printMobAnotherIsUsing(Npc& npc) override { inner.printMobAnotherIsUsing(npc); }
    void printMobMissingKey(Npc& npc) override { inner.printMobMissingKey(npc); }
    void printMobMissingKeyOrLockpick(Npc& npc) override { inner.printMobMissingKeyOrLockpick(npc); }
    void printMobMissingLockpick(Npc& npc) override { inner.printMobMissingLockpick(npc); }
    void printMobTooFar(Npc& npc) override { inner.printMobTooFar(npc); }
    void printNothingToGet() override { inner.printNothingToGet(); }

    uint32_t rand(uint32_t max, const Npc* actor = nullptr) override { return inner.rand(max, actor); }
    std::string randomState(const Npc* actor) const override { return inner.randomState(actor); }
    void setSeed(uint32_t seed) override { inner.setSeed(seed); }
    void isolateRandom(const Npc& actor, uint32_t seed, uint32_t stream) override { inner.isolateRandom(actor, seed, stream); }
    void clearIsolatedRandom() override { inner.clearIsolatedRandom(); }
    void releaseIsolatedRandom(const Npc* actor) override { inner.releaseIsolatedRandom(actor); }

    const FocusRecord& focusNorm() const override { return inner.focusNorm(); }
    const FocusRecord& focusMelee() const override { return inner.focusMelee(); }
    const FocusRecord& focusRange() const override { return inner.focusRange(); }
    const FocusRecord& focusMage() const override { return inner.focusMage(); }

    void tick(uint64_t dt) override { inner.tick(dt); }
    int npcDamDiveTime() override { return inner.npcDamDiveTime(); }
    float tradeValueMultiplier() const override { return inner.tradeValueMultiplier(); }
    float tradeBuyMultiplier() const override { return inner.tradeBuyMultiplier(); }
    BodyState schemeToBodystate(std::string_view scheme) override { return inner.schemeToBodystate(scheme); }
    int playerHotKeyScreenMap(Npc& player) override { return inner.playerHotKeyScreenMap(player); }
    void playerHotLamePotion(Npc& player) override { inner.playerHotLamePotion(player); }
    void playerHotLameHeal(Npc& player) override { inner.playerHotLameHeal(player); }

    void onWldItemRemoved(const Item& item) override {
      ++removedCalls;
      lastRemoved = &item;
      if(onRemovedHook)
        onRemovedHook(item);
      inner.onWldItemRemoved(item);
      }

    void fixNpcPosition(Npc& npc, float angle, float distanceBias) override {
      inner.fixNpcPosition(npc, angle, distanceBias);
      }
    void startupFloorForget(Npc& npc) override { inner.startupFloorForget(npc); }
    void startupFloorBeforeResetMove(Npc& npc, const Tempest::Vec3& destination) override {
      inner.startupFloorBeforeResetMove(npc, destination);
      }
    void startupFloorBeforeKeep(Npc& npc) override { inner.startupFloorBeforeKeep(npc); }
    std::array<int32_t, 3> storyNpcTypes() override { return inner.storyNpcTypes(); }
    size_t scriptStatePayloadSize() const override { return inner.scriptStatePayloadSize(); }
    IStoryScriptHost* storyHost() override { return inner.storyHost(); }
    const IStoryScriptHost* storyHost() const override { return inner.storyHost(); }
    const QuestLog* rulesQuestLog() const override { return inner.rulesQuestLog(); }
    void syncModQuest(const modkit::QuestRuntimeState& quest, std::string_view newEntry) override {
      inner.syncModQuest(quest, newEntry);
      }
    int32_t storyChapterValue() const override { return inner.storyChapterValue(); }
    bool hasKnownDialog(std::string_view dialogId) const override { return inner.hasKnownDialog(dialogId); }
    bool openModDocument(Npc& actor, const modkit::DocumentOpenSpec& spec) override {
      return inner.openModDocument(actor, spec);
      }

  private:
    GameRules& inner;
    bool       aliasTorch = false;
  };

struct SpyRulesGuard final {
  World&       world;
  SpyGameRules spy;
  GameRules*   prev = nullptr;

  explicit SpyRulesGuard(World& w, bool aliasTorch = false)
    : world(w), spy(w.rules(), aliasTorch) {
    prev = WorldTakeItemContract::swapGameRules(world, &spy);
    }
  ~SpyRulesGuard() {
    WorldTakeItemContract::swapGameRules(world, prev);
    }
  SpyRulesGuard(const SpyRulesGuard&)            = delete;
  SpyRulesGuard& operator=(const SpyRulesGuard&) = delete;
  };

struct SyntheticItemRig final {
  std::unique_ptr<Animation> anim;
  std::unique_ptr<Skeleton>  skel;

  SyntheticItemRig() {
    asset::ModelScript script{};
    auto addClip = [&](const char* clipName) {
      asset::MdsAnimation ani{};
      ani.name        = clipName;
      ani.layer       = 1;
      ani.first_frame = 0;
      ani.last_frame  = 3;
      ani.fps         = 25.f;
      ani.direction   = asset::AnimationDirection::FORWARD;
      if(std::string_view(clipName) == "S_RUN")
        ani.next = clipName;
      script.animations.push_back(ani);
      };
    addClip("S_RUN");
    addClip("S_IGET");
    addClip("S_IDROP");

    std::vector<asset::ModelAnimation> preloaded;
    for(const char* clipName : {"S_RUN", "S_IGET", "S_IDROP"}) {
      asset::ModelAnimation m{};
      m.name         = clipName;
      m.layer        = 1;
      m.fps          = 25.f;
      m.frame_count  = 4;
      m.node_count   = 2;
      m.node_indices = {0, 1};
      m.samples.resize(8);
      for(auto& s : m.samples)
        s.rotation = asset::Quat{1.f, 0.f, 0.f, 0.f};
      preloaded.push_back(std::move(m));
      }

    anim = std::make_unique<Animation>(script, "SYNTH_TAKE_ITEM", true, preloaded);

    asset::ModelHierarchy hier{};
    auto makeNode = [](int16_t parent, const char* name) {
      asset::ModelHierarchyNode node{};
      node.parent_index        = parent;
      node.name                = name;
      node.transform.columns[0] = {1.f, 0.f, 0.f, 0.f};
      node.transform.columns[1] = {0.f, 1.f, 0.f, 0.f};
      node.transform.columns[2] = {0.f, 0.f, 1.f, 0.f};
      node.transform.columns[3] = {0.f, 0.f, 0.f, 1.f};
      return node;
      };
    hier.nodes.push_back(makeNode(int16_t(-1), "BIP01"));
    hier.nodes.push_back(makeNode(int16_t(0), "ZS_RIGHTHAND"));
    hier.bbox.min       = {-30.f, 0.f, -30.f};
    hier.bbox.max       = {30.f, 180.f, 30.f};
    hier.collision_bbox = hier.bbox;
    skel = std::make_unique<Skeleton>(hier, anim.get(), "SYNTH_TAKE_ITEM.MDS");
    }
  };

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
  const size_t n = samplesUs.size();
  stats.medianUs = (n % 2 == 1) ? samplesUs[n / 2] : 0.5 * (samplesUs[n / 2 - 1] + samplesUs[n / 2]);
  const size_t p95Idx = std::min((n * 95) / 100, n - 1);
  stats.p95Us         = samplesUs[p95Idx];
  return stats;
  }

size_t resolveSymbol(World& world, std::string_view name) {
  const size_t sym = world.rules().findSymbolIndex(name);
  CHECK(sym != size_t(-1));
  return sym;
  }

void assertItemArrBijection(const WorldObjects& wo) {
  const auto& arr = WorldTakeItemContract::itemArr(wo);
  for(size_t i = 0; i < arr.size(); ++i) {
    CHECK(arr[i] != nullptr);
    if(arr[i] == nullptr)
      continue;
    CHECK(WorldTakeItemContract::itemArrIdx(*arr[i]) == uint32_t(i));
    CHECK(WorldTakeItemContract::inWorldItems(*arr[i]));
    }
  }

void assertItemTakenState(World& world, const Item& taken, modkit::EntityId oldEid) {
  CHECK(WorldTakeItemContract::itemArrIdx(taken) == uint32_t(-1));
  CHECK(!WorldTakeItemContract::inWorldItems(taken));
  CHECK(!WorldTakeItemContract::inUnenabledNonPlaced(taken));
  CHECK(!taken.entityId().valid());
  CHECK(!taken.isDynamic());
  CHECK(!taken.isPlacedItem());
  CHECK(WorldTakeItemContract::placedZenId(taken) == uint32_t(-1));
  CHECK(WorldTakeItemContract::placedAllowed(taken));
  if(oldEid.valid())
    CHECK(world.findItemByEntityId(oldEid) == nullptr);
  }

// 1. Layout & bijection across all Item insertion entrypoints.
void testLayoutAndBijection(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* world  = session->world();
  CHECK(world != nullptr);
  if(world == nullptr)
    return;

  auto& wobj = WorldTakeItemContract::wobj(*world);
  SpyRulesGuard spyGuard(*world, true);

  const size_t bladeSym = resolveSymbol(*world, "empty_game:traveler_blade");
  const size_t herbSym  = resolveSymbol(*world, "empty_game:meadow_herb");
  const size_t torchSym = resolveSymbol(*world, "ItLsTorchburning");
  CHECK(torchSym != size_t(-1) && torchSym != bladeSym && torchSym != herbSym);

  Item* itWp     = world->addItem(bladeSym, "START");
  Item* itPos    = world->addItem(herbSym, Tempest::Vec3{100.f, 50.f, 100.f});
  Item* itPlaced = placeItem(*world,101u, "empty_game:traveler_blade", 200.f, 50.f, 200.f);
  Item* itDyn    = world->addItemDyn(bladeSym, Tempest::Matrix4x4::mkIdentity(), size_t(-1));
  Item* itTorch  = world->addItemDyn(torchSym, Tempest::Matrix4x4::mkIdentity(), size_t(-1));

  CHECK(itWp != nullptr && itPos != nullptr && itPlaced != nullptr && itDyn != nullptr && itTorch != nullptr);
  if(itWp == nullptr || itPos == nullptr || itPlaced == nullptr || itDyn == nullptr || itTorch == nullptr)
    return;

  CHECK(itTorch->isTorchBurn());
  CHECK(itPlaced->isPlacedItem());
  CHECK(wobj.itmCount() == 5);
  assertItemArrBijection(wobj);

  const ptrdiff_t deltaBytes = static_cast<ptrdiff_t>(sizeof(Item)) - static_cast<ptrdiff_t>(kBaselineItemSize);
  std::printf("BENCH memory sizeof_item=%zu sizeof_item_torch_burning=%zu sizeof_placed_object=%zu sizeof_obj_visual=%zu "
              "(baseline_item=%zu delta_bytes=%td)\n",
              sizeof(Item), sizeof(ItemTorchBurning), sizeof(PlacedObject), sizeof(ObjVisual),
              kBaselineItemSize, deltaBytes);
  std::fflush(stdout);
  }

// 2. First / middle / last slot takeItem() across non-placed, dynamic, placed, and ItemTorchBurning.
void testFirstMiddleLastSlotTakeItem(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* world  = session->world();
  CHECK(world != nullptr);
  if(world == nullptr)
    return;

  auto& wobj = WorldTakeItemContract::wobj(*world);
  SpyRulesGuard spyGuard(*world, true);

  const size_t bladeSym = resolveSymbol(*world, "empty_game:traveler_blade");
  const size_t herbSym  = resolveSymbol(*world, "empty_game:meadow_herb");
  const size_t torchSym = resolveSymbol(*world, "ItLsTorchburning");

  // Populate 7 items: [0]=placed, [1]=non-placed, [2]=dynamic, [3]=placed(mid),
  // [4]=torch(ItemTorchBurning), [5]=non-placed, [6]=placed(last).
  Item* it0 = placeItem(*world,10u, "empty_game:traveler_blade", 10.f, 50.f, 10.f);
  Item* it1 = world->addItem(herbSym, Tempest::Vec3{20.f, 50.f, 10.f});
  Item* it2 = world->addItemDyn(bladeSym, Tempest::Matrix4x4::mkIdentity(), size_t(-1));
  Item* it3 = placeItem(*world,20u, "empty_game:meadow_herb", 30.f, 50.f, 10.f);
  Item* it4 = world->addItemDyn(torchSym, Tempest::Matrix4x4::mkIdentity(), size_t(-1));
  Item* it5 = world->addItem(bladeSym, Tempest::Vec3{50.f, 50.f, 10.f});
  Item* it6 = placeItem(*world,30u, "empty_game:traveler_blade", 60.f, 50.f, 10.f);

  CHECK(it0 && it1 && it2 && it3 && it4 && it5 && it6);
  if(!it0 || !it1 || !it2 || !it3 || !it4 || !it5 || !it6)
    return;

  auto& placed = WorldTakeItemContract::placedItems(wobj);
  CHECK(placed.size() == 3);
  placed[0].validation.enabled = false;
  placed[1].validation.enabled = false;
  placed[2].validation.enabled = true;

  CHECK(wobj.itmCount() == 7);
  assertItemArrBijection(wobj);

  // Take FIRST slot (0, placed): it6 (back, slot 6) moves into slot 0.
  {
    const modkit::EntityId eid0 = it0->entityId();
    auto taken = world->takeItem(*it0);
    CHECK(taken.get() == it0);
    assertItemTakenState(*world, *taken, eid0);
    CHECK(placed[0].item == nullptr);
    CHECK(wobj.itmCount() == 6);
    if(wobj.itmCount() == 6) {
      CHECK(&wobj.itm(0) == it6);
      CHECK(WorldTakeItemContract::itemArrIdx(*it6) == 0u);
      }
    CHECK(placed[2].item == it6);
    assertItemArrBijection(wobj);
  }

  // Take MIDDLE slot (3, placed): current back (it5 at slot 5) moves into slot 3.
  {
    const modkit::EntityId eid3 = it3->entityId();
    auto taken = world->takeItem(*it3);
    CHECK(taken.get() == it3);
    assertItemTakenState(*world, *taken, eid3);
    CHECK(placed[1].item == nullptr);
    CHECK(wobj.itmCount() == 5);
    if(wobj.itmCount() == 5) {
      CHECK(&wobj.itm(3) == it5);
      CHECK(WorldTakeItemContract::itemArrIdx(*it5) == 3u);
      }
    assertItemArrBijection(wobj);
  }

  // Take LAST slot (4, ItemTorchBurning): no other item moves.
  {
    const modkit::EntityId eid4 = it4->entityId();
    std::vector<Item*> beforePrefix;
    if(wobj.itmCount() == 5)
      beforePrefix = {&wobj.itm(0), &wobj.itm(1), &wobj.itm(2), &wobj.itm(3)};
    auto taken = world->takeItem(*it4);
    CHECK(taken.get() == it4);
    CHECK(taken->isTorchBurn());
    assertItemTakenState(*world, *taken, eid4);
    CHECK(wobj.itmCount() == 4);
    if(wobj.itmCount() == 4 && beforePrefix.size() == 4) {
      for(size_t i = 0; i < 4; ++i)
        CHECK(&wobj.itm(i) == beforePrefix[i]);
      }
    assertItemArrBijection(wobj);
  }

  // Take remaining middle dynamic item (slot 2 = it2) and last (it5 moved to 2 -> take slot 0 = it6).
  {
    const modkit::EntityId eid2 = it2->entityId();
    auto taken2 = world->takeItem(*it2);
    CHECK(taken2.get() == it2);
    assertItemTakenState(*world, *taken2, eid2);
    CHECK(wobj.itmCount() == 3);
    if(wobj.itmCount() == 3)
      CHECK(&wobj.itm(2) == it5);
    assertItemArrBijection(wobj);
  }
  }

// 2b. Cells and dynamic list of placed items follow one item at a time, without a full rebuild.
void testPlacedCellsAndDynamics(Gothic& gothic) {
  using C = WorldTakeItemContract;
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* world  = session->world();
  auto* hero   = session->player();
  CHECK(world != nullptr && hero != nullptr);
  if(world == nullptr || hero == nullptr)
    return;
  auto&      wobj = C::wobj(*world);
  const auto at   = hero->position();

  // Every item is out of reach of the hero, four to a cell.
  constexpr size_t Count = 40;
  std::vector<Item*> items;
  for(size_t i = 0; i < Count; ++i) {
    Item* it = placeItem(*world, uint32_t(100 + i), "empty_game:traveler_blade", at.x + 3000.f + 550.f * float(i), at.y, at.z);
    CHECK(it != nullptr);
    if(it == nullptr)
      return;
    C::allowPlaced(wobj, *it, i != 7);
    items.push_back(it);
    }
  C::invalidateCells(wobj);
  C::tickPlaced(wobj);
  CHECK(C::placedIndexesMatch(wobj));
  C::plantSentinel(wobj);

  // A move inside the cell, into another one and next to the hero, and back.
  const auto home = items[0]->position();
  items[0]->setPosition(home.x + 1.f, home.y, home.z);
  CHECK(C::placedIndexesMatch(wobj));
  items[1]->setPosition(home.x, home.y, home.z + 9000.f);
  CHECK(C::placedIndexesMatch(wobj));
  items[0]->setPosition(at.x + 300.f, at.y, at.z);
  C::tickPlaced(wobj);
  CHECK(C::placedIndexesMatch(wobj));
  CHECK(C::wakeCandidate(wobj, *items[0]));
  if(items[0]->isDynamic())
    items[0]->setPhysicsDisable();
  items[0]->setPosition(home.x, home.y, home.z);
  C::tickPlaced(wobj);
  CHECK(!C::wakeCandidate(wobj, *items[0]));
  CHECK(C::placedIndexesMatch(wobj));

  // Sleepers that rolled into other cells are retired far from the hero; the awake one keeps its body.
  for(size_t i = 10; i < 16; ++i) {
    C::giveBody(*world, *items[i], i != 12);
    auto m = items[i]->transform();
    m.set(3, 2, m.at(3, 2) + 2500.f * float(i - 9));
    items[i]->setPhysicsMatrix(m);
    }
  CHECK(C::dynamicCount(wobj) == 6);
  CHECK(C::placedIndexesMatch(wobj));
  C::tickPlaced(wobj);
  CHECK(C::dynamicCount(wobj) == 1);
  CHECK(items[12]->isDynamic() && !items[10]->isDynamic() && !items[15]->isDynamic());
  CHECK(C::placedIndexesMatch(wobj));

  // Pickup of a resting, a moving, a refused and the last item.
  for(size_t i : {size_t(11), size_t(12), size_t(7), Count - 1}) {
    auto taken = world->takeItem(*items[i]);
    CHECK(taken.get() == items[i]);
    CHECK(!taken->isPlacedItem());
    CHECK(C::placedItems(wobj)[i].item == nullptr);
    CHECK(C::placedIndexesMatch(wobj));
    // In a bag the item is no placement any more: its moves leave the cells alone.
    taken->setPosition(at.x, at.y, at.z);
    CHECK(C::placedIndexesMatch(wobj));
    }
  CHECK(C::dynamicCount(wobj) == 0);
  C::tickPlaced(wobj);
  CHECK(!C::rebuilt(wobj));

  C::invalidateCells(wobj);
  C::tickPlaced(wobj);
  CHECK(C::rebuilt(wobj));
  CHECK(C::placedIndexesMatch(wobj));
  }

// 3. Chained removals, draining to 0, and interleaved addItem + takeItem + removeItem.
void testChainedRemovalsAndInterleaved(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* world  = session->world();
  CHECK(world != nullptr);
  if(world == nullptr)
    return;

  auto& wobj = WorldTakeItemContract::wobj(*world);
  const size_t bladeSym = resolveSymbol(*world, "empty_game:traveler_blade");
  const size_t herbSym  = resolveSymbol(*world, "empty_game:meadow_herb");

  // 3a. Repeatedly take slot 0 until empty.
  for(size_t i = 0; i < 12; ++i) {
    Item* it = world->addItem((i % 2 == 0) ? bladeSym : herbSym, Tempest::Vec3{float(i) * 15.f, 50.f, 0.f});
    CHECK(it != nullptr);
    }
  assertItemArrBijection(wobj);

  while(wobj.itmCount() > 0) {
    Item* front = &wobj.itm(0);
    const modkit::EntityId eid = front->entityId();
    auto taken = world->takeItem(*front);
    CHECK(taken.get() == front);
    assertItemTakenState(*world, *taken, eid);
    assertItemArrBijection(wobj);
    }
  CHECK(wobj.itmCount() == 0);

  // 3b. Repeatedly take mid slot until empty.
  for(size_t i = 0; i < 15; ++i) {
    Item* it = placeItem(*world,uint32_t(200u + i), "empty_game:traveler_blade", float(i) * 10.f, 50.f, 20.f);
    CHECK(it != nullptr);
    }
  assertItemArrBijection(wobj);

  while(wobj.itmCount() > 0) {
    const size_t mid = wobj.itmCount() / 2;
    Item* target = &wobj.itm(mid);
    const modkit::EntityId eid = target->entityId();
    auto taken = world->takeItem(*target);
    CHECK(taken.get() == target);
    assertItemTakenState(*world, *taken, eid);
    assertItemArrBijection(wobj);
    }
  CHECK(wobj.itmCount() == 0);

  // 3c. Interleaved addItem, addItemDyn, takeItem, removeItem.
  std::vector<Item*> live;
  for(size_t step = 0; step < 30; ++step) {
    Item* a = world->addItem(bladeSym, Tempest::Vec3{float(step) * 5.f, 50.f, 0.f});
    Item* b = world->addItemDyn(herbSym, Tempest::Matrix4x4::mkIdentity(), size_t(-1));
    CHECK(a != nullptr && b != nullptr);
    if(a != nullptr) live.push_back(a);
    if(b != nullptr) live.push_back(b);
    assertItemArrBijection(wobj);

    if((step % 2) == 0 && !live.empty()) {
      const size_t pickIdx = (step * 3) % live.size();
      Item* victim = live[pickIdx];
      const modkit::EntityId eid = victim->entityId();
      auto taken = world->takeItem(*victim);
      CHECK(taken.get() == victim);
      assertItemTakenState(*world, *taken, eid);
      live.erase(live.begin() + ptrdiff_t(pickIdx));
      assertItemArrBijection(wobj);
      }
    if((step % 3) == 1 && !live.empty()) {
      Item* victim = live.front();
      world->removeItem(*victim);
      live.erase(live.begin());
      assertItemArrBijection(wobj);
      }
    }
  while(!live.empty()) {
    world->removeItem(*live.back());
    live.pop_back();
    assertItemArrBijection(wobj);
    }
  CHECK(wobj.itmCount() == 0);
  }

// 4. Repeated pickup, unregistered standalone item, NPC-inventory item, and foreign-world items (collision + OOB).
void testRepeatedUnregisteredAndForeignItems(Gothic& gothic) {
  auto sessionA = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto sessionB = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* worldA  = sessionA->world();
  auto* worldB  = sessionB->world();
  auto* heroA   = sessionA->player();
  CHECK(worldA != nullptr && worldB != nullptr && heroA != nullptr);
  if(worldA == nullptr || worldB == nullptr || heroA == nullptr)
    return;

  auto& wobjA = WorldTakeItemContract::wobj(*worldA);
  auto& wobjB = WorldTakeItemContract::wobj(*worldB);
  const size_t bladeA = resolveSymbol(*worldA, "empty_game:traveler_blade");
  const size_t herbA  = resolveSymbol(*worldA, "empty_game:meadow_herb");
  const size_t bladeB = resolveSymbol(*worldB, "empty_game:traveler_blade");

  std::vector<Item*> itemsA;
  for(size_t i = 0; i < 4; ++i)
    itemsA.push_back(worldA->addItem(bladeA, Tempest::Vec3{float(i) * 10.f, 50.f, 0.f}));
  std::vector<Item*> itemsB;
  for(size_t i = 0; i < 7; ++i)
    itemsB.push_back(worldB->addItem(bladeB, Tempest::Vec3{float(i) * 10.f, 50.f, 0.f}));

  assertItemArrBijection(wobjA);
  assertItemArrBijection(wobjB);

  SpyRulesGuard spyA(*worldA);
  SpyRulesGuard spyB(*worldB);

  // 4a. Repeated pickup of already-taken item.
  {
    Item* target = itemsA[1];
    const modkit::EntityId eid = target->entityId();
    auto taken = worldA->takeItem(*target);
    CHECK(taken.get() == target);
    assertItemTakenState(*worldA, *taken, eid);
    CHECK(spyA.spy.removedCalls == 1);
    CHECK(wobjA.itmCount() == 3);

    CHECK(wobjA.itmCount() == 3);
    if(wobjA.itmCount() == 3) {
      const std::vector<Item*> orderBefore = {&wobjA.itm(0), &wobjA.itm(1), &wobjA.itm(2)};
      auto secondTry = worldA->takeItem(*taken);
      CHECK(secondTry == nullptr);
      CHECK(spyA.spy.removedCalls == 1);
      CHECK(wobjA.itmCount() == 3);
      if(wobjA.itmCount() == 3) {
        for(size_t i = 0; i < 3; ++i)
          CHECK(&wobjA.itm(i) == orderBefore[i]);
        }
      }
    assertItemArrBijection(wobjA);
  }

  // 4b. Unregistered standalone T_Inventory Item.
  {
    Item standalone(*worldA, bladeA, Item::T_Inventory);
    CHECK(WorldTakeItemContract::itemArrIdx(standalone) == uint32_t(-1));
    CHECK(!WorldTakeItemContract::inWorldItems(standalone));
    const size_t prevCalls = spyA.spy.removedCalls;
    CHECK(worldA->takeItem(standalone) == nullptr);
    CHECK(spyA.spy.removedCalls == prevCalls);
    CHECK(WorldTakeItemContract::itemArrIdx(standalone) == uint32_t(-1));
  }

  // 4c. Item picked up into Npc inventory via Npc::takeItem cannot be taken from world again.
  {
    SyntheticItemRig rig;
    heroA->setVisual(rig.skel.get());
    heroA->setAnim(Npc::Anim::Idle);

    Item* worldHerb = worldA->addItem(herbA, heroA->position() + Tempest::Vec3{10.f, 0.f, 0.f});
    CHECK(worldHerb != nullptr);
    if(worldHerb != nullptr) {
      const size_t countBefore = wobjA.itmCount();
      const size_t callsBefore = spyA.spy.removedCalls;
      Item* invItem = heroA->takeItem(*worldHerb);
      CHECK(invItem != nullptr);
      CHECK(spyA.spy.removedCalls == callsBefore + 1);
      CHECK(wobjA.itmCount() == countBefore - 1);
      if(invItem != nullptr) {
        CHECK(WorldTakeItemContract::itemArrIdx(*invItem) == uint32_t(-1));
        CHECK(worldA->takeItem(*invItem) == nullptr);
        CHECK(spyA.spy.removedCalls == callsBefore + 1);
        }
      assertItemArrBijection(wobjA);
      }
    heroA->setVisual(static_cast<const Skeleton*>(nullptr));
  }

  // 4d. Foreign item from worldB: in-bounds slot collision AND out-of-bounds slot.
  {
    CHECK(wobjA.itmCount() == 3);
    CHECK(wobjB.itmCount() == 7);
    if(wobjA.itmCount() == 3 && wobjB.itmCount() == 7) {
      Item* foreignCollision = itemsB[1]; // itemArrIdx == 1 < wobjA.itmCount() (3)
      Item* foreignOob       = itemsB[6]; // itemArrIdx == 6 >= wobjA.itmCount() (3)
      CHECK(WorldTakeItemContract::itemArrIdx(*foreignCollision) == 1u);
      CHECK(WorldTakeItemContract::itemArrIdx(*foreignOob) == 6u);

      const std::vector<Item*> orderA = {&wobjA.itm(0), &wobjA.itm(1), &wobjA.itm(2)};
      const std::vector<Item*> orderB = {&wobjB.itm(0), &wobjB.itm(1), &wobjB.itm(2),
                                         &wobjB.itm(3), &wobjB.itm(4), &wobjB.itm(5), &wobjB.itm(6)};
      const size_t callsA = spyA.spy.removedCalls;
      const size_t callsB = spyB.spy.removedCalls;

      CHECK(worldA->takeItem(*foreignCollision) == nullptr);
      CHECK(worldA->takeItem(*foreignOob) == nullptr);
      CHECK(spyA.spy.removedCalls == callsA);
      CHECK(spyB.spy.removedCalls == callsB);
      CHECK(wobjA.itmCount() == 3);
      CHECK(wobjB.itmCount() == 7);
      if(wobjA.itmCount() == 3) {
        for(size_t i = 0; i < 3; ++i)
          CHECK(&wobjA.itm(i) == orderA[i]);
        }
      if(wobjB.itmCount() == 7) {
        for(size_t i = 0; i < 7; ++i)
          CHECK(&wobjB.itm(i) == orderB[i]);
        }
      CHECK(WorldTakeItemContract::itemArrIdx(*foreignCollision) == 1u);
      CHECK(WorldTakeItemContract::itemArrIdx(*foreignOob) == 6u);
      assertItemArrBijection(wobjA);
      assertItemArrBijection(wobjB);

      // Foreign items still belong to worldB and can be taken cleanly from worldB.
      const modkit::EntityId eidB1 = foreignCollision->entityId();
      auto takenB1 = worldB->takeItem(*foreignCollision);
      CHECK(takenB1.get() == foreignCollision);
      assertItemTakenState(*worldB, *takenB1, eidB1);

      const modkit::EntityId eidB6 = foreignOob->entityId();
      auto takenB6 = worldB->takeItem(*foreignOob);
      CHECK(takenB6.get() == foreignOob);
      assertItemTakenState(*worldB, *takenB6, eidB6);
      CHECK(spyB.spy.removedCalls == callsB + 2);
      CHECK(wobjB.itmCount() == 5);
      assertItemArrBijection(wobjB);
      }
  }
  }

// 5. Transfer (Npc::takeItem -> Npc::dropItem), re-insert via restoreItem, and Item(Item&&).
void testTransferReinsertAndMoveSemantics(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* world  = session->world();
  auto* hero   = session->player();
  CHECK(world != nullptr && hero != nullptr);
  if(world == nullptr || hero == nullptr)
    return;

  auto& wobj = WorldTakeItemContract::wobj(*world);
  const size_t bladeSym = resolveSymbol(*world, "empty_game:traveler_blade");
  const size_t herbSym  = resolveSymbol(*world, "empty_game:meadow_herb");

  // 5a. Npc::takeItem -> Npc::dropItem -> World::takeItem.
  {
    SyntheticItemRig rig;
    hero->setVisual(rig.skel.get());
    hero->setAnim(Npc::Anim::Idle);

    Item* groundBlade = world->addItem(bladeSym, hero->position() + Tempest::Vec3{15.f, 0.f, 0.f});
    CHECK(groundBlade != nullptr);
    if(groundBlade != nullptr) {
      Item* invBlade = hero->takeItem(*groundBlade);
      CHECK(invBlade != nullptr);
      CHECK(wobj.itmCount() == 0);

      // Advance simulation past S_IGET (4 frames @ 25 fps = 160 ms) so dropItem can start S_IDROP.
      for(int step = 0; step < 6; ++step) {
        session->tick(50);
        session->updateAnimation(50);
        }
      CHECK(hero->setAnim(Npc::Anim::Idle));

      hero->dropItem(bladeSym, 1);
      CHECK(wobj.itmCount() == 1);
      if(wobj.itmCount() == 1) {
        assertItemArrBijection(wobj);
        Item* dropped = &wobj.itm(0);
        CHECK(dropped->clsId() == bladeSym);
        CHECK(WorldTakeItemContract::itemArrIdx(*dropped) == 0u);

        const modkit::EntityId dropEid = dropped->entityId();
        auto takenDrop = world->takeItem(*dropped);
        CHECK(takenDrop.get() == dropped);
        assertItemTakenState(*world, *takenDrop, dropEid);
        CHECK(wobj.itmCount() == 0);
        }
      }
    hero->setVisual(static_cast<const Skeleton*>(nullptr));
  }

  // 5b. World::takeItem -> restoreItem (re-insert same unique_ptr) -> World::takeItem again.
  {
    Item* filler = world->addItem(herbSym, Tempest::Vec3{10.f, 50.f, 0.f});
    Item* target = world->addItem(bladeSym, Tempest::Vec3{20.f, 50.f, 0.f});
    CHECK(filler != nullptr && target != nullptr);
    if(filler == nullptr || target == nullptr)
      return;

    const modkit::EntityId origEid = target->entityId();
    auto taken = world->takeItem(*target);
    CHECK(taken.get() == target);
    assertItemTakenState(*world, *taken, origEid);
    CHECK(wobj.itmCount() == 1);

    WorldTakeItemContract::restoreItem(wobj, std::move(taken), origEid);
    CHECK(wobj.itmCount() == 2);
    CHECK(WorldTakeItemContract::itemArrIdx(*target) == 1u);
    CHECK(world->findItemByEntityId(origEid) == target);
    assertItemArrBijection(wobj);

    auto takenAgain = world->takeItem(*target);
    CHECK(takenAgain.get() == target);
    assertItemTakenState(*world, *takenAgain, origEid);
    CHECK(wobj.itmCount() == 1);
    assertItemArrBijection(wobj);

    world->removeItem(*filler);
    CHECK(wobj.itmCount() == 0);
  }

  // 5c. Item::Item(Item&&) and ItemTorchBurning(Item&&) leave itemArrIdx == uint32_t(-1).
  {
    Item src(*world, bladeSym, Item::T_Inventory);
    Item moved(std::move(src));
    CHECK(WorldTakeItemContract::itemArrIdx(moved) == uint32_t(-1));
    CHECK(!WorldTakeItemContract::inWorldItems(moved));
    CHECK(world->takeItem(moved) == nullptr);

    Item torchSrc(*world, bladeSym, Item::T_Inventory);
    ItemTorchBurning movedTorch(std::move(torchSrc));
    CHECK(WorldTakeItemContract::itemArrIdx(movedTorch) == uint32_t(-1));
    CHECK(movedTorch.isTorchBurn());
    CHECK(world->takeItem(movedTorch) == nullptr);
  }
  }

// 6. Save/load round-trip (GameSession + World::load + ItemTorchBurning), callback ordering/re-entrancy, and teardown.
void testSaveLoadCallbackOrderingAndTeardown(Gothic& gothic) {
  std::vector<uint8_t> saveBytes;
  size_t expectedCount = 0;
  {
    auto sessionSrc = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
    auto* world = sessionSrc->world();
    CHECK(world != nullptr);
    if(world == nullptr)
      return;

    auto& wobj = WorldTakeItemContract::wobj(*world);
    SpyRulesGuard spySrc(*world, true);
    const size_t bladeSym = resolveSymbol(*world, "empty_game:traveler_blade");
    const size_t herbSym  = resolveSymbol(*world, "empty_game:meadow_herb");
    const size_t torchSym = resolveSymbol(*world, "ItLsTorchburning");

    Item* np0 = world->addItem(bladeSym, Tempest::Vec3{10.f, 50.f, 10.f});
    Item* np1 = world->addItem(herbSym,  Tempest::Vec3{20.f, 50.f, 10.f});
    Item* np2 = world->addItem(bladeSym, Tempest::Vec3{30.f, 50.f, 10.f});
    Item* d0  = world->addItemDyn(herbSym, Tempest::Matrix4x4::mkIdentity(), size_t(-1));
    Item* t0  = world->addItemDyn(torchSym, Tempest::Matrix4x4::mkIdentity(), size_t(-1));
    CHECK(np0 && np1 && np2 && d0 && t0);
    if(!np0 || !np1 || !np2 || !d0 || !t0)
      return;
    CHECK(t0->isTorchBurn());

    // Pre-take np0 before saving so save contains non-placed, dynamic, and ItemTorchBurning items.
    auto preTaken = world->takeItem(*np0);
    CHECK(preTaken.get() == np0);
    assertItemArrBijection(wobj);
    expectedCount = wobj.itmCount();
    CHECK(expectedCount == 4);

    Tempest::MemWriter writer(saveBytes);
    Serialize          fout(writer);
    Tempest::Pixmap    emptyThumb;
    sessionSrc->save(fout, "TakeItem SaveLoad", emptyThumb);
  }
  CHECK(!saveBytes.empty());

  // 6a. Reload via GameSession(fin, ...).
  {
    Tempest::MemReader reader(saveBytes);
    Serialize          fin(reader);
    auto reloaded = std::make_unique<GameSession>(fin, gothic.createStandaloneRules());
    auto* rw = reloaded->world();
    CHECK(rw != nullptr);
    if(rw == nullptr)
      return;

    auto& rwo = WorldTakeItemContract::wobj(*rw);
    CHECK(rwo.itmCount() == expectedCount);
    assertItemArrBijection(rwo);

    size_t placedCount = 0;
    for(size_t i = 0; i < rwo.itmCount(); ++i) {
      if(rwo.itm(i).isPlacedItem())
        ++placedCount;
      }
    CHECK(placedCount == 0);

    // Take first, middle, and last loaded items.
    while(rwo.itmCount() > 0) {
      const size_t slot = (rwo.itmCount() == 3) ? 1 : 0;
      Item* target = &rwo.itm(slot);
      const modkit::EntityId eid = target->entityId();
      auto taken = rw->takeItem(*target);
      CHECK(taken.get() == target);
      assertItemTakenState(*rw, *taken, eid);
      assertItemArrBijection(rwo);
      }
  }

  // 6b. Reload via World::load(fin), verify callback ordering + re-entrancy, and 6c same-world placed-item reload + teardown.
  {
    auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
    auto* world = session->world();
    CHECK(world != nullptr);
    if(world == nullptr)
      return;

    auto& wobj = WorldTakeItemContract::wobj(*world);
    {
      SpyRulesGuard spyGuard(*world, true);

      {
        Tempest::MemReader reader(saveBytes);
        Serialize          fin(reader);
        const auto         hdr = SaveGameHeader::load(fin, nullptr);
        CHECK(hdr.isCompatible());
        world->load(fin);
      }

      CHECK(wobj.itmCount() == expectedCount);
      assertItemArrBijection(wobj);

      size_t torchCount = 0;
      for(size_t i = 0; i < wobj.itmCount(); ++i) {
        if(wobj.itm(i).isTorchBurn())
          ++torchCount;
        }
      CHECK(torchCount == 1);

      // Callback pre-consistency & re-entrancy inside SpyGameRules::onWldItemRemoved.
      if(wobj.itmCount() >= 2) {
        Item* firstItem     = &wobj.itm(0);
        Item* relocatedItem = &wobj.itm(wobj.itmCount() - 1);
        bool  reentered     = false;

        spyGuard.spy.onRemovedHook = [&](const Item& removed) {
          if(!reentered) {
            reentered = true;
            CHECK(&removed == firstItem);
            CHECK(WorldTakeItemContract::itemArrIdx(removed) == uint32_t(-1));
            CHECK(!WorldTakeItemContract::inWorldItems(removed));
            assertItemArrBijection(wobj);
            if(wobj.itmCount() >= 1) {
              CHECK(&wobj.itm(0) == relocatedItem);
              CHECK(WorldTakeItemContract::itemArrIdx(*relocatedItem) == 0u);
              }

            // Re-entrant take of the already-removed item must return nullptr.
            CHECK(world->takeItem(const_cast<Item&>(removed)) == nullptr);

            // Re-entrant take of the swap-popped item now at slot 0 must succeed cleanly.
            const modkit::EntityId relocEid = relocatedItem->entityId();
            auto nested = world->takeItem(*relocatedItem);
            CHECK(nested.get() == relocatedItem);
            assertItemTakenState(*world, *nested, relocEid);
            assertItemArrBijection(wobj);
            }
          };

        const modkit::EntityId firstEid = firstItem->entityId();
        auto outerTaken = world->takeItem(*firstItem);
        CHECK(outerTaken.get() == firstItem);
        assertItemTakenState(*world, *outerTaken, firstEid);
        CHECK(reentered);
        CHECK(spyGuard.spy.removedCalls == 2);
        CHECK(wobj.itmCount() == expectedCount - 2);
        assertItemArrBijection(wobj);
        }
    }

    // 6c. Same-world World::load(fin) placed-item round-trip (placedItems lives on this World instance).
    session->setWorld(std::make_unique<World>(*session, *session->rules(), "meadow.zen", true, [](int) {}));
    CHECK(session->world() != nullptr);
    if(session->world() != nullptr) {
      World* placedWorld = session->world();
      auto&  placedWobj  = WorldTakeItemContract::wobj(*placedWorld);
      Item* p0 = placeItem(*placedWorld,100u, "empty_game:traveler_blade", 10.f, 50.f, 10.f);
      Item* p1 = placeItem(*placedWorld,101u, "empty_game:meadow_herb",    20.f, 50.f, 10.f);
      CHECK(p0 != nullptr && p1 != nullptr);
      if(p0 != nullptr && p1 != nullptr) {
        auto takenP0 = placedWorld->takeItem(*p0);
        CHECK(takenP0.get() == p0);
        CHECK(WorldTakeItemContract::placedItems(placedWobj).size() == 2);
        CHECK(WorldTakeItemContract::placedItems(placedWobj)[0].item == nullptr);
        CHECK(placedWobj.itmCount() == 1);
        assertItemArrBijection(placedWobj);

        std::vector<uint8_t> placedSaveBytes;
        {
          Tempest::MemWriter writer(placedSaveBytes);
          Serialize          fout(writer);
          Tempest::Pixmap    emptyThumb;
          session->save(fout, "TakeItem Placed SaveLoad", emptyThumb);
        }
        CHECK(!placedSaveBytes.empty());

        {
          Tempest::MemReader reader(placedSaveBytes);
          Serialize          fin(reader);
          const auto         hdr = SaveGameHeader::load(fin, nullptr);
          CHECK(hdr.isCompatible());
          placedWorld->load(fin);
        }

        CHECK(placedWobj.itmCount() == 1);
        assertItemArrBijection(placedWobj);
        if(placedWobj.itmCount() == 1) {
          Item* reloadedPlaced = &placedWobj.itm(0);
          CHECK(reloadedPlaced->isPlacedItem());
          CHECK(WorldTakeItemContract::placedItems(placedWobj).size() == 2);
          if(WorldTakeItemContract::placedItems(placedWobj).size() == 2) {
            CHECK(WorldTakeItemContract::placedItems(placedWobj)[0].item == nullptr);
            CHECK(WorldTakeItemContract::placedItems(placedWobj)[1].item == reloadedPlaced);
            }
          const modkit::EntityId p1Eid = reloadedPlaced->entityId();
          auto takenP1 = placedWorld->takeItem(*reloadedPlaced);
          CHECK(takenP1.get() == reloadedPlaced);
          assertItemTakenState(*placedWorld, *takenP1, p1Eid);
          if(WorldTakeItemContract::placedItems(placedWobj).size() == 2)
            CHECK(WorldTakeItemContract::placedItems(placedWobj)[1].item == nullptr);
          CHECK(placedWobj.itmCount() == 0);
          }
        }
      }

    // Teardown via GameSession::setWorld with populated itemArr (including ItemTorchBurning).
    session->setWorld(std::make_unique<World>(*session, *session->rules(), "meadow.zen", true, [](int) {}));
    CHECK(session->world() != nullptr);
    if(session->world() != nullptr) {
      auto* newWorld = session->world();
      auto& newWobj  = WorldTakeItemContract::wobj(*newWorld);
      CHECK(newWobj.itmCount() == 0);
      SpyRulesGuard newSpy(*newWorld, true);
      const size_t bladeSym = resolveSymbol(*newWorld, "empty_game:traveler_blade");
      const size_t torchSym = resolveSymbol(*newWorld, "ItLsTorchburning");
      CHECK(newWorld->addItem(bladeSym, Tempest::Vec3{10.f, 50.f, 10.f}) != nullptr);
      Item* newTorch = newWorld->addItemDyn(torchSym, Tempest::Matrix4x4::mkIdentity(), size_t(-1));
      CHECK(newTorch != nullptr);
      if(newTorch != nullptr)
        CHECK(newTorch->isTorchBurn());
      assertItemArrBijection(newWobj);
      }
    session.reset();
  }
  }

void populateBenchmarkItems(World& world,
                            size_t count,
                            bool placed,
                            std::vector<Item*>& outItems) {
  outItems.clear();
  outItems.reserve(count);
  const size_t bladeSym = resolveSymbol(world, "empty_game:traveler_blade");
  const size_t herbSym  = resolveSymbol(world, "empty_game:meadow_herb");

  for(size_t i = 0; i < count; ++i) {
    const float x = 100.f + float(i % 100) * 20.f;
    const float z = 100.f + float(i / 100) * 20.f;
    Item* it = nullptr;
    if(placed) {
      const std::string_view inst = (i % 2 == 0) ? "empty_game:traveler_blade" : "empty_game:meadow_herb";
      it = placeItem(world,uint32_t(1000u + i), inst, x, 50.f, z);
      } else {
      it = world.addItem((i % 2 == 0) ? bladeSym : herbSym, Tempest::Vec3{x, 50.f, z});
      }
    CHECK(it != nullptr);
    if(it == nullptr)
      return;
    outItems.push_back(it);
    }
  }

void runLookupBench(const char* label,
                    WorldObjects& wobj,
                    const std::vector<Item*>& items,
                    const Item& missItem) {
  constexpr size_t kWarmup = 20;
  constexpr size_t kRounds = 200;
  constexpr size_t kBatch  = 64;
  const size_t     n       = items.size();

  struct CaseSpec final {
    const char* name;
    const Item* target;
    bool        expectFound;
    };
  const CaseSpec cases[] = {
    {"early", items.front(), true},
    {"late",  items.back(),  true},
    {"miss",  &missItem,     false},
    };

  for(const auto& c : cases) {
    auto measureBefore = [&](size_t& outVisited) -> double {
      size_t vis = 0;
      const auto t0 = Clock::now();
      for(size_t b = 0; b < kBatch; ++b) {
        std::atomic_signal_fence(std::memory_order_acq_rel);
        Item* p = WorldTakeItemContract::baselineLookupItem(wobj, *c.target, vis);
        benchPtrSink = reinterpret_cast<uintptr_t>(p);
        std::atomic_signal_fence(std::memory_order_acq_rel);
        }
      const auto t1 = Clock::now();
      outVisited = vis;
      return std::chrono::duration<double, std::micro>(t1 - t0).count() / double(kBatch);
      };
    auto measureAfter = [&](size_t& outVisited) -> double {
      size_t vis = 0;
      const auto t0 = Clock::now();
      for(size_t b = 0; b < kBatch; ++b) {
        std::atomic_signal_fence(std::memory_order_acq_rel);
        Item* p = WorldTakeItemContract::indexedLookupItem(wobj, *c.target, vis);
        benchPtrSink = reinterpret_cast<uintptr_t>(p);
        std::atomic_signal_fence(std::memory_order_acq_rel);
        }
      const auto t1 = Clock::now();
      outVisited = vis;
      return std::chrono::duration<double, std::micro>(t1 - t0).count() / double(kBatch);
      };

    size_t beforeVis = 0;
    size_t afterVis  = 0;
    for(size_t w = 0; w < kWarmup; ++w) {
      (void)measureBefore(beforeVis);
      (void)measureAfter(afterVis);
      }

    std::vector<double> beforeUs, afterUs;
    beforeUs.reserve(kRounds);
    afterUs.reserve(kRounds);
    for(size_t r = 0; r < kRounds; ++r) {
      if((r & 1u) == 0u) {
        beforeUs.push_back(measureBefore(beforeVis));
        afterUs.push_back(measureAfter(afterVis));
        } else {
        afterUs.push_back(measureAfter(afterVis));
        beforeUs.push_back(measureBefore(beforeVis));
        }
      }

    CHECK(c.expectFound ? (beforeVis == (&wobj.itm(0) == c.target ? 1 : n)) : (beforeVis == n));
    CHECK(afterVis == 1);

    const TimingStats bs = summarizeTimingsUs(beforeUs);
    const TimingStats as = summarizeTimingsUs(afterUs);
    std::printf("BENCH lookup_%s_%s N=%zu rounds=%zu batch=%zu "
                "before_visited=%zu after_visited=%zu "
                "before_median_us=%.4f before_p95_us=%.4f "
                "after_median_us=%.4f after_p95_us=%.4f\n",
                label, c.name, n, kRounds, kBatch,
                beforeVis, afterVis,
                bs.medianUs, bs.p95Us,
                as.medianUs, as.p95Us);
    }
  }

void runTakeItemBench(const char* sizeLabel,
                      const char* kindLabel,
                      World& world,
                      WorldObjects& wobj,
                      const std::vector<Item*>& items,
                      bool isPlaced) {
  constexpr size_t kWarmup = 10;
  constexpr size_t kRounds = 100;
  const size_t     n       = items.size();
  const auto&      placed  = WorldTakeItemContract::placedItems(wobj);
  CHECK(wobj.itmCount() == n);
  if(isPlaced)
    CHECK(placed.size() == n);
  if(n == 0 || wobj.itmCount() != n || (isPlaced && placed.size() != n))
    return;

  struct SlotCase final {
    const char* name;
    size_t      slot;
    };
  const SlotCase cases[] = {
    {"early", 0},
    {"late",  n - 1},
    };

  for(const auto& sc : cases) {
    Item* const            target             = items[sc.slot];
    const modkit::EntityId savedEid           = target->entityId();
    const size_t           placedSlotToRelink = isPlaced ? sc.slot : size_t(-1);
    const uint32_t         savedPlacedZenId   = isPlaced ? WorldTakeItemContract::placedZenId(*target) : uint32_t(-1);
    const bool             savedPlacedAllowed = isPlaced ? WorldTakeItemContract::placedAllowed(*target) : true;

    CHECK(&wobj.itm(sc.slot) == target);
    if(isPlaced)
      CHECK(placed[sc.slot].item == target);

    auto runBefore = [&](size_t& outVisited) -> double {
      const auto t0 = Clock::now();
      std::atomic_signal_fence(std::memory_order_acq_rel);
      auto taken = WorldTakeItemContract::baselineTakeItem(wobj, *target, outVisited);
      std::atomic_signal_fence(std::memory_order_acq_rel);
      const auto t1 = Clock::now();
      CHECK(taken.get() == target);
      WorldTakeItemContract::restoreItemAtSlot(
        wobj, std::move(taken), sc.slot, savedEid, placedSlotToRelink, savedPlacedZenId, savedPlacedAllowed);
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      };

    auto runAfter = [&](size_t& outVisited) -> double {
      outVisited = 1;
      const auto t0 = Clock::now();
      std::atomic_signal_fence(std::memory_order_acq_rel);
      auto taken = wobj.takeItem(*target);
      std::atomic_signal_fence(std::memory_order_acq_rel);
      const auto t1 = Clock::now();
      CHECK(taken.get() == target);
      WorldTakeItemContract::restoreItemAtSlot(
        wobj, std::move(taken), sc.slot, savedEid, placedSlotToRelink, savedPlacedZenId, savedPlacedAllowed);
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      };

    size_t beforeVis = 0;
    size_t afterVis  = 0;
    for(size_t w = 0; w < kWarmup; ++w) {
      (void)runBefore(beforeVis);
      (void)runAfter(afterVis);
      }

    std::vector<double> beforeUs, afterUs;
    beforeUs.reserve(kRounds);
    afterUs.reserve(kRounds);
    for(size_t r = 0; r < kRounds; ++r) {
      if((r & 1u) == 0u) {
        beforeUs.push_back(runBefore(beforeVis));
        afterUs.push_back(runAfter(afterVis));
        } else {
        afterUs.push_back(runAfter(afterVis));
        beforeUs.push_back(runBefore(beforeVis));
        }
      }

    CHECK(&wobj.itm(sc.slot) == target);
    assertItemArrBijection(wobj);
    CHECK(beforeVis == (sc.slot + 1));
    CHECK(afterVis == 1);

    const TimingStats bs = summarizeTimingsUs(beforeUs);
    const TimingStats as = summarizeTimingsUs(afterUs);
    std::printf("BENCH take_item_%s_%s_%s N=%zu rounds=%zu "
                "before_visited=%zu after_visited=%zu "
                "before_median_us=%.3f before_p95_us=%.3f "
                "after_median_us=%.3f after_p95_us=%.3f\n",
                kindLabel, sc.name, sizeLabel, n, kRounds,
                beforeVis, afterVis,
                bs.medianUs, bs.p95Us,
                as.medianUs, as.p95Us);
    }
  (void)world;
  }

void runAddAndLoadBench(Gothic& gothic, const char* sizeLabel, size_t n, size_t warmup, size_t rounds) {
  std::vector<double> addMs;
  std::vector<double> trackNsPerItem;
  addMs.reserve(rounds);
  trackNsPerItem.reserve(200);

  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  CHECK(session->world() != nullptr);
  if(session->world() == nullptr)
    return;

  for(size_t r = 0; r < warmup + rounds; ++r) {
    session->setWorld(std::make_unique<World>(*session, *session->rules(), "meadow.zen", true, [](int) {}));
    World* w = session->world();
    CHECK(w != nullptr);
    if(w == nullptr)
      return;

    const size_t bladeSym = resolveSymbol(*w, "empty_game:traveler_blade");
    const size_t herbSym  = resolveSymbol(*w, "empty_game:meadow_herb");

    const auto t0 = Clock::now();
    for(size_t i = 0; i < n; ++i) {
      const float x = 100.f + float(i % 100) * 20.f;
      const float z = 100.f + float(i / 100) * 20.f;
      Item* it = w->addItem((i % 2 == 0) ? bladeSym : herbSym, Tempest::Vec3{x, 50.f, z});
      benchPtrSink = reinterpret_cast<uintptr_t>(it);
      }
    const auto t1 = Clock::now();
    CHECK(WorldTakeItemContract::wobj(*w).itmCount() == n);

    if(r >= warmup)
      addMs.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
    }

  // Isolated per-item tracking store cost over the populated N items.
  {
    auto& wobj = WorldTakeItemContract::wobj(*session->world());
    CHECK(wobj.itmCount() == n);
    if(n == 0 || wobj.itmCount() != n)
      return;
    for(size_t w = 0; w < 20; ++w) {
      std::atomic_signal_fence(std::memory_order_acq_rel);
      WorldTakeItemContract::touchItemArrIdx(wobj);
      std::atomic_signal_fence(std::memory_order_acq_rel);
      }
    for(size_t r = 0; r < 200; ++r) {
      const auto t0 = Clock::now();
      std::atomic_signal_fence(std::memory_order_acq_rel);
      WorldTakeItemContract::touchItemArrIdx(wobj);
      std::atomic_signal_fence(std::memory_order_acq_rel);
      const auto t1 = Clock::now();
      benchU32Sink = WorldTakeItemContract::itemArrIdx(wobj.itm(n - 1));
      const double ns = std::chrono::duration<double, std::nano>(t1 - t0).count() / double(n);
      trackNsPerItem.push_back(ns);
      }
  }

  // Prepare serialized world save with mixed non-placed + placed items for World::load benchmark.
  std::vector<uint8_t> saveBytes;
  {
    session->setWorld(std::make_unique<World>(*session, *session->rules(), "meadow.zen", true, [](int) {}));
    World* w = session->world();
    CHECK(w != nullptr);
    if(w == nullptr)
      return;
    const size_t bladeSym = resolveSymbol(*w, "empty_game:traveler_blade");
    for(size_t i = 0; i < n; ++i) {
      const float x = 100.f + float(i % 100) * 20.f;
      const float z = 100.f + float(i / 100) * 20.f;
      if((i % 2) == 0)
        CHECK(placeItem(*w,uint32_t(2000u + i), "empty_game:traveler_blade", x, 50.f, z) != nullptr);
      else
        CHECK(w->addItem(bladeSym, Tempest::Vec3{x, 50.f, z}) != nullptr);
      }
    Tempest::MemWriter writer(saveBytes);
    Serialize          fout(writer);
    Tempest::Pixmap    emptyThumb;
    session->save(fout, "Load Bench", emptyThumb);
  }

  std::vector<double> loadMs;
  loadMs.reserve(rounds);
  for(size_t r = 0; r < warmup + rounds; ++r) {
    Tempest::MemReader reader(saveBytes);
    Serialize          fin(reader);
    const auto         hdr = SaveGameHeader::load(fin, nullptr);
    CHECK(hdr.isCompatible());

    World* w = session->world();
    const auto t0 = Clock::now();
    w->load(fin);
    const auto t1 = Clock::now();
    CHECK(WorldTakeItemContract::wobj(*w).itmCount() == n);
    if(r >= warmup)
      loadMs.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
    }

  std::vector<double> addUs;
  addUs.reserve(addMs.size());
  for(double ms : addMs)
    addUs.push_back(ms * 1000.0);
  std::vector<double> loadUs;
  loadUs.reserve(loadMs.size());
  for(double ms : loadMs)
    loadUs.push_back(ms * 1000.0);

  const TimingStats addStats   = summarizeTimingsUs(addUs);
  const TimingStats trackStats = summarizeTimingsUs(trackNsPerItem);
  const TimingStats loadStats  = summarizeTimingsUs(loadUs);

  const double addMedianMs  = addStats.medianUs * 0.001;
  const double addP95Ms     = addStats.p95Us * 0.001;
  const double addNsPerItem = (addStats.medianUs * 1000.0) / double(n);
  const double loadMedianMs = loadStats.medianUs * 0.001;
  const double loadP95Ms    = loadStats.p95Us * 0.001;
  const double loadNsPerItem = (loadStats.medianUs * 1000.0) / double(n);

  std::printf("BENCH add_%s N=%zu rounds=%zu add_median_ms=%.3f add_p95_ms=%.3f "
              "add_ns_per_item=%.2f index_store_ns_per_item=%.3f\n",
              sizeLabel, n, rounds, addMedianMs, addP95Ms, addNsPerItem, trackStats.medianUs);
  std::printf("BENCH load_%s N=%zu rounds=%zu load_median_ms=%.3f load_p95_ms=%.3f "
              "load_ns_per_item=%.2f\n",
              sizeLabel, n, rounds, loadMedianMs, loadP95Ms, loadNsPerItem);
  std::fflush(stdout);
  }

void runScaleBenchmarks(Gothic& gothic) {
  struct ScaleSpec final {
    const char* label;
    size_t      count;
    size_t      addWarmup;
    size_t      addRounds;
    };
  const ScaleSpec scales[] = {
    {"1k",  1000,  3, 15},
    {"10k", 10000, 2,  7},
    };

  for(const auto& s : scales) {
    // Non-placed world: lookup + non-placed take_item.
    {
      auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
      auto* world  = session->world();
      CHECK(world != nullptr);
      if(world == nullptr)
        return;

      auto& wobj = WorldTakeItemContract::wobj(*world);
      std::vector<Item*> items;
      populateBenchmarkItems(*world, s.count, false, items);
      CHECK(wobj.itmCount() == s.count && items.size() == s.count);
      if(items.size() != s.count)
        return;

      const size_t bladeSym = resolveSymbol(*world, "empty_game:traveler_blade");
      Item missItem(*world, bladeSym, Item::T_Inventory);
      runLookupBench(s.label, wobj, items, missItem);
      runTakeItemBench(s.label, "non_placed", *world, wobj, items, false);
    }

    // Placed world: placed take_item (isolates preserved placedItems scan vs removed itemArr scan).
    {
      auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
      auto* world  = session->world();
      CHECK(world != nullptr);
      if(world == nullptr)
        return;

      auto& wobj = WorldTakeItemContract::wobj(*world);
      std::vector<Item*> items;
      populateBenchmarkItems(*world, s.count, true, items);
      CHECK(wobj.itmCount() == s.count && items.size() == s.count);
      if(items.size() != s.count)
        return;

      runTakeItemBench(s.label, "placed", *world, wobj, items, true);
    }

    runAddAndLoadBench(gothic, s.label, s.count, s.addWarmup, s.addRounds);
    }
  }

} // namespace

int main() {
  const fs::path     repoRoot(MODKIT_REPO_ROOT);
  const TempDirGuard tmpGuard{fs::temp_directory_path() / "gothic_world_take_item_contract"};

  try {
    prepareStandalonePackage(repoRoot, tmpGuard.path);

    const std::string gameArg = tmpGuard.path.string();
    const std::string coreArg = (repoRoot / "assets" / "engine-core").string();
    const char*       argv[]  = {
      "gothic-world-take-item-contract",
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

    testLayoutAndBijection(gothic);
    testFirstMiddleLastSlotTakeItem(gothic);
    testPlacedCellsAndDynamics(gothic);
    testChainedRemovalsAndInterleaved(gothic);
    testRepeatedUnregisteredAndForeignItems(gothic);
    testTransferReinsertAndMoveSemantics(gothic);
    testSaveLoadCallbackOrderingAndTeardown(gothic);
    runScaleBenchmarks(gothic);
    }
  catch(const std::exception& e) {
    std::fprintf(stderr, "UNCAUGHT EXCEPTION: %s\n", e.what());
    ++failCount;
    }

  if(failCount != 0) {
    std::fprintf(stderr, "gothic-world-take-item-contract: %d failure(s)\n", failCount);
    return 1;
    }
  std::printf("gothic-world-take-item-contract: ALL PASSED\n");
  return 0;
  }
