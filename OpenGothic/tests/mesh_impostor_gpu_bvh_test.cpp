#include "mesh_impostor_test_common.h"

#include "camera.h"
#include "meshclusterlod.h"
#include "resources.h"
#include "graphics/clusterpagepool.h"
#include "graphics/displacement.h"
#include "graphics/mesh/clusterlod.h"
#include "graphics/mesh/clusterpages.h"
#include "graphics/sceneglobals.h"
#include "graphics/shaders.h"

#include <Tempest/AbstractGraphicsApi>
#include <Tempest/CommandBuffer>
#include <Tempest/Device>
#include <Tempest/Fence>
#include <Tempest/Matrix4x4>
#include <Tempest/Pixmap>
#include <Tempest/StorageBuffer>
#include <Tempest/Texture2d>
#include <Tempest/Vec>

#include <miniz.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iostream>
#include <limits>
#include <span>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <unistd.h>

namespace mesh_impostor_test {

void runGpuBvhAndDispMatTests(const Fixture& fx, Tempest::Device& device) {
  // Step 1.4 contract: bit-exact GPU BVH traversal (cluster_bvh_cull.comp) cut parity vs
  // GPU flat page-task traversal (cluster_page_cull.comp) AND CPU oracles
  // (ClusterPages::selectCutBvh & ClusterLod::selectCut) on real GPU hardware.
  {
  // Build a 40x40 displaced grid (3200 triangles) so ClusterPages::build produces multiple
  // 64 KiB pages (Root + Streaming) and a multi-level 4-way BVH.
  std::vector<ClusterLod::Vertex> verts;
  constexpr uint32_t N = 40u;
  verts.reserve((N + 1u) * (N + 1u));
  for(uint32_t y = 0; y <= N; ++y) {
    for(uint32_t x = 0; x <= N; ++x) {
      const float fx = (float(x) / float(N) - 0.5f) * 800.f;
      const float fy = (float(y) / float(N) - 0.5f) * 800.f;
      const float fz = 32.f * std::sin(fx * 0.025f) * std::cos(fy * 0.025f) +
                       10.f * std::sin((fx + fy) * 0.07f);
      ClusterLod::Vertex v {};
      v.position = {fx, fy, fz};
      v.normal   = {0.f, 0.f, 1.f};
      v.uv       = {float(x) / float(N), float(y) / float(N)};
      v.color    = 0xFFFFFFFFu;
      verts.push_back(v);
      }
    }
  std::vector<ClusterLod::Triangle> tris;
  tris.reserve(N * N * 2u);
  for(uint32_t y = 0; y < N; ++y) {
    for(uint32_t x = 0; x < N; ++x) {
      const uint32_t i0 = y * (N + 1u) + x;
      const uint32_t i1 = i0 + 1u;
      const uint32_t i2 = i0 + (N + 1u);
      const uint32_t i3 = i2 + 1u;
      tris.push_back({{i0, i1, i2}, 0u, false});
      tris.push_back({{i1, i3, i2}, 0u, false});
      }
    }
  std::vector<uint8_t> boundary(verts.size(), 0u);
  const auto graph = ClusterLod::build(verts, tris, boundary);
  require(graph.clusters.size() >= 64u, "BVH parity mesh must produce a multi-level cluster graph");

  const auto dummyGlb = fx.root / "bvh_parity.glb";
  const std::string dummyPayload = "bvh-parity-glb-placeholder";
  {
    std::ofstream out(dummyGlb, std::ios::binary);
    out.write(dummyPayload.data(), std::streamsize(dummyPayload.size()));
  }
  const uint32_t dummyCrc = uint32_t(mz_crc32(MZ_CRC32_INIT,
                                              reinterpret_cast<const unsigned char*>(dummyPayload.data()),
                                              dummyPayload.size()));
  MeshClusterLod::write(dummyGlb, dummyPayload.size(), dummyCrc, graph, MeshClusterLod::CurrentVersion);

  auto pagedFile = MeshClusterLod::readPaged(dummyGlb, dummyPayload.size(), dummyCrc);
  auto pagedMeta = MeshClusterLod::readPagedMetadata(dummyGlb, dummyPayload.size(), dummyCrc);
  require(pagedFile.has_value() && pagedMeta.has_value(), "BVH parity .clod v3 must load cleanly");
  const auto& cpuAsset = pagedFile->asset;
  require(cpuAsset.pages.size() >= 2u && cpuAsset.bvhNodes.size() >= 2u,
          "BVH parity asset must have >=2 pages and multi-node 4-way BVH");

  auto& pool = ClusterPagePool::inst();
  auto poolAsset = pool.registerAsset(std::move(*pagedMeta), {uint32_t(graph.clusters.size())});
  require(poolAsset != nullptr, "ClusterPagePool::registerAsset must succeed for BVH parity asset");

  const int parityOwnerTag = 0x50415249;
  const uint32_t pagedInstId = pool.addInstance(&parityOwnerTag, *poolAsset,
                                                ClusterPages::InvalidIndex, 0u, 0u,
                                                ClusterPages::InvalidIndex, false);
  require(pagedInstId != ClusterPagePool::InvalidInstance, "ClusterPagePool::addInstance must succeed");

  struct IndirectCmdCpu {
    uint32_t vertexCount   = 0;
    uint32_t instanceCount = 0;
    uint32_t firstVertex   = 0;
    uint32_t firstInstance = 0;
    uint32_t writeOffset   = 0;
    };
  const uint32_t maxClusters = uint32_t(graph.clusters.size()) + 16u;
  const uint32_t cmdCapVal = maxClusters;
  auto cmdCapsGpu   = device.ssbo(&cmdCapVal, sizeof(cmdCapVal));
  const uint32_t zeroPad[64] = {};
  auto dummyInstGpu = device.ssbo(zeroPad, sizeof(zeroPad));
  auto dummyBktGpu  = device.ssbo(zeroPad, sizeof(zeroPad));
  auto visGpu       = device.ssbo(Tempest::BufferHeap::Device, Tempest::Uninitialized, size_t(maxClusters) * 16u);
  auto visRead      = device.ssbo(Tempest::BufferHeap::Readback, Tempest::Uninitialized, size_t(maxClusters) * 16u);
  auto indGpu       = device.ssbo(Tempest::BufferHeap::Device, Tempest::Uninitialized, sizeof(IndirectCmdCpu));
  auto indRead      = device.ssbo(Tempest::BufferHeap::Readback, Tempest::Uninitialized, sizeof(IndirectCmdCpu));

  SceneGlobals scene;
  constexpr uint32_t W = 1280u, H = 720u;
  constexpr float zNear = 10.f, zFar = 50000.f;
  Camera parityCam;
  parityCam.setViewport(W, H);
  parityCam.setAngles({0.f, 0.f});

  uint32_t pStep = 0;
  auto setupScene = [&](Tempest::Vec3 camPos, float yawDeg) {
    parityCam.setPosition(camPos);
    parityCam.setAngles({0.f, yawDeg});
    const auto viewM = parityCam.view();
    const auto projM = parityCam.projective();
    Tempest::Matrix4x4 sh[2] = {Tempest::Matrix4x4::mkIdentity(), Tempest::Matrix4x4::mkIdentity()};
    scene.setViewProject(viewM, projM, zNear, zFar, sh);
    };

  // Stream all pages of our parity asset into residency (uses real async IO + GPU feedback).
  ::setenv("OPENGOTHIC_CLUSTER_BVH", "1", 1);
  setupScene({0.f, 0.f, -2000.f}, 0.f);
  for(int iter = 0; iter < 40; ++iter) {
    const uint8_t fId = uint8_t((pStep++) % Resources::MaxFramesInFlight);
    Resources::resetRecycled(fId);
    const IndirectCmdCpu clearInd {};
    auto clearSrc = device.ssbo(Tempest::BufferHeap::Upload, &clearInd, sizeof(clearInd));
    scene.commitUbo(fId);
    Tempest::CommandBuffer cmd;
    {
      auto enc = cmd.startEncoding(device);
      pool.prepareFrame(enc, fId);
      enc.setFramebuffer({});
      enc.setBinding(0, indGpu);
      enc.setBinding(1, clearSrc);
      enc.setPipeline(Shaders::inst().copyBuf);
      enc.dispatchThreads(sizeof(IndirectCmdCpu) / 4u);
      pool.cullView(&parityOwnerTag, enc, scene, SceneGlobals::V_Main,
                    visGpu, indGpu, cmdCapsGpu, dummyInstGpu, dummyBktGpu,
                    nullptr, false, true, 0.f, parityCam.projective().at(1, 1), float(H),
                    Tempest::Vec4(0.f, 0.f, -2000.f, 0.f), Tempest::Vec4(0.f, 0.f, 1.f, 0.f),
                    0u, false);
      pool.recordFeedbackReadback(enc, fId);
    }
    device.submit(cmd).wait();
    Resources::recycle(std::move(clearSrc));

    // Check if all pages of poolAsset are resident via pageTableSsbo readback.
    std::vector<uint32_t> pt(poolAsset->pageTableOffset + poolAsset->pageCount, ClusterPages::InvalidIndex);
    device.readBytes(pool.pageTableSsbo(), pt.data(), pt.size() * sizeof(uint32_t));
    bool allRes = true;
    for(uint32_t p = 0; p < poolAsset->pageCount; ++p)
      if(pt[poolAsset->pageTableOffset + p] == ClusterPages::InvalidIndex)
        allRes = false;
    if(allRes)
      break;
    ::usleep(10000);
    }

  std::vector<uint32_t> pageTableSnap(poolAsset->pageTableOffset + poolAsset->pageCount, ClusterPages::InvalidIndex);
  device.readBytes(pool.pageTableSsbo(), pageTableSnap.data(), pageTableSnap.size() * sizeof(uint32_t));
  std::unordered_map<uint32_t, uint32_t> slotToLocalPage;
  for(uint32_t lp = 0; lp < poolAsset->pageCount; ++lp) {
    const uint32_t sl = pageTableSnap[poolAsset->pageTableOffset + lp];
    require(sl != ClusterPages::InvalidIndex, "all parity asset pages must become resident on GPU");
    slotToLocalPage[sl] = lp;
    }

  auto runGpuCut = [&](bool useBvh, bool ordered, Tempest::Vec3 camPos, float yawDeg, float lodPx) -> std::vector<uint32_t> {
    ::setenv("OPENGOTHIC_CLUSTER_BVH", useBvh ? "1" : "0", 1);
    setupScene(camPos, yawDeg);
    const uint8_t fId = uint8_t((pStep++) % Resources::MaxFramesInFlight);
    Resources::resetRecycled(fId);
    const IndirectCmdCpu clearInd {};
    auto clearSrc = device.ssbo(Tempest::BufferHeap::Upload, &clearInd, sizeof(clearInd));
    scene.commitUbo(fId);
    Tempest::CommandBuffer cmd;
    {
      auto enc = cmd.startEncoding(device);
      pool.prepareFrame(enc, fId);
      enc.setFramebuffer({});
      enc.setBinding(0, indGpu);
      enc.setBinding(1, clearSrc);
      enc.setPipeline(Shaders::inst().copyBuf);
      enc.dispatchThreads(sizeof(IndirectCmdCpu) / 4u);
      pool.cullView(&parityOwnerTag, enc, scene, SceneGlobals::V_Main,
                    visGpu, indGpu, cmdCapsGpu, dummyInstGpu, dummyBktGpu,
                    nullptr, false, false, lodPx, parityCam.projective().at(1, 1), float(H),
                    Tempest::Vec4(camPos.x, camPos.y, camPos.z, 0.f), Tempest::Vec4(0.f, 0.f, 1.f, 0.f),
                    0u, ordered);
      enc.setFramebuffer({});
      enc.setBinding(0, indRead);
      enc.setBinding(1, indGpu);
      enc.setPipeline(Shaders::inst().copyBuf);
      enc.dispatchThreads(sizeof(IndirectCmdCpu) / 4u);
      enc.setBinding(0, visRead);
      enc.setBinding(1, visGpu);
      enc.setPipeline(Shaders::inst().copyBuf);
      enc.dispatchThreads(size_t(maxClusters) * 4u);
    }
    device.submit(cmd).wait();
    Resources::recycle(std::move(clearSrc));

    IndirectCmdCpu indOut {};
    device.readBytes(indRead, &indOut, sizeof(indOut));
    require(indOut.instanceCount <= maxClusters, "GPU emitted cluster count must fit capacity");
    std::vector<uint32_t> raw(size_t(indOut.instanceCount) * 4u);
    if(!raw.empty())
      device.readBytes(visRead, raw.data(), raw.size() * sizeof(uint32_t));

    std::vector<uint32_t> globalIds;
    globalIds.reserve(indOut.instanceCount);
    for(uint32_t i = 0; i < indOut.instanceCount; ++i) {
      const uint32_t packed = raw[size_t(i) * 4u + 1u];
      require((packed & 0x80000000u) != 0u, "emitted pagedMeshletId must have paged flag bit set");
      const uint32_t slot     = (packed >> 10u) & 0x1FFFFFu;
      const uint32_t localIdx = packed & 0x3FFu;
      const auto it = slotToLocalPage.find(slot);
      require(it != slotToLocalPage.end(), "emitted poolSlot must map to a parity asset page");
      const auto& ph = cpuAsset.pages[it->second];
      std::span<const uint8_t> pageBytes(cpuAsset.pageBlob.data() + ph.blobOffset, ph.byteSize);
      ClusterPages::InPageHeader hdr {};
      std::memcpy(&hdr, pageBytes.data(), sizeof(hdr));
      require(localIdx < hdr.clusterCount, "emitted localIdx must be in bounds");
      uint32_t gid = 0;
      std::memcpy(&gid, pageBytes.data() + size_t(hdr.clusterIdsWordOffset + localIdx) * 4u, 4u);
      globalIds.push_back(gid);
      }
    std::sort(globalIds.begin(), globalIds.end());
    const auto dupIt = std::adjacent_find(globalIds.begin(), globalIds.end());
    require(dupIt == globalIds.end(), "GPU cut must not emit duplicate clusters");
    return globalIds;
    };

  struct ParityCase {
    Tempest::Vec3 camPos;
    float         yawDeg;
    float         lodPx;
    bool          fullInFrustum;
    };
  const float kInf = std::numeric_limits<float>::infinity();
  const ParityCase cases[] = {
    {{0.f, 0.f, -2000.f},  0.f, 0.0f, true},  // forceL0
    {{0.f, 0.f, -2000.f},  0.f, 0.5f, true},  // fine cut
    {{0.f, 0.f, -2500.f},  0.f, 1.0f, true},  // mid cut
    {{0.f, 0.f, -3500.f},  0.f, 2.0f, true},  // coarse cut
    {{0.f, 0.f, -6000.f},  0.f, 4.0f, true},  // very coarse cut
    {{0.f, 0.f, -2500.f},  0.f, kInf, true},  // forceTop
    {{650.f, 0.f, -900.f}, 0.f, 1.0f, false}, // partial frustum culling
    {{-500.f, 300.f, -1100.f}, 25.f, 1.5f, false}, // angled frustum culling
    };

  for(const auto& tc : cases) {
    const auto gpuBvhPar = runGpuCut(true,  false, tc.camPos, tc.yawDeg, tc.lodPx);
    const auto gpuBvhOrd = runGpuCut(true,  true,  tc.camPos, tc.yawDeg, tc.lodPx);
    const auto gpuFlat   = runGpuCut(false, true,  tc.camPos, tc.yawDeg, tc.lodPx);
    require(gpuBvhPar == gpuBvhOrd, "GPU BVH parallel must match GPU BVH ordered bit-for-bit");
    require(gpuBvhPar == gpuFlat,   "GPU BVH must match GPU flat page-task culler bit-for-bit");
    if(tc.fullInFrustum) {
      ClusterLod::View lv {};
      lv.camera             = {tc.camPos.x, tc.camPos.y, tc.camPos.z};
      lv.verticalProjection = parityCam.projective().at(1, 1);
      lv.viewportHeight     = float(H);
      const auto cpuBvh  = ClusterPages::selectCutBvh(cpuAsset, lv, tc.lodPx);
      const auto cpuFlat = ClusterLod::selectCut(graph, lv, tc.lodPx);
      require(cpuBvh == cpuFlat,   "CPU selectCutBvh must match CPU ClusterLod::selectCut");
      require(gpuBvhPar == cpuBvh, "GPU cluster_bvh_cull.comp must match CPU selectCutBvh oracle bit-for-bit");
      }
    }
  std::cout << "GPU BVH cut parity: OK (8 views, pages=" << cpuAsset.pages.size()
            << ", bvhNodes=" << cpuAsset.bvhNodes.size()
            << ", clusters=" << graph.clusters.size() << ")\n";

  ::setenv("OPENGOTHIC_CLUSTER_BVH", "1", 1);
  pool.removeInstance(pagedInstId);

  // GPU Nanite Phase 3.1 contract:
  //   1. Frustum edge/corner bounds inflation with maxDisplacement = 10 cm (left/right/top/bottom + 4 corners).
  //   2. Hi-Z occlusion bounds inflation with maxDisplacement = 10 cm (occluder between undisplaced & displaced front).
  //   Both verified on GPU BVH (cluster_bvh_traverse + cluster_bvh_eval) and GPU Flat (cluster_page_cull).
  {
    ClusterLod::Graph quadGraph;
    constexpr float HalfQ = 5.f;
    quadGraph.vertices = {
      {{-HalfQ, -HalfQ, 0.f}, {0.f, 0.f, -1.f}, {0.f, 0.f}, 0xffffffffu},
      {{ HalfQ, -HalfQ, 0.f}, {0.f, 0.f, -1.f}, {1.f, 0.f}, 0xffffffffu},
      {{ HalfQ,  HalfQ, 0.f}, {0.f, 0.f, -1.f}, {1.f, 1.f}, 0xffffffffu},
      {{-HalfQ,  HalfQ, 0.f}, {0.f, 0.f, -1.f}, {0.f, 1.f}, 0xffffffffu},
      };
    quadGraph.vertexIndices = {0, 1, 2, 3};
    quadGraph.indices = {0, 1, 2, 0, 2, 3};
    const float quadR = std::sqrt(2.f) * HalfQ; // ~7.071 cm
    quadGraph.groups = {{{{0.f, 0.f, 0.f}, quadR}, kInf}};
    quadGraph.clusters = {{{{0.f, 0.f, 0.f}, quadR}, 0u, 0u, ClusterLod::NoGroup, 0u, 0u, 0u, 4u, 2u}};

    const auto dispGlb = fx.root / "disp_bounds_probe.glb";
    const std::string dispPayload = "disp-bounds-probe";
    textFile(dispGlb, dispPayload);
    const uint32_t dispCrc = uint32_t(mz_crc32(0, reinterpret_cast<const uint8_t*>(dispPayload.data()), dispPayload.size()));
    MeshClusterLod::write(dispGlb, dispPayload.size(), dispCrc, quadGraph, MeshClusterLod::CurrentVersion);
    auto dispMeta = MeshClusterLod::readPagedMetadata(dispGlb, dispPayload.size(), dispCrc);
    require(dispMeta.has_value(), "displacement bounds probe .clod v3 must load");
    const float bakedR = dispMeta->pages[0].bounds.radius;

    auto dispAsset = pool.registerAsset(std::move(*dispMeta), {1u});
    require(dispAsset != nullptr, "ClusterPagePool::registerAsset must succeed for displacement probe");
    const int dispOwnerTag = 0x44495350;
    const uint32_t dispInstId = pool.addInstance(&dispOwnerTag, *dispAsset, 0u, 0u, 0u, 0u, false, false);
    require(dispInstId != ClusterPagePool::InvalidInstance, "addInstance must succeed for displacement probe");

    struct InstanceGpu16 {
      float m[12] = {1,0,0, 0,1,0, 0,0,1, 0,0,0};
      float fatness = 0.f;
      uint32_t animPtr = 0u, deformPtr = 0u, deformCount = 0u;
      };
    static_assert(sizeof(InstanceGpu16) == 64);

    // Build a 16x16 R16 Hi-Z texture filled with a uniform occluder depth at viewZ = 388.0 cm.
    // Identity view (camera at exact origin looking along +Z): cluster at Z=400 cm has undisplaced front
    // at ~392.9 cm (behind 388 cm -> occluded) and +10 cm displaced front at ~382.9 cm (in front -> visible!).
    constexpr float HiZProbeZ = 400.f;
    constexpr float OccluderZ = 388.f;
    const auto viewIdM = Tempest::Matrix4x4::mkIdentity();
    const auto projM   = parityCam.projective();
    {
      Tempest::Matrix4x4 sh[2] = {Tempest::Matrix4x4::mkIdentity(), Tempest::Matrix4x4::mkIdentity()};
      scene.setViewProject(viewIdM, projM, zNear, zFar, sh);
    }
    scene.setResolution(W, H);
    scene.frustrum[SceneGlobals::V_Main].make(scene.viewProject(), int32_t(W), int32_t(H));
    const float occNdcZ = projM.at(3, 2) / OccluderZ + projM.at(2, 2);
    const float occPacked = std::clamp((occNdcZ - 0.95f) * 20.0f, 0.f, 1.f);
    const uint16_t occU16 = uint16_t(std::lround(occPacked * 65535.f));
    Tempest::Pixmap hiZPm(16u, 16u, Tempest::TextureFormat::R16);
    {
      auto* dst = reinterpret_cast<uint16_t*>(hiZPm.data());
      for(size_t i = 0; i < 16u * 16u; ++i)
        dst[i] = occU16;
    }
    auto hiZTex = device.texture(hiZPm, true);
    scene.setHiZ(hiZTex);

    auto probeDispCull = [&](bool useBvh, bool withHiZ, Tempest::Vec3 worldPos, float dispMaxCm) -> uint32_t {
      ::setenv("OPENGOTHIC_CLUSTER_BVH", useBvh ? "1" : "0", 1);
      InstanceGpu16 instCpu {};
      instCpu.m[9]  = worldPos.x;
      instCpu.m[10] = worldPos.y;
      instCpu.m[11] = worldPos.z;
      auto instBuf = device.ssbo(&instCpu, sizeof(instCpu));

      // Mirror DrawBuckets::BucketGpu (176 B) with dispMaxCm at word offset 41 (byte 164).
      uint32_t bktWords[44] = {};
      static_assert(sizeof(bktWords) == 176);
      std::memcpy(&bktWords[41], &dispMaxCm, sizeof(dispMaxCm));
      auto bktBuf = device.ssbo(bktWords, sizeof(bktWords));

      const uint8_t fId = uint8_t((pStep++) % Resources::MaxFramesInFlight);
      Resources::resetRecycled(fId);
      const IndirectCmdCpu clearInd {};
      auto clearSrc = device.ssbo(Tempest::BufferHeap::Upload, &clearInd, sizeof(clearInd));
      scene.commitUbo(fId);
      Tempest::CommandBuffer cmd;
      {
        auto enc = cmd.startEncoding(device);
        scene.prepareGlobals(enc, fId);
        pool.prepareFrame(enc, fId);
        enc.setFramebuffer({});
        enc.setBinding(0, indGpu);
        enc.setBinding(1, clearSrc);
        enc.setPipeline(Shaders::inst().copyBuf);
        enc.dispatchThreads(sizeof(IndirectCmdCpu) / 4u);
        pool.cullView(&dispOwnerTag, enc, scene, SceneGlobals::V_Main,
                      visGpu, indGpu, cmdCapsGpu, instBuf, bktBuf,
                      withHiZ ? &hiZTex : nullptr, withHiZ, false, 0.f,
                      parityCam.projective().at(1, 1), float(H),
                      Tempest::Vec4(0.f, 0.f, 0.f, 0.f), Tempest::Vec4(0.f, 0.f, 1.f, 0.f),
                      0u, false);
        enc.setFramebuffer({});
        enc.setBinding(0, indRead);
        enc.setBinding(1, indGpu);
        enc.setPipeline(Shaders::inst().copyBuf);
        enc.dispatchThreads(sizeof(IndirectCmdCpu) / 4u);
      }
      device.submit(cmd).wait();
      Resources::recycle(std::move(clearSrc));
      Resources::recycle(std::move(instBuf));
      Resources::recycle(std::move(bktBuf));

      IndirectCmdCpu out {};
      device.readBytes(indRead, &out, sizeof(out));
      return out.instanceCount;
      };

    // Derive exact world-space frustum half-extents at Z = 1000 cm from camera's own projection matrix.
    constexpr float EdgeZ = 1000.f;
    const float invP00 = 1.f / std::abs(projM.at(0, 0));
    const float invP11 = 1.f / std::abs(projM.at(1, 1));
    const float halfX  = EdgeZ * invP00;
    const float halfY  = EdgeZ * invP11;
    // Distance outside frustum plane by (bakedR + 4.0 cm) along plane normal -> undisplaced sphere is
    // strictly outside (-4 cm), while +10 cm displacement reaches +6 cm inside the frustum!
    const float outsideGap = bakedR + 4.0f;
    const float dxEdge = outsideGap * std::sqrt(1.f + invP00 * invP00);
    const float dyEdge = outsideGap * std::sqrt(1.f + invP11 * invP11);

    const std::array<Tempest::Vec3, 8> edgeAndCornerProbes = {{
      {-(halfX + dxEdge),  0.f,              EdgeZ}, // left edge
      {  halfX + dxEdge,   0.f,              EdgeZ}, // right edge
      {  0.f,              halfY + dyEdge,   EdgeZ}, // top edge
      {  0.f,            -(halfY + dyEdge),  EdgeZ}, // bottom edge
      {-(halfX + dxEdge),  halfY + dyEdge,   EdgeZ}, // top-left corner
      {  halfX + dxEdge,   halfY + dyEdge,   EdgeZ}, // top-right corner
      {-(halfX + dxEdge),-(halfY + dyEdge),  EdgeZ}, // bottom-left corner
      {  halfX + dxEdge, -(halfY + dyEdge),  EdgeZ}, // bottom-right corner
      }};

    for(bool useBvh : {true, false}) {
      for(const auto& p : edgeAndCornerProbes) {
        const uint32_t c0  = probeDispCull(useBvh, false, p, 0.f);
        const uint32_t c10 = probeDispCull(useBvh, false, p, 10.f);
        require(c0 == 0u,  "undisplaced sphere outside frustum edge/corner must be culled");
        require(c10 == 1u, "maxDisplacement=10 cm must prevent false frustum cull at screen edge/corner");
        }
      const uint32_t hiz0  = probeDispCull(useBvh, true, {0.f, 0.f, HiZProbeZ}, 0.f);
      const uint32_t hiz10 = probeDispCull(useBvh, true, {0.f, 0.f, HiZProbeZ}, 10.f);
      require(hiz0 == 0u,  "undisplaced cluster behind Hi-Z occluder must be culled");
      require(hiz10 == 1u, "maxDisplacement=10 cm protruding in front of Hi-Z occluder must not be culled");
      }
    std::cout << "GPU displacement bounds (maxDisp=10 cm): OK (8 frustum edges/corners + Hi-Z, BVH & flat)\n";

    ::setenv("OPENGOTHIC_CLUSTER_BVH", "1", 1);
    pool.removeInstance(dispInstId);
  }

  device.waitIdle();
  }

  // materials.json "displacement" parsing, strict validation & dedicated height map loading contract.
  {
    const auto dispMatRoot = fx.root / "disp-materials";
    std::filesystem::create_directories(dispMatRoot / "materials");
    writeDxt5Dds(dispMatRoot / "materials/albedo.dds", 16, 16, 1, 128, 128, 128, 255);
    writeDxt5Dds(dispMatRoot / "materials/orm.dds",    16, 16, 1, 255, 180, 0,   200);
    writeDxt5Dds(dispMatRoot / "materials/height.dds", 16, 16, 1, 160, 160, 160, 255);
    writeDxt5Dds(dispMatRoot / "materials/detail.dds", 16, 16, 1, 128, 128, 255, 255);
    textFile(dispMatRoot / "materials/materials.json", R"({
      "DISP_ORM_A.TGA": {
        "albedo": "albedo.dds",
        "orm": "orm.dds",
        "parallax": {"scale": 0.035, "source": "alpha"},
        "displacement": {"scale_cm": 10.0, "center": 0.5, "max_subdiv": 8, "fade_start_cm": 800, "fade_end_cm": 1600}
      },
      "DISP_AO.TGA": {
        "albedo": "albedo.dds",
        "orm": "orm.dds",
        "displacement": {"scale_cm": 6.0, "center": 0.25, "source": "ao", "max_subdiv": 4}
      },
      "DISP_HEIGHT.TGA": {
        "albedo": "albedo.dds",
        "orm": "orm.dds",
        "displacement": {"scale_cm": 8.0, "height": "height.dds"}
      },
      "DISP_SHORT.TGA": {
        "albedo": "albedo.dds",
        "orm": "orm.dds",
        "displacement": 5.0
      },
      "DISP_OFF.TGA": {
        "albedo": "albedo.dds",
        "orm": "orm.dds",
        "displacement": false
      },
      "DISP_BAD_SCALE.TGA":   {"albedo":"albedo.dds","orm":"orm.dds","displacement":{"scale_cm":99.0}},
      "DISP_BAD_CENTER.TGA":  {"albedo":"albedo.dds","orm":"orm.dds","displacement":{"scale_cm":4.0,"center":1.5}},
      "DISP_BAD_SUBDIV.TGA":  {"albedo":"albedo.dds","orm":"orm.dds","displacement":{"scale_cm":4.0,"max_subdiv":16}},
      "DISP_BAD_FADE.TGA":    {"albedo":"albedo.dds","orm":"orm.dds","displacement":{"scale_cm":4.0,"fade_start_cm":1600,"fade_end_cm":800}},
      "DISP_BAD_KEY.TGA":     {"albedo":"albedo.dds","orm":"orm.dds","displacement":{"scale_cm":4.0,"unknown":1}},
      "DISP_BAD_NO_ORM.TGA":  {"albedo":"albedo.dds","displacement":{"scale_cm":4.0}},
      "DISP_BAD_EMIS.TGA":    {"albedo":"albedo.dds","orm":"orm.dds","emissive":0.5,"displacement":{"scale_cm":4.0}},
      "DISP_BAD_SRC.TGA":     {"albedo":"albedo.dds","orm":"orm.dds","displacement":{"scale_cm":4.0,"source":"height"}},
      "DISP_BAD_CONFLICT.TGA":{"albedo":"albedo.dds","orm":"orm.dds","detail_normal":{"texture":"detail.dds"},"displacement":{"scale_cm":4.0,"height":"height.dds"}}
    })");

    ::setenv("OPENGOTHIC_CONTENT", dispMatRoot.c_str(), 1);
    Resources dispRes(device, Resources::Audio::Off);

    const auto mOrm = Resources::loadMaterialMaps("DISP_ORM_A.TGA");
    require(mOrm.present && mOrm.parallax.enabled() && mOrm.displacement.enabled() &&
            mOrm.displacement.params.source == Displacement::Source::OrmAlpha &&
            mOrm.displacement.params.scaleCm == 10.f && mOrm.displacement.maxAbsCm() == 5.f &&
            mOrm.displacement.params.maxSubdiv == 8u,
            "DISP_ORM_A.TGA must load both parallax and orm.a displacement");

    const auto mAo = Resources::loadMaterialMaps("DISP_AO.TGA");
    require(mAo.present && mAo.displacement.enabled() &&
            mAo.displacement.params.source == Displacement::Source::OrmAo &&
            std::abs(mAo.displacement.maxAbsCm() - 4.5f) < 1e-5f &&
            mAo.displacement.params.maxSubdiv == 4u,
            "DISP_AO.TGA must load orm.r AO displacement");

    const auto mHeight = Resources::loadMaterialMaps("DISP_HEIGHT.TGA");
    require(mHeight.present && mHeight.displacement.enabled() &&
            mHeight.displacement.params.source == Displacement::Source::HeightMap &&
            mHeight.displacement.height != nullptr &&
            mHeight.displacement.params.scaleCm == 8.f,
            "DISP_HEIGHT.TGA must load dedicated linear height texture");

    const auto mShort = Resources::loadMaterialMaps("DISP_SHORT.TGA");
    require(mShort.present && mShort.displacement.enabled() && mShort.displacement.params.scaleCm == 5.f,
            "DISP_SHORT.TGA shorthand number must enable displacement");

    const auto mOff = Resources::loadMaterialMaps("DISP_OFF.TGA");
    require(mOff.present && !mOff.displacement.enabled(),
            "DISP_OFF.TGA must cleanly disable displacement");

    for(const char* bad : {"DISP_BAD_SCALE.TGA", "DISP_BAD_CENTER.TGA", "DISP_BAD_SUBDIV.TGA",
                           "DISP_BAD_FADE.TGA", "DISP_BAD_KEY.TGA", "DISP_BAD_NO_ORM.TGA",
                           "DISP_BAD_EMIS.TGA", "DISP_BAD_SRC.TGA", "DISP_BAD_CONFLICT.TGA"}) {
      require(!Resources::loadMaterialMaps(bad).present,
              std::string("invalid displacement entry must be rejected: ") + bad);
      }
    std::cout << "materials.json displacement validation: OK (5 valid + 9 rejected)\n";
    device.waitIdle();
  }
}

}
