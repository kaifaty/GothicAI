#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "graphics/envfield.h"
#include "physics/elementalfield.h"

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

} // namespace

int main() {
  testZeroCostIdle();
  testWindDrivenFireSpread();
  testFireMeltsIceAndSpawnsSteam();
  testWaterExtinguishesFire();
  testWetSurfaceFreezesFaster();
  testEnvFieldClipmapRasterize();
  testSwitchesAndClear();
  std::printf("gothic-elemental-test: %d passed, %d failed\n", passed, failed);
  return failed == 0 ? 0 : 1;
  }
