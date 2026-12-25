#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "graphics/clothgpu.h"
#include "graphics/clothgpu_armor.h"
#include "import/armorprofile.h"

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

void checkNear(float a, float b, float eps, const char* msg) {
  check(std::fabs(a - b) <= eps, msg);
  }

void testStructLayouts() {
  check(sizeof(ClothGpuCfg::UInt4) == 16,       "UInt4 is 16 bytes");
  check(sizeof(ClothGpuCfg::CapsuleGpu) == 32,  "CapsuleGpu is 32 bytes (2 x vec4)");
  check(sizeof(ClothGpuCfg::InstanceGpu) == 432,"InstanceGpu is 432 bytes (27 x vec4)");
  check(ClothGpuCfg::MaxGridSide * ClothGpuCfg::MaxGridSide == 256u, "max cloth grid fits 256 shared vertices");
  check(ClothGpuCfg::MaxVerts == 65536u,        "pool capacity is 65536 vertices");
  }

void testRestMeshAndPins() {
  const Tempest::Vec4 capeDims(40.f, 80.f, 100.f, 0.f);
  // Top row of cape: widthTop=40 -> x in [-20..+20], y == 0
  const auto tl = ClothGpuCfg::restLocal(0u, 0u, 5u, 5u, capeDims, ClothGpuCfg::PinTop);
  const auto tr = ClothGpuCfg::restLocal(4u, 0u, 5u, 5u, capeDims, ClothGpuCfg::PinTop);
  const auto bl = ClothGpuCfg::restLocal(0u, 4u, 5u, 5u, capeDims, ClothGpuCfg::PinTop);
  const auto br = ClothGpuCfg::restLocal(4u, 4u, 5u, 5u, capeDims, ClothGpuCfg::PinTop);
  checkNear(tl.x, -20.f, 1e-4f, "cape top-left x");
  checkNear(tr.x,  20.f, 1e-4f, "cape top-right x");
  checkNear(tl.y,   0.f, 1e-4f, "cape top y == 0");
  checkNear(bl.x, -40.f, 1e-4f, "cape bottom-left flares to -widthBot/2");
  checkNear(br.x,  40.f, 1e-4f, "cape bottom-right flares to +widthBot/2");
  checkNear(bl.y,-100.f, 1e-4f, "cape bottom hangs to -height");

  // Pin modes
  check(ClothGpuCfg::isPinned(2u, 0u, 5u, 5u, ClothGpuCfg::PinTop),     "PinTop pins row 0");
  check(!ClothGpuCfg::isPinned(2u, 1u, 5u, 5u, ClothGpuCfg::PinTop),    "PinTop frees row 1");
  check(ClothGpuCfg::isPinned(0u, 3u, 5u, 5u, ClothGpuCfg::PinLeft),    "PinLeft pins col 0");
  check(!ClothGpuCfg::isPinned(1u, 0u, 5u, 5u, ClothGpuCfg::PinLeft),   "PinLeft frees col 1");
  check(ClothGpuCfg::isPinned(2u, 0u, 5u, 5u, ClothGpuCfg::PinAwning),  "PinAwning pins front beam row 0");
  check(ClothGpuCfg::isPinned(2u, 4u, 5u, 5u, ClothGpuCfg::PinAwning),  "PinAwning pins back beam row rows-1");
  check(!ClothGpuCfg::isPinned(2u, 2u, 5u, 5u, ClothGpuCfg::PinAwning), "PinAwning frees middle span");

  // Flag rest mesh extends along +X from pole col == 0
  const Tempest::Vec4 flagDims(80.f, 80.f, 150.f, 0.f);
  const auto f0 = ClothGpuCfg::restLocal(0u, 0u, 6u, 4u, flagDims, ClothGpuCfg::PinLeft);
  const auto f1 = ClothGpuCfg::restLocal(5u, 3u, 6u, 4u, flagDims, ClothGpuCfg::PinLeft);
  checkNear(f0.x,   0.f, 1e-4f, "flag col 0 starts at pole x=0");
  checkNear(f0.y,  40.f, 1e-4f, "flag row 0 at +width/2");
  checkNear(f1.x, 150.f, 1e-4f, "flag far tip extends to +length");
  checkNear(f1.y, -40.f, 1e-4f, "flag bottom row at -width/2");

  // Counts
  check(ClothGpuCfg::vertexCount(9u, 13u) == 117u, "9x13 vertexCount == 117");
  check(ClothGpuCfg::triangleCount(9u, 13u) == 192u, "9x13 triangleCount == 192");
  check(ClothGpuCfg::drawVertexCount(9u, 13u) == 576u, "9x13 drawVertexCount == 576");
  check(ClothGpuCfg::vertexCount(32u, 32u) == 256u, "vertexCount clamps to 16x16");
  }

void testFadeCurveAndTeleportGuard() {
  checkNear(ClothGpuCfg::fadeWeight(0.f),   1.0f, 1e-5f, "fadeWeight at 0m == 1");
  checkNear(ClothGpuCfg::fadeWeight(55.f),  1.0f, 1e-5f, "fadeWeight at 55m == 1");
  checkNear(ClothGpuCfg::fadeWeight(65.f),  0.5f, 1e-5f, "fadeWeight midpoint 65m == 0.5");
  checkNear(ClothGpuCfg::fadeWeight(75.f),  0.0f, 1e-5f, "fadeWeight at 75m == 0");
  checkNear(ClothGpuCfg::fadeWeight(120.f), 0.0f, 1e-5f, "fadeWeight at 120m == 0");

  // Monotonic decrease over [55..75]
  float prev = ClothGpuCfg::fadeWeight(55.f);
  for(int m = 56; m <= 75; ++m) {
    const float cur = ClothGpuCfg::fadeWeight(float(m));
    check(cur <= prev + 1e-6f, "fadeWeight monotonic non-increasing");
    prev = cur;
    }

  check(!ClothGpuCfg::shouldReset({0.f, 0.f, 0.f}, {100.f, 0.f, 0.f}), "normal stride 100cm does not reset");
  check(ClothGpuCfg::shouldReset({0.f, 0.f, 0.f}, {200.f, 0.f, 0.f}),  "teleport 200cm triggers reset");
  }

void testCapsuleProjection() {
  ClothGpuCfg::CapsuleGpu cap;
  cap.aRadius = {0.f, 0.f, 0.f, 20.f};
  cap.bPad    = {0.f, 100.f, 0.f, 0.5f};

  // Point inside capsule shaft gets pushed out to radius 20
  Tempest::Vec3 pPrev(5.f, 50.f, 0.f);
  const auto out = ClothGpuCfg::projectCapsule({10.f, 50.f, 0.f}, pPrev, cap);
  checkNear(out.x, 20.f, 1e-4f, "capsule pushes interior point to radius");
  checkNear(out.y, 50.f, 1e-4f, "capsule preserves axial height");
  checkNear(out.z,  0.f, 1e-4f, "capsule keeps radial direction");

  // Point outside capsule is untouched
  Tempest::Vec3 pPrev2(30.f, 50.f, 0.f);
  const auto out2 = ClothGpuCfg::projectCapsule({30.f, 50.f, 0.f}, pPrev2, cap);
  checkNear(out2.x, 30.f, 1e-4f, "exterior point untouched");

  // Point near bottom hemisphere endpoint
  Tempest::Vec3 pPrev3(0.f, -5.f, 0.f);
  const auto out3 = ClothGpuCfg::projectCapsule({0.f, -10.f, 0.f}, pPrev3, cap);
  checkNear(out3.y, -20.f, 1e-4f, "endpoint hemisphere pushes point to -radius");
  }

void testPresetsAndSwitches() {
  const ClothGpuCfg::Preset all[] = {
    ClothGpuCfg::Preset::HeroCape,
    ClothGpuCfg::Preset::SilkCape,
    ClothGpuCfg::Preset::HeavyCape,
    ClothGpuCfg::Preset::Banner,
    ClothGpuCfg::Preset::Flag,
    ClothGpuCfg::Preset::Awning,
    ClothGpuCfg::Preset::Curtain,
    };
  for(auto pr : all) {
    const auto d = ClothGpuCfg::presetDesc(pr);
    check(d.cols >= 2u && d.cols <= ClothGpuCfg::MaxGridSide, "preset cols in range");
    check(d.rows >= 2u && d.rows <= ClothGpuCfg::MaxGridSide, "preset rows in range");
    check(d.cols * d.rows <= 256u, "preset fits in 256 shared verts");
    check(d.widthTop > 0.f && d.height > 0.f, "preset positive dimensions");
    check(d.aeroDrag > 0.f && d.complianceStruct > 0.f && d.complianceBend > 0.f, "preset positive physics params");
    }

  ClothGpuCfg::Preset parsed = ClothGpuCfg::Preset::HeroCape;
  check(ClothGpuCfg::parsePreset("cape", parsed)    && parsed == ClothGpuCfg::Preset::HeroCape,  "parse cape");
  check(ClothGpuCfg::parsePreset("silk", parsed)    && parsed == ClothGpuCfg::Preset::SilkCape,  "parse silk");
  check(ClothGpuCfg::parsePreset("heavy", parsed)   && parsed == ClothGpuCfg::Preset::HeavyCape, "parse heavy");
  check(ClothGpuCfg::parsePreset("banner", parsed)  && parsed == ClothGpuCfg::Preset::Banner,    "parse banner");
  check(ClothGpuCfg::parsePreset("flag", parsed)    && parsed == ClothGpuCfg::Preset::Flag,      "parse flag");
  check(ClothGpuCfg::parsePreset("awning", parsed)  && parsed == ClothGpuCfg::Preset::Awning,    "parse awning");
  check(ClothGpuCfg::parsePreset("curtain", parsed) && parsed == ClothGpuCfg::Preset::Curtain,   "parse curtain");
  check(!ClothGpuCfg::parsePreset("unknown_cloth", parsed), "unknown preset rejected");

  // Bench switch overrides INI switch
  ClothGpuCfg::setBenchSwitch(-1);
  ClothGpuCfg::setSwitch(true);
  check(ClothGpuCfg::enabled(), "INI on -> enabled");
  ClothGpuCfg::setSwitch(false);
  check(!ClothGpuCfg::enabled(), "INI off -> disabled");
  ClothGpuCfg::setBenchSwitch(1);
  check(ClothGpuCfg::enabled(), "bench=1 overrides INI off");
  ClothGpuCfg::setBenchSwitch(0);
  check(!ClothGpuCfg::enabled(), "bench=0 disables cloth");
  ClothGpuCfg::setBenchSwitch(-1);
  ClothGpuCfg::setSwitch(true);
  }

void testArmorCapeMatchingAndYawBasis() {
  BaseGothicEffects::Cape d;
  // Cloaked faction armors match expected presets & distinct colors
  check(BaseGothicEffects::matchArmorCape("Armor_Pal_H.asc", d) && d.preset == BaseGothicEffects::Preset::HeroCape && d.colorMain.x > 0.35f,
        "Paladin heavy armor -> crimson HeroCape");
  check(BaseGothicEffects::matchArmorCape("ITAR_PAL_M", d) && d.preset == BaseGothicEffects::Preset::HeroCape,
        "Paladin knight symbol -> HeroCape");
  check(BaseGothicEffects::matchArmorCape("Armor_Kdf_H.asc", d) && d.preset == BaseGothicEffects::Preset::SilkCape && d.colorMain.x > 0.45f,
        "Fire Mage robe -> scarlet SilkCape");
  check(BaseGothicEffects::matchArmorCape("ITAR_KDW_L", d) && d.preset == BaseGothicEffects::Preset::SilkCape && d.colorMain.z > 0.35f,
        "Water Mage robe -> sapphire SilkCape");
  check(BaseGothicEffects::matchArmorCape("Armor_Xardas.asc", d) && d.preset == BaseGothicEffects::Preset::HeavyCape && d.colorMain.x < 0.15f,
        "Xardas robe -> obsidian HeavyCape");
  check(BaseGothicEffects::matchArmorCape("ITAR_DEMENTOR", d) && d.preset == BaseGothicEffects::Preset::HeavyCape,
        "Seeker robe -> HeavyCape");
  check(BaseGothicEffects::matchArmorCape("ITAR_MIL_M", d) && d.preset == BaseGothicEffects::Preset::HeroCape && d.height < 100.f,
        "Militia heavy -> half-cape");
  check(BaseGothicEffects::matchArmorCape("ITAR_DJG_H", d) && d.preset == BaseGothicEffects::Preset::HeavyCape,
        "Dragon Hunter -> HeavyCape");
  check(BaseGothicEffects::matchArmorCape("ITAR_RANGER_ADDON", d) && d.preset == BaseGothicEffects::Preset::HeavyCape,
        "Ring of Water Ranger -> HeavyCape");
  check(BaseGothicEffects::matchArmorCape("ITAR_GOVERNOR", d) && d.preset == BaseGothicEffects::Preset::SilkCape,
        "Governor -> noble SilkCape");
  check(BaseGothicEffects::matchArmorCape("ITAR_VLK_H", d) && d.preset == BaseGothicEffects::Preset::SilkCape,
        "Rich townsman -> noble SilkCape");
  check(BaseGothicEffects::matchArmorCape("ITAR_SLD_H", d) && d.preset == BaseGothicEffects::Preset::HeavyCape,
        "Heavy mercenary -> HeavyCape");

  // Commoners, novices, bandits, light militia, women's dresses must NOT get capes
  check(!BaseGothicEffects::matchArmorCape("", d), "empty armor rejected");
  check(!BaseGothicEffects::matchArmorCape("ITAR_BAU_L", d), "farmer rejected");
  check(!BaseGothicEffects::matchArmorCape("ITAR_VLK_L", d), "poor citizen rejected");
  check(!BaseGothicEffects::matchArmorCape("ITAR_VLK_M", d), "mid citizen rejected");
  check(!BaseGothicEffects::matchArmorCape("ITAR_VLKBABE_H", d), "women's dress rejected");
  check(!BaseGothicEffects::matchArmorCape("ITAR_NOV_L", d), "novice rejected");
  check(!BaseGothicEffects::matchArmorCape("ITAR_BDT_M", d), "bandit rejected");
  check(!BaseGothicEffects::matchArmorCape("ITAR_MIL_L", d), "light militia rejected");
  check(!BaseGothicEffects::matchArmorCape("ITAR_SLD_L", d), "light mercenary rejected");
  check(!BaseGothicEffects::matchArmorCape("ITAR_LEATHER_L", d), "leather armor rejected");

  // Yaw basis orthogonality & alignment with Npc::mkPositionMatrix (fwd = (cos, 0, sin))
  for(float deg : {0.f, 45.f, 90.f, 180.f, 270.f}) {
    const float rad = deg * 3.14159265f / 180.f;
    Tempest::Vec3 fwd, right;
    ClothGpuCfg::basisFromYaw(rad, fwd, right);
    check(std::fabs(fwd.length() - 1.f) < 1e-5f, "fwd unit length");
    check(std::fabs(right.length() - 1.f) < 1e-5f, "right unit length");
    check(std::fabs(Tempest::Vec3::dotProduct(fwd, right)) < 1e-5f, "fwd perpendicular to right");
    check(std::fabs(fwd.x - std::cos(rad)) < 1e-5f && std::fabs(fwd.z - std::sin(rad)) < 1e-5f,
          "fwd matches Gothic cos/sin yaw");
    }
  }

} // namespace

int main() {
  testStructLayouts();
  testRestMeshAndPins();
  testFadeCurveAndTeleportGuard();
  testCapsuleProjection();
  testPresetsAndSwitches();
  testArmorCapeMatchingAndYawBasis();
  std::printf("gothic-clothgpu-test: %d passed, %d failed\n", passed, failed);
  return failed == 0 ? 0 : 1;
  }
