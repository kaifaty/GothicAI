#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include <Tempest/MemReader>
#include <Tempest/MemWriter>

#include "asset/worldmesh.h"
#include "graphics/envfield.h"
#include "physics/dynamicworld.h"
#include "physics/elementalfield.h"
#include "physics/fracture.h"
#include "savearchive.h"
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

asset::WorldMesh makeWaterBasinMesh() {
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
  std::printf("gothic-elemental-test: %d passed, %d failed\n", passed, failed);
  return failed == 0 ? 0 : 1;
  }
