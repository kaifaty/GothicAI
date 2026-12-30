#include "mesh_impostor_test_common.h"

#include "camera.h"
#include "engineconstants.h"
#include "gameservices.h"
#include "platform_services.h"
#include "resources.h"
#include "settings.h"
#include "shader.h"
#include "graphics/clusterpagepool.h"
#include "graphics/drawbuckets.h"
#include "graphics/giambienthalfres.h"
#include "graphics/material.h"
#include "graphics/mesh/submesh/staticmesh.h"
#include "graphics/renderer.h"
#include "graphics/sceneglobals.h"
#include "graphics/shaders.h"
#include "graphics/worldview.h"

#include <Tempest/AbstractGraphicsApi>
#include <Tempest/Attachment>
#include <Tempest/CommandBuffer>
#include <Tempest/ComputePipeline>
#include <Tempest/Device>
#include <Tempest/Fence>
#include <Tempest/Matrix4x4>
#include <Tempest/Pixmap>
#include <Tempest/RenderPipeline>
#include <Tempest/RenderState>
#include <Tempest/StorageBuffer>
#include <Tempest/StorageImage>
#include <Tempest/Texture2d>
#include <Tempest/Vec>
#include <Tempest/ZBuffer>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <unistd.h>

namespace mesh_impostor_test {

void runGpuGiAmbientTests(GpuTestContext& ctx) {
  auto& device   = ctx.device;
  auto& services = ctx.services;
  auto& view     = ctx.view;
  auto& camera   = ctx.camera;
  auto& renderer = ctx.renderer;
  auto& frame    = ctx.frame;
  auto& step     = ctx.step;

    // Stage 6.2 contract: Half-Res probe_ambient + Depth/Normal Joint Bilateral Upsample.
    if(Shaders::isGi1Supported() && device.properties().hasStorageFormat(Tempest::TextureFormat::R32F)) {
      auto& shaders62 = Shaders::inst();
      require(!shaders62.probeAmbientHalf.isEmpty() && !shaders62.probeAmbientApply.isEmpty(),
              "Shaders::probeAmbientHalf and probeAmbientApply must compile cleanly");

      auto packSkyVisBits = [](uint32_t baseBits, float negVis, float posVis) -> uint32_t {
        uint32_t ret = baseBits & 0xFFu;
        const uint32_t neg = uint32_t(std::clamp(negVis, 0.f, 1.f) * 15.f + 0.5f);
        const uint32_t pos = uint32_t(std::clamp(posVis, 0.f, 1.f) * 15.f + 0.5f);
        for(uint32_t axis = 0u; axis < 3u; ++axis) {
          ret |= neg << (8u + 8u * axis);
          ret |= pos << (12u + 8u * axis);
          }
        return ret;
        };

      constexpr uint32_t W = 65u, H = 65u;
      constexpr uint32_t HW = (W + 1u) / 2u, HH = (H + 1u) / 2u; // 33x33 odd-viewport check

      Camera cam62;
      cam62.setViewport(W, H);
      cam62.setPosition({0.f, 0.f, 0.f});
      cam62.setAngles({0.f, -90.f});

      SceneGlobals::UboGlobal uboCpu {};
      uboCpu.view              = cam62.view();
      uboCpu.project           = cam62.projective();
      uboCpu.projectInv        = uboCpu.project;
      uboCpu.projectInv.inverse();
      uboCpu.viewProject       = cam62.viewProj();
      uboCpu.viewProjectInv    = uboCpu.viewProject;
      uboCpu.viewProjectInv.inverse();
      uboCpu.viewProjectLwcInv = uboCpu.viewProjectInv;
      uboCpu.camPos            = cam62.originLwc();
      const float zN           = cam62.zNear();
      const float zF           = cam62.zFar();
      uboCpu.clipInfo          = {zN * zF, zN - zF, zF};
      uboCpu.screenRes         = {int32_t(W), int32_t(H)};
      uboCpu.screenResInv      = {1.f / float(W), 1.f / float(H)};
      uboCpu.probeLodScale     = 0.002f;
      uboCpu.exposure          = 1e-5f;
      uboCpu.GSunIntensity     = 1.f;
      uboCpu.sunDir            = {0.f, 0.8f, 0.6f};
      uboCpu.viewFlags         = SceneGlobals::VF_CONTACT_AO | SceneGlobals::VF_PROBE_SPECULAR | SceneGlobals::VF_CROWN_MASK;
      uboCpu.viewFlags2        = SceneGlobals::VF2_SKIN_SSS;
      const auto uboScene = device.ssbo(&uboCpu, sizeof(uboCpu));

      // Depth population UBO (viewProject = Identity so mesh vertices specify exact NDC coords and depths).
      SceneGlobals::UboGlobal uboDepthCpu = uboCpu;
      uboDepthCpu.viewProject = Tempest::Matrix4x4::mkIdentity();
      const auto uboDepth = device.ssbo(&uboDepthCpu, sizeof(uboDepthCpu));

      // Populate Temp ZBuffer (65x65 Depth32F) via main_obj_d_slot on 5 non-overlapping NDC quads:
      //   1. Top-left  [0..32)  x [0..32): z=0.90 (flat lit wall + spec/skin/hair)
      //   2a.Top-right [32..47) x [0..32): z=0.50 (foreground occluder)
      //   2b.Top-right [47..65) x [0..32): z=0.95 (background wall behind discontinuity at odd x=47)
      //   3a.Bot-left  [0..15)  x [32..65): z=1.0 (sky, untouched after clear)
      //   3b.Bot-left  [15..32) x [32..65): z=0.80 (BK_CROWN | BK_FOLIAGE leaf next to sky at odd x=15)
      //   4. Bot-right [32..65) x [32..65): z=0.85 (bright daytime probe > 65504.0 unscaled)
      auto zbuf = device.zbuffer(Tempest::TextureFormat::Depth32F, W, H);
      {
        std::vector<Resources::Vertex> verts;
        std::vector<uint32_t> inds;
        auto addQuad = [&](uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1, float zVal) {
          const float nx0 = (float(x0) / float(W)) * 2.f - 1.f;
          const float nx1 = (float(x1) / float(W)) * 2.f - 1.f;
          const float ny0 = (float(y0) / float(H)) * 2.f - 1.f;
          const float ny1 = (float(y1) / float(H)) * 2.f - 1.f;
          const uint32_t base = uint32_t(verts.size());
          verts.push_back({{nx0, ny0, zVal}, {0.f, 0.f, 1.f}, {0.f, 0.f}, 0xFFFFFFFFu});
          verts.push_back({{nx1, ny0, zVal}, {0.f, 0.f, 1.f}, {1.f, 0.f}, 0xFFFFFFFFu});
          verts.push_back({{nx1, ny1, zVal}, {0.f, 0.f, 1.f}, {1.f, 1.f}, 0xFFFFFFFFu});
          verts.push_back({{nx0, ny1, zVal}, {0.f, 0.f, 1.f}, {0.f, 1.f}, 0xFFFFFFFFu});
          inds.push_back(base + 0u); inds.push_back(base + 1u); inds.push_back(base + 2u);
          inds.push_back(base + 0u); inds.push_back(base + 2u); inds.push_back(base + 3u);
          };
        addQuad( 0u,  0u, 32u, 32u, 0.92f);
        addQuad(32u,  0u, 47u, 32u, 0.50f);
        addQuad(47u,  0u, 65u, 32u, 0.96f);
        addQuad(15u, 32u, 32u, 65u, 0.78f);
        addQuad(32u, 32u, 65u, 65u, 0.875f);

        Material dMat;
        dMat.alpha = Material::Solid;
        StaticMesh dMesh(dMat, std::move(verts), std::move(inds));
        DrawBuckets dBuckets;
        auto dBkt = dBuckets.alloc(dMat, dMesh);
        const uint32_t task[4] = {0u, 0u, dBkt.toInt(), 0u};
        const auto payloadBuf = device.ssbo(task, sizeof(task));
        const float identity[16] = {1.f,0.f,0.f, 0.f,1.f,0.f, 0.f,0.f,1.f, 0.f,0.f,0.f, 0.f,0.f,0.f,0.f};
        const auto instBuf = device.ssbo(identity, sizeof(identity));

        Tempest::RenderState dState;
        dState.setCullFaceMode(Tempest::RenderState::CullMode::NoCull);
        dState.setZTestMode(Tempest::RenderState::ZTestMode::Always);
        dState.setZWriteEnabled(true);
        const auto psoDepth = device.pipeline(
          Tempest::Topology::Triangles, dState,
          device.shader(GothicShader::main_obj_d_slot_vert_sprv.data, GothicShader::main_obj_d_slot_vert_sprv.len),
          device.shader(GothicShader::main_obj_d_slot_frag_sprv.data, GothicShader::main_obj_d_slot_frag_sprv.len));

        auto cmd = device.commandBuffer();
        {
          auto enc = cmd.startEncoding(device);
          dBuckets.commit(enc, 0u);
          enc.setFramebuffer({}, {zbuf, 1.f, Tempest::Preserve});
          enc.setBinding(0, uboDepth);
          enc.setBinding(1, payloadBuf);
          enc.setBinding(2, instBuf);
          enc.setBinding(3, dBuckets.ssbo());
          enc.setBinding(4, dBkt->iboBuffer());
          enc.setBinding(5, dBkt->vboBuffer());
          enc.setBinding(28, Resources::fallbackBlack(), Tempest::Sampler::nearest()); // L_PlantSurface
          enc.setBinding(29, Resources::fallbackBlack(), Tempest::Sampler::nearest()); // L_PlantFlow
          enc.setBinding(30, ClusterPagePool::inst().poolSsbo());                      // L_ClusterPagePool
          const uint32_t push[2] = {0u, 1u};
          enc.setPushData(push);
          enc.setPipeline(psoDepth);
          enc.draw(nullptr, 0u, uint32_t(dMesh.ibo.size()));
        }
        device.submit(cmd).wait();
      }

      // Build synthetic 65x65 G-buffer textures (gbufDiffuse, gbufNormal, gbufOrm, contactAo, skyViewLut).
      Tempest::Pixmap diffPm(W, H, Tempest::TextureFormat::RGBA8);
      Tempest::Pixmap normPm(W, H, Tempest::TextureFormat::R32U);
      Tempest::Pixmap ormPm (W, H, Tempest::TextureFormat::RGBA8);
      Tempest::Pixmap aoPm  (W, H, Tempest::TextureFormat::RGBA8);
      Tempest::Pixmap skyPm (16u, 16u, Tempest::TextureFormat::RGBA16F);

      const uint32_t normFront = encodeOctaNormal({0.f, 0.f, 1.f});
      const uint32_t normTilt  = encodeOctaNormal(Tempest::Vec3::normalize({0.25f, 0.25f, 0.93f}));
      auto* diffPx = static_cast<uint8_t*>(diffPm.data());
      auto* normPx = static_cast<uint32_t*>(normPm.data());
      auto* ormPx  = static_cast<uint8_t*>(ormPm.data());
      auto* aoPx   = static_cast<uint8_t*>(aoPm.data());

      for(uint32_t y = 0u; y < H; ++y) {
        for(uint32_t x = 0u; x < W; ++x) {
          const size_t idx = size_t(y) * W + x;
          const size_t o4  = idx * 4u;
          // Defaults: neutral grey albedo, front normal, matte ownMaterial ORM, ao=1.
          diffPx[o4 + 0] = 190u; diffPx[o4 + 1] = 190u; diffPx[o4 + 2] = 190u; diffPx[o4 + 3] = 0u;
          normPx[idx]    = normFront;
          ormPx[o4 + 0]  = 255u; ormPx[o4 + 1]  = 220u; ormPx[o4 + 2]  = 0u;   ormPx[o4 + 3]  = 255u;
          aoPx[o4 + 0]   = 255u; aoPx[o4 + 1]   = 255u; aoPx[o4 + 2]   = 255u; aoPx[o4 + 3]   = 255u;

          if(x < 32u && y < 32u) {
            // Region 1: flat lit wall; inner patch [20..28) exercises specular, skin, hair.
            if(x >= 20u && x < 24u && y >= 20u && y < 24u) {
              // Specular surface (probeSpecOn == true)
              diffPx[o4 + 0] = 210u; diffPx[o4 + 1] = 200u; diffPx[o4 + 2] = 180u; diffPx[o4 + 3] = 0u;
              ormPx[o4 + 1]  = 45u;  ormPx[o4 + 2]  = 230u; ormPx[o4 + 3]  = 255u;
              normPx[idx]    = normTilt;
              } else if(x >= 24u && x < 28u && y >= 20u && y < 24u) {
              // Skin (VF2_SKIN_SSS + GBufSkinBits = 0x30)
              diffPx[o4 + 0] = 220u; diffPx[o4 + 1] = 170u; diffPx[o4 + 2] = 145u; diffPx[o4 + 3] = 0x30u;
              ormPx[o4 + 1]  = 110u; ormPx[o4 + 2]  = 0u;   ormPx[o4 + 3]  = 255u;
              normPx[idx]    = normTilt;
              } else if(x >= 20u && x < 28u && y >= 24u && y < 28u) {
              // Hair (GBufHairBit = 0x10)
              diffPx[o4 + 0] = 110u; diffPx[o4 + 1] = 80u;  diffPx[o4 + 2] = 55u;  diffPx[o4 + 3] = 0x10u;
              ormPx[o4 + 1]  = 100u; ormPx[o4 + 2]  = 64u;  ormPx[o4 + 3]  = 255u;
              }
            } else if(x >= 32u && y < 32u) {
            // Region 2: sharp depth discontinuity at odd x=47 (fg z=0.50 vs bg z=0.95)
            diffPx[o4 + 0] = 200u; diffPx[o4 + 1] = 200u; diffPx[o4 + 2] = 200u; diffPx[o4 + 3] = 0u;
            } else if(x < 32u && y >= 32u) {
            if(x < 15u) {
              // Region 3a: Sky (z=1.0)
              diffPx[o4 + 0] = 255u; diffPx[o4 + 1] = 0u; diffPx[o4 + 2] = 255u; diffPx[o4 + 3] = 0u;
              normPx[idx]    = 0u;
              } else {
              // Region 3b: Foliage (BK_CROWN | BK_FOLIAGE -> hint = 0x41)
              diffPx[o4 + 0] = 65u;  diffPx[o4 + 1] = 185u; diffPx[o4 + 2] = 75u; diffPx[o4 + 3] = 0x41u;
              ormPx[o4 + 0]  = 230u; ormPx[o4 + 1]  = 200u; ormPx[o4 + 2] = 140u; ormPx[o4 + 3] = 255u;
              }
            } else {
            // Region 4: Bright daytime probe (> 65504.0 unscaled)
            diffPx[o4 + 0] = 220u; diffPx[o4 + 1] = 215u; diffPx[o4 + 2] = 210u; diffPx[o4 + 3] = 0u;
            }
          }
        }
      {
        auto* skyPx = static_cast<uint16_t*>(skyPm.data());
        for(size_t i = 0u; i < 16u * 16u; ++i) {
          skyPx[i * 4u + 0] = fp16FromFloat(0.4f);
          skyPx[i * 4u + 1] = fp16FromFloat(0.6f);
          skyPx[i * 4u + 2] = fp16FromFloat(1.0f);
          skyPx[i * 4u + 3] = fp16FromFloat(1.0f);
          }
      }

      const auto gbufDiffuseTex = device.texture(diffPm, false);
      const auto gbufNormalTex  = device.texture(normPm, false);
      const auto gbufOrmTex     = device.texture(ormPm,  false);
      const auto contactAoTex   = device.texture(aoPm,   false);
      const auto skyViewLutTex  = device.texture(skyPm,  false);

      // Build synthetic probe grid covering [-7..7] x [-7..7] x [-10..1] (25 cm step, lod=0).
      constexpr uint32_t HashLen = 65536u;
      std::vector<uint32_t> hashTableCpu(HashLen, 0xFFFFFFFFu);

      struct ProbeCpu {
        float    pos[3];
        uint32_t pNext;
        uint32_t normal;
        uint32_t lastUse;
        uint32_t turn;
        uint32_t bits;
        };
      static_assert(sizeof(ProbeCpu) == 32);

      std::vector<ProbeCpu> probesCpu;
      std::vector<std::array<float, 3>> probeDc;
      probesCpu.reserve(4096);
      probeDc.reserve(4096);

      const uint32_t tracedVisBits = packSkyVisBits(0x2u /*TRACED_BIT*/, 0.75f, 0.75f);
      for(int32_t gz = -11; gz <= 1; ++gz) {
        for(int32_t gy = -8; gy <= 8; ++gy) {
          for(int32_t gx = -8; gx <= 8; ++gx) {
            const uint32_t pid = uint32_t(probesCpu.size());
            uint32_t hv = uint32_t(gx) * 374761393u + uint32_t(gy) * 668265263u + uint32_t(gz) * 2147483647u;
            hv ^= hv >> 15u;
            hv *= 0x85EBCA6Bu;
            hv ^= hv >> 13u;
            hv *= 0xC2B2AE35u;
            hv ^= hv >> 16u;
            const uint32_t h = hv % HashLen;
            ProbeCpu p {};
            p.pos[0] = float(gx) * 25.f;
            p.pos[1] = float(gy) * 25.f;
            p.pos[2] = float(gz) * 25.f;
            p.pNext  = hashTableCpu[h];
            p.bits   = tracedVisBits;
            hashTableCpu[h] = pid;
            probesCpu.push_back(p);

            // Partition probe radiance into 5 disjoint Z-shells (in probeStoreScale = 1/256 units):
            //   - Region 2a (fg z=0.50, linZ=20 cm,  gz==0):      warm orange-red (600, 120, 40)
            //   - Region 3b (fol z=0.78, linZ=45 cm, gz==-1):     emerald foliage (120, 400, 140)
            //   - Region 4  (bright z=0.875, linZ=80 cm, gz in [-3,-2]): >65504 unscaled (1600, 1400, 1200)
            //   - Region 1  (wall z=0.92, linZ=125 cm, gz in [-5,-4]): green-gold (240, 320, 160)
            //   - Region 2b (bg z=0.96, linZ=250 cm, gz <= -6):   cool blue-cyan (40, 200, 700)
            std::array<float, 3> dc = {240.f, 320.f, 160.f};
            if(gz >= 0)
              dc = {600.f, 120.f, 40.f};
            else if(gz == -1)
              dc = {120.f, 400.f, 140.f};
            else if(gz >= -3)
              dc = {1600.f, 1400.f, 1200.f};
            else if(gz >= -5)
              dc = {240.f, 320.f, 160.f};
            else
              dc = {40.f, 200.f, 700.f};
            probeDc.push_back(dc);
            }
          }
        }

      // ProbesBuffer: 64-byte ProbesHeader + Probe[count]
      std::vector<uint8_t> probesBufCpu(64u + probesCpu.size() * sizeof(ProbeCpu), 0u);
      const uint32_t probeCount = uint32_t(probesCpu.size());
      std::memcpy(probesBufCpu.data(), &probeCount, sizeof(probeCount));
      std::memcpy(probesBufCpu.data() + 64u, probesCpu.data(), probesCpu.size() * sizeof(ProbeCpu));

      const auto hashSsbo   = device.ssbo(hashTableCpu.data(), hashTableCpu.size() * sizeof(uint32_t));
      const auto probesSsbo = device.ssbo(probesBufCpu.data(), probesBufCpu.size());

      Tempest::Pixmap probesLightPm(1024u, 512u, Tempest::TextureFormat::RGBA16F);
      std::memset(probesLightPm.data(), 0, probesLightPm.dataSize());
      {
        auto* pl = static_cast<uint16_t*>(probesLightPm.data());
        constexpr float invY0 = 1.f / 0.282095f;
        for(uint32_t pid = 0u; pid < probeCount; ++pid) {
          const uint32_t tx = (pid & 0xFFu) * 4u;
          const uint32_t ty = ((pid >> 8u) & 0xFFu) * 2u;
          const size_t off0 = (size_t(ty) * 1024u + tx) * 4u;
          pl[off0 + 0] = fp16FromFloat(probeDc[pid][0] * invY0);
          pl[off0 + 1] = fp16FromFloat(probeDc[pid][1] * invY0);
          pl[off0 + 2] = fp16FromFloat(probeDc[pid][2] * invY0);
          pl[off0 + 3] = fp16FromFloat(probeDc[pid][0] * 0.05f); // mild directional Y1 term
          }
      }
      const auto probesLightingTex = device.texture(probesLightPm, false);

      // Build explicit pipelines for BOTH MATERIAL_MAPS (_orm) and non-MATERIAL_MAPS.
      Tempest::RenderState ambState;
      ambState.setBlendSource  (Tempest::RenderState::BlendMode::One);
      ambState.setBlendDest    (Tempest::RenderState::BlendMode::SrcAlpha);
      ambState.setZTestMode    (Tempest::RenderState::ZTestMode::NoEqual);
      ambState.setZWriteEnabled(false);

      const auto psoHalfOrm = device.pipeline(device.shader(GothicShader::probe_ambient_half_orm_comp_sprv.data,
                                                            GothicShader::probe_ambient_half_orm_comp_sprv.len));
      const auto psoHalfPlain = device.pipeline(device.shader(GothicShader::probe_ambient_half_comp_sprv.data,
                                                              GothicShader::probe_ambient_half_comp_sprv.len));
      const auto psoApplyOrm = device.pipeline(
        Tempest::Topology::Triangles, ambState,
        device.shader(GothicShader::triangle_vert_sprv.data, GothicShader::triangle_vert_sprv.len),
        device.shader(GothicShader::probe_ambient_apply_orm_frag_sprv.data, GothicShader::probe_ambient_apply_orm_frag_sprv.len));
      const auto psoApplyPlain = device.pipeline(
        Tempest::Topology::Triangles, ambState,
        device.shader(GothicShader::triangle_vert_sprv.data, GothicShader::triangle_vert_sprv.len),
        device.shader(GothicShader::probe_ambient_apply_frag_sprv.data, GothicShader::probe_ambient_apply_frag_sprv.len));
      const auto psoLegacyOrm = device.pipeline(
        Tempest::Topology::Triangles, ambState,
        device.shader(GothicShader::probe_ambient_vert_sprv.data, GothicShader::probe_ambient_vert_sprv.len),
        device.shader(GothicShader::probe_ambient_orm_frag_sprv.data, GothicShader::probe_ambient_orm_frag_sprv.len));
      const auto psoLegacyPlain = device.pipeline(
        Tempest::Topology::Triangles, ambState,
        device.shader(GothicShader::probe_ambient_vert_sprv.data, GothicShader::probe_ambient_vert_sprv.len),
        device.shader(GothicShader::probe_ambient_frag_sprv.data, GothicShader::probe_ambient_frag_sprv.len));

      require(!psoHalfOrm.isEmpty() && !psoApplyOrm.isEmpty() && !psoLegacyOrm.isEmpty() &&
              !psoHalfPlain.isEmpty() && !psoApplyPlain.isEmpty() && !psoLegacyPlain.isEmpty(),
              "All Stage 6.2 _orm and non-MATERIAL_MAPS pipelines must load cleanly");

      auto halfDiffSky  = device.image2d(Tempest::TextureFormat::RGBA16F, HW, HH);
      auto halfFolCrown = device.image2d(Tempest::TextureFormat::RGBA16F, HW, HH);
      auto halfDepth    = device.image2d(Tempest::TextureFormat::R32F,    HW, HH);
      auto halfNormal   = device.image2d(Tempest::TextureFormat::R32U,    HW, HH);
      auto outRef       = device.attachment(Tempest::TextureFormat::RGBA16F, W, H);
      auto outHalf      = device.attachment(Tempest::TextureFormat::RGBA16F, W, H);

      const Tempest::Vec4 sentinelClear(0.25f, 0.5f, 0.75f, 0.5f);
      const auto nearestClamp = Tempest::Sampler::nearest(Tempest::ClampMode::ClampToEdge);

      auto runSyntheticMode = [&](bool withOrm, const char* label) {
        const auto& psoHalf   = withOrm ? psoHalfOrm   : psoHalfPlain;
        const auto& psoApply  = withOrm ? psoApplyOrm  : psoApplyPlain;
        const auto& psoLegacy = withOrm ? psoLegacyOrm : psoLegacyPlain;

        auto cmd = device.commandBuffer();
        {
          auto enc = cmd.startEncoding(device);
          // 1. Legacy full-res reference pass into outRef.
          enc.setFramebuffer({{outRef, sentinelClear, Tempest::Preserve}}, {zbuf, Tempest::Readonly});
          enc.setBinding(0, uboScene);
          enc.setBinding(1, gbufDiffuseTex, Tempest::Sampler::nearest());
          enc.setBinding(2, gbufNormalTex,  Tempest::Sampler::nearest());
          enc.setBinding(3, contactAoTex,   nearestClamp);
          enc.setBinding(4, zbuf,           Tempest::Sampler::nearest());
          enc.setBinding(5, hashSsbo);
          enc.setBinding(6, probesSsbo);
          enc.setBinding(7, probesLightingTex, Tempest::Sampler::nearest());
          if(withOrm) {
            enc.setBinding(12, gbufOrmTex,    Tempest::Sampler::nearest());
            enc.setBinding(13, skyViewLutTex, Tempest::Sampler::bilinear());
            }
          enc.setPipeline(psoLegacy);
          enc.draw(nullptr, 0u, 3u);

          // 2. Half-res compute gather into halfDiffSky / halfDepth / halfNormal / halfFolCrown.
          enc.setFramebuffer({});
          enc.setBinding(0, uboScene);
          enc.setBinding(1, gbufDiffuseTex, Tempest::Sampler::nearest());
          enc.setBinding(2, gbufNormalTex,  Tempest::Sampler::nearest());
          enc.setBinding(3, zbuf,           Tempest::Sampler::nearest());
          enc.setBinding(4, hashSsbo);
          enc.setBinding(5, probesSsbo);
          enc.setBinding(6, probesLightingTex, Tempest::Sampler::nearest());
          enc.setBinding(7, halfDiffSky);
          enc.setBinding(8, halfDepth);
          enc.setBinding(9, halfNormal);
          if(withOrm) {
            enc.setBinding(10, gbufOrmTex, Tempest::Sampler::nearest());
            enc.setBinding(11, halfFolCrown);
            }
          enc.setPipeline(psoHalf);
          enc.dispatchThreads(HW, HH);

          // 3. Full-res joint bilateral upsample + apply into outHalf.
          enc.setFramebuffer({{outHalf, sentinelClear, Tempest::Preserve}}, {zbuf, Tempest::Readonly});
          enc.setBinding(0, uboScene);
          enc.setBinding(1, gbufDiffuseTex, Tempest::Sampler::nearest());
          enc.setBinding(2, gbufNormalTex,  Tempest::Sampler::nearest());
          enc.setBinding(3, contactAoTex,   nearestClamp);
          enc.setBinding(4, zbuf,           Tempest::Sampler::nearest());
          enc.setBinding(5, halfDiffSky,    nearestClamp);
          enc.setBinding(6, halfDepth,      nearestClamp);
          enc.setBinding(7, halfNormal,     nearestClamp);
          if(withOrm) {
            enc.setBinding(8,  halfFolCrown,      nearestClamp);
            enc.setBinding(9,  probesLightingTex, Tempest::Sampler::nearest());
            enc.setBinding(12, gbufOrmTex,        Tempest::Sampler::nearest());
            enc.setBinding(13, skyViewLutTex,     Tempest::Sampler::bilinear());
            }
          enc.setPipeline(psoApply);
          enc.draw(nullptr, 0u, 3u);
        }
        device.submit(cmd).wait();

        const auto pmHalfDiff = device.readPixels(halfDiffSky);
        const auto pmHalfFol  = device.readPixels(halfFolCrown);
        const auto pmHalfDep  = device.readPixels(halfDepth);
        const auto pmRef      = device.readPixels(outRef);
        const auto pmHalf     = device.readPixels(outHalf);

        const auto* hDiffData = static_cast<const uint16_t*>(pmHalfDiff.data());
        const auto* hFolData  = static_cast<const uint16_t*>(pmHalfFol.data());
        const auto* hDepData  = static_cast<const float*>(pmHalfDep.data());
        const auto* refData   = static_cast<const uint16_t*>(pmRef.data());
        const auto* halfData  = static_cast<const uint16_t*>(pmHalf.data());

        // Check zero NaNs/Inf in half-res intermediates (including >65504 unscaled bright probe).
        float maxHalfDiffVal = 0.f;
        for(uint32_t i = 0u; i < HW * HH * 4u; ++i) {
          require(fp16IsFinite(hDiffData[i]), std::string(label) + ": halfDiffSky must not overflow FP16 to Inf/NaN");
          maxHalfDiffVal = std::max(maxHalfDiffVal, fp16ToFloat(hDiffData[i]));
          if(withOrm)
            require(fp16IsFinite(hFolData[i]), std::string(label) + ": halfFolCrown must not overflow FP16 to Inf/NaN");
          }
        require(maxHalfDiffVal > 260.f,
                std::string(label) + ": bright probe must store > 256 in probeStoreScale units (>65504 unscaled) without FP16 overflow");
        require(std::abs(hDepData[0] - 0.92f) < 1e-4f &&
                std::abs(hDepData[2u * HW + 20u] - 0.50f) < 1e-4f &&
                std::abs(hDepData[2u * HW + 26u] - 0.96f) < 1e-4f &&
                std::abs(hDepData[20u * HW + 2u] - 1.00f) < 1e-4f &&
                std::abs(hDepData[20u * HW + 10u] - 0.78f) < 1e-4f,
                std::string(label) + ": halfDepth must match expected 2x2 min-depth regions");

        // Verify zero NaNs/Inf, zero sky-pixel writes, flat interior parity, and zero edge bleeding.
        double flatMaeSum = 0.0;
        size_t flatCount  = 0u;
        double maxFlatErr = 0.0;
        double maxBgBleed = 0.0;
        double maxFolErr  = 0.0;

        for(uint32_t y = 0u; y < H; ++y) {
          for(uint32_t x = 0u; x < W; ++x) {
            const size_t o = (size_t(y) * W + x) * 4u;
            float r4[4] = {}, h4[4] = {};
            for(size_t c = 0u; c < 4u; ++c) {
              require(fp16IsFinite(refData[o + c]) && fp16IsFinite(halfData[o + c]),
                      std::string(label) + ": final RGBA16F output must contain zero NaNs/Inf");
              r4[c] = fp16ToFloat(refData[o + c]);
              h4[c] = fp16ToFloat(halfData[o + c]);
              }

            // Sky pixels (x < 15, y >= 32, z == 1.0): must stay untouched at sentinelClear!
            if(x < 15u && y >= 32u) {
              require(std::abs(h4[0] - sentinelClear.x) < 1e-3f &&
                      std::abs(h4[1] - sentinelClear.y) < 1e-3f &&
                      std::abs(h4[2] - sentinelClear.z) < 1e-3f &&
                      std::abs(h4[3] - sentinelClear.w) < 1e-3f,
                      std::string(label) + ": sky pixels (z==1.0) must not be written by probe_ambient_apply");
              continue;
              }

            // Flat interior region (4..18, 4..18): must match legacy full-res within MAE <= 1e-3 HDR.
            if(x >= 4u && x < 18u && y >= 4u && y < 18u) {
              for(size_t c = 0u; c < 3u; ++c) {
                const double e = std::abs(double(h4[c]) - double(r4[c]));
                flatMaeSum += e;
                maxFlatErr = std::max(maxFlatErr, e);
                ++flatCount;
                }
              }

            // Sharp depth discontinuity edge (background side x in [47..51], y in [4..28]): zero fg warm-red bleed!
            if(x >= 47u && x <= 51u && y >= 4u && y < 28u) {
              for(size_t c = 0u; c < 3u; ++c)
                maxBgBleed = std::max(maxBgBleed, std::abs(double(h4[c]) - double(r4[c])));
              require(h4[2] > h4[0] * 2.0f && h4[0] > 0.f,
                      std::string(label) + ": background edge next to foreground discontinuity must stay cool-blue (zero warm fg bleed)");
              }

            // Foliage edge adjacent to sky (x in [15..19], y in [34..60]): zero sky contamination!
            if(x >= 15u && x <= 19u && y >= 34u && y < 60u) {
              for(size_t c = 0u; c < 3u; ++c)
                maxFolErr = std::max(maxFolErr, std::abs(double(h4[c]) - double(r4[c])));
              require(h4[1] > h4[0] * 1.5f && h4[1] > h4[2] * 1.5f,
                      std::string(label) + ": foliage edge adjacent to sky must remain green (zero sky contamination)");
              }
            }
          }

        const double flatMae = flatCount > 0u ? (flatMaeSum / double(flatCount)) : 0.0;
        std::cout << "GPU Stage 6.2 synthetic 65x65 parity (" << label << "): flatMae=" << flatMae
                  << " (max=" << maxFlatErr << "), bgEdgeMaxErr=" << maxBgBleed
                  << ", foliageEdgeMaxErr=" << maxFolErr
                  << ", maxHalfDiffSky=" << maxHalfDiffVal << "\n";
        require(flatMae <= 1e-3,
                std::string(label) + ": flat interior region must match full-res probe_ambient within MAE <= 1e-3 HDR");
        require(maxBgBleed <= 5e-3 && maxFolErr <= 5e-3,
                std::string(label) + ": sharp depth and sky/foliage edges must match full-res without bleeding");
        };

      runSyntheticMode(true,  "MATERIAL_MAPS_orm");
      runSyntheticMode(false, "non_MATERIAL_MAPS");

      // If RT scene is supported, also run live Renderer parity (GiAmbientHalfRes=1 vs 0, MAE <= 0.5/255).
      if(Shaders::options().doRtScene && ::Settings::options().doGi != GiMethod::IrrC) {
        const int savedTaa  = ::Settings::getI("INTERNAL", "taa");
        const int savedSsao = ::Settings::getI("ENGINE",   "zCloudShadowScale");
        const bool giInitiallyActive =
          (::Settings::options().doGi != GiMethod::None) &&
          ((::Settings::options().doGi == GiMethod::Probes && Shaders::isGi1Supported()) ||
           (::Settings::options().doGi == GiMethod::IrrC   && Shaders::isGi2Supported()));
        bool giActive = giInitiallyActive;
        auto setGiActive = [&](bool want) {
          if(want != giActive) {
            GameServices::inst().toggleGi();
            giActive = want;
            }
          };

        ::Settings::setI("INTERNAL", "taa", 0);
        ::Settings::setI("ENGINE",   "zCloudShadowScale", 1);
        setGiActive(true);

        auto renderLiveGi = [&](bool halfOn) -> Tempest::Pixmap {
          GiAmbientHalfRes::setEnabledOverride(halfOn);
          renderer.onWorldChanged();
          renderer.resetTemporal();
          services.game.ticks = 45000u;
          for(int i = 0; i < 8; ++i) {
            const auto fId = uint8_t((step++) % Resources::MaxFramesInFlight);
            Resources::resetRecycled(fId);
            Resources::updateTextures(nullptr);
            services.game.ticks = 45000u + uint64_t(i) * 16u;
            Tempest::CommandBuffer cmd;
            {
              auto enc = cmd.startEncoding(device);
              renderer.draw(frame, enc, fId, view, camera);
            }
            device.submit(cmd).wait();
            }
          auto pix = device.readPixels(frame);
          if(pix.format() != Tempest::TextureFormat::RGBA8)
            pix = Tempest::Pixmap(pix, Tempest::TextureFormat::RGBA8);
          device.waitIdle();
          return pix;
          };

        (void)renderLiveGi(true);
        ::usleep(40000);
        const auto liveHalfOn  = renderLiveGi(true);
        const auto liveHalfOff = renderLiveGi(false);
        int maxLiveDiff = 0;
        const double liveMae = imageMae(liveHalfOn, liveHalfOff, 0, 0, 256, 256, maxLiveDiff);
        std::cout << "GPU Stage 6.2 live Renderer GI half-res parity: mae=" << liveMae << " (max=" << maxLiveDiff << ")\n";
        require(liveMae <= 0.5,
                "Stage 6.2 live Renderer GiAmbientHalfRes=1 must match full-res within 0.5/255 MAE");

        GiAmbientHalfRes::setEnabledOverride(std::nullopt);
        setGiActive(giInitiallyActive);
        ::Settings::setI("ENGINE",   "zCloudShadowScale", savedSsao);
        ::Settings::setI("INTERNAL", "taa", savedTaa);
        renderer.onWorldChanged();
        device.waitIdle();
        }
    }
}

}
