#include "mesh_impostor_test_common.h"

#include "camera.h"
#include "gameservices.h"
#include "platform_services.h"
#include "resources.h"
#include "worldchunkbinary.h"
#include "worldchunksruntime.h"
#include "asset/material.h"
#include "asset/worldtypes.h"
#include "graphics/clusterpagepool.h"
#include "graphics/displacement.h"
#include "graphics/drawcommands.h"
#include "graphics/mesh/clusterlod.h"
#include "graphics/mesh/protomesh.h"
#include "graphics/mesh/submesh/packedmesh.h"
#include "graphics/mesh/submesh/staticmesh.h"
#include "graphics/meshobjects.h"
#include "graphics/renderer.h"
#include "graphics/shaders.h"
#include "graphics/visbuffer.h"
#include "graphics/visualobjects.h"
#include "graphics/vsmcache.h"
#include "graphics/worldview.h"

#include <Tempest/Attachment>
#include <Tempest/CommandBuffer>
#include <Tempest/Device>
#include <Tempest/Fence>
#include <Tempest/Matrix4x4>
#include <Tempest/Pixmap>
#include <Tempest/Vec>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iostream>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include <unistd.h>

namespace mesh_impostor_test {

void runGpuVisBufferTests(GpuTestContext& ctx) {
  const auto& fx       = ctx.fx;
  auto&       device   = ctx.device;
  auto&       services = ctx.services;
  auto&       view     = ctx.view;
  auto&       camera   = ctx.camera;
  auto&       renderer = ctx.renderer;
  auto&       frame    = ctx.frame;
  auto&       step     = ctx.step;

    VisBuffer::setEnabledOverride(false);
    VisBuffer::setSwThresholdOverride(0.f);
    services.game.ticks = ctx.savedTicks;
    renderer.resetTemporal();
    const auto imgVisOff = drawFrames(ctx, VisualObjects::BenchImpostors::Off, {0.f, 100.f, 400.f});
    VisBuffer::setEnabledOverride(true);
    VisBuffer::setSwThresholdOverride(0.f);
    services.game.ticks = ctx.savedTicks;
    renderer.resetTemporal();
    const auto imgVisHw  = drawFrames(ctx, VisualObjects::BenchImpostors::Off, {0.f, 100.f, 400.f});
    VisBuffer::setSwThresholdOverride(64.f);
    services.game.ticks = ctx.savedTicks;
    renderer.resetTemporal();
    const auto imgVisSw  = drawFrames(ctx, VisualObjects::BenchImpostors::Off, {0.f, 100.f, 400.f});
    const auto imgVisImp = drawFrames(ctx, VisualObjects::BenchImpostors::Force, {0.f, 100.f, 400.f});
    VisBuffer::setSwThresholdOverride(std::nullopt);
    VisBuffer::setEnabledOverride(std::nullopt);

    int maxDiffAll = 0, maxDiffObj = 0, maxDiffSw = 0, maxDiffSwObj = 0;
    const double maeAll   = imageMae(imgVisOff, imgVisHw, 0, 0, imgVisOff.w(), imgVisOff.h(), maxDiffAll);
    const double maeObj   = imageMae(imgVisOff, imgVisHw, 80, 80, 176, 176, maxDiffObj);
    const double maeSw    = imageMae(imgVisOff, imgVisSw, 0, 0, imgVisOff.w(), imgVisOff.h(), maxDiffSw);
    const double maeSwObj = imageMae(imgVisOff, imgVisSw, 80, 80, 176, 176, maxDiffSwObj);
    const auto cVisOn = centerRgb(imgVisSw);
    const int gVisImp = greenExcess(imgVisImp, 80, 176);
    std::cout << "GPU VisBuffer parity (" << (VisBuffer::uses64BitAtomics() ? "64bit-ssbo" : "r32u-att+sw32")
              << "): hw maeAll=" << maeAll << " (max=" << maxDiffAll << "), maeObj=" << maeObj
              << " (max=" << maxDiffObj << "); sw64 maeAll=" << maeSw << " (max=" << maxDiffSw
              << "), maeObj=" << maeSwObj << " (max=" << maxDiffSwObj << "), center=("
              << cVisOn[0] << "," << cVisOn[1] << "," << cVisOn[2]
              << "), forceImpGreen=" << gVisImp << "\n";
    require(cVisOn[0] > cVisOn[2] + 15, "VisBuffer=1 SW frame must render the warm brown .clod mesh");
    require(maeAll <= 0.5 && maeObj <= 0.5,
            "VisBuffer=1 HW must match VisBuffer=0 pixel output within 0.5/255 MAE");
    require(maeSw <= 0.5 && maeSwObj <= 0.5,
            "VisBuffer=1 SW (32/64-bit) must match VisBuffer=0 pixel output within 0.5/255 MAE");
    require(gVisImp > 4000, "VisBuffer=1 must still respect shadowOnly impostor override");

    // Step 3.2 GPU contract: Watertight Micro-Tessellation (SW + HW) & vis_resolve on hard-edge 90-deg cube.
    {
      Displacement::setEnabled(true);
      Displacement::setTargetPx(1.75f);
      WorldView dispView(std::pair{Tempest::Vec3{-1000, -100, -1000}, Tempest::Vec3{1000, 500, 1000}}, "DISP.ZEN");
      auto dispItem = dispView.addStaticView("OWN_DISP_BLOCK.3DS");
      Tempest::Matrix4x4 rot = Tempest::Matrix4x4::mkIdentity();
      rot.translate(0.f, 100.f, 0.f);
      rot.rotateOY(35.f);
      rot.rotateOX(14.f);
      rot.translate(0.f, -100.f, 0.f);
      dispItem.setObjMatrix(rot);

      services.game.view = &dispView;
      auto drawDispFrames = [&](Tempest::Vec3 camPos, float yawDeg = -90.f, bool resetWorld = true) {
        camera.setPosition(camPos);
        camera.setAngles({0.f, yawDeg});
        if(resetWorld)
          renderer.onWorldChanged();
        renderer.resetTemporal();
        for(int i = 0; i < 4; ++i) {
          const auto fId = uint8_t((step++) % Resources::MaxFramesInFlight);
          Resources::resetRecycled(fId);
          Resources::updateTextures(nullptr);
          services.game.ticks += 16;
          Tempest::CommandBuffer cmd;
          {
            auto enc = cmd.startEncoding(device);
            renderer.draw(frame, enc, fId, dispView, camera);
          }
          device.submit(cmd).wait();
          }
        auto pix = device.readPixels(frame);
        if(pix.format() != Tempest::TextureFormat::RGBA8)
          pix = Tempest::Pixmap(pix, Tempest::TextureFormat::RGBA8);
        return pix;
        };

      // Sky is blue-dominant (B >= R), warm stone cube is red/orange-dominant (R > B + 8).
      auto isStonePix = [](const Tempest::Pixmap& p, uint32_t x, uint32_t y) {
        const auto* d = reinterpret_cast<const uint8_t*>(p.data());
        const size_t o = (size_t(y) * p.w() + x) * 4u;
        return int(d[o + 0]) > int(d[o + 2]) + 8;
        };
      auto analyzeStone = [&](const Tempest::Pixmap& p, int& stoneCount, int& interiorHoles, double& lumaVar) {
        stoneCount = 0;
        interiorHoles = 0;
        const auto* d = reinterpret_cast<const uint8_t*>(p.data());
        std::vector<int> rowMin(p.h(), int(p.w())), rowMax(p.h(), -1);
        for(uint32_t y = 0; y < p.h(); ++y) {
          for(uint32_t x = 0; x < p.w(); ++x) {
            if(isStonePix(p, x, y)) {
              ++stoneCount;
              rowMin[y] = std::min(rowMin[y], int(x));
              rowMax[y] = std::max(rowMax[y], int(x));
              }
            }
          }
        // Check interior scanlines of the rotated cube (2-pixel inset from silhouette edge) for 0 sky-hole cracks.
        double sumL = 0.0, sumL2 = 0.0;
        int interiorN = 0;
        for(uint32_t y = 4; y + 4 < p.h(); ++y) {
          if(rowMax[y] - rowMin[y] < 16)
            continue;
          for(int x = rowMin[y] + 4; x <= rowMax[y] - 4; ++x) {
            if(!isStonePix(p, uint32_t(x), y)) {
              // Confirm all 4 directions within 6 px have stone (true interior crack, not outer silhouette concavity).
              bool nL = false, nR = false, nU = false, nD = false;
              for(int k = 1; k <= 6; ++k) {
                if(x - k >= 0 && isStonePix(p, uint32_t(x - k), y)) nL = true;
                if(x + k < int(p.w()) && isStonePix(p, uint32_t(x + k), y)) nR = true;
                if(int(y) - k >= 0 && isStonePix(p, uint32_t(x), y - uint32_t(k))) nU = true;
                if(y + uint32_t(k) < p.h() && isStonePix(p, uint32_t(x), y + uint32_t(k))) nD = true;
                }
              if(nL && nR && nU && nD)
                ++interiorHoles;
              } else {
              const size_t o = (size_t(y) * p.w() + uint32_t(x)) * 4u;
              const double l = 0.299 * d[o] + 0.587 * d[o + 1] + 0.114 * d[o + 2];
              sumL += l;
              sumL2 += l * l;
              ++interiorN;
              }
            }
          }
        const double mean = interiorN > 0 ? (sumL / double(interiorN)) : 0.0;
        lumaVar = interiorN > 0 ? std::max(0.0, sumL2 / double(interiorN) - mean * mean) : 0.0;
        };

      VisBuffer::setEnabledOverride(true);
      // 1. Displaced HW first so DrawBuckets::commit() sees Displacement::enabled() == true and sets BK2_DISPLACEMENT.
      Displacement::setEnabled(true);
      Displacement::setMultiPatchEnabled(true);
      VisBuffer::setSwThresholdOverride(0.f);
      services.game.ticks = ctx.savedTicks;
      const auto imgDispHw = drawDispFrames({0.f, 100.f, 360.f});
      services.game.ticks = ctx.savedTicks;
      const auto imgDispHwMidMp4 = drawDispFrames({0.f, 100.f, 650.f});

      // 1b. Phase 5.1 Multi-Patch 4x parity: mp4=1 vs mp4=0 on both 3.6 m (mixed N) and 6.5 m (N <= 4).
      Displacement::setMultiPatchEnabled(false);
      services.game.ticks = ctx.savedTicks;
      const auto imgDispHwSingle = drawDispFrames({0.f, 100.f, 360.f});
      services.game.ticks = ctx.savedTicks;
      const auto imgDispHwMidSingle = drawDispFrames({0.f, 100.f, 650.f});
      Displacement::setMultiPatchEnabled(true);

      // 2. Displaced SW (DISPLACEMENT=1, SW_PX=64 -> 100% vis_disp_sw_raster)
      VisBuffer::setSwThresholdOverride(64.f);
      services.game.ticks = ctx.savedTicks;
      const auto imgDispSw = drawDispFrames({0.f, 100.f, 360.f});

      // 3. Slight camera rotation stability probe (no cracks on yaw change)
      services.game.ticks = ctx.savedTicks;
      const auto imgDispRot = drawDispFrames({0.f, 100.f, 360.f}, -89.f);

      // 4. Distance fade past fade_end_cm (2000 cm > 1600 cm): displaced must match flat baseline
      services.game.ticks = ctx.savedTicks;
      const auto imgDispFar = drawDispFrames({0.f, 100.f, 2000.f});

      // 4b. Phase 3.3 GPU handoff contract: at 360 cm (< 8 m fade_start_cm), POM must be strictly 0
      //     (benchParallax=1 vs benchParallax=0 must be bit-identical -> zero double-relief).
      Renderer::benchParallax = 1;
      services.game.ticks = ctx.savedTicks;
      const auto imgDispNearPomOn = drawDispFrames({0.f, 100.f, 360.f});
      Renderer::benchParallax = 0;
      services.game.ticks = ctx.savedTicks;
      const auto imgDispNearPomOff = drawDispFrames({0.f, 100.f, 360.f});
      Renderer::benchParallax = 1;
      // 4c. Phase 3.3 GPU camera-zoom sweep across 3.6 m -> 22 m (0 interior cracks at every distance).
      int sweepMaxHoles = 0;
      for(float distCm : {600.f, 800.f, 1000.f, 1200.f, 1400.f, 1600.f, 1800.f}) {
        services.game.ticks = ctx.savedTicks;
        const auto sweepImg = drawDispFrames({0.f, 100.f, distCm});
        int sp = 0, sh = 0;
        double sv = 0.0;
        analyzeStone(sweepImg, sp, sh, sv);
        sweepMaxHoles = std::max(sweepMaxHoles, sh);
        }

      // 4d. Phase 3.3 GPU VSM Static Page Cache parity (VsmCache=1 warm frames vs VsmCache=0 uncached)
      //     with real VSM enabled (`render: vsm = 1`) and displaced near VSM shadows active!
      if(Shaders::isVsmSupported())
        GameServices::inst().toggleVsm();
      // toggleVsm() calls setupSettings(), so re-enable displacement explicitly for the VSM displacement path.
      Displacement::setEnabled(true);
      VsmCache::setEnabled(true);
      services.game.ticks = ctx.savedTicks;
      const auto imgVsmCached = drawDispFrames({0.f, 100.f, 360.f});
      // Camera walk while sun stays stationary (no onWorldChanged -> exercises warm cache + border-dirty clear).
      services.game.ticks = ctx.savedTicks;
      const auto imgVsmCachedMoved = drawDispFrames({32.f, 100.f, 360.f}, -90.f, false);
      VsmCache::setEnabled(false);
      Displacement::setMultiPatchEnabled(true);
      services.game.ticks = ctx.savedTicks;
      const auto imgVsmUncached = drawDispFrames({0.f, 100.f, 360.f});
      services.game.ticks = ctx.savedTicks;
      const auto imgVsmUncachedMoved = drawDispFrames({32.f, 100.f, 360.f}, -90.f, false);
      Displacement::setMultiPatchEnabled(false);
      services.game.ticks = ctx.savedTicks;
      const auto imgVsmUncachedSingle = drawDispFrames({0.f, 100.f, 360.f});
      Displacement::setMultiPatchEnabled(std::nullopt);
      VsmCache::setEnabled(std::nullopt);
      if(Shaders::isVsmSupported())
        GameServices::inst().toggleVsm();
      Renderer::benchParallax = -1;

      // 5. Flat baseline (DISPLACEMENT=0 runtime toggle on the same committed bucket)
      Displacement::setEnabled(false);
      VisBuffer::setSwThresholdOverride(32.f);
      services.game.ticks = ctx.savedTicks;
      const auto imgFlat = drawDispFrames({0.f, 100.f, 360.f});
      services.game.ticks = ctx.savedTicks;
      const auto imgFlatFar = drawDispFrames({0.f, 100.f, 2000.f});

      VisBuffer::setSwThresholdOverride(std::nullopt);
      VisBuffer::setEnabledOverride(std::nullopt);
      Displacement::setTargetPx(std::nullopt);
      Displacement::setEnabled(false);
      services.game.view = &view;
      camera.setAngles({0.f, -90.f});
      renderer.onWorldChanged();

      int pixFlat = 0, holesFlat = 0, pixHw = 0, holesHw = 0, pixSw = 0, holesSw = 0, pixRot = 0, holesRot = 0;
      double varFlat = 0.0, varHw = 0.0, varSw = 0.0, varRot = 0.0;
      analyzeStone(imgFlat,   pixFlat, holesFlat, varFlat);
      analyzeStone(imgDispHw, pixHw,   holesHw,   varHw);
      analyzeStone(imgDispSw, pixSw,   holesSw,   varSw);
      analyzeStone(imgDispRot, pixRot, holesRot,  varRot);

      int maxHwSw = 0, maxFar = 0, maxNearPom = 0, maxVsmCache = 0, maxVsmMoved = 0;
      int maxMp4Near = 0, maxMp4Mid = 0, maxVsmMp4 = 0;
      const double maeHwSw     = imageMae(imgDispHw, imgDispSw, 0, 0, imgDispHw.w(), imgDispHw.h(), maxHwSw);
      const double maeFar      = imageMae(imgDispFar, imgFlatFar, 0, 0, imgDispFar.w(), imgDispFar.h(), maxFar);
      const double maeNearPom  = imageMae(imgDispNearPomOn, imgDispNearPomOff, 0, 0, imgDispHw.w(), imgDispHw.h(), maxNearPom);
      const double maeVsmCache = imageMae(imgVsmCached, imgVsmUncached, 0, 0, imgDispHw.w(), imgDispHw.h(), maxVsmCache);
      const double maeVsmMoved = imageMae(imgVsmCachedMoved, imgVsmUncachedMoved, 0, 0, imgDispHw.w(), imgDispHw.h(), maxVsmMoved);
      const double maeMp4Near  = imageMae(imgDispHw, imgDispHwSingle, 0, 0, imgDispHw.w(), imgDispHw.h(), maxMp4Near);
      const double maeMp4Mid   = imageMae(imgDispHwMidMp4, imgDispHwMidSingle, 0, 0, imgDispHw.w(), imgDispHw.h(), maxMp4Mid);
      const double maeVsmMp4   = imageMae(imgVsmUncached, imgVsmUncachedSingle, 0, 0, imgDispHw.w(), imgDispHw.h(), maxVsmMp4);
      std::cout << "GPU displacement micro-tess (90-deg cube, scale=18 cm): flatPix=" << pixFlat
                << " hwPix=" << pixHw << " (holes=" << holesHw << ", lumaVar=" << varHw
                << ") swPix=" << pixSw << " (holes=" << holesSw << ", lumaVar=" << varSw
                << ") rotHoles=" << holesRot
                << " hwVsSwMae=" << maeHwSw << " (max=" << maxHwSw
                << ") mp4NearMae=" << maeMp4Near << " (max=" << maxMp4Near
                << ") mp4MidMae=" << maeMp4Mid << " (max=" << maxMp4Mid
                << ") vsmMp4Mae=" << maeVsmMp4 << " (max=" << maxVsmMp4
                << ") farFadeMae=" << maeFar << " (max=" << maxFar
                << ") nearPomHandoffMae=" << maeNearPom << " (max=" << maxNearPom
                << ") sweepMaxHoles=" << sweepMaxHoles
                << " vsmCacheMae=" << maeVsmCache << " (max=" << maxVsmCache
                << ") vsmCacheMovedMae=" << maeVsmMoved << " (max=" << maxVsmMoved << ")\n";
      require(pixFlat > 4000, "flat baseline cube must cover central viewport");
      require(pixHw > pixFlat + 400 && pixSw > pixFlat + 400,
              "18 cm outward displacement must visibly expand 3D silhouette on both HW and SW");
      require(holesHw == 0 && holesSw == 0 && holesRot == 0 && sweepMaxHoles == 0,
              "displaced 90-degree hard-edge cube must have 0 interior crack/sky-hole pixels on HW, SW, motion, and zoom sweep");
      require(maeHwSw <= 0.5,
              "displaced micro-tessellation HW vs SW must match within 0.5/255 MAE");
      require(maeMp4Near <= 0.001 && maeMp4Mid <= 0.001 && maeVsmMp4 <= 0.001,
              "4x multi-patch displacement (VisBuffer near/mid + VSM) must match single-patch within 0.001/255 MAE");
      require(varHw > varFlat + 2.0 && varSw > varFlat + 2.0,
              "displaced height-only surface must exhibit real micro-triangle relief shading");
      require(maeFar <= 0.1,
              "displacement past fade_end_cm (20 m > 16 m) must fade cleanly to undisplaced baseline");
      require(maeNearPom <= 0.05,
              "in 0..8 m near zone POM must be suppressed to 0 (no double-relief)");
      require(maeVsmCache <= 0.5 && maeVsmMoved <= 0.5,
              "VSM static page cache (vsmCache=1, stationary + walk) with displaced shadows must match uncached VSM within 0.5/255 MAE");
    }

    // Phase 4.1 contract: rigged wind tree (.clod v4 + two_sided="flip" + foliage) on VisBuffer
    // (HW + SW + vis_resolve + tree_pose.comp) vs direct DrawCommands (treeVisBuffer=0), front & back views,
    // plus active wind animation and VSM static page cache parity.
    {
      const auto* treeProto = Resources::loadMesh("own_tree_rig.3ds");
      require(treeProto != nullptr && !treeProto->attach.empty(), "own_tree_rig.3ds must load");
      const auto& treeMesh = treeProto->attach[0];
      require(treeMesh.pagedAsset != nullptr && treeMesh.pagedAsset->hasTreeRig &&
              treeMesh.pagedAsset->offlineWindBounds && treeMesh.pagedAsset->rigBoneCount == 4u,
              "own_tree_rig.3ds must register a rigged .clod v4 ClusterPageAsset");

      auto renderRigTree = [&](bool treeVisOn, float swPx, Tempest::Vec3 camPos, float yawDeg, uint64_t ticksBase,
                               bool withVsm = false, bool vsmCacheOn = true) {
        VisBuffer::setEnabledOverride(true);
        VisBuffer::setTreeVisBufferOverride(treeVisOn);
        VisBuffer::setSwThresholdOverride(swPx);
        WorldView treeView(std::pair{Tempest::Vec3{-1000, -100, -1000}, Tempest::Vec3{1000, 500, 1000}}, "TREE_RIG.ZEN");
        auto treeItem = treeView.addStaticView("OWN_TREE_RIG.3DS");
        treeItem.setObjMatrix(Tempest::Matrix4x4::mkIdentity());
        services.game.view = &treeView;
        camera.setPosition(camPos);
        camera.setAngles({0.f, yawDeg});
        const bool toggledVsm = withVsm && Shaders::isVsmSupported();
        if(toggledVsm)
          GameServices::inst().toggleVsm();
        VsmCache::setEnabled(vsmCacheOn);
        renderer.onWorldChanged();
        renderer.resetTemporal();
        services.game.ticks = ticksBase;
        for(int i = 0; i < 6; ++i) {
          const auto fId = uint8_t((step++) % Resources::MaxFramesInFlight);
          Resources::resetRecycled(fId);
          Resources::updateTextures(nullptr);
          services.game.ticks = ticksBase + uint64_t(i) * 16u;
          Tempest::CommandBuffer cmd;
          {
            auto enc = cmd.startEncoding(device);
            renderer.draw(frame, enc, fId, treeView, camera);
          }
          device.submit(cmd).wait();
          }
        auto pix = device.readPixels(frame);
        if(pix.format() != Tempest::TextureFormat::RGBA8)
          pix = Tempest::Pixmap(pix, Tempest::TextureFormat::RGBA8);
        VsmCache::setEnabled(std::nullopt);
        if(toggledVsm)
          GameServices::inst().toggleVsm();
        device.waitIdle();
        return pix;
        };

      const uint64_t tWind0 = 12000u;
      const uint64_t tWind1 = 13800u;
      // Warm up streaming pages once so all comparisons evaluate the identical resident cut.
      (void)renderRigTree(true, 0.f, {0.f, 100.f, 400.f}, -90.f, tWind0);
      ::usleep(50000);
      (void)renderRigTree(true, 0.f, {0.f, 100.f, 400.f}, -90.f, tWind0);
      const auto frontVisHw = renderRigTree(true,  0.f,  {0.f, 100.f,  400.f}, -90.f, tWind0);
      const auto frontVisSw = renderRigTree(true,  64.f, {0.f, 100.f,  400.f}, -90.f, tWind0);
      const auto frontDir   = renderRigTree(false, 0.f,  {0.f, 100.f,  400.f}, -90.f, tWind0);
      const auto backVisHw  = renderRigTree(true,  0.f,  {0.f, 100.f, -400.f},  90.f, tWind0);
      const auto backVisSw  = renderRigTree(true,  64.f, {0.f, 100.f, -400.f},  90.f, tWind0);
      const auto backDir    = renderRigTree(false, 0.f,  {0.f, 100.f, -400.f},  90.f, tWind0);
      const auto frontWind1 = renderRigTree(true,  0.f,  {0.f, 100.f,  400.f}, -90.f, tWind1);

      int maxF = 0, maxFSw = 0, maxB = 0, maxBSw = 0, maxWind = 0;
      const double maeFront   = imageMae(frontVisHw, frontDir,   0, 0, 256, 256, maxF);
      const double maeFrontSw = imageMae(frontVisHw, frontVisSw, 0, 0, 256, 256, maxFSw);
      const double maeBack    = imageMae(backVisHw,  backDir,    0, 0, 256, 256, maxB);
      const double maeBackSw  = imageMae(backVisHw,  backVisSw,  0, 0, 256, 256, maxBSw);
      const double maeWind    = imageMae(frontVisHw, frontWind1, 0, 0, 256, 256, maxWind);
      const int gFront = greenExcess(frontVisHw, 64, 192);
      const int gBack  = greenExcess(backVisHw,  64, 192);

      double maeVsmTree = 0.0;
      int maxVsmTree = 0;
      if(Shaders::isVsmSupported()) {
        const auto vsmOn  = renderRigTree(true, 32.f, {0.f, 100.f, 400.f}, -90.f, tWind0, true, true);
        const auto vsmOff = renderRigTree(true, 32.f, {0.f, 100.f, 400.f}, -90.f, tWind0, true, false);
        maeVsmTree = imageMae(vsmOn, vsmOff, 0, 0, 256, 256, maxVsmTree);
        }

      VisBuffer::setTreeVisBufferOverride(std::nullopt);
      VisBuffer::setSwThresholdOverride(std::nullopt);
      VisBuffer::setEnabledOverride(std::nullopt);
      services.game.view = &view;
      camera.setAngles({0.f, -90.f});
      renderer.onWorldChanged();

      std::cout << "GPU rigged tree VisBuffer parity: frontPix=" << gFront << " backPix=" << gBack
                << " frontMae=" << maeFront << " (max=" << maxF << ")"
                << " frontHwSwMae=" << maeFrontSw << " (max=" << maxFSw << ")"
                << " backMae=" << maeBack << " (max=" << maxB << ")"
                << " backHwSwMae=" << maeBackSw << " (max=" << maxBSw << ")"
                << " windDeltaMae=" << maeWind << " (max=" << maxWind << ")"
                << " vsmCacheMae=" << maeVsmTree << " (max=" << maxVsmTree << ")\n";
      require(gFront > 3000 && gBack > 3000,
              "two-sided rigged foliage tree must render visibly from both front and back views");
      require(maeFront <= 0.5 && maeBack <= 0.5,
              "rigged tree VisBuffer (front & two-sided back) must match direct DrawCommands within 0.5/255 MAE");
      require(maeFrontSw <= 0.5 && maeBackSw <= 0.5,
              "rigged tree VisBuffer HW vs SW must match within 0.5/255 MAE on both front and back faces");
      require(maeWind > 0.15 && maxWind > 5,
              "tree_pose.comp wind deformation must visibly animate the rigged tree over time");
      require(maeVsmTree <= 0.5,
              "rigged wind tree VsmCache=1 must match VsmCache=0 within 0.5/255 MAE");
    }

    // Phase 5.1b contract: VSM static omni-lamp cache + persistent pageData copy/clear skip.
    // Exercises: stationary + color-flickering omni lamp (100% cache hit), moving lamp invalidation,
    // dynamic blocker entering and leaving the lamp's shadow cone (clean static restore, 0 ghost shadows).
    if(Shaders::isVsmSupported()) {
      struct OmniSeq {
        Tempest::Pixmap flicker;
        Tempest::Pixmap moved;
        Tempest::Pixmap dynIn;
        Tempest::Pixmap dynOut;
        };

      auto renderOmniSeq = [&](bool vsmCacheOn, bool omniCacheOn) -> OmniSeq {
        VisBuffer::setEnabledOverride(true);
        Displacement::setEnabled(false);
        WorldView oView(std::pair{Tempest::Vec3{-1000, -200, -1000}, Tempest::Vec3{1000, 600, 1000}}, "OMNI_VSM.ZEN");

        // Large receiver wall at z = -80 cm, static blocker pillar at z = +20 cm, dynamic blocker initially parked off-screen.
        auto wall = oView.addStaticView("OWN_DISP_BLOCK.3DS");
        Tempest::Matrix4x4 mWall = Tempest::Matrix4x4::mkIdentity();
        mWall.translate(0.f, 0.f, -80.f);
        mWall.scale(4.5f, 3.0f, 0.35f);
        wall.setObjMatrix(mWall);

        auto pillar = oView.addStaticView("OWN_DISP_BLOCK.3DS");
        Tempest::Matrix4x4 mPillar = Tempest::Matrix4x4::mkIdentity();
        mPillar.translate(-55.f, 45.f, 20.f);
        mPillar.scale(0.45f, 0.9f, 0.45f);
        pillar.setObjMatrix(mPillar);

        auto dynBox = oView.addView(Resources::loadMesh("own_disp_block.3ds"), 0);
        Tempest::Matrix4x4 mParked = Tempest::Matrix4x4::mkIdentity();
        mParked.translate(0.f, -500.f, 0.f);
        mParked.scale(0.45f, 0.9f, 0.45f);
        dynBox.setObjMatrix(mParked);

        asset::LightPreset lp{};
        lp.range = 900.f;
        lp.color = {255, 220, 175, 255};
        auto lamp = oView.addLight(lp, 0u);
        lamp.setPosition(-15.f, 95.f, 140.f);
        lamp.setColor({3.5f, 2.8f, 1.9f});

        services.game.view = &oView;
        camera.setPosition({0.f, 105.f, 340.f});
        camera.setAngles({0.f, -90.f});
        GameServices::inst().toggleVsm();
        VsmCache::setEnabled(vsmCacheOn);
        VsmCache::setOmniCacheEnabled(omniCacheOn);
        renderer.onWorldChanged();
        renderer.resetTemporal();
        const uint64_t savedTicks = services.game.ticks;
        const int64_t  savedTime  = services.game.time;
        services.game.ticks = 50000u;
        services.game.time  = 0; // midnight (sunActive == false -> exercises night omni-only static cache path)

        auto drawN = [&](int count) -> Tempest::Pixmap {
          for(int i = 0; i < count; ++i) {
            const auto fId = uint8_t((step++) % Resources::MaxFramesInFlight);
            Resources::resetRecycled(fId);
            Resources::updateTextures(nullptr);
            services.game.ticks += 16u;
            Tempest::CommandBuffer cmd;
            {
              auto enc = cmd.startEncoding(device);
              renderer.draw(frame, enc, fId, oView, camera);
            }
            device.submit(cmd).wait();
            }
          auto pix = device.readPixels(frame);
          if(pix.format() != Tempest::TextureFormat::RGBA8)
            pix = Tempest::Pixmap(pix, Tempest::TextureFormat::RGBA8);
          return pix;
          };

        OmniSeq seq;
        // 1. Warm up + color flicker (spatialEpoch unchanged -> 100% omni cache hit + persistent pageData skip).
        (void)drawN(3);
        lamp.setColor({2.4f, 1.8f, 1.2f});
        (void)drawN(2);
        lamp.setColor({3.5f, 2.8f, 1.9f});
        seq.flicker = drawN(2);

        // 2. Move lamp laterally -> invalidates only this lamp's faces and refreshes shadow cleanly.
        lamp.setPosition(95.f, 100.f, 140.f);
        seq.moved = drawN(2);

        // 3. Dynamic blocker enters lamp cone -> dynamic shadow overlaid onto cached static face.
        Tempest::Matrix4x4 mIn = Tempest::Matrix4x4::mkIdentity();
        mIn.translate(55.f, 55.f, 35.f);
        mIn.scale(0.55f, 0.9f, 0.55f);
        dynBox.setObjMatrix(mIn);
        seq.dynIn = drawN(2);

        // 4. Dynamic blocker leaves -> pageData restores clean static face with zero ghost shadow.
        dynBox.setObjMatrix(mParked);
        seq.dynOut = drawN(2);

        services.game.ticks = savedTicks;
        services.game.time  = savedTime;
        VsmCache::setOmniCacheEnabled(std::nullopt);
        VsmCache::setEnabled(std::nullopt);
        GameServices::inst().toggleVsm();
        device.waitIdle();
        return seq;
        };

      const auto omniCached   = renderOmniSeq(true,  true);
      const auto omniUncached = renderOmniSeq(false, false);

      int maxFlicker = 0, maxMoved = 0, maxDynIn = 0, maxDynOut = 0, maxDynSignal = 0, maxMoveSignal = 0;
      const double maeFlicker    = imageMae(omniCached.flicker, omniUncached.flicker, 0, 0, 256, 256, maxFlicker);
      const double maeMoved      = imageMae(omniCached.moved,   omniUncached.moved,   0, 0, 256, 256, maxMoved);
      const double maeDynIn      = imageMae(omniCached.dynIn,   omniUncached.dynIn,   0, 0, 256, 256, maxDynIn);
      const double maeDynOut     = imageMae(omniCached.dynOut,  omniUncached.dynOut,  0, 0, 256, 256, maxDynOut);
      const double maeDynSignal  = imageMae(omniCached.dynIn,   omniCached.dynOut,    0, 0, 256, 256, maxDynSignal);
      const double maeMoveSignal = imageMae(omniCached.flicker, omniCached.moved,     0, 0, 256, 256, maxMoveSignal);

      VisBuffer::setEnabledOverride(std::nullopt);
      services.game.view = &view;
      camera.setAngles({0.f, -90.f});
      renderer.onWorldChanged();

      std::cout << "GPU VSM omni cache parity: flickerMae=" << maeFlicker << " (max=" << maxFlicker
                << ") movedMae=" << maeMoved << " (max=" << maxMoved
                << ") dynInMae=" << maeDynIn << " (max=" << maxDynIn
                << ") dynOutMae=" << maeDynOut << " (max=" << maxDynOut
                << ") moveSignal=" << maeMoveSignal << " dynSignal=" << maeDynSignal << "\n";
      require(maeMoveSignal > 1.0 && maeDynSignal > 1.0,
              "omni lamp shadow test scene must produce visible moving-lamp and dynamic-blocker shadow deltas");
      require(maeFlicker <= 0.5 && maeMoved <= 0.5 && maeDynIn <= 0.5 && maeDynOut <= 0.5,
              "VSM static omni cache + persistent pageData must match uncached VSM within 0.5/255 MAE across flicker, move, and dynamic overlay");
    }

    // Phase 5.2 contract: T_LANDSCAPE (.wcb v7 ClusterPages) rendered through VisBuffer
    // (zero legacy DrawClusters, zero-RAM disk streaming from .wcb, dedicated TILE_LANDSCAPE bin,
    // Per-Chunk Material LUT, analytical flatBit & derivatives).
    {
      constexpr uint32_t GN = 24u;
      CookedChunkData cdata {};
      std::vector<ClusterLod::Vertex> clVerts;
      std::vector<ClusterLod::Triangle> clTris;
      cdata.positions.reserve((GN + 1u) * (GN + 1u));
      cdata.features.reserve((GN + 1u) * (GN + 1u));
      clVerts.reserve((GN + 1u) * (GN + 1u));
      for(uint32_t iz = 0; iz <= GN; ++iz) {
        for(uint32_t ix = 0; ix <= GN; ++ix) {
          const float u = float(ix) / float(GN);
          const float v = float(iz) / float(GN);
          const float wx = (u - 0.5f) * 900.f;
          const float wz = (v - 0.5f) * 900.f;
          const float wy = 45.f * std::sin(u * 4.5f) * std::cos(v * 3.5f) + 18.f * u;
          const float dwdx = (45.f * 4.5f * std::cos(u * 4.5f) * std::cos(v * 3.5f) + 18.f) / 900.f;
          const float dwdz = (-45.f * 3.5f * std::sin(u * 4.5f) * std::sin(v * 3.5f)) / 900.f;
          Tempest::Vec3 n = Tempest::Vec3(-dwdx, 1.f, -dwdz);
          n = Tempest::Vec3::normalize(n);
          cdata.positions.push_back({wx, wy, wz, 0u});
          cdata.features.push_back({u * 3.f, v * 3.f, 0xFFFFFFFFu, n.x, n.y, n.z, 0u});
          ClusterLod::Vertex cv {};
          cv.position = {wx, wy, wz};
          cv.normal   = {n.x, n.y, n.z};
          cv.uv       = {u * 3.f, v * 3.f};
          cv.color    = 0xFFFFFFFFu;
          clVerts.push_back(cv);
          }
        }
      for(uint32_t iz = 0; iz < GN; ++iz) {
        for(uint32_t ix = 0; ix < GN; ++ix) {
          const uint32_t i00 = iz * (GN + 1u) + ix;
          const uint32_t i10 = i00 + 1u;
          const uint32_t i01 = i00 + (GN + 1u);
          const uint32_t i11 = i01 + 1u;
          const uint32_t matId = (ix < GN / 2u) ? 0u : 1u;
          auto addTri = [&](uint32_t a, uint32_t b, uint32_t c) {
            wcb::Triangle t {};
            t.vertex[0] = a; t.vertex[1] = b; t.vertex[2] = c;
            t.feature[0] = a; t.feature[1] = b; t.feature[2] = c;
            t.material = matId;
            t.order = uint32_t(cdata.triangles.size());
            t.lightmap = -1;
            cdata.triangles.push_back(t);
            clTris.push_back({{a, b, c}, matId, false});
            };
          addTri(i00, i01, i10);
          addTri(i10, i01, i11);
          }
        }

      asset::Material mat0 {};
      mat0.name = "LS_GROUND";
      mat0.texture = "OWN_LS_GROUND.TGA";
      mat0.color = {255, 255, 255, 255};
      mat0.alpha_func = asset::AlphaFunction::NONE;
      asset::Material mat1 {};
      mat1.name = "LS_STONE";
      mat1.texture = "OWN_LS_STONE.TGA";
      mat1.color = {255, 255, 255, 255};
      mat1.alpha_func = asset::AlphaFunction::NONE;
      cdata.materials.push_back({0u, mat0});
      cdata.materials.push_back({1u, mat1});
      cdata.textureInput.materialCount = 2u;

      std::vector<uint8_t> boundary(clVerts.size(), 0u);
      const auto clGraph = ClusterLod::build(clVerts, clTris, boundary);
      require(clGraph.clusters.size() >= 16u, "landscape parity mesh must build cluster hierarchy");

      std::vector<wcb::VertexRef> wRefs;
      wRefs.reserve(clGraph.vertices.size());
      for(uint32_t vi = 0; vi < uint32_t(clGraph.vertices.size()); ++vi) {
        if(vi < cdata.positions.size()) {
          wRefs.push_back({vi, vi});
          } else {
          const auto& gv = clGraph.vertices[vi];
          const uint32_t pIdx = uint32_t(cdata.positions.size());
          const uint32_t fIdx = uint32_t(cdata.features.size());
          cdata.positions.push_back({gv.position[0], gv.position[1], gv.position[2], wcb::None});
          cdata.features.push_back({gv.uv[0], gv.uv[1], gv.color, gv.normal[0], gv.normal[1], gv.normal[2], wcb::None});
          wRefs.push_back({pIdx, fIdx});
          }
        }
      cdata.hierarchy.vertices      = wRefs;
      cdata.hierarchy.clusters      = clGraph.clusters;
      cdata.hierarchy.groups        = clGraph.groups;
      cdata.hierarchy.vertexIndices = clGraph.vertexIndices;
      cdata.hierarchy.indices       = clGraph.indices;

      const auto wcbBytes = encodeCookedChunk(cdata, wcb::Version);
      const auto wcbPath = fx.root / "landscape_visbuf_parity.wcb";
      {
        std::ofstream out(wcbPath, std::ios::binary);
        out.write(reinterpret_cast<const char*>(wcbBytes.data()), std::streamsize(wcbBytes.size()));
      }
      auto cooked = std::make_shared<CookedChunk>(CookedChunk::read(wcbPath, /*readHierarchy=*/true));
      require(cooked->hasClusterPages() && !cooked->filePath().empty() && cooked->pageBlobFileOffset() > 0u,
              "landscape parity .wcb v7 must roundtrip with ClusterPages and disk offset");

      WorldChunkMesh chunkMesh {};
      chunkMesh.mesh.vertices.reserve(cooked->positions().size());
      for(const auto& p : cooked->positions())
        chunkMesh.mesh.vertices.push_back({p.x, p.y, p.z});
      chunkMesh.mesh.features.reserve(cooked->features().size());
      for(const auto& f : cooked->features())
        chunkMesh.mesh.features.push_back({{f.u, f.v}, f.light, {f.nx, f.ny, f.nz}});
      chunkMesh.mesh.materials = {mat0, mat1};
      chunkMesh.mesh.polygons.material_indices.reserve(cooked->triangles().size());
      for(const auto& t : cooked->triangles())
        chunkMesh.mesh.polygons.material_indices.push_back(t.material);
      chunkMesh.clusterHierarchy = cooked;
      chunkMesh.clusterMaterialIds = {0u, 1u};
      const std::vector<uint32_t> matMap = {0u, 1u};

      PackedMesh packed(chunkMesh, matMap);
      require(packed.cookedChunk != nullptr && packed.subMeshes.size() == 2u &&
              packed.subMeshes[0].pagedMaterial != uint32_t(-1) &&
              packed.subMeshes[1].pagedMaterial != uint32_t(-1),
              "PackedMesh(WorldChunkMesh) must expose cookedChunk and pagedMaterial per submesh");

      auto renderLandscape = [&](bool lsVisOn, float swPx) -> Tempest::Pixmap {
        VisBuffer::setEnabledOverride(true);
        VisBuffer::setLandscapeVisBufferOverride(lsVisOn);
        VisBuffer::setSwThresholdOverride(swPx);
        Displacement::setEnabled(false);

        WorldView lsView(packed, "LANDSCAPE_VISBUF.ZEN");
        services.game.view = &lsView;
        camera.setPosition({0.f, 220.f, 520.f});
        camera.setAngles({22.f, -90.f});
        renderer.onWorldChanged();
        renderer.resetTemporal();
        for(int i = 0; i < 6; ++i) {
          const auto fId = uint8_t((step++) % Resources::MaxFramesInFlight);
          Resources::resetRecycled(fId);
          Resources::updateTextures(nullptr);
          services.game.ticks += 16u;
          Tempest::CommandBuffer cmd;
          {
            auto enc = cmd.startEncoding(device);
            renderer.draw(frame, enc, fId, lsView, camera);
          }
          device.submit(cmd).wait();
          }
        // The pool publishes a world's instances to the renderer when it prepares a frame.
        require(lsView.hasPagedVisBufferInstances() == lsVisOn,
                "WorldView::hasPagedVisBufferInstances must reflect landscapeVisBufferEnabled for landscape-only worlds");
        require(!lsView.hasPagedVisBufferInstances(1u << DrawCommands::Landscape),
                "hiding DrawCommands::Landscape must filter out paged landscape VisBuffer instances");
        auto pix = device.readPixels(frame);
        if(pix.format() != Tempest::TextureFormat::RGBA8)
          pix = Tempest::Pixmap(pix, Tempest::TextureFormat::RGBA8);
        device.waitIdle();
        return pix;
        };

      const auto lsVisHw = renderLandscape(true,  0.f);
      const auto lsVisSw = renderLandscape(true,  64.f);
      const auto lsLeg   = renderLandscape(false, 0.f);
      VisBuffer::setLandscapeVisBufferOverride(std::nullopt);
      VisBuffer::setSwThresholdOverride(std::nullopt);
      VisBuffer::setEnabledOverride(std::nullopt);
      services.game.view = &view;
      camera.setAngles({0.f, -90.f});
      renderer.onWorldChanged();

      int maxHwLeg = 0, maxHwSw = 0;
      const double maeHwLeg = imageMae(lsVisHw, lsLeg,   0, 0, 256, 256, maxHwLeg);
      const double maeHwSw  = imageMae(lsVisHw, lsVisSw, 0, 0, 256, 256, maxHwSw);
      std::cout << "GPU landscape VisBuffer parity: hwVsLegacyMae=" << maeHwLeg << " (max=" << maxHwLeg
                << ") hwVsSwMae=" << maeHwSw << " (max=" << maxHwSw << ")\n";
      require(maeHwLeg <= 0.5,
              "landscape VisBuffer (HW) must match legacy T_LANDSCAPE DrawCommands within 0.5/255 MAE");
      require(maeHwSw <= 0.5,
              "landscape VisBuffer HW vs SW must match within 0.5/255 MAE");
    }
}

}
