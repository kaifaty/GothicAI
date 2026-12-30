#include "mesh_impostor_test_common.h"

#include "camera.h"
#include "engineconstants.h"
#include "gameservices.h"
#include "platform_services.h"
#include "resources.h"
#include "settings.h"
#include "graphics/giopt.h"
#include "graphics/renderer.h"
#include "graphics/rtscene.h"
#include "graphics/sceneglobals.h"
#include "graphics/shaders.h"
#include "graphics/worldview.h"

#include <Tempest/AbstractGraphicsApi>
#include <Tempest/CommandBuffer>
#include <Tempest/Device>
#include <Tempest/Fence>
#include <Tempest/Log>
#include <Tempest/Matrix4x4>
#include <Tempest/Pixmap>
#include <Tempest/StorageBuffer>
#include <Tempest/StorageImage>
#include <Tempest/Texture2d>
#include <Tempest/Vec>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <iostream>
#include <memory>
#include <optional>
#include <vector>

#include <unistd.h>

namespace mesh_impostor_test {

void runGpuGiAllocTests(GpuTestContext& ctx) {
  auto& device   = ctx.device;
  auto& services = ctx.services;
  auto& view     = ctx.view;
  auto& camera   = ctx.camera;
  auto& renderer = ctx.renderer;
  auto& frame    = ctx.frame;
  auto& step     = ctx.step;

    // Stage 6.3 contract: RT-GI 2x2 Jittered GI-Alloc, Active-Probe Indirect Compaction, Zero-Probe Dispatch & Renderer Parity.
    if(Shaders::isGi1Supported()) {
      auto& shaders63 = Shaders::inst();
      require(!shaders63.probeInit.isEmpty() && !shaders63.probeClear.isEmpty() &&
              !shaders63.probeVote.isEmpty() && !shaders63.probePrune.isEmpty() &&
              !shaders63.probeAlocation.isEmpty() && !shaders63.probeClearVotes.isEmpty() &&
              !shaders63.probeClearHash.isEmpty() && !shaders63.probeMakeHash.isEmpty() &&
              !shaders63.probeRelight.isEmpty() && !shaders63.probeRelightNew.isEmpty() &&
              !shaders63.probeLighting.isEmpty(),
              "All Stage 6.3 GI compute pipelines must compile cleanly under isGi1Supported()");
      shaders63.prepareOrderedProbes();
      require(!shaders63.probeMakeHashOrdered.isEmpty(),
              "probeMakeHashOrdered must compile cleanly via prepareOrderedProbes()");

      struct ProbesHeader63 {
        uint32_t count, iterator, iterator2, tracedCount;
        uint32_t watch, newCount, iterator3, frame;
        uint32_t evictAge, reqCount, hitCount, freedCount;
        uint32_t expireAge, lightReset, padd1[2];
        };
      struct Probe63 {
        float    pos[3];
        uint32_t pNext;
        uint32_t normal;
        uint32_t lastUse;
        uint32_t turn;
        uint32_t bits;
        };
      static_assert(sizeof(ProbesHeader63) == 64 && sizeof(Probe63) == 32);

      constexpr uint32_t HashLen   = 2'097'152u;
      constexpr uint32_t EmptySlot = 0xFFFFFFFFu;
      constexpr uint32_t MaxProbes = 1024u;
      constexpr uint32_t UnusedBit = 0x1u;
      constexpr uint32_t TracedBit = 0x2u;
      constexpr uint32_t NewBit    = 0x10u;
      constexpr uint32_t SeenBit   = 0x20u;

      auto voteTable    = device.ssbo(Tempest::Uninitialized, size_t(HashLen) * sizeof(uint32_t));
      auto hashTable    = device.ssbo(Tempest::Uninitialized, size_t(HashLen) * sizeof(uint32_t));
      auto probesSsbo   = device.ssbo(Tempest::Uninitialized, sizeof(ProbesHeader63) + size_t(MaxProbes) * sizeof(Probe63));
      auto freeList     = device.ssbo(Tempest::Uninitialized, sizeof(int32_t) + size_t(MaxProbes) * sizeof(uint32_t));
      auto newList      = device.ssbo(Tempest::Uninitialized, size_t(MaxProbes) * sizeof(uint32_t));
      auto voteTiles    = device.ssbo(Tempest::Uninitialized, 64u * sizeof(uint32_t));
      auto requests     = device.ssbo(Tempest::Uninitialized, (64u + 64u * 4u) * sizeof(uint32_t));
      auto activeProbes = device.ssbo(Tempest::Uninitialized, (12u + 2u * MaxProbes) * sizeof(uint32_t));

      // 1. 4-frame stride=2 GI-Alloc loop on synthetic 64x64 GBuffer + depth + 1x1 edge case (tidSh == 0xFFFFFFFFu).
      {
        constexpr uint32_t W = 64u, H = 64u;
        Camera cam63;
        cam63.setViewport(W, H);
        cam63.setPosition({0.f, 0.f, 0.f});
        cam63.setAngles({0.f, -90.f});

        SceneGlobals::UboGlobal uboCpu {};
        uboCpu.view              = cam63.view();
        uboCpu.project           = cam63.projective();
        uboCpu.projectInv        = uboCpu.project;
        uboCpu.projectInv.inverse();
        uboCpu.viewProject       = cam63.viewProj();
        uboCpu.viewProjectInv    = uboCpu.viewProject;
        uboCpu.viewProjectInv.inverse();
        uboCpu.viewProjectLwcInv = uboCpu.viewProjectInv;
        uboCpu.camPos            = cam63.originLwc();
        const float zN           = cam63.zNear();
        const float zF           = cam63.zFar();
        uboCpu.clipInfo          = {zN * zF, zN - zF, zF};
        uboCpu.screenRes         = {int32_t(W), int32_t(H)};
        uboCpu.screenResInv      = {1.f / float(W), 1.f / float(H)};
        uboCpu.probeLodScale     = 0.f; // force lod = 0 (25 cm)
        const auto uboScene = device.ssbo(&uboCpu, sizeof(uboCpu));

        auto depthForDist = [&](float distCm) {
          Tempest::Vec3 p{0.f, 0.f, -distCm};
          cam63.viewProj().project(p);
          return p.z;
          };
        const float tierDepth[2][2] = {
          {depthForDist(50.f),  depthForDist(100.f)},
          {depthForDist(150.f), depthForDist(200.f)},
          };

        Tempest::Pixmap diffPm(W, H, Tempest::TextureFormat::RGBA8);
        std::memset(diffPm.data(), 255, diffPm.dataSize());
        Tempest::Pixmap normPm(W, H, Tempest::TextureFormat::R32U);
        std::memset(normPm.data(), 0, normPm.dataSize());
        Tempest::Pixmap depthPm(W, H, Tempest::TextureFormat::R32F);
        auto* dPx = reinterpret_cast<float*>(depthPm.data());
        for(uint32_t y = 0u; y < H; ++y)
          for(uint32_t x = 0u; x < W; ++x)
            dPx[size_t(y) * W + x] = tierDepth[y & 1u][x & 1u];

        const auto diffTex  = device.texture(diffPm, false);
        const auto normTex  = device.texture(normPm, false);
        const auto depthTex = device.texture(depthPm, false);

        {
          auto cmd = device.commandBuffer();
          {
            auto enc = cmd.startEncoding(device);
            enc.setFramebuffer({});
            enc.setBinding(0, voteTable);
            enc.setBinding(1, hashTable);
            enc.setBinding(2, probesSsbo);
            enc.setBinding(3, freeList);
            enc.setBinding(5, newList);
            enc.setBinding(6, voteTiles);
            enc.setBinding(7, requests);
            enc.setPipeline(shaders63.probeInit);
            enc.dispatch(1);
            enc.setPipeline(shaders63.probeClearHash);
            enc.dispatchThreads(HashLen);
            enc.setPipeline(shaders63.probeClearVotes);
            enc.dispatchThreads(HashLen);
          }
          device.submit(cmd).wait();
        }

        uint32_t prevCount = 1u;
        const auto allocDims = GiOpt::allocDispatchSize(W, H, 2u);
        require(allocDims.w == 32u && allocDims.h == 32u, "64x64 stride=2 alloc dispatch must be 32x32");
        for(uint32_t f = 0u; f < 4u; ++f) {
          const auto jit = GiOpt::allocJitter(f, 2u);
          struct PushClear { uint32_t frame, expireAge, reserve, lightReset; } pushClear = {f, 100u, 8u, 0u};
          struct PushAlloc { uint32_t stride, jitterX, jitterY, pad; } pushAlloc = {2u, jit.x, jit.y, 0u};

          auto cmd = device.commandBuffer();
          {
            auto enc = cmd.startEncoding(device);
            enc.setFramebuffer({});
            enc.setBinding(0, voteTable);
            enc.setBinding(1, hashTable);
            enc.setBinding(2, probesSsbo);
            enc.setBinding(3, freeList);
            enc.setBinding(5, newList);
            enc.setBinding(6, voteTiles);
            enc.setBinding(7, requests);
            enc.setBinding(8, activeProbes);
            enc.setPushData(pushClear);
            enc.setPipeline(shaders63.probeClear);
            enc.dispatchThreads(64u);

            enc.setBinding(0, uboScene);
            enc.setBinding(1, diffTex,  Tempest::Sampler::nearest());
            enc.setBinding(2, normTex,  Tempest::Sampler::nearest());
            enc.setBinding(3, depthTex, Tempest::Sampler::nearest());
            enc.setBinding(4, voteTable);
            enc.setBinding(5, hashTable);
            enc.setBinding(6, probesSsbo);
            enc.setBinding(7, freeList);
            enc.setBinding(8, newList);
            enc.setBinding(9, voteTiles);
            enc.setPushData(pushAlloc);
            enc.setPipeline(shaders63.probeVote);
            enc.dispatchThreads(allocDims.w, allocDims.h);

            enc.setBinding(0, voteTable);
            enc.setBinding(1, hashTable);
            enc.setBinding(2, probesSsbo);
            enc.setBinding(3, freeList);
            enc.setBinding(5, newList);
            enc.setBinding(6, voteTiles);
            enc.setBinding(7, requests);
            enc.setPipeline(shaders63.probePrune);
            enc.dispatchThreads(MaxProbes);

            enc.setBinding(0, uboScene);
            enc.setBinding(1, diffTex,  Tempest::Sampler::nearest());
            enc.setBinding(2, normTex,  Tempest::Sampler::nearest());
            enc.setBinding(3, depthTex, Tempest::Sampler::nearest());
            enc.setBinding(4, voteTable);
            enc.setBinding(5, hashTable);
            enc.setBinding(6, probesSsbo);
            enc.setBinding(7, freeList);
            enc.setBinding(8, newList);
            enc.setBinding(9, voteTiles);
            enc.setPushData(pushAlloc);
            enc.setPipeline(shaders63.probeAlocation);
            enc.dispatchThreads(allocDims.w, allocDims.h);

            enc.setBinding(0, voteTable);
            enc.setBinding(1, hashTable);
            enc.setBinding(2, probesSsbo);
            enc.setBinding(3, freeList);
            enc.setBinding(5, newList);
            enc.setBinding(6, voteTiles);
            enc.setBinding(7, requests);
            enc.setPipeline(shaders63.probeClearVotes);
            enc.dispatchThreads(HashLen);
          }
          device.submit(cmd).wait();

          ProbesHeader63 hdrOut{};
          device.readBytes(probesSsbo, &hdrOut, sizeof(hdrOut));
          require(hdrOut.count > prevCount && hdrOut.count <= MaxProbes,
                  "4-frame stride=2 GI-Alloc loop must allocate new probes on every jitter phase within bounds");
          require(hdrOut.newCount > 0u, "stride=2 GI-Alloc jitter phase must emit new probes");
          prevCount = hdrOut.count;
          }

        std::vector<uint32_t> vtSample(1024u, 0u);
        device.readBytes(voteTable, vtSample.data(), vtSample.size() * sizeof(uint32_t));
        for(uint32_t w : vtSample)
          require(w == EmptySlot, "probeClearVotes must clear voteTable cleanly after stride=2 allocation");

        // 1x1 edge case with stride=2, jitter=(1,1): all lanes have valid == false -> tidSh == 0xFFFFFFFFu early return.
        Tempest::Pixmap diff1(1u, 1u, Tempest::TextureFormat::RGBA8);
        std::memset(diff1.data(), 255, diff1.dataSize());
        Tempest::Pixmap norm1(1u, 1u, Tempest::TextureFormat::R32U);
        std::memset(norm1.data(), 0, norm1.dataSize());
        Tempest::Pixmap depth1(1u, 1u, Tempest::TextureFormat::R32F);
        *reinterpret_cast<float*>(depth1.data()) = tierDepth[0][0];
        const auto diff1Tex  = device.texture(diff1, false);
        const auto norm1Tex  = device.texture(norm1, false);
        const auto depth1Tex = device.texture(depth1, false);

        SceneGlobals::UboGlobal ubo1Cpu = uboCpu;
        ubo1Cpu.screenRes    = {1, 1};
        ubo1Cpu.screenResInv = {1.f, 1.f};
        const auto ubo1Scene = device.ssbo(&ubo1Cpu, sizeof(ubo1Cpu));

        const uint32_t zeroTile = 0u;
        voteTiles.update(&zeroTile, 0, sizeof(zeroTile));
        ProbesHeader63 hdrBefore{};
        device.readBytes(probesSsbo, &hdrBefore, sizeof(hdrBefore));

        struct PushAlloc1 { uint32_t stride, jitterX, jitterY, pad; } push1 = {2u, 1u, 1u, 0u};
        {
          auto cmd = device.commandBuffer();
          {
            auto enc = cmd.startEncoding(device);
            enc.setFramebuffer({});
            enc.setBinding(0, ubo1Scene);
            enc.setBinding(1, diff1Tex,  Tempest::Sampler::nearest());
            enc.setBinding(2, norm1Tex,  Tempest::Sampler::nearest());
            enc.setBinding(3, depth1Tex, Tempest::Sampler::nearest());
            enc.setBinding(4, voteTable);
            enc.setBinding(5, hashTable);
            enc.setBinding(6, probesSsbo);
            enc.setBinding(7, freeList);
            enc.setBinding(8, newList);
            enc.setBinding(9, voteTiles);
            enc.setPushData(push1);
            enc.setPipeline(shaders63.probeVote);
            enc.dispatchThreads(1u, 1u);
          }
          device.submit(cmd).wait();
        }
        uint32_t tileAfterVote = 99u;
        device.readBytes(voteTiles, &tileAfterVote, sizeof(tileAfterVote));
        require(tileAfterVote == 0u, "1x1 stride=2 jitter=(1,1) probeVote must not set voteTiles[0]");

        // Force voteTiles[0]=1 so probeAlocation enters and specifically exercises `if(tidSh == 0xFFFFFFFFu) return;`.
        const uint32_t oneTile = 1u;
        voteTiles.update(&oneTile, 0, sizeof(oneTile));
        {
          auto cmd = device.commandBuffer();
          {
            auto enc = cmd.startEncoding(device);
            enc.setFramebuffer({});
            enc.setBinding(0, ubo1Scene);
            enc.setBinding(1, diff1Tex,  Tempest::Sampler::nearest());
            enc.setBinding(2, norm1Tex,  Tempest::Sampler::nearest());
            enc.setBinding(3, depth1Tex, Tempest::Sampler::nearest());
            enc.setBinding(4, voteTable);
            enc.setBinding(5, hashTable);
            enc.setBinding(6, probesSsbo);
            enc.setBinding(7, freeList);
            enc.setBinding(8, newList);
            enc.setBinding(9, voteTiles);
            enc.setPushData(push1);
            enc.setPipeline(shaders63.probeAlocation);
            enc.dispatchThreads(1u, 1u);
          }
          device.submit(cmd).wait();
        }
        ProbesHeader63 hdrAfter{};
        device.readBytes(probesSsbo, &hdrAfter, sizeof(hdrAfter));
        require(hdrAfter.count == hdrBefore.count && hdrAfter.newCount == hdrBefore.newCount,
                "1x1 stride=2 jitter=(1,1) probeAlocation tidSh guard must exit cleanly without allocating");
        std::cout << "GPU Stage 6.3a 4-frame stride=2 GI-Alloc + 1x1 edge guard: OK (probes=" << hdrAfter.count << ")\n";
      }

      // 2. Seeded probes compaction contract (probeClear + probeMakeHash + probeMakeHashOrdered) + hashTable invariant.
      {
        const auto hashBucket = [&](int32_t gx) -> uint32_t {
          uint32_t h = uint32_t(gx) * 374761393u;
          h ^= h >> 15u;
          h *= 0x85EBCA6Bu;
          h ^= h >> 13u;
          h *= 0xC2B2AE35u;
          h ^= h >> 16u;
          return h % HashLen;
          };

        auto uploadSeededProbes = [&]() {
          std::vector<uint8_t> buf(sizeof(ProbesHeader63) + size_t(MaxProbes) * sizeof(Probe63), 0);
          auto* hdr = reinterpret_cast<ProbesHeader63*>(buf.data());
          hdr->count    = 8u;
          hdr->newCount = 2u;
          hdr->frame    = 5u;
          auto* pr = reinterpret_cast<Probe63*>(buf.data() + sizeof(ProbesHeader63));
          for(uint32_t i = 0u; i < 8u; ++i) {
            pr[i].pos[0]  = float(i) * 25.f;
            pr[i].pNext   = EmptySlot;
            pr[i].lastUse = 100u + i;
            }
          pr[0].bits = TracedBit | NewBit;                  // sky, fresh -> lighting only
          pr[1].bits = TracedBit | SeenBit;                 // active seen -> both
          pr[2].bits = TracedBit | SeenBit;                 // active seen -> both
          pr[3].bits = TracedBit;                           // offscreen, frame 5 + id 3 = 8 % 2 == 0 -> on-turn
          pr[4].bits = TracedBit;                           // offscreen, frame 5 + id 4 = 9 % 2 == 1 -> off-turn (must still be in hashTable!)
          pr[5].bits = TracedBit | NewBit;                  // fresh traced -> lighting + hashTable only
          pr[6].bits = NewBit;                              // fresh untraced -> lighting only, NOT hashTable
          pr[7].bits = UnusedBit | TracedBit | SeenBit;     // dead -> excluded everywhere
          probesSsbo.update(buf.data(), 0, buf.size());
          };

        // Poison activeProbes first to prove probeClear resets all three headers to {0,1,1,0}.
        std::vector<uint32_t> poison(12u + 2u * MaxProbes, 99u);
        activeProbes.update(poison.data(), 0, poison.size() * sizeof(uint32_t));
        {
          struct PushClear { uint32_t frame, expireAge, reserve, lightReset; } pushClear = {5u, 100u, 8u, 0u};
          auto cmd = device.commandBuffer();
          {
            auto enc = cmd.startEncoding(device);
            enc.setFramebuffer({});
            enc.setBinding(0, voteTable);
            enc.setBinding(1, hashTable);
            enc.setBinding(2, probesSsbo);
            enc.setBinding(3, freeList);
            enc.setBinding(5, newList);
            enc.setBinding(6, voteTiles);
            enc.setBinding(7, requests);
            enc.setBinding(8, activeProbes);
            enc.setPushData(pushClear);
            enc.setPipeline(shaders63.probeClear);
            enc.dispatchThreads(64u);
          }
          device.submit(cmd).wait();
        }
        std::vector<uint32_t> clearedHdr(12u, 0u);
        device.readBytes(activeProbes, clearedHdr.data(), clearedHdr.size() * sizeof(uint32_t));
        require(clearedHdr[0] == 0u && clearedHdr[1] == 1u && clearedHdr[2] == 1u && clearedHdr[3] == 0u &&
                clearedHdr[4] == 0u && clearedHdr[5] == 1u && clearedHdr[6] == 1u && clearedHdr[7] == 0u &&
                clearedHdr[8] == 0u && clearedHdr[9] == 1u && clearedHdr[10] == 1u && clearedHdr[11] == 0u,
                "probeClear must reset all three activeProbes indirect command headers to {0,1,1,0}");

        uploadSeededProbes();
        {
          struct PushHash { uint32_t frameId, offPeriod, perProbe, maxProbes; } pushHash = {5u, 2u, 32u, MaxProbes};
          auto cmd = device.commandBuffer();
          {
            auto enc = cmd.startEncoding(device);
            enc.setFramebuffer({});
            enc.setBinding(0, voteTable);
            enc.setBinding(1, hashTable);
            enc.setBinding(2, probesSsbo);
            enc.setBinding(3, freeList);
            enc.setBinding(5, newList);
            enc.setBinding(6, voteTiles);
            enc.setPipeline(shaders63.probeClearHash);
            enc.dispatchThreads(HashLen);
            enc.setBinding(8, activeProbes);
            enc.setPushData(pushHash);
            enc.setPipeline(shaders63.probeMakeHash);
            enc.dispatchThreads(MaxProbes);
          }
          device.submit(cmd).wait();
        }

        std::vector<uint32_t> act(12u + 2u * MaxProbes, 0u);
        device.readBytes(activeProbes, act.data(), act.size() * sizeof(uint32_t));
        require(act[0] == 2u && act[1] == 1u && act[2] == 1u && act[3] == 3u,
                "probeMakeHash relightCmd must be {2,1,1,3} for seeded probes");
        require(act[4] == 2u && act[5] == 1u && act[6] == 1u && act[7] == 2u,
                "probeMakeHash relightNewCmd must be {2,1,1,2} when newCount==2");
        require(act[8] == 6u && act[9] == 1u && act[10] == 1u && act[11] == 6u,
                "probeMakeHash lightingCmd must be {6,1,1,6} for seeded probes");

        std::vector<uint32_t> rIds(act.begin() + 12u, act.begin() + 15u);
        std::vector<uint32_t> lIds(act.begin() + 12u + MaxProbes, act.begin() + 12u + MaxProbes + 6u);
        std::sort(rIds.begin(), rIds.end());
        std::sort(lIds.begin(), lIds.end());
        require((rIds == std::vector<uint32_t>{1u, 2u, 3u}),
                "relight ids[] must contain exactly {1,2,3} (zero dead, fresh, or off-turn probes)");
        require((lIds == std::vector<uint32_t>{0u, 1u, 2u, 3u, 5u, 6u}),
                "lighting ids[] must contain exactly {0,1,2,3,5,6} (zero dead or off-turn probes)");

        std::vector<uint32_t> htOut(HashLen, 0u);
        device.readBytes(hashTable, htOut.data(), htOut.size() * sizeof(uint32_t));
        for(uint32_t i = 1u; i <= 5u; ++i)
          require(htOut[hashBucket(int32_t(i))] == i,
                  "all live traced probes (including offscreen off-turn probe 4) must remain in hashTable");
        require(htOut[hashBucket(6)] == EmptySlot && htOut[hashBucket(7)] == EmptySlot,
                "untraced probe 6 and dead probe 7 must not be inserted into hashTable");

        // Also test probeMakeHashOrdered on the exact same seeded probes.
        uploadSeededProbes();
        {
          struct PushClear { uint32_t frame, expireAge, reserve, lightReset; } pushClear = {5u, 100u, 8u, 0u};
          struct PushHash  { uint32_t frameId, offPeriod, perProbe, maxProbes; } pushHash = {5u, 2u, 32u, MaxProbes};
          auto cmd = device.commandBuffer();
          {
            auto enc = cmd.startEncoding(device);
            enc.setFramebuffer({});
            enc.setBinding(0, voteTable);
            enc.setBinding(1, hashTable);
            enc.setBinding(2, probesSsbo);
            enc.setBinding(3, freeList);
            enc.setBinding(5, newList);
            enc.setBinding(6, voteTiles);
            enc.setBinding(7, requests);
            enc.setBinding(8, activeProbes);
            enc.setPushData(pushClear);
            enc.setPipeline(shaders63.probeClear);
            enc.dispatchThreads(64u);
          }
          device.submit(cmd).wait();
          uploadSeededProbes();
          cmd = device.commandBuffer();
          {
            auto enc = cmd.startEncoding(device);
            enc.setFramebuffer({});
            enc.setBinding(0, voteTable);
            enc.setBinding(1, hashTable);
            enc.setBinding(2, probesSsbo);
            enc.setBinding(3, freeList);
            enc.setBinding(5, newList);
            enc.setBinding(6, voteTiles);
            enc.setPipeline(shaders63.probeClearHash);
            enc.dispatchThreads(HashLen);
            enc.setBinding(8, activeProbes);
            enc.setPushData(pushHash);
            enc.setPipeline(shaders63.probeMakeHashOrdered);
            enc.dispatchThreads(MaxProbes);
          }
          device.submit(cmd).wait();
        }
        std::vector<uint32_t> actOrd(12u + 2u * MaxProbes, 0u);
        device.readBytes(activeProbes, actOrd.data(), actOrd.size() * sizeof(uint32_t));
        require(actOrd[4] == 2u && actOrd[5] == 1u && actOrd[6] == 1u && actOrd[7] == 2u,
                "probeMakeHashOrdered relightNewCmd must match {2,1,1,2}");
        require(actOrd[3] >= 2u && actOrd[3] <= 4u && actOrd[11] == actOrd[3] + 3u,
                "probeMakeHashOrdered active counts must include seen/fresh probes and subset of offscreen probes");
        require(actOrd[0] == GiOpt::relightWorkgroups(actOrd[3], 8u) && actOrd[8] == actOrd[11],
                "probeMakeHashOrdered workgroup counts must match compacted probe counts");
        std::vector<int32_t> freeOut(1u + 8u, 0);
        device.readBytes(freeList, freeOut.data(), freeOut.size() * sizeof(int32_t));
        for(uint32_t i = 0u; i < 7u; ++i)
          require(uint32_t(freeOut[1u + i]) == 100u + i,
                  "probeMakeHashOrdered must snapshot lastUse for all live probes");

        // 3. Zero-probe indirect dispatch on all three GI-Lighting pipelines (probeRelight, probeRelightNew, probeLighting).
        std::vector<uint8_t> zeroBuf(sizeof(ProbesHeader63) + sizeof(Probe63), 0);
        auto* zHdr = reinterpret_cast<ProbesHeader63*>(zeroBuf.data());
        zHdr->count    = 1u;
        zHdr->newCount = 0u;
        zHdr->frame    = 1u;
        auto* zPr = reinterpret_cast<Probe63*>(zeroBuf.data() + sizeof(ProbesHeader63));
        zPr[0].pNext = EmptySlot;
        zPr[0].bits  = TracedBit; // offscreen sky probe at frameId=1, offPeriod=2 -> (1+0)%2 != 0 -> zero active probes
        {
          struct PushClear { uint32_t frame, expireAge, reserve, lightReset; } pushClear = {1u, 100u, 8u, 0u};
          auto cmd = device.commandBuffer();
          {
            auto enc = cmd.startEncoding(device);
            enc.setFramebuffer({});
            enc.setBinding(0, voteTable);
            enc.setBinding(1, hashTable);
            enc.setBinding(2, probesSsbo);
            enc.setBinding(3, freeList);
            enc.setBinding(5, newList);
            enc.setBinding(6, voteTiles);
            enc.setBinding(7, requests);
            enc.setBinding(8, activeProbes);
            enc.setPushData(pushClear);
            enc.setPipeline(shaders63.probeClear);
            enc.dispatchThreads(64u);
          }
          device.submit(cmd).wait();
        }
        probesSsbo.update(zeroBuf.data(), 0, zeroBuf.size());
        {
          struct PushHash { uint32_t frameId, offPeriod, perProbe, maxProbes; } pushHash = {1u, 2u, 32u, MaxProbes};
          auto cmd = device.commandBuffer();
          {
            auto enc = cmd.startEncoding(device);
            enc.setFramebuffer({});
            enc.setBinding(0, voteTable);
            enc.setBinding(1, hashTable);
            enc.setBinding(2, probesSsbo);
            enc.setBinding(3, freeList);
            enc.setBinding(5, newList);
            enc.setBinding(6, voteTiles);
            enc.setPipeline(shaders63.probeClearHash);
            enc.dispatchThreads(HashLen);
            enc.setBinding(8, activeProbes);
            enc.setPushData(pushHash);
            enc.setPipeline(shaders63.probeMakeHash);
            enc.dispatchThreads(MaxProbes);
          }
          device.submit(cmd).wait();
        }
        std::vector<uint32_t> zeroCmd(12u, 99u);
        device.readBytes(activeProbes, zeroCmd.data(), zeroCmd.size() * sizeof(uint32_t));
        for(uint32_t base : {0u, 4u, 8u})
          require(zeroCmd[base + 0u] == 0u && zeroCmd[base + 1u] == 1u &&
                  zeroCmd[base + 2u] == 1u && zeroCmd[base + 3u] == 0u,
                  "zero-probe activeProbes header must be {0,1,1,0}");

        // Execute dispatchIndirect(0 / 16 / 32) on probeRelight, probeRelightNew, probeLighting.
        RtScene localRtScene;
        SceneGlobals::UboGlobal uboZero {};
        uboZero.exposure = 1.f;
        const auto uboZeroSsbo = device.ssbo(&uboZero, sizeof(uboZero));
        const std::vector<uint32_t> bvhDummy(64u, 0u);
        const auto lightsBvh = device.ssbo(bvhDummy);

        Tempest::Pixmap pDiff(16u, 16u, Tempest::TextureFormat::RGBA8);
        Tempest::Pixmap pNorm(16u, 16u, Tempest::TextureFormat::RGBA8);
        Tempest::Pixmap pRayT(16u, 16u, Tempest::TextureFormat::R16);
        Tempest::Pixmap pSky (16u, 16u, Tempest::TextureFormat::RGBA16F);
        std::memset(pDiff.data(), 0, pDiff.dataSize());
        std::memset(pNorm.data(), 0, pNorm.dataSize());
        std::memset(pRayT.data(), 0, pRayT.dataSize());
        std::memset(pSky.data(),  0, pSky.dataSize());
        const auto pDiffTex = device.texture(pDiff, false);
        const auto pNormTex = device.texture(pNorm, false);
        const auto pRayTTex = device.texture(pRayT, false);
        const auto pSkyTex  = device.texture(pSky,  false);

        auto pRadianceImg = device.image2d(Tempest::TextureFormat::R32U,    16u, 16u);
        auto pLightingImg = device.image2d(Tempest::TextureFormat::RGBA16F, 64u, 2u);
        const std::vector<uint16_t> sentinelIrr(64u * 2u * 4u, 0x3C00u); // 1.0f in FP16
        Tempest::Pixmap sentinelIrrPm(64u, 2u, Tempest::TextureFormat::RGBA16F);
        std::memcpy(sentinelIrrPm.data(), sentinelIrr.data(), sentinelIrr.size() * sizeof(uint16_t));
        const auto sentinelIrrTex = device.texture(sentinelIrrPm, false);

        struct PushLight63 {
          float    alpha;
          uint32_t frameId;
          uint32_t relitPeriod;
          uint32_t offPeriod;
          float    hitRadius;
          uint32_t maxRequests;
          uint32_t activeDispatch;
          uint32_t maxProbes;
          } pushLight = {0.15f, 1u, 8u, 2u, 100.f, 64u, 1u, MaxProbes};

        {
          auto cmd = device.commandBuffer();
          {
            auto enc = cmd.startEncoding(device);
            enc.setFramebuffer({});
            localRtScene.commit(enc, 0u);
            enc.setBinding(0, pLightingImg);
            enc.setBinding(1, sentinelIrrTex, Tempest::Sampler::nearest());
            enc.setPipeline(shaders63.copyImg);
            enc.dispatchThreads(64u, 2u);

            enc.setPushData(pushLight);
            enc.setBinding(0,  uboZeroSsbo);
            enc.setBinding(2,  pDiffTex, Tempest::Sampler::nearest());
            enc.setBinding(3,  pNormTex, Tempest::Sampler::nearest());
            enc.setBinding(4,  pRayTTex, Tempest::Sampler::nearest());
            enc.setBinding(5,  pSkyTex,  Tempest::Sampler::bilinear());
            enc.setBinding(6,  localRtScene.tlas);
            enc.setBinding(7,  Tempest::Sampler::bilinear());
            enc.setBinding(8,  localRtScene.textures());
            enc.setBinding(9,  localRtScene.vbo);
            enc.setBinding(10, localRtScene.ibo);
            enc.setBinding(11, localRtScene.rtDesc);
            enc.setBinding(12, sentinelIrrTex, Tempest::Sampler::nearest());
            enc.setBinding(13, hashTable);
            enc.setBinding(14, probesSsbo);
            enc.setBinding(15, lightsBvh);
            enc.setBinding(16, pRadianceImg);
            enc.setBinding(17, newList);
            enc.setBinding(18, voteTable);
            enc.setBinding(19, requests);
            enc.setBinding(21, activeProbes);

            enc.setPipeline(shaders63.probeRelight);
            enc.dispatchIndirect(activeProbes, 0u);
            enc.setPipeline(shaders63.probeRelightNew);
            enc.dispatchIndirect(activeProbes, 16u);
            enc.setBinding(1, pLightingImg);
            enc.setPipeline(shaders63.probeLighting);
            enc.dispatchIndirect(activeProbes, 32u);
          }
          device.submit(cmd).wait();
        }
        const auto irrAfterZero = device.readPixels(pLightingImg);
        const auto* irrWords = reinterpret_cast<const uint16_t*>(irrAfterZero.data());
        for(size_t i = 0u; i < 64u * 2u * 4u; ++i)
          require(irrWords[i] == 0x3C00u,
                  "zero-probe dispatchIndirect on probeRelight/New/Lighting must execute cleanly with zero writes");
        std::cout << "GPU Stage 6.3b compaction + ordered + zero-probe indirect dispatch: OK\n";
      }

      // 4. Full Renderer::draw() RT-GI parity, teleport warmup, and 60 FPS convergence over the sunset when doRtScene is active.
      if(Shaders::options().doRtScene && ::Settings::options().doGi != GiMethod::IrrC) {
        const int savedTaa  = ::Settings::getI("INTERNAL", "taa");
        const int savedSsao = ::Settings::getI("ENGINE",   "zCloudShadowScale");
        const int64_t savedTime = services.game.time;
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

        auto renderRtStep = [&](uint32_t dtMs) -> Tempest::Pixmap {
          const auto fId = uint8_t((step++) % Resources::MaxFramesInFlight);
          Resources::resetRecycled(fId);
          Resources::updateTextures(nullptr);
          services.game.ticks += dtMs;
          Tempest::CommandBuffer cmd;
          {
            auto enc = cmd.startEncoding(device);
            renderer.draw(frame, enc, fId, view, camera);
          }
          device.submit(cmd).wait();
          auto pix = device.readPixels(frame);
          if(pix.format() != Tempest::TextureFormat::RGBA8)
            pix = Tempest::Pixmap(pix, Tempest::TextureFormat::RGBA8);
          return pix;
          };

        // 4a. Steady-camera parity (Stage 6.3 ON vs legacy OFF, MAE <= 0.3/255).
        auto runSteadyRt = [&](bool optOn) -> Tempest::Pixmap {
          GiOpt::setAllocStrideOverride(optOn ? 2u : 1u);
          GiOpt::setActiveDispatchOverride(optOn);
          GiOpt::setStableRelitOverride(optOn);
          camera.setPosition({0.f, 100.f, 400.f});
          services.game.time = 12 * 3600 * 1000;
          renderer.onWorldChanged();
          renderer.resetTemporal();
          Tempest::Pixmap last;
          for(int i = 0; i < 12; ++i)
            last = renderRtStep(16u);
          return last;
          };
        (void)runSteadyRt(true);
        ::usleep(30000);
        const auto rtOnImg  = runSteadyRt(true);
        const auto rtOffImg = runSteadyRt(false);
        int maxRtDiff = 0;
        const double rtMae = imageMae(rtOnImg, rtOffImg, 0, 0, 256, 256, maxRtDiff);
        std::cout << "GPU Stage 6.3 steady RT-GI parity: mae=" << rtMae << " (max=" << maxRtDiff << ")\n";
        require(rtMae <= 0.3, "Stage 6.3 steady-camera RT-GI must match legacy within 0.3/255 MAE");

        // 4b. Teleport warmup (>500 cm jump -> frame 1 matches stride=1).
        (void)runSteadyRt(true);
        camera.setPosition({0.f, 100.f, 950.f}); // +550 cm jump
        const auto jumpOnImg = renderRtStep(16u);

        GiOpt::setAllocStrideOverride(1u);
        GiOpt::setActiveDispatchOverride(false);
        GiOpt::setStableRelitOverride(false);
        camera.setPosition({0.f, 100.f, 400.f});
        renderer.onWorldChanged();
        renderer.resetTemporal();
        for(int i = 0; i < 12; ++i)
          (void)renderRtStep(16u);
        camera.setPosition({0.f, 100.f, 950.f});
        const auto jumpOffImg = renderRtStep(16u);
        int maxJumpDiff = 0;
        const double jumpMae = imageMae(jumpOnImg, jumpOffImg, 0, 0, 256, 256, maxJumpDiff);
        std::cout << "GPU Stage 6.3 teleport warmup parity: mae=" << jumpMae << " (max=" << maxJumpDiff << ")\n";
        require(jumpMae <= 0.3, "Stage 6.3 teleport warmup frame 1 must match full-res stride=1 within 0.3/255 MAE");

        // 4c. The sun sets (Sky::updateLight: 21:33) in steps below giDayJump, so the probes are not lit anew: at 60 FPS
        // their light must follow within 10% by 1.1 s = 66 frames.
        GiOpt::setAllocStrideOverride(2u);
        GiOpt::setActiveDispatchOverride(true);
        GiOpt::setStableRelitOverride(true);
        camera.setPosition({0.f, 100.f, 400.f});
        constexpr int64_t MinuteMs = 60 * 1000;
        constexpr int64_t NightMs  = (21 * 60 + 43) * MinuteMs;
        constexpr int64_t DayMs    = NightMs - 18 * MinuteMs;

        // The sky fills most of the frame and follows the clock at once, so only the prop in the centre is measured.
        auto propLuma = [&](const Tempest::Pixmap& p) -> double {
          const auto* d = reinterpret_cast<const uint8_t*>(p.data());
          double sum = 0.0;
          for(uint32_t y = 80u; y < 176u; ++y)
            for(uint32_t x = 80u; x < 176u; ++x) {
              const size_t i = (size_t(y) * p.w() + x) * 4u;
              sum += 0.2126 * double(d[i + 0u]) + 0.7152 * double(d[i + 1u]) + 0.0722 * double(d[i + 2u]);
              }
          return sum / (96.0 * 96.0);
          };
        auto settleAt = [&](int64_t time, int frames) -> double {
          services.game.time = time;
          renderer.onWorldChanged();
          renderer.resetTemporal();
          double luma = 0.0;
          for(int i = 0; i < frames; ++i)
            luma = propLuma(renderRtStep((i % 3 == 0) ? 16u : 17u));
          return luma;
          };
        auto sunHeight = [&]() { return view.sky().sunLight().dir().y; };

        const auto lightResets = std::make_shared<int>(0);
        Tempest::Log::setOutputCallback([lightResets](Tempest::Log::Mode, const char* text) {
          if(std::strstr(text, "gi probes lit anew") != nullptr)
            ++*lightResets;
          });

        // One step above giDayJump: the log does tell of a reset.
        (void)settleAt(DayMs, 24);
        services.game.time = NightMs;
        (void)renderRtStep(17u);
        const int jumpResets = *lightResets;

        const double nightLuma = settleAt(NightMs, 72);
        const double dayLuma   = settleAt(DayMs, 24);
        const float  daySun    = sunHeight();
        services.game.time += 9 * MinuteMs;
        (void)renderRtStep(17u);
        services.game.time = NightMs;
        const double staleLuma = propLuma(renderRtStep(17u));
        const float  nightSun  = sunHeight();
        double convLuma = staleLuma;
        for(int i = 1; i < 66; ++i)
          convLuma = propLuma(renderRtStep((i % 3 == 0) ? 16u : 17u));
        const int stepResets = *lightResets - jumpResets;
        Tempest::Log::setOutputCallback({});

        auto relErr = [&](double luma) { return std::abs(luma - nightLuma) / std::max(nightLuma, 1.0); };
        std::cout << "GPU Stage 6.3 60 FPS sunset convergence: day=" << dayLuma << " stale=" << staleLuma
                  << " conv=" << convLuma << " night=" << nightLuma << " staleErr=" << relErr(staleLuma)
                  << " relErr=" << relErr(convLuma) << " sun=" << daySun << "->" << nightSun
                  << " resets=" << jumpResets << "/" << stepResets << "\n";
        require(daySun > 0.f && nightSun < 0.f, "Stage 6.3 convergence must cross the sunset of Sky::updateLight");
        require(jumpResets == 1 && stepResets == 0, "only a step above 10 minutes may light the probes anew");
        require(relErr(staleLuma) > 0.10, "the day's light left in the probes must be visible right after the sunset");
        require(relErr(convLuma) <= 0.10, "Stage 6.3 60 FPS convergence must settle within 10% of steady night by 1.1 s");

        GiOpt::setAllocStrideOverride(std::nullopt);
        GiOpt::setActiveDispatchOverride(std::nullopt);
        GiOpt::setStableRelitOverride(std::nullopt);
        setGiActive(giInitiallyActive);
        services.game.time = savedTime;
        ::Settings::setI("ENGINE",   "zCloudShadowScale", savedSsao);
        ::Settings::setI("INTERNAL", "taa", savedTaa);
        renderer.onWorldChanged();
        device.waitIdle();
        }
    }
}

}
