#include "mesh_impostor_test_common.h"

#include "camera.h"
#include "resources.h"
#include "shader.h"
#include "graphics/drawbuckets.h"
#include "graphics/globalsopt.h"
#include "graphics/reflections.h"
#include "graphics/rtscene.h"
#include "graphics/sceneglobals.h"
#include "graphics/shaders.h"
#include "graphics/vsmcache.h"
#include "graphics/worldview.h"

#include <Tempest/AbstractGraphicsApi>
#include <Tempest/Attachment>
#include <Tempest/CommandBuffer>
#include <Tempest/ComputePipeline>
#include <Tempest/Device>
#include <Tempest/Fence>
#include <Tempest/Matrix4x4>
#include <Tempest/Pixmap>
#include <Tempest/Point>
#include <Tempest/RenderPipeline>
#include <Tempest/RenderState>
#include <Tempest/Shader>
#include <Tempest/Size>
#include <Tempest/StorageBuffer>
#include <Tempest/StorageImage>
#include <Tempest/Texture2d>
#include <Tempest/Vec>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <iterator>
#include <optional>
#include <vector>

namespace mesh_impostor_test {

void runGpuReflVsmTests(GpuTestContext& ctx) {
  auto& device = ctx.device;
  auto& view   = ctx.view;
  auto& camera = ctx.camera;

    // Stage 6.4 GPU contracts:
    //   6.4a Half-res water & PBR reflections parity (0 NaN/Inf, 0 shoreline/non-reflective bleed, MAE <= 0.5/255)
    //   6.4b VSM empty skip (dirty==0 -> indirect X==0 + 0-group dispatchIndirect on Metal/Vulkan, dirty>0 -> non-zero)
    //   6.4c Update globals batching (copy_globals.comp vs 5x copyBuf + visClear odd count -> 0-bit bitwise parity)
    {
      auto& shaders64 = Shaders::inst();
      // 6.4a Half-res water & PBR surface reflections parity (odd 65x33 -> 33x17, TAA=0).
      {
        require(!shaders64.waterReflectionHalf.isEmpty() && !shaders64.waterReflection.isEmpty() &&
                !shaders64.waterReflectionSSRHalf.isEmpty() && !shaders64.waterReflectionTaa.isEmpty() &&
                !shaders64.waterReflectionDown.isEmpty() && !shaders64.waterReflectionApply.isEmpty(),
                "Stage 6.4a water reflection half-res shaders must compile under both MS=1 and MS=0");

        constexpr uint32_t W = 65u, H = 33u;
        const auto hs = Reflections::halfResolution(W, H);
        require(hs.w == 33u && hs.h == 17u, "65x33 half-res reflection buffer must be 33x17");

        Camera cam64;
        cam64.setViewport(W, H);
        cam64.setPosition({0.f, 200.f, 0.f});
        cam64.setAngles({25.f, -90.f});

        SceneGlobals::UboGlobal uboCpu {};
        uboCpu.view              = cam64.view();
        uboCpu.project           = cam64.projective();
        uboCpu.projectInv        = uboCpu.project;
        uboCpu.projectInv.inverse();
        uboCpu.viewProject       = cam64.viewProj();
        uboCpu.viewProjectInv    = uboCpu.viewProject;
        uboCpu.viewProjectInv.inverse();
        uboCpu.viewProjectLwcInv = uboCpu.viewProjectInv;
        uboCpu.camPos            = cam64.originLwc();
        const float zN           = cam64.zNear();
        const float zF           = cam64.zFar();
        uboCpu.clipInfo          = {zN * zF, zN - zF, zF};
        uboCpu.screenRes         = {int32_t(W), int32_t(H)};
        uboCpu.screenResInv      = {1.f / float(W), 1.f / float(H)};
        uboCpu.sunDir            = {0.f, 0.6f, 0.8f};
        uboCpu.GSunIntensity     = 1.f;
        uboCpu.exposure          = 1.f;
        uboCpu.taaFrame          = 0u; // deterministic TAA=0
        const auto uboScene      = device.ssbo(&uboCpu, sizeof(uboCpu));

        // Synthetic 65x33 G-buffer with odd shoreline edges (x=39, y=17) inside 2x2 blocks:
        //   Water: x < 40 || y >= 17 (gbufDiffuse.a = 8/255 = WaterBit, norm = (0,1,0))
        //   Land:  x >= 40 && y < 17 (gbufDiffuse.a = 0, norm = (0,1,0))
        Tempest::Pixmap diffWaterPm(W, H, Tempest::TextureFormat::RGBA8);
        Tempest::Pixmap normPm(W, H, Tempest::TextureFormat::R32U);
        Tempest::Pixmap depthPm(W, H, Tempest::TextureFormat::R32F);
        Tempest::Pixmap sceneOpqPm(W, H, Tempest::TextureFormat::RGBA16F);
        Tempest::Pixmap motionPm(W, H, Tempest::TextureFormat::RG16F);
        Tempest::Pixmap aoPm(W, H, Tempest::TextureFormat::RGBA8);
        Tempest::Pixmap skyPm(16u, 16u, Tempest::TextureFormat::RGBA16F);
        Tempest::Pixmap irrPm(16u, 16u, Tempest::TextureFormat::RGBA16F);

        auto* dwPx   = static_cast<uint8_t*>(diffWaterPm.data());
        auto* nPx    = static_cast<uint32_t*>(normPm.data());
        auto* zPx    = static_cast<float*>(depthPm.data());
        auto* opqPx  = static_cast<uint16_t*>(sceneOpqPm.data());
        auto* motPx  = static_cast<uint16_t*>(motionPm.data());
        auto* skyPx  = static_cast<uint16_t*>(skyPm.data());
        auto* irrPx  = static_cast<uint16_t*>(irrPm.data());
        std::memset(aoPm.data(), 255, aoPm.dataSize());

        const uint32_t normUp = encodeOctaNormal({0.f, 1.f, 0.f});
        auto isWaterPx = [](uint32_t x, uint32_t y) { return x < 40u || y >= 17u; };
        for(uint32_t y = 0u; y < H; ++y) {
          for(uint32_t x = 0u; x < W; ++x) {
            const size_t i  = size_t(y) * W + x;
            const size_t o4 = i * 4u;
            const bool water = isWaterPx(x, y);
            dwPx[o4 + 0] = water ? 70u : 190u;
            dwPx[o4 + 1] = water ? 95u : 110u;
            dwPx[o4 + 2] = water ? 120u : 75u;
            dwPx[o4 + 3] = water ? 8u : 0u; // bit 3 = isGBufWater
            nPx[i]       = normUp;
            zPx[i]       = water ? 0.85f : 0.70f;
            opqPx[o4 + 0] = fp16FromFloat(0.15f);
            opqPx[o4 + 1] = fp16FromFloat(0.20f);
            opqPx[o4 + 2] = fp16FromFloat(0.25f);
            opqPx[o4 + 3] = fp16FromFloat(1.0f);
            motPx[i * 2u + 0] = 0u;
            motPx[i * 2u + 1] = 0u;
            }
          }
        for(uint32_t y = 0u; y < 16u; ++y) {
          for(uint32_t x = 0u; x < 16u; ++x) {
            const size_t o4 = (size_t(y) * 16u + x) * 4u;
            skyPx[o4 + 0] = fp16FromFloat(0.22f + 0.08f * (float(x) / 15.f));
            skyPx[o4 + 1] = fp16FromFloat(0.42f + 0.12f * (float(y) / 15.f));
            skyPx[o4 + 2] = fp16FromFloat(0.80f);
            skyPx[o4 + 3] = fp16FromFloat(1.0f);
            irrPx[o4 + 0] = fp16FromFloat(0.20f);
            irrPx[o4 + 1] = fp16FromFloat(0.30f);
            irrPx[o4 + 2] = fp16FromFloat(0.50f);
            irrPx[o4 + 3] = fp16FromFloat(1.0f);
            }
          }

        const auto gDiffWaterTex = device.texture(diffWaterPm, false);
        const auto gNormTex      = device.texture(normPm,      false);
        const auto gDepthTex     = device.texture(depthPm,     false);
        const auto sceneOpqTex   = device.texture(sceneOpqPm,  false);
        const auto gMotionTex    = device.texture(motionPm,    false);
        const auto aoTex         = device.texture(aoPm,        false);
        const auto skyTex        = device.texture(skyPm,       false);
        const auto irrTex        = device.texture(irrPm,       false);
        const auto nearestClamp  = Tempest::Sampler::nearest(Tempest::ClampMode::ClampToEdge);
        const auto bilinearClamp = Tempest::Sampler::bilinear(Tempest::ClampMode::ClampToEdge);

        struct TaaPush64 {
          Tempest::Matrix4x4 reproject;
          uint32_t           reset     = 0;
          float              maxWeight = 16.f;
          } taaPush;

        const Tempest::Vec4 sentinel(0.125f, 0.25f, 0.375f, 1.0f);

        auto runWaterMode = [&](bool halfOn) -> Tempest::Pixmap {
          auto rawAtt  = device.attachment(Tempest::TextureFormat::RGBA16F, halfOn ? hs.w : W, halfOn ? hs.h : H);
          const uint32_t rw = halfOn ? hs.w : W, rh = halfOn ? hs.h : H;
          auto hist0   = device.attachment(Tempest::TextureFormat::RGBA16F, rw, rh);
          auto hist1   = device.attachment(Tempest::TextureFormat::RGBA16F, rw, rh);
          auto mip1    = device.attachment(Tempest::TextureFormat::RGBA16F, std::max(rw / 2u, 1u), std::max(rh / 2u, 1u));
          auto mip2    = device.attachment(Tempest::TextureFormat::RGBA16F, std::max(rw / 4u, 1u), std::max(rh / 4u, 1u));
          auto outAtt  = device.attachment(Tempest::TextureFormat::RGBA16F, W, H);

          uint32_t cur = 0u;
          const Tempest::Size rawSz(int(halfOn ? hs.w : W), int(halfOn ? hs.h : H));
          const Tempest::Size fullSz{int(W), int(H)};
          for(uint32_t f = 0u; f < 8u; ++f) {
            const uint32_t phase = f & 3u;
            Reflections::Push rPush{};
            rPush.flags = halfOn ? ((phase & 3u) << Reflections::FlagHalfResPhaseShift) : 0u;

            taaPush.reproject = Tempest::Matrix4x4::mkIdentity();
            taaPush.reset     = (f == 0u ? 1u : 0u) | (halfOn ? (2u | ((phase & 3u) << 2u)) : 0u);

            auto& nextHist = (cur == 0u) ? hist0 : hist1;
            auto& prevHist = (cur == 0u) ? hist1 : hist0;

            auto cmd = device.commandBuffer();
            {
              auto enc = cmd.startEncoding(device);
              enc.setFramebuffer({{rawAtt, Tempest::Vec4(0.f, 0.f, 0.f, 0.f), Tempest::Preserve}});
              enc.setBinding(0,  uboScene);
              enc.setBinding(1,  sceneOpqTex,   bilinearClamp);
              enc.setBinding(2,  gDiffWaterTex, nearestClamp);
              enc.setBinding(3,  gNormTex,      nearestClamp);
              enc.setBinding(4,  gDepthTex,     nearestClamp);
              enc.setBinding(5,  gDepthTex,     nearestClamp);
              enc.setBinding(12, skyTex,        bilinearClamp);
              if(halfOn)
                enc.setPushData(rPush);
              enc.setPipeline(halfOn ? shaders64.waterReflectionHalf : shaders64.waterReflection);
              if(Shaders::options().doMeshShading)
                enc.dispatchMeshThreads(rawSz);
              else
                enc.draw(nullptr, 0u, 3u);

              enc.setFramebuffer({{nextHist, Tempest::Vec4(0.f, 0.f, 0.f, 0.f), Tempest::Preserve}});
              enc.setPushData(taaPush);
              enc.setBinding(0, uboScene);
              enc.setBinding(1, rawAtt,        nearestClamp);
              enc.setBinding(2, gDiffWaterTex, nearestClamp);
              enc.setBinding(3, prevHist,      bilinearClamp);
              enc.setBinding(4, gDepthTex,     nearestClamp);
              enc.setPipeline(halfOn ? shaders64.waterReflectionTaaHalf : shaders64.waterReflectionTaa);
              if(Shaders::options().doMeshShading)
                enc.dispatchMeshThreads(rawSz);
              else
                enc.draw(nullptr, 0u, 3u);

              if(f == 7u) {
                enc.setFramebuffer({{mip1, Tempest::Discard, Tempest::Preserve}});
                enc.setBinding(0, nextHist, nearestClamp);
                enc.setPipeline(shaders64.waterReflectionDown);
                enc.draw(nullptr, 0u, 3u);

                enc.setFramebuffer({{mip2, Tempest::Discard, Tempest::Preserve}});
                enc.setBinding(0, mip1, nearestClamp);
                enc.setPipeline(shaders64.waterReflectionDown);
                enc.draw(nullptr, 0u, 3u);

                enc.setFramebuffer({{outAtt, sentinel, Tempest::Preserve}});
                enc.setBinding(0, uboScene);
                enc.setBinding(1, nextHist,      bilinearClamp);
                enc.setBinding(2, gDiffWaterTex, nearestClamp);
                enc.setBinding(3, gNormTex,      nearestClamp);
                enc.setBinding(4, gDepthTex,     nearestClamp);
                enc.setBinding(5, rawAtt,        nearestClamp);
                enc.setBinding(6, mip1,          bilinearClamp);
                enc.setBinding(7, mip2,          bilinearClamp);
                enc.setPipeline(shaders64.waterReflectionApply);
                if(Shaders::options().doMeshShading)
                  enc.dispatchMeshThreads(fullSz);
                else
                  enc.draw(nullptr, 0u, 3u);
                }
            }
            device.submit(cmd).wait();
            cur ^= 1u;
            }
          return device.readPixels(outAtt);
          };

        const auto wHalf = runWaterMode(true);
        const auto wFull = runWaterMode(false);
        const auto* whd  = static_cast<const uint16_t*>(wHalf.data());
        const auto* wfd  = static_cast<const uint16_t*>(wFull.data());
        double wMaeSum = 0.0, wMaxErr = 0.0;
        size_t wCnt = 0u;
        for(uint32_t y = 0u; y < H; ++y) {
          for(uint32_t x = 0u; x < W; ++x) {
            const size_t o = (size_t(y) * W + x) * 4u;
            float hf[4] = {}, ff[4] = {};
            for(size_t c = 0u; c < 4u; ++c) {
              require(fp16IsFinite(whd[o + c]) && fp16IsFinite(wfd[o + c]),
                      "Stage 6.4a water reflections must contain zero NaN/Inf");
              hf[c] = fp16ToFloat(whd[o + c]);
              ff[c] = fp16ToFloat(wfd[o + c]);
              }
            if(!isWaterPx(x, y)) {
              require(std::abs(hf[0] - sentinel.x) < 1e-3f &&
                      std::abs(hf[1] - sentinel.y) < 1e-3f &&
                      std::abs(hf[2] - sentinel.z) < 1e-3f,
                      "Stage 6.4a half-res water reflections must not bleed onto non-water shoreline pixels");
              } else {
              for(size_t c = 0u; c < 3u; ++c) {
                const double e = std::abs(double(hf[c]) - double(ff[c]));
                wMaeSum += e;
                wMaxErr = std::max(wMaxErr, e);
                ++wCnt;
                }
              }
            }
          }
        const double wMae = wCnt > 0u ? (wMaeSum / double(wCnt)) : 0.0;
        std::cout << "GPU Stage 6.4a water reflections half-res parity (65x33 -> 33x17): mae="
                  << (wMae * 255.0) << "/255 (max=" << (wMaxErr * 255.0) << "/255)\n";
        require(wMae <= 0.5 / 255.0,
                "Stage 6.4a half-res water reflections must converge within 0.5/255 MAE of full-res");

        // Also verify PBR SurfaceRefl half-res (roughness=0.05 mirror & roughness=0.25 glossy + non-reflective mask).
        const auto& devProps = device.properties();
        if(!shaders64.surfaceReflectionRTNoGiHalf.isEmpty() ||
           (devProps.raytracing.rayQuery && devProps.descriptors.nonUniformIndexing)) {
          auto makeReflPso = [&](const char* fsName, const char* msName, bool additive) {
            Tempest::RenderState st;
            st.setZTestMode(Tempest::RenderState::ZTestMode::LEqual);
            st.setZWriteEnabled(false);
            if(additive) {
              st.setBlendSource(Tempest::RenderState::BlendMode::One);
              st.setBlendDest  (Tempest::RenderState::BlendMode::One);
              }
            auto fsh = GothicShader::get(fsName);
            require(fsh.data != nullptr && fsh.len > 0, fsName);
            auto fs = device.shader(fsh.data, fsh.len);
            if(Shaders::options().doMeshShading) {
              auto msh = GothicShader::get(msName);
              require(msh.data != nullptr && msh.len > 0, msName);
              return device.pipeline(st, Tempest::Shader(), device.shader(msh.data, msh.len), fs);
              }
            auto vsh = GothicShader::get("triangle.vert.sprv");
            require(vsh.data != nullptr && vsh.len > 0, "triangle.vert.sprv");
            return device.pipeline(Tempest::Triangles, st, device.shader(vsh.data, vsh.len), fs);
            };
          Tempest::RenderPipeline ownHalf, ownFull, ownTaa, ownApply;
          const Tempest::RenderPipeline* pHalf  = &shaders64.surfaceReflectionRTNoGiHalf;
          const Tempest::RenderPipeline* pFull  = &shaders64.surfaceReflectionRTNoGi;
          const Tempest::RenderPipeline* pTaa   = &shaders64.surfaceReflectionTaa;
          const Tempest::RenderPipeline* pApply = &shaders64.surfaceReflectionApply;
          if(pHalf->isEmpty()) {
            ownHalf  = makeReflPso("surface_reflection_rt_nogi_half.frag.sprv", "surface_reflection_half.mesh.sprv", false);
            ownFull  = makeReflPso("surface_reflection_rt_nogi.frag.sprv",      "surface_reflection.mesh.sprv",      false);
            ownTaa   = makeReflPso("surface_reflection_taa.frag.sprv",          "surface_reflection.mesh.sprv",      false);
            ownApply = makeReflPso("surface_reflection_apply.frag.sprv",        "surface_reflection.mesh.sprv",      true);
            pHalf  = &ownHalf;
            pFull  = &ownFull;
            pTaa   = &ownTaa;
            pApply = &ownApply;
            }

          Tempest::Pixmap diffSurfPm(W, H, Tempest::TextureFormat::RGBA8);
          Tempest::Pixmap ormSurfPm(W, H, Tempest::TextureFormat::RGBA8);
          Tempest::Pixmap depthSurfPm(W, H, Tempest::TextureFormat::R32F);
          auto* dsPx = static_cast<uint8_t*>(diffSurfPm.data());
          auto* osPx = static_cast<uint8_t*>(ormSurfPm.data());
          auto* zsPx = static_cast<float*>(depthSurfPm.data());
          auto surfClass = [](uint32_t x) -> int {
            if(x < 21u) return 0; // mirror (r = 0.05)
            if(x < 43u) return 1; // glossy (r = 0.25)
            return 2;             // non-reflective matte / sky
            };
          for(uint32_t y = 0u; y < H; ++y) {
            for(uint32_t x = 0u; x < W; ++x) {
              const size_t i  = size_t(y) * W + x;
              const size_t o4 = i * 4u;
              const int cls   = surfClass(x);
              dsPx[o4 + 0] = 200u; dsPx[o4 + 1] = 200u; dsPx[o4 + 2] = 200u; dsPx[o4 + 3] = 0u;
              osPx[o4 + 0] = 255u;
              osPx[o4 + 1] = (cls == 0) ? 13u : ((cls == 1) ? 64u : 242u); // r=0.05, 0.25, 0.95
              osPx[o4 + 2] = (cls < 2) ? 255u : 0u;                         // metallic=1 vs 0
              osPx[o4 + 3] = 255u;                                          // own material
              zsPx[i]      = (x >= 55u) ? 1.0f : 0.85f;
              }
            }
          const auto gDiffSurfTex  = device.texture(diffSurfPm,  false);
          const auto gOrmSurfTex   = device.texture(ormSurfPm,   false);
          const auto gDepthSurfTex = device.texture(depthSurfPm, false);

          RtScene localRtScene;
          {
            auto initCmd = device.commandBuffer();
            {
              auto enc = initCmd.startEncoding(device);
              enc.setFramebuffer({});
              localRtScene.commit(enc, 0u);
            }
            device.submit(initCmd).wait();
          }

          auto runSurfMode = [&](bool halfOn) -> Tempest::Pixmap {
            auto rawAtt = device.attachment(Tempest::TextureFormat::RGBA16F, halfOn ? hs.w : W, halfOn ? hs.h : H);
            auto hist0  = device.attachment(Tempest::TextureFormat::RGBA16F, W, H);
            auto hist1  = device.attachment(Tempest::TextureFormat::RGBA16F, W, H);
            auto outAtt = device.attachment(Tempest::TextureFormat::RGBA16F, W, H);

            uint32_t cur = 0u;
            const Tempest::Size rawSz(int(halfOn ? hs.w : W), int(halfOn ? hs.h : H));
            const Tempest::Size fullSz{int(W), int(H)};
            for(uint32_t f = 0u; f < 8u; ++f) {
              const uint32_t phase = f & 3u;
              Reflections::Push rPush{};
              rPush.flags = halfOn ? ((phase & 3u) << Reflections::FlagHalfResPhaseShift) : 0u;
              taaPush.reproject = Tempest::Matrix4x4::mkIdentity();
              taaPush.reset     = (f == 0u ? 1u : 0u) | (halfOn ? (2u | ((phase & 3u) << 2u)) : 0u);

              auto& nextHist = (cur == 0u) ? hist0 : hist1;
              auto& prevHist = (cur == 0u) ? hist1 : hist0;

              auto cmd = device.commandBuffer();
              {
                auto enc = cmd.startEncoding(device);
                enc.setFramebuffer({{rawAtt, Tempest::Vec4(0.f, 0.f, 0.f, 0.f), Tempest::Preserve}});
                enc.setPushData(rPush);
                enc.setBinding(0,  uboScene);
                enc.setBinding(1,  sceneOpqTex,   bilinearClamp);
                enc.setBinding(2,  gDiffSurfTex,  nearestClamp);
                enc.setBinding(3,  gOrmSurfTex,   nearestClamp);
                enc.setBinding(4,  gNormTex,      nearestClamp);
                enc.setBinding(5,  gDepthSurfTex, nearestClamp);
                enc.setBinding(6,  localRtScene.tlas);
                enc.setBinding(7,  Tempest::Sampler::bilinear());
                enc.setBinding(8,  localRtScene.textures());
                enc.setBinding(9,  localRtScene.vbo);
                enc.setBinding(10, localRtScene.ibo);
                enc.setBinding(11, localRtScene.rtDesc);
                enc.setBinding(12, skyTex,        bilinearClamp);
                enc.setBinding(13, irrTex);
                enc.setBinding(18, gDepthSurfTex, nearestClamp);
                enc.setBinding(19, gDepthSurfTex, nearestClamp);
                enc.setPipeline(*(halfOn ? pHalf : pFull));
                if(Shaders::options().doMeshShading)
                  enc.dispatchMeshThreads(rawSz);
                else
                  enc.draw(nullptr, 0u, 3u);

                enc.setFramebuffer({{nextHist, Tempest::Vec4(0.f, 0.f, 0.f, 0.f), Tempest::Preserve}});
                enc.setPushData(taaPush);
                enc.setBinding(0, uboScene);
                enc.setBinding(1, rawAtt,        nearestClamp);
                enc.setBinding(2, gDiffSurfTex,  nearestClamp);
                enc.setBinding(3, gOrmSurfTex,   nearestClamp);
                enc.setBinding(4, gNormTex,      nearestClamp);
                enc.setBinding(5, gDepthSurfTex, nearestClamp);
                enc.setBinding(6, prevHist,      bilinearClamp);
                enc.setBinding(7, gMotionTex,    nearestClamp);
                enc.setPipeline(*pTaa);
                if(Shaders::options().doMeshShading)
                  enc.dispatchMeshThreads(fullSz);
                else
                  enc.draw(nullptr, 0u, 3u);

                if(f == 7u) {
                  enc.setFramebuffer({{outAtt, sentinel, Tempest::Preserve}});
                  enc.setBinding(0, uboScene);
                  enc.setBinding(1, nextHist,      nearestClamp);
                  enc.setBinding(2, gDiffSurfTex,  nearestClamp);
                  enc.setBinding(3, gOrmSurfTex,   nearestClamp);
                  enc.setBinding(4, gNormTex,      nearestClamp);
                  enc.setBinding(5, gDepthSurfTex, nearestClamp);
                  enc.setBinding(6, aoTex,         nearestClamp);
                  enc.setPipeline(*pApply);
                  if(Shaders::options().doMeshShading)
                    enc.dispatchMeshThreads(fullSz);
                  else
                    enc.draw(nullptr, 0u, 3u);
                  }
              }
              device.submit(cmd).wait();
              cur ^= 1u;
              }
            return device.readPixels(outAtt);
            };

          const auto sHalf = runSurfMode(true);
          const auto sFull = runSurfMode(false);
          const auto* shd  = static_cast<const uint16_t*>(sHalf.data());
          const auto* sfd  = static_cast<const uint16_t*>(sFull.data());
          double sMaeSum = 0.0, sMaxErr = 0.0;
          size_t sCnt = 0u;
          for(uint32_t y = 0u; y < H; ++y) {
            for(uint32_t x = 0u; x < W; ++x) {
              const size_t o = (size_t(y) * W + x) * 4u;
              float hf[4] = {}, ff[4] = {};
              for(size_t c = 0u; c < 4u; ++c) {
                require(fp16IsFinite(shd[o + c]) && fp16IsFinite(sfd[o + c]),
                        "Stage 6.4a surface reflections must contain zero NaN/Inf");
                hf[c] = fp16ToFloat(shd[o + c]);
                ff[c] = fp16ToFloat(sfd[o + c]);
                }
              if(surfClass(x) == 2) {
                require(std::abs(hf[0] - sentinel.x) < 1e-3f &&
                        std::abs(hf[1] - sentinel.y) < 1e-3f &&
                        std::abs(hf[2] - sentinel.z) < 1e-3f,
                        "Stage 6.4a half-res surface reflections must not bleed onto non-reflective/sky pixels");
                } else {
                for(size_t c = 0u; c < 3u; ++c) {
                  const double e = std::abs(double(hf[c]) - double(ff[c]));
                  sMaeSum += e;
                  sMaxErr = std::max(sMaxErr, e);
                  ++sCnt;
                  }
                }
              }
            }
          const double sMae = sCnt > 0u ? (sMaeSum / double(sCnt)) : 0.0;
          std::cout << "GPU Stage 6.4a PBR surface reflections half-res parity (r=0.05 & r=0.25): mae="
                    << (sMae * 255.0) << "/255 (max=" << (sMaxErr * 255.0) << "/255)\n";
          require(sMae <= 0.5 / 255.0,
                  "Stage 6.4a half-res PBR surface reflections must converge within 0.5/255 MAE of full-res");
          }

        // Stage 3B GPU contract: 5-mip conservative MIN-depth HZB + HZB-SSR water/surface pipelines + stochastic lamp PSO.
        {
          require(!shaders64.ssrHzbBuild.isEmpty() && !shaders64.ssrHzbMip4.isEmpty() &&
                  !shaders64.surfaceReflectionSSR.isEmpty() && !shaders64.surfaceReflectionSSRHalf.isEmpty() &&
                  !shaders64.surfaceReflectionTaa.isEmpty() && !shaders64.surfaceReflectionApply.isEmpty(),
                  "Stage 3B HZB-SSR compute and surface SSR pipelines must compile cleanly");
          if(Shaders::isVsmSupported()) {
            require(!shaders64.lightsVsmStochastic.isEmpty(),
                    "Stage 3B MegaLights stochastic VSM lamp pipeline must compile cleanly");
            }

          // Build 5-mip min-depth HZB from an odd 65x33 depth texture with one near occluder (z=0.25 at (47, 19)).
          Tempest::Pixmap hzbSrcPm(W, H, Tempest::TextureFormat::R32F);
          auto* hzbSrcPx = static_cast<float*>(hzbSrcPm.data());
          for(uint32_t i = 0u; i < W * H; ++i)
            hzbSrcPx[i] = 0.85f;
          const uint32_t occX = 47u, occY = 19u;
          hzbSrcPx[occY * W + occX] = 0.25f;
          const auto hzbSrcTex = device.texture(hzbSrcPm, false);

          const auto hzbSz = Reflections::hzbSize(W, H); // 48x32 for 65x33
          auto hzbImg = device.image2d(Tempest::TextureFormat::R32F, hzbSz.w, hzbSz.h, true);
          {
            auto cmd = device.commandBuffer();
            {
              auto enc = cmd.startEncoding(device);
              enc.setFramebuffer({});
              enc.setBinding(0, hzbSrcTex, nearestClamp);
              for(uint32_t m = 0u; m < 4u; ++m)
                enc.setBinding(1u + m, hzbImg, nearestClamp, m);
              enc.setPipeline(shaders64.ssrHzbBuild);
              enc.dispatch(size_t(hzbSz.w / 8u), size_t(hzbSz.h / 8u));

              const uint32_t m4W = hzbSz.w >> 4u;
              const uint32_t m4H = hzbSz.h >> 4u;
              enc.setBinding(0, hzbImg, nearestClamp, 3u);
              enc.setBinding(1, hzbImg, nearestClamp, 4u);
              enc.setPipeline(shaders64.ssrHzbMip4);
              enc.dispatch(size_t((m4W + 7u) / 8u), size_t((m4H + 7u) / 8u));
            }
            device.submit(cmd).wait();
          }

          for(uint32_t m = 0u; m <= 4u; ++m) {
            const auto mipPm = device.readPixels(hzbImg, m);
            const auto* mp   = static_cast<const float*>(mipPm.data());
            const uint32_t mw = hzbSz.w >> m;
            const uint32_t ax = occX >> (m + 1u);
            const uint32_t ay = occY >> (m + 1u);
            const float occVal = mp[ay * mw + ax];
            require(std::abs(occVal - 0.25f) < 1e-4f,
                    "Stage 3B min-depth HZB must propagate near occluder z=0.25 conservatively to all mips 0..4");
            const float bgVal = mp[0u]; // top-left cell (0,0) has no occluder
            require(std::abs(bgVal - 0.85f) < 1e-4f,
                    "Stage 3B min-depth HZB unaffected cells must stay at 0.85");
            // Right-most padded column (mip0 x >= 33 -> full-res x >= 66 > W=65) must hold 1.0 (far neutral).
            if(m == 0u) {
              const float padVal = mp[0u * mw + (mw - 1u)];
              require(std::abs(padVal - 1.0f) < 1e-4f,
                      "Stage 3B min-depth HZB padded out-of-bounds texels must be 1.0");
              }
            }

          // Execute waterReflectionSSR + surfaceReflectionSSR with FlagUseHzb and verify finite output.
          auto waterSsrRaw = device.attachment(Tempest::TextureFormat::RGBA16F, W, H);
          auto surfSsrRaw  = device.attachment(Tempest::TextureFormat::RGBA16F, W, H);
          Tempest::Pixmap sDiffPm(W, H, Tempest::TextureFormat::RGBA8);
          Tempest::Pixmap sOrmPm (W, H, Tempest::TextureFormat::RGBA8);
          auto* sdp = static_cast<uint8_t*>(sDiffPm.data());
          auto* sop = static_cast<uint8_t*>(sOrmPm.data());
          for(uint32_t i = 0u; i < W * H; ++i) {
            sdp[i*4+0] = 200u; sdp[i*4+1] = 200u; sdp[i*4+2] = 200u; sdp[i*4+3] = 0u;
            sop[i*4+0] = 255u; sop[i*4+1] = 20u;  sop[i*4+2] = 255u; sop[i*4+3] = 255u;
            }
          const auto sDiffTex = device.texture(sDiffPm, false);
          const auto sOrmTex  = device.texture(sOrmPm,  false);

          Reflections::Push hzbPush{};
          hzbPush.flags = Reflections::FlagUseSsr | Reflections::FlagUseHzb;
          const Tempest::Size fullSz{int(W), int(H)};
          {
            auto cmd = device.commandBuffer();
            {
              auto enc = cmd.startEncoding(device);
              enc.setFramebuffer({{waterSsrRaw, Tempest::Vec4(0.f, 0.f, 0.f, 0.f), Tempest::Preserve}});
              enc.setPushData(hzbPush);
              enc.setBinding(0,  uboScene);
              enc.setBinding(1,  sceneOpqTex,   bilinearClamp);
              enc.setBinding(2,  gDiffWaterTex, nearestClamp);
              enc.setBinding(3,  gNormTex,      nearestClamp);
              enc.setBinding(4,  gDepthTex,     nearestClamp);
              enc.setBinding(5,  hzbSrcTex,     nearestClamp);
              enc.setBinding(12, skyTex,        bilinearClamp);
              enc.setBinding(19, Tempest::textureCast<const Tempest::Texture2d&>(hzbImg), nearestClamp);
              enc.setPipeline(shaders64.waterReflectionSSR);
              if(Shaders::options().doMeshShading)
                enc.dispatchMeshThreads(fullSz);
              else
                enc.draw(nullptr, 0u, 3u);

              enc.setFramebuffer({{surfSsrRaw, Tempest::Vec4(0.f, 0.f, 0.f, 0.f), Tempest::Preserve}});
              enc.setPushData(hzbPush);
              enc.setBinding(0,  uboScene);
              enc.setBinding(1,  sceneOpqTex, bilinearClamp);
              enc.setBinding(2,  sDiffTex,    nearestClamp);
              enc.setBinding(3,  sOrmTex,     nearestClamp);
              enc.setBinding(4,  gNormTex,    nearestClamp);
              enc.setBinding(5,  hzbSrcTex,   nearestClamp);
              enc.setBinding(12, skyTex,      bilinearClamp);
              enc.setBinding(13, irrTex);
              enc.setBinding(18, hzbSrcTex,   nearestClamp);
              enc.setBinding(19, Tempest::textureCast<const Tempest::Texture2d&>(hzbImg), nearestClamp);
              enc.setPipeline(shaders64.surfaceReflectionSSR);
              if(Shaders::options().doMeshShading)
                enc.dispatchMeshThreads(fullSz);
              else
                enc.draw(nullptr, 0u, 3u);
            }
            device.submit(cmd).wait();
          }
          const auto wSsrPm = device.readPixels(waterSsrRaw);
          const auto sSsrPm = device.readPixels(surfSsrRaw);
          const auto* wd    = static_cast<const uint16_t*>(wSsrPm.data());
          const auto* sd    = static_cast<const uint16_t*>(sSsrPm.data());
          size_t surfValidPx = 0u;
          for(uint32_t i = 0u; i < W * H; ++i) {
            for(size_t c = 0u; c < 4u; ++c) {
              require(fp16IsFinite(wd[i * 4u + c]) && fp16IsFinite(sd[i * 4u + c]),
                      "Stage 3B HZB-SSR water and surface outputs must contain zero NaN/Inf");
              }
            if(fp16ToFloat(sd[i * 4u + 3u]) >= 0.5f)
              ++surfValidPx;
            }
          require(surfValidPx == W * H,
                  "Stage 3B surfaceReflectionSSR must shade all reflective PBR pixels on non-RT/Metal GPUs");
          std::cout << "GPU Stage 3B HZB-SSR min-depth pyramid (mips 0..4) + water/surface SSR: PASSED\n";
        }
      }

      // 6.4b VSM Empty Skip GPU Contract (vsmClear -> vsmCacheSync -> vsmOmniCacheSync + 0-group dispatchIndirect).
      if(Shaders::isVsmSupported()) {
        require(!shaders64.vsmClear.isEmpty() && !shaders64.vsmAllocPages.isEmpty() && !shaders64.vsmCacheSync.isEmpty() &&
                !shaders64.vsmOmniCacheSync.isEmpty() && !shaders64.vsmVisibilityPass.isEmpty() &&
                !shaders64.vsmCullMeshlets.isEmpty() && !shaders64.clusterPageCullVsm.isEmpty(),
                "Stage 6.4b VSM compute pipelines must compile cleanly");

        const size_t rawVsmBytes     = shaders64.vsmClear.sizeofBuffer(0, VsmCache::MaxPhysicalPages);
        const size_t alignedVsmBytes = (rawVsmBytes + 15u) & ~size_t(15u);
        const uint32_t dirtyVec4     = uint32_t(alignedVsmBytes / 16u);

        auto pageTbl       = device.image3d(Tempest::TextureFormat::R32U, VsmCache::TableDim, VsmCache::TableDim, VsmCache::TableMips);
        auto pageTblDepth  = device.image3d(Tempest::TextureFormat::R32U, VsmCache::TableDim, VsmCache::TableDim, VsmCache::TableMips);
        auto dbgImg        = device.image2d(Tempest::TextureFormat::R32U, VsmCache::PagePerRow, VsmCache::PagePerRow);
        auto pageList      = device.ssbo(Tempest::Uninitialized, alignedVsmBytes);
        auto dirtyPageList = device.ssbo(Tempest::Uninitialized, alignedVsmBytes);

        const std::vector<uint32_t> tagZeros(size_t(VsmCache::ToroidalCells) * 4u, 0u);
        auto cacheTags     = device.ssbo(tagZeros);
        const std::array<uint32_t, 2> allocZeros = {0u, 0u};
        auto cacheAlloc    = device.ssbo(allocZeros.data(), sizeof(allocZeros));

        const uint32_t cacheZeroData[VsmCache::CacheDrawWords] = {
          6u, 0u, 0u, 0u,
          0u, 1u, 1u, 0u,
          0u, 0u, 0u, 0u,
          0u, 0u, 0u, 0u,
          0u, 1u, 1u, 0u,
          0u, 1u, 1u, 0u,
          0u, 1u, 1u, 0u,
          };
        auto cacheDrawZero = device.ssbo(cacheZeroData, sizeof(cacheZeroData));
        auto cacheDraw     = device.ssbo(Tempest::Uninitialized, sizeof(cacheZeroData));

        auto dirtySlots      = device.ssbo(Tempest::Uninitialized, size_t(VsmCache::MaxPhysicalPages) * sizeof(uint32_t));
        const std::vector<uint32_t> tileUnused(VsmCache::MaxPhysicalPages, 0xFFFFFFFFu);
        auto frameTileStatic = device.ssbo(tileUnused);
        const std::vector<uint32_t> genZeros(VsmCache::MaxPhysicalPages, 0u);
        auto staticTileGen   = device.ssbo(genZeros);

        const std::vector<uint32_t> omniFaceInit(6u, 0xFFFFFFFFu);
        auto omniFaceSlot    = device.ssbo(omniFaceInit);
        const std::vector<uint32_t> omniMetaInit(size_t(VsmCache::OmniTotalSlots) * 4u, 0u);
        auto omniCacheMeta   = device.ssbo(omniMetaInit);
        std::vector<uint32_t> lightEpochsCpu(4u, 0u);
        auto lightEpochs     = device.ssbo(lightEpochsCpu);

        SceneGlobals::UboGlobal uboVsmCpu {};
        auto uboVsm = device.ssbo(&uboVsmCpu, sizeof(uboVsmCpu));
        const std::vector<uint32_t> dummyData(1024u, 0u);
        const auto dummySsbo = device.ssbo(dummyData);

        struct OmniSyncPush64 {
          uint32_t omniWorldEpoch, frameNo, omniCacheOn, lightsTotal;
          uint32_t visGroupsX, visGroupsY, cullGroupsX, pagedGroupsX;
          };

        auto sunPush = [](uint32_t epoch, VsmCache::SyncPush::Phase phase = VsmCache::SyncPush::Sync, uint32_t lo = 0, uint32_t hi = 0) {
          VsmCache::SyncPush p;
          std::fill(std::begin(p.mipEpoch), std::end(p.mipEpoch), epoch);
          p.resetEpoch = epoch;
          p.phase = phase;
          p.lo16 = lo;
          p.hi16 = hi;
          return p;
          };

        auto runVsmSync = [&](VsmCache::SyncPush sun, OmniSyncPush64 op, bool runClear, bool allocate = false) {
          auto cmd = device.commandBuffer();
          {
            auto enc = cmd.startEncoding(device);
            enc.setFramebuffer({});
            if(runClear) {
              enc.setBinding(0, pageList);
              enc.setBinding(1, pageTbl);
              enc.setBinding(2, pageTblDepth);
              enc.setPipeline(shaders64.vsmClear);
              enc.dispatchThreads(VsmCache::TableDim, VsmCache::TableDim, VsmCache::TableMips);
              }
            if(allocate) {
              enc.setBinding(0, pageList);
              enc.setBinding(1, pageTbl);
              enc.setBinding(2, dummySsbo);
              enc.setBinding(3, dirtyPageList); // scratch until the clear below
              enc.setBinding(4, dbgImg);
              enc.setPipeline(shaders64.vsmAllocPages);
              enc.dispatch(1u);
              }
            enc.setBinding(0, dirtyPageList);
            enc.setPushData(&dirtyVec4, sizeof(dirtyVec4));
            enc.setPipeline(shaders64.visClear);
            enc.dispatchThreads(dirtyVec4);

            enc.setBinding(0, cacheDraw);
            enc.setBinding(1, cacheDrawZero);
            enc.setPipeline(shaders64.copyBuf);
            enc.dispatchThreads(VsmCache::CacheDrawWords);

            enc.setBinding(0, uboVsm);
            enc.setBinding(1, pageTbl);
            enc.setBinding(2, cacheTags);
            enc.setBinding(3, cacheAlloc);
            enc.setBinding(4, cacheDraw);
            enc.setBinding(5, dirtyPageList);
            enc.setBinding(6, dirtySlots);
            enc.setBinding(7, frameTileStatic);
            enc.setBinding(8, staticTileGen);
            enc.setPipeline(shaders64.vsmCacheSync);
            if(sun.phase==VsmCache::SyncPush::Probe) {
              enc.setPushData(sun);
              enc.dispatchThreads(VsmCache::TableDim, VsmCache::TableDim, VsmCache::TableMips);
              sun.phase = VsmCache::SyncPush::Apply;
              }
            enc.setPushData(sun);
            enc.dispatchThreads(VsmCache::TableDim, VsmCache::TableDim, VsmCache::TableMips);

            enc.setBinding(0, pageList);
            enc.setBinding(1, dirtyPageList);
            enc.setBinding(2, lightEpochs);
            enc.setBinding(3, omniFaceSlot);
            enc.setBinding(4, omniCacheMeta);
            enc.setBinding(5, frameTileStatic);
            enc.setBinding(6, staticTileGen);
            enc.setBinding(7, cacheDraw);
            enc.setBinding(8, dirtySlots);
            enc.setPushData(op);
            enc.setPipeline(shaders64.vsmOmniCacheSync);
            enc.dispatch(1u);
          }
          device.submit(cmd).wait();
          std::vector<uint32_t> out(VsmCache::CacheDrawWords, 99u);
          device.readBytes(cacheDraw, out.data(), out.size() * sizeof(uint32_t));
          return out;
          };

        // Case 1: Empty page table (dirty == 0) -> all indirect X counts == 0, Y=1, Z=1, plus 0-group dispatchIndirect!
        const auto cdEmpty = runVsmSync(sunPush(1u), {1u, 1u, 1u, 1u, 4u, 17u, 2048u, 9u}, true);
        require(cdEmpty[8] == 0u && cdEmpty[9] == 0u,
                "Stage 6.4b empty VSM sync must report dirty=0 and hasDirty=0");
        require(cdEmpty[4]  == 0u && cdEmpty[5]  == 1u && cdEmpty[6]  == 1u && cdEmpty[7]  == 0u &&
                cdEmpty[16] == 0u && cdEmpty[17] == 1u && cdEmpty[18] == 1u && cdEmpty[19] == 0u &&
                cdEmpty[20] == 0u && cdEmpty[21] == 1u && cdEmpty[22] == 1u && cdEmpty[23] == 0u &&
                cdEmpty[24] == 0u && cdEmpty[25] == 1u && cdEmpty[26] == 1u && cdEmpty[27] == 0u,
                "Stage 6.4b empty VSM sync must zero all indirect X counts while keeping Y=1,Z=1");

        // Execute 0-group dispatchIndirect on vsmVisibilityPass, vsmCullMeshlets, and clusterPageCullVsm cleanly!
        {
          DrawBuckets db64;
          struct VisPush  { uint32_t a, b, c, d; } vp = {0u, 1024u, 1u, 0u};
          struct CullPush { uint32_t a, b;       } cp = {1024u, 0u};
          uint8_t pagedPush[80] = {};
          auto cmd = device.commandBuffer();
          {
            auto enc = cmd.startEncoding(device);
            db64.commit(enc, 0u);
            enc.setFramebuffer({});
            enc.setBinding(0,  uboVsm);
            enc.setBinding(1,  dummySsbo);
            enc.setBinding(2,  dummySsbo);
            enc.setBinding(3,  db64.ssbo());
            enc.setBinding(4,  dummySsbo);
            enc.setBinding(5,  dummySsbo);
            enc.setBinding(6,  dummySsbo);
            enc.setBinding(7,  pageTblDepth);
            enc.setBinding(8,  dirtyPageList);
            enc.setBinding(9,  dbgImg);
            enc.setBinding(10, dummySsbo);
            enc.setBinding(12, dummySsbo);
            enc.setBinding(13, dummySsbo);
            enc.setPushData(vp);
            enc.setPipeline(shaders64.vsmVisibilityPass);
            enc.dispatchIndirect(cacheDraw, VsmCache::CacheDrawVisIndOffset);

            enc.setBinding(7, dummySsbo);
            enc.setBinding(8, dirtyPageList);
            enc.setBinding(9, dummySsbo);
            enc.setPushData(cp);
            enc.setPipeline(shaders64.vsmCullMeshlets);
            enc.dispatchIndirect(cacheDraw, VsmCache::CacheDrawCullIndOffset);

            for(uint32_t b = 0u; b <= 14u; ++b)
              enc.setBinding(b, (b == 0u) ? uboVsm : ((b == 3u) ? db64.ssbo() : ((b == 10u) ? dirtyPageList : dummySsbo)));
            enc.setPushData(pagedPush, sizeof(pagedPush));
            enc.setPipeline(shaders64.clusterPageCullVsm);
            enc.dispatchIndirect(cacheDraw, VsmCache::CacheDrawPagedIndOffset);
          }
          device.submit(cmd).wait();
        }

        // Case 2: Nudge omni light epoch (1x1 omni face miss) -> dirty > 0 -> cacheDraw[9] == 1 and exact group counts!
        std::vector<uint32_t> pageListCpu(alignedVsmBytes / sizeof(uint32_t), 0u);
        pageListCpu[0] = 1u; // VsmHeader::pageCount = 1
        // offset of pageList[0] = sizeof(VsmHeader) = alignedVsmBytes - MaxPhysicalPages * 4
        const size_t hdrWords = (rawVsmBytes / sizeof(uint32_t)) - VsmCache::MaxPhysicalPages;
        pageListCpu[hdrWords + 0u] = 0x11000001u; // lightId=0, face=0, 1x1 omni face
        pageList.update(pageListCpu.data(), 0, pageListCpu.size() * sizeof(uint32_t));
        lightEpochsCpu[0] = 7u;
        lightEpochs.update(lightEpochsCpu.data(), 0, lightEpochsCpu.size() * sizeof(uint32_t));

        const auto cdMiss = runVsmSync(sunPush(1u), {2u, 2u, 1u, 1u, 4u, 17u, 2048u, 9u}, false);
        require(cdMiss[8] >= 1u && cdMiss[9] == 1u && cdMiss[13] == 1u,
                "Stage 6.4b omni cache miss must set dirty>=1, hasDirty=1, omniMisses=1");
        require(cdMiss[4]  == 4u    && cdMiss[5]  == 17u && cdMiss[6] == 1u &&
                cdMiss[16] == 2048u && cdMiss[17] == 1u  &&
                cdMiss[20] == 9u    && cdMiss[21] == 1u  &&
                cdMiss[24] == 1u    && cdMiss[25] == 1u,
                "Stage 6.4b dirty VSM sync must populate exact vis/cull/paged/pack0 indirect group counts");

        // Case 3: Subsequent stationary frame with same epoch -> 100% omni hit -> dirty == 0 again!
        const auto cdHit = runVsmSync(sunPush(1u), {2u, 3u, 1u, 1u, 4u, 17u, 2048u, 9u}, false);
        require(cdHit[8] == 0u && cdHit[9] == 0u && cdHit[12] == 1u &&
                cdHit[4] == 0u && cdHit[16] == 0u && cdHit[20] == 0u && cdHit[24] == 0u,
                "Stage 6.4b stationary omni cache hit must re-zero indirect counts");
        std::cout << "GPU Stage 6.4b VSM empty skip (empty->0, miss->non-zero, hit->0 + 0-group indirect): OK\n";

        // Keep the lamp at tile 0. At origin zero these mip-1 sun tiles cover (-1,-2) and (0,-2).
        pageListCpu[0] = 3u;
        pageListCpu[hdrWords + 1u] = 0x11000000u | (1u<<17) | (14u<<9) | (15u<<1);
        pageListCpu[hdrWords + 2u] = 0x11000000u | (1u<<17) | (14u<<9) | (16u<<1);
        uint32_t page = VsmCache::SyncPush::pack(-1, -3); // floor division by two selects only the first tile
        uint32_t frameNo = 3u;
        auto syncSun = [&](bool visible, bool invalidate, uint32_t hits, uint32_t misses) {
          if(visible)
            pageList.update(pageListCpu.data(), 0, pageListCpu.size() * sizeof(uint32_t));
          // Scroll one full toroidal period while hidden. Only the stored world coordinates still match.
          uboVsmCpu.vsmPageOrigin = Tempest::Point(visible ? 0 : 64, 0);
          uboVsm.update(&uboVsmCpu, 0u, sizeof(uboVsmCpu));
          const auto cd = runVsmSync(sunPush(1u, invalidate ? VsmCache::SyncPush::Probe : VsmCache::SyncPush::Sync, page, page),
                                     {2u, ++frameNo, 1u, 1u, 4u, 17u, 2048u, 9u}, !visible, visible);
          require(cd[10]==hits && cd[11]==misses && cd[8]==misses,
                  "Sun cache must redraw the complete set only on overlap or overflow");
          };
        syncSun(true,  false, 0u, 2u);
        syncSun(true,  true,  0u, 2u);
        syncSun(false, true,  0u, 0u);
        syncSun(false, true,  0u, 0u);
        syncSun(true,  false, 0u, 2u);
        syncSun(true,  false, 2u, 0u);
        page = VsmCache::SyncPush::pack(8, 4);
        syncSun(true,  true,  2u, 0u);
        std::array<uint32_t, 3> tiles {};
        std::array<uint32_t, 2> gen {}, alloc {};
        device.readBytes(frameTileStatic, tiles.data(), sizeof(tiles));
        device.readBytes(staticTileGen, gen.data(), sizeof(gen));
        device.readBytes(cacheAlloc, alloc.data(), sizeof(alloc));
        require(alloc[0]==2u && alloc[1]==0u && tiles[1]<2u && tiles[2]<2u &&
                gen[tiles[1]]==3u && gen[tiles[2]]==3u,
                "Visible and hidden overlap must recycle both slots without leaking allocations");
        alloc[1] = 1u; // An exhausted allocator must also reset on a disjoint update.
        cacheAlloc.update(alloc.data(), 0, sizeof(alloc));
        syncSun(true, true, 0u, 2u);
        syncSun(true, false, 2u, 0u);
        std::cout << "GPU VSM local sun invalidation (visible, hidden, slot reuse, overflow): OK\n";
      }

      // 6.4c Update globals batching GPU Contract: copy_globals.comp vs 5x copyBuf + visClear odd count (13).
      {
        require(!shaders64.copyGlobals.isEmpty(), "Stage 6.4c copy_globals.comp pipeline must compile");

        auto& sg = view.sceneGlobals();
        sg.setResolution(256u, 256u);
        std::array<Tempest::Matrix4x4, Resources::ShadowLayers> shInit;
        for(auto& m : shInit)
          m.identity();
        sg.setViewProject(camera.view(), camera.projective(), camera.zNear(), camera.zFar(), shInit.data());
        sg.setTime(45000u);
        sg.commitUbo(0u);

        constexpr size_t UboBytes = sizeof(SceneGlobals::UboGlobal);
        std::array<std::vector<uint32_t>, SceneGlobals::V_Count> legacyRead;
        std::array<std::vector<uint32_t>, SceneGlobals::V_Count> batchRead;

        auto captureGlobals = [&](bool batchOn, std::array<std::vector<uint32_t>, SceneGlobals::V_Count>& dstOut) {
          GlobalsOpt::setBatchOverride(batchOn);
          auto cmd = device.commandBuffer();
          {
            auto enc = cmd.startEncoding(device);
            sg.prepareGlobals(enc, 0u);
          }
          device.submit(cmd).wait();
          for(size_t v = 0u; v < SceneGlobals::V_Count; ++v) {
            dstOut[v].assign(UboBytes / sizeof(uint32_t), 0u);
            device.readBytes(sg.uboGlobal[v], dstOut[v].data(), UboBytes);
            }
          };

        captureGlobals(false, legacyRead);
        // Poison uboGlobal[0..4] on GPU via copyBuf so copyGlobals is proven to overwrite every byte.
        const std::vector<uint32_t> uboPoison(UboBytes / sizeof(uint32_t), 0xA55A5AA5u);
        const auto poisonSsbo = device.ssbo(uboPoison);
        {
          auto pCmd = device.commandBuffer();
          {
            auto enc = pCmd.startEncoding(device);
            enc.setFramebuffer({});
            for(size_t v = 0u; v < SceneGlobals::V_Count; ++v) {
              enc.setBinding(0, sg.uboGlobal[v]);
              enc.setBinding(1, poisonSsbo);
              enc.setPipeline(shaders64.copyBuf);
              enc.dispatchThreads(UboBytes / sizeof(uint32_t));
              }
          }
          device.submit(pCmd).wait();
        }
        captureGlobals(true, batchRead);
        GlobalsOpt::setBatchOverride(std::nullopt);

        for(size_t v = 0u; v < SceneGlobals::V_Count; ++v)
          require(batchRead[v] == legacyRead[v],
                  "Stage 6.4c copy_globals.comp must match 5x copyBuf bit-for-bit across all 5 UBO views");

        // Also verify visClear with odd totalGlobalPages = 13 -> alignedClearBytes(13, 4) = 64 B, vec4Count = 4.
        constexpr size_t OddPages = 13u;
        const size_t alignedBytes = GlobalsOpt::alignedClearBytes(OddPages, sizeof(uint32_t));
        const uint32_t vec4Count  = GlobalsOpt::clearVec4Count(alignedBytes);
        require(alignedBytes == 64u && vec4Count == 4u, "alignedClearBytes(13, 4) must be 64 B (4 vec4s)");

        const std::vector<uint32_t> dirtyWords(alignedBytes / sizeof(uint32_t), 0xDEADBEEFu);
        auto pagePriSsbo = device.ssbo(dirtyWords);
        {
          auto cmd = device.commandBuffer();
          {
            auto enc = cmd.startEncoding(device);
            enc.setFramebuffer({});
            enc.setBinding(0, pagePriSsbo);
            enc.setPushData(&vec4Count, sizeof(vec4Count));
            enc.setPipeline(shaders64.visClear);
            enc.dispatchThreads(vec4Count);
          }
          device.submit(cmd).wait();
        }
        std::vector<uint32_t> clearedWords(alignedBytes / sizeof(uint32_t), 1u);
        device.readBytes(pagePriSsbo, clearedWords.data(), alignedBytes);
        for(size_t i = 0u; i < clearedWords.size(); ++i)
          require(clearedWords[i] == 0u,
                  "Stage 6.4c visClear must zero all 13 active uint32s + alignment tail cleanly");

        std::cout << "GPU Stage 6.4c Update globals batching (5x UBO 0-bit parity + visClear n=13): OK\n";
      }
    }
}

}
