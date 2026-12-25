#include "mesh_impostor_test_common.h"

#include "asset/worldtypes.h"
#include "camera.h"
#include "gameservices.h"
#include "platform_services.h"
#include "resources.h"
#include "settings.h"
#include "graphics/displacement.h"
#include "graphics/encodebatch.h"
#include "graphics/hair/hairasset.h"
#include "graphics/hair/hairrenderer.h"
#include "graphics/material.h"
#include "graphics/mesh/protomesh.h"
#include "graphics/meshobjects.h"
#include "graphics/motionblur.h"
#include "graphics/pfx/particlefx.h"
#include "graphics/pfx/pfxobjects.h"
#include "graphics/pfx/pfxslot.h"
#include "graphics/renderer.h"
#include "graphics/sceneglobals.h"
#include "graphics/shaders.h"
#include "graphics/visbuffer.h"
#include "graphics/visualobjects.h"
#include "graphics/vsmcache.h"
#include "graphics/worldview.h"

#include <Tempest/AbstractGraphicsApi>
#include <Tempest/Attachment>
#include <Tempest/CommandBuffer>
#include <Tempest/Device>
#include <Tempest/Fence>
#include <Tempest/Matrix4x4>
#include <Tempest/Pixmap>
#include <Tempest/StorageBuffer>
#include <Tempest/Texture2d>
#include <Tempest/Vec>
#include <Tempest/ZBuffer>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <initializer_list>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include <unistd.h>

namespace mesh_impostor_test {

void runGpuBatchTests(GpuTestContext& ctx) {
  const auto& fx = ctx.fx;
  auto& device   = ctx.device;
  auto& services = ctx.services;
  auto& view     = ctx.view;
  auto& camera   = ctx.camera;
  auto& renderer = ctx.renderer;
  auto& frame    = ctx.frame;
  auto& step     = ctx.step;

    // Stage 6.5 GPU contract: OPENGOTHIC_ENCODE_BATCH=1 vs 0 exact pixel parity (MAE = 0, max = 0)
    // across mixed DrawCommands (bindless + !bindless frameAni, Solid/AlphaTest/Water/Multiply/
    // Transparent/AdditiveLight/Ghost, VisBuffer=0, VisBuffer=1, VSM) AND 5-pass PfxObjects.
    {
      struct Stage65Guard {
        int savedTaa = 1;
        ~Stage65Guard() {
          EncodeBatchOpt::setBatchOverride(std::nullopt);
          VisBuffer::setEnabledOverride(std::nullopt);
          Displacement::setEnabled(false);
          ::Settings::setI("INTERNAL", "taa", savedTaa);
          }
        } guard65{::Settings::getI("INTERNAL", "taa")};

      const auto* texWood   = Resources::loadMaterialAlbedo("OWN_IMPOSTOR_WOOD.TGA");
      const auto* texAtest  = Resources::loadMaterialAlbedo("OWN_ATEST_1S_MAT.TGA");
      const auto* texNeedle = Resources::loadMaterialAlbedo("OWN_TREE_NEEDLES.TGA");
      const auto* texStone  = Resources::loadMaterialAlbedo("OWN_DISP_STONE.TGA");
      require(texWood != nullptr && texAtest != nullptr && texNeedle != nullptr && texStone != nullptr,
              "Stage 6.5 fixture textures must load");

      auto makeQuadMesh = [&](const Material& mat, float x0, float y0, float x1, float y1, float z,
                              bool horizontal = false) -> std::unique_ptr<ProtoMesh> {
        std::vector<Resources::Vertex> v(4);
        if(!horizontal) {
          v[0] = {{x0, y0, z}, {0.f, 0.f, 1.f}, {0.f, 1.f}, 0xFFFFFFFFu};
          v[1] = {{x1, y0, z}, {0.f, 0.f, 1.f}, {1.f, 1.f}, 0xFFFFFFFFu};
          v[2] = {{x1, y1, z}, {0.f, 0.f, 1.f}, {1.f, 0.f}, 0xFFFFFFFFu};
          v[3] = {{x0, y1, z}, {0.f, 0.f, 1.f}, {0.f, 0.f}, 0xFFFFFFFFu};
          } else {
          v[0] = {{x0, y0, z - 45.f}, {0.f, 1.f, 0.f}, {0.f, 0.f}, 0xFFFFFFFFu};
          v[1] = {{x1, y0, z - 45.f}, {0.f, 1.f, 0.f}, {1.f, 0.f}, 0xFFFFFFFFu};
          v[2] = {{x1, y0, z + 45.f}, {0.f, 1.f, 0.f}, {1.f, 1.f}, 0xFFFFFFFFu};
          v[3] = {{x0, y0, z + 45.f}, {0.f, 1.f, 0.f}, {0.f, 1.f}, 0xFFFFFFFFu};
          }
        std::vector<uint32_t> ind = horizontal
          ? std::vector<uint32_t>{0u, 1u, 2u, 0u, 2u, 3u}
          : std::vector<uint32_t>{0u, 2u, 1u, 0u, 3u, 2u};
        return std::make_unique<ProtoMesh>(mat, std::move(v), std::move(ind));
        };

      std::vector<std::unique_ptr<ProtoMesh>> protoMeshes;
      auto makeMat = [&](Material::AlphaFunc a, const Tempest::Texture2d* t, bool frameAni, bool ghost) {
        Material m;
        m.alpha   = a;
        m.tex     = t;
        m.isGhost = ghost;
        if(frameAni) {
          m.frames = {t, texNeedle};
          m.texAniFPSInv = 250u;
          }
        return m;
        };

      // Build mixed bindless + !bindless ProtoMeshes spanning all alpha buckets & ordering cases.
      protoMeshes.push_back(makeQuadMesh(makeMat(Material::Solid, texWood, true, false),   -95.f,  40.f, -35.f, 125.f,  15.f)); // !bindless Solid
      protoMeshes.push_back(makeQuadMesh(makeMat(Material::AlphaTest, texAtest, true, false), 35.f,  40.f,  95.f, 125.f,  15.f)); // !bindless AlphaTest
      protoMeshes.push_back(makeQuadMesh(makeMat(Material::Solid, texStone, false, false), -95.f, 130.f, -35.f, 185.f,  20.f)); // bindless Movable Solid
      protoMeshes.push_back(makeQuadMesh(makeMat(Material::Water, texWood, false, false),  -85.f,  25.f,  85.f,  25.f,  25.f, true)); // Water
      protoMeshes.push_back(makeQuadMesh(makeMat(Material::Multiply, texWood, false, false), -35.f, 55.f, 35.f, 120.f, 30.f)); // Multiply
      // Overlapping Transparent quads (must preserve exact cmdId draw order, plus !bindless transition):
      protoMeshes.push_back(makeQuadMesh(makeMat(Material::Transparent, texAtest, false, false),  -30.f, 50.f, 30.f, 130.f, 35.f));
      protoMeshes.push_back(makeQuadMesh(makeMat(Material::Transparent, texNeedle, false, false), -15.f, 60.f, 45.f, 140.f, 45.f));
      protoMeshes.push_back(makeQuadMesh(makeMat(Material::Transparent, texAtest, true, false),   -45.f, 65.f, 15.f, 145.f, 55.f));
      protoMeshes.push_back(makeQuadMesh(makeMat(Material::AdditiveLight, texNeedle, false, false), 30.f, 120.f, 85.f, 175.f, 60.f));
      protoMeshes.push_back(makeQuadMesh(makeMat(Material::Solid, texWood, false, false),        -35.f, 125.f, 25.f, 180.f, 65.f)); // will call setAsGhost(true) -> AlphaGhost

      WorldView batchView(std::pair{Tempest::Vec3{-1000, -200, -1000}, Tempest::Vec3{1000, 600, 1000}}, "ENCODE_BATCH.ZEN");
      std::vector<MeshObjects::Mesh> sceneItems;
      sceneItems.push_back(batchView.addStaticView("OWN_PROP.3DS"));
      sceneItems.back().setObjMatrix(Tempest::Matrix4x4::mkIdentity());
      sceneItems.push_back(batchView.addStaticView("OWN_ATEST_1S.3DS"));
      {
        Tempest::Matrix4x4 m = Tempest::Matrix4x4::mkIdentity();
        m.translate(-25.f, 0.f, -20.f);
        sceneItems.back().setObjMatrix(m);
      }
      sceneItems.push_back(batchView.addStaticView("OWN_ATEST_2S.3DS"));
      {
        Tempest::Matrix4x4 m = Tempest::Matrix4x4::mkIdentity();
        m.translate(25.f, 0.f, -20.f);
        sceneItems.back().setObjMatrix(m);
      }
      sceneItems.push_back(batchView.addStaticView("OWN_STANDALONE.3DS"));
      {
        Tempest::Matrix4x4 m = Tempest::Matrix4x4::mkIdentity();
        m.translate(0.f, 0.f, -40.f);
        sceneItems.back().setObjMatrix(m);
      }

      for(size_t i = 0u; i < protoMeshes.size(); ++i) {
        if(i == 2u)
          sceneItems.push_back(batchView.addView(protoMeshes[i].get(), 0)); // Movable
        else
          sceneItems.push_back(batchView.addStaticView(protoMeshes[i].get(), true));
        sceneItems.back().setObjMatrix(Tempest::Matrix4x4::mkIdentity());
        if(i == 9u)
          sceneItems.back().setAsGhost(true);
        }

      services.game.view = &batchView;
      const int64_t savedTime65  = services.game.time;
      const uint64_t savedTicks65 = services.game.ticks;

      auto captureEncodeScene = [&](bool batchOn, bool visOn, bool useVsm) -> Tempest::Pixmap {
        EncodeBatchOpt::setBatchOverride(batchOn);
        VisBuffer::setEnabledOverride(visOn);
        Displacement::setEnabled(false);
        const bool toggledVsm = useVsm && Shaders::isVsmSupported();
        if(toggledVsm)
          GameServices::inst().toggleVsm();
        camera.setPosition({0.f, 110.f, 360.f});
        camera.setAngles({0.f, -90.f});
        services.game.time  = 12 * 3600 * 1000;
        services.game.ticks = 42000u;
        renderer.onWorldChanged();
        renderer.resetTemporal();
        for(int i = 0; i < 4; ++i) {
          const auto fId = uint8_t((step++) % Resources::MaxFramesInFlight);
          Resources::resetRecycled(fId);
          Resources::updateTextures(nullptr);
          services.game.ticks = 42000u + uint64_t(i) * 16u;
          Tempest::CommandBuffer cmd;
          {
            auto enc = cmd.startEncoding(device);
            renderer.draw(frame, enc, fId, batchView, camera);
          }
          device.submit(cmd).wait();
          }
        auto pix = device.readPixels(frame);
        if(pix.format() != Tempest::TextureFormat::RGBA8)
          pix = Tempest::Pixmap(pix, Tempest::TextureFormat::RGBA8);
        if(toggledVsm)
          GameServices::inst().toggleVsm();
        device.waitIdle();
        return pix;
        };

      // Warm up .clod streaming pages so batch=1 and batch=0 compare the identical resident LOD cut.
      (void)captureEncodeScene(false, true, false);
      ::usleep(30000);

      const auto visOffBatchOff = captureEncodeScene(false, false, false);
      const auto visOffBatchOn  = captureEncodeScene(true,  false, false);
      const auto visOnBatchOff  = captureEncodeScene(false, true,  false);
      const auto visOnBatchOn   = captureEncodeScene(true,  true,  false);

      int maxVisOff = 0, maxVisOn = 0, maxVsm = 0;
      const double maeVisOff = imageMae(visOffBatchOn, visOffBatchOff, 0, 0, 256, 256, maxVisOff);
      const double maeVisOn  = imageMae(visOnBatchOn,  visOnBatchOff,  0, 0, 256, 256, maxVisOn);
      double maeVsm = 0.0;
      if(Shaders::isVsmSupported()) {
        const auto vsmBatchOn  = captureEncodeScene(true,  true, true);
        const auto vsmBatchOff = captureEncodeScene(false, true, true);
        maeVsm = imageMae(vsmBatchOn, vsmBatchOff, 0, 0, 256, 256, maxVsm);
        }

      const int visOffWood = woodPixCount(visOffBatchOn, 0, 256);
      const int visOnGreen = greenExcess(visOnBatchOn, 0, 256);
      std::cout << "GPU Stage 6.5 Renderer encodeBatch parity: wood=" << visOffWood << " green=" << visOnGreen
                << " visOffMae=" << maeVisOff << " (max=" << maxVisOff << ")"
                << " visOnMae=" << maeVisOn << " (max=" << maxVisOn << ")"
                << " vsmMae=" << maeVsm << " (max=" << maxVsm << ")\n";
      require(visOffWood > 500 && visOnGreen > 200,
              "Stage 6.5 parity scene must visibly render opaque, alpha-tested, and blended geometry");
      require(maeVisOff == 0.0 && maxVisOff == 0 &&
              maeVisOn == 0.0  && maxVisOn == 0 &&
              maeVsm == 0.0    && maxVsm == 0,
              "OPENGOTHIC_ENCODE_BATCH=1 must match legacy =0 with exact MAE=0, max=0 across VisBuffer=0/1 and VSM");

      // Part B: Direct 5-pass PfxObjects GPU parity (drawGBuffer, drawShadow, drawMultiply, drawTranslucent, drawHaze),
      // exercising L_Diffuse dedup, slot 12 (sceneColor vs sceneHaze), L_GDepth wrap transitions, and L_Pfx/pushData.
      {
        constexpr uint32_t PW = 64u, PH = 64u;
        Camera pfxCam;
        pfxCam.setViewport(PW, PH);
        pfxCam.setPosition({0.f, 50.f, 220.f});
        pfxCam.setAngles({0.f, -90.f});

        SceneGlobals pfxScene;
        auto pfxZ   = device.zbuffer(Tempest::TextureFormat::Depth32F, PW, PH);
        auto pfxSh0 = device.zbuffer(Tempest::TextureFormat::Depth16,  PW, PH);
        auto pfxSh1 = device.zbuffer(Tempest::TextureFormat::Depth16,  PW, PH);
        const Tempest::Texture2d* shPtrs[Resources::ShadowLayers] = {
          &Tempest::textureCast<const Tempest::Texture2d&>(pfxSh0),
          &Tempest::textureCast<const Tempest::Texture2d&>(pfxSh1),
          };
        pfxScene.setShadowMap(shPtrs);

        Tempest::Pixmap clrPm(PW, PH, Tempest::TextureFormat::RGBA8);
        Tempest::Pixmap hazePm(PW, PH, Tempest::TextureFormat::RGBA8);
        Tempest::Pixmap depthPm(PW, PH, Tempest::TextureFormat::R32F);
        {
          auto* c = static_cast<uint8_t*>(clrPm.data());
          auto* h = static_cast<uint8_t*>(hazePm.data());
          auto* d = static_cast<float*>(depthPm.data());
          for(size_t i = 0u; i < size_t(PW) * PH; ++i) {
            c[i * 4u + 0] = 40u;  c[i * 4u + 1] = 120u; c[i * 4u + 2] = 160u; c[i * 4u + 3] = 255u;
            h[i * 4u + 0] = 220u; h[i * 4u + 1] = 110u; h[i * 4u + 2] = 30u;  h[i * 4u + 3] = 255u;
            d[i]          = 0.90f;
            }
        }
        const auto clrTex   = device.texture(clrPm, false);
        const auto hazeTex  = device.texture(hazePm, false);
        const auto depthTex = device.texture(depthPm, false);
        pfxScene.sceneColor = &clrTex;
        pfxScene.sceneHaze  = &hazeTex;
        pfxScene.sceneDepth = &depthTex;

        std::array<Tempest::Matrix4x4, Resources::ShadowLayers> shMats;
        for(auto& m : shMats)
          m = pfxCam.viewProj();
        pfxScene.setResolution(PW, PH);
        pfxScene.setViewProject(pfxCam.view(), pfxCam.projective(), pfxCam.zNear(), pfxCam.zFar(), shMats.data());
        pfxScene.setTime(45000u);
        pfxScene.commitUbo(0u);

        {
          auto cmd = device.commandBuffer();
          {
            auto enc = cmd.startEncoding(device);
            pfxScene.prepareGlobals(enc, 0u);
          }
          device.submit(cmd).wait();
        }

        VisualObjects pfxVis(pfxScene, {Tempest::Vec3{-500, -500, -500}, Tempest::Vec3{500, 500, 500}});
        PfxObjects    pfx(batchView, pfxScene, pfxVis);

        auto makeDecalFx = [&](const char* name, Material::AlphaFunc alpha, const Tempest::Texture2d* tex,
                               float hazeShift = 0.f) {
          auto vis = std::make_shared<asset::VisualDecal>();
          vis->name      = name;
          vis->dimension = {45.f, 45.f};
          Material m;
          m.alpha = alpha;
          m.tex   = tex;
          auto fxDecl = std::make_unique<ParticleFx>(m, *vis, asset::SpriteAlignment::NONE, 0);
          fxDecl->hazeShift = hazeShift;
          return fxDecl;
          };

        std::vector<std::unique_ptr<ParticleFx>> fxDecls;
        fxDecls.push_back(makeDecalFx("PFX_AT_A",   Material::AlphaTest,     texAtest));
        fxDecls.push_back(makeDecalFx("PFX_AT_B",   Material::AlphaTest,     texAtest)); // same tex -> L_Diffuse dedup
        fxDecls.push_back(makeDecalFx("PFX_AT_C",   Material::AlphaTest,     texNeedle));
        fxDecls.push_back(makeDecalFx("PFX_MUL_A",  Material::Multiply,      texWood));
        fxDecls.push_back(makeDecalFx("PFX_TR_A",   Material::Transparent,   texAtest));
        fxDecls.push_back(makeDecalFx("PFX_TR_B",   Material::Transparent,   texNeedle));
        fxDecls.push_back(makeDecalFx("PFX_ADD_A",  Material::AdditiveLight, texNeedle));
        fxDecls.push_back(makeDecalFx("PFX_GHOST",  Material::Ghost,         texWood));
        fxDecls.push_back(makeDecalFx("PFX_HAZE",   Material::Ghost,         texWood, 0.05f));

        const std::array<Tempest::Vec3, 9> positions = {{
          {-28.f, 50.f, 0.f}, {0.f, 50.f, -5.f}, {28.f, 50.f, 0.f},
          {-20.f, 35.f, 10.f}, {-10.f, 50.f, 20.f}, {10.f, 50.f, 25.f},
          {22.f, 65.f, 30.f}, {-22.f, 65.f, 35.f}, {0.f, 50.f, 40.f},
          }};
        std::vector<PfxSlot> slots;
        slots.reserve(fxDecls.size());
        for(size_t i = 0u; i < fxDecls.size(); ++i) {
          slots.emplace_back(pfx, fxDecls[i].get());
          slots.back().setPosition(positions[i]);
          slots.back().setLooped(true);
          slots.back().setActive(true);
          }

        pfx.tick(50000u);
        pfx.tick(50016u);
        pfx.preFrameUpdate(0u);

        EncodeBatchOpt::setBatchOverride(true);
        require(pfx.hasHaze(0u), "Stage 6.5 PfxObjects must report active haze when batch=1");
        EncodeBatchOpt::setBatchOverride(false);
        require(pfx.hasHaze(0u), "Stage 6.5 PfxObjects must report active haze when batch=0");

        auto gbufDiff  = device.attachment(Tempest::TextureFormat::RGBA8, PW, PH);
        auto gbufNorm  = device.attachment(Tempest::TextureFormat::R32U,  PW, PH);
        auto gbufOrm   = device.attachment(Tempest::TextureFormat::RGBA8, PW, PH);
        const bool rg16f = device.properties().hasAttachFormat(Tempest::TextureFormat::RG16F);
        auto gbufMot   = device.attachment(rg16f ? Tempest::TextureFormat::RG16F : Tempest::TextureFormat::RGBA16F, PW, PH);
        auto sceneLin  = device.attachment(Tempest::TextureFormat::R11G11B10UF, PW, PH);
        auto reactive  = device.attachment(Tempest::TextureFormat::R8, PW, PH);
        auto sceneOut8 = device.attachment(Tempest::TextureFormat::RGBA8, PW, PH);

        struct PfxCapture {
          Tempest::Pixmap gbufDiff;
          Tempest::Pixmap reactive;
          Tempest::Pixmap sceneRgb;
          };

        auto runPfxMode = [&](bool batchOn) -> PfxCapture {
          EncodeBatchOpt::setBatchOverride(batchOn);
          auto cmd = device.commandBuffer();
          {
            auto enc = cmd.startEncoding(device);
            if(Shaders::options().doMaterialMaps) {
              enc.setFramebuffer({{gbufDiff, Tempest::Vec4(0.f, 0.f, 0.f, 0.f), Tempest::Preserve},
                                  {gbufNorm, Tempest::Vec4(0.f, 0.f, 0.f, 0.f), Tempest::Preserve},
                                  {gbufOrm,  Tempest::Vec4(1.f, 1.f, 0.f, 0.f), Tempest::Preserve},
                                  {gbufMot,  Tempest::Vec4(0.f, 0.f, 0.f, 0.f), Tempest::Preserve}},
                                 {pfxZ, 1.f, Tempest::Preserve});
              } else {
              enc.setFramebuffer({{gbufDiff, Tempest::Vec4(0.f, 0.f, 0.f, 0.f), Tempest::Preserve},
                                  {gbufNorm, Tempest::Vec4(0.f, 0.f, 0.f, 0.f), Tempest::Preserve},
                                  {gbufMot,  Tempest::Vec4(0.f, 0.f, 0.f, 0.f), Tempest::Preserve}},
                                 {pfxZ, 1.f, Tempest::Preserve});
              }
            pfx.drawGBuffer(enc, 0u, false);

            enc.setFramebuffer({}, {pfxSh0, 0.f, Tempest::Preserve});
            pfx.drawShadow(enc, 0u, 0);

            enc.setFramebuffer({{sceneLin, Tempest::Vec4(0.2f, 0.3f, 0.4f, 1.f), Tempest::Preserve}},
                               {pfxZ, Tempest::Preserve, Tempest::Preserve});
            pfx.drawMultiply(enc, 0u);

            enc.setFramebuffer({{sceneLin, Tempest::Preserve, Tempest::Preserve},
                                {reactive, Tempest::Vec4(0.f, 0.f, 0.f, 0.f), Tempest::Preserve}},
                               {pfxZ, Tempest::Preserve, Tempest::Preserve});
            pfx.drawTranslucent(enc, 0u);

            enc.setFramebuffer({{sceneLin, Tempest::Preserve, Tempest::Preserve}},
                               {pfxZ, Tempest::Preserve, Tempest::Preserve});
            pfx.drawHaze(enc, 0u);

            enc.setFramebuffer({{sceneOut8, Tempest::Discard, Tempest::Preserve}});
            enc.setBinding(0, sceneLin, Tempest::Sampler::nearest());
            enc.setPipeline(Shaders::inst().copy);
            enc.draw(nullptr, 0u, 3u);
          }
          device.submit(cmd).wait();
          auto rPix = device.readPixels(reactive);
          if(rPix.format() != Tempest::TextureFormat::RGBA8)
            rPix = Tempest::Pixmap(rPix, Tempest::TextureFormat::RGBA8);
          return {device.readPixels(gbufDiff), std::move(rPix), device.readPixels(sceneOut8)};
          };

        const auto pfxOn  = runPfxMode(true);
        const auto pfxOff = runPfxMode(false);
        int maxPfxGb = 0, maxPfxReact = 0, maxPfxScene = 0;
        const double maePfxGb    = imageMae(pfxOn.gbufDiff, pfxOff.gbufDiff, 0, 0, PW, PH, maxPfxGb);
        const double maePfxReact = imageMae(pfxOn.reactive, pfxOff.reactive, 0, 0, PW, PH, maxPfxReact);
        const double maePfxScene = imageMae(pfxOn.sceneRgb, pfxOff.sceneRgb, 0, 0, PW, PH, maxPfxScene);
        const int pfxGreen = greenExcess(pfxOn.gbufDiff, 0, PW);
        std::cout << "GPU Stage 6.5 PfxObjects 5-pass parity: gbufGreen=" << pfxGreen
                  << " gbufMae=" << maePfxGb << " (max=" << maxPfxGb << ")"
                  << " reactMae=" << maePfxReact << " (max=" << maxPfxReact << ")"
                  << " sceneMae=" << maePfxScene << " (max=" << maxPfxScene << ")\n";
        require(pfxGreen > 50, "Stage 6.5 PfxObjects GBuffer must visibly render AlphaTest particle quads");
        require(maePfxGb == 0.0    && maxPfxGb == 0 &&
                maePfxReact == 0.0 && maxPfxReact == 0 &&
                maePfxScene == 0.0 && maxPfxScene == 0,
                "Stage 6.5 PfxObjects batch=1 must match legacy =0 with exact MAE=0, max=0");
      }

      services.game.time  = savedTime65;
      services.game.ticks = savedTicks65;
      services.game.view  = &view;
      camera.setAngles({0.f, -90.f});
      renderer.onWorldChanged();
      device.waitIdle();
    }

    // Stage 6.5b GPU parity contracts (OPENGOTHIC_ENCODE_BATCH=1 vs 0, MAE = 0, max = 0):
    //   6.5b-1: Reactive-clear elision parity (taa.reactive via OPENGOTHIC_TAA_REACTIVE_VIEW=1)
    //           for both hasOitHair == false and hasOitHair == true (with moving OIT hair strands).
    //   6.5b-2: VisBuffer-Disp-SW elision parity (dispActive=true with swThreshold=0 vs 64 px).
    //   6.5b-3: Fused vsm_cache_reset.comp bit-exact parity vs legacy visClear + copyBuf.
    {
      const int64_t  savedTime65b  = services.game.time;
      const uint64_t savedTicks65b = services.game.ticks;
      struct Stage65bGuard {
        int savedTaa      = 1;
        int savedReactive = 1;
        bool hadReactEnv  = false;
        std::string savedReactEnv;
        ~Stage65bGuard() {
          EncodeBatchOpt::setBatchOverride(std::nullopt);
          VisBuffer::setEnabledOverride(std::nullopt);
          VisBuffer::setSwThresholdOverride(std::nullopt);
          Displacement::setEnabled(false);
          if(hadReactEnv)
            ::setenv("OPENGOTHIC_TAA_REACTIVE_VIEW", savedReactEnv.c_str(), 1);
          else
            ::unsetenv("OPENGOTHIC_TAA_REACTIVE_VIEW");
          ::Settings::setI("INTERNAL", "taaReactive", savedReactive);
          ::Settings::setI("INTERNAL", "taa", savedTaa);
          }
        } guard65b{::Settings::getI("INTERNAL", "taa"), ::Settings::getI("INTERNAL", "taaReactive")};
      if(const char* e = std::getenv("OPENGOTHIC_TAA_REACTIVE_VIEW")) {
        guard65b.hadReactEnv   = true;
        guard65b.savedReactEnv = e;
        }

      const HairAsset* hairAsset = Resources::loadHairAsset(fx.content / "hair/stage65b.groom");
      require(hairAsset != nullptr, "Stage 6.5b GRM2 hair asset must load");

      const auto* texNeed = Resources::loadMaterialAlbedo("OWN_TREE_NEEDLES.TGA");
      const auto* texAt   = Resources::loadMaterialAlbedo("OWN_ATEST_1S_MAT.TGA");
      require(texNeed != nullptr && texAt != nullptr, "Stage 6.5b textures must load");

      std::vector<Resources::Vertex> trV = {
        {{-28.f, 75.f, 20.f}, {0.f, 0.f, 1.f}, {0.f, 1.f}, 0xFFFFFFFFu},
        {{ 28.f, 75.f, 20.f}, {0.f, 0.f, 1.f}, {1.f, 1.f}, 0xFFFFFFFFu},
        {{ 28.f, 130.f, 20.f},{0.f, 0.f, 1.f}, {1.f, 0.f}, 0xFFFFFFFFu},
        {{-28.f, 130.f, 20.f},{0.f, 0.f, 1.f}, {0.f, 0.f}, 0xFFFFFFFFu},
        };
      std::vector<uint32_t> trI = {0u, 2u, 1u, 0u, 3u, 2u};
      Material trMat;
      trMat.alpha        = Material::Transparent;
      trMat.tex          = texAt;
      trMat.frames       = {texAt, texAt};
      trMat.texAniFPSInv = 250u;
      ProtoMesh trMesh(trMat, std::move(trV), std::move(trI));

      auto runReactiveParity = [&](bool withHair, bool reactiveViewOn) -> std::pair<double, int> {
        ::setenv("OPENGOTHIC_TAA_REACTIVE_VIEW", reactiveViewOn ? "1" : "0", 1);
        ::Settings::setI("INTERNAL", "taaReactive", 1); // triggers Renderer::setupSettings()

        WorldView rView(std::pair{Tempest::Vec3{-1000, -200, -1000}, Tempest::Vec3{1000, 600, 1000}}, "REACTIVE65B.ZEN");
        auto bgProp = rView.addStaticView("OWN_STANDALONE.3DS");
        bgProp.setObjMatrix(Tempest::Matrix4x4::mkIdentity());
        auto trItem = rView.addStaticView(&trMesh, true);
        trItem.setObjMatrix(Tempest::Matrix4x4::mkIdentity());

        HairRenderer::Item hairItem;
        if(withHair) {
          hairItem = rView.addHair(hairAsset);
          require(!hairItem.isEmpty(), "Stage 6.5b addHair must succeed");
          }

        auto renderSeq = [&](bool batchOn) -> Tempest::Pixmap {
          EncodeBatchOpt::setBatchOverride(batchOn);
          VisBuffer::setEnabledOverride(true);
          Displacement::setEnabled(false);
          services.game.view  = &rView;
          services.game.time  = 12 * 3600 * 1000;
          services.game.ticks = 60000u;
          camera.setPosition({0.f, 100.f, 140.f});
          camera.setAngles({0.f, -90.f});
          renderer.onWorldChanged();
          renderer.resetTemporal();

          for(int f = 0; f < 4; ++f) {
            if(withHair) {
              Tempest::Matrix4x4 hm = Tempest::Matrix4x4::mkIdentity();
              hm.translate(float(f) * 2.5f, 100.f, 35.f);
              hairItem.setObjMatrix(hm);
              }
            const auto fId = uint8_t((step++) % Resources::MaxFramesInFlight);
            Resources::resetRecycled(fId);
            Resources::updateTextures(nullptr);
            services.game.ticks = 60000u + uint64_t(f) * 16u;
            Tempest::CommandBuffer cmd;
            {
              auto enc = cmd.startEncoding(device);
              renderer.draw(frame, enc, fId, rView, camera);
            }
            device.submit(cmd).wait();
            if(withHair && f == 0)
              require(rView.hasOitHair() == HairRenderer::oitEnabled(),
                      "WorldView::hasOitHair must reflect active HairOIT draws");
            }
          auto pix = device.readPixels(frame);
          if(pix.format() != Tempest::TextureFormat::RGBA8)
            pix = Tempest::Pixmap(pix, Tempest::TextureFormat::RGBA8);
          device.waitIdle();
          return pix;
          };

        const auto imgOn  = renderSeq(true);
        const auto imgOff = renderSeq(false);
        if(reactiveViewOn) {
          // Reactive view writes bright non-zero mask pixels from Transparent / moving OIT hair.
          const auto* px = reinterpret_cast<const uint8_t*>(imgOn.data());
          int nonZero = 0;
          for(size_t i = 0u; i < size_t(imgOn.w()) * imgOn.h(); ++i)
            if(px[i * 4u] > 4u || px[i * 4u + 1u] > 4u || px[i * 4u + 2u] > 4u)
              ++nonZero;
          require(nonZero > 50, "Stage 6.5b reactive view must render non-zero reactive mask pixels");
          }
        int maxD = 0;
        const double mae = imageMae(imgOn, imgOff, 0, 0, 256, 256, maxD);
        return {mae, maxD};
        };

      const auto [noHairColorMae, noHairColorMax] = runReactiveParity(false, false);
      const auto [noHairReactMae, noHairReactMax] = runReactiveParity(false, true);
      const auto [hairColorMae,   hairColorMax]   = runReactiveParity(true,  false);
      const auto [hairReactMae,   hairReactMax]   = runReactiveParity(true,  true);
      std::cout << "GPU Stage 6.5b Reactive-clear elision parity: "
                << "noHairColor=" << noHairColorMae << "/" << noHairColorMax
                << " noHairReact=" << noHairReactMae << "/" << noHairReactMax
                << " hairColor=" << hairColorMae << "/" << hairColorMax
                << " hairReact=" << hairReactMae << "/" << hairReactMax << "\n";
      require(noHairColorMae == 0.0 && noHairColorMax == 0 &&
              noHairReactMae == 0.0 && noHairReactMax == 0 &&
              hairColorMae   == 0.0 && hairColorMax   == 0 &&
              hairReactMae   == 0.0 && hairReactMax   == 0,
              "Stage 6.5b Reactive-clear elision (hasOitHair=false/true) must match legacy with MAE=0, max=0");

      ::unsetenv("OPENGOTHIC_TAA_REACTIVE_VIEW");
      ::Settings::setI("INTERNAL", "taaReactive", guard65b.savedReactive);

      // 6.5b-2: VisBuffer-Disp-SW elision parity (dispActive=true with swThreshold=0 vs 64 px).
      {
        WorldView dispView65(std::pair{Tempest::Vec3{-1000, -100, -1000}, Tempest::Vec3{1000, 500, 1000}}, "DISP65B.ZEN");
        auto dispItem = dispView65.addStaticView("OWN_DISP_BLOCK.3DS");
        dispItem.setObjMatrix(Tempest::Matrix4x4::mkIdentity());
        services.game.view = &dispView65;

        auto renderDispBatch = [&](bool batchOn, float swPx) -> Tempest::Pixmap {
          EncodeBatchOpt::setBatchOverride(batchOn);
          VisBuffer::setEnabledOverride(true);
          VisBuffer::setSwThresholdOverride(swPx);
          Displacement::setEnabled(true);
          Displacement::setTargetPx(1.75f);
          camera.setPosition({0.f, 100.f, 360.f});
          camera.setAngles({0.f, -90.f});
          services.game.time  = 12 * 3600 * 1000;
          services.game.ticks = 42000u;
          renderer.onWorldChanged();
          renderer.resetTemporal();
          for(int f = 0; f < 4; ++f) {
            const auto fId = uint8_t((step++) % Resources::MaxFramesInFlight);
            Resources::resetRecycled(fId);
            Resources::updateTextures(nullptr);
            services.game.ticks = 42000u + uint64_t(f) * 16u;
            Tempest::CommandBuffer cmd;
            {
              auto enc = cmd.startEncoding(device);
              renderer.draw(frame, enc, fId, dispView65, camera);
            }
            device.submit(cmd).wait();
            }
          auto pix = device.readPixels(frame);
          if(pix.format() != Tempest::TextureFormat::RGBA8)
            pix = Tempest::Pixmap(pix, Tempest::TextureFormat::RGBA8);
          device.waitIdle();
          return pix;
          };

        (void)renderDispBatch(true, 0.f);
        ::usleep(30000);
        const auto dHwOn  = renderDispBatch(true,  0.f);
        const auto dHwOff = renderDispBatch(false, 0.f);
        const auto dSwOn  = renderDispBatch(true,  64.f);
        const auto dSwOff = renderDispBatch(false, 64.f);
        int maxDispHw = 0, maxDispSw = 0;
        const double maeDispHw = imageMae(dHwOn, dHwOff, 0, 0, 256, 256, maxDispHw);
        const double maeDispSw = imageMae(dSwOn, dSwOff, 0, 0, 256, 256, maxDispSw);
        std::cout << "GPU Stage 6.5b VisBuffer-Disp-SW parity: sw0Mae=" << maeDispHw << "/" << maxDispHw
                  << " sw64Mae=" << maeDispSw << "/" << maxDispSw << "\n";
        require(maeDispHw == 0.0 && maxDispHw == 0 && maeDispSw == 0.0 && maxDispSw == 0,
                "Stage 6.5b VisBuffer-Disp-SW elision must match legacy with MAE=0, max=0");
        Displacement::setEnabled(false);
        VisBuffer::setSwThresholdOverride(std::nullopt);
        VisBuffer::setEnabledOverride(std::nullopt);
      }

      // 6.5b-3: Fused vsm_cache_reset.comp bit-exact parity vs legacy visClear + copyBuf.
      if(Shaders::isVsmSupported()) {
        const auto& shaders65 = Shaders::inst();
        require(!shaders65.vsmCacheReset.isEmpty(),
                "Stage 6.5b vsm_cache_reset.comp pipeline must compile cleanly");

        constexpr uint32_t PageCount    = 16u;
        constexpr uint32_t PageVec4     = PageCount / 4u;
        const size_t rawDirtyBytes      = shaders65.visClear.sizeofBuffer(0, VsmCache::MaxPhysicalPages);
        const size_t alignedDirtyBytes  = (rawDirtyBytes + 15u) & ~size_t(15u);
        const uint32_t dirtyVec4        = uint32_t(alignedDirtyBytes / 16u);
        const size_t omniMetaBytes      = size_t(VsmCache::OmniTotalSlots) * 4u * sizeof(uint32_t);
        const size_t cacheDrawBytes     = size_t(VsmCache::CacheDrawWords) * sizeof(uint32_t);
        const size_t frameTileBytes     = size_t(PageCount) * sizeof(uint32_t);
        const size_t cacheAllocBytes    = 2u * sizeof(uint32_t);

        const uint32_t cacheDrawDefaults[VsmCache::CacheDrawWords] = {
          6u, 0u, 0u, 0u,
          0u, 1u, 1u, 0u,
          0u, 0u, 0u, 0u,
          0u, 0u, 0u, 0u,
          0u, 1u, 1u, 0u,
          0u, 1u, 1u, 0u,
          0u, 1u, 1u, 0u,
          };
        const std::vector<uint32_t> frameTileDefaults(PageCount, 0xFFFFFFFFu);
        const uint32_t cacheAllocZero[2] = {0u, 0u};

        const auto cacheDrawZeroSrc = device.ssbo(cacheDrawDefaults, cacheDrawBytes);
        const auto frameTileZeroSrc = device.ssbo(frameTileDefaults.data(), frameTileBytes);
        const auto cacheAllocZeroSrc = device.ssbo(cacheAllocZero, cacheAllocBytes);

        for(bool clearConditional : {false, true}) {
          auto makePoisoned = [&](size_t bytes) {
            std::vector<uint32_t> p(bytes / sizeof(uint32_t), 0xA55A5AA5u);
            return device.ssbo(p.data(), bytes);
            };
          auto runReset = [&](bool fused) {
            auto bDirty = makePoisoned(alignedDirtyBytes);
            auto bOmni  = makePoisoned(omniMetaBytes);
            auto bDraw  = makePoisoned(cacheDrawBytes);
            auto bTile  = makePoisoned(frameTileBytes);
            auto bAlloc = makePoisoned(cacheAllocBytes);

            auto cmd = device.commandBuffer();
            {
              auto enc = cmd.startEncoding(device);
              enc.setFramebuffer({});
              if(fused) {
                struct CacheResetPush {
                  uint32_t dirtyVec4, pageVec4, omniMetaVec4, clearOmniMeta;
                  uint32_t clearCacheAlloc, pad0, pad1, pad2;
                  } push = {
                  dirtyVec4, PageVec4, VsmCache::OmniTotalSlots,
                  clearConditional ? 1u : 0u, clearConditional ? 1u : 0u, 0u, 0u, 0u,
                  };
                const uint32_t maxVec4 = std::max({dirtyVec4, PageVec4, clearConditional ? VsmCache::OmniTotalSlots : 0u, 1u});
                const uint32_t groups  = (maxVec4 + 63u) / 64u;
                enc.setBinding(0, bDirty);
                enc.setBinding(1, bOmni);
                enc.setBinding(2, bDraw);
                enc.setBinding(3, bTile);
                enc.setBinding(4, bAlloc);
                enc.setPushData(push);
                enc.setPipeline(shaders65.vsmCacheReset);
                enc.dispatch(groups);
                } else {
                enc.setBinding(0, bDirty);
                enc.setPushData(&dirtyVec4, sizeof(dirtyVec4));
                enc.setPipeline(shaders65.visClear);
                enc.dispatchThreads(dirtyVec4);
                if(clearConditional) {
                  const uint32_t metaVec4 = VsmCache::OmniTotalSlots;
                  enc.setBinding(0, bOmni);
                  enc.setPushData(&metaVec4, sizeof(metaVec4));
                  enc.setPipeline(shaders65.visClear);
                  enc.dispatchThreads(metaVec4);
                  }
                enc.setBinding(0, bDraw);
                enc.setBinding(1, cacheDrawZeroSrc);
                enc.setPipeline(shaders65.copyBuf);
                enc.dispatchThreads(VsmCache::CacheDrawWords);
                enc.setBinding(0, bTile);
                enc.setBinding(1, frameTileZeroSrc);
                enc.setPipeline(shaders65.copyBuf);
                enc.dispatchThreads(PageCount);
                if(clearConditional) {
                  enc.setBinding(0, bAlloc);
                  enc.setBinding(1, cacheAllocZeroSrc);
                  enc.setPipeline(shaders65.copyBuf);
                  enc.dispatchThreads(2u);
                  }
                }
            }
            device.submit(cmd).wait();

            auto readVec = [&](const Tempest::StorageBuffer& s, size_t bytes) {
              std::vector<uint32_t> out(bytes / sizeof(uint32_t), 0u);
              device.readBytes(s, out.data(), bytes);
              return out;
              };
            return std::tuple{
              readVec(bDirty, alignedDirtyBytes),
              readVec(bOmni,  omniMetaBytes),
              readVec(bDraw,  cacheDrawBytes),
              readVec(bTile,  frameTileBytes),
              readVec(bAlloc, cacheAllocBytes),
              };
            };

          const auto [fDirty, fOmni, fDraw, fTile, fAlloc] = runReset(true);
          const auto [lDirty, lOmni, lDraw, lTile, lAlloc] = runReset(false);
          require(fDirty == lDirty && fOmni == lOmni && fDraw == lDraw && fTile == lTile && fAlloc == lAlloc,
                  "Stage 6.5b fused vsm_cache_reset.comp must match legacy visClear+copyBuf bit-for-bit");
          }
        std::cout << "GPU Stage 6.5b fused vsm_cache_reset.comp parity (conditional off/on): OK\n";
      }

      // Stage 7.1c: DirectSunLight-VSM same-page fast-path + 5-tap penumbra early-out parity on live Renderer.
      {
        services.game.time  = 12 * 3600 * 1000;
        services.game.ticks = 5000u;
        WorldView vsmView(std::pair{Tempest::Vec3{-5000, -500, -5000}, Tempest::Vec3{5000, 5000, 5000}}, "P71C_VSM.ZEN");
        auto floorIt = vsmView.addStaticView("OWN_OCCLUDER_BOX.3DS");
        Tempest::Matrix4x4 floorM = Tempest::Matrix4x4::mkIdentity();
        floorM.translate(0.f, -120.f, 0.f);
        floorM.scale(14.f, 0.3f, 14.f);
        floorIt.setObjMatrix(floorM);
        auto pillarIt = vsmView.addStaticView("OWN_OCCLUDER_BOX.3DS");
        Tempest::Matrix4x4 pillarM = Tempest::Matrix4x4::mkIdentity();
        pillarM.translate(-40.f, 40.f, 20.f);
        pillarM.scale(0.8f, 3.0f, 0.8f);
        pillarIt.setObjMatrix(pillarM);
        auto treeIt = vsmView.addStaticView("OWN_ATEST_2S.3DS");
        Tempest::Matrix4x4 treeM = Tempest::Matrix4x4::mkIdentity();
        treeM.translate(60.f, 0.f, 0.f);
        treeIt.setObjMatrix(treeM);

        auto renderVsmSun = [&]() -> Tempest::Pixmap {
          services.game.view = &vsmView;
          camera.setPosition({0.f, 240.f, 520.f});
          camera.setAngles({22.f, -90.f});
          renderer.onWorldChanged();
          renderer.resetTemporal();
          for(int i = 0; i < 6; ++i) {
            const auto fId = uint8_t((step++) % Resources::MaxFramesInFlight);
            Resources::resetRecycled(fId);
            Resources::updateTextures(nullptr);
            services.game.ticks = 5000u + uint64_t(i) * 16u;
            Tempest::CommandBuffer cmd;
            {
              auto enc = cmd.startEncoding(device);
              renderer.draw(frame, enc, fId, vsmView, camera);
            }
            device.submit(cmd).wait();
            }
          auto pix = device.readPixels(frame);
          if(pix.format() != Tempest::TextureFormat::RGBA8)
            pix = Tempest::Pixmap(pix, Tempest::TextureFormat::RGBA8);
          device.waitIdle();
          return pix;
          };

        const auto vsmOn = renderVsmSun();
        vsmView.sceneGlobals().useFullSunFilterForTest();
        const auto vsmOff = renderVsmSun();
        int maxVsmDiff = 0;
        const double maeVsm = imageMae(vsmOn, vsmOff, 0, 0, 256, 256, maxVsmDiff);
        std::cout << "GPU Stage 7.1c DirectSunLight-VSM early-out parity: mae=" << maeVsm
                  << "/255 (max=" << maxVsmDiff << ")\n";
        require(maeVsm <= 0.15, "Stage 7.1c DirectSunLight-VSM early-out must match full 16-tap VSM within 0.15/255 MAE");
      }

      // Stage 7.1d: MotionBlur-gather adaptive tapPairs parity (still=exact, slow=smooth, fast=exact).
      {
        const auto& shaders71 = Shaders::inst();
        require(!shaders71.motionBlurGather.isEmpty(), "Stage 7.1d motion_blur_gather pipeline must compile");
        constexpr uint32_t MW = 64u, MH = 64u;
        Tempest::Pixmap hdrPm(MW, MH, Tempest::TextureFormat::RGBA16F);
        Tempest::Pixmap velPm(MW, MH, Tempest::TextureFormat::RG16F);
        Tempest::Pixmap tilePm(4u, 4u, Tempest::TextureFormat::RG16F);
        Tempest::Pixmap depthPm(MW, MH, Tempest::TextureFormat::R32F);
        auto f2h = [](float f) -> uint16_t {
          uint32_t x = 0u;
          std::memcpy(&x, &f, 4u);
          const uint32_t s = (x >> 16u) & 0x8000u;
          const int32_t  e = int32_t((x >> 23u) & 0xFFu) - 127 + 15;
          const uint32_t m = x & 0x7FFFFFu;
          if(e <= 0) return uint16_t(s);
          if(e >= 31) return uint16_t(s | 0x7C00u);
          return uint16_t(s | (uint32_t(e) << 10u) | (m >> 13u));
          };
        auto h2f = [](uint16_t h) -> float {
          const uint32_t s = uint32_t(h & 0x8000u) << 16u;
          const uint32_t e = (h >> 10u) & 0x1Fu;
          const uint32_t m = h & 0x3FFu;
          uint32_t x = 0u;
          if(e == 0u) x = s;
          else if(e == 31u) x = s | 0x7F800000u | (m << 13u);
          else x = s | ((e + 112u) << 23u) | (m << 13u);
          float f = 0.f;
          std::memcpy(&f, &x, 4u);
          return f;
          };
        auto* hd = static_cast<uint16_t*>(hdrPm.data());
        auto* vd = static_cast<uint16_t*>(velPm.data());
        auto* td = static_cast<uint16_t*>(tilePm.data());
        auto* zd = static_cast<float*>(depthPm.data());
        for(uint32_t y = 0u; y < MH; ++y) {
          for(uint32_t x = 0u; x < MW; ++x) {
            const size_t i = size_t(y) * MW + x;
            // Smooth horizontal gradient + gentle vertical stripe (low-frequency bandlimited signal)
            const float r = 0.2f + 0.6f * (float(x) / float(MW));
            const float g = 0.3f + 0.4f * (float(y) / float(MH));
            const float b = 0.4f + 0.2f * std::sin(float(x) * 0.25f);
            hd[i * 4u + 0u] = f2h(r); hd[i * 4u + 1u] = f2h(g);
            hd[i * 4u + 2u] = f2h(b); hd[i * 4u + 3u] = f2h(1.f);
            // 3 bands by row: y<16 still (0 px), 16<=y<48 slow pan (2.0 px), y>=48 fast pan (16.0 px)
            const float spd = (y < 16u) ? 0.f : ((y < 48u) ? 2.0f : 16.0f);
            vd[i * 2u + 0u] = f2h(spd); vd[i * 2u + 1u] = f2h(0.f);
            zd[i] = 0.5f;
            }
          }
        for(uint32_t ty = 0u; ty < 4u; ++ty) {
          const float spd = (ty == 0u) ? 0.f : ((ty < 3u) ? 2.0f : 16.0f);
          for(uint32_t tx = 0u; tx < 4u; ++tx) {
            const size_t ti = size_t(ty) * 4u + tx;
            td[ti * 2u + 0u] = f2h(spd); td[ti * 2u + 1u] = f2h(0.f);
            }
          }
        const auto hdrTex   = device.texture(hdrPm, false);
        const auto velTex   = device.texture(velPm, false);
        const auto tileTex  = device.texture(tilePm, false);
        const auto depthTex = device.texture(depthPm, false);
        auto mbOut = device.attachment(Tempest::TextureFormat::RGBA16F, MW, MH);

        SceneGlobals mbScene;
        mbScene.setResolution(MW, MH);
        {
          Tempest::Matrix4x4 sh[2] = {Tempest::Matrix4x4::mkIdentity(), Tempest::Matrix4x4::mkIdentity()};
          mbScene.setViewProject(Tempest::Matrix4x4::mkIdentity(), camera.projective(), 10.f, 10000.f, sh);
        }
        mbScene.commitUbo(0u);
        {
          auto prepCmd = device.commandBuffer();
          {
            auto enc = prepCmd.startEncoding(device);
            mbScene.prepareGlobals(enc, 0u);
          }
          device.submit(prepCmd).wait();
        }

        auto runMbGather = [&](bool adaptive) -> Tempest::Pixmap {
          MotionBlur::GatherPush gp;
          gp.invOutW       = 1.f / float(MW);
          gp.invOutH       = 1.f / float(MH);
          gp.rcasSharpness = 0.f;
          gp.maxRadiusPx   = 20.f;
          gp.tilePx        = 16;
          if(!adaptive)
            gp.flags = 0;
          auto cmd = device.commandBuffer();
          {
            auto enc = cmd.startEncoding(device);
            enc.setFramebuffer({{mbOut, Tempest::Discard, Tempest::Preserve}});
            enc.setBinding(0, mbScene.uboGlobal[SceneGlobals::V_Main]);
            enc.setBinding(1, hdrTex,   Tempest::Sampler::bilinear(Tempest::ClampMode::ClampToEdge));
            enc.setBinding(2, velTex,   Tempest::Sampler::nearest(Tempest::ClampMode::ClampToEdge));
            enc.setBinding(3, tileTex,  Tempest::Sampler::nearest(Tempest::ClampMode::ClampToEdge));
            enc.setBinding(4, depthTex, Tempest::Sampler::nearest(Tempest::ClampMode::ClampToEdge));
            enc.setPushData(gp);
            enc.setPipeline(shaders71.motionBlurGather);
            enc.draw(nullptr, 0u, 3u);
          }
          device.submit(cmd).wait();
          return device.readPixels(mbOut);
          };

        const auto mbAdp = runMbGather(true);
        const auto mbFix = runMbGather(false);
        const auto* ad   = static_cast<const uint16_t*>(mbAdp.data());
        const auto* fd   = static_cast<const uint16_t*>(mbFix.data());
        double stillMax = 0.0, slowSum = 0.0, fastMax = 0.0;
        size_t slowCnt  = 0u;
        for(uint32_t y = 0u; y < MH; ++y) {
          for(uint32_t x = 0u; x < MW; ++x) {
            const size_t o = (size_t(y) * MW + x) * 4u;
            for(size_t c = 0u; c < 3u; ++c) {
              const float a = h2f(ad[o + c]);
              const float f = h2f(fd[o + c]);
              require(std::isfinite(a) && std::isfinite(f), "Stage 7.1d MotionBlur output must have zero NaN/Inf");
              const double d = std::abs(double(a) - double(f));
              if(y < 12u)
                stillMax = std::max(stillMax, d);
              else if(y >= 20u && y < 44u) {
                slowSum += d;
                ++slowCnt;
                } else if(y >= 52u)
                fastMax = std::max(fastMax, d);
              }
            }
          }
        const double slowMae = (slowCnt > 0u) ? (slowSum / double(slowCnt)) : 0.0;
        std::cout << "GPU Stage 7.1d MotionBlur adaptive parity: stillMax=" << (stillMax * 255.0)
                  << " slowMae=" << (slowMae * 255.0) << "/255 fastMax=" << (fastMax * 255.0) << "\n";
        require(stillMax == 0.0 && fastMax == 0.0 && slowMae <= 0.5 / 255.0,
                "Stage 7.1d MotionBlur adaptive must be exact on still/fast pixels and <= 0.5/255 MAE on slow pans");
      }

      services.game.time  = savedTime65b;
      services.game.ticks = savedTicks65b;
      services.game.view  = &view;
      camera.setAngles({0.f, -90.f});
      renderer.onWorldChanged();
      device.waitIdle();
    }
}

}
