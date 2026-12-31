#include "mesh_impostor_test_common.h"

#include "camera.h"
#include "gameservices.h"
#include "platform_services.h"
#include "resources.h"
#include "settings.h"
#include "graphics/clusterpagepool.h"
#include "graphics/displacement.h"
#include "graphics/material.h"
#include "graphics/mesh/protomesh.h"
#include "graphics/mesh/submesh/staticmesh.h"
#include "graphics/meshobjects.h"
#include "graphics/renderer.h"
#include "graphics/shaders.h"
#include "graphics/visbuffer.h"
#include "graphics/visualobjects.h"
#include "graphics/worldview.h"

#include <Tempest/Attachment>
#include <Tempest/CommandBuffer>
#include <Tempest/Device>
#include <Tempest/Fence>
#include <Tempest/Matrix4x4>
#include <Tempest/Pixmap>
#include <Tempest/Vec>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <optional>
#include <sstream>
#include <tuple>
#include <utility>

#include <unistd.h>

namespace mesh_impostor_test {

void runGpuAtestTests(GpuTestContext& ctx) {
  auto& device   = ctx.device;
  auto& services = ctx.services;
  auto& view     = ctx.view;
  auto& camera   = ctx.camera;
  auto& renderer = ctx.renderer;
  auto& frame    = ctx.frame;
  auto& step     = ctx.step;

    // Phase 5.4 contract: hierarchical tile-based material binning for VisBuffer resolve (LIGHT / RELIEF / LANDSCAPE / EMPTY).
    // Exercises pure-LIGHT (reliefCount==0), pure-RELIEF (lightCount==0), and mixed LIGHT+RELIEF scenes
    // (including Metal drawIndirect with instanceCount==0 and 2x2 SpecularAA quad boundary invariance).
    {
      auto renderBinnedPair = [&](bool withLight, bool withRelief, float swPx) -> std::pair<double, int> {
        const uint64_t ticksBase = services.game.ticks;
        auto captureOne = [&](bool binningOn) -> Tempest::Pixmap {
          VisBuffer::setEnabledOverride(true);
          VisBuffer::setTileBinningOverride(binningOn);
          VisBuffer::setSwThresholdOverride(swPx);
          Displacement::setEnabled(withRelief);

          WorldView bView(std::pair{Tempest::Vec3{-1000, -200, -1000}, Tempest::Vec3{1000, 600, 1000}}, "TILE_BIN.ZEN");
          MeshObjects::Mesh lightObj, reliefObj;
          if(withLight) {
            lightObj = bView.addStaticView("OWN_PROP.3DS");
            Tempest::Matrix4x4 mL = Tempest::Matrix4x4::mkIdentity();
            mL.translate(withRelief ? -95.f : 0.f, 20.f, 0.f);
            lightObj.setObjMatrix(mL);
            }
          if(withRelief) {
            reliefObj = bView.addStaticView("OWN_DISP_BLOCK.3DS");
            Tempest::Matrix4x4 mH = Tempest::Matrix4x4::mkIdentity();
            mH.translate(withLight ? 95.f : 0.f, 0.f, 0.f);
            reliefObj.setObjMatrix(mH);
            }

          services.game.view = &bView;
          camera.setPosition({0.f, 110.f, 360.f});
          camera.setAngles({0.f, -90.f});
          renderer.onWorldChanged();
          renderer.resetTemporal();
          services.game.ticks = ticksBase;
          for(int i = 0; i < 6; ++i) {
            const auto fId = uint8_t((step++) % Resources::MaxFramesInFlight);
            Resources::resetRecycled(fId);
            Resources::updateTextures(nullptr);
            services.game.ticks += 16u;
            Tempest::CommandBuffer cmd;
            {
              auto enc = cmd.startEncoding(device);
              renderer.draw(frame, enc, fId, bView, camera);
            }
            device.submit(cmd).wait();
            }
          auto pix = device.readPixels(frame);
          if(pix.format() != Tempest::TextureFormat::RGBA8)
            pix = Tempest::Pixmap(pix, Tempest::TextureFormat::RGBA8);
          device.waitIdle();
          return pix;
          };

        const auto binned   = captureOne(true);
        const auto unbinned = captureOne(false);
        int maxDiff = 0;
        const double mae = imageMae(binned, unbinned, 0, 0, 256, 256, maxDiff);
        return {mae, maxDiff};
        };

      const auto [lightMae, lightMax] = renderBinnedPair(true,  false, 0.f);
      const auto [reliefMae, reliefMax] = renderBinnedPair(false, true,  0.f);
      const auto [mixedMae, mixedMax] = renderBinnedPair(true,  true,  64.f);

      VisBuffer::setTileBinningOverride(std::nullopt);
      VisBuffer::setSwThresholdOverride(std::nullopt);
      VisBuffer::setEnabledOverride(std::nullopt);
      Displacement::setEnabled(false);
      services.game.view = &view;
      camera.setAngles({0.f, -90.f});
      renderer.onWorldChanged();

      std::cout << "GPU VisBuffer tile binning parity: pureLightMae=" << lightMae << " (max=" << lightMax
                << ") pureReliefMae=" << reliefMae << " (max=" << reliefMax
                << ") mixedSwMae=" << mixedMae << " (max=" << mixedMax << ")\n";
      require(lightMae <= 0.05 && reliefMae <= 0.05 && mixedMae <= 0.05,
              "8x8 tile-binned vis_resolve must match fullscreen resolve within 0.05/255 MAE across pure-LIGHT, pure-RELIEF, and mixed HW+SW scenes");
    }

    // Phase 5.3 contract: AlphaTest + BK_HASHED_ALPHA in VisBuffer (1-sided + 2-sided, opaque SW behind AT,
    // Hi-Z non-occlusion through alpha holes) + .clod v4 rigged AlphaTest tree <-> Impostor D6.6 handoff.
    {
      auto renderAtestScene = [&](const char* atMesh, bool atVisOn, float swPx,
                                  Tempest::Vec3 camPos, float yawDeg, float propZ, bool withBg = true) -> Tempest::Pixmap {
        VisBuffer::setEnabledOverride(true);
        VisBuffer::setAlphaTestVisBufferOverride(atVisOn);
        VisBuffer::setSwThresholdOverride(swPx);
        Displacement::setEnabled(false);

        WorldView aView(std::pair{Tempest::Vec3{-1000, -200, -1000}, Tempest::Vec3{1000, 600, 1000}}, "ATEST_VIS.ZEN");
        MeshObjects::Mesh bg;
        if(withBg) {
          bg = aView.addStaticView("OWN_PROP.3DS");
          Tempest::Matrix4x4 mBg = Tempest::Matrix4x4::mkIdentity();
          mBg.translate(0.f, 0.f, propZ);
          bg.setObjMatrix(mBg);
          }
        auto card = aView.addStaticView(atMesh);
        card.setObjMatrix(Tempest::Matrix4x4::mkIdentity());

        services.game.view = &aView;
        camera.setPosition(camPos);
        camera.setAngles({0.f, yawDeg});
        renderer.onWorldChanged();
        renderer.resetTemporal();
        const uint64_t ticksBase = 5000u;
        for(int i = 0; i < 6; ++i) {
          const auto fId = uint8_t((step++) % Resources::MaxFramesInFlight);
          Resources::resetRecycled(fId);
          Resources::updateTextures(nullptr);
          services.game.ticks = ticksBase + uint64_t(i) * 16u;
          Tempest::CommandBuffer cmd;
          {
            auto enc = cmd.startEncoding(device);
            renderer.draw(frame, enc, fId, aView, camera);
          }
          device.submit(cmd).wait();
          }
        auto pix = device.readPixels(frame);
        if(pix.format() != Tempest::TextureFormat::RGBA8)
          pix = Tempest::Pixmap(pix, Tempest::TextureFormat::RGBA8);
        device.waitIdle();
        return pix;
        };

      // Warm up paged assets so both ON and OFF evaluate the identical resident cut.
      (void)renderAtestScene("OWN_ATEST_1S.3DS", true, 0.f, {0.f, 100.f, 380.f}, -90.f, -80.f);
      (void)renderAtestScene("OWN_ATEST_2S.3DS", true, 0.f, {0.f, 100.f, 380.f}, -90.f, -80.f);
      ::usleep(40000);

      const auto at1HwOn  = renderAtestScene("OWN_ATEST_1S.3DS", true,  0.f,  {0.f, 100.f,  380.f}, -90.f, -80.f);
      const auto at1HwOff = renderAtestScene("OWN_ATEST_1S.3DS", false, 0.f,  {0.f, 100.f,  380.f}, -90.f, -80.f);
      const auto at1SwOn  = renderAtestScene("OWN_ATEST_1S.3DS", true,  64.f, {0.f, 100.f,  380.f}, -90.f, -80.f);
      const auto at1SwOff = renderAtestScene("OWN_ATEST_1S.3DS", false, 64.f, {0.f, 100.f,  380.f}, -90.f, -80.f);
      const auto at1NoBg  = renderAtestScene("OWN_ATEST_1S.3DS", true,  64.f, {0.f, 100.f,  380.f}, -90.f, -80.f, false);
      const auto at2FrOn  = renderAtestScene("OWN_ATEST_2S.3DS", true,  64.f, {0.f, 100.f,  380.f}, -90.f, -80.f);
      const auto at2FrOff = renderAtestScene("OWN_ATEST_2S.3DS", false, 64.f, {0.f, 100.f,  380.f}, -90.f, -80.f);
      const auto at2BkOn  = renderAtestScene("OWN_ATEST_2S.3DS", true,  64.f, {0.f, 100.f, -380.f},  90.f,  80.f);
      const auto at2BkOff = renderAtestScene("OWN_ATEST_2S.3DS", false, 64.f, {0.f, 100.f, -380.f},  90.f,  80.f);

      int max1Hw = 0, max1Sw = 0, max2Fr = 0, max2Bk = 0, maxHoleSig = 0;
      const double mae1Hw   = imageMae(at1HwOn, at1HwOff, 0, 0, 256, 256, max1Hw);
      const double mae1Sw   = imageMae(at1SwOn, at1SwOff, 0, 0, 256, 256, max1Sw);
      const double mae2Fr   = imageMae(at2FrOn, at2FrOff, 0, 0, 256, 256, max2Fr);
      const double mae2Bk   = imageMae(at2BkOn, at2BkOff, 0, 0, 256, 256, max2Bk);
      const double holeSig  = imageMae(at1SwOn, at1NoBg,  64, 64, 192, 192, maxHoleSig);

      int greenCardPix = 0;
      const auto* atPx = reinterpret_cast<const uint8_t*>(at1SwOn.data());
      for(int y = 64; y < 192; ++y) {
        for(int x = 64; x < 192; ++x) {
          const uint8_t* p = atPx + (size_t(y) * 256u + size_t(x)) * 4u;
          if(int(p[1]) > int(p[0]) + 25 && int(p[1]) > int(p[2]) + 25)
            ++greenCardPix;
          }
        }
      std::cout << "GPU AlphaTest VisBuffer parity: 1sHwMae=" << mae1Hw << " (max=" << max1Hw
                << ") 1sSwMae=" << mae1Sw << " (max=" << max1Sw
                << ") 2sFrontSwMae=" << mae2Fr << " (max=" << max2Fr
                << ") 2sBackSwMae=" << mae2Bk << " (max=" << max2Bk
                << ") greenCardPix=" << greenCardPix << " holeBgSignal=" << holeSig << " (max=" << maxHoleSig << ")\n";
      require(greenCardPix > 1500 && holeSig > 3.0,
              "AlphaTest card must draw opaque green strip and expose opaque SW wood block through alpha-discarded hole");
      require(mae1Hw <= 0.5 && mae1Sw <= 0.5 && mae2Fr <= 0.5 && mae2Bk <= 0.5,
              "AlphaTest VisBuffer (1-sided + 2-sided front/back, HW & SW background) must match legacy GBuffer within 0.5/255 MAE");

      // Part B: .clod v4 rigged AlphaTest tree + top-level D6.6 octahedral impostor handoff.
      const auto* tImpProto = Resources::loadMesh("own_tree_atest_imp.3ds");
      require(tImpProto != nullptr && !tImpProto->attach.empty(), "own_tree_atest_imp.3ds must load");
      const auto& tImpMesh = tImpProto->attach[0];
      require(tImpMesh.pagedAsset != nullptr && tImpMesh.pagedAsset->hasTreeRig &&
              tImpMesh.impostor.px == 48.f && !tImpMesh.sub.empty() &&
              tImpMesh.sub[0].material.alpha == Material::AlphaTest,
              ".clod v4 AlphaTest rigged tree must load with top-level impostor px=48");

      VisBuffer::setAlphaTestVisBufferOverride(true);
      VisBuffer::setSwThresholdOverride(0.f);
      WorldView tImpView(std::pair{Tempest::Vec3{-1000, -100, -1000}, Tempest::Vec3{1000, 500, 1000}}, "TREE_IMP.ZEN");
      auto tImpItem = tImpView.addStaticView("OWN_TREE_ATEST_IMP.3DS");
      tImpItem.setObjMatrix(Tempest::Matrix4x4::mkIdentity());
      services.game.view = &tImpView;

      auto drawTreeImp = [&](VisualObjects::BenchImpostors mode, Tempest::Vec3 camPos) {
        VisualObjects::benchImpostors = mode;
        camera.setPosition(camPos);
        camera.setAngles({0.f, -90.f});
        renderer.onWorldChanged();
        renderer.resetTemporal();
        const uint64_t impTicksBase = 9000u;
        for(int i = 0; i < 6; ++i) {
          const auto fId = uint8_t((step++) % Resources::MaxFramesInFlight);
          Resources::resetRecycled(fId);
          Resources::updateTextures(nullptr);
          services.game.ticks = impTicksBase + uint64_t(i) * 16u;
          Tempest::CommandBuffer cmd;
          {
            auto enc = cmd.startEncoding(device);
            renderer.draw(frame, enc, fId, tImpView, camera);
          }
          device.submit(cmd).wait();
          }
        auto pix = device.readPixels(frame);
        if(pix.format() != Tempest::TextureFormat::RGBA8)
          pix = Tempest::Pixmap(pix, Tempest::TextureFormat::RGBA8);
        return pix;
        };

      (void)drawTreeImp(VisualObjects::BenchImpostors::Off, {0.f, 100.f, 400.f});
      ::usleep(40000);
      const auto t3d    = drawTreeImp(VisualObjects::BenchImpostors::Off,   {0.f, 100.f, 400.f});
      const auto tForce = drawTreeImp(VisualObjects::BenchImpostors::Force, {0.f, 100.f, 400.f});
      const auto tFar   = drawTreeImp(VisualObjects::BenchImpostors::Auto,  {0.f, 100.f, 1600.f});
      const auto tBack  = drawTreeImp(VisualObjects::BenchImpostors::Auto,  {0.f, 100.f, 400.f});
      // Compare 3D near vs forced impostor (impostor atlas is uniform solid green without the alpha hole!).
      int maxImpDiff = 0;
      const double maeNearVsForce = imageMae(t3d, tForce, 64, 64, 192, 192, maxImpDiff);
      const double maeNearVsBack  = imageMae(t3d, tBack,  64, 64, 192, 192, maxImpDiff);
      const int farGreen = greenExcess(tFar, 112, 144);
      std::cout << "GPU .clod v4 AlphaTest tree <-> impostor: nearVsForceMae=" << maeNearVsForce
                << " nearVsBackMae=" << maeNearVsBack << " farGreen=" << farGreen << "\n";
      require(maeNearVsForce > 5.0 && farGreen > 100 && maeNearVsBack <= 1.0,
              ".clod v4 AlphaTest tree must switch to impostor far away and return cleanly to 3D near");

      // The passes over many trees go to the worker pool, over a few they stay on the caller: a grove of 300 trees and
      // the same trees in three groves of 100 must end with the same level and the same sphere on every frame.
      {
        VisualObjects::benchImpostors = VisualObjects::BenchImpostors::Auto;
        constexpr size_t Trees = 300, Part = 100;
        const std::pair<Tempest::Vec3, Tempest::Vec3> box{{-20000, -100, -20000}, {20000, 500, 20000}};
        const auto plant = [&](WorldView& w, std::vector<MeshObjects::Mesh>& items, size_t from, size_t count) {
          for(size_t i=from; i<from+count; ++i) {
            Tempest::Matrix4x4 at = Tempest::Matrix4x4::mkIdentity();
            at.translate(float(i%20)*100.f-1000.f, float(i%7)*10.f, -float(i/20)*60.f);
            at.rotateOY(float(i*37%360));
            const float size = 0.6f+float(i%11)*0.1f;
            at.scale(size, size, size);
            items.push_back(w.addStaticView("OWN_TREE_ATEST_IMP.3DS"));
            items.back().setObjMatrix(at);
            }
          };
        WorldView grove(box, "TREE_GROVE.ZEN");
        std::vector<MeshObjects::Mesh> all;
        plant(grove, all, 0, Trees);
        std::vector<std::unique_ptr<WorldView>> parts;
        std::vector<std::vector<MeshObjects::Mesh>> partItems(Trees/Part);
        for(size_t p=0; p<partItems.size(); ++p) {
          parts.push_back(std::make_unique<WorldView>(box, "TREE_GROVE_PART.ZEN"));
          plant(*parts.back(), partItems[p], p*Part, Part);
          }

        // "stage meshlets canopy x y z r" of every tree: the ids of a view are its own
        const auto states = [](WorldView& w) {
          std::ostringstream out;
          w.writeTreeLevels(out);
          std::vector<std::string> ret;
          std::istringstream in(out.str());
          for(std::string line; std::getline(in, line);) {
            std::istringstream words(line);
            std::string word, state;
            words >> word;
            for(int i=0; i<7 && (words >> word); ++i)
              state += word+" ";
            ret.push_back(std::move(state));
            }
          return ret;
          };
        const auto drawOnce = [&](WorldView& w, uint64_t ticks) {
          services.game.view = &w;
          renderer.onWorldChanged();
          const auto fId = uint8_t((step++) % Resources::MaxFramesInFlight);
          Resources::resetRecycled(fId);
          Resources::updateTextures(nullptr);
          services.game.ticks = ticks;
          Tempest::CommandBuffer cmd;
          {
            auto enc = cmd.startEncoding(device);
            renderer.draw(frame, enc, fId, w, camera);
          }
          device.submit(cmd).wait();
          };

        size_t changes = 0, impostors = 0, solid = 0;
        std::vector<std::string> last;
        for(int i=0; i<24; ++i) {
          // away and back, two frames at each place; one tree grows and one moves on the way
          const float away = float(i<12 ? i/2 : (23-i)/2)*200.f;
          camera.setPosition({float(i/2)*40.f, 100.f, 300.f+away});
          if(i==8 || i==15) {
            Tempest::Matrix4x4 at = Tempest::Matrix4x4::mkIdentity();
            at.translate(float(i)*20.f, 0.f, i==8 ? 0.f : -600.f);
            at.scale(i==8 ? 2.f : 1.f, i==8 ? 2.f : 1.f, i==8 ? 2.f : 1.f);
            all[142].setObjMatrix(at);
            partItems[1][42].setObjMatrix(at);
            }
          const uint64_t ticks = 12000u+uint64_t(i)*16u;
          drawOnce(grove, ticks);
          std::vector<std::string> split;
          for(auto& w:parts) {
            drawOnce(*w, ticks);
            const auto part = states(*w);
            split.insert(split.end(), part.begin(), part.end());
            }
          const auto whole = states(grove);
          require(whole.size()>=Trees && whole==split, "a large grove must select what its parts do, frame "+std::to_string(i));
          changes += !last.empty() && whole!=last;
          for(const auto& t:whole)
            ++(t.starts_with("0 ") ? solid : impostors);
          last = whole;
          }
        require(changes>=8 && solid>300 && impostors>300, "the camera must change the levels of the grove");
        std::cout << "GPU grove: frames that changed=" << changes << " near=" << solid << " far=" << impostors << "\n";
        device.waitIdle();
        }

      VisualObjects::benchImpostors = VisualObjects::BenchImpostors::Auto;
      VisBuffer::setAlphaTestVisBufferOverride(std::nullopt);
      VisBuffer::setSwThresholdOverride(std::nullopt);
      VisBuffer::setEnabledOverride(std::nullopt);
      services.game.view = &view;
      camera.setAngles({0.f, -90.f});
      renderer.onWorldChanged();
      device.waitIdle();
    }

    // Phase 6.1 contract:
    //   6.1a: Pre-texture occluder reject parity (earlyReject=1 vs 0) with opaque occluder in front + bg through alpha-0 hole.
    //   6.1b: SW Compute AlphaTest parity (vis_sw_raster_at* vs HW-AT and legacy GBuffer) + visPayloadCapacity >= 1048576.
    //   6.1c: VIS_RESOLVE_FOLIAGE 4th tile bin parity (foliageBin=1 vs unbinned and vs 3-bin fallback).
    {
      // 6.1a + 6.1b: AlphaTest early reject & SW Compute AlphaTest.
      auto renderStage61At = [&](const char* atMesh, bool atVisOn, bool earlyRejectOn, bool atSwOn,
                                 float swPx, float atSwPx, bool withFrontOcc,
                                 Tempest::Vec3 camPos, float yawDeg, float bgZ, float occZ) -> Tempest::Pixmap {
        VisBuffer::setEnabledOverride(true);
        VisBuffer::setAlphaTestVisBufferOverride(atVisOn);
        VisBuffer::setAlphaTestEarlyRejectOverride(earlyRejectOn);
        VisBuffer::setAlphaTestSwOverride(atSwOn);
        VisBuffer::setAlphaTestSwThresholdOverride(atSwPx);
        VisBuffer::setSwThresholdOverride(swPx);
        Displacement::setEnabled(false);
        VisualObjects::benchImpostors = VisualObjects::BenchImpostors::Off;

        WorldView sView(std::pair{Tempest::Vec3{-1000, -200, -1000}, Tempest::Vec3{1000, 600, 1000}}, "ATEST_61.ZEN");
        auto bg = sView.addStaticView("OWN_PROP.3DS");
        Tempest::Matrix4x4 mBg = Tempest::Matrix4x4::mkIdentity();
        mBg.translate(0.f, 0.f, bgZ);
        bg.setObjMatrix(mBg);

        MeshObjects::Mesh occ;
        if(withFrontOcc) {
          occ = sView.addStaticView("OWN_PROP.3DS");
          Tempest::Matrix4x4 mOcc = Tempest::Matrix4x4::mkIdentity();
          mOcc.translate(-40.f, -50.f, occZ);
          occ.setObjMatrix(mOcc);
          }

        auto card = sView.addStaticView(atMesh);
        card.setObjMatrix(Tempest::Matrix4x4::mkIdentity());

        services.game.view = &sView;
        camera.setPosition(camPos);
        camera.setAngles({0.f, yawDeg});
        renderer.onWorldChanged();
        renderer.resetTemporal();
        const uint64_t ticksBase = 5000u;
        for(int i = 0; i < 6; ++i) {
          const auto fId = uint8_t((step++) % Resources::MaxFramesInFlight);
          Resources::resetRecycled(fId);
          Resources::updateTextures(nullptr);
          services.game.ticks = ticksBase + uint64_t(i) * 16u;
          Tempest::CommandBuffer cmd;
          {
            auto enc = cmd.startEncoding(device);
            renderer.draw(frame, enc, fId, sView, camera);
          }
          device.submit(cmd).wait();
          }
        auto pix = device.readPixels(frame);
        if(pix.format() != Tempest::TextureFormat::RGBA8)
          pix = Tempest::Pixmap(pix, Tempest::TextureFormat::RGBA8);
        device.waitIdle();
        return pix;
        };

      // Warm up paged assets so all comparisons evaluate the identical resident cut.
      (void)renderStage61At("OWN_ATEST_1S.3DS", true, true, true, 64.f, 64.f, true, {0.f, 100.f,  420.f}, -90.f, -80.f, 60.f);
      (void)renderStage61At("OWN_ATEST_2S.3DS", true, true, true, 64.f, 64.f, true, {0.f, 100.f,  420.f}, -90.f, -80.f, 60.f);
      (void)renderStage61At("OWN_TREE_ATEST_IMP.3DS", true, true, true, 64.f, 64.f, false, {0.f, 100.f, 420.f}, -90.f, -80.f, 60.f);
      ::usleep(40000);

      // 6.1a: Pre-texture occluder reject parity (earlyReject=true vs false) under both swPx=0 and swPx=64.
      // GI traces other rays every frame, so even two runs with the same settings differ by 1/255: the raster paths are
      // compared without it.
      const bool giActive =
        (::Settings::options().doGi == GiMethod::Probes && Shaders::isGi1Supported()) ||
        (::Settings::options().doGi == GiMethod::IrrC   && Shaders::isGi2Supported());
      if(giActive)
        GameServices::inst().toggleGi();
      const auto er1HwOn  = renderStage61At("OWN_ATEST_1S.3DS", true, true,  false,  0.f, 0.f, true, {0.f, 100.f, 420.f}, -90.f, -80.f, 60.f);
      const auto er1HwOff = renderStage61At("OWN_ATEST_1S.3DS", true, false, false,  0.f, 0.f, true, {0.f, 100.f, 420.f}, -90.f, -80.f, 60.f);
      const auto er1SwOn  = renderStage61At("OWN_ATEST_1S.3DS", true, true,  false, 64.f, 0.f, true, {0.f, 100.f, 420.f}, -90.f, -80.f, 60.f);
      const auto er1SwOff = renderStage61At("OWN_ATEST_1S.3DS", true, false, false, 64.f, 0.f, true, {0.f, 100.f, 420.f}, -90.f, -80.f, 60.f);
      const auto er2HwOn  = renderStage61At("OWN_ATEST_2S.3DS", true, true,  false,  0.f, 0.f, true, {0.f, 100.f, 420.f}, -90.f, -80.f, 60.f);
      const auto er2HwOff = renderStage61At("OWN_ATEST_2S.3DS", true, false, false,  0.f, 0.f, true, {0.f, 100.f, 420.f}, -90.f, -80.f, 60.f);
      const auto er2SwOn  = renderStage61At("OWN_ATEST_2S.3DS", true, true,  false, 64.f, 0.f, true, {0.f, 100.f, 420.f}, -90.f, -80.f, 60.f);
      const auto er2SwOff = renderStage61At("OWN_ATEST_2S.3DS", true, false, false, 64.f, 0.f, true, {0.f, 100.f, 420.f}, -90.f, -80.f, 60.f);
      if(giActive)
        GameServices::inst().toggleGi();

      int maxEr1Hw = 0, maxEr1Sw = 0, maxEr2Hw = 0, maxEr2Sw = 0;
      const double maeEr1Hw = imageMae(er1HwOn, er1HwOff, 0, 0, 256, 256, maxEr1Hw);
      const double maeEr1Sw = imageMae(er1SwOn, er1SwOff, 0, 0, 256, 256, maxEr1Sw);
      const double maeEr2Hw = imageMae(er2HwOn, er2HwOff, 0, 0, 256, 256, maxEr2Hw);
      const double maeEr2Sw = imageMae(er2SwOn, er2SwOff, 0, 0, 256, 256, maxEr2Sw);

      std::cout << "GPU Stage 6.1a early-reject parity: 1sHwMae=" << maeEr1Hw << " (max=" << maxEr1Hw
                << ") 1sSwMae=" << maeEr1Sw << " (max=" << maxEr1Sw
                << ") 2sHwMae=" << maeEr2Hw << " (max=" << maxEr2Hw
                << ") 2sSwMae=" << maeEr2Sw << " (max=" << maxEr2Sw << ")\n";
      require(maeEr1Hw <= 0.01 && maxEr1Hw == 0 &&
              maeEr1Sw <= 0.01 && maxEr1Sw == 0 &&
              maeEr2Hw <= 0.01 && maxEr2Hw == 0 &&
              maeEr2Sw <= 0.01 && maxEr2Sw == 0,
              "Stage 6.1a earlyReject=1 must match earlyReject=0 bit-for-bit across 1S/2S and HW/SW occluders");

      // 6.1b: SW Compute AlphaTest parity vs HW-AT and legacy GBuffer, plus visPayloadCapacity >= 1048576.
      if(ClusterPagePool::poolBudgetMb() >= 256u) {
        require(ClusterPagePool::inst().visPayloadCapacity() >= 1048576u,
                "Stage 6.1a ClusterPagePool::visPayloadCapacity must be >= 1048576 when poolBudgetMb >= 256");
        }

      const auto sw1AtSw  = renderStage61At("OWN_ATEST_1S.3DS", true,  true, true,  64.f, 64.f, true,  {0.f, 100.f,  420.f}, -90.f, -80.f,  60.f);
      const auto sw1AtHw  = renderStage61At("OWN_ATEST_1S.3DS", true,  true, false, 64.f, 64.f, true,  {0.f, 100.f,  420.f}, -90.f, -80.f,  60.f);
      const auto sw1Leg   = renderStage61At("OWN_ATEST_1S.3DS", false, true, false, 64.f, 64.f, true,  {0.f, 100.f,  420.f}, -90.f, -80.f,  60.f);

      const auto sw2FrSw  = renderStage61At("OWN_ATEST_2S.3DS", true,  true, true,  64.f, 64.f, false, {0.f, 100.f,  420.f}, -90.f, -80.f,  60.f);
      const auto sw2FrHw  = renderStage61At("OWN_ATEST_2S.3DS", true,  true, false, 64.f, 64.f, false, {0.f, 100.f,  420.f}, -90.f, -80.f,  60.f);
      const auto sw2FrLeg = renderStage61At("OWN_ATEST_2S.3DS", false, true, false, 64.f, 64.f, false, {0.f, 100.f,  420.f}, -90.f, -80.f,  60.f);

      const auto sw2BkSw  = renderStage61At("OWN_ATEST_2S.3DS", true,  true, true,  64.f, 64.f, false, {0.f, 100.f, -420.f},  90.f,  80.f, -60.f);
      const auto sw2BkHw  = renderStage61At("OWN_ATEST_2S.3DS", true,  true, false, 64.f, 64.f, false, {0.f, 100.f, -420.f},  90.f,  80.f, -60.f);
      const auto sw2BkLeg = renderStage61At("OWN_ATEST_2S.3DS", false, true, false, 64.f, 64.f, false, {0.f, 100.f, -420.f},  90.f,  80.f, -60.f);

      const auto swTrSw   = renderStage61At("OWN_TREE_ATEST_IMP.3DS", true,  true, true,  64.f, 64.f, false, {0.f, 100.f, 420.f}, -90.f, -80.f, 60.f);
      const auto swTrHw   = renderStage61At("OWN_TREE_ATEST_IMP.3DS", true,  true, false, 64.f, 64.f, false, {0.f, 100.f, 420.f}, -90.f, -80.f, 60.f);
      const auto swTrLeg  = renderStage61At("OWN_TREE_ATEST_IMP.3DS", false, true, false, 64.f, 64.f, false, {0.f, 100.f, 420.f}, -90.f, -80.f, 60.f);

      int maxSw1Hw = 0, maxSw1Leg = 0, maxSw2FrHw = 0, maxSw2FrLeg = 0, maxSw2BkHw = 0, maxSw2BkLeg = 0, maxSwTrHw = 0, maxSwTrLeg = 0;
      const double maeSw1Hw    = imageMae(sw1AtSw, sw1AtHw,  0, 0, 256, 256, maxSw1Hw);
      const double maeSw1Leg   = imageMae(sw1AtSw, sw1Leg,   0, 0, 256, 256, maxSw1Leg);
      const double maeSw2FrHw  = imageMae(sw2FrSw, sw2FrHw,  0, 0, 256, 256, maxSw2FrHw);
      const double maeSw2FrLeg = imageMae(sw2FrSw, sw2FrLeg, 0, 0, 256, 256, maxSw2FrLeg);
      const double maeSw2BkHw  = imageMae(sw2BkSw, sw2BkHw,  0, 0, 256, 256, maxSw2BkHw);
      const double maeSw2BkLeg = imageMae(sw2BkSw, sw2BkLeg, 0, 0, 256, 256, maxSw2BkLeg);
      const double maeSwTrHw   = imageMae(swTrSw,  swTrHw,   0, 0, 256, 256, maxSwTrHw);
      const double maeSwTrLeg  = imageMae(swTrSw,  swTrLeg,  0, 0, 256, 256, maxSwTrLeg);

      const int sw1Green = greenExcess(sw1AtSw, 64, 192);
      const int sw1Wood  = woodPixCount(sw1AtSw, 64, 192);
      const int swTrGreen = greenExcess(swTrSw, 64, 192);
      require(sw1Green > 400 && sw1Wood > 1500 && swTrGreen > 500,
              "Stage 6.1a/6.1b scene must visibly render green AlphaTest strips, brown wood occluder/bg, and rigged AT tree");

      std::cout << "GPU Stage 6.1b SW-AlphaTest parity (cap=" << ClusterPagePool::inst().visPayloadCapacity()
                << ", green=" << sw1Green << ", wood=" << sw1Wood << ", treeGreen=" << swTrGreen
                << "): 1sVsHw=" << maeSw1Hw << " (max=" << maxSw1Hw << ") 1sVsLeg=" << maeSw1Leg << " (max=" << maxSw1Leg
                << ") 2sFrVsHw=" << maeSw2FrHw << " (max=" << maxSw2FrHw << ") 2sFrVsLeg=" << maeSw2FrLeg << " (max=" << maxSw2FrLeg
                << ") 2sBkVsHw=" << maeSw2BkHw << " (max=" << maxSw2BkHw << ") 2sBkVsLeg=" << maeSw2BkLeg << " (max=" << maxSw2BkLeg
                << ") treeVsHw=" << maeSwTrHw << " (max=" << maxSwTrHw << ") treeVsLeg=" << maeSwTrLeg << " (max=" << maxSwTrLeg << ")\n";
      require(maeSw1Hw <= 0.5 && maeSw1Leg <= 0.5 &&
              maeSw2FrHw <= 0.5 && maeSw2FrLeg <= 0.5 &&
              maeSw2BkHw <= 0.5 && maeSw2BkLeg <= 0.5 &&
              maeSwTrHw <= 0.5 && maeSwTrLeg <= 0.5,
              "Stage 6.1b SW Compute AlphaTest must match both HW-AT and legacy GBuffer within 0.5/255 MAE");

      // 6.1c + Stage 2B: VIS_RESOLVE_FOLIAGE (Bin 3) + VIS_RESOLVE_SURFACE (Bin 4) 5-bin parity & fallback
      // (mixed LIGHT + SURFACE + FOLIAGE + HEAVY, including overlapping SURFACE+FOLIAGE tiles under swPx=0 and swPx=64).
      auto renderFoliageBinCase = [&](const char* foliageMesh, float swPx) {
        auto captureMixed = [&](bool binningOn, bool foliageBinOn, bool surfaceBinOn) -> Tempest::Pixmap {
          VisBuffer::setEnabledOverride(true);
          VisBuffer::setAlphaTestVisBufferOverride(true);
          VisBuffer::setAlphaTestEarlyRejectOverride(true);
          VisBuffer::setAlphaTestSwOverride(true);
          VisBuffer::setAlphaTestSwThresholdOverride(swPx);
          VisBuffer::setSwThresholdOverride(swPx);
          VisBuffer::setTileBinningOverride(binningOn);
          VisBuffer::setFoliageBinOverride(foliageBinOn);
          VisBuffer::setSurfaceBinOverride(surfaceBinOn);
          Displacement::setEnabled(true);
          VisualObjects::benchImpostors = VisualObjects::BenchImpostors::Off;

          WorldView mView(std::pair{Tempest::Vec3{-1000, -200, -1000}, Tempest::Vec3{1000, 600, 1000}}, "FOL_BIN_61.ZEN");
          auto lightObj = mView.addStaticView("OWN_PROP.3DS");
          Tempest::Matrix4x4 mL = Tempest::Matrix4x4::mkIdentity();
          mL.translate(-95.f, 20.f, 0.f);
          lightObj.setObjMatrix(mL);

          auto surfObj = mView.addStaticView("OWN_WIN_PROP.3DS");
          Tempest::Matrix4x4 mS = Tempest::Matrix4x4::mkIdentity();
          mS.translate(-15.f, 15.f, -35.f);
          surfObj.setObjMatrix(mS);

          auto heavyObj = mView.addStaticView("OWN_DISP_BLOCK.3DS");
          Tempest::Matrix4x4 mH = Tempest::Matrix4x4::mkIdentity();
          mH.translate(95.f, 0.f, 0.f);
          heavyObj.setObjMatrix(mH);

          auto folObj = mView.addStaticView(foliageMesh);
          Tempest::Matrix4x4 mF = Tempest::Matrix4x4::mkIdentity();
          mF.translate(0.f, 10.f, 20.f);
          folObj.setObjMatrix(mF);

          services.game.view = &mView;
          camera.setPosition({0.f, 110.f, 380.f});
          camera.setAngles({0.f, -90.f});
          renderer.onWorldChanged();
          renderer.resetTemporal();
          const uint64_t ticksBase = 7000u;
          for(int i = 0; i < 6; ++i) {
            const auto fId = uint8_t((step++) % Resources::MaxFramesInFlight);
            Resources::resetRecycled(fId);
            Resources::updateTextures(nullptr);
            services.game.ticks = ticksBase + uint64_t(i) * 16u;
            Tempest::CommandBuffer cmd;
            {
              auto enc = cmd.startEncoding(device);
              renderer.draw(frame, enc, fId, mView, camera);
            }
            device.submit(cmd).wait();
            }
          auto pix = device.readPixels(frame);
          if(pix.format() != Tempest::TextureFormat::RGBA8)
            pix = Tempest::Pixmap(pix, Tempest::TextureFormat::RGBA8);
          device.waitIdle();
          return pix;
          };

        // Warm up once so all captures use identical resident LOD pages.
        (void)captureMixed(true, true, true);
        ::usleep(30000);
        const auto bin5     = captureMixed(true,  true,  true);
        const auto bin4     = captureMixed(true,  true,  false);
        const auto bin3     = captureMixed(true,  false, false);
        const auto unbinned = captureMixed(false, true,  true);

        int maxVsUnb = 0, maxVs4 = 0, maxVs3 = 0;
        const double maeVsUnb = imageMae(bin5, unbinned, 0, 0, 256, 256, maxVsUnb);
        const double maeVs4   = imageMae(bin5, bin4,     0, 0, 256, 256, maxVs4);
        const double maeVs3   = imageMae(bin5, bin3,     0, 0, 256, 256, maxVs3);
        const int folGreen = greenExcess(bin5, 0, 256);
        const int folWarm  = woodPixCount(bin5, 0, 256);
        require(folGreen > 400 && folWarm > 2000,
                "Stage 6.1c/2B mixed scene must visibly render both green foliage and warm LIGHT/SURFACE/HEAVY geometry");
        return std::tuple{maeVsUnb, maxVsUnb, std::max(maeVs4, maeVs3), std::max(maxVs4, maxVs3)};
        };

      const auto [rigHwUnbMae, rigHwUnbMax, rigHw3Mae, rigHw3Max] = renderFoliageBinCase("OWN_TREE_RIG.3DS", 0.f);
      const auto [rigSwUnbMae, rigSwUnbMax, rigSw3Mae, rigSw3Max] = renderFoliageBinCase("OWN_TREE_RIG.3DS", 64.f);
      const auto [atHwUnbMae,  atHwUnbMax,  atHw3Mae,  atHw3Max]  = renderFoliageBinCase("OWN_TREE_ATEST_IMP.3DS", 0.f);
      const auto [atSwUnbMae,  atSwUnbMax,  atSw3Mae,  atSw3Max]  = renderFoliageBinCase("OWN_TREE_ATEST_IMP.3DS", 64.f);

      std::cout << "GPU Stage 6.1c VIS_RESOLVE_FOLIAGE parity: "
                << "rigHw(unb=" << rigHwUnbMae << "/" << rigHwUnbMax << ",3bin=" << rigHw3Mae << "/" << rigHw3Max << ") "
                << "rigSw(unb=" << rigSwUnbMae << "/" << rigSwUnbMax << ",3bin=" << rigSw3Mae << "/" << rigSw3Max << ") "
                << "atImpHw(unb=" << atHwUnbMae << "/" << atHwUnbMax << ",3bin=" << atHw3Mae << "/" << atHw3Max << ") "
                << "atImpSw(unb=" << atSwUnbMae << "/" << atSwUnbMax << ",3bin=" << atSw3Mae << "/" << atSw3Max << ")\n";
      require(rigHwUnbMae <= 0.05 && rigHwUnbMax <= 1 && rigHw3Mae <= 0.05 && rigHw3Max <= 1 &&
              rigSwUnbMae <= 0.05 && rigSwUnbMax <= 1 && rigSw3Mae <= 0.05 && rigSw3Max <= 1 &&
              atHwUnbMae  <= 0.05 && atHwUnbMax  <= 1 && atHw3Mae  <= 0.05 && atHw3Max  <= 1 &&
              atSwUnbMae  <= 0.05 && atSwUnbMax  <= 1 && atSw3Mae  <= 0.05 && atSw3Max  <= 1,
              "Stage 6.1c VIS_RESOLVE_FOLIAGE 4th bin must match both unbinned and 3-bin fallback within MAE <= 0.05/255 (maxDiff <= 1)");

      // Stage 6.1 adversarial regression checks:
      //   1. Toggle/clamp contracts (Metal <= 64 px cap, 0 when SW or AT-VisBuffer disabled, foliageBin gated by tileBinning).
      VisBuffer::setEnabledOverride(true);
      VisBuffer::setAlphaTestVisBufferOverride(true);
      VisBuffer::setAlphaTestSwOverride(true);
      VisBuffer::setSwThresholdOverride(128.f);
      VisBuffer::setAlphaTestSwThresholdOverride(128.f);
      const float expectedAtCap = VisBuffer::uses64BitAtomics() ? 128.f : 64.f;
      require(VisBuffer::effectiveAlphaTestSwThresholdPx() == expectedAtCap,
              "effectiveAlphaTestSwThresholdPx must clamp >64 px to 64 px on 32-bit Metal");
      VisBuffer::setAlphaTestSwOverride(false);
      require(VisBuffer::effectiveAlphaTestSwThresholdPx() == 0.f,
              "alphaTestSwOverride(false) must zero effectiveAlphaTestSwThresholdPx");
      VisBuffer::setAlphaTestSwOverride(true);
      VisBuffer::setSwThresholdOverride(0.f);
      require(VisBuffer::effectiveAlphaTestSwThresholdPx() == 0.f,
              "swThresholdOverride(0) must zero effectiveAlphaTestSwThresholdPx");
      VisBuffer::setSwThresholdOverride(64.f);
      VisBuffer::setAlphaTestVisBufferOverride(false);
      require(!VisBuffer::alphaTestEarlyRejectEnabled() && VisBuffer::effectiveAlphaTestSwThresholdPx() == 0.f,
              "alphaTestVisBufferOverride(false) must gate both earlyReject and SW AlphaTest");
      VisBuffer::setTileBinningOverride(false);
      require(!VisBuffer::foliageBinEnabled() && !VisBuffer::surfaceBinEnabled(),
              "tileBinningOverride(false) must gate both foliageBinEnabled and surfaceBinEnabled");
      VisBuffer::setTileBinningOverride(true);

      //   2. Multi-mip perspective-foreshortened / oblique AlphaTest SW vs HW parity (front + twoSided back-face).
      (void)renderStage61At("OWN_ATEST_MIP.3DS", true, true, true, 64.f, 64.f, false, {240.f, 100.f,  260.f}, -132.f, -120.f, 60.f);
      ::usleep(30000);
      const auto mipFrSw = renderStage61At("OWN_ATEST_MIP.3DS", true, true, true,  64.f, 64.f, false, {240.f, 100.f,  260.f}, -132.f, -120.f, 60.f);
      const auto mipFrHw = renderStage61At("OWN_ATEST_MIP.3DS", true, true, false, 64.f, 64.f, false, {240.f, 100.f,  260.f}, -132.f, -120.f, 60.f);
      const auto mipBkSw = renderStage61At("OWN_ATEST_MIP.3DS", true, true, true,  64.f, 64.f, false, {240.f, 100.f, -260.f},  132.f,  120.f, -60.f);
      const auto mipBkHw = renderStage61At("OWN_ATEST_MIP.3DS", true, true, false, 64.f, 64.f, false, {240.f, 100.f, -260.f},  132.f,  120.f, -60.f);
      int maxMipFr = 0, maxMipBk = 0;
      const double maeMipFr = imageMae(mipFrSw, mipFrHw, 0, 0, 256, 256, maxMipFr);
      const double maeMipBk = imageMae(mipBkSw, mipBkHw, 0, 0, 256, 256, maxMipBk);
      const int mipFrGreen = greenExcess(mipFrSw, 0, 256);
      const int mipBkGreen = greenExcess(mipBkSw, 0, 256);
      std::cout << "GPU Stage 6.1b oblique multi-mip SW-AlphaTest parity (green=" << mipFrGreen << "/" << mipBkGreen
                << "): frontMae=" << maeMipFr << " (max=" << maxMipFr << ") backMae=" << maeMipBk << " (max=" << maxMipBk << ")\n";
      require(mipFrGreen > 500 && mipBkGreen > 500,
              "oblique multi-mip AlphaTest card must visibly render green texels on front and back views");
      require(maeMipFr <= 0.5 && maeMipBk <= 0.5,
              "oblique multi-mip SW-AlphaTest (front & twoSided back) must match HW-AT within 0.5/255 MAE");

      // Cleanup all Stage 6.1 / 2B overrides cleanly.
      VisualObjects::benchImpostors = VisualObjects::BenchImpostors::Auto;
      Displacement::setEnabled(false);
      VisBuffer::setSurfaceBinOverride(std::nullopt);
      VisBuffer::setFoliageBinOverride(std::nullopt);
      VisBuffer::setTileBinningOverride(std::nullopt);
      VisBuffer::setAlphaTestSwThresholdOverride(std::nullopt);
      VisBuffer::setAlphaTestSwOverride(std::nullopt);
      VisBuffer::setAlphaTestEarlyRejectOverride(std::nullopt);
      VisBuffer::setAlphaTestVisBufferOverride(std::nullopt);
      VisBuffer::setSwThresholdOverride(std::nullopt);
      VisBuffer::setEnabledOverride(std::nullopt);
      services.game.view = &view;
      camera.setAngles({0.f, -90.f});
      renderer.onWorldChanged();
      device.waitIdle();
    }
}

}
