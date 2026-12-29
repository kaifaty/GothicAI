// Headless contract test, error-preservation check, and paired before/after
// benchmarks for WorldObjects::loadPlacedItems() (zero Gothic II assets,
// zero GPU/window).

#include "commandline.h"
#include "game/gamerules.h"
#include "game/gamesession.h"
#include "game/savegameheader.h"
#include "game/serialize.h"
#include "game/physicssave.h"
#include "gothic.h"
#include "modkit/contentregistry.h"
#include "modkit/modhost.h"
#include "resources.h"
#include "world/entitysimulation.h"
#include "world/objects/interactive.h"
#include "world/objects/item.h"
#include "world/world.h"
#include "world/worldobjects.h"
#include "worldchunks.h"
#include "worlddata.h"
#include "worldentities.h"

#include <Tempest/MemReader>
#include <Tempest/MemWriter>
#include <Tempest/Pixmap>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

struct WorldPlacedItemsLoadContract final {
  using PlacedItemsLoadProbe = WorldObjects::PlacedItemsLoadProbe;
  using PlacedItem           = WorldObjects::PlacedItem;
  using BindComponentsProbe  = World::BindComponentsProbe;
  using BspTreeState         = World::BspTreeState;

  static WorldObjects& wobj(World& w) noexcept { return w.wobj(); }
  static const WorldObjects& wobj(const World& w) noexcept { return w.wobj(); }

  static BindComponentsProbe* bindComponentsProbe(const World& w) noexcept {
    return w.bindComponentsProbe;
    }
  static void setBindComponentsProbe(const World& w, BindComponentsProbe* probe) noexcept {
    w.bindComponentsProbe = probe;
    }

  static bool bindComponentsBypass(const World& w) noexcept {
    return w.bindComponentsBypass;
    }
  static void setBindComponentsBypass(const World& w, bool bypass) noexcept {
    w.bindComponentsBypass = bypass;
    }

  static void bindComponents(World& w, Serialize* saved) {
    w.bindComponents(saved);
    }

  static BspTreeState& bsp(World& w) noexcept { return w.bsp; }
  static const BspTreeState& bsp(const World& w) noexcept { return w.bsp; }
  static void buildBspSectorLookup(World& w) { w.buildBspSectorLookup(); }
  static std::string_view roomAt(World& w, const asset::BspNode& node) {
    return w.roomAt(node);
    }

  static std::vector<PlacedItem>& placedItems(WorldObjects& wo) noexcept {
    return wo.placedItems;
    }
  static const std::vector<PlacedItem>& placedItems(const WorldObjects& wo) noexcept {
    return wo.placedItems;
    }

  static std::vector<std::unique_ptr<Item>>& itemArr(WorldObjects& wo) noexcept {
    return wo.itemArr;
    }
  static const std::vector<std::unique_ptr<Item>>& itemArr(const WorldObjects& wo) noexcept {
    return wo.itemArr;
    }

  static bool placedItemCellsDirty(const WorldObjects& wo) noexcept {
    return wo.placedItemCellsDirty;
    }
  static void setPlacedItemCellsDirty(WorldObjects& wo, bool dirty) noexcept {
    wo.placedItemCellsDirty = dirty;
    }

  static PlacedItemsLoadProbe* placedItemsLoadProbe(const WorldObjects& wo) noexcept {
    return wo.placedItemsLoadProbe;
    }
  static void setPlacedItemsLoadProbe(const WorldObjects& wo, PlacedItemsLoadProbe* probe) noexcept {
    wo.placedItemsLoadProbe = probe;
    }

  static bool placedItemsLoadBypass(const WorldObjects& wo) noexcept {
    return wo.placedItemsLoadBypass;
    }
  static void setPlacedItemsLoadBypass(const WorldObjects& wo, bool bypass) noexcept {
    wo.placedItemsLoadBypass = bypass;
    }

  static void savePlacedItems(const WorldObjects& wo, Serialize& fout) {
    wo.savePlacedItems(fout);
    }
  static void loadPlacedItems(WorldObjects& wo, Serialize& fin) {
    wo.loadPlacedItems(fin);
    }

  static uint32_t itemPlacedZenId(const Item& item) noexcept {
    return item.placedZenId;
    }
  static void setItemPlacedZenId(Item& item, uint32_t zenId) noexcept {
    item.placedZenId = zenId;
    }

  static bool itemPlacedAllowed(const Item& item) noexcept {
    return item.placedAllowed;
    }
  static void setItemPlacedAllowed(Item& item, bool allowed) noexcept {
    item.placedAllowed = allowed;
    }
  };

namespace {

using Clock = std::chrono::steady_clock;

constexpr uint32_t kPlacedItemsMagic  = 0x314c4950u;
constexpr uint16_t kPlacedItemsSchema = 2u;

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

struct PlacedItemsLoadProbeGuard final {
  const WorldObjects&                         wobj;
  WorldPlacedItemsLoadContract::PlacedItemsLoadProbe probe;

  explicit PlacedItemsLoadProbeGuard(const WorldObjects& wo) noexcept : wobj(wo) {
    WorldPlacedItemsLoadContract::setPlacedItemsLoadProbe(wobj, &probe);
    }
  ~PlacedItemsLoadProbeGuard() noexcept {
    WorldPlacedItemsLoadContract::setPlacedItemsLoadProbe(wobj, nullptr);
    }
  PlacedItemsLoadProbeGuard(const PlacedItemsLoadProbeGuard&)            = delete;
  PlacedItemsLoadProbeGuard& operator=(const PlacedItemsLoadProbeGuard&) = delete;
  };

struct PlacedItemsLoadBypassGuard final {
  const WorldObjects& wobj;
  bool                prev = false;

  PlacedItemsLoadBypassGuard(const WorldObjects& wo, bool bypass) noexcept
    : wobj(wo), prev(WorldPlacedItemsLoadContract::placedItemsLoadBypass(wo)) {
    WorldPlacedItemsLoadContract::setPlacedItemsLoadBypass(wobj, bypass);
    }
  ~PlacedItemsLoadBypassGuard() noexcept {
    WorldPlacedItemsLoadContract::setPlacedItemsLoadBypass(wobj, prev);
    }
  PlacedItemsLoadBypassGuard(const PlacedItemsLoadBypassGuard&)            = delete;
  PlacedItemsLoadBypassGuard& operator=(const PlacedItemsLoadBypassGuard&) = delete;
  };

struct BindComponentsProbeGuard final {
  const World&                                       world;
  WorldPlacedItemsLoadContract::BindComponentsProbe  probe;

  explicit BindComponentsProbeGuard(const World& w) noexcept : world(w) {
    WorldPlacedItemsLoadContract::setBindComponentsProbe(world, &probe);
    }
  ~BindComponentsProbeGuard() noexcept {
    WorldPlacedItemsLoadContract::setBindComponentsProbe(world, nullptr);
    }
  BindComponentsProbeGuard(const BindComponentsProbeGuard&)            = delete;
  BindComponentsProbeGuard& operator=(const BindComponentsProbeGuard&) = delete;
  };

struct BindComponentsBypassGuard final {
  const World& world;
  bool         prev = false;

  BindComponentsBypassGuard(const World& w, bool bypass) noexcept
    : world(w), prev(WorldPlacedItemsLoadContract::bindComponentsBypass(w)) {
    WorldPlacedItemsLoadContract::setBindComponentsBypass(world, bypass);
    }
  ~BindComponentsBypassGuard() noexcept {
    WorldPlacedItemsLoadContract::setBindComponentsBypass(world, prev);
    }
  BindComponentsBypassGuard(const BindComponentsBypassGuard&)            = delete;
  BindComponentsBypassGuard& operator=(const BindComponentsBypassGuard&) = delete;
  };

struct BspTreeStateGuard final {
  World&                                     world;
  WorldPlacedItemsLoadContract::BspTreeState saved;

  explicit BspTreeStateGuard(World& w)
    : world(w), saved(std::move(WorldPlacedItemsLoadContract::bsp(w))) {
    }
  ~BspTreeStateGuard() {
    WorldPlacedItemsLoadContract::bsp(world) = std::move(saved);
    }
  BspTreeStateGuard(const BspTreeStateGuard&)            = delete;
  BspTreeStateGuard& operator=(const BspTreeStateGuard&) = delete;
  };

void writeTextFile(const fs::path& path, std::string_view content) {
  std::error_code ec;
  fs::create_directories(path.parent_path(), ec);
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if(!out)
    throw std::runtime_error("cannot open file for write: " + path.string());
  out.write(content.data(), static_cast<std::streamsize>(content.size()));
  if(!out)
    throw std::runtime_error("failed writing file: " + path.string());
  }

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

struct PlacedPair final {
  uint32_t index = 0;
  uint32_t zenId = 0;
  };

std::vector<uint8_t> buildPlacedItemsArchive(std::string_view entryWorld,
                                             uint32_t magic,
                                             uint16_t schema,
                                             std::string_view headerWorld,
                                             uint32_t total,
                                             uint32_t count,
                                             const std::vector<PlacedPair>& pairs) {
  std::vector<uint8_t> out;
  {
    Tempest::MemWriter writer(out);
    Serialize          fout(writer);
    fout.setEntry("worlds/", entryWorld, "/placed-items");
    fout.write(magic, schema, headerWorld, total, count);
    for(const auto& p : pairs)
      fout.write(p.index, WorldEntities::Key::placed(entryWorld,"fixture",std::to_string(p.zenId)).path);
  }
  return out;
  }

void resetWorldItemsForPlacedLoad(World& world) {
  auto& wo     = WorldPlacedItemsLoadContract::wobj(world);
  auto& placed = WorldPlacedItemsLoadContract::placedItems(wo);
  auto& items  = WorldPlacedItemsLoadContract::itemArr(wo);
  for(auto& src : placed)
    src.item = nullptr;
  for(auto& it : items) {
    WorldPlacedItemsLoadContract::setItemPlacedZenId(*it, uint32_t(-1));
    WorldPlacedItemsLoadContract::setItemPlacedAllowed(*it, true);
    }
  WorldPlacedItemsLoadContract::setPlacedItemCellsDirty(wo, false);
  }

struct PlacedStateSnapshot final {
  std::vector<ptrdiff_t> placedItemIndices;
  std::vector<uint32_t>  itemZenIds;
  std::vector<bool>      itemAllowed;
  bool                   cellsDirty = false;
  };

PlacedStateSnapshot capturePlacedState(const WorldObjects& wo) {
  const auto& placed = WorldPlacedItemsLoadContract::placedItems(wo);
  const auto& items  = WorldPlacedItemsLoadContract::itemArr(wo);

  std::unordered_map<const Item*, ptrdiff_t> ptrToIdx;
  ptrToIdx.reserve(items.size());
  for(size_t i = 0; i < items.size(); ++i)
    ptrToIdx.emplace(items[i].get(), ptrdiff_t(i));

  PlacedStateSnapshot snap;
  snap.placedItemIndices.reserve(placed.size());
  for(const auto& src : placed) {
    if(src.item == nullptr) {
      snap.placedItemIndices.push_back(-1);
      } else {
      const auto it = ptrToIdx.find(src.item);
      snap.placedItemIndices.push_back(it != ptrToIdx.end() ? it->second : ptrdiff_t(-2));
      }
    }

  snap.itemZenIds.reserve(items.size());
  snap.itemAllowed.reserve(items.size());
  for(const auto& it : items) {
    snap.itemZenIds.push_back(WorldPlacedItemsLoadContract::itemPlacedZenId(*it));
    snap.itemAllowed.push_back(WorldPlacedItemsLoadContract::itemPlacedAllowed(*it));
    }

  snap.cellsDirty = WorldPlacedItemsLoadContract::placedItemCellsDirty(wo);
  return snap;
  }

struct LoadOutcome final {
  bool                threw = false;
  std::string         what;
  PlacedStateSnapshot snapshot;
  WorldPlacedItemsLoadContract::PlacedItemsLoadProbe probe{};
  };

LoadOutcome runPlacedLoadOnce(World& world, const std::vector<uint8_t>& archiveBytes, bool bypass) {
  resetWorldItemsForPlacedLoad(world);
  auto&       wo = WorldPlacedItemsLoadContract::wobj(world);
  LoadOutcome out;
  {
    PlacedItemsLoadBypassGuard bypassGuard(wo, bypass);
    PlacedItemsLoadProbeGuard  probeGuard(wo);
    Tempest::MemReader         reader(archiveBytes);
    Serialize                  fin(reader);
    fin.setContext(&world);
    try {
      WorldPlacedItemsLoadContract::loadPlacedItems(wo, fin);
      }
    catch(const std::runtime_error& e) {
      out.threw = true;
      out.what  = e.what();
      }
    catch(...) {
      out.threw = true;
      out.what  = "<non-runtime_error>";
      }
    out.probe = probeGuard.probe;
  }
  out.snapshot = capturePlacedState(wo);
  return out;
  }

void checkRejectionParity(World& world,
                          const std::vector<uint8_t>& archiveBytes,
                          std::string_view expectedWhat,
                          const std::vector<std::pair<size_t, size_t>>& expectedLinks,
                          bool expectZeroIndexBuild = false) {
  const LoadOutcome indexed = runPlacedLoadOnce(world, archiveBytes, false);
  const LoadOutcome linear  = runPlacedLoadOnce(world, archiveBytes, true);

  CHECK(indexed.threw);
  CHECK(linear.threw);
  CHECK(indexed.what == expectedWhat);
  CHECK(linear.what == expectedWhat);
  CHECK(indexed.what == linear.what);
  CHECK(indexed.snapshot.placedItemIndices == linear.snapshot.placedItemIndices);
  CHECK(indexed.snapshot.itemZenIds == linear.snapshot.itemZenIds);
  CHECK(indexed.snapshot.itemAllowed == linear.snapshot.itemAllowed);
  CHECK(!indexed.snapshot.cellsDirty);
  CHECK(!linear.snapshot.cellsDirty);

  if(expectZeroIndexBuild) {
    CHECK(indexed.probe.indexBuilds == 0);
    CHECK(indexed.probe.indexBytes == 0);
    CHECK(indexed.probe.indexCap == 0);
    }

  const auto& placed = WorldPlacedItemsLoadContract::placedItems(WorldPlacedItemsLoadContract::wobj(world));
  const auto& items  = WorldPlacedItemsLoadContract::itemArr(WorldPlacedItemsLoadContract::wobj(world));
  size_t      linkedCount = 0;
  for(ptrdiff_t idx : indexed.snapshot.placedItemIndices) {
    if(idx >= 0)
      ++linkedCount;
    }
  CHECK(linkedCount == expectedLinks.size());
  for(const auto& [slot, itemIdx] : expectedLinks) {
    CHECK(slot < placed.size());
    CHECK(itemIdx < items.size());
    if(slot < placed.size() && itemIdx < items.size()) {
      CHECK(indexed.snapshot.placedItemIndices[slot] == ptrdiff_t(itemIdx));
      CHECK(indexed.snapshot.itemZenIds[itemIdx] == placed[slot].zenId);
      CHECK(indexed.snapshot.itemAllowed[itemIdx] == placed[slot].validation.enabled);
      }
    }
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
  const size_t n = samplesUs.size();
  stats.medianUs = (n % 2 == 1) ? samplesUs[n / 2] : 0.5 * (samplesUs[n / 2 - 1] + samplesUs[n / 2]);
  const size_t p95Idx = std::min((n * 95) / 100, n - 1);
  stats.p95Us         = samplesUs[p95Idx];
  return stats;
  }

TimingStats summarizeTimingsMs(std::vector<double>& samplesMs) {
  std::vector<double> us;
  us.reserve(samplesMs.size());
  for(double ms : samplesMs)
    us.push_back(ms * 1000.0);
  return summarizeTimingsUs(us);
  }

void populateSyntheticPlacedWorld(World& world, size_t count, uint32_t baseZenId = 1000u) {
  for(size_t i = 0; i < count; ++i) {
    const std::string_view inst = (i % 2 == 0) ? "empty_game:traveler_blade" : "empty_game:meadow_herb";
    const float            x    = 100.f + float(i % 64) * 35.f;
    const float            z    = 100.f + float(i / 64) * 35.f;
    Item*                  it   = placeItem(world,baseZenId + uint32_t(i), inst, x, 50.f, z);
    CHECK(it != nullptr);
    if(it == nullptr)
      return;
    }
  auto& placed = WorldPlacedItemsLoadContract::placedItems(WorldPlacedItemsLoadContract::wobj(world));
  for(size_t i = 0; i < placed.size(); ++i)
    placed[i].validation.enabled = (i % 2 == 0);
  }

void reloadWorldFromSave(World& world, const std::vector<uint8_t>& saveBytes) {
  Tempest::MemReader reader(saveBytes);
  Serialize          fin(reader);
  const auto         hdr = SaveGameHeader::load(fin, nullptr);
  CHECK(hdr.isCompatible());
  world.load(fin);
  }

// 1. End-to-end save/load parity + count==0 GameSession round-trip.
void testEndToEndSaveLoadParity(Gothic& gothic) {
  constexpr size_t kAuthored = 16;

  auto populateSequence = [](World& w) {
    for(size_t i = 0; i < kAuthored; ++i) {
      const uint32_t         zenId = (i == 0) ? 0u : uint32_t(100u + i);
      const std::string_view inst  = (i % 2 == 0) ? "empty_game:traveler_blade" : "empty_game:meadow_herb";
      const float            x     = 120.f + float(i) * 40.f;
      const float            z     = float(i % 4) * 40.f;
      Item*                  it    = placeItem(w,zenId, inst, x, 50.f, z);
      CHECK(it != nullptr);
      }
    auto& placed = WorldPlacedItemsLoadContract::placedItems(WorldPlacedItemsLoadContract::wobj(w));
    CHECK(placed.size() == kAuthored);
    for(size_t i = 0; i < placed.size(); ++i)
      placed[i].validation.enabled = (i % 3 != 0);
    };

  std::vector<uint8_t> saveBytes;
  std::vector<Item*>   srcAdded;
  size_t               expectedItemArrSize = 0;
  {
    auto sessionSrc = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
    auto* wSrc = sessionSrc->world();
    CHECK(wSrc != nullptr);
    if(wSrc == nullptr)
      return;

    populateSequence(*wSrc);
    const auto& placedSrc = WorldPlacedItemsLoadContract::placedItems(WorldPlacedItemsLoadContract::wobj(*wSrc));
    srcAdded.reserve(placedSrc.size());
    for(const auto& p : placedSrc)
      srcAdded.push_back(p.item);

    // Move a subset of placed items (must still link by zenId on load).
    for(const size_t idx : {size_t(1), size_t(7), size_t(14)}) {
      const auto pos = srcAdded[idx]->position();
      srcAdded[idx]->setPosition(pos.x + 250.f, pos.y + 10.f, pos.z - 120.f);
      }

    // Remove a subset of placed items.
    for(const size_t idx : {size_t(2), size_t(5), size_t(11)})
      wSrc->removeItem(*srcAdded[idx]);

    // Add non-placed dynamic/world items (must remain unplaced after load).
    const size_t bladeSym = wSrc->rules().findSymbolIndex("empty_game:traveler_blade");
    const size_t herbSym  = wSrc->rules().findSymbolIndex("empty_game:meadow_herb");
    CHECK(bladeSym != size_t(-1) && herbSym != size_t(-1));
    Item* extraA = wSrc->addItem(bladeSym, Tempest::Vec3{800.f, 50.f, 800.f});
    Item* extraB = wSrc->addItem(herbSym, Tempest::Vec3{840.f, 50.f, 800.f});
    CHECK(extraA != nullptr && extraB != nullptr);

    expectedItemArrSize = WorldPlacedItemsLoadContract::itemArr(WorldPlacedItemsLoadContract::wobj(*wSrc)).size();
    CHECK(expectedItemArrSize == kAuthored - 3 + 2);

    Tempest::MemWriter writer(saveBytes);
    Serialize          fout(writer);
    Tempest::Pixmap    emptyThumb;
    sessionSrc->save(fout, "PlacedItems Parity Save", emptyThumb);
  }
  CHECK(!saveBytes.empty());

  auto sessionIndexed  = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto sessionBypassed = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* wIndexed       = sessionIndexed->world();
  auto* wBypassed      = sessionBypassed->world();
  CHECK(wIndexed != nullptr && wBypassed != nullptr);
  if(wIndexed == nullptr || wBypassed == nullptr)
    return;

  populateSequence(*wIndexed);
  populateSequence(*wBypassed);

  auto& woIndexed  = WorldPlacedItemsLoadContract::wobj(*wIndexed);
  auto& woBypassed = WorldPlacedItemsLoadContract::wobj(*wBypassed);

  PlacedStateSnapshot snapIndexed;
  PlacedStateSnapshot snapBypassed;
  {
    PlacedItemsLoadProbeGuard probeGuard(woIndexed);
    reloadWorldFromSave(*wIndexed, saveBytes);
    CHECK(probeGuard.probe.indexBuilds == 1);
    CHECK(probeGuard.probe.indexBytes > 0);
    snapIndexed = capturePlacedState(woIndexed);
  }
  {
    PlacedItemsLoadBypassGuard bypassGuard(woBypassed, true);
    PlacedItemsLoadProbeGuard  probeGuard(woBypassed);
    reloadWorldFromSave(*wBypassed, saveBytes);
    CHECK(probeGuard.probe.indexBuilds == 0);
    CHECK(probeGuard.probe.indexBytes == 0);
    CHECK(probeGuard.probe.linkedNodes == kAuthored - 3);
    snapBypassed = capturePlacedState(woBypassed);
  }

  CHECK(WorldPlacedItemsLoadContract::itemArr(woIndexed).size() == expectedItemArrSize);
  CHECK(WorldPlacedItemsLoadContract::itemArr(woBypassed).size() == expectedItemArrSize);
  CHECK(snapIndexed.placedItemIndices == snapBypassed.placedItemIndices);
  CHECK(snapIndexed.itemZenIds == snapBypassed.itemZenIds);
  CHECK(snapIndexed.itemAllowed == snapBypassed.itemAllowed);
  CHECK(snapIndexed.cellsDirty);
  CHECK(snapBypassed.cellsDirty);

  const auto& placedIdx = WorldPlacedItemsLoadContract::placedItems(woIndexed);
  const auto& placedByp = WorldPlacedItemsLoadContract::placedItems(woBypassed);
  const auto& itemsIdx  = WorldPlacedItemsLoadContract::itemArr(woIndexed);
  const auto& itemsByp  = WorldPlacedItemsLoadContract::itemArr(woBypassed);

  size_t linkedCount = 0;
  for(size_t i = 0; i < kAuthored; ++i) {
    const bool expectRemoved = (i == 2 || i == 5 || i == 11);
    if(expectRemoved) {
      CHECK(placedIdx[i].item == nullptr);
      CHECK(placedByp[i].item == nullptr);
      } else {
      ++linkedCount;
      CHECK(placedIdx[i].item != nullptr);
      CHECK(placedByp[i].item != nullptr);
      if(placedIdx[i].item != nullptr && placedByp[i].item != nullptr) {
        CHECK(placedIdx[i].item->placedItemZenId() == placedIdx[i].zenId);
        CHECK(placedByp[i].item->placedItemZenId() == placedByp[i].zenId);
        CHECK(placedIdx[i].item->clsId() == placedIdx[i].instance);
        CHECK(placedByp[i].item->clsId() == placedByp[i].instance);
        CHECK(WorldPlacedItemsLoadContract::itemPlacedAllowed(*placedIdx[i].item) == placedIdx[i].validation.enabled);
        CHECK(WorldPlacedItemsLoadContract::itemPlacedAllowed(*placedByp[i].item) == placedByp[i].validation.enabled);
        }
      }
    }
  CHECK(linkedCount == kAuthored - 3);

  // Moved items remain linked and preserve their moved position.
  for(const size_t idx : {size_t(1), size_t(7), size_t(14)}) {
    CHECK(placedIdx[idx].item != nullptr);
    if(placedIdx[idx].item != nullptr) {
      const float expectedX = 120.f + float(idx) * 40.f + 250.f;
      CHECK(std::abs(placedIdx[idx].item->position().x - expectedX) < 1e-3f);
      }
    }

  // Non-placed items stay unplaced.
  size_t nonPlacedCount = 0;
  for(size_t j = 0; j < itemsIdx.size(); ++j) {
    if(WorldPlacedItemsLoadContract::itemPlacedZenId(*itemsIdx[j]) == uint32_t(-1)) {
      ++nonPlacedCount;
      CHECK(!itemsIdx[j]->isPlacedItem());
      CHECK(!itemsByp[j]->isPlacedItem());
      }
    }
  CHECK(nonPlacedCount == 2);

  // GameSession(fin, ...) round-trip for count == 0 save (with 2 non-placed items).
  std::vector<uint8_t> emptyPlacedSaveBytes;
  {
    auto sessionZero = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
    auto* wZero = sessionZero->world();
    CHECK(wZero != nullptr);
    if(wZero == nullptr)
      return;
    const size_t bladeSym = wZero->rules().findSymbolIndex("empty_game:traveler_blade");
    const size_t herbSym  = wZero->rules().findSymbolIndex("empty_game:meadow_herb");
    CHECK(wZero->addItem(bladeSym, Tempest::Vec3{10.f, 50.f, 10.f}) != nullptr);
    CHECK(wZero->addItem(herbSym, Tempest::Vec3{20.f, 50.f, 20.f}) != nullptr);

    Tempest::MemWriter writer(emptyPlacedSaveBytes);
    Serialize          fout(writer);
    Tempest::Pixmap    emptyThumb;
    sessionZero->save(fout, "PlacedItems Count Zero RoundTrip", emptyThumb);
  }
  {
    Tempest::MemReader reader(emptyPlacedSaveBytes);
    Serialize          fin(reader);
    auto               reloaded = std::make_unique<GameSession>(fin, gothic.createStandaloneRules());
    auto*              rw       = reloaded->world();
    CHECK(rw != nullptr);
    if(rw != nullptr) {
      auto& rwo = WorldPlacedItemsLoadContract::wobj(*rw);
      CHECK(WorldPlacedItemsLoadContract::placedItems(rwo).empty());
      CHECK(WorldPlacedItemsLoadContract::itemArr(rwo).size() == 2);
      for(const auto& it : WorldPlacedItemsLoadContract::itemArr(rwo))
        CHECK(!it->isPlacedItem());
      CHECK(WorldPlacedItemsLoadContract::placedItemCellsDirty(rwo));
      }
  }
  }

// 2. count == 0 behavior (header checked, zero index builds, cellsDirty = true).
void testCountZeroBehavior(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* world  = session->world();
  CHECK(world != nullptr);
  if(world == nullptr)
    return;

  populateSyntheticPlacedWorld(*world, 32, 500u);
  auto& wo = WorldPlacedItemsLoadContract::wobj(*world);
  const uint32_t total = uint32_t(WorldPlacedItemsLoadContract::itemArr(wo).size());
  CHECK(total == 32);

  const auto archive = buildPlacedItemsArchive(world->name(), kPlacedItemsMagic, kPlacedItemsSchema,
                                               world->name(), total, 0u, {});

  const LoadOutcome indexed = runPlacedLoadOnce(*world, archive, false);
  const LoadOutcome linear  = runPlacedLoadOnce(*world, archive, true);

  CHECK(!indexed.threw);
  CHECK(!linear.threw);
  CHECK(indexed.probe.indexBuilds == 0);
  CHECK(indexed.probe.indexBytes == 0);
  CHECK(indexed.probe.indexCap == 0);
  CHECK(indexed.probe.buildSteps == 0);
  CHECK(indexed.probe.lookupSteps == 0);
  CHECK(indexed.probe.searchSteps == 0);
  CHECK(indexed.snapshot.cellsDirty);
  CHECK(linear.snapshot.cellsDirty);
  CHECK(indexed.snapshot.placedItemIndices == linear.snapshot.placedItemIndices);
  for(ptrdiff_t idx : indexed.snapshot.placedItemIndices)
    CHECK(idx == -1);

  // Bad header with count == 0 must still fail before early return.
  {
    const auto badMagic0 = buildPlacedItemsArchive(world->name(), 0xDEADBEEFu, kPlacedItemsSchema,
                                                   world->name(), total, 0u, {});
    checkRejectionParity(*world, badMagic0, "Invalid placed item save header", {}, true);

    const auto badSchema0 = buildPlacedItemsArchive(world->name(), kPlacedItemsMagic, 1u,
                                                    world->name(), total, 0u, {});
    checkRejectionParity(*world, badSchema0, "Invalid placed item save header", {}, true);

    const auto badTotal0 = buildPlacedItemsArchive(world->name(), kPlacedItemsMagic, kPlacedItemsSchema,
                                                   world->name(), total + 1u, 0u, {});
    checkRejectionParity(*world, badTotal0, "Invalid placed item save header", {}, true);

    const auto badWorld0 = buildPlacedItemsArchive(world->name(), kPlacedItemsMagic, kPlacedItemsSchema,
                                                   "OTHERWORLD.ZEN", total, 0u, {});
    checkRejectionParity(*world, badWorld0, "Invalid placed item save header", {}, true);
  }
  }

// 3. count > 0 with placedItems.empty().
void testCountPositiveEmptyPlacedItems(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* world  = session->world();
  CHECK(world != nullptr);
  if(world == nullptr)
    return;

  const size_t bladeSym = world->rules().findSymbolIndex("empty_game:traveler_blade");
  CHECK(world->addItem(bladeSym, Tempest::Vec3{10.f, 50.f, 10.f}) != nullptr);
  CHECK(world->addItem(bladeSym, Tempest::Vec3{20.f, 50.f, 20.f}) != nullptr);

  auto& wo = WorldPlacedItemsLoadContract::wobj(*world);
  CHECK(WorldPlacedItemsLoadContract::placedItems(wo).empty());
  CHECK(WorldPlacedItemsLoadContract::itemArr(wo).size() == 2);

  // index >= total -> "Invalid placed item save identity"
  {
    const auto archive = buildPlacedItemsArchive(world->name(), kPlacedItemsMagic, kPlacedItemsSchema,
                                                 world->name(), 2u, 1u, {{2u, 10u}});
    checkRejectionParity(*world, archive, "Invalid placed item save identity", {}, true);
  }

  // index < total with empty placedItems -> "Unknown placed item save identity"
  {
    const auto archive = buildPlacedItemsArchive(world->name(), kPlacedItemsMagic, kPlacedItemsSchema,
                                                 world->name(), 2u, 1u, {{0u, 10u}});
    checkRejectionParity(*world, archive, "Unknown placed item save identity", {}, true);
  }
  }

// 4. Duplicate authored zenId in placedItems.
void testDuplicateAuthoredZenId(Gothic& gothic) {
  // 4a. Matching first slot (both slots same class, different validation.enabled): links first slot.
  {
    auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
    auto* world  = session->world();
    CHECK(world != nullptr);
    if(world == nullptr)
      return;

    placeItem(*world,10u, "empty_game:traveler_blade", 10.f, 50.f, 0.f);
    placeItem(*world,777u, "empty_game:traveler_blade", 20.f, 50.f, 0.f);
    placeItem(*world,20u, "empty_game:meadow_herb", 30.f, 50.f, 0.f);
    placeItem(*world,777u, "empty_game:traveler_blade", 40.f, 50.f, 0.f);

    auto& wo     = WorldPlacedItemsLoadContract::wobj(*world);
    auto& placed = WorldPlacedItemsLoadContract::placedItems(wo);
    placed[0].validation.enabled = true;
    placed[1].validation.enabled = false;
    placed[2].validation.enabled = true;
    placed[3].validation.enabled = true;

    const auto archive = buildPlacedItemsArchive(world->name(), kPlacedItemsMagic, kPlacedItemsSchema,
                                                 world->name(), 4u, 1u, {{1u, 777u}});

    const LoadOutcome indexed = runPlacedLoadOnce(*world, archive, false);
    const LoadOutcome linear  = runPlacedLoadOnce(*world, archive, true);

    CHECK(!indexed.threw);
    CHECK(!linear.threw);
    CHECK(indexed.snapshot.placedItemIndices == linear.snapshot.placedItemIndices);
    CHECK(indexed.snapshot.itemZenIds == linear.snapshot.itemZenIds);
    CHECK(indexed.snapshot.itemAllowed == linear.snapshot.itemAllowed);
    CHECK(indexed.snapshot.cellsDirty && linear.snapshot.cellsDirty);
    CHECK(indexed.snapshot.placedItemIndices[1] == 1);
    CHECK(indexed.snapshot.placedItemIndices[3] == -1);
    CHECK(indexed.snapshot.itemAllowed[1] == false);
  }

  // 4b. Mismatched first slot, matching second slot: BOTH must throw "Unknown placed item save identity".
  {
    auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
    auto* world  = session->world();
    CHECK(world != nullptr);
    if(world == nullptr)
      return;

    placeItem(*world,10u, "empty_game:traveler_blade", 10.f, 50.f, 0.f);
    placeItem(*world,777u, "empty_game:meadow_herb", 20.f, 50.f, 0.f);    // first: herb (mismatch!)
    placeItem(*world,20u, "empty_game:meadow_herb", 30.f, 50.f, 0.f);
    placeItem(*world,777u, "empty_game:traveler_blade", 40.f, 50.f, 0.f); // second: blade (matches item 3)

    // Fail at iteration k = 0.
    {
      const auto archive = buildPlacedItemsArchive(world->name(), kPlacedItemsMagic, kPlacedItemsSchema,
                                                   world->name(), 4u, 1u, {{3u, 777u}});
      checkRejectionParity(*world, archive, "Unknown placed item save identity", {});
    }

    // Fail at iteration k = 1 after iteration 0 links slot 0 -> item 0.
    {
      const auto archive = buildPlacedItemsArchive(world->name(), kPlacedItemsMagic, kPlacedItemsSchema,
                                                   world->name(), 4u, 2u, {{0u, 10u}, {3u, 777u}});
      checkRejectionParity(*world, archive, "Unknown placed item save identity", {{0u, 0u}});
    }
  }

  // 4c. High-duplicate placedItems stress (64 authored entries sharing zenId == 888u).
  {
    constexpr size_t kDupSlots = 64;
    auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
    auto* world  = session->world();
    CHECK(world != nullptr);
    if(world == nullptr)
      return;

    for(size_t i = 0; i < kDupSlots; ++i) {
      const std::string_view inst = (i == 0 || (i % 2 == 0))
                                        ? "empty_game:traveler_blade"
                                        : "empty_game:meadow_herb";
      placeItem(*world,888u, inst, float(i) * 10.f, 50.f, 0.f);
      }

    auto& wo     = WorldPlacedItemsLoadContract::wobj(*world);
    auto& placed = WorldPlacedItemsLoadContract::placedItems(wo);
    CHECK(placed.size() == kDupSlots);
    placed[0].validation.enabled = false;
    for(size_t i = 1; i < kDupSlots; ++i)
      placed[i].validation.enabled = true;

    // Saved item 0 is traveler_blade (matches slot 0): links slot 0, leaves 1..63 nullptr.
    {
      const auto archive = buildPlacedItemsArchive(world->name(), kPlacedItemsMagic, kPlacedItemsSchema,
                                                   world->name(), uint32_t(kDupSlots), 1u, {{0u, 888u}});
      const LoadOutcome indexed = runPlacedLoadOnce(*world, archive, false);
      const LoadOutcome linear  = runPlacedLoadOnce(*world, archive, true);
      CHECK(!indexed.threw);
      CHECK(!linear.threw);
      CHECK(indexed.snapshot.placedItemIndices == linear.snapshot.placedItemIndices);
      CHECK(indexed.snapshot.itemZenIds == linear.snapshot.itemZenIds);
      CHECK(indexed.snapshot.itemAllowed == linear.snapshot.itemAllowed);
      CHECK(indexed.snapshot.cellsDirty && linear.snapshot.cellsDirty);
      CHECK(indexed.snapshot.placedItemIndices[0] == 0);
      CHECK(indexed.snapshot.itemAllowed[0] == false);
      for(size_t i = 1; i < kDupSlots; ++i)
        CHECK(indexed.snapshot.placedItemIndices[i] == -1);
    }

    // Slot 0 has meadow_herb while slots 1..63 have traveler_blade; saved item 2 is traveler_blade -> must fail.
    const size_t bladeSym = world->rules().findSymbolIndex("empty_game:traveler_blade");
    const size_t herbSym  = world->rules().findSymbolIndex("empty_game:meadow_herb");
    CHECK(bladeSym != size_t(-1) && herbSym != size_t(-1));
    placed[0].instance = herbSym;
    for(size_t i = 1; i < kDupSlots; ++i)
      placed[i].instance = bladeSym;

    const auto mismatchArchive = buildPlacedItemsArchive(world->name(), kPlacedItemsMagic, kPlacedItemsSchema,
                                                         world->name(), uint32_t(kDupSlots), 1u, {{2u, 888u}});
    checkRejectionParity(*world, mismatchArchive, "Unknown placed item save identity", {});
  }
  }

// 5. All invalid-data rejections and mid-loop partial side-effect equivalence.
void testInvalidDataRejections(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* world  = session->world();
  CHECK(world != nullptr);
  if(world == nullptr)
    return;

  // Slots 0..5: alternating blade / herb.
  placeItem(*world,10u, "empty_game:traveler_blade", 10.f, 50.f, 0.f);
  placeItem(*world,11u, "empty_game:meadow_herb", 20.f, 50.f, 0.f);
  placeItem(*world,12u, "empty_game:traveler_blade", 30.f, 50.f, 0.f);
  placeItem(*world,13u, "empty_game:meadow_herb", 40.f, 50.f, 0.f);
  placeItem(*world,14u, "empty_game:traveler_blade", 50.f, 50.f, 0.f);
  placeItem(*world,15u, "empty_game:meadow_herb", 60.f, 50.f, 0.f);

  auto& wo     = WorldPlacedItemsLoadContract::wobj(*world);
  auto& placed = WorldPlacedItemsLoadContract::placedItems(wo);
  for(size_t i = 0; i < placed.size(); ++i)
    placed[i].validation.enabled = (i % 2 == 0);
  const uint32_t total = uint32_t(WorldPlacedItemsLoadContract::itemArr(wo).size());
  CHECK(total == 6u);

  // Bad header cases -> "Invalid placed item save header" (0 index builds, 0 links).
  {
    const auto badMagic = buildPlacedItemsArchive(world->name(), 0xDEADBEEFu, kPlacedItemsSchema,
                                                  world->name(), total, 1u, {{0u, 10u}});
    checkRejectionParity(*world, badMagic, "Invalid placed item save header", {}, true);

    const auto badSchema0 = buildPlacedItemsArchive(world->name(), kPlacedItemsMagic, 0u,
                                                    world->name(), total, 1u, {{0u, 10u}});
    checkRejectionParity(*world, badSchema0, "Invalid placed item save header", {}, true);

    const auto badSchema1 = buildPlacedItemsArchive(world->name(), kPlacedItemsMagic, 1u,
                                                    world->name(), total, 1u, {{0u, 10u}});
    checkRejectionParity(*world, badSchema1, "Invalid placed item save header", {}, true);

    const auto badWorld = buildPlacedItemsArchive(world->name(), kPlacedItemsMagic, kPlacedItemsSchema,
                                                  "OTHERWORLD.ZEN", total, 1u, {{0u, 10u}});
    checkRejectionParity(*world, badWorld, "Invalid placed item save header", {}, true);

    const auto badTotalHi = buildPlacedItemsArchive(world->name(), kPlacedItemsMagic, kPlacedItemsSchema,
                                                    world->name(), total + 1u, 1u, {{0u, 10u}});
    checkRejectionParity(*world, badTotalHi, "Invalid placed item save header", {}, true);

    const auto badTotalLo = buildPlacedItemsArchive(world->name(), kPlacedItemsMagic, kPlacedItemsSchema,
                                                    world->name(), total - 1u, 1u, {{0u, 10u}});
    checkRejectionParity(*world, badTotalLo, "Invalid placed item save header", {}, true);

    const auto badCountGtTotal = buildPlacedItemsArchive(world->name(), kPlacedItemsMagic, kPlacedItemsSchema,
                                                         world->name(), total, total + 1u, {});
    checkRejectionParity(*world, badCountGtTotal, "Invalid placed item save header", {}, true);
  }

  // Truncated header -> "unable to read save-game file".
  {
    std::vector<uint8_t> truncHdr;
    {
      Tempest::MemWriter writer(truncHdr);
      Serialize          fout(writer);
      fout.setEntry("worlds/", world->name(), "/placed-items");
      fout.write(kPlacedItemsMagic);
    }
    checkRejectionParity(*world, truncHdr, "unable to read save-game file", {}, true);
  }

  // Mid-loop failures at k = 2 (iterations 0 -> (0,10), 1 -> (1,11) succeed and stay linked!).
  const std::vector<std::pair<size_t, size_t>> kTwoPrefixLinks = {{0u, 0u}, {1u, 1u}};

  // index >= total at i = 0 and at k = 2 -> "Invalid placed item save identity"
  {
    const auto idxOob0 = buildPlacedItemsArchive(world->name(), kPlacedItemsMagic, kPlacedItemsSchema,
                                                 world->name(), total, 1u, {{total, 10u}});
    checkRejectionParity(*world, idxOob0, "Invalid placed item save identity", {});

    const auto idxOob2 = buildPlacedItemsArchive(world->name(), kPlacedItemsMagic, kPlacedItemsSchema,
                                                 world->name(), total, 3u, {{0u, 10u}, {1u, 11u}, {total, 12u}});
    checkRejectionParity(*world, idxOob2, "Invalid placed item save identity", kTwoPrefixLinks);
  }

  // Non-increasing index (equal and decreasing) at k = 2 -> "Invalid placed item save identity"
  {
    const auto idxEqual = buildPlacedItemsArchive(world->name(), kPlacedItemsMagic, kPlacedItemsSchema,
                                                  world->name(), total, 3u, {{0u, 10u}, {2u, 12u}, {2u, 13u}});
    checkRejectionParity(*world, idxEqual, "Invalid placed item save identity", {{0u, 0u}, {2u, 2u}});

    const auto idxDecreasing = buildPlacedItemsArchive(world->name(), kPlacedItemsMagic, kPlacedItemsSchema,
                                                       world->name(), total, 3u, {{0u, 10u}, {3u, 13u}, {2u, 12u}});
    checkRejectionParity(*world, idxDecreasing, "Invalid placed item save identity", {{0u, 0u}, {3u, 3u}});
  }

  // Duplicate saved zenId at k = 2 -> "Invalid placed item save identity"
  {
    const auto dupSaved = buildPlacedItemsArchive(world->name(), kPlacedItemsMagic, kPlacedItemsSchema,
                                                  world->name(), total, 3u, {{0u, 10u}, {1u, 11u}, {2u, 10u}});
    checkRejectionParity(*world, dupSaved, "Invalid placed item save identity", kTwoPrefixLinks);
  }

  // Unknown zenId at k = 2 -> "Unknown placed item save identity"
  {
    const auto unknownZen = buildPlacedItemsArchive(world->name(), kPlacedItemsMagic, kPlacedItemsSchema,
                                                    world->name(), total, 3u, {{0u, 10u}, {1u, 11u}, {2u, 999999u}});
    checkRejectionParity(*world, unknownZen, "Unknown placed item save identity", kTwoPrefixLinks);
  }

  // Class mismatch at k = 2 (item 3 is herb, slot 2 is blade) -> "Unknown placed item save identity"
  {
    const auto clsMismatch = buildPlacedItemsArchive(world->name(), kPlacedItemsMagic, kPlacedItemsSchema,
                                                     world->name(), total, 3u, {{0u, 10u}, {1u, 11u}, {3u, 12u}});
    checkRejectionParity(*world, clsMismatch, "Unknown placed item save identity", kTwoPrefixLinks);
  }

  // Combined same-record fault precedence at k = 2 -> all must report "Invalid placed item save identity".
  {
    // (index == previous) + unknown zenId
    const auto eqIdxUnknownZen = buildPlacedItemsArchive(world->name(), kPlacedItemsMagic, kPlacedItemsSchema,
                                                         world->name(), total, 3u, {{0u, 10u}, {1u, 11u}, {1u, 999999u}});
    checkRejectionParity(*world, eqIdxUnknownZen, "Invalid placed item save identity", kTwoPrefixLinks);

    // (index < previous) + unknown zenId
    const auto ltIdxUnknownZen = buildPlacedItemsArchive(world->name(), kPlacedItemsMagic, kPlacedItemsSchema,
                                                         world->name(), total, 3u, {{0u, 10u}, {1u, 11u}, {0u, 999999u}});
    checkRejectionParity(*world, ltIdxUnknownZen, "Invalid placed item save identity", kTwoPrefixLinks);

    // (index >= total) + duplicate saved zenId
    const auto oobIdxDupZen = buildPlacedItemsArchive(world->name(), kPlacedItemsMagic, kPlacedItemsSchema,
                                                      world->name(), total, 3u, {{0u, 10u}, {1u, 11u}, {total, 10u}});
    checkRejectionParity(*world, oobIdxDupZen, "Invalid placed item save identity", kTwoPrefixLinks);

    // duplicate saved zenId + class mismatch (item 3 is herb, slot 0 is blade)
    const auto dupZenClsMismatch = buildPlacedItemsArchive(world->name(), kPlacedItemsMagic, kPlacedItemsSchema,
                                                           world->name(), total, 3u, {{0u, 10u}, {1u, 11u}, {3u, 10u}});
    checkRejectionParity(*world, dupZenClsMismatch, "Invalid placed item save identity", kTwoPrefixLinks);
  }

  // Stream EOF / short-read at k = 2 (missing 3rd pair and half-pair) -> "unable to read save-game file"
  {
    const auto eofMissingPair = buildPlacedItemsArchive(world->name(), kPlacedItemsMagic, kPlacedItemsSchema,
                                                        world->name(), total, 3u, {{0u, 10u}, {1u, 11u}});
    checkRejectionParity(*world, eofMissingPair, "unable to read save-game file", kTwoPrefixLinks);

    std::vector<uint8_t> eofHalfPair;
    {
      Tempest::MemWriter writer(eofHalfPair);
      Serialize          fout(writer);
      fout.setEntry("worlds/", world->name(), "/placed-items");
      fout.write(kPlacedItemsMagic, kPlacedItemsSchema, world->name(), total, uint32_t(3u));
      fout.write(uint32_t(0u), WorldEntities::Key::placed(world->name(),"fixture",std::to_string(10u)).path);
      fout.write(uint32_t(1u), WorldEntities::Key::placed(world->name(),"fixture",std::to_string(11u)).path);
      fout.write(uint32_t(2u)); // missing placement key
    }
    checkRejectionParity(*world, eofHalfPair, "unable to read save-game file", kTwoPrefixLinks);
  }
  }

// 6. Boundary zenId values (0 and uint32_t(-1)).
void testBoundaryZenIds(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* world  = session->world();
  CHECK(world != nullptr);
  if(world == nullptr)
    return;

  placeItem(*world,0u, "empty_game:traveler_blade", 10.f, 50.f, 0.f);
  placeItem(*world,42u, "empty_game:meadow_herb", 20.f, 50.f, 0.f);
  placeItem(*world,uint32_t(-1), "empty_game:traveler_blade", 30.f, 50.f, 0.f);

  auto& wo     = WorldPlacedItemsLoadContract::wobj(*world);
  auto& placed = WorldPlacedItemsLoadContract::placedItems(wo);
  placed[0].validation.enabled = false;
  placed[1].validation.enabled = true;
  placed[2].validation.enabled = false;

  // Successful linking of zenId == 0 and zenId == uint32_t(-1).
  {
    const auto okArchive = buildPlacedItemsArchive(world->name(), kPlacedItemsMagic, kPlacedItemsSchema,
                                                   world->name(), 3u, 2u, {{0u, 0u}, {2u, uint32_t(-1)}});
    const LoadOutcome indexed = runPlacedLoadOnce(*world, okArchive, false);
    const LoadOutcome linear  = runPlacedLoadOnce(*world, okArchive, true);
    CHECK(!indexed.threw);
    CHECK(!linear.threw);
    CHECK(indexed.snapshot.placedItemIndices == linear.snapshot.placedItemIndices);
    CHECK(indexed.snapshot.itemZenIds == linear.snapshot.itemZenIds);
    CHECK(indexed.snapshot.itemAllowed == linear.snapshot.itemAllowed);
    CHECK(indexed.snapshot.placedItemIndices[0] == 0);
    CHECK(indexed.snapshot.placedItemIndices[1] == -1);
    CHECK(indexed.snapshot.placedItemIndices[2] == 2);
    CHECK(indexed.snapshot.itemZenIds[0] == 0u);
    CHECK(indexed.snapshot.itemZenIds[2] == uint32_t(-1));
    CHECK(indexed.snapshot.itemAllowed[0] == false);
    CHECK(indexed.snapshot.itemAllowed[2] == false);
  }

  // Duplicate rejection for zenId == 0 and zenId == uint32_t(-1).
  {
    const auto dupZero = buildPlacedItemsArchive(world->name(), kPlacedItemsMagic, kPlacedItemsSchema,
                                                 world->name(), 3u, 2u, {{0u, 0u}, {2u, 0u}});
    checkRejectionParity(*world, dupZero, "Invalid placed item save identity", {{0u, 0u}});

    const auto dupMax = buildPlacedItemsArchive(world->name(), kPlacedItemsMagic, kPlacedItemsSchema,
                                                world->name(), 3u, 2u, {{0u, uint32_t(-1)}, {2u, uint32_t(-1)}});
    checkRejectionParity(*world, dupMax, "Invalid placed item save identity", {{2u, 0u}});
  }

  // A matching transient handle cannot substitute for a missing placement key.
  {
    placed[0].placement = "different/first";
    const auto unkZero = buildPlacedItemsArchive(world->name(), kPlacedItemsMagic, kPlacedItemsSchema,
                                                 world->name(), 3u, 1u, {{0u, 0u}});
    checkRejectionParity(*world, unkZero, "Unknown placed item save identity", {});

    placed[0].placement = WorldEntities::Key::placed(world->name(),"fixture","0").path;
    placed[2].placement = "different/last";
    const auto unkMax = buildPlacedItemsArchive(world->name(), kPlacedItemsMagic, kPlacedItemsSchema,
                                                world->name(), 3u, 1u, {{2u, uint32_t(-1)}});
    checkRejectionParity(*world, unkMax, "Unknown placed item save identity", {});
  }
  }

// 7. A missing placement table cannot establish item identity.
void testMissingPlacements(Gothic& gothic) {
  GameSession session("meadow.zen", gothic.createStandaloneRules());
  auto& world = *session.world();
  std::vector<uint8_t> archive;
  {
    Tempest::MemWriter writer(archive);
    Serialize fout(writer);
    fout.setEntry("worlds/", world.name(), "/dummy");
    fout.write(uint32_t(1u));
  }
  const auto result = runPlacedLoadOnce(world, archive, false);
  CHECK(result.threw && result.what == "Missing placed item state");
  CHECK(result.probe.indexBuilds == 0);
  }

// 8. Zero lingering probe/bypass state.
void testZeroLingeringState(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* world  = session->world();
  CHECK(world != nullptr);
  if(world == nullptr)
    return;

  const auto& wo = WorldPlacedItemsLoadContract::wobj(*world);
  CHECK(!WorldPlacedItemsLoadContract::placedItemsLoadBypass(wo));
  CHECK(WorldPlacedItemsLoadContract::placedItemsLoadProbe(wo) == nullptr);
  CHECK(!WorldPlacedItemsLoadContract::bindComponentsBypass(*world));
  CHECK(WorldPlacedItemsLoadContract::bindComponentsProbe(*world) == nullptr);
  }

// ---------------------------------------------------------------------------
// 9. World::bindComponents O(K + M + P) contract, parity, edge cases & bench
// ---------------------------------------------------------------------------

constexpr size_t kBindBenchMobCount          = 2000u;
constexpr size_t kBindBenchUniqueMobCount    = 1998u;
constexpr size_t kBindBenchPickupCount       = 2000u;
constexpr size_t kBindBenchUniquePickupCount = 1998u;
constexpr size_t kBindBenchOtherCount        = 200u;
constexpr size_t kBindBenchMobBindings       = 400u;
constexpr size_t kBindBenchPickupBindings    = 400u;
constexpr size_t kBindBenchOtherBindings     = 200u;
constexpr size_t kBindBenchTotalBindings     = kBindBenchMobBindings + kBindBenchPickupBindings + kBindBenchOtherBindings;
constexpr uint32_t kBindBenchPickupBaseId    = 10000u;
constexpr uint32_t kBindBenchDupNullPickupId = 19998u;
constexpr uint32_t kBindBenchNullPickupId    = 19999u;

std::string bindBenchMobKey(size_t idx) {
  return WorldEntities::Key::placed("BINDBENCH.ZEN", "fixture", "mob_" + std::to_string(idx)).path;
  }

std::string bindBenchPickupKey(uint32_t handle) {
  return WorldEntities::Key::placed("BINDBENCH.ZEN", "fixture", std::to_string(handle)).path;
  }

std::string bindBenchOtherKey(size_t idx) {
  return WorldEntities::Key::placed("BINDBENCH.ZEN", "fixture", "other_" + std::to_string(idx)).path;
  }

Item* placeBindBenchItem(World& world, uint32_t handle, std::string_view instance, float x, float y, float z) {
  WorldEntities::SceneEntry row;
  row.role      = WorldEntities::Role::Pickup;
  row.handle    = handle;
  row.placement = WorldEntities::Key::placed("BINDBENCH.ZEN", "fixture", std::to_string(handle));
  row.position  = asset::Vec3{x, y, z};
  return world.addItem(row, WorldEntities::Pickup{std::string(instance)});
  }

std::shared_ptr<WorldEntities::SceneEntry> makeBindBenchMobEntry(uint32_t handle,
                                                                 std::string_view keyPath,
                                                                 float x, float y, float z) {
  auto row            = std::make_shared<WorldEntities::SceneEntry>();
  row->handle         = handle;
  row->placement.path = std::string(keyPath);
  row->role           = WorldEntities::Role::Use;
  row->use            = std::make_shared<WorldEntities::UseDetails>();
  row->name           = "BENCH_MOB";
  row->position       = asset::Vec3{x, y, z};
  row->bounds         = asset::Aabb{asset::Vec3{x - 10.f, y, z - 10.f}, asset::Vec3{x + 10.f, y + 20.f, z + 10.f}};
  row->visible        = true;
  row->visual         = std::make_shared<asset::Visual>();
  row->visual->type   = asset::VisualType::UNKNOWN;
  return row;
  }

void prepareBindBenchWorld(const fs::path& gameDir) {
  const fs::path bindbenchDir = gameDir / "content" / "worlds" / "bindbench";
  std::error_code ec;
  fs::remove_all(bindbenchDir, ec);
  fs::create_directories(bindbenchDir);

  auto mesh     = buildMeadowMesh();
  mesh.name     = "BINDBENCH.ZEN";
  const auto manifest = writeWorldChunks(mesh, WorldChunkSource{"BINDBENCH.ZEN", 0, 0}, bindbenchDir, 6400);
  if(manifest.chunks.empty())
    throw std::runtime_error("writeWorldChunks(BINDBENCH.ZEN) produced zero chunks");

  WorldData::Data data;
  data.source = manifest.source;
  data.name   = "BINDBENCH.ZEN";
  data.bbox   = mesh.bbox;
  data.waynet = std::make_shared<asset::WayNet>();
  {
    auto wp        = std::make_shared<asset::WayPoint>();
    wp->name       = "START";
    wp->position   = asset::Vec3{0.f, 50.f, 0.f};
    wp->direction  = asset::Vec3{0.f, 0.f, 1.f};
    wp->free_point = true;
    data.waynet->points.push_back(std::move(wp));
  }
  WorldData::write(data, bindbenchDir);

  std::vector<WorldEntities::Placement> placements;
  placements.reserve(kBindBenchUniqueMobCount + kBindBenchUniquePickupCount + kBindBenchOtherCount + 4u);

  auto addInteraction = [&](std::string keyPath, float x, float z) {
    WorldEntities::Placement pl;
    pl.key.path      = std::move(keyPath);
    pl.world.position = asset::Vec3{x, 50.f, z};
    pl.bounds        = asset::Aabb{asset::Vec3{x - 10.f, 50.f, z - 10.f}, asset::Vec3{x + 10.f, 70.f, z + 10.f}};
    WorldEntities::Interaction inter;
    inter.name   = "BENCH_MOB";
    inter.states = 1;
    inter.type   = WorldEntities::Interaction::Generic;
    pl.components.emplace_back(std::move(inter));
    placements.push_back(std::move(pl));
    };

  for(size_t i = 0; i < kBindBenchUniqueMobCount; ++i) {
    const float x = 100.f + float(i % 64u) * 20.f;
    const float z = 100.f + float(i / 64u) * 20.f;
    addInteraction(bindBenchMobKey(i), x, z);
    }
  addInteraction(WorldEntities::Key::placed("BINDBENCH.ZEN", "fixture", "missing_mob").path, -100.f, -100.f);

  auto addPickup = [&](uint32_t handle, std::string_view inst, float x, float z) {
    WorldEntities::Placement pl;
    pl.key.path       = bindBenchPickupKey(handle);
    pl.world.position = asset::Vec3{x, 50.f, z};
    pl.bounds         = asset::Aabb{asset::Vec3{x - 5.f, 50.f, z - 5.f}, asset::Vec3{x + 5.f, 60.f, z + 5.f}};
    WorldEntities::Pickup p;
    p.instance = std::string(inst);
    pl.components.emplace_back(std::move(p));
    placements.push_back(std::move(pl));
    };

  for(size_t i = 0; i < kBindBenchUniquePickupCount; ++i) {
    const uint32_t handle = kBindBenchPickupBaseId + static_cast<uint32_t>(i);
    const std::string_view inst = (i % 2u == 0u) ? "empty_game:traveler_blade" : "empty_game:meadow_herb";
    const float x = -100.f - float(i % 64u) * 20.f;
    const float z =  100.f + float(i / 64u) * 20.f;
    addPickup(handle, inst, x, z);
    }
  addPickup(kBindBenchDupNullPickupId, "empty_game:traveler_blade", -200.f, -200.f);
  addPickup(kBindBenchNullPickupId, "empty_game:traveler_blade", -220.f, -200.f);
  {
    WorldEntities::Placement pl;
    pl.key.path       = WorldEntities::Key::placed("BINDBENCH.ZEN", "fixture", "missing_pickup").path;
    pl.world.position = asset::Vec3{-240.f, 50.f, -200.f};
    pl.bounds         = asset::Aabb{asset::Vec3{-245.f, 50.f, -205.f}, asset::Vec3{-235.f, 60.f, -195.f}};
    pl.components.emplace_back(WorldEntities::Pickup{"empty_game:traveler_blade"});
    placements.push_back(std::move(pl));
  }

  for(size_t i = 0; i < kBindBenchOtherCount; ++i) {
    WorldEntities::Placement pl;
    pl.key.path       = bindBenchOtherKey(i);
    pl.world.position = asset::Vec3{float(i) * 10.f, 50.f, -300.f};
    pl.bounds         = asset::Aabb{pl.world.position, pl.world.position};
    WorldEntities::Start st;
    st.name      = "BINDBENCH_START_" + std::to_string(i);
    st.freePoint = true;
    pl.components.emplace_back(std::move(st));
    placements.push_back(std::move(pl));
    }

  WorldEntities::Catalogue::write(bindbenchDir / "entities", manifest, std::move(placements));
  }

void populateBindBenchWorld(World& world) {
  auto& wo = WorldPlacedItemsLoadContract::wobj(world);

  // M = 2,000 Interactives (mob_0 and mob_1 each duplicated once to verify first-match precedence).
  uint32_t nextHandle = 1u;
  auto pushMob = [&](size_t mobIdx, float x, float z) {
    world.addPlacement(makeBindBenchMobEntry(nextHandle++, bindBenchMobKey(mobIdx), x, 50.f, z), true);
    };
  pushMob(0u, 100.f, 100.f);
  pushMob(0u, 110.f, 100.f);
  pushMob(1u, 120.f, 100.f);
  pushMob(1u, 130.f, 100.f);
  for(size_t i = 2u; i < kBindBenchUniqueMobCount; ++i) {
    const float x = 100.f + float(i % 64u) * 20.f;
    const float z = 100.f + float(i / 64u) * 20.f;
    pushMob(i, x, z);
    }
  CHECK(wo.mobsiCount() == kBindBenchMobCount);

  // P = 2,000 placedItems (10000 and 10001 each duplicated once to verify first-match precedence).
  auto pushItem = [&](size_t pickupIdx, float x, float z) {
    const uint32_t handle = kBindBenchPickupBaseId + static_cast<uint32_t>(pickupIdx);
    const std::string_view inst = (pickupIdx % 2u == 0u) ? "empty_game:traveler_blade" : "empty_game:meadow_herb";
    Item* it = placeBindBenchItem(world, handle, inst, x, 50.f, z);
    CHECK(it != nullptr);
    };
  pushItem(0u, -100.f, 100.f);
  pushItem(0u, -110.f, 100.f);
  pushItem(1u, -120.f, 100.f);
  pushItem(1u, -130.f, 100.f);
  for(size_t i = 2u; i < kBindBenchUniquePickupCount; ++i) {
    const float x = -100.f - float(i % 64u) * 20.f;
    const float z =  100.f + float(i / 64u) * 20.f;
    pushItem(i, x, z);
    }
  CHECK(wo.placedItemCensus().size() == kBindBenchPickupCount);
  }

void writeStandaloneModPackage(const fs::path& modsRoot, std::string_view modId, std::string_view mainLuau) {
  std::error_code ec;
  fs::remove_all(modsRoot, ec);
  const fs::path modDir = modsRoot / modId;
  fs::create_directories(modDir / "scripts");
  writeTextFile(modDir / "mod.json",
                std::string(R"({"id":")") + std::string(modId) +
                R"(","version":"1.0.0","sdk_api":"^4.0","scripts":["scripts/main.luau"]})");
  writeTextFile(modDir / "scripts" / "main.luau", mainLuau);
  }

std::string buildBindBenchModScript() {
  std::string script;
  script += "local mob_placements = {}\n";
  script += "for i = 0, " + std::to_string(kBindBenchMobBindings - 1u) + " do\n";
  script += "  mob_placements[\"BINDBENCH.ZEN/fixture/mob_\" .. tostring(i)] = {}\n";
  script += "end\n";
  script += "components.define(\"bindbench_mod:mobs\", { version = 1, placements = mob_placements, events = { trigger = function(ctx) end } })\n\n";

  script += "local pickup_placements = {}\n";
  script += "for i = 0, " + std::to_string(kBindBenchPickupBindings - 1u) + " do\n";
  script += "  pickup_placements[\"BINDBENCH.ZEN/fixture/\" .. tostring(" + std::to_string(kBindBenchPickupBaseId) + " + i)] = {}\n";
  script += "end\n";
  script += "components.define(\"bindbench_mod:pickups\", { version = 1, placements = pickup_placements, events = { trigger = function(ctx) end } })\n\n";

  script += "local other_placements = {}\n";
  script += "for i = 0, " + std::to_string(kBindBenchOtherBindings - 1u) + " do\n";
  script += "  other_placements[\"BINDBENCH.ZEN/fixture/other_\" .. tostring(i)] = {}\n";
  script += "end\n";
  script += "components.define(\"bindbench_mod:others\", { version = 1, placements = other_placements, events = { trigger = function(ctx) end } })\n";
  return script;
  }

std::vector<std::string> allBindBenchKeys() {
  std::vector<std::string> keys;
  keys.reserve(kBindBenchTotalBindings);
  for(size_t i = 0; i < kBindBenchMobBindings; ++i)
    keys.push_back(bindBenchMobKey(i));
  for(size_t i = 0; i < kBindBenchPickupBindings; ++i)
    keys.push_back(bindBenchPickupKey(kBindBenchPickupBaseId + static_cast<uint32_t>(i)));
  for(size_t i = 0; i < kBindBenchOtherBindings; ++i)
    keys.push_back(bindBenchOtherKey(i));
  return keys;
  }

void loadGameAndModIntoSession(GameSession& session, const fs::path& gameDir, const fs::path& modsRoot) {
  session.contentRegistry() = modkit::ContentRegistry{};
  std::vector<std::string> warnings;
  std::string              err;
  const bool ok = session.modHost().loadGamePackage(gameDir, modsRoot, session.contentRegistry(), false, warnings, err);
  if(!ok)
    throw std::runtime_error("loadGamePackage failed: " + err);
  }

template<class SetupFn>
void checkBindRejectionParity(GameSession& session,
                              const fs::path& gameDir,
                              const fs::path& modsRoot,
                              const fs::path& bindbenchDir,
                              std::string_view script,
                              SetupFn&& setupWorld,
                              std::string_view expectedSubstr,
                              bool expectZeroIndexBuilds = false) {
  writeStandaloneModPackage(modsRoot, "bindbench_mod", script);
  loadGameAndModIntoSession(session, gameDir, modsRoot);

  struct Outcome final {
    bool                                               threw = false;
    std::string                                        what;
    WorldPlacedItemsLoadContract::BindComponentsProbe  probe{};
    };

  auto runOne = [&](bool bypass) -> Outcome {
    auto w = std::make_unique<World>(session, *session.rules(), "bindbench.zen", false, [](int){});
    w->components().openCatalogue(bindbenchDir);
    setupWorld(*w);

    Outcome out;
    {
      BindComponentsBypassGuard bypassGuard(*w, bypass);
      BindComponentsProbeGuard  probeGuard(*w);
      try {
        WorldPlacedItemsLoadContract::bindComponents(*w, nullptr);
        }
      catch(const std::invalid_argument& e) {
        out.threw = true;
        out.what  = e.what();
        }
      catch(const std::exception& e) {
        out.threw = true;
        out.what  = std::string("<other-exception>: ") + e.what();
        }
      out.probe = probeGuard.probe;
    }
    return out;
    };

  const Outcome indexed = runOne(false);
  const Outcome linear  = runOne(true);
  CHECK(indexed.threw);
  CHECK(linear.threw);
  CHECK(indexed.what == linear.what);
  CHECK(indexed.what.find(expectedSubstr) != std::string_view::npos);
  if(expectZeroIndexBuilds) {
    CHECK(indexed.probe.indexBuilds == 0);
    CHECK(indexed.probe.searchSteps == 0);
    }
  }

void testBindComponentsContractAndBench(Gothic& gothic, const fs::path& gameDir, const fs::path& workRoot) {
  prepareBindBenchWorld(gameDir);
  const fs::path bindbenchDir = gameDir / "content" / "worlds" / "bindbench";
  const fs::path modsRoot     = workRoot / "bindbench_mods";

  // 1. K == 0 idle fast path (zero index builds on both startup and save/load).
  {
    auto sessionIdle = std::make_unique<GameSession>("bindbench.zen", gothic.createStandaloneRules());
    auto* wIdle      = sessionIdle->world();
    CHECK(wIdle != nullptr);
    if(wIdle == nullptr)
      return;

    wIdle->components().openCatalogue(bindbenchDir);
    populateBindBenchWorld(*wIdle);
    {
      BindComponentsProbeGuard pg(*wIdle);
      WorldPlacedItemsLoadContract::bindComponents(*wIdle, nullptr);
      CHECK(pg.probe.indexBuilds == 0);
      CHECK(pg.probe.searchSteps == 0);
      CHECK(pg.probe.mobsiEntries == 0);
      CHECK(pg.probe.pickupEntries == 0);
    }

    const auto& placedIdle = WorldPlacedItemsLoadContract::placedItems(WorldPlacedItemsLoadContract::wobj(*wIdle));
    if(placedIdle.size() > 3u) {
      if(placedIdle[1].item != nullptr)
        wIdle->removeItem(*placedIdle[1].item);
      if(placedIdle[3].item != nullptr)
        wIdle->removeItem(*placedIdle[3].item);
      }

    std::vector<uint8_t> idleSaveBytes;
    {
      Tempest::MemWriter writer(idleSaveBytes);
      Serialize          fout(writer);
      Tempest::Pixmap    emptyThumb;
      sessionIdle->save(fout, "BindBench Idle", emptyThumb);
    }

    auto wReload = std::make_unique<World>(*sessionIdle, *sessionIdle->rules(), "bindbench.zen", false, [](int){});
    wReload->components().openCatalogue(bindbenchDir);
    populateBindBenchWorld(*wReload);
    {
      BindComponentsProbeGuard pg(*wReload);
      reloadWorldFromSave(*wReload, idleSaveBytes);
      CHECK(pg.probe.indexBuilds == 0);
      CHECK(pg.probe.searchSteps == 0);
      CHECK(pg.probe.mobsiEntries == 0);
      CHECK(pg.probe.pickupEntries == 0);
    }
  }

  // 2. Negative / {}-return edge cases (std::invalid_argument parity vs bindComponentsBypass = true).
  {
    auto sessionNeg = std::make_unique<GameSession>("bindbench.zen", gothic.createStandaloneRules());

    // 2a. Kind::Pickup with it->item == nullptr && !previous (must NOT push to retired; returns {} -> invalid_argument).
    checkBindRejectionParity(
      *sessionNeg, gameDir, modsRoot, bindbenchDir,
      "components.define(\"bindbench_mod:neg_null_pickup\", { version = 1, "
      "placements = { [\"BINDBENCH.ZEN/fixture/19999\"] = {} }, events = { trigger = function(ctx) end } })\n",
      [](World& w) {
        Item* it = placeBindBenchItem(w, kBindBenchNullPickupId, "empty_game:traveler_blade", 10.f, 50.f, 10.f);
        CHECK(it != nullptr);
        if(it != nullptr)
          w.removeItem(*it);
        const auto& placed = WorldPlacedItemsLoadContract::placedItems(WorldPlacedItemsLoadContract::wobj(w));
        CHECK(placed.size() == 1u && placed[0].item == nullptr);
        },
      "BINDBENCH.ZEN/fixture/19999");

    // 2b. Duplicate placedItems where slot 0 has item == nullptr and slot 1 has item != nullptr (!previous).
    checkBindRejectionParity(
      *sessionNeg, gameDir, modsRoot, bindbenchDir,
      "components.define(\"bindbench_mod:neg_dup_null_pickup\", { version = 1, "
      "placements = { [\"BINDBENCH.ZEN/fixture/19998\"] = {} }, events = { trigger = function(ctx) end } })\n",
      [](World& w) {
        Item* it0 = placeBindBenchItem(w, kBindBenchDupNullPickupId, "empty_game:traveler_blade", 10.f, 50.f, 10.f);
        Item* it1 = placeBindBenchItem(w, kBindBenchDupNullPickupId, "empty_game:traveler_blade", 20.f, 50.f, 10.f);
        CHECK(it0 != nullptr && it1 != nullptr);
        if(it0 != nullptr)
          w.removeItem(*it0);
        const auto& placed = WorldPlacedItemsLoadContract::placedItems(WorldPlacedItemsLoadContract::wobj(w));
        CHECK(placed.size() == 2u && placed[0].item == nullptr && placed[1].item == it1);
        },
      "BINDBENCH.ZEN/fixture/19998");

    // 2c. Missing Kind::Interaction key (present in Catalogue, absent in wobj).
    checkBindRejectionParity(
      *sessionNeg, gameDir, modsRoot, bindbenchDir,
      "components.define(\"bindbench_mod:neg_missing_mob\", { version = 1, "
      "placements = { [\"BINDBENCH.ZEN/fixture/missing_mob\"] = {} }, events = { trigger = function(ctx) end } })\n",
      [](World& w) {
        w.addPlacement(makeBindBenchMobEntry(1u, bindBenchMobKey(0u), 100.f, 50.f, 100.f), true);
        },
      "BINDBENCH.ZEN/fixture/missing_mob");

    // 2d. Missing Kind::Pickup key (present in Catalogue, absent in placedItems).
    checkBindRejectionParity(
      *sessionNeg, gameDir, modsRoot, bindbenchDir,
      "components.define(\"bindbench_mod:neg_missing_pickup\", { version = 1, "
      "placements = { [\"BINDBENCH.ZEN/fixture/missing_pickup\"] = {} }, events = { trigger = function(ctx) end } })\n",
      [](World& w) {
        placeBindBenchItem(w, kBindBenchPickupBaseId, "empty_game:traveler_blade", 10.f, 50.f, 10.f);
        },
      "BINDBENCH.ZEN/fixture/missing_pickup");

    // 2e. Unknown key (neither in Catalogue nor in scene()).
    checkBindRejectionParity(
      *sessionNeg, gameDir, modsRoot, bindbenchDir,
      "components.define(\"bindbench_mod:neg_unknown\", { version = 1, "
      "placements = { [\"BINDBENCH.ZEN/fixture/unknown_key\"] = {} }, events = { trigger = function(ctx) end } })\n",
      [](World&) {},
      "BINDBENCH.ZEN/fixture/unknown_key",
      true);

    // 2f. Prefix-only empty-suffix key ("BINDBENCH.ZEN/").
    checkBindRejectionParity(
      *sessionNeg, gameDir, modsRoot, bindbenchDir,
      "components.define(\"bindbench_mod:neg_empty_suffix\", { version = 1, "
      "placements = { [\"BINDBENCH.ZEN/\"] = {} }, events = { trigger = function(ctx) end } })\n",
      [](World&) {},
      "BINDBENCH.ZEN/",
      true);

    // 2g. Empty placement key "" is rejected at mod load time by ModHost::bindComponents.
    {
      writeStandaloneModPackage(
        modsRoot, "bindbench_mod",
        "components.define(\"bindbench_mod:neg_empty\", { version = 1, "
        "placements = { [\"\"] = {} }, events = { trigger = function(ctx) end } })\n");
      sessionNeg->contentRegistry() = modkit::ContentRegistry{};
      std::vector<std::string> warnings;
      std::string              err;
      const bool ok = sessionNeg->modHost().loadGamePackage(gameDir, modsRoot, sessionNeg->contentRegistry(),
                                                            false, warnings, err);
      CHECK(!ok);
      CHECK(err.find("invalid placement key") != std::string::npos);
    }
  }

  // 3. Positive M = 2,000, P = 2,000, K = 1,000 startup + save/load parity, retired path & scaling bench.
  writeStandaloneModPackage(modsRoot, "bindbench_mod", buildBindBenchModScript());
  const std::vector<std::string> keys = allBindBenchKeys();
  CHECK(keys.size() == kBindBenchTotalBindings);

  std::vector<uint8_t>                  saveBytes;
  std::vector<modkit::EntityId>         startupIds(keys.size());
  std::vector<modkit::EntityId>         retiredPickupIds;
  constexpr size_t                      kRemovedCount = 20u;
  constexpr size_t                      kRemoveStart  = 10u; // pickup handles 10010..10029 (all unique)

  {
    auto sessionSrc = std::make_unique<GameSession>("bindbench.zen", gothic.createStandaloneRules());
    loadGameAndModIntoSession(*sessionSrc, gameDir, modsRoot);
    auto* wSrc = sessionSrc->world();
    CHECK(wSrc != nullptr);
    if(wSrc == nullptr)
      return;

    wSrc->components().openCatalogue(bindbenchDir);
    populateBindBenchWorld(*wSrc);
    WorldPlacedItemsLoadContract::bindComponents(*wSrc, nullptr);

    for(size_t i = 0; i < keys.size(); ++i) {
      startupIds[i] = wSrc->components().placed(WorldEntities::Key{keys[i]});
      CHECK(startupIds[i].valid());
      }

    // Verify first-match precedence on duplicate mob_0 and duplicate 10000.
    auto& woSrc = WorldPlacedItemsLoadContract::wobj(*wSrc);
    CHECK(woSrc.mobsi(0).placementKey().path == bindBenchMobKey(0u));
    CHECK(woSrc.mobsi(1).placementKey().path == bindBenchMobKey(0u));
    CHECK(woSrc.mobsi(0).entityId() != woSrc.mobsi(1).entityId());
    CHECK(startupIds[0] == woSrc.mobsi(0).entityId());

    const auto& placedSrc = WorldPlacedItemsLoadContract::placedItems(woSrc);
    CHECK(placedSrc[0].placement == bindBenchPickupKey(kBindBenchPickupBaseId));
    CHECK(placedSrc[1].placement == bindBenchPickupKey(kBindBenchPickupBaseId));
    CHECK(placedSrc[0].item != nullptr && placedSrc[1].item != nullptr);
    if(placedSrc[0].item != nullptr && placedSrc[1].item != nullptr) {
      CHECK(placedSrc[0].item->entityId() != placedSrc[1].item->entityId());
      CHECK(startupIds[kBindBenchMobBindings] == placedSrc[0].item->entityId());
      }
    CHECK(placedSrc[2].placement == bindBenchPickupKey(kBindBenchPickupBaseId + 1u));
    CHECK(placedSrc[3].placement == bindBenchPickupKey(kBindBenchPickupBaseId + 1u));
    CHECK(placedSrc[2].item != nullptr && placedSrc[3].item != nullptr);
    if(placedSrc[2].item != nullptr && placedSrc[3].item != nullptr) {
      CHECK(placedSrc[2].item->entityId() != placedSrc[3].item->entityId());
      CHECK(startupIds[kBindBenchMobBindings + 1u] == placedSrc[2].item->entityId());
      }

    // Remove the duplicate second items so savePlacedItems writes each placement key once
    // (WorldObjects::loadPlacedItems rejects duplicate live placement keys in the save stream),
    // while keeping duplicate entries in wReload's placedItemCensus().
    if(placedSrc[1].item != nullptr)
      wSrc->removeItem(*placedSrc[1].item);
    if(placedSrc[3].item != nullptr)
      wSrc->removeItem(*placedSrc[3].item);

    // Remove 20 unique bound pickups before saving so World::load exercises it->item == nullptr && previous -> retired.
    retiredPickupIds.reserve(kRemovedCount);
    for(size_t idx = kRemoveStart; idx < kRemoveStart + kRemovedCount; ++idx) {
      const size_t keyIdx = kBindBenchMobBindings + idx;
      retiredPickupIds.push_back(startupIds[keyIdx]);
      const std::string targetPlacement = bindBenchPickupKey(kBindBenchPickupBaseId + static_cast<uint32_t>(idx));
      Item* targetItem = nullptr;
      for(const auto& entry : placedSrc) {
        if(entry.placement == targetPlacement) {
          targetItem = entry.item;
          break;
          }
        }
      CHECK(targetItem != nullptr);
      if(targetItem != nullptr)
        wSrc->removeItem(*targetItem);
      }

    Tempest::MemWriter writer(saveBytes);
    Serialize          fout(writer);
    Tempest::Pixmap    emptyThumb;
    sessionSrc->save(fout, "BindBench Save", emptyThumb);
  }
  CHECK(!saveBytes.empty());

  // 3a. Startup bindComponents(nullptr) exact EntityId parity & probe scaling.
  WorldPlacedItemsLoadContract::BindComponentsProbe startupIndexedProbe{};
  WorldPlacedItemsLoadContract::BindComponentsProbe startupBypassProbe{};
  {
    auto sessionIndexed  = std::make_unique<GameSession>("bindbench.zen", gothic.createStandaloneRules());
    auto sessionBypassed = std::make_unique<GameSession>("bindbench.zen", gothic.createStandaloneRules());
    loadGameAndModIntoSession(*sessionIndexed, gameDir, modsRoot);
    loadGameAndModIntoSession(*sessionBypassed, gameDir, modsRoot);
    auto* wIndexed  = sessionIndexed->world();
    auto* wBypassed = sessionBypassed->world();
    CHECK(wIndexed != nullptr && wBypassed != nullptr);
    if(wIndexed == nullptr || wBypassed == nullptr)
      return;

    wIndexed->components().openCatalogue(bindbenchDir);
    wBypassed->components().openCatalogue(bindbenchDir);
    populateBindBenchWorld(*wIndexed);
    populateBindBenchWorld(*wBypassed);

    {
      BindComponentsProbeGuard pg(*wIndexed);
      WorldPlacedItemsLoadContract::bindComponents(*wIndexed, nullptr);
      startupIndexedProbe = pg.probe;
    }
    {
      BindComponentsBypassGuard bg(*wBypassed, true);
      BindComponentsProbeGuard  pg(*wBypassed);
      WorldPlacedItemsLoadContract::bindComponents(*wBypassed, nullptr);
      startupBypassProbe = pg.probe;
    }

    for(size_t i = 0; i < keys.size(); ++i) {
      const auto idIdx = wIndexed->components().placed(WorldEntities::Key{keys[i]});
      const auto idByp = wBypassed->components().placed(WorldEntities::Key{keys[i]});
      CHECK(idIdx.valid());
      CHECK(idIdx == idByp);
      CHECK(idIdx == startupIds[i]);
      }

    auto& woIdx = WorldPlacedItemsLoadContract::wobj(*wIndexed);
    CHECK(wIndexed->components().placed(WorldEntities::Key{keys[0]}) == woIdx.mobsi(0).entityId());
    CHECK(wIndexed->components().placed(WorldEntities::Key{keys[0]}) != woIdx.mobsi(1).entityId());
    const auto& placedIdx = WorldPlacedItemsLoadContract::placedItems(woIdx);
    CHECK(placedIdx[0].item != nullptr && placedIdx[1].item != nullptr);
    if(placedIdx[0].item != nullptr && placedIdx[1].item != nullptr) {
      CHECK(wIndexed->components().placed(WorldEntities::Key{keys[kBindBenchMobBindings]}) == placedIdx[0].item->entityId());
      CHECK(wIndexed->components().placed(WorldEntities::Key{keys[kBindBenchMobBindings]}) != placedIdx[1].item->entityId());
      }

    CHECK(startupIndexedProbe.indexBuilds == 2u);
    CHECK(startupIndexedProbe.mobsiEntries == kBindBenchUniqueMobCount);
    CHECK(startupIndexedProbe.pickupEntries == kBindBenchUniquePickupCount);
    CHECK(startupIndexedProbe.searchSteps < startupBypassProbe.searchSteps);
    CHECK(startupBypassProbe.indexBuilds == 0u);
  }

  auto sessionBench = std::make_unique<GameSession>("bindbench.zen", gothic.createStandaloneRules());
  loadGameAndModIntoSession(*sessionBench, gameDir, modsRoot);

  // 3b. Save/load World::load(fin) -> bindComponents(&fin) exact EntityId parity & retired removal.
  WorldPlacedItemsLoadContract::BindComponentsProbe loadIndexedProbe{};
  WorldPlacedItemsLoadContract::BindComponentsProbe loadBypassProbe{};
  {
    auto wIndexed  = std::make_unique<World>(*sessionBench, *sessionBench->rules(), "bindbench.zen", false, [](int){});
    auto wBypassed = std::make_unique<World>(*sessionBench, *sessionBench->rules(), "bindbench.zen", false, [](int){});
    wIndexed->components().openCatalogue(bindbenchDir);
    wBypassed->components().openCatalogue(bindbenchDir);
    populateBindBenchWorld(*wIndexed);
    populateBindBenchWorld(*wBypassed);

    {
      BindComponentsProbeGuard pg(*wIndexed);
      reloadWorldFromSave(*wIndexed, saveBytes);
      loadIndexedProbe = pg.probe;
    }
    {
      BindComponentsBypassGuard bg(*wBypassed, true);
      BindComponentsProbeGuard  pg(*wBypassed);
      reloadWorldFromSave(*wBypassed, saveBytes);
      loadBypassProbe = pg.probe;
    }

    for(size_t i = 0; i < keys.size(); ++i) {
      const auto idIdx = wIndexed->components().placed(WorldEntities::Key{keys[i]});
      const auto idByp = wBypassed->components().placed(WorldEntities::Key{keys[i]});
      CHECK(idIdx == idByp);
      const bool isRemovedPickup = (i >= kBindBenchMobBindings + kRemoveStart &&
                                    i < kBindBenchMobBindings + kRemoveStart + kRemovedCount);
      if(isRemovedPickup) {
        CHECK(!idIdx.valid());
        const size_t remIdx = i - (kBindBenchMobBindings + kRemoveStart);
        CHECK(wIndexed->components().find(retiredPickupIds[remIdx]) == nullptr);
        CHECK(wBypassed->components().find(retiredPickupIds[remIdx]) == nullptr);
        } else {
        CHECK(idIdx.valid());
        CHECK(idIdx == startupIds[i]);
        }
      }

    CHECK(loadIndexedProbe.indexBuilds == 2u);
    CHECK(loadIndexedProbe.mobsiEntries == kBindBenchUniqueMobCount);
    CHECK(loadIndexedProbe.pickupEntries == kBindBenchUniquePickupCount);
    CHECK(loadIndexedProbe.searchSteps < loadBypassProbe.searchSteps);
    CHECK(loadBypassProbe.indexBuilds == 0u);
  }

  // 3c. Clean paired A/B/B/A timing benchmark on bindComponents(&fin) (M = 2000, P = 2000, K = 1000).
  constexpr size_t kWarmupRounds = 2u;
  constexpr size_t kBenchRounds  = 8u;

  auto runBindSubstepOnce = [&](bool bypass) -> double {
    auto w = std::make_unique<World>(*sessionBench, *sessionBench->rules(), "bindbench.zen", false, [](int){});
    w->components().openCatalogue(bindbenchDir);
    populateBindBenchWorld(*w);

    Tempest::MemReader reader(saveBytes);
    Serialize          fin(reader);
    const auto         hdr = SaveGameHeader::load(fin, nullptr);
    CHECK(hdr.isCompatible());
    fin.setContext(w.get());
    WorldPlacedItemsLoadContract::wobj(*w).load(fin);

    BindComponentsBypassGuard bypassGuard(*w, bypass);
    CHECK(WorldPlacedItemsLoadContract::bindComponentsProbe(*w) == nullptr);
    const auto t0 = Clock::now();
    WorldPlacedItemsLoadContract::bindComponents(*w, &fin);
    const auto t1 = Clock::now();
    return std::chrono::duration<double, std::micro>(t1 - t0).count();
    };

  for(size_t w = 0; w < kWarmupRounds; ++w) {
    (void)runBindSubstepOnce(true);
    (void)runBindSubstepOnce(false);
    }

  std::vector<double> beforeUs;
  std::vector<double> afterUs;
  beforeUs.reserve(kBenchRounds);
  afterUs.reserve(kBenchRounds);

  for(size_t r = 0; r < kBenchRounds; ++r) {
    if((r & 1u) == 0u) {
      beforeUs.push_back(runBindSubstepOnce(true));
      afterUs.push_back(runBindSubstepOnce(false));
      } else {
      afterUs.push_back(runBindSubstepOnce(false));
      beforeUs.push_back(runBindSubstepOnce(true));
      }
    }

  const TimingStats beforeStats = summarizeTimingsUs(beforeUs);
  const TimingStats afterStats  = summarizeTimingsUs(afterUs);
  std::printf("BENCH bind_components M=%zu P=%zu K=%zu rounds=%zu "
              "startup_before_steps=%llu startup_after_steps=%llu "
              "load_before_steps=%llu load_after_steps=%llu index_builds=%llu "
              "before_median_us=%.3f before_p95_us=%.3f after_median_us=%.3f after_p95_us=%.3f\n",
              kBindBenchMobCount, kBindBenchPickupCount, kBindBenchTotalBindings, kBenchRounds,
              static_cast<unsigned long long>(startupBypassProbe.searchSteps),
              static_cast<unsigned long long>(startupIndexedProbe.searchSteps),
              static_cast<unsigned long long>(loadBypassProbe.searchSteps),
              static_cast<unsigned long long>(loadIndexedProbe.searchSteps),
              static_cast<unsigned long long>(loadIndexedProbe.indexBuilds),
              beforeStats.medianUs, beforeStats.p95Us,
              afterStats.medianUs, afterStats.p95Us);
  std::fflush(stdout);
  }

// ---------------------------------------------------------------------------
// 10. Synthetic BspTree sectors/leaves O(1) World::roomAt parity & benchmark
// ---------------------------------------------------------------------------

std::string_view baselineRoomAt(const WorldPlacedItemsLoadContract::BspTreeState& bsp,
                                const asset::BspNode& node) {
  const std::string* ret   = nullptr;
  size_t             count = 0;

  for(const auto& i : bsp.sectors) {
    for(const auto r : i.node_indices) {
      if(r < bsp.leaf_node_indices.size()) {
        const size_t idx = static_cast<size_t>(bsp.leaf_node_indices[r]);
        if(idx >= bsp.nodes.size())
          continue;
        if(&bsp.nodes[idx] == &node) {
          ret = &i.name;
          ++count;
          }
        }
      }
    }
  if(count == 1u)
    return *ret;
  return "";
  }

asset::BspNode makeBspLeafNode(float minX, float minZ, float maxX, float maxZ) {
  asset::BspNode n{};
  n.bbox.min     = asset::Vec3{minX, -100.f, minZ};
  n.bbox.max     = asset::Vec3{maxX,  100.f, maxZ};
  n.front_index  = -1;
  n.back_index   = -1;
  n.parent_index = 0;
  return n;
  }

void testBspRoomAtContractAndBench(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* world  = session->world();
  CHECK(world != nullptr);
  if(world == nullptr)
    return;

  BspTreeStateGuard bspGuard(*world);
  auto&             bsp = WorldPlacedItemsLoadContract::bsp(*world);
  const asset::BspNode foreignStackNode = makeBspLeafNode(0.f, 0.f, 10.f, 10.f);
  const std::vector<asset::BspNode> foreignVec(4u, makeBspLeafNode(0.f, 0.f, 10.f, 10.f));

  // 1. Empty nodes.
  {
    bsp.nodes.clear();
    bsp.sectors.clear();
    bsp.leaf_node_indices.clear();
    bsp.sectorsData.clear();
    WorldPlacedItemsLoadContract::buildBspSectorLookup(*world);
    CHECK(WorldPlacedItemsLoadContract::roomAt(*world, foreignStackNode) == "");
    CHECK(baselineRoomAt(bsp, foreignStackNode) == "");
    CHECK(world->roomAt(Tempest::Vec3{0.f, 0.f, 0.f}) == "");
  }

  // 2. Structured edge cases:
  //    node 0: internal root splitting X=0
  //    node 1: single-sector leaf -> "S_SINGLE"
  //    node 2: unreferenced leaf (count == 0) -> ""
  //    node 3: multi-sector shared leaf (S_SINGLE + S_SECOND, count == 2) -> ""
  //    node 4: same-sector duplicate node_indices referencing same leaf_node_indices entry -> ""
  //    node 5: same-sector two distinct leaf_node_indices entries pointing to node 5 -> ""
  //    node 6: single-sector leaf belonging to sector with empty name "" -> ""
  //    node 7: triple-referenced leaf (count == 3) -> ""
  //    plus out-of-range sector.node_indices and out-of-range leaf_node_indices.
  {
    bsp.nodes.clear();
    bsp.sectors.clear();
    bsp.leaf_node_indices.clear();
    bsp.sectorsData.clear();

    asset::BspNode root{};
    root.plane       = asset::Vec4{1.f, 0.f, 0.f, 0.f}; // x > 0 -> front(1), else back(2)
    root.bbox.min    = asset::Vec3{-500.f, -100.f, -500.f};
    root.bbox.max    = asset::Vec3{ 500.f,  100.f,  500.f};
    root.front_index = 2;
    root.back_index  = 1;
    bsp.nodes.push_back(root);
    bsp.nodes.push_back(makeBspLeafNode(-500.f, -500.f,   0.f, 500.f)); // node 1: x <= 0
    bsp.nodes.push_back(makeBspLeafNode(   0.f, -500.f, 500.f, 500.f)); // node 2: x > 0
    for(size_t i = 3u; i < 10u; ++i)
      bsp.nodes.push_back(makeBspLeafNode(0.f, 0.f, 10.f, 10.f));

    // leaf_node_indices:
    //  [0] -> 1 (single)
    //  [1] -> 3 (multi-sector)
    //  [2] -> 4 (same-sector duplicate node_indices)
    //  [3] -> 5 (same-sector distinct leaf entries)
    //  [4] -> 5 (same-sector distinct leaf entries)
    //  [5] -> 6 (empty sector name)
    //  [6] -> 7 (triple-referenced)
    //  [7] -> 99999 (out-of-range into bsp.nodes)
    bsp.leaf_node_indices = {1u, 3u, 4u, 5u, 5u, 6u, 7u, 99999u};

    asset::BspSector s0;
    s0.name         = "S_SINGLE";
    s0.node_indices = {0u, 1u, 6u, 7u, 88888u}; // includes valid, multi, oob leaf_node_indices, oob node_indices

    asset::BspSector s1;
    s1.name         = "S_SECOND";
    s1.node_indices = {1u, 2u, 2u, 3u, 4u, 6u};

    asset::BspSector s2;
    s2.name         = ""; // empty name single-sector leaf + triple reference
    s2.node_indices = {5u, 6u};

    bsp.sectors = {s0, s1, s2};
    bsp.sectorsData.resize(bsp.sectors.size());
    WorldPlacedItemsLoadContract::buildBspSectorLookup(*world);

    for(size_t i = 0; i < bsp.nodes.size(); ++i) {
      const std::string_view expected = baselineRoomAt(bsp, bsp.nodes[i]);
      const std::string_view actual   = WorldPlacedItemsLoadContract::roomAt(*world, bsp.nodes[i]);
      CHECK(actual == expected);
      if(!expected.empty())
        CHECK(actual.data() == expected.data());
      }
    CHECK(WorldPlacedItemsLoadContract::roomAt(*world, bsp.nodes[1]) == "S_SINGLE");
    CHECK(WorldPlacedItemsLoadContract::roomAt(*world, bsp.nodes[2]) == "");
    CHECK(WorldPlacedItemsLoadContract::roomAt(*world, bsp.nodes[3]) == "");
    CHECK(WorldPlacedItemsLoadContract::roomAt(*world, bsp.nodes[4]) == "");
    CHECK(WorldPlacedItemsLoadContract::roomAt(*world, bsp.nodes[5]) == "");
    CHECK(WorldPlacedItemsLoadContract::roomAt(*world, bsp.nodes[6]) == "");
    CHECK(WorldPlacedItemsLoadContract::roomAt(*world, bsp.nodes[7]) == "");
    CHECK(WorldPlacedItemsLoadContract::roomAt(*world, foreignStackNode) == "");
    CHECK(WorldPlacedItemsLoadContract::roomAt(*world, foreignVec[1]) == "");
    CHECK(world->roomAt(Tempest::Vec3{-50.f, 0.f, 0.f}) == "S_SINGLE");
    CHECK(world->roomAt(Tempest::Vec3{ 50.f, 0.f, 0.f}) == "");
  }

  // 3. Large synthetic BspTree (4,096 nodes, 256 sectors) parity + paired A/B/B/A query benchmark.
  {
    constexpr size_t kNodeCount   = 4096u;
    constexpr size_t kSectorCount = 256u;

    bsp.nodes.assign(kNodeCount, makeBspLeafNode(-10.f, -10.f, 10.f, 10.f));
    bsp.sectors.clear();
    bsp.sectors.resize(kSectorCount);
    bsp.leaf_node_indices.clear();
    bsp.sectorsData.resize(kSectorCount);

    for(size_t s = 0; s < kSectorCount; ++s)
      bsp.sectors[s].name = "SECTOR_" + std::to_string(s);

    for(size_t n = 0; n < kNodeCount; ++n) {
      if(n % 17u == 0u)
        continue; // unreferenced leaf (count == 0)

      const uint32_t leafPos = static_cast<uint32_t>(bsp.leaf_node_indices.size());
      bsp.leaf_node_indices.push_back(static_cast<uint64_t>(n));
      const size_t s = n % kSectorCount;
      bsp.sectors[s].node_indices.push_back(leafPos);

      if(n % 23u == 0u) {
        // Multi-sector shared leaf (count >= 2).
        bsp.sectors[(s + 1u) % kSectorCount].node_indices.push_back(leafPos);
        }
      if(n % 31u == 0u) {
        // Same-sector duplicate node_indices referencing the same leaf (count >= 2).
        bsp.sectors[s].node_indices.push_back(leafPos);
        }
      }

    // Inject out-of-range leaf_node_indices and sector.node_indices entries.
    const uint32_t oobLeafPos = static_cast<uint32_t>(bsp.leaf_node_indices.size());
    bsp.leaf_node_indices.push_back(static_cast<uint64_t>(kNodeCount + 123u));
    bsp.sectors[0].node_indices.push_back(oobLeafPos);
    bsp.sectors[1].node_indices.push_back(oobLeafPos + 77u);

    WorldPlacedItemsLoadContract::buildBspSectorLookup(*world);

    for(size_t n = 0; n < kNodeCount; ++n) {
      const std::string_view expected = baselineRoomAt(bsp, bsp.nodes[n]);
      const std::string_view actual   = WorldPlacedItemsLoadContract::roomAt(*world, bsp.nodes[n]);
      CHECK(actual == expected);
      if(!expected.empty())
        CHECK(actual.data() == expected.data());
      }
    CHECK(WorldPlacedItemsLoadContract::roomAt(*world, foreignStackNode) == "");
    CHECK(WorldPlacedItemsLoadContract::roomAt(*world, foreignVec[2]) == "");

    constexpr size_t kQueriesPerRound = 256u;
    constexpr size_t kWarmupRounds    = 4u;
    constexpr size_t kBenchRounds     = 24u;
    std::vector<size_t> queryIndices(kQueriesPerRound);
    for(size_t q = 0; q < kQueriesPerRound; ++q)
      queryIndices[q] = (q * 61u) % kNodeCount;

    size_t expectedAcc = 0;
    for(const size_t idx : queryIndices)
      expectedAcc += baselineRoomAt(bsp, bsp.nodes[idx]).size();

    auto runBaselineBatch = [&]() -> double {
      size_t acc = 0;
      const auto t0 = Clock::now();
      for(const size_t idx : queryIndices)
        acc += baselineRoomAt(bsp, bsp.nodes[idx]).size();
      const auto t1 = Clock::now();
      CHECK(acc == expectedAcc);
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      };
    auto runIndexedBatch = [&]() -> double {
      size_t acc = 0;
      const auto t0 = Clock::now();
      for(const size_t idx : queryIndices)
        acc += WorldPlacedItemsLoadContract::roomAt(*world, bsp.nodes[idx]).size();
      const auto t1 = Clock::now();
      CHECK(acc == expectedAcc);
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      };

    for(size_t w = 0; w < kWarmupRounds; ++w) {
      (void)runBaselineBatch();
      (void)runIndexedBatch();
      }

    std::vector<double> beforeUs;
    std::vector<double> afterUs;
    beforeUs.reserve(kBenchRounds);
    afterUs.reserve(kBenchRounds);

    for(size_t r = 0; r < kBenchRounds; ++r) {
      if((r & 1u) == 0u) {
        beforeUs.push_back(runBaselineBatch());
        afterUs.push_back(runIndexedBatch());
        } else {
        afterUs.push_back(runIndexedBatch());
        beforeUs.push_back(runBaselineBatch());
        }
      }

    const TimingStats beforeStats = summarizeTimingsUs(beforeUs);
    const TimingStats afterStats  = summarizeTimingsUs(afterUs);
    std::printf("BENCH bsp_room_at nodes=%zu sectors=%zu queries_per_round=%zu rounds=%zu "
                "before_median_us=%.3f before_p95_us=%.3f after_median_us=%.3f after_p95_us=%.3f\n",
                kNodeCount, kSectorCount, kQueriesPerRound, kBenchRounds,
                beforeStats.medianUs, beforeStats.p95Us,
                afterStats.medianUs, afterStats.p95Us);
    std::fflush(stdout);
  }
  }

// Paired synthetic benchmarks on identical serialized data.
void runPairedBench(Gothic& gothic, const char* label, size_t authoredM, size_t placedK,
                    size_t substepRounds, size_t loadRounds) {
  CHECK(placedK <= authoredM);
  constexpr size_t kSubstepWarmup = 5;
  constexpr size_t kLoadWarmup    = 2;

  std::vector<uint8_t> fullSaveBytes;
  std::vector<uint8_t> placedOnlyBytes;
  {
    auto sessionSrc = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
    auto* wSrc = sessionSrc->world();
    CHECK(wSrc != nullptr);
    if(wSrc == nullptr)
      return;

    populateSyntheticPlacedWorld(*wSrc, authoredM, 1000u);
    auto& woSrc = WorldPlacedItemsLoadContract::wobj(*wSrc);
    auto  placedCopy = WorldPlacedItemsLoadContract::placedItems(woSrc);

    // Keep placedK items evenly spread across [0, authoredM); remove the rest.
    std::vector<bool> keep(authoredM, false);
    if(placedK == authoredM) {
      std::fill(keep.begin(), keep.end(), true);
      } else if(placedK > 0) {
      for(size_t k = 0; k < placedK; ++k) {
        const size_t idx = (k * authoredM) / placedK;
        keep[idx] = true;
        }
      }
    for(size_t i = authoredM; i > 0; --i) {
      const size_t idx = i - 1;
      if(!keep[idx] && placedCopy[idx].item != nullptr)
        wSrc->removeItem(*placedCopy[idx].item);
      }
    CHECK(WorldPlacedItemsLoadContract::itemArr(woSrc).size() == placedK);

    {
      Tempest::MemWriter writer(fullSaveBytes);
      Serialize          fout(writer);
      Tempest::Pixmap    emptyThumb;
      sessionSrc->save(fout, "PlacedItems Bench", emptyThumb);
    }
    {
      Tempest::MemWriter writer(placedOnlyBytes);
      Serialize          fout(writer);
      fout.setContext(wSrc);
      WorldPlacedItemsLoadContract::savePlacedItems(woSrc, fout);
    }
  }

  auto sessionBefore = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto sessionAfter  = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* wBefore      = sessionBefore->world();
  auto* wAfter       = sessionAfter->world();
  CHECK(wBefore != nullptr && wAfter != nullptr);
  if(wBefore == nullptr || wAfter == nullptr)
    return;

  populateSyntheticPlacedWorld(*wBefore, authoredM, 1000u);
  populateSyntheticPlacedWorld(*wAfter, authoredM, 1000u);

  // Sync itemArr in both worlds via an initial World::load before substep benching.
  reloadWorldFromSave(*wBefore, fullSaveBytes);
  reloadWorldFromSave(*wAfter, fullSaveBytes);

  auto& woBefore = WorldPlacedItemsLoadContract::wobj(*wBefore);
  auto& woAfter  = WorldPlacedItemsLoadContract::wobj(*wAfter);
  CHECK(WorldPlacedItemsLoadContract::placedItems(woBefore).size() == authoredM);
  CHECK(WorldPlacedItemsLoadContract::itemArr(woBefore).size() == placedK);
  CHECK(WorldPlacedItemsLoadContract::placedItems(woAfter).size() == authoredM);
  CHECK(WorldPlacedItemsLoadContract::itemArr(woAfter).size() == placedK);

  PlacedItemsLoadBypassGuard beforeBypassGuard(woBefore, true);

  // 1. Probed single run to capture search/probe counts & temporary memory metrics.
  WorldPlacedItemsLoadContract::PlacedItemsLoadProbe beforeProbe{};
  WorldPlacedItemsLoadContract::PlacedItemsLoadProbe afterProbe{};
  {
    resetWorldItemsForPlacedLoad(*wBefore);
    PlacedItemsLoadProbeGuard pg(woBefore);
    Tempest::MemReader        reader(placedOnlyBytes);
    Serialize                 fin(reader);
    fin.setContext(wBefore);
    WorldPlacedItemsLoadContract::loadPlacedItems(woBefore, fin);
    beforeProbe = pg.probe;
  }
  {
    resetWorldItemsForPlacedLoad(*wAfter);
    PlacedItemsLoadProbeGuard pg(woAfter);
    Tempest::MemReader        reader(placedOnlyBytes);
    Serialize                 fin(reader);
    fin.setContext(wAfter);
    WorldPlacedItemsLoadContract::loadPlacedItems(woAfter, fin);
    afterProbe = pg.probe;
  }

  CHECK(capturePlacedState(woBefore).placedItemIndices == capturePlacedState(woAfter).placedItemIndices);
  CHECK(WorldPlacedItemsLoadContract::placedItemCellsDirty(woBefore));
  CHECK(WorldPlacedItemsLoadContract::placedItemCellsDirty(woAfter));
  if(placedK == 0) {
    CHECK(beforeProbe.searchSteps == 0);
    CHECK(afterProbe.searchSteps == 0);
    CHECK(afterProbe.buildSteps == 0);
    CHECK(afterProbe.lookupSteps == 0);
    CHECK(afterProbe.indexBuilds == 0);
    CHECK(afterProbe.indexBytes == 0);
    CHECK(afterProbe.indexCap == 0);
    } else {
    CHECK(beforeProbe.searchSteps > 0);
    CHECK(beforeProbe.linkedNodes == placedK);
    CHECK(beforeProbe.linkedBytes > 0);
    CHECK(afterProbe.indexBuilds == 1);
    CHECK(afterProbe.indexBytes > 0);
    CHECK(afterProbe.indexCap >= authoredM);
    CHECK(afterProbe.buildSteps >= authoredM);
    CHECK(afterProbe.lookupSteps >= placedK);
    CHECK(afterProbe.searchSteps == afterProbe.buildSteps + afterProbe.lookupSteps);
    }

  // 2. Unprobed clean paired loadPlacedItems substep benchmark (alternating before/after).
  CHECK(WorldPlacedItemsLoadContract::placedItemsLoadProbe(woBefore) == nullptr);
  CHECK(WorldPlacedItemsLoadContract::placedItemsLoadProbe(woAfter) == nullptr);

  auto runSubstep = [&](World& w, WorldObjects& wo) -> double {
    resetWorldItemsForPlacedLoad(w);
    Tempest::MemReader reader(placedOnlyBytes);
    Serialize          fin(reader);
    fin.setContext(&w);
    const auto t0 = Clock::now();
    WorldPlacedItemsLoadContract::loadPlacedItems(wo, fin);
    const auto t1 = Clock::now();
    CHECK(WorldPlacedItemsLoadContract::placedItemCellsDirty(wo));
    return std::chrono::duration<double, std::micro>(t1 - t0).count();
    };

  for(size_t w = 0; w < kSubstepWarmup; ++w) {
    (void)runSubstep(*wBefore, woBefore);
    (void)runSubstep(*wAfter, woAfter);
    }

  std::vector<double> substepBeforeUs;
  std::vector<double> substepAfterUs;
  substepBeforeUs.reserve(substepRounds);
  substepAfterUs.reserve(substepRounds);

  for(size_t r = 0; r < substepRounds; ++r) {
    if((r & 1u) == 0u) {
      substepBeforeUs.push_back(runSubstep(*wBefore, woBefore));
      substepAfterUs.push_back(runSubstep(*wAfter, woAfter));
      } else {
      substepAfterUs.push_back(runSubstep(*wAfter, woAfter));
      substepBeforeUs.push_back(runSubstep(*wBefore, woBefore));
      }
    }

  // Measure index-build substep separately with probe attached (kept out of clean after_median_us).
  std::vector<double> afterBuildUs;
  afterBuildUs.reserve(substepRounds);
  for(size_t r = 0; r < substepRounds; ++r) {
    resetWorldItemsForPlacedLoad(*wAfter);
    PlacedItemsLoadProbeGuard pg(woAfter);
    Tempest::MemReader        reader(placedOnlyBytes);
    Serialize                 fin(reader);
    fin.setContext(wAfter);
    WorldPlacedItemsLoadContract::loadPlacedItems(woAfter, fin);
    CHECK(WorldPlacedItemsLoadContract::placedItemCellsDirty(woAfter));
    afterBuildUs.push_back(static_cast<double>(pg.probe.buildNs) * 0.001);
    }

  // 3. Unprobed clean paired full World::load benchmark on identical serialized saveBytes.
  auto runFullWorldLoad = [&](World& w) -> double {
    Tempest::MemReader reader(fullSaveBytes);
    Serialize          fin(reader);
    const auto         hdr = SaveGameHeader::load(fin, nullptr);
    CHECK(hdr.isCompatible());
    const auto t0 = Clock::now();
    w.load(fin);
    const auto t1 = Clock::now();
    return std::chrono::duration<double, std::milli>(t1 - t0).count();
    };

  for(size_t w = 0; w < kLoadWarmup; ++w) {
    (void)runFullWorldLoad(*wBefore);
    (void)runFullWorldLoad(*wAfter);
    }

  std::vector<double> worldLoadBeforeMs;
  std::vector<double> worldLoadAfterMs;
  worldLoadBeforeMs.reserve(loadRounds);
  worldLoadAfterMs.reserve(loadRounds);

  for(size_t r = 0; r < loadRounds; ++r) {
    if((r & 1u) == 0u) {
      worldLoadBeforeMs.push_back(runFullWorldLoad(*wBefore));
      worldLoadAfterMs.push_back(runFullWorldLoad(*wAfter));
      } else {
      worldLoadAfterMs.push_back(runFullWorldLoad(*wAfter));
      worldLoadBeforeMs.push_back(runFullWorldLoad(*wBefore));
      }
    }

  CHECK(capturePlacedState(woBefore).placedItemIndices == capturePlacedState(woAfter).placedItemIndices);

  const TimingStats substepBeforeStats = summarizeTimingsUs(substepBeforeUs);
  const TimingStats substepAfterStats  = summarizeTimingsUs(substepAfterUs);
  const TimingStats buildStats         = summarizeTimingsUs(afterBuildUs);
  const TimingStats loadBeforeStats    = summarizeTimingsMs(worldLoadBeforeMs);
  const TimingStats loadAfterStats     = summarizeTimingsMs(worldLoadAfterMs);

  const double loadBeforeMedianMs = loadBeforeStats.medianUs * 0.001;
  const double loadBeforeP95Ms    = loadBeforeStats.p95Us * 0.001;
  const double loadAfterMedianMs  = loadAfterStats.medianUs * 0.001;
  const double loadAfterP95Ms     = loadAfterStats.p95Us * 0.001;
  const double beforeSharePct     = (loadBeforeMedianMs > 0.0)
                                        ? (100.0 * (substepBeforeStats.medianUs * 0.001) / loadBeforeMedianMs)
                                        : 0.0;
  const double afterSharePct      = (loadAfterMedianMs > 0.0)
                                        ? (100.0 * (substepAfterStats.medianUs * 0.001) / loadAfterMedianMs)
                                        : 0.0;

  std::printf("BENCH %s M=%zu K=%zu substep_rounds=%zu load_rounds=%zu "
              "before_search_steps=%llu after_search_steps=%llu after_build_steps=%llu after_lookup_steps=%llu "
              "before_linked_bytes=%llu before_linked_buckets=%llu before_linked_nodes=%llu "
              "after_index_bytes=%llu after_index_cap=%llu index_builds=%llu "
              "load_placed_before_median_us=%.3f load_placed_before_p95_us=%.3f "
              "load_placed_after_median_us=%.3f load_placed_after_p95_us=%.3f "
              "load_placed_after_build_median_us=%.3f load_placed_after_build_p95_us=%.3f "
              "world_load_before_median_ms=%.3f world_load_before_p95_ms=%.3f "
              "world_load_after_median_ms=%.3f world_load_after_p95_ms=%.3f "
              "substep_before_share_pct=%.2f substep_after_share_pct=%.2f\n",
              label, authoredM, placedK, substepRounds, loadRounds,
              static_cast<unsigned long long>(beforeProbe.searchSteps),
              static_cast<unsigned long long>(afterProbe.searchSteps),
              static_cast<unsigned long long>(afterProbe.buildSteps),
              static_cast<unsigned long long>(afterProbe.lookupSteps),
              static_cast<unsigned long long>(beforeProbe.linkedBytes),
              static_cast<unsigned long long>(beforeProbe.linkedBuckets),
              static_cast<unsigned long long>(beforeProbe.linkedNodes),
              static_cast<unsigned long long>(afterProbe.indexBytes),
              static_cast<unsigned long long>(afterProbe.indexCap),
              static_cast<unsigned long long>(afterProbe.indexBuilds),
              substepBeforeStats.medianUs, substepBeforeStats.p95Us,
              substepAfterStats.medianUs, substepAfterStats.p95Us,
              buildStats.medianUs, buildStats.p95Us,
              loadBeforeMedianMs, loadBeforeP95Ms,
              loadAfterMedianMs, loadAfterP95Ms,
              beforeSharePct, afterSharePct);
  std::fflush(stdout);
  }

} // namespace

int main() {
  const fs::path repoRoot(MODKIT_REPO_ROOT);
  const auto     stamp = std::to_string(Clock::now().time_since_epoch().count());
  const TempDirGuard tmpGuard{fs::temp_directory_path() / ("gothic_world_placed_items_load_contract_" + stamp)};
  const fs::path gameDir  = tmpGuard.path / "game";
  const fs::path modsDir  = tmpGuard.path / "mods";

  try {
    prepareStandalonePackage(repoRoot, gameDir);
    fs::create_directories(modsDir);

    const std::string gameArg = gameDir.string();
    const std::string modsArg = modsDir.string();
    const std::string coreArg = (repoRoot / "assets" / "engine-core").string();
    const char*       argv[]  = {
      "gothic-world-placed-items-load-contract",
      "--game", gameArg.c_str(),
      "--mods", modsArg.c_str(),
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

    testEndToEndSaveLoadParity(gothic);
    testCountZeroBehavior(gothic);
    testCountPositiveEmptyPlacedItems(gothic);
    testDuplicateAuthoredZenId(gothic);
    testInvalidDataRejections(gothic);
    testBoundaryZenIds(gothic);
    testMissingPlacements(gothic);
    testZeroLingeringState(gothic);

    testBindComponentsContractAndBench(gothic, gameDir, tmpGuard.path);
    testBspRoomAtContractAndBench(gothic);

    runPairedBench(gothic, "count_zero", 1000u, 0u, 50u, 15u);
    runPairedBench(gothic, "small_sparse", 256u, 16u, 50u, 15u);
    runPairedBench(gothic, "medium_sparse", 1000u, 32u, 50u, 15u);
    runPairedBench(gothic, "dense", 4096u, 4096u, 25u, 11u);
    }
  catch(const std::exception& e) {
    std::fprintf(stderr, "UNCAUGHT EXCEPTION: %s\n", e.what());
    ++failCount;
    }

  if(failCount != 0) {
    std::fprintf(stderr, "gothic-world-placed-items-load-contract: %d failure(s)\n", failCount);
    return 1;
    }
  std::printf("gothic-world-placed-items-load-contract: ALL PASSED\n");
  return 0;
  }
