#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>

#include "graphics/pfx/firehaze.h"
#include "graphics/pfx/gpuparticles.h"

namespace {

int checks = 0;

void fail(const std::string& msg) {
  std::cerr << "FAIL: " << msg << "\n";
  std::exit(1);
  }

void expect(bool cond, const std::string& msg) {
  ++checks;
  if(!cond)
    fail(msg);
  }

void testLayouts() {
  expect(sizeof(GpuPfx::ParticleGpu) == 64, "ParticleGpu must be 64 bytes (4x vec4)");
  expect(sizeof(GpuPfx::SpawnCmdGpu) == 80, "SpawnCmdGpu must be 80 bytes (5x vec4)");
  expect(GpuPfx::OffsetEmitDispatch == 32, "emit dispatch offset");
  expect(GpuPfx::OffsetSimDispatch == 48, "sim dispatch offset");
  expect(GpuPfx::OffsetDrawAdd == 64, "draw add indirect offset");
  expect(GpuPfx::OffsetDrawAlpha == 80, "draw alpha indirect offset");
  expect(GpuPfx::CountersBytes == 96, "counters buffer size");
  expect(GpuPfx::Capacity == 65536u, "pool capacity 65536");
  }

void testQuotaPlanner() {
  // Empty pool, normal spawn
  {
    const auto q = GpuPfx::planQuota(250u, 65536u, 0u);
    expect(q.granted == 250u, "normal spawn granted");
    expect(q.newDead == 65536u - 250u, "dead count decremented");
    expect(q.deadBase == q.newDead, "dead base matches newDead");
    expect(q.aliveBase == 0u, "alive base 0");
    expect(q.newAliveIn == 250u, "new alive in");
    expect(q.emitGroups == 4u, "250 -> 4 workgroups of 64");
    expect(q.simGroups == 4u, "sim 4 workgroups");
  }
  // Exact capacity saturation — must never underflow deadCount or exceed capacity
  {
    const auto q = GpuPfx::planQuota(5000u, 1200u, 64336u);
    expect(q.granted == 1200u, "clamped to deadCount");
    expect(q.newDead == 0u, "deadCount reaches 0 cleanly");
    expect(q.newAliveIn == 65536u, "aliveIn reaches capacity cleanly");
    expect(q.emitGroups == 19u, "ceil(1200/64)=19");
    expect(q.simGroups == 1024u, "65536/64=1024");
  }
  // Pool already full
  {
    const auto q = GpuPfx::planQuota(1000u, 0u, 65536u);
    expect(q.granted == 0u, "0 granted when full");
    expect(q.newDead == 0u, "dead stays 0");
    expect(q.newAliveIn == 65536u, "alive stays at capacity");
    expect(q.emitGroups == 0u, "0 emit workgroups");
    expect(q.simGroups == 1024u, "sim still runs all alive");
  }
  // Zero request on idle pool
  {
    const auto q = GpuPfx::planQuota(0u, 65536u, 0u);
    expect(q.granted == 0u && q.emitGroups == 0u && q.simGroups == 0u, "idle zero groups");
  }
  // Defends against corrupted deadCount/aliveCountIn > capacity
  {
    const auto q = GpuPfx::planQuota(100u, 99999u, 65530u, 65536u);
    expect(q.granted == 6u, "bounded by capacity - aliveIn");
    expect(q.newAliveIn == 65536u, "never exceeds capacity");
  }
  }

void testPackingAndPresets() {
  const GpuPfx::Kind kinds[] = {
    GpuPfx::Kind::Sparks,
    GpuPfx::Kind::Embers,
    GpuPfx::Kind::Snow,
    GpuPfx::Kind::Steam,
    GpuPfx::Kind::DebrisWood,
    GpuPfx::Kind::DebrisStone,
    GpuPfx::Kind::DebrisIce,
    GpuPfx::Kind::Water,
    GpuPfx::Kind::Leaf,
    GpuPfx::Kind::Twig,
    };
  uint32_t offset = 0u;
  for(auto k : kinds) {
    auto p = GpuPfx::preset(k, {10.f, 20.f, 30.f}, 128u);
    expect(p.count == 128u, "preset count");
    expect(p.lifeMin > 0.f && p.lifeMax >= p.lifeMin, "preset life range");
    expect(p.sizeMin > 0.f && p.sizeMax >= p.sizeMin, "preset size range");
    const auto cmd = GpuPfx::packSpawnCmd(p, offset, 0x1234u);
    expect(cmd.prefixOffset == offset, "prefixOffset preserved");
    expect(cmd.count == 128u, "count preserved");
    expect((cmd.kindFlagsMin & 0xFFu) == uint32_t(k), "kind unpacked");
    expect(((cmd.kindFlagsMin >> 8u) & 0xFFu) == p.flags, "flags unpacked");
    expect((cmd.seedMax & 0xFFFFu) == 0x1234u, "seed unpacked");
    const float unpackedMin = float(cmd.kindFlagsMin >> 16u) * 0.01f;
    const float unpackedMax = float(cmd.seedMax >> 16u) * 0.01f;
    expect(std::abs(unpackedMin - p.sizeMin) < 0.02f, "sizeMin unpacked within 0.02 cm");
    expect(std::abs(unpackedMax - p.sizeMax) < 0.02f, "sizeMax unpacked within 0.02 cm");
    const float dirLen = std::sqrt(cmd.dirSpread.x * cmd.dirSpread.x +
                                   cmd.dirSpread.y * cmd.dirSpread.y +
                                   cmd.dirSpread.z * cmd.dirSpread.z);
    expect(std::abs(dirLen - 1.f) < 1e-4f, "dir normalized");
    offset += 128u;
    }

  // Zero direction fallback to +Y
  auto zeroDir = GpuPfx::preset(GpuPfx::Kind::Sparks, {0, 0, 0}, 1u);
  zeroDir.dir  = {0.f, 0.f, 0.f};
  const auto zc = GpuPfx::packSpawnCmd(zeroDir, 0u, 1u);
  expect(std::abs(zc.dirSpread.y - 1.f) < 1e-5f, "zero dir falls back to +Y");

  // Additive vs alpha split
  expect((GpuPfx::preset(GpuPfx::Kind::Sparks, {}, 1u).flags & GpuPfx::FlagAdditive) != 0u, "sparks additive");
  expect((GpuPfx::preset(GpuPfx::Kind::Embers, {}, 1u).flags & GpuPfx::FlagAdditive) != 0u, "embers additive");
  expect((GpuPfx::preset(GpuPfx::Kind::Snow, {}, 1u).flags & GpuPfx::FlagAdditive) == 0u, "snow alpha");
  expect((GpuPfx::preset(GpuPfx::Kind::Steam, {}, 1u).flags & GpuPfx::FlagAdditive) == 0u, "steam alpha");
  expect((GpuPfx::preset(GpuPfx::Kind::DebrisWood, {}, 1u).flags & GpuPfx::FlagBounce) != 0u, "debris bounces");
  expect((GpuPfx::preset(GpuPfx::Kind::DebrisIce, {}, 1u).flags & GpuPfx::FlagBounce) != 0u, "ice debris bounces");
  }

void testClassifiersAndSwitches() {
  // Fire emitters accepted
  expect(GpuPfx::isFireEmitterName("FIRE"), "FIRE");
  expect(GpuPfx::isFireEmitterName("FIRE_CAMPFIRE"), "FIRE_CAMPFIRE");
  expect(GpuPfx::isFireEmitterName("TORCH_FLAME"), "TORCH_FLAME");
  expect(GpuPfx::isFireEmitterName("spellfx_firebolt_cast"), "lowercase firebolt");
  expect(GpuPfx::isFireEmitterName("PYRO_FLAME"), "PYRO_FLAME");
  expect(GpuPfx::isFireEmitterName("CITY_HEARTH_01"), "CITY_HEARTH_01");
  expect(GpuPfx::isFireEmitterName("FORGE_FIRE"), "FORGE_FIRE");

  // Non-fire / smoke / candles / water excluded
  expect(!GpuPfx::isFireEmitterName(""), "empty");
  expect(!GpuPfx::isFireEmitterName("FIRE_SMOKE"), "FIRE_SMOKE excluded");
  expect(!GpuPfx::isFireEmitterName("CANDLE_FLAME"), "CANDLE_FLAME excluded");
  expect(!GpuPfx::isFireEmitterName("FIRE_LIGHT"), "FIRE_LIGHT excluded");
  expect(!GpuPfx::isFireEmitterName("TORCH_SPARKS"), "TORCH_SPARKS excluded");
  expect(!GpuPfx::isFireEmitterName("FIRE_HAZE"), "FIRE_HAZE excluded");
  expect(!GpuPfx::isFireEmitterName("WATERFALL_MIST"), "WATERFALL_MIST excluded");
  expect(!GpuPfx::isFireEmitterName("DUST_CLOUD"), "DUST_CLOUD excluded");
  expect(!GpuPfx::isFireEmitterName("OWN_LAMP_FLAME"), "LAMP excluded from sparks");
  expect(!GpuPfx::isFireEmitterName("STREET_LANTERN_FIRE"), "LANTERN excluded from sparks");

  // Auto fire embers skip authored particles.d & flipbook fires (already have OWN_*_SPARKS)
  expect(GpuPfx::shouldEmitAutoFireEmbers("FIRE_HOT", false, false), "vanilla FIRE_HOT gets auto embers");
  expect(!GpuPfx::shouldEmitAutoFireEmbers("OWN_CAMP_FLAME", true, true), "authored flipbook skips duplicate embers");
  expect(!GpuPfx::shouldEmitAutoFireEmbers("OWN_TORCH_FLAME", true, false), "authored own fire skips duplicate embers");
  expect(!GpuPfx::shouldEmitAutoFireEmbers("OWN_POT_FIRE_FB", false, true), "flipbook fire skips duplicate embers");
  expect(!GpuPfx::shouldEmitAutoFireEmbers("OWN_LAMP_CANDLE", false, false), "lamp candle skips embers");

  // Surface debris mapping
  expect(GpuPfx::debrisKindForSurface(asset::MaterialGroup::WOOD) == GpuPfx::Kind::DebrisWood, "wood -> DebrisWood");
  expect(GpuPfx::debrisKindForSurface(asset::MaterialGroup::STONE) == GpuPfx::Kind::DebrisStone, "stone -> DebrisStone");
  expect(GpuPfx::debrisKindForSurface(asset::MaterialGroup::METAL) == GpuPfx::Kind::DebrisStone, "metal -> DebrisStone");

  // Kind parser
  GpuPfx::Kind parsed = GpuPfx::Kind::Sparks;
  expect(GpuPfx::parseKind("sparks", parsed) && parsed == GpuPfx::Kind::Sparks, "parse sparks");
  expect(GpuPfx::parseKind("embers", parsed) && parsed == GpuPfx::Kind::Embers, "parse embers");
  expect(GpuPfx::parseKind("snow", parsed) && parsed == GpuPfx::Kind::Snow, "parse snow");
  expect(GpuPfx::parseKind("steam", parsed) && parsed == GpuPfx::Kind::Steam, "parse steam");
  expect(GpuPfx::parseKind("wood", parsed) && parsed == GpuPfx::Kind::DebrisWood, "parse wood");
  expect(GpuPfx::parseKind("stone", parsed) && parsed == GpuPfx::Kind::DebrisStone, "parse stone");
  expect(GpuPfx::parseKind("ice", parsed) && parsed == GpuPfx::Kind::DebrisIce, "parse ice");
  expect(!GpuPfx::parseKind("unknown", parsed), "reject unknown kind");

  // Switch precedence: bench > env > ini
  GpuPfx::setBenchSwitch(-1);
  GpuPfx::setSwitch(true);
  expect(GpuPfx::enabled(), "default enabled");
  GpuPfx::setSwitch(false);
  expect(!GpuPfx::enabled(), "ini disables");
  GpuPfx::setBenchSwitch(1);
  expect(GpuPfx::enabled(), "bench on overrides ini off");
  GpuPfx::setBenchSwitch(0);
  expect(!GpuPfx::enabled(), "bench off disables");
  GpuPfx::setBenchSwitch(-1);
  GpuPfx::setSwitch(true);
  }

void testFireHazeClassifierAndSelection() {
  // Fire scale classification
  expect(FireHaze::classifyFireScale("FIRE_HOT") == FireHaze::Scale::Large, "FIRE_HOT -> Large");
  expect(FireHaze::classifyFireScale("FIRE_MEDIUM") == FireHaze::Scale::Large, "FIRE_MEDIUM -> Large");
  expect(FireHaze::classifyFireScale("CAMPFIRE_01") == FireHaze::Scale::Large, "CAMPFIRE -> Large");
  expect(FireHaze::classifyFireScale("CITY_HEARTH") == FireHaze::Scale::Large, "HEARTH -> Large");
  expect(FireHaze::classifyFireScale("TORCH_FIRE") == FireHaze::Scale::Small, "TORCH_FIRE -> Small");
  expect(FireHaze::classifyFireScale("FIRE_SMALL") == FireHaze::Scale::Small, "FIRE_SMALL -> Small");
  expect(FireHaze::classifyFireScale("FIRE_SMOKE") == FireHaze::Scale::None, "FIRE_SMOKE -> None");
  expect(FireHaze::classifyFireScale("CANDLE_FLAME") == FireHaze::Scale::None, "CANDLE -> None");
  expect(FireHaze::isAutoHazeName(FireHaze::AutoHazeSmallName), "AutoHazeSmallName matches prefix");
  expect(FireHaze::isAutoHazeName(FireHaze::AutoHazeLargeName), "AutoHazeLargeName matches prefix");
  expect(!FireHaze::isAutoHazeName("OWN_CAMP_HAZE"), "explicit particles.d haze does not match auto prefix");

  // Selection: explicit haze deduplication, co-located merging, range culling, 16-slot cap
  std::vector<FireHaze::Source> cands;
  cands.push_back({{100.f, 0.f, 0.f}, FireHaze::Scale::Small});  // covered by explicit haze at (150, 0, 0)
  cands.push_back({{400.f, 0.f, 0.f}, FireHaze::Scale::Small});  // merges with Large 30 cm away -> Large
  cands.push_back({{430.f, 0.f, 0.f}, FireHaze::Scale::Large});
  cands.push_back({{2200.f, 0.f, 0.f}, FireHaze::Scale::Large}); // beyond 16 m -> culled
  for(int i = 0; i < 20; ++i)
    cands.push_back({{500.f + float(i) * 75.f, 0.f, 200.f}, FireHaze::Scale::Large});

  std::vector<Tempest::Vec3> explicitPos = {{150.f, 0.f, 0.f}};
  std::vector<FireHaze::Source> selected;
  FireHaze::selectClosestSources(cands, explicitPos, {0.f, 0.f, 0.f}, selected);
  expect(selected.size() == FireHaze::MaxSlots, "selected capped at MaxSlots (16)");
  expect(selected[0].scale == FireHaze::Scale::Large, "merged closest fire promoted to Large");
  expect((selected[0].pos - Tempest::Vec3(400.f, 0.f, 0.f)).length() < 1.f, "explicit haze fire skipped, closest uncovered kept");

  // Switch precedence
  FireHaze::setBenchSwitch(-1);
  FireHaze::setSwitch(true);
  expect(FireHaze::enabled(), "firehaze default enabled");
  FireHaze::setSwitch(false);
  expect(!FireHaze::enabled(), "firehaze ini off");
  FireHaze::setBenchSwitch(1);
  expect(FireHaze::enabled(), "firehaze bench on overrides ini");
  FireHaze::setBenchSwitch(0);
  expect(!FireHaze::enabled(), "firehaze bench off disables");
  FireHaze::setBenchSwitch(-1);
  FireHaze::setSwitch(true);
  }

} // namespace

int main() {
  testLayouts();
  testQuotaPlanner();
  testPackingAndPresets();
  testClassifiersAndSwitches();
  testFireHazeClassifierAndSelection();
  std::cout << "gpu_particles_test: " << checks << " checks passed\n";
  return 0;
  }
