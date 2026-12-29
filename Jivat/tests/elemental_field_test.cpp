#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include <Tempest/MemReader>
#include <Tempest/MemWriter>

#include <Jolt/Jolt.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>

#include "asset/modeltypes.h"
#include "asset/worldmesh.h"
#include "graphics/bounds.h"
#include "graphics/envfield.h"
#include "graphics/mesh/skeleton.h"
#include "graphics/watermap.h"
#include "physics/collisionworld.h"
#include "physics/itemwakepath.h"
#include "physics/dynamicworld.h"
#include "physics/elementalfield.h"
#include "physics/fracture.h"
#include "savearchive.h"
#include "world/simeventbus.h"
#include "world/simscheduler.h"
#include "world/statuseffects.h"
#include "world/world.h"

namespace {

int passed = 0;
int failed = 0;

void check(bool cond, const char* msg) {
  if(cond) {
    ++passed;
    } else {
    ++failed;
    std::fprintf(stderr, "FAIL: %s\n", msg);
    }
  }

void testZeroCostIdle() {
  ElementalField f;
  check(f.empty(), "fresh ElementalField is empty");
  std::vector<ElementalField::VfxEvent> vfx;
  f.tick(0.016f, {4.f, 0.f, 0.f}, &vfx);
  check(f.empty(), "idle tick keeps field empty");
  check(vfx.empty(), "idle tick emits zero VFX events");
  const auto st = f.stats();
  check(st.activeCells == 0u && st.tickUs == 0u, "idle tick has 0 cells and 0 us");

  std::vector<ElementalField::CellSnapshot> snap;
  f.collectSnapshot(snap);
  std::vector<uint8_t> rgba;
  check(!EnvField::rasterize(snap, -6400.f, -6400.f, rgba), "empty snapshot rasterizes false");
  check(rgba.size() == size_t(EnvField::GridSize) * size_t(EnvField::GridSize) * 4u, "rasterize buffer size");
  }

void testWindDrivenFireSpread() {
  ElementalField f;
  // Ignite small fire at origin (radius 100 cm) with strong wind blowing along +X (6 m/s)
  f.addFire({50.f, 0.f, 50.f}, 100.f, 1.0f, 1.0f);
  std::vector<ElementalField::VfxEvent> vfx;
  for(int i = 0; i < 160; ++i)
    f.tick(0.05f, {6.0f, 0.f, 0.f}, &vfx);

  const auto downwind = f.sample({250.f, 0.f, 50.f});
  const auto upwind   = f.sample({-150.f, 0.f, 50.f});
  check(downwind.temp > upwind.temp + 0.10f, "fire spreads significantly faster downwind than upwind");
  check(downwind.burn > 0.05f,               "downwind meadow accumulates scorch burn scar");
  check(!vfx.empty(),                        "active fire emits spark/ember VFX events");

  const auto st = f.stats();
  check(st.activeCells > 1u && st.burningCells > 0u, "active fire reports burning cells");
  }

void testFireMeltsIceAndSpawnsSteam() {
  ElementalField f;
  f.addFrost({50.f, 0.f, 50.f}, 120.f, 1.0f);
  const float initialFrost = f.sample({50.f, 0.f, 50.f}).frost;
  check(initialFrost > 0.5f, "initial frost crust established");

  // Apply fire over frozen zone
  f.addFire({50.f, 0.f, 50.f}, 120.f, 0.9f, 0.8f);
  std::vector<ElementalField::VfxEvent> vfx;
  for(int i = 0; i < 60; ++i)
    f.tick(0.05f, {0.f, 0.f, 0.f}, &vfx);

  const auto after = f.sample({50.f, 0.f, 50.f});
  check(after.frost < initialFrost * 0.35f, "fire melts frost crust");
  bool sawSteam = false;
  for(const auto& ev : vfx)
    if(ev.kind == ElementalField::VfxEvent::Kind::Steam)
      sawSteam = true;
  check(sawSteam, "fire meeting frost emits Steam VFX");
  }

void testWaterExtinguishesFire() {
  ElementalField f;
  f.addFire({50.f, 0.f, 50.f}, 150.f, 1.0f, 1.0f);
  const float hotTemp = f.sample({50.f, 0.f, 50.f}).temp;
  check(hotTemp > 0.7f, "fire starts hot");

  f.addWater({50.f, 0.f, 50.f}, 200.f, 1.0f);
  std::vector<ElementalField::VfxEvent> vfx;
  for(int i = 0; i < 40; ++i)
    f.tick(0.05f, {0.f, 0.f, 0.f}, &vfx);

  const auto cooled = f.sample({50.f, 0.f, 50.f});
  check(cooled.temp < 0.25f, "water extinguishes fire");
  bool sawSteam = false;
  for(const auto& ev : vfx)
    if(ev.kind == ElementalField::VfxEvent::Kind::Steam)
      sawSteam = true;
  check(sawSteam, "water extinguishing fire spawns Steam VFX");
  }

void testWetSurfaceFreezesFaster() {
  ElementalField dryF, wetF;
  wetF.addWater({50.f, 0.f, 50.f}, 150.f, 1.0f);

  dryF.addFrost({50.f, 0.f, 50.f}, 150.f, 0.45f);
  wetF.addFrost({50.f, 0.f, 50.f}, 150.f, 0.45f);
  for(int i = 0; i < 20; ++i) {
    dryF.tick(0.05f, {0.f, 0.f, 0.f});
    wetF.tick(0.05f, {0.f, 0.f, 0.f});
    }

  const float dryFrost = dryF.sample({50.f, 0.f, 50.f}).frost;
  const float wetFrost = wetF.sample({50.f, 0.f, 50.f}).frost;
  check(wetFrost > dryFrost + 0.15f, "wet surface freezes faster than dry surface");
  }

void testEnvFieldClipmapRasterize() {
  float ox = 0.f, oz = 0.f;
  EnvField::snapOrigin(350.f, -240.f, ox, oz);
  check(std::fmod(std::fabs(ox), EnvField::CellSizeCm) < 1e-4f, "origin X snapped to 100cm cell grid");
  check(std::fmod(std::fabs(oz), EnvField::CellSizeCm) < 1e-4f, "origin Z snapped to 100cm cell grid");

  ElementalField f;
  f.addFire ({350.f, 0.f, -240.f}, 150.f, 1.0f, 1.0f);
  f.addFrost({850.f, 0.f, -240.f}, 150.f, 1.0f);

  std::vector<ElementalField::CellSnapshot> snap;
  f.collectSnapshot(snap);
  std::vector<uint8_t> rgba;
  check(EnvField::rasterize(snap, ox, oz, rgba), "active field rasterizes non-empty RGBA8 clipmap");

  const int32_t baseIx = int32_t(std::floor(ox / EnvField::CellSizeCm));
  const int32_t baseIz = int32_t(std::floor(oz / EnvField::CellSizeCm));
  const int32_t fx     = ElementalField::worldToCell(350.f) - baseIx;
  const int32_t fz     = ElementalField::worldToCell(-240.f) - baseIz;
  const size_t  fIdx   = (size_t(fz) * size_t(EnvField::GridSize) + size_t(fx)) * 4u;
  check(rgba[fIdx + 0u] > 180u, "fire cell packs high heat in R channel");
  check(rgba[fIdx + 1u] > 80u,  "fire cell packs burn in G channel");
  check(rgba[fIdx + 3u] > 150u, "fire cell packs updraft in A channel");

  const int32_t ix   = ElementalField::worldToCell(850.f) - baseIx;
  const size_t  iIdx = (size_t(fz) * size_t(EnvField::GridSize) + size_t(ix)) * 4u;
  check(rgba[iIdx + 2u] > 180u, "frost cell packs high frost in B channel");
  }

void testSwitchesAndClear() {
  ElementalCfg::setBenchSwitch(-1);
  ElementalCfg::setSwitch(true);
  check(ElementalCfg::enabled(), "INI on -> enabled");
  ElementalCfg::setSwitch(false);
  check(!ElementalCfg::enabled(), "INI off -> disabled");
  ElementalCfg::setBenchSwitch(1);
  check(ElementalCfg::enabled(), "bench=1 overrides INI off");
  ElementalCfg::setBenchSwitch(0);
  check(!ElementalCfg::enabled(), "bench=0 disables field");
  ElementalCfg::setBenchSwitch(-1);
  ElementalCfg::setSwitch(true);

  ElementalField f;
  f.addFire({0.f, 0.f, 0.f}, 200.f, 1.f, 1.f);
  check(!f.empty(), "field non-empty after addFire");
  f.clear();
  check(f.empty(), "clear empties ElementalField");
  }

void testSaveLoadRoundtrip() {
  // 1. Non-empty field roundtrip preserves fire & frost cells.
  ElementalField src;
  src.addFire ({150.f, 10.f, 150.f}, 180.f, 0.95f, 1.0f);
  src.addFrost({650.f, 10.f, 150.f}, 180.f, 0.90f);
  const auto srcFire  = src.sample({150.f, 10.f, 150.f});
  const auto srcFrost = src.sample({650.f, 10.f, 150.f});

  std::vector<uint8_t> bytes;
  {
    Tempest::MemWriter wr(bytes);
    SaveArchive fout(wr);
    src.save(fout);
  }

  ElementalField dst;
  {
    Tempest::MemReader rd(bytes);
    SaveArchive fin(rd);
    dst.load(fin);
  }

  const auto dstFire  = dst.sample({150.f, 10.f, 150.f});
  const auto dstFrost = dst.sample({650.f, 10.f, 150.f});
  check(!dst.empty(), "loaded ElementalField is non-empty");
  check(std::fabs(dstFire.temp - srcFire.temp) < 1e-4f, "save/load preserves fire temperature");
  check(std::fabs(dstFire.burn - srcFire.burn) < 1e-4f, "save/load preserves scorch burn");
  check(std::fabs(dstFrost.frost - srcFrost.frost) < 1e-4f, "save/load preserves frost crust");
  check(dst.isSlippery({650.f, 10.f, 150.f}), "frozen cell reports slippery after load");
  check(!dst.isSlippery({150.f, 10.f, 150.f}), "burning cell is not slippery");

  // 2. Empty field writes no optional archive entry; loading old archive clears prior state.
  std::vector<uint8_t> emptyBytes;
  {
    Tempest::MemWriter wr(emptyBytes);
    SaveArchive fout(wr);
    ElementalField emptyField;
    emptyField.save(fout);
  }
  {
    Tempest::MemReader rd(emptyBytes);
    SaveArchive fin(rd);
    check(!fin.setEntry("worlds/", fin.worldName(), "/elemental-field"),
          "empty field omits optional elemental-field archive entry");
  }
  {
    Tempest::MemReader rd(emptyBytes);
    SaveArchive fin(rd);
    dst.load(fin);
    check(dst.empty(), "loading archive without elemental-field clears prior cells");
  }
  }

void testFractureElementalModifiers() {
  check(fracturePropFlammable("crate", asset::MaterialGroup::STONE), "crate is flammable");
  check(fracturePropFlammable("barrel", asset::MaterialGroup::STONE), "barrel is flammable");
  check(fracturePropFlammable("fence", asset::MaterialGroup::STONE), "fence is flammable");
  check(fracturePropFlammable("table", asset::MaterialGroup::STONE), "table is flammable");
  check(fracturePropFlammable("custom", asset::MaterialGroup::WOOD), "WOOD material is flammable");
  check(!fracturePropFlammable("pot", asset::MaterialGroup::STONE), "stone pot is not flammable");

  check(std::fabs(fractureFrostDamageScale(0.0f) - 1.0f) < 1e-5f, "no frost -> 1.0x damage");
  check(std::fabs(fractureFrostDamageScale(0.2f) - 1.0f) < 1e-5f, "sub-threshold frost -> 1.0x damage");
  check(fractureFrostDamageScale(1.0f) > 2.1f, "full frost amplifies fracture damage (>2.1x)");
  check(std::fabs(fractureFrostReachScale(0.0f) - 1.0f) < 1e-5f, "no frost -> 1.0x bond reach");
  check(fractureFrostReachScale(1.0f) > 1.7f, "full frost expands fracture bond reach (>1.7x)");
  }

void testSpellElementClassification() {
  check(World::classifySpellElement("FIREBOLT") == World::SpellElement::Fire, "FIREBOLT -> Fire");
  check(World::classifySpellElement("InstantFireball") == World::SpellElement::Fire, "InstantFireball -> Fire");
  check(World::classifySpellElement("ChargeFireball") == World::SpellElement::Fire, "ChargeFireball -> Fire");
  check(World::classifySpellElement("FireStorm") == World::SpellElement::Fire, "FireStorm -> Fire");
  check(World::classifySpellElement("FireRain") == World::SpellElement::Fire, "FireRain -> Fire");
  check(World::classifySpellElement("Pyrokinesis") == World::SpellElement::Fire, "Pyrokinesis -> Fire");
  check(World::classifySpellElement("IceBolt") == World::SpellElement::Ice, "IceBolt -> Ice");
  check(World::classifySpellElement("IceCube") == World::SpellElement::Ice, "IceCube -> Ice");
  check(World::classifySpellElement("IceLance") == World::SpellElement::Ice, "IceLance -> Ice");
  check(World::classifySpellElement("IceWave") == World::SpellElement::Ice, "IceWave -> Ice");
  check(World::classifySpellElement("WaterFist") == World::SpellElement::Water, "WaterFist -> Water");
  check(World::classifySpellElement("Geyser") == World::SpellElement::Water, "Geyser -> Water");
  check(World::classifySpellElement("WindFist") == World::SpellElement::None, "WindFist -> None");
  check(World::classifySpellElement("Light") == World::SpellElement::None, "Light -> None");
  check(World::classifySpellElement("") == World::SpellElement::None, "empty tag -> None");
  }

// fromBelow: the water is found from under it too, as bodies in it ask.
asset::WorldMesh makeWaterBasinMesh(bool fromBelow = false) {
  asset::WorldMesh mesh;
  mesh.materials.resize(2);
  mesh.materials[0].group = asset::MaterialGroup::STONE; // seabed at y = -400 cm
  mesh.materials[1].group = asset::MaterialGroup::WATER; // water surface at y = 0 cm

  auto addQuad = [&](float y, uint32_t matIdx, float halfSpan) {
    const uint32_t v0 = uint32_t(mesh.vertices.size());
    mesh.vertices.push_back({-halfSpan, y, -halfSpan});
    mesh.vertices.push_back({-halfSpan, y,  halfSpan});
    mesh.vertices.push_back({ halfSpan, y,  halfSpan});
    mesh.vertices.push_back({ halfSpan, y, -halfSpan});
    mesh.polygons.vertex_indices.insert(mesh.polygons.vertex_indices.end(),
                                        {v0, v0 + 2u, v0 + 1u, v0, v0 + 3u, v0 + 2u});
    mesh.polygons.material_indices.insert(mesh.polygons.material_indices.end(), {matIdx, matIdx});
    };

  addQuad(-400.f, 0u, 800.f);
  addQuad(   0.f, 1u, 800.f);
  if(fromBelow) {
    auto& ids = mesh.polygons.vertex_indices;
    for(const uint32_t i : {4u, 5u, 6u, 4u, 6u, 7u})
      ids.push_back(i);
    mesh.polygons.material_indices.insert(mesh.polygons.material_indices.end(), {1u, 1u});
    }
  return mesh;
  }

void testDynamicWorldIceBridgeOverWater() {
  const auto mesh = makeWaterBasinMesh();
  DynamicWorld dyn(nullptr, mesh);
  ElementalField field;

  // Idle check: zero ice slabs, landRay hits seabed at -400 cm.
  dyn.tickElemental(field, 0.016f, {50.f, 0.f, 50.f}, true);
  check(dyn.elementalStats().iceSlabs == 0u, "idle DynamicWorld has 0 ice slabs");
  const auto beforeRay = dyn.landRay({50.f, 150.f, 50.f}, 1000.f);
  check(beforeRay.hasCol && std::fabs(beforeRay.v.y - (-400.f)) < 5.f,
        "unfrozen water lets landRay hit seabed at -400 cm");

  // Freeze water around (50, 0, 50) -> Jolt ice slabs appear with top at waterY + 2 cm.
  field.addFrost({50.f, 0.f, 50.f}, 240.f, 1.0f);
  dyn.tickElemental(field, 0.016f, {50.f, 0.f, 50.f}, true);
  const auto frozenStats = dyn.elementalStats();
  check(frozenStats.iceSlabs >= 9u, "freezing open water creates Jolt ice-crust slabs");
  check(dyn.isOnFrozenWater({50.f, 2.f, 50.f}), "position on slab reports isOnFrozenWater");
  const auto iceRay = dyn.landRay({50.f, 150.f, 50.f}, 1000.f);
  check(iceRay.hasCol && std::fabs(iceRay.v.y - 2.f) < 2.f,
        "frozen water supports solid walk surface at waterY + 2 cm");

  // Melt/clear ice -> slabs removed and landRay drops back to seabed.
  field.clear();
  dyn.tickElemental(field, 0.016f, {50.f, 0.f, 50.f}, true);
  check(dyn.elementalStats().iceSlabs == 0u, "clearing frost removes all Jolt ice slabs");
  check(!dyn.isOnFrozenWater({50.f, 2.f, 50.f}), "cleared water no longer reports isOnFrozenWater");
  const auto afterRay = dyn.landRay({50.f, 150.f, 50.f}, 1000.f);
  check(afterRay.hasCol && std::fabs(afterRay.v.y - (-400.f)) < 5.f,
        "melted water restores open seabed raycast");
  }

// #2405: one slab of a bridge melts under a load, the next ones stay.
void testIceMeltsUnderLoad() {
  using Tempest::Vec3;
  const auto freeze = [](ElementalField& field, std::initializer_list<int> cells) {
    field.clear();
    for(const int i : cells)
      field.addFrost({float(i) * 100.f + 50.f, 0.f, 50.f}, 50.f, 1.f);
    };
  const auto place = [](float x, float y) {
    Tempest::Matrix4x4 m = Tempest::Matrix4x4::mkIdentity();
    m.translate(x, y, 50.f);
    return m;
    };
  Bounds box;
  const Vec3 size[2] = {{-20.f, -20.f, -20.f}, {20.f, 20.f, 20.f}};
  box.assign(size);

  struct Case {
    const char* what;
    float       x;
    bool        falls;
    };
  // Slab 1 is from 100 to 200, its neighbours reach 5 cm over the joints.
  for(const auto& c : {Case{"in the middle of the slab", 150.f, true}, Case{"at the edge of the slab", 112.f, true},
                       Case{"on the joint, more on the melting slab", 192.f, true}, Case{"on the joint, more on the next slab", 90.f, false}}) {
    DynamicWorld dyn(nullptr, makeWaterBasinMesh(true));
    auto&        world = dyn.collision();
    world.setBuoyancyEnabled(true);
    size_t splashes = 0;
    dyn.setPhysicsNoiseCallback([&](const PhysicsNoise& noise) { splashes += noise.surface == asset::MaterialGroup::WATER ? 1u : 0u; });
    ElementalField field;
    const auto tick = [&](int count) {
      for(int i = 0; i < count; ++i) {
        dyn.tickElemental(field, 0.016f, {150.f, 0.f, 50.f}, true);
        dyn.tick(17);
        }
      };
    freeze(field, {0, 1, 2});
    tick(1);
    check(dyn.elementalStats().iceSlabs == 3u, "three cells of the bridge are frozen");
    const size_t frozenBodies = world.bodyCount();
    auto load  = dyn.addDynamicObj(place(c.x, 23.f), box, asset::MaterialGroup::WOOD);
    auto still = dyn.addDynamicObj(place(c.x < 170.f ? 270.f : 30.f, 23.f), box, asset::MaterialGroup::WOOD);
    for(int i = 0; i < 600 && !(load.isSleeping() && still.isSleeping()); ++i)
      tick(1);
    check(load.isSleeping() && still.isSleeping() && splashes == 0u, "boxes come to rest on the ice, dry");
    const auto rest = still.position();

    freeze(field, {0, 2});
    tick(1);
    check(dyn.elementalStats().iceSlabs == 2u, "only the melted slab is gone");
    check(still.isSleeping(), "nobody wakes on the next slab");
    check(std::fabs(dyn.landRay({150.f, 150.f, 50.f}, 1000.f).v.y + 400.f) < 1.f, "nothing solid is left where the ice melted");
    check(std::fabs(dyn.landRay({50.f, 150.f, 50.f}, 1000.f).v.y - 2.f) < .1f &&
          std::fabs(dyn.landRay({250.f, 150.f, 50.f}, 1000.f).v.y - 2.f) < .1f, "the next slabs still hold");
    float lowest = load.position().y, speed = 0;
    for(int i = 0; i < 1200; ++i) {
      tick(1);
      lowest = std::min(lowest, load.position().y);
      speed  = std::min(speed, load.velocity().y);
      }
    const float end = load.position().y;
    std::printf("Melted ice, a box %s: lowest %.1f cm, fastest %.1f cm/s, at rest %.1f cm, %zu splashes\n",
                c.what, double(lowest), double(speed), double(end), splashes);
    if(c.falls) {
      check(speed < -20.f, "a box without its support falls");
      check(lowest > -150.f && end < 15.f && end > -20.f, "it dives and floats");
      check(splashes <= 1u && (c.x != 150.f || splashes == 1u), "one entry into the water is one splash, none when it slides in slowly");
      } else {
      check(end > 21.f && splashes == 0u, "a box the next slab holds stays dry");
      }
    check(still.isSleeping() && (still.position() - rest).length() < .01f, "the box on the next slab has not moved");

    // Again and again: no slab twice, no splash without a new fall.
    const size_t before = splashes;
    for(int round = 0; round < 5; ++round) {
      freeze(field, {0, 1, 2});
      tick(120);
      check(dyn.elementalStats().iceSlabs == 3u && world.bodyCount() == frozenBodies + 2u, "a slab frozen anew is there once");
      check(load.position().y > -60.f && load.position().y < 60.f, "the new ice does not throw the box away");
      freeze(field, {0, 2});
      tick(120);
      check(dyn.elementalStats().iceSlabs == 2u && world.bodyCount() == frozenBodies + 1u, "and gone once");
      }
    std::printf("  frozen and melted 5 times: at %.1f cm, %zu more splashes\n", double(load.position().y), splashes - before);
    check(splashes - before <= 5u, "one melting is one splash at most");
    check(still.isSleeping() && (still.position() - rest).length() < .01f, "the control box has slept through it");
    }

  // Under the ice there is water: a swimmer and a floating thing are not in a cave.
  {
    DynamicWorld   dyn(nullptr, makeWaterBasinMesh(true));
    ElementalField field;
    const Vec3     deep{150.f, -200.f, 50.f};
    const auto     open = dyn.waterRay(deep, 10.f);
    freeze(field, {0, 1, 2});
    dyn.tickElemental(field, 0.016f, deep, true);
    const auto under = dyn.waterRay(deep, 10.f);
    check(open.hasCol && under.hasCol && open.wdepth == under.wdepth, "the ice above does not make the water dry");
    dyn.collision().setBuoyancyEnabled(true);
    auto sunk = dyn.addDynamicObj(place(150.f, -200.f), box, asset::MaterialGroup::WOOD);
    for(int i = 0; i < 600; ++i) {
      dyn.tickElemental(field, 0.016f, deep, true);
      dyn.tick(17);
      }
    check(sunk.position().y > -40.f && sunk.position().y < -30.f, "a wooden box comes up against the ice from below");
    }

  // No ice through a person in the water. It closes when they have left, dive under it or stand on it, and a cell beside
  // them freezes.
  {
    DynamicWorld   dyn(nullptr, makeWaterBasinMesh(true));
    ElementalField field;
    // The size of HUMANS.MDH: the box of a person ends 154 cm above the feet, a swimmer's feet are 140 cm deep.
    asset::ModelHierarchy human{};
    human.collision_bbox.min = {-17.2f, -71.2f, -8.5f};
    human.collision_bbox.max = { 17.2f,  54.0f,  7.9f};
    human.root_translation   = {0.f, 99.95f, 0.f};
    const Skeleton skeleton(human, nullptr, "HUMANS.MDH");
    auto           person = dyn.addGhostObj(&skeleton);
    const auto     slabs  = [&](const Vec3& at) {
      dyn.clearElemental();
      person.setPosition(at);
      freeze(field, {0, 1, 2});
      dyn.tickElemental(field, 0.016f, at, true);
      return dyn.elementalStats().iceSlabs;
      };
    check(slabs({150.f, -140.f, 50.f}) == 2u, "no ice through a swimmer");
    check(dyn.landRay({150.f, 150.f, 50.f}, 1000.f).v.y < -100.f && dyn.landRay({50.f, 150.f, 50.f}, 1000.f).v.y > 0.f,
          "only the cell of the swimmer stays open");
    person.setPosition({150.f, -140.f, 500.f});
    dyn.tickElemental(field, 0.016f, {150.f, 0.f, 50.f}, true);
    check(dyn.elementalStats().iceSlabs == 3u, "the ice closes when they have left");
    person.setPosition({150.f, -140.f, 50.f});
    dyn.tickElemental(field, 0.016f, {150.f, 0.f, 50.f}, true);
    check(dyn.elementalStats().iceSlabs == 3u, "ice that is there stays");
    check(slabs({180.f, -140.f, 50.f}) == 1u, "nor through a shoulder in the next cell");
    check(slabs({150.f, -300.f, 50.f}) == 3u, "a diver is under the ice");
    check(slabs({150.f, 2.f, 50.f}) == 3u, "someone at the surface stands on the ice");
    }

  // A slab is also taken away while its ice is there: the observer has left, or a game is loaded and it is made anew. Then
  // the load sleeps on. It falls when the ice is gone and the observer near, also if it melted while they were away.
  for(const bool leaves : {true, false})
    for(const bool melts : {true, false}) {
      DynamicWorld   dyn(nullptr, makeWaterBasinMesh(true));
      ElementalField field;
      freeze(field, {1});
      const Vec3 near{150.f, 0.f, 50.f}, far{9000.f, 0.f, 50.f};
      dyn.tickElemental(field, 0.016f, near, true);
      auto load = dyn.addDynamicObj(place(150.f, 22.f), box, asset::MaterialGroup::WOOD);
      for(int i = 0; i < 600 && !load.isSleeping(); ++i)
        dyn.tick(17);
      const auto stays = [&](const Vec3& observer) {
        bool ret = true;
        for(int i = 0; i < 60; ++i) {
          dyn.tickElemental(field, 0.016f, observer, true);
          dyn.tick(17);
          ret = ret && load.isSleeping() && load.position().y > 21.f;
          }
        return ret;
        };
      if(leaves) {
        check(stays(far) && dyn.elementalStats().iceSlabs == 0u, "a load on far ice does not fall through it");
        if(melts)
          field.clear();
        check(stays(far), "far away nothing moves when the ice melts");
        } else {
        dyn.clearElemental();
        if(melts)
          field.clear();
        }
      check(stays(near) != melts, "only ice that has melted lets its load go");
      check(dyn.elementalStats().iceSlabs == (melts ? 0u : 1u), "ice that is still there gets its slab back");
      }

  // Items asleep have no body: they get one, eight a tick.
  {
    CollisionWorld world;
    size_t left = 20, calls = 0;
    world.setItemWakeCallback([&](const Vec3&, const Vec3&, std::span<const ItemWakeStroke> way, size_t budget) {
      check(way.empty(), "all that lies on the ice wakes, not only what is on a way");
      const size_t made = std::min(left, budget);
      left -= made;
      ++calls;
      return made;
      });
    world.releaseLoad({0.f, 0.f, 0.f}, {100.f, 20.f, 100.f});
    for(const size_t expected : {size_t(12), size_t(4), size_t(0), size_t(0)}) {
      world.tick(17);
      check(left == expected, "every Item on the melted ice gets a body within the budget of a tick");
      }
    check(calls == 3u, "a load already awake is not asked about again");
    left = 1000000;
    calls = 0;
    world.releaseLoad({0.f, 0.f, 0.f}, {100.f, 20.f, 100.f});
    for(int i = 0; i < 100; ++i)
      world.tick(17);
    check(calls == 8u, "a load is not asked about for ever");
    }
  }

// Rays of one elemental tick of a steady field. The slabs must be the same as without any memory.
void testDryFrozenCellsCastNoRays() {
  constexpr float dt = 0.f;
  const Tempest::Vec3 shore{800.f, 0.f, 0.f}; // the basin ends here
  DynamicWorld dyn(nullptr, makeWaterBasinMesh());
  WaterMap::Cell basin;
  basin.add(makeWaterBasinMesh());
  dyn.setWaterMap(WaterMap::build({&basin, 1u}));
  auto& world = dyn.collision();
  const auto tick = [&](DynamicWorld& w, ElementalField& f) { w.tickElemental(f, dt, shore, true); };
  const auto rays = [&](ElementalField& f) {
    world.tick(17);
    tick(dyn, f);
    world.tick(17);
    return world.rayCount();
    };
  const auto fresh = [&](ElementalField& f) {
    DynamicWorld other(nullptr, makeWaterBasinMesh());
    tick(other, f);
    return other.elementalStats().iceSlabs;
    };

  const auto frozen = [](const ElementalField& f) {
    std::vector<ElementalField::FrozenCell> cells;
    f.collectFrozenCells(cells, 0.55f);
    return uint32_t(cells.size());
    };

  // Far from any water the water map answers, at once and without a ray.
  ElementalField land;
  land.addFrost({3000.f, 0.f, 0.f}, 400.f, 1.f);
  check(frozen(land) > 20u, "the dry field has frozen cells");
  check(rays(land) == 0u, "frost far from water casts no ray");
  check(dyn.elementalStats().iceSlabs == 0u, "frost on land makes no slab");

  // On the shore its index is too coarse: the dry cells are asked once.
  ElementalField edge;
  edge.addFrost(shore, 400.f, 1.f);
  check(rays(edge) > 0u, "a new frozen shore is examined");
  const auto slabs = dyn.elementalStats().iceSlabs;
  check(slabs > 0u && slabs < frozen(edge) && slabs == fresh(edge), "only the wet cells get slabs");
  rays(edge); // the new slabs are a new landscape: one more look
  check(rays(edge) == 0u, "a steady frozen shore casts no ray");
  check(dyn.elementalStats().iceSlabs == slabs, "the slabs stay");

  // A lid over the water keeps the slab out until it moves away, and costs a ray only when it moves.
  ElementalField open;
  open.addFrost({-300.f, 0.f, -300.f}, 240.f, 1.f);
  const auto expected = fresh(open);
  tick(dyn, land); // drops the slabs
  auto at = [](float x) { auto m = Tempest::Matrix4x4::mkIdentity(); m.translate(x, 60.f, -300.f); return m; };
  auto lid = world.addCollisionBody(new JPH::BoxShape({4.f, .1f, 4.f}), at(-300.f), 0, DynamicWorld::C_Object, true);
  check(expected > 0u && rays(open) > 0u && dyn.elementalStats().iceSlabs == 0u, "no slab grows under a lid");
  check(rays(open) == 0u && dyn.elementalStats().iceSlabs == 0u, "a resting lid casts no ray");
  lid->setObjMatrix(at(-280.f));
  check(rays(open) > 0u && dyn.elementalStats().iceSlabs == 0u, "a lid shifted over the water is examined");
  check(rays(open) == 0u && dyn.elementalStats().iceSlabs == 0u, "and costs nothing once it rests again");
  lid->setObjMatrix(at(2000.f));
  check(rays(open) > 0u && dyn.elementalStats().iceSlabs == expected, "the slab grows once the lid is gone");
  }

void testFireLightClustering() {
  ElementalField f;
  std::vector<ElementalField::FireLight> lights;
  f.collectFireLights(lights, 1.0f, 8u);
  check(lights.empty(), "idle field produces 0 fire lights");

  // Single fire patch -> 1 warm orange fire light near centroid
  f.addFire({150.f, 20.f, 150.f}, 180.f, 1.0f, 1.0f);
  f.collectFireLights(lights, 1.5f, 8u);
  check(lights.size() == 1u, "single fire patch clusters into 1 fire light");
  if(!lights.empty()) {
    check(lights[0].rangeCm >= 380.f && lights[0].rangeCm <= 860.f, "fire light range within bounds");
    check(lights[0].color.x > lights[0].color.y && lights[0].color.y > lights[0].color.z,
          "fire light color is warm orange-amber");
    check(lights[0].pos.y > 70.f, "fire light elevated above ground");
    }

  // Second separated fire patch 10 m away -> 2 distinct fire lights
  f.addFire({1150.f, 20.f, 150.f}, 180.f, 1.0f, 1.0f);
  f.collectFireLights(lights, 1.5f, 8u);
  check(lights.size() == 2u, "two separated fire patches produce 2 fire lights");

  // Many separated patches stay capped at maxLights = 8
  for(int i = 0; i < 12; ++i)
    f.addFire({float(i) * 600.f, 0.f, 2000.f}, 150.f, 1.0f, 1.0f);
  f.collectFireLights(lights, 2.0f, 8u);
  check(lights.size() == 8u, "fire lights capped cleanly at maxLights = 8");

  f.clear();
  f.collectFireLights(lights, 2.0f, 8u);
  check(lights.empty(), "cleared field releases all fire lights");
  }

void testElementalStatusDefinitions() {
  WorldScheduler     sched;
  SimEventBus        bus;
  StatusEffectSystem sys(sched, bus);
  World::registerElementalStatusDefs(sys);

  check(sys.findDef("elemental.burn")  != nullptr, "elemental.burn registered");
  check(sys.findDef("elemental.chill") != nullptr, "elemental.chill registered");
  check(sys.findDef("elemental.wet")   != nullptr, "elemental.wet registered");

  Npc* fakeNpc = reinterpret_cast<Npc*>(uintptr_t(0x1000));
  int32_t hpTotalDelta = 0;
  sys.setTickSink([&](Npc* target, int32_t hpDelta, int32_t, Npc*) {
    if(target == fakeNpc)
      hpTotalDelta += hpDelta;
    });

  // Apply burn at t=1000 -> ticks at t=2000 and t=3000 (-12 HP total)
  check(sys.apply(fakeNpc, "elemental.burn", 1000u) == StatusEffectSystem::ApplyResult::Applied,
        "elemental.burn applies");
  check(sys.hasTag(fakeNpc, StatusTag::Fire | StatusTag::DoT), "burn carries Fire|DoT tags");
  sched.advanceSim(3100u);
  check(hpTotalDelta == -12, "burn deals 2 ticks (-12 HP) over 2.1 s");

  // Applying chill dispels burn and slows movement to 0.68x
  check(sys.apply(fakeNpc, "elemental.chill", 3100u) == StatusEffectSystem::ApplyResult::Applied,
        "elemental.chill applies");
  check(!sys.hasStatus(fakeNpc, "elemental.burn"), "chill dispels elemental.burn");
  check(std::fabs(sys.modifiers(fakeNpc).moveSpeedScale - 0.68f) < 1e-4f, "chill slows movement to 0.68x");

  // Re-applying burn dispels chill; wet dispels burn
  sys.apply(fakeNpc, "elemental.burn", 3500u);
  check(!sys.hasStatus(fakeNpc, "elemental.chill"), "burn dispels elemental.chill");
  sys.apply(fakeNpc, "elemental.wet", 3700u);
  check(!sys.hasStatus(fakeNpc, "elemental.burn"), "wet extinguishes elemental.burn");

  // Expiration restores neutral modifiers
  sched.advanceSim(9000u);
  check(sys.activeActorCount() == 0u, "all elemental statuses expire cleanly");
  check(std::fabs(sys.modifiers(fakeNpc).moveSpeedScale - 1.0f) < 1e-4f, "moveSpeedScale returns to 1.0");

  // Save/load round-trip into a fresh StatusEffectSystem with defs registered before restore
  sys.apply(fakeNpc, "elemental.burn", 10000u);
  const auto snap = sys.snapshot(10500u);
  check(snap.size() == 1u && snap[0].statusId == "elemental.burn", "snapshot captures active elemental.burn");
  WorldScheduler     sched2;
  SimEventBus        bus2;
  StatusEffectSystem sys2(sched2, bus2);
  World::registerElementalStatusDefs(sys2);
  for(const auto& rec : snap)
    check(sys2.restore(rec, 10500u), "restored elemental.burn in fresh StatusEffectSystem");
  check(sys2.hasStatus(fakeNpc, "elemental.burn"), "fresh StatusEffectSystem retains elemental.burn after restore");
  }

} // namespace

int main() {
  testZeroCostIdle();
  testWindDrivenFireSpread();
  testFireMeltsIceAndSpawnsSteam();
  testWaterExtinguishesFire();
  testWetSurfaceFreezesFaster();
  testEnvFieldClipmapRasterize();
  testSwitchesAndClear();
  testSaveLoadRoundtrip();
  testFractureElementalModifiers();
  testSpellElementClassification();
  testDynamicWorldIceBridgeOverWater();
  testIceMeltsUnderLoad();
  testDryFrozenCellsCastNoRays();
  testFireLightClustering();
  testElementalStatusDefinitions();
  std::printf("gothic-elemental-test: %d passed, %d failed\n", passed, failed);
  return failed == 0 ? 0 : 1;
  }
