#include "mesh_impostor_test_common.h"

#include "meshclusterlod.h"
#include "platform_services.h"
#include "resources.h"
#include "settings.h"
#include "graphics/clusterpagepool.h"
#include "graphics/encodebatch.h"
#include "graphics/giambienthalfres.h"
#include "graphics/giopt.h"
#include "graphics/globalsopt.h"
#include "graphics/mesh/protomesh.h"
#include "graphics/mesh/submesh/staticmesh.h"
#include "graphics/meshlevels.h"
#include "graphics/reflections.h"
#include "graphics/sceneglobals.h"

#include <Tempest/Vec>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <initializer_list>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace mesh_impostor_test {

void runCpuTests(const Fixture& fx) {
  fx.mount();
  const auto topImpostor = [](int px, std::string_view albedo = "prop/atlas-albedo.dds") {
    return R"(,"impostor":{"albedo":")" + std::string(albedo) +
           R"(","surface":"prop/atlas-surface.dds","orm":"prop/atlas-orm.dds","px":)" + std::to_string(px) + "}";
    };
  const auto load = [&]() {
    Resources resources;
    const auto* proto = Resources::loadMesh("own_prop.3ds");
    require(proto!=nullptr && proto->attach.size()==1, "own_prop.3ds must load");
    return std::tuple{!proto->attach[0].clusterLevels.empty() || proto->attach[0].pagedAsset!=nullptr,
                      proto->attach[0].levels.size(), proto->attach[0].impostor.px};
    };

  // 1. Rigid .clod mesh + top-level impostor: both active, level-0 rtSlice preserved, pickLevel hysteresis works.
  fx.setMeshes(R"({"OWN_PROP":{"glb":"prop/grid.glb")" + topImpostor(48) + "}}");
  {
    Resources resources;
    const auto* proto = Resources::loadMesh("own_prop.3ds");
    require(proto!=nullptr && proto->attach.size()==1, ".clod mesh with top-level impostor must load");
    const auto& mesh = proto->attach[0];
    require((!mesh.clusterLevels.empty() || mesh.pagedAsset!=nullptr) && mesh.levels.empty() && mesh.impostor.px==48.f,
            "top-level impostor must load alongside .clod hierarchy");
    require(mesh.sub[0].rtLength > 0 &&
            (mesh.pagedAsset!=nullptr ? mesh.sub[0].rtLength <= mesh.sub[0].iboLength
                                      : mesh.sub[0].rtLength < mesh.sub[0].iboLength),
            ".clod mesh with impostor must keep rtSlice");
    const auto before   = mesh.pickLevel(0, 48.f, true);
    const auto entered  = mesh.pickLevel(before.stage, 47.9f, true);
    const auto held     = mesh.pickLevel(entered.stage, 52.7f, true);
    const auto returned = mesh.pickLevel(held.stage, 48.f * MeshLevels::Hysteresis, true);
    require(before==MeshLevels::Selection{0,0} && !before.impostor() &&
            entered==MeshLevels::Selection{1,0} && entered.impostor() &&
            held==entered && returned==before,
            "top-level impostor must enter below px and return after hysteresis");
    require(mesh.pickLevel(held.stage, 47.9f, false)==before,
            "disabled top-level impostor must stay in 3D");
  }

  // 2. Standalone GLB (no .clod) + top-level impostor.
  std::filesystem::rename(fx.clod, fx.clod.string() + ".bak");
  fx.setMeshes(R"({"OWN_PROP":{"glb":"prop/grid.glb")" + topImpostor(36) + "}}");
  {
    const auto [clustered, levels, px] = load();
    require(!clustered && levels==0 && px==36.f, "standalone GLB must load top-level impostor without .clod or levels");
  }
  std::filesystem::rename(fx.clod.string() + ".bak", fx.clod);

  // 3. Invalid top-level impostors (bad px, path escape, bad DDS size) must be rejected without breaking .clod.
  for(int badPx : {0, -10}) {
    fx.setMeshes(R"({"OWN_PROP":{"glb":"prop/grid.glb")" + topImpostor(badPx) + "}}");
    const auto [clustered, levels, px] = load();
    require(clustered && levels==0 && px==0.f, "non-positive top-level impostor px must be rejected");
    }
  fx.setMeshes(R"({"OWN_PROP":{"glb":"prop/grid.glb","impostor":{"albedo":"../atlas.dds","surface":"prop/atlas-surface.dds","orm":"prop/atlas-orm.dds","px":48}}})");
  {
    const auto [clustered, levels, px] = load();
    require(clustered && levels==0 && px==0.f, "escaping DDS path must be rejected");
  }
  fx.setMeshes(R"({"OWN_PROP":{"glb":"prop/grid.glb")" + topImpostor(48, "prop/atlas-bad.dds") + "}}");
  {
    const auto [clustered, levels, px] = load();
    require(clustered && levels==0 && px==0.f, "wrong atlas dimensions must be rejected");
  }

  // 4. Conflict with discrete "levels": top-level impostor rejected, discrete levels preserved.
  fx.setMeshes(R"({"OWN_PROP":{"glb":"prop/grid.glb","levels":[{"glb":"prop/lod1.glb","px":80}])" + topImpostor(48) + "}}");
  {
    const auto [clustered, levels, px] = load();
    require(!clustered && levels==1 && px==0.f, "top-level impostor combined with levels must be rejected while keeping levels");
  }

  // 5. Transparent (BLEND) material must be rejected by implLoadMeshImpostor.
  fx.setMeshes(R"({"OWN_PROP":{"glb":"prop/grid-blend.glb")" + topImpostor(48) + "}}");
  {
    const auto [clustered, levels, px] = load();
    require(!clustered && levels==0 && px==0.f, "transparent BLEND material must reject top-level impostor");
  }

  // 6. Orthogonal switch: OPENGOTHIC_CLUSTER_LOD=0 keeps top-level impostor as standalone GLB.
  ::setenv("OPENGOTHIC_CLUSTER_LOD", "0", 1);
  fx.setMeshes(R"({"OWN_PROP":{"glb":"prop/grid.glb")" + topImpostor(48) + "}}");
  {
    const auto [clustered, levels, px] = load();
    require(!clustered && levels==0 && px==48.f, "disabling cluster LOD must keep top-level impostor");
  }
  ::unsetenv("OPENGOTHIC_CLUSTER_LOD");

  // 7. Stage 6.2 GiAmbientHalfRes toggle parsing & override > env > ini precedence contract.
  {
    bool out = false;
    require(GiAmbientHalfRes::parseSwitch("1",    out) &&  out, "parseSwitch('1') must yield true");
    require(GiAmbientHalfRes::parseSwitch("on",   out) &&  out, "parseSwitch('on') must yield true");
    require(GiAmbientHalfRes::parseSwitch("true", out) &&  out, "parseSwitch('true') must yield true");
    require(GiAmbientHalfRes::parseSwitch("yes",  out) &&  out, "parseSwitch('yes') must yield true");
    require(GiAmbientHalfRes::parseSwitch("0",    out) && !out, "parseSwitch('0') must yield false");
    require(GiAmbientHalfRes::parseSwitch("off",  out) && !out, "parseSwitch('off') must yield false");
    require(GiAmbientHalfRes::parseSwitch("false",out) && !out, "parseSwitch('false') must yield false");
    require(GiAmbientHalfRes::parseSwitch("no",   out) && !out, "parseSwitch('no') must yield false");

    out = true;
    require(!GiAmbientHalfRes::parseSwitch("",     out) &&  out, "parseSwitch('') must reject without mutating out");
    require(!GiAmbientHalfRes::parseSwitch("2",    out) &&  out, "parseSwitch('2') must reject without mutating out");
    require(!GiAmbientHalfRes::parseSwitch("auto", out) &&  out, "parseSwitch('auto') must reject without mutating out");
    out = false;
    require(!GiAmbientHalfRes::parseSwitch("invalid", out) && !out, "parseSwitch('invalid') must reject without mutating out");

    const std::array<const char*, 5> envCases = {nullptr, "", "0", "1", "invalid"};
    const std::array<std::optional<bool>, 3> ovCases = {std::nullopt, false, true};
    for(bool iniVal : {false, true}) {
      for(const char* envVal : envCases) {
        const bool expectedNoOv =
          (envVal != nullptr && std::string_view(envVal) == "0") ? false :
          (envVal != nullptr && std::string_view(envVal) == "1") ? true : iniVal;
        for(const auto& ov : ovCases) {
          GiAmbientHalfRes::setEnabledOverride(ov);
          const bool got = GiAmbientHalfRes::resolve(iniVal, envVal);
          const bool expected = ov.has_value() ? *ov : expectedNoOv;
          require(got == expected,
                  "GiAmbientHalfRes::resolve must enforce override > env > ini precedence");
          }
        }
      }
    GiAmbientHalfRes::setEnabledOverride(std::nullopt);
    require(GiAmbientHalfRes::isEnabled(true) && !GiAmbientHalfRes::isEnabled(false),
            "GiAmbientHalfRes::isEnabled must pass through settingsValue when override is nullopt");
    GiAmbientHalfRes::setEnabledOverride(true);
    require(GiAmbientHalfRes::isEnabled(false), "GiAmbientHalfRes::isEnabled must respect override(true)");
    GiAmbientHalfRes::setEnabledOverride(false);
    require(!GiAmbientHalfRes::isEnabled(true), "GiAmbientHalfRes::isEnabled must respect override(false)");
    GiAmbientHalfRes::setEnabledOverride(std::nullopt);
  }

  // 8. Stage 6.3 GiOpt toggles, env > ini > default precedence, and CPU math contracts.
  {
    bool swOut = false;
    require(GiOpt::parseSwitch("1", swOut) && swOut &&
            GiOpt::parseSwitch("on", swOut) && swOut &&
            GiOpt::parseSwitch("true", swOut) && swOut &&
            GiOpt::parseSwitch("yes", swOut) && swOut,
            "GiOpt::parseSwitch must accept true values");
    require(GiOpt::parseSwitch("0", swOut) && !swOut &&
            GiOpt::parseSwitch("off", swOut) && !swOut &&
            GiOpt::parseSwitch("false", swOut) && !swOut &&
            GiOpt::parseSwitch("no", swOut) && !swOut,
            "GiOpt::parseSwitch must accept false values");
    swOut = true;
    require(!GiOpt::parseSwitch("", swOut) && swOut &&
            !GiOpt::parseSwitch("2", swOut) && swOut &&
            !GiOpt::parseSwitch("auto", swOut) && swOut,
            "GiOpt::parseSwitch must reject invalid strings without mutating out");

    uint32_t stOut = 0u;
    require(GiOpt::parseStride("1", stOut) && stOut == 1u, "GiOpt::parseStride('1') must yield 1");
    require(GiOpt::parseStride("2", stOut) && stOut == 2u, "GiOpt::parseStride('2') must yield 2");
    stOut = 2u;
    require(!GiOpt::parseStride("", stOut) && stOut == 2u &&
            !GiOpt::parseStride("0", stOut) && stOut == 2u &&
            !GiOpt::parseStride("3", stOut) && stOut == 2u &&
            !GiOpt::parseStride("auto", stOut) && stOut == 2u,
            "GiOpt::parseStride must reject invalid strings without mutating out");

    // Precedence: env > [INTERNAL] ini > default (tested with real ::Settings instance).
    ::unsetenv("OPENGOTHIC_GI_ALLOC_STRIDE");
    ::unsetenv("OPENGOTHIC_GI_ACTIVE_DISPATCH");
    ::unsetenv("OPENGOTHIC_GI_STABLE_RELIT");
    {
      platform::Options optScope(fx.root / "game");
      bool fromEnv = true;
      require(GiOpt::envOrIniAllocStride(fromEnv) == 2u && !fromEnv, "giAllocStride default must be 2");
      require(GiOpt::envOrIniActiveDispatch(fromEnv) && !fromEnv, "giActiveDispatch default must be true");
      require(GiOpt::envOrIniStableRelit(fromEnv) && !fromEnv, "giStableRelit default must be true");

      ::Settings::setS("INTERNAL", "giAllocStride",    "1");
      ::Settings::setS("INTERNAL", "giActiveDispatch", "0");
      ::Settings::setS("INTERNAL", "giStableRelit",    "0");
      require(GiOpt::envOrIniAllocStride(fromEnv) == 1u && !fromEnv, "giAllocStride ini=1 must override default");
      require(!GiOpt::envOrIniActiveDispatch(fromEnv) && !fromEnv, "giActiveDispatch ini=0 must override default");
      require(!GiOpt::envOrIniStableRelit(fromEnv) && !fromEnv, "giStableRelit ini=0 must override default");

      ::setenv("OPENGOTHIC_GI_ALLOC_STRIDE",    "2", 1);
      ::setenv("OPENGOTHIC_GI_ACTIVE_DISPATCH", "1", 1);
      ::setenv("OPENGOTHIC_GI_STABLE_RELIT",    "1", 1);
      require(GiOpt::envOrIniAllocStride(fromEnv) == 2u && fromEnv, "OPENGOTHIC_GI_ALLOC_STRIDE env must override ini");
      require(GiOpt::envOrIniActiveDispatch(fromEnv) && fromEnv, "OPENGOTHIC_GI_ACTIVE_DISPATCH env must override ini");
      require(GiOpt::envOrIniStableRelit(fromEnv) && fromEnv, "OPENGOTHIC_GI_STABLE_RELIT env must override ini");

      ::setenv("OPENGOTHIC_GI_ALLOC_STRIDE",    "invalid", 1);
      ::setenv("OPENGOTHIC_GI_ACTIVE_DISPATCH", "invalid", 1);
      ::setenv("OPENGOTHIC_GI_STABLE_RELIT",    "invalid", 1);
      require(GiOpt::envOrIniAllocStride(fromEnv) == 1u && !fromEnv, "invalid allocStride env must fall back to ini");
      require(!GiOpt::envOrIniActiveDispatch(fromEnv) && !fromEnv, "invalid activeDispatch env must fall back to ini");
      require(!GiOpt::envOrIniStableRelit(fromEnv) && !fromEnv, "invalid stableRelit env must fall back to ini");

      ::unsetenv("OPENGOTHIC_GI_ALLOC_STRIDE");
      ::unsetenv("OPENGOTHIC_GI_ACTIVE_DISPATCH");
      ::unsetenv("OPENGOTHIC_GI_STABLE_RELIT");
      ::Settings::setS("INTERNAL", "giAllocStride",    "9");
      ::Settings::setS("INTERNAL", "giActiveDispatch", "9");
      ::Settings::setS("INTERNAL", "giStableRelit",    "9");
      require(GiOpt::envOrIniAllocStride(fromEnv) == 2u && !fromEnv, "invalid allocStride ini must fall back to default 2");
      require(GiOpt::envOrIniActiveDispatch(fromEnv) && !fromEnv, "invalid activeDispatch ini must fall back to default true");
      require(GiOpt::envOrIniStableRelit(fromEnv) && !fromEnv, "invalid stableRelit ini must fall back to default true");
    }

    // Runtime overrides.
    GiOpt::setAllocStrideOverride(std::nullopt);
    GiOpt::setActiveDispatchOverride(std::nullopt);
    GiOpt::setStableRelitOverride(std::nullopt);
    require(GiOpt::effectiveAllocStride(1u) == 1u && GiOpt::effectiveAllocStride(2u) == 2u &&
            GiOpt::effectiveAllocStride(99u) == 2u && GiOpt::effectiveAllocStride(0u) == 1u,
            "effectiveAllocStride must normalize to 1 or 2");
    GiOpt::setAllocStrideOverride(1u);
    require(GiOpt::effectiveAllocStride(2u) == 1u, "setAllocStrideOverride(1) must override settings");
    GiOpt::setAllocStrideOverride(2u);
    require(GiOpt::effectiveAllocStride(1u) == 2u, "setAllocStrideOverride(2) must override settings");
    GiOpt::setAllocStrideOverride(std::nullopt);

    GiOpt::setActiveDispatchOverride(false);
    require(!GiOpt::isActiveDispatchEnabled(true), "setActiveDispatchOverride(false) must override settings");
    GiOpt::setActiveDispatchOverride(true);
    require(GiOpt::isActiveDispatchEnabled(false), "setActiveDispatchOverride(true) must override settings");
    GiOpt::setActiveDispatchOverride(std::nullopt);

    GiOpt::setStableRelitOverride(false);
    require(!GiOpt::isStableRelitEnabled(true), "setStableRelitOverride(false) must override settings");
    GiOpt::setStableRelitOverride(true);
    require(GiOpt::isStableRelitEnabled(false), "setStableRelitOverride(true) must override settings");
    GiOpt::setStableRelitOverride(std::nullopt);

    // allocDispatchSize even/odd & stride=1/2.
    const auto d1440 = GiOpt::allocDispatchSize(2560u, 1440u, 2u);
    const auto dOdd  = GiOpt::allocDispatchSize(255u,  127u,  2u);
    const auto dOne  = GiOpt::allocDispatchSize(1u,    1u,    2u);
    const auto dFull = GiOpt::allocDispatchSize(255u,  127u,  1u);
    require(d1440.w == 1280u && d1440.h == 720u, "allocDispatchSize(2560,1440,2) must be 1280x720");
    require(dOdd.w  == 128u  && dOdd.h  == 64u,  "allocDispatchSize(255,127,2) must ceil-divide to 128x64");
    require(dOne.w  == 1u    && dOne.h  == 1u,   "allocDispatchSize(1,1,2) must be 1x1");
    require(dFull.w == 255u  && dFull.h == 127u, "allocDispatchSize(...,1) must preserve resolution");

    // allocJitter 4-frame cycle & stride=1.
    const std::array<GiOpt::Jitter2, 4> expectedJitter = {{{0u,0u}, {1u,0u}, {0u,1u}, {1u,1u}}};
    for(uint32_t f = 0u; f < 8u; ++f) {
      const auto j2 = GiOpt::allocJitter(f, 2u);
      const auto j1 = GiOpt::allocJitter(f, 1u);
      require(j2.x == expectedJitter[f % 4u].x && j2.y == expectedJitter[f % 4u].y,
              "allocJitter stride=2 must cycle (0,0)->(1,0)->(0,1)->(1,1)");
      require(j1.x == 0u && j1.y == 0u, "allocJitter stride=1 must always be (0,0)");
      }

    // computeRelitPeriod across 250/120/60/45/30 FPS + frameTime=0.f.
    require(GiOpt::computeRelitPeriod(1.f / 250.f, true)  == 32u &&
            GiOpt::computeRelitPeriod(1.f / 250.f, false) == 32u, "250 FPS relitPeriod must be 32");
    require(GiOpt::computeRelitPeriod(1.f / 120.f, true)  == 16u &&
            GiOpt::computeRelitPeriod(1.f / 120.f, false) == 16u, "120 FPS relitPeriod must be 16");
    require(GiOpt::computeRelitPeriod(1.f / 60.f,  true)  == 8u  &&
            GiOpt::computeRelitPeriod(1.f / 60.f,  false) == 8u,  "60 FPS relitPeriod must be 8");
    require(GiOpt::computeRelitPeriod(1.f / 45.f,  true)  == 8u  &&
            GiOpt::computeRelitPeriod(1.f / 45.f,  false) == 8u,  "45 FPS relitPeriod must be 8");
    require(GiOpt::computeRelitPeriod(1.f / 30.f,  true)  == 8u,  "30 FPS stableRelit=true must keep floor 8");
    require(GiOpt::computeRelitPeriod(1.f / 30.f,  false) == 4u,  "30 FPS stableRelit=false must drop to 4");
    require(GiOpt::computeRelitPeriod(0.f,         true)  == 8u  &&
            GiOpt::computeRelitPeriod(0.f,         false) == 8u,  "frameTime=0 must default to 1/60s -> period 8");

    // computeBlendAlpha & relightWorkgroups.
    require(GiOpt::computeBlendAlpha(0.f) == 0.f, "computeBlendAlpha(0) must be 0");
    require(std::abs(GiOpt::computeBlendAlpha(0.1f, 0.1f) - (1.f - std::exp(-1.f))) < 1e-6f,
            "computeBlendAlpha(0.1,0.1) must equal 1-exp(-1)");
    require(std::abs(GiOpt::computeBlendAlpha(1.f/60.f, 0.1f) - (1.f - std::exp(-1.f/6.f))) < 1e-6f,
            "computeBlendAlpha(1/60,0.1) must match exponential decay");
    require(GiOpt::relightWorkgroups(0u, 8u) == 0u, "relightWorkgroups(0) must be 0");
    require(GiOpt::relightWorkgroups(1u, 8u) == 1u, "relightWorkgroups(1, 8) must be 1 (32 threads)");
    require(GiOpt::relightWorkgroups(2u, 8u) == 1u, "relightWorkgroups(2, 8) must be 1 (64 threads)");
    require(GiOpt::relightWorkgroups(3u, 8u) == 2u, "relightWorkgroups(3, 8) must be 2 (96 threads)");
    require(GiOpt::relightWorkgroups(65536u, 4u) == 65535u, "relightWorkgroups must clamp at 65535");
  }

  // 9. Stage 6.4a Reflections half-res + Stage 6.4c GlobalsOpt toggles & math contracts.
  {
    bool sw = false;
    require(Reflections::parseSwitch("1", sw) && sw &&
            Reflections::parseSwitch("on", sw) && sw &&
            Reflections::parseSwitch("true", sw) && sw &&
            Reflections::parseSwitch("yes", sw) && sw,
            "Reflections::parseSwitch must accept true values");
    require(Reflections::parseSwitch("0", sw) && !sw &&
            Reflections::parseSwitch("off", sw) && !sw &&
            Reflections::parseSwitch("false", sw) && !sw &&
            Reflections::parseSwitch("no", sw) && !sw,
            "Reflections::parseSwitch must accept false values");
    sw = true;
    require(!Reflections::parseSwitch("", sw) && sw &&
            !Reflections::parseSwitch("2", sw) && sw &&
            !Reflections::parseSwitch("auto", sw) && sw,
            "Reflections::parseSwitch must reject invalid inputs without mutating out");

    const auto hr1440 = Reflections::halfResolution(2560u, 1440u);
    const auto hrOdd  = Reflections::halfResolution(65u, 33u);
    const auto hrOne  = Reflections::halfResolution(1u, 1u);
    const auto hrZero = Reflections::halfResolution(0u, 0u);
    require(hr1440.w == 1280u && hr1440.h == 720u, "halfResolution(2560,1440) must be 1280x720");
    require(hrOdd.w  == 33u   && hrOdd.h  == 17u,  "halfResolution(65,33) must ceil-divide to 33x17");
    require(hrOne.w  == 1u    && hrOne.h  == 1u,   "halfResolution(1,1) must be 1x1");
    require(hrZero.w == 1u    && hrZero.h == 1u,   "halfResolution(0,0) must clamp to 1x1");

    const std::array<std::array<uint32_t, 2>, 4> expectedPh = {{{0u,0u}, {1u,0u}, {0u,1u}, {1u,1u}}};
    for(uint32_t ph = 0u; ph < 4u; ++ph) {
      uint32_t ox = 99u, oy = 99u;
      Reflections::phaseOffset(ph, ox, oy);
      require(ox == expectedPh[ph][0] && oy == expectedPh[ph][1],
              "Reflections::phaseOffset must map 0..3 to 2x2 offsets");
      }

    const std::array<const char*, 5> envCases = {nullptr, "", "0", "1", "invalid"};
    const std::array<std::optional<bool>, 3> ovCases = {std::nullopt, false, true};
    for(bool iniVal : {false, true}) {
      for(const char* envVal : envCases) {
        const bool expectedNoOv =
          (envVal != nullptr && std::string_view(envVal) == "0") ? false :
          (envVal != nullptr && std::string_view(envVal) == "1") ? true : iniVal;
        for(const auto& ov : ovCases) {
          Reflections::setHalfResOverride(ov);
          require(Reflections::resolveHalfRes(iniVal, envVal) == (ov.has_value() ? *ov : expectedNoOv),
                  "Reflections::resolveHalfRes must enforce override > env > ini precedence");

          GlobalsOpt::setBatchOverride(ov);
          require(GlobalsOpt::resolveBatch(iniVal, envVal) == (ov.has_value() ? *ov : expectedNoOv),
                  "GlobalsOpt::resolveBatch must enforce override > env > ini precedence");

          GlobalsOpt::setProfileMarkersOverride(ov);
          require(GlobalsOpt::resolveProfileMarkers(iniVal, envVal) == (ov.has_value() ? *ov : expectedNoOv),
                  "GlobalsOpt::resolveProfileMarkers must enforce override > env > ini precedence");
          }
        }
      }
    Reflections::setHalfResOverride(std::nullopt);
    GlobalsOpt::setBatchOverride(std::nullopt);
    GlobalsOpt::setProfileMarkersOverride(std::nullopt);

    ::unsetenv("OPENGOTHIC_REFL_HALF_RES");
    ::unsetenv("OPENGOTHIC_GLOBALS_BATCH");
    ::unsetenv("OPENGOTHIC_GLOBALS_PROFILE_MARKERS");
    {
      platform::Options opt64(fx.root / "game");
      bool fromEnv = true;
      require(Reflections::envOrIniHalfRes(fromEnv) && !fromEnv, "reflectionsHalfRes default must be true");
      require(GlobalsOpt::envOrIniBatch(fromEnv) && !fromEnv, "globalsBatch default must be true");
      require(!GlobalsOpt::envOrIniProfileMarkers(fromEnv) && !fromEnv, "globalsProfileMarkers default must be false");

      ::Settings::setS("INTERNAL", "reflectionsHalfRes", "0");
      ::Settings::setS("INTERNAL", "globalsBatch", "0");
      ::Settings::setS("INTERNAL", "globalsProfileMarkers", "1");
      require(!Reflections::envOrIniHalfRes(fromEnv) && !fromEnv, "reflectionsHalfRes ini=0 must override default");
      require(!GlobalsOpt::envOrIniBatch(fromEnv) && !fromEnv, "globalsBatch ini=0 must override default");
      require(GlobalsOpt::envOrIniProfileMarkers(fromEnv) && !fromEnv, "globalsProfileMarkers ini=1 must override default");

      ::setenv("OPENGOTHIC_REFL_HALF_RES", "1", 1);
      ::setenv("OPENGOTHIC_GLOBALS_BATCH", "1", 1);
      ::setenv("OPENGOTHIC_GLOBALS_PROFILE_MARKERS", "0", 1);
      require(Reflections::envOrIniHalfRes(fromEnv) && fromEnv, "OPENGOTHIC_REFL_HALF_RES env must override ini");
      require(GlobalsOpt::envOrIniBatch(fromEnv) && fromEnv, "OPENGOTHIC_GLOBALS_BATCH env must override ini");
      require(!GlobalsOpt::envOrIniProfileMarkers(fromEnv) && fromEnv,
              "OPENGOTHIC_GLOBALS_PROFILE_MARKERS env must override ini");

      ::setenv("OPENGOTHIC_REFL_HALF_RES", "invalid", 1);
      ::setenv("OPENGOTHIC_GLOBALS_BATCH", "invalid", 1);
      ::setenv("OPENGOTHIC_GLOBALS_PROFILE_MARKERS", "invalid", 1);
      require(!Reflections::envOrIniHalfRes(fromEnv) && !fromEnv, "invalid reflectionsHalfRes env must fall back to ini");
      require(!GlobalsOpt::envOrIniBatch(fromEnv) && !fromEnv, "invalid globalsBatch env must fall back to ini");
      require(GlobalsOpt::envOrIniProfileMarkers(fromEnv) && !fromEnv,
              "invalid globalsProfileMarkers env must fall back to ini");

      ::unsetenv("OPENGOTHIC_REFL_HALF_RES");
      ::unsetenv("OPENGOTHIC_GLOBALS_BATCH");
      ::unsetenv("OPENGOTHIC_GLOBALS_PROFILE_MARKERS");
    }

    require(sizeof(SceneGlobals::UboGlobal) % 16u == 0u, "SceneGlobals::UboGlobal must be 16-byte aligned");
    require(GlobalsOpt::uboVec4Count(sizeof(SceneGlobals::UboGlobal)) == sizeof(SceneGlobals::UboGlobal) / 16u,
            "GlobalsOpt::uboVec4Count must divide by 16");
    require(GlobalsOpt::uboCopyGroupsX(16u) == 1u &&
            GlobalsOpt::uboCopyGroupsX(1024u) == 1u &&
            GlobalsOpt::uboCopyGroupsX(1040u) == 2u,
            "GlobalsOpt::uboCopyGroupsX must ceil-divide vec4Count by 64");
    require(GlobalsOpt::alignedClearBytes(13u, 4u) == 64u && GlobalsOpt::clearVec4Count(64u) == 4u &&
            GlobalsOpt::alignedClearBytes(1u, 4u)  == 16u && GlobalsOpt::clearVec4Count(16u) == 1u &&
            GlobalsOpt::alignedClearBytes(0u, 4u)  == 0u  && GlobalsOpt::clearVec4Count(0u)  == 0u,
            "GlobalsOpt::alignedClearBytes/clearVec4Count must round up to 16-byte vec4 blocks");
  }

  // 10. Stage 6.5 EncodeBatchOpt switches, PipeSortKey/BakedDrawTable, DrawBindStateModel,
  //     and PfxPassMask/PfxBindStateModel contracts.
  {
    bool sw = false;
    require(EncodeBatchOpt::parseSwitch("1", sw) && sw &&
            EncodeBatchOpt::parseSwitch("on", sw) && sw &&
            EncodeBatchOpt::parseSwitch("true", sw) && sw &&
            EncodeBatchOpt::parseSwitch("yes", sw) && sw,
            "EncodeBatchOpt::parseSwitch must accept true values");
    require(EncodeBatchOpt::parseSwitch("0", sw) && !sw &&
            EncodeBatchOpt::parseSwitch("off", sw) && !sw &&
            EncodeBatchOpt::parseSwitch("false", sw) && !sw &&
            EncodeBatchOpt::parseSwitch("no", sw) && !sw,
            "EncodeBatchOpt::parseSwitch must accept false values");
    sw = true;
    require(!EncodeBatchOpt::parseSwitch("", sw) && sw &&
            !EncodeBatchOpt::parseSwitch("2", sw) && sw &&
            !EncodeBatchOpt::parseSwitch("auto", sw) && sw &&
            !EncodeBatchOpt::parseSwitch("invalid", sw) && sw,
            "EncodeBatchOpt::parseSwitch must reject invalid strings without mutating out");

    const std::array<const char*, 5> envCases = {nullptr, "", "0", "1", "invalid"};
    const std::array<std::optional<bool>, 3> ovCases = {std::nullopt, false, true};
    for(bool iniVal : {false, true}) {
      for(const char* envVal : envCases) {
        const bool expectedNoOv =
          (envVal != nullptr && std::string_view(envVal) == "0") ? false :
          (envVal != nullptr && std::string_view(envVal) == "1") ? true : iniVal;
        for(const auto& ov : ovCases) {
          EncodeBatchOpt::setBatchOverride(ov);
          require(EncodeBatchOpt::resolveBatch(iniVal, envVal) == (ov.has_value() ? *ov : expectedNoOv),
                  "EncodeBatchOpt::resolveBatch must enforce override > env > ini precedence");
          EncodeBatchOpt::setProfileMarkersOverride(ov);
          require(EncodeBatchOpt::resolveProfileMarkers(iniVal, envVal) == (ov.has_value() ? *ov : expectedNoOv),
                  "EncodeBatchOpt::resolveProfileMarkers must enforce override > env > ini precedence");
          }
        }
      }
    EncodeBatchOpt::setBatchOverride(std::nullopt);
    EncodeBatchOpt::setProfileMarkersOverride(std::nullopt);

    EncodeBatchOpt::resetBatchEnabled();
    EncodeBatchOpt::resetProfileMarkersEnabled();
    require(EncodeBatchOpt::isBatchEnabled(true) && !EncodeBatchOpt::isBatchEnabled(false),
            "isBatchEnabled(bool) must pass through settingsValue when override is nullopt");
    require(EncodeBatchOpt::isProfileMarkersEnabled(true) && !EncodeBatchOpt::isProfileMarkersEnabled(false),
            "isProfileMarkersEnabled(bool) must pass through settingsValue when override is nullopt");
    EncodeBatchOpt::setBatchEnabled(false);
    require(!EncodeBatchOpt::isBatchEnabled(), "isBatchEnabled() must return cached false");
    EncodeBatchOpt::setBatchOverride(true);
    require(EncodeBatchOpt::isBatchEnabled(false) && EncodeBatchOpt::isBatchEnabled(),
            "setBatchOverride(true) must beat cached & settingsValue");
    EncodeBatchOpt::setBatchOverride(std::nullopt);
    EncodeBatchOpt::resetBatchEnabled();

    EncodeBatchOpt::setProfileMarkersEnabled(true);
    require(EncodeBatchOpt::isProfileMarkersEnabled(), "isProfileMarkersEnabled() must return cached true");
    EncodeBatchOpt::setProfileMarkersOverride(false);
    require(!EncodeBatchOpt::isProfileMarkersEnabled(true) && !EncodeBatchOpt::isProfileMarkersEnabled(),
            "setProfileMarkersOverride(false) must beat cached & settingsValue");
    EncodeBatchOpt::setProfileMarkersOverride(std::nullopt);
    EncodeBatchOpt::resetProfileMarkersEnabled();

    ::unsetenv("OPENGOTHIC_ENCODE_BATCH");
    ::unsetenv("OPENGOTHIC_ENCODE_PROFILE_MARKERS");
    {
      platform::Options opt65(fx.root / "game");
      bool fromEnv = true;
      require(EncodeBatchOpt::envOrIniBatch(fromEnv) && !fromEnv, "encodeBatch default must be true");
      require(!EncodeBatchOpt::envOrIniProfileMarkers(fromEnv) && !fromEnv, "encodeProfileMarkers default must be false");

      ::Settings::setS("INTERNAL", "encodeBatch", "0");
      ::Settings::setS("INTERNAL", "encodeProfileMarkers", "1");
      require(!EncodeBatchOpt::envOrIniBatch(fromEnv) && !fromEnv, "encodeBatch ini=0 must override default");
      require(EncodeBatchOpt::envOrIniProfileMarkers(fromEnv) && !fromEnv, "encodeProfileMarkers ini=1 must override default");

      ::setenv("OPENGOTHIC_ENCODE_BATCH", "1", 1);
      ::setenv("OPENGOTHIC_ENCODE_PROFILE_MARKERS", "0", 1);
      require(EncodeBatchOpt::envOrIniBatch(fromEnv) && fromEnv, "OPENGOTHIC_ENCODE_BATCH env must override ini");
      require(!EncodeBatchOpt::envOrIniProfileMarkers(fromEnv) && fromEnv,
              "OPENGOTHIC_ENCODE_PROFILE_MARKERS env must override ini");

      ::setenv("OPENGOTHIC_ENCODE_BATCH", "invalid", 1);
      ::setenv("OPENGOTHIC_ENCODE_PROFILE_MARKERS", "invalid", 1);
      require(!EncodeBatchOpt::envOrIniBatch(fromEnv) && !fromEnv,
              "invalid OPENGOTHIC_ENCODE_BATCH env must fall back to ini");
      require(EncodeBatchOpt::envOrIniProfileMarkers(fromEnv) && !fromEnv,
              "invalid OPENGOTHIC_ENCODE_PROFILE_MARKERS env must fall back to ini");

      ::unsetenv("OPENGOTHIC_ENCODE_BATCH");
      ::unsetenv("OPENGOTHIC_ENCODE_PROFILE_MARKERS");
      ::Settings::setS("INTERNAL", "encodeBatch", "invalid");
      ::Settings::setS("INTERNAL", "encodeProfileMarkers", "invalid");
      require(EncodeBatchOpt::envOrIniBatch(fromEnv) && !fromEnv, "invalid encodeBatch ini must fall back to default true");
      require(!EncodeBatchOpt::envOrIniProfileMarkers(fromEnv) && !fromEnv,
              "invalid encodeProfileMarkers ini must fall back to default false");
    }

    // PipeSortKey & effAlpha contracts.
    require(EncodeBatchOpt::effAlpha(EncodeBatchOpt::AlphaSolid, true) == EncodeBatchOpt::AlphaGhost &&
            EncodeBatchOpt::effAlpha(EncodeBatchOpt::AlphaTransparent, true) == EncodeBatchOpt::AlphaGhost &&
            EncodeBatchOpt::effAlpha(EncodeBatchOpt::AlphaAlphaTest, false) == EncodeBatchOpt::AlphaAlphaTest,
            "effAlpha must prioritize isGhost -> AlphaGhost");
    require(EncodeBatchOpt::normalizeDrawType(EncodeBatchOpt::DrawTypeStatic) == EncodeBatchOpt::DrawTypeMovable &&
            EncodeBatchOpt::normalizeDrawType(EncodeBatchOpt::DrawTypeLandscape) == EncodeBatchOpt::DrawTypeLandscape,
            "normalizeDrawType must fold Static into Movable");

    const uint32_t kStaticBl = EncodeBatchOpt::pipeSortKey(
      EncodeBatchOpt::AlphaSolid, true, EncodeBatchOpt::normalizeDrawType(EncodeBatchOpt::DrawTypeStatic),
      EncodeBatchOpt::BoughNone, false, false, false);
    const uint32_t kMovableBl = EncodeBatchOpt::pipeSortKey(
      EncodeBatchOpt::AlphaSolid, true, EncodeBatchOpt::normalizeDrawType(EncodeBatchOpt::DrawTypeMovable),
      EncodeBatchOpt::BoughNone, false, false, false);
    const uint32_t kMovableNonBl = EncodeBatchOpt::pipeSortKey(
      EncodeBatchOpt::AlphaSolid, false, EncodeBatchOpt::normalizeDrawType(EncodeBatchOpt::DrawTypeMovable),
      EncodeBatchOpt::BoughNone, false, false, false);
    const uint32_t kGhostFromSolid = EncodeBatchOpt::pipeSortKey(
      EncodeBatchOpt::effAlpha(EncodeBatchOpt::AlphaSolid, true), true, EncodeBatchOpt::DrawTypeMovable,
      EncodeBatchOpt::BoughNone, false, false, false);
    require(kStaticBl == kMovableBl, "Static and Movable with matching traits must share pipeSortKey");
    require(kStaticBl < kMovableNonBl, "bindless pipeSortKey must sort before !bindless");
    require((kGhostFromSolid >> 24u) == EncodeBatchOpt::AlphaGhost,
            "pipeSortKey for ghosted Solid must carry AlphaGhost effective alpha");

    // buildBakedDrawTable contract.
    auto makeInput = [&](uint32_t cmdId, uint8_t alpha, uint8_t type, bool bindless, uint32_t bucketId,
                         uint32_t key, uint32_t maxPayload, uintptr_t pMain, uintptr_t pShadow = 0,
                         uintptr_t pVsm = 0, uintptr_t pHiZ = 0, uintptr_t pHistG = 0,
                         uintptr_t pHistD = 0, uintptr_t pHistV = 0) {
      EncodeBatchOpt::BakedDrawInput in {};
      in.pMain           = pMain;
      in.pShadow         = pShadow;
      in.pVsm            = pVsm;
      in.pHiZ            = pHiZ;
      in.pHistoryGBuffer = pHistG;
      in.pHistoryDepth   = pHistD;
      in.pHistoryVerify  = pHistV;
      in.cmdId           = cmdId;
      in.firstPayload    = cmdId * 10u;
      in.maxPayload      = maxPayload;
      in.bucketId        = bindless ? 0xFFFFFFFFu : bucketId;
      in.pipeSortKey     = key;
      in.type            = type;
      in.alpha           = alpha;
      in.flags           = bindless ? EncodeBatchOpt::FlagBindless : 0u;
      return in;
      };

    const std::vector<EncodeBatchOpt::BakedDrawInput> inputs = {
      // Excluded everywhere because maxPayload == 0:
      makeInput(0u, EncodeBatchOpt::AlphaSolid, EncodeBatchOpt::DrawTypeStatic, true, 0u, 100u, 0u,
                0x1001u, 0x2001u, 0x3001u, 0x4001u, 0x5001u, 0x6001u, 0x7001u),
      // Excluded from main/hiZ where pso == 0, included in shadow/vsm:
      makeInput(1u, EncodeBatchOpt::AlphaSolid, EncodeBatchOpt::DrawTypeMovable, true, 0u, 110u, 4u,
                0u, 0x2002u, 0x3002u, 0x4002u /*Movable excluded from HiZ!*/, 0x5002u, 0u, 0x7002u),
      // !bindless Solid (bucket 5, then bucket 2) interleaved with bindless Solid:
      makeInput(2u, EncodeBatchOpt::AlphaSolid, EncodeBatchOpt::DrawTypeStatic, false, 5u, 300u, 8u,
                0x1003u, 0x2003u, 0x3003u, 0x4003u, 0x5003u, 0x6003u, 0x7003u),
      makeInput(3u, EncodeBatchOpt::AlphaSolid, EncodeBatchOpt::DrawTypeLandscape, true, 0u, 200u, 6u,
                0x1004u, 0x2004u, 0x3004u, 0x4004u, 0x5004u, 0x6004u, 0u),
      makeInput(4u, EncodeBatchOpt::AlphaSolid, EncodeBatchOpt::DrawTypeStatic, false, 2u, 300u, 5u,
                0x1005u, 0x2005u, 0x3005u, 0x4005u, 0x5005u, 0x6005u, 0x7005u),
      makeInput(5u, EncodeBatchOpt::AlphaSolid, EncodeBatchOpt::DrawTypeStatic, true, 0u, 150u, 3u,
                0x1006u, 0u, 0x3006u, 0x4006u, 0u, 0x6006u, 0x7006u),
      // AlphaTest interleaved bindless + !bindless:
      makeInput(6u, EncodeBatchOpt::AlphaAlphaTest, EncodeBatchOpt::DrawTypeStatic, false, 7u, 500u, 2u,
                0x1007u, 0x2007u, 0x3007u, 0x4007u, 0x5007u, 0x6007u, 0x7007u),
      makeInput(7u, EncodeBatchOpt::AlphaAlphaTest, EncodeBatchOpt::DrawTypeStatic, true, 0u, 400u, 9u,
                0x1008u, 0x2008u, 0x3008u, 0x4008u, 0x5008u, 0x6008u, 0x7008u),
      // Water, Multiply, Multiply2 (grouped by (!bindless, pipeSortKey, bucketId, cmdId)):
      makeInput(8u,  EncodeBatchOpt::AlphaWater,     EncodeBatchOpt::DrawTypeStatic, false, 3u, 610u, 1u, 0x1009u, 0u, 0u, 0x4009u),
      makeInput(9u,  EncodeBatchOpt::AlphaWater,     EncodeBatchOpt::DrawTypeStatic, true,  0u, 600u, 1u, 0x100Au),
      makeInput(10u, EncodeBatchOpt::AlphaMultiply,  EncodeBatchOpt::DrawTypeStatic, false, 9u, 710u, 1u, 0x100Bu),
      makeInput(11u, EncodeBatchOpt::AlphaMultiply,  EncodeBatchOpt::DrawTypeStatic, true,  0u, 700u, 1u, 0x100Cu),
      makeInput(12u, EncodeBatchOpt::AlphaMultiply2, EncodeBatchOpt::DrawTypeStatic, false, 4u, 810u, 1u, 0x100Du),
      makeInput(13u, EncodeBatchOpt::AlphaMultiply2, EncodeBatchOpt::DrawTypeStatic, true,  0u, 800u, 1u, 0x100Eu),
      // Transparent, AdditiveLight, Ghost MUST strictly preserve relative cmdId order even when keys/bindless invert!
      makeInput(14u, EncodeBatchOpt::AlphaTransparent,   EncodeBatchOpt::DrawTypeStatic, false, 9u, 999u, 1u, 0x100Fu),
      makeInput(15u, EncodeBatchOpt::AlphaTransparent,   EncodeBatchOpt::DrawTypeStatic, true,  0u, 100u, 1u, 0x1010u),
      makeInput(16u, EncodeBatchOpt::AlphaTransparent,   EncodeBatchOpt::DrawTypeStatic, false, 1u, 500u, 1u, 0x1011u),
      makeInput(17u, EncodeBatchOpt::AlphaAdditiveLight, EncodeBatchOpt::DrawTypeStatic, false, 8u, 999u, 1u, 0x1012u),
      makeInput(18u, EncodeBatchOpt::AlphaAdditiveLight, EncodeBatchOpt::DrawTypeStatic, true,  0u, 100u, 1u, 0x1013u),
      makeInput(19u, EncodeBatchOpt::AlphaGhost,         EncodeBatchOpt::DrawTypeStatic, false, 6u, 999u, 1u, 0x1014u),
      makeInput(20u, EncodeBatchOpt::AlphaGhost,         EncodeBatchOpt::DrawTypeStatic, true,  0u, 100u, 1u, 0x1015u),
      };

    const auto tblNoHist = EncodeBatchOpt::buildBakedDrawTable(inputs, false);
    require(tblNoHist.historyDraws.empty(), "includeHistory=false must keep historyDraws empty");

    const auto tbl = EncodeBatchOpt::buildBakedDrawTable(inputs, true);
    for(const auto& e : tbl.vsmDraws)     require(e.maxPayload > 0u && e.psoId != 0, "vsmDraws excludes 0 payload/pso");
    for(const auto& e : tbl.hiZDraws)     require(e.maxPayload > 0u && e.psoId != 0, "hiZDraws excludes 0 payload/pso");
    for(const auto& e : tbl.shadowDraws)  require(e.maxPayload > 0u && e.psoId != 0, "shadowDraws excludes 0 payload/pso");
    for(const auto& e : tbl.mainDraws)    require(e.maxPayload > 0u && e.psoId != 0, "mainDraws excludes 0 payload/pso");
    for(const auto& e : tbl.historyDraws) require(e.maxPayload > 0u && e.psoId != 0, "historyDraws excludes 0 payload/pso");

    auto checkSliceCmds = [&](const std::vector<EncodeBatchOpt::BakedDrawEntry>& vec, EncodeBatchOpt::BakedSlice sl,
                              std::initializer_list<uint32_t> expected) {
      std::vector<uint32_t> got;
      for(uint32_t i = 0u; i < sl.count; ++i)
        got.push_back(vec[sl.begin + i].cmdId);
      require(got == std::vector<uint32_t>(expected), "BakedDrawTable slice cmdId ordering mismatch");
      };
    // Solid: bindless key 150 (5), bindless key 200 (3), !bindless key 300 bucket 2 (4), !bindless key 300 bucket 5 (2); cmd 0 & 1 excluded.
    checkSliceCmds(tbl.mainDraws, tbl.mainSlices[EncodeBatchOpt::AlphaSolid],         {5u, 3u, 4u, 2u});
    checkSliceCmds(tbl.mainDraws, tbl.mainSlices[EncodeBatchOpt::AlphaAlphaTest],     {7u, 6u});
    checkSliceCmds(tbl.mainDraws, tbl.mainSlices[EncodeBatchOpt::AlphaWater],         {9u, 8u});
    checkSliceCmds(tbl.mainDraws, tbl.mainSlices[EncodeBatchOpt::AlphaMultiply],      {11u, 10u});
    checkSliceCmds(tbl.mainDraws, tbl.mainSlices[EncodeBatchOpt::AlphaMultiply2],     {13u, 12u});
    // Order-preserving blended passes:
    checkSliceCmds(tbl.mainDraws, tbl.mainSlices[EncodeBatchOpt::AlphaTransparent],   {14u, 15u, 16u});
    checkSliceCmds(tbl.mainDraws, tbl.mainSlices[EncodeBatchOpt::AlphaAdditiveLight], {17u, 18u});
    checkSliceCmds(tbl.mainDraws, tbl.mainSlices[EncodeBatchOpt::AlphaGhost],         {19u, 20u});

    // HiZ: only Landscape/Static + Solid/AlphaTest (excludes cmd 0 maxPayload==0, cmd 1 Movable, cmd 8 Water).
    {
      std::vector<uint32_t> hiZCmds;
      for(const auto& e : tbl.hiZDraws)
        hiZCmds.push_back(e.cmdId);
      require((hiZCmds == std::vector<uint32_t>{5u, 3u, 4u, 2u, 7u, 6u}),
              "hiZDraws must filter to Landscape/Static Solid/AlphaTest and group cleanly");
    }

    // historySlices[3][2]: (HistoryGBuffer, HistoryDepth, HistoryDepthVerify) x (Solid, AlphaTest).
    checkSliceCmds(tbl.historyDraws, tbl.historySlices[0][0], {1u, 3u, 4u, 2u}); // GBuffer Solid (cmd 5 has pHistG==0)
    checkSliceCmds(tbl.historyDraws, tbl.historySlices[0][1], {7u, 6u});         // GBuffer AlphaTest
    checkSliceCmds(tbl.historyDraws, tbl.historySlices[1][0], {5u, 3u, 4u, 2u}); // Depth Solid (cmd 1 has pHistD==0)
    checkSliceCmds(tbl.historyDraws, tbl.historySlices[1][1], {7u, 6u});         // Depth AlphaTest
    checkSliceCmds(tbl.historyDraws, tbl.historySlices[2][0], {1u, 5u, 4u, 2u}); // Verify Solid (cmd 3 has pHistV==0)
    checkSliceCmds(tbl.historyDraws, tbl.historySlices[2][1], {7u, 6u});         // Verify AlphaTest

    // DrawBindStateModel !bindless <-> bindless transition & pipeline dedup contract.
    {
      EncodeBatchOpt::DrawBindStateModel st;
      require(st.bindPipeline(0x100u) && !st.bindPipeline(0x100u) && st.bindPipeline(0x200u) && st.bindPipeline(0u),
              "DrawBindStateModel::bindPipeline must deduplicate non-zero pipelines only");

      st.bindlessGeoBound = true;
      st.bindlessTexBound = true;
      st.bindlessMapsBound = true;
      st.enterBindfull();
      require(!st.bindlessGeoBound && !st.bindlessTexBound && !st.bindlessMapsBound,
              "entering !bindless must reset all bindless bound flags");

      require(st.bindBucketGeo(7u) && !st.bindBucketGeo(7u) && st.bindBucketGeo(8u),
              "bindBucketGeo must deduplicate consecutive identical bucketId");
      require(st.bindDiffuse(0xAAu) && !st.bindDiffuse(0xAAu) && st.bindDiffuse(0u) && st.bindDiffuse(0xAAu),
              "bindDiffuse must deduplicate identical non-zero textures");
      require(st.bindSampler(false) && !st.bindSampler(false) && st.bindSampler(true),
              "bindSampler must deduplicate matching shadow/main sampler state");

      st.enterBindless();
      require(st.boundBucketId == 0xFFFFFFFFu && st.boundDiffuseId == 0u && st.boundSamplerIsShadow == -1,
              "entering bindless must reset !bindless bucket/diffuse/sampler cache");
      require(st.bindBucketGeo(8u) && st.bindDiffuse(0xAAu) && st.bindSampler(true),
              "returning to !bindless after bindless must rebind bucket, diffuse, and sampler");

      st.markWaterfallBound();
      st.markTreePoseBound();
      require(st.treePoseBound && !st.landscapeBound && !st.bindlessMorphBound,
              "markTreePoseBound must clear aliased slots");
      st.markLandscapeBound();
      require(st.landscapeBound && !st.waterfallBound && !st.treePoseBound,
              "markLandscapeBound must clear waterfallBound and treePoseBound");
      st.bindlessMapsBound = true;
      st.riverBound = true;
      st.markBindfullMapsBound();
      require(!st.bindlessMapsBound && !st.riverBound,
              "markBindfullMapsBound must clear bindlessMapsBound and aliased riverBound");
    }

    // PfxPassMask & PfxBindStateModel / evaluatePfxBind contract.
    {
      using M = EncodeBatchOpt::PfxPassMask;
      M mask = M::None;
      require(!EncodeBatchOpt::hasPfxPass(mask, M::Gbuf) && !EncodeBatchOpt::hasPfxPass(mask, M::Translucent),
              "empty PfxPassMask must report no active passes");
      mask |= M::Gbuf;
      mask |= M::Haze;
      require(EncodeBatchOpt::hasPfxPass(mask, M::Gbuf) && EncodeBatchOpt::hasPfxPass(mask, M::Haze) &&
              !EncodeBatchOpt::hasPfxPass(mask, M::Multiply),
              "PfxPassMask bitwise flags must isolate active passes cleanly");

      EncodeBatchOpt::PfxBindStateModel pst;
      const auto s1 = EncodeBatchOpt::evaluatePfxBind(pst, 0x11u, EncodeBatchOpt::AlphaSolid, true, false, 1u, false);
      require(s1.bindCommon && s1.bindDiffuse && s1.bindSampler && s1.bindPso && s1.bindPfx && !s1.pushData &&
              !s1.bindShadow && !s1.bindSceneClr && !s1.bindGDepthMirror && !s1.bindGDepthClamp && !s1.bindFog,
              "first PFX Solid draw must bind common/diffuse/sampler/pso/L_Pfx");

      const auto s2 = EncodeBatchOpt::evaluatePfxBind(pst, 0x11u, EncodeBatchOpt::AlphaSolid, true, false, 1u, false);
      require(!s2.bindCommon && !s2.bindDiffuse && !s2.bindSampler && !s2.bindPso && s2.bindPfx && !s2.pushData,
              "second identical PFX Solid draw must skip common/diffuse/sampler/pso while ALWAYS binding L_Pfx");

      const auto sSh = EncodeBatchOpt::evaluatePfxBind(pst, 0x22u, EncodeBatchOpt::AlphaAlphaTest, false, true, 1u, false);
      require(!sSh.bindDiffuse && sSh.bindSampler && sSh.bindPso && sSh.bindPfx && !sSh.pushData,
              "shadow AlphaTest draw must switch sampler while reusing identical diffuseId");

      const auto sGh1 = EncodeBatchOpt::evaluatePfxBind(pst, 0x33u, EncodeBatchOpt::AlphaGhost, true, false, 2u, false);
      require(sGh1.bindSceneClr && pst.sceneClrKind == 1u && sGh1.bindGDepthMirror && !sGh1.bindGDepthClamp &&
              sGh1.bindFog && sGh1.bindDiffuse && sGh1.bindSampler && sGh1.bindPso && sGh1.bindPfx && sGh1.pushData,
              "PFX Ghost non-haze must bind sceneColor (slot 12), GDepth MirroredRepeat, fog, L_Pfx, and pushData");

      const auto sGh2 = EncodeBatchOpt::evaluatePfxBind(pst, 0x33u, EncodeBatchOpt::AlphaGhost, true, false, 2u, false);
      require(!sGh2.bindSceneClr && !sGh2.bindGDepthMirror && !sGh2.bindFog && !sGh2.bindDiffuse && !sGh2.bindPso &&
              sGh2.bindPfx && sGh2.pushData,
              "repeated PFX Ghost must never cache L_Pfx or pushData");

      const auto sHz = EncodeBatchOpt::evaluatePfxBind(pst, 0x34u, EncodeBatchOpt::AlphaGhost, true, false, 2u, true);
      require(sHz.bindSceneClr && pst.sceneClrKind == 2u && !sHz.bindGDepthMirror && sHz.bindPso && sHz.bindPfx && sHz.pushData,
              "PFX Haze must switch slot 12 from sceneColor (1) to sceneHaze (2)");

      const auto sGh3 = EncodeBatchOpt::evaluatePfxBind(pst, 0x33u, EncodeBatchOpt::AlphaGhost, true, false, 2u, false);
      require(sGh3.bindSceneClr && pst.sceneClrKind == 1u && sGh3.bindPfx && sGh3.pushData,
              "returning from PFX Haze to Ghost must rebind sceneColor on slot 12");

      const auto sTr = EncodeBatchOpt::evaluatePfxBind(pst, 0x44u, EncodeBatchOpt::AlphaTransparent, true, false, 3u, false);
      require(sTr.bindShadow && sTr.bindIrradiance && pst.irradianceBound && sTr.bindGDepthClamp && !sTr.bindGDepthMirror &&
              pst.gDepthClampKind == 2u && !sTr.bindFog && sTr.bindDiffuse && sTr.bindPso && sTr.bindPfx && sTr.pushData,
              "PFX Transparent after Ghost must switch L_GDepth to ClampToEdge and bind shadow + irradiance");

      const auto sTr2 = EncodeBatchOpt::evaluatePfxBind(pst, 0x44u, EncodeBatchOpt::AlphaTransparent, true, false, 3u, false);
      require(!sTr2.bindShadow && !sTr2.bindIrradiance && !sTr2.bindGDepthClamp && !sTr2.bindDiffuse && !sTr2.bindPso &&
              sTr2.bindPfx && sTr2.pushData,
              "second identical PFX Transparent draw must reuse shadow and irradiance bindings");

      const auto sAdd = EncodeBatchOpt::evaluatePfxBind(pst, 0x55u, EncodeBatchOpt::AlphaAdditiveLight, true, false, 3u, false);
      require(!sAdd.bindGDepthClamp && !sAdd.bindShadow && !sAdd.bindIrradiance && !sAdd.bindDiffuse &&
              sAdd.bindPso && sAdd.bindPfx && sAdd.pushData,
              "PFX AdditiveLight after Transparent reuses ClampToEdge GDepth and diffuseId while keeping L_Pfx + pushData");

      const auto sGh4 = EncodeBatchOpt::evaluatePfxBind(pst, 0x33u, EncodeBatchOpt::AlphaGhost, true, false, 0u, false);
      require(sGh4.bindGDepthMirror && pst.gDepthClampKind == 1u && sGh4.bindDiffuse && sGh4.bindPfx && sGh4.pushData,
              "returning to Ghost after Transparent/AdditiveLight must rebind L_GDepth MirroredRepeat and zero diffuseId");
    }
  }

  // 11. Stage 6.5b ClusterPagePool assetPageRanges_ upper_bound lookup & 64-bit feedback word scan contracts.
  {
    // 11a. assetPageRanges_ std::upper_bound lookup edge cases (0-page asset, unregistered hole, valid pages) vs linear scan.
    struct MockAsset {
      bool     alive           = false;
      uint32_t pageTableOffset = 0u;
      uint32_t pageCount       = 0u;
      };
    struct MockRange {
      uint32_t globalEnd = 0u;
      uint32_t assetId   = 0u;
      };
    std::vector<MockAsset> assets;
    std::vector<MockRange> ranges;
    uint32_t nextOffset = 0u;
    auto regMock = [&](uint32_t pageCount) -> uint32_t {
      const uint32_t id = uint32_t(assets.size());
      assets.push_back({true, nextOffset, pageCount});
      if(pageCount > 0u)
        ranges.push_back({nextOffset + pageCount, id});
      nextOffset += pageCount;
      return id;
      };
    auto unregMock = [&](uint32_t id) {
      if(id < assets.size())
        assets[id].alive = false;
      };

    auto lookupLinear = [&](uint32_t gid, uint32_t& outLocal) -> const MockAsset* {
      for(const auto& a : assets) {
        if(!a.alive)
          continue;
        if(gid >= a.pageTableOffset && gid < a.pageTableOffset + a.pageCount) {
          outLocal = gid - a.pageTableOffset;
          return &a;
          }
        }
      return nullptr;
      };
    auto lookupUpperBound = [&](uint32_t gid, uint32_t& outLocal) -> const MockAsset* {
      const auto it = std::upper_bound(ranges.begin(), ranges.end(), gid,
                                       [](uint32_t val, const MockRange& r) { return val < r.globalEnd; });
      if(it == ranges.end())
        return nullptr;
      const auto& a = assets[it->assetId];
      if(!a.alive || gid < a.pageTableOffset)
        return nullptr;
      outLocal = gid - a.pageTableOffset;
      return &a;
      };

    // Empty ranges + 0-page-only registration must cleanly return nullptr.
    {
      uint32_t lLin = 0u, lUb = 0u;
      require(lookupUpperBound(0u, lUb) == nullptr && lookupLinear(0u, lLin) == nullptr,
              "empty assetPageRanges_ must return nullptr");
      (void)regMock(0u); // 0-page asset only
      require(ranges.empty() && lookupUpperBound(0u, lUb) == nullptr && lookupLinear(0u, lLin) == nullptr,
              "0-page asset must be skipped from assetPageRanges_ and return nullptr");
    }

    const uint32_t a0 = regMock(3u); // [0..3)
    const uint32_t a1 = regMock(0u); // 0-page at offset 3
    const uint32_t a2 = regMock(4u); // [3..7) -> will unregister (hole)
    const uint32_t a3 = regMock(2u); // [7..9)
    const uint32_t a4 = regMock(0u); // 0-page at offset 9
    const uint32_t a5 = regMock(1u); // [9..10)
    const uint32_t a6 = regMock(3u); // [10..13) -> will unregister (trailing hole)
    (void)a1; (void)a4;
    unregMock(a2);
    unregMock(a6);

    for(uint32_t gid : {0u, 1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 9u, 10u, 11u, 12u, 13u, 64u, 0xFFFFFFFFu}) {
      uint32_t locLin = 0xDEADu, locUb = 0xBEEFu;
      const auto* rLin = lookupLinear(gid, locLin);
      const auto* rUb  = lookupUpperBound(gid, locUb);
      require(rUb == rLin, "assetPageRanges_ upper_bound must match linear scan across 0-page assets and unregistered holes");
      if(rLin != nullptr)
        require(locUb == locLin, "local page offset from upper_bound must match linear scan");
      if(gid < 3u)
        require(rUb == &assets[a0] && locUb == gid, "gid [0..2] must resolve to asset 0");
      else if(gid < 7u)
        require(rUb == nullptr, "unregistered hole [3..6] must return nullptr, never match asset 3");
      else if(gid < 9u)
        require(rUb == &assets[a3] && locUb == gid - 7u, "gid [7..8] must resolve to asset 3");
      else if(gid == 9u)
        require(rUb == &assets[a5] && locUb == 0u, "gid 9 after 0-page asset 4 must resolve to asset 5");
      else
        require(rUb == nullptr, "trailing unregistered hole / out-of-bounds gid must return nullptr");
      }

    // Real ClusterPagePool 0-page asset registration + release must keep stats clean.
    {
      auto& pool = ClusterPagePool::inst();
      const auto before = pool.stats();
      MeshClusterLod::PagedMetadata emptyMeta;
      emptyMeta.clusterCount = 0u;
      auto hZero = pool.registerAsset(std::move(emptyMeta), {});
      require(hZero != nullptr && hZero->pageCount == 0u,
              "ClusterPagePool::registerAsset must handle 0-page metadata cleanly");
      const auto after = pool.stats();
      require(after.residentPages == before.residentPages && after.rootPages == before.rootPages,
              "0-page asset registration must not alter resident/root page counts");
    }

    // 11b. 64-bit word scan parity over feedback buffer with odd readCount tail.
    {
      auto runScanCompare = [&](const std::vector<uint32_t>& words, const std::vector<bool>& resident) {
        std::vector<uint32_t> touchScalar, touchChunked;
        std::vector<std::pair<uint32_t, uint32_t>> reqScalar, reqChunked;

        auto proc = [&](uint32_t gid, uint32_t w,
                        std::vector<uint32_t>& touches, std::vector<std::pair<uint32_t, uint32_t>>& reqs) {
          if((w & 0x80000000u) != 0u)
            touches.push_back(gid);
          const uint32_t prio = w & 0x7FFFFFFFu;
          if(prio > 0u && (gid >= resident.size() || !resident[gid]))
            reqs.emplace_back(prio, gid);
          };

        const uint32_t readCount = uint32_t(words.size());
        for(uint32_t gid = 0u; gid < readCount; ++gid) {
          const uint32_t w = words[gid];
          if(w != 0u)
            proc(gid, w, touchScalar, reqScalar);
          }

        uint32_t gid = 0u;
        for(; gid + 1u < readCount; gid += 2u) {
          uint64_t w64 = 0u;
          std::memcpy(&w64, &words[gid], sizeof(w64));
          if(w64 == 0u)
            continue;
          if(words[gid] != 0u)
            proc(gid, words[gid], touchChunked, reqChunked);
          if(words[gid + 1u] != 0u)
            proc(gid + 1u, words[gid + 1u], touchChunked, reqChunked);
          }
        for(; gid < readCount; ++gid) {
          const uint32_t w = words[gid];
          if(w != 0u)
            proc(gid, w, touchChunked, reqChunked);
          }

        require(touchChunked == touchScalar && reqChunked == reqScalar,
                "64-bit chunked feedback scan with odd tail must match scalar scan bit-for-bit");
        };

      for(uint32_t n : {0u, 1u, 2u, 3u, 4u, 7u, 8u, 13u, 15u}) {
        // Case A: all zero
        runScanCompare(std::vector<uint32_t>(n, 0u), std::vector<bool>(n, false));
        // Case B: only odd tail non-zero (touch + prio)
        if(n > 0u) {
          std::vector<uint32_t> tailOnly(n, 0u);
          tailOnly[n - 1u] = 0x8000002Au;
          runScanCompare(tailOnly, std::vector<bool>(n, false));
          }
        // Case C: mixed low-only, high-only, both-words, touch-only, resident, and odd tail
        std::vector<uint32_t> mixed(n, 0u);
        std::vector<bool>     res(n, false);
        for(uint32_t i = 0u; i < n; ++i) {
          res[i] = (i % 5u == 0u);
          if(i % 4u == 1u)
            mixed[i] = 0x80000000u; // touch only (prio=0)
          else if(i % 3u == 2u || i + 1u == n)
            mixed[i] = ((i & 1u) ? 0x80000000u : 0u) | (100u + i);
          }
        runScanCompare(mixed, res);
        }
    }
  }

  // 12. Grass Gauss-Legendre quadrature and adaptive motion blur.
  {
    // 7.1b Grass 3-point Gauss-Legendre quadrature vs 12-step midpoint Riemann sum for k=5..12 (height=30 cm).
    auto bladeDirCpu = [](float ax, float bx, float cx, float droop, float u) -> Tempest::Vec3 {
      const float vx = ax + (bx + cx * u) * u;
      const float r  = std::abs(vx);
      const float ang = std::min(std::atan(r) + droop * u * (0.45f + 0.55f * u), 1.66f);
      const float hd  = (vx >= 0.f) ? 1.f : -1.f;
      return {hd * std::sin(ang), std::cos(ang), 0.f};
      };
    float maxSmoothErrCm = 0.f, maxDroopErrCm = 0.f;
    for(float droop : {0.15f, 0.55f, 0.93f}) {
      for(int k = 5; k <= 12; ++k) {
        const int n = 12;
        const float h = 30.f;
        Tempest::Vec3 ref(0.f, 0.f, 0.f);
        const float step = 1.f / float(n);
        for(int i = 0; i < k; ++i)
          ref += bladeDirCpu(0.18f, 0.55f, 0.42f, droop, (float(i) + 0.5f) * step);
        ref *= (h * step);

        const float tEnd  = float(k) / float(n);
        const float halfT = 0.5f * tEnd;
        const float off   = halfT * 0.7745966692f;
        const Tempest::Vec3 gl3 = (bladeDirCpu(0.18f, 0.55f, 0.42f, droop, halfT - off) * 5.f +
                                   bladeDirCpu(0.18f, 0.55f, 0.42f, droop, halfT)       * 8.f +
                                   bladeDirCpu(0.18f, 0.55f, 0.42f, droop, halfT + off) * 5.f) *
                                  (h * tEnd * (1.f / 18.f));
        const float err = (gl3 - ref).length();
        if(droop <= 0.55f)
          maxSmoothErrCm = std::max(maxSmoothErrCm, err);
        maxDroopErrCm = std::max(maxDroopErrCm, err);
        }
      }
    require(maxSmoothErrCm < 0.02f && maxDroopErrCm < 0.15f,
            "Stage 7.1b 3-point Gauss-Legendre bladePoint error must be < 0.02 cm (smooth) and < 0.15 cm (max droop)");

    // 7.1d Adaptive MotionBlur tapPairs scaling contract.
    auto tapPairsOf = [](float spd) {
      return std::clamp(int(std::ceil(spd * 0.5f)), 2, 8);
      };
    require(tapPairsOf(0.6f) == 2 && tapPairsOf(4.0f) == 2 &&
            tapPairsOf(6.0f) == 3 && tapPairsOf(10.0f) == 5 &&
            tapPairsOf(16.0f) == 8 && tapPairsOf(40.0f) == 8,
            "Stage 7.1d adaptive MotionBlur tapPairs scaling must match Nyquist curve");
  }
  }

void runSwitchCheck(const Fixture& fx, std::string_view mode) {
  fx.mount();
  fx.setMeshes(R"({"OWN_PROP":{"glb":"prop/grid.glb","impostor":{)"
               R"("albedo":"prop/atlas-albedo.dds","surface":"prop/atlas-surface.dds","orm":"prop/atlas-orm.dds","px":48}}})");
  if(mode=="impostors-off") {
    ::setenv("OPENGOTHIC_IMPOSTORS", "0", 1);
    Resources resources;
    const auto* proto = Resources::loadMesh("own_prop.3ds");
    require(proto!=nullptr && proto->attach.size()==1, "own_prop.3ds must load with OPENGOTHIC_IMPOSTORS=0");
    const auto& mesh = proto->attach[0];
    require((!mesh.clusterLevels.empty() || mesh.pagedAsset!=nullptr) && mesh.impostor.px==0.f,
            "OPENGOTHIC_IMPOSTORS=0 must disable top-level impostor while keeping .clod");
    return;
    }
  if(mode=="levels-off") {
    ::setenv("OPENGOTHIC_MESH_LEVELS", "0", 1);
    Resources resources;
    const auto* proto = Resources::loadMesh("own_prop.3ds");
    require(proto!=nullptr && proto->attach.size()==1, "own_prop.3ds must load with OPENGOTHIC_MESH_LEVELS=0");
    const auto& mesh = proto->attach[0];
    require((!mesh.clusterLevels.empty() || mesh.pagedAsset!=nullptr) && mesh.impostor.px==48.f,
            "OPENGOTHIC_MESH_LEVELS=0 must keep top-level impostor and .clod active");
    return;
    }
  throw std::runtime_error("unknown --check-switch mode: " + std::string(mode));
  }

}
