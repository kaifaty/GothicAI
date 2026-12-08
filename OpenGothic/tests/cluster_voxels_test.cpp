#include "graphics/mesh/clusterlod.h"
#include "graphics/mesh/clusterpages.h"
#include "graphics/mesh/clustervoxels.h"
#include "meshclusterlod.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <numbers>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

void require(bool cond, const char* msg) {
  if(!cond)
    throw std::runtime_error(msg);
  }

struct TreeFixture {
  std::vector<ClusterLod::Vertex>   vertices;
  std::vector<ClusterLod::Triangle> triangles;
  std::vector<uint8_t>              boundary;
  std::vector<ClusterLod::Skin>     skin;
  std::vector<ClusterPages::TreeBone> bones;
  ClusterVoxels::TextureSample      foliageTex;
  };

TreeFixture makeSyntheticSpruce() {
  TreeFixture f;
  // 8-bone rig: 0=root, 1=trunk, 2..7=6 whorls.
  f.bones.push_back({{0.f, 0.f, 0.f}, ClusterPages::InvalidIndex, {0.f, 1.f, 0.f}, 0u});
  f.bones.push_back({{0.f, 100.f, 0.f}, 0u, {1.f, 0.f, 0.f}, 1u});
  for(uint32_t w = 0; w < 6u; ++w) {
    const float y = 240.f + float(w) * 160.f;
    const float ang = float(w) * 1.05f;
    f.bones.push_back({{0.f, y, 0.f}, 1u, {std::cos(ang), 0.f, std::sin(ang)}, 2u});
    }

  // 16x16 foliage albedo texture with natural spruce green variation.
  f.foliageTex.width  = 16u;
  f.foliageTex.height = 16u;
  f.foliageTex.rgba8.resize(16u * 16u * 4u, 255u);
  for(uint32_t y = 0; y < 16u; ++y) {
    for(uint32_t x = 0; x < 16u; ++x) {
      const size_t off = (size_t(y) * 16u + size_t(x)) * 4u;
      const uint32_t h = (x * 13u + y * 29u) & 15u;
      f.foliageTex.rgba8[off + 0u] = uint8_t(36u + h);
      f.foliageTex.rgba8[off + 1u] = uint8_t(76u + h * 2u);
      f.foliageTex.rgba8[off + 2u] = uint8_t(32u + h);
      f.foliageTex.rgba8[off + 3u] = 255u;
      }
    }

  // Material 0: locked bark trunk cylinder (10 segments x 12 rings = 240 triangles).
  constexpr uint32_t TrunkSeg = 10u;
  constexpr uint32_t TrunkRings = 12u;
  for(uint32_t r = 0; r <= TrunkRings; ++r) {
    const float t = float(r) / float(TrunkRings);
    const float y = t * 1200.f;
    const float rad = 28.f * (1.f - 0.78f * t);
    for(uint32_t s = 0; s < TrunkSeg; ++s) {
      const float ang = float(s) / float(TrunkSeg) * 2.f * std::numbers::pi_v<float>;
      const float nx = std::cos(ang), nz = std::sin(ang);
      f.vertices.push_back({{nx * rad, y, nz * rad}, {nx, 0.f, nz}, {float(s) / float(TrunkSeg), t * 4.f}, 0xFF405060u});
      f.boundary.push_back(1u);
      f.skin.push_back({1u, 0u, uint8_t(std::clamp(int(t * 255.f), 0, 255))});
      }
    }
  for(uint32_t r = 0; r < TrunkRings; ++r) {
    for(uint32_t s = 0; s < TrunkSeg; ++s) {
      const uint32_t sn = (s + 1u) % TrunkSeg;
      const uint32_t a = r * TrunkSeg + s;
      const uint32_t b = r * TrunkSeg + sn;
      const uint32_t c = (r + 1u) * TrunkSeg + s;
      const uint32_t d = (r + 1u) * TrunkSeg + sn;
      f.triangles.push_back({{a, b, d}, 0u, true});
      f.triangles.push_back({{a, d, c}, 0u, true});
      }
    }

  // Material 1: unlocked opaque 3D needle twigs across 6 whorls (conical crown, ~4,800 triangles).
  for(uint32_t w = 0; w < 6u; ++w) {
    const float wt = float(w) / 5.f;
    const float baseY = 240.f + float(w) * 160.f;
    const float maxR  = 260.f * (1.f - 0.72f * wt) + 45.f;
    const uint16_t boneId = uint16_t(2u + w);
    constexpr uint32_t Branches = 10u;
    for(uint32_t br = 0; br < Branches; ++br) {
      const float bAng = (float(br) + 0.5f * float(w)) / float(Branches) * 2.f * std::numbers::pi_v<float>;
      const float dirX = std::cos(bAng), dirZ = std::sin(bAng);
      const float sideX = -dirZ, sideZ = dirX;
      constexpr uint32_t Shoots = 10u;
      for(uint32_t sh = 0; sh < Shoots; ++sh) {
        const float st = (float(sh) + 0.5f) / float(Shoots);
        const float r  = 24.f + st * (maxR - 24.f);
        const float y  = baseY - 25.f * st + 14.f * std::sin(st * 3.f);
        const float openness = std::clamp(0.25f + 0.75f * st, 0.f, 1.f);
        const uint8_t openU8 = uint8_t(std::clamp(int(openness * 255.f + 0.5f), 0, 255));
        const uint32_t col = 0x00E0F0D8u | (uint32_t(openU8) << 24u);

        // 4 crossed needle quads (8 triangles) per shoot -> dense 3D foliage volume.
        for(uint32_t q = 0; q < 4u; ++q) {
          const float qOff = (float(q) - 1.5f) * 14.f;
          const float cx = dirX * r + sideX * qOff;
          const float cy = y + ((q & 1u) ? 7.f : -7.f);
          const float cz = dirZ * r + sideZ * qOff;
          const float halfW = 11.f;
          const float halfL = 16.f;
          // Crown-transferred outward normal blended with local needle tilt.
          const float nx = dirX * 0.75f + sideX * ((q & 1u) ? 0.25f : -0.25f);
          const float ny = 0.55f + 0.15f * wt;
          const float nz = dirZ * 0.75f + sideZ * ((q & 1u) ? 0.25f : -0.25f);
          const float nLen = std::sqrt(nx * nx + ny * ny + nz * nz);
          const ClusterLod::Point nrm = {nx / nLen, ny / nLen, nz / nLen};

          const float ux = dirX * halfL, uz = dirZ * halfL;
          const float vx = sideX * halfW, vz = sideZ * halfW;
          const float vy = ((q & 2u) ? 8.f : -8.f);

          const uint32_t vBase = uint32_t(f.vertices.size());
          f.vertices.push_back({{cx - ux - vx, cy - vy, cz - uz - vz}, nrm, {0.f, 0.f}, col});
          f.vertices.push_back({{cx + ux - vx, cy + vy, cz + uz - vz}, nrm, {1.f, 0.f}, col});
          f.vertices.push_back({{cx + ux + vx, cy + vy, cz + uz + vz}, nrm, {1.f, 1.f}, col});
          f.vertices.push_back({{cx - ux + vx, cy - vy, cz - uz + vz}, nrm, {0.f, 1.f}, col});
          for(int k = 0; k < 4; ++k) {
            f.boundary.push_back(0u);
            f.skin.push_back({boneId, 1u, 220u});
            }
          f.triangles.push_back({{vBase + 0u, vBase + 1u, vBase + 2u}, 1u, false});
          f.triangles.push_back({{vBase + 0u, vBase + 2u, vBase + 3u}, 1u, false});
          }
        }
      }
    }
  return f;
  }

void testBitHelpers() {
  // 1. Octahedral 4x2 normals across cardinal and diagonal directions.
  const std::array<ClusterLod::Point, 10> dirs = {{
    {1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1},
    {0.57735f, 0.57735f, 0.57735f}, {-0.57735f, 0.57735f, -0.57735f},
    {0.7071f, -0.7071f, 0.f}, {0.f, 0.7071f, -0.7071f},
    }};
  for(const auto& d : dirs) {
    const uint8_t p = ClusterVoxels::encodeOctNormal4x2(d);
    const auto dec = ClusterVoxels::decodeOctNormal4x2(p);
    const float len = std::sqrt(dec[0] * dec[0] + dec[1] * dec[1] + dec[2] * dec[2]);
    const float dot = d[0] * dec[0] + d[1] * dec[1] + d[2] * dec[2];
    require(std::fabs(len - 1.f) < 1e-4f, "decoded Oct4x2 normal must be unit length");
    require(dot >= 0.96f, "decoded Oct4x2 normal angular error too high");
    }

  // 2. 16-bit voxel attribute pack/unpack.
  for(int d = -8; d <= 7; ++d) {
    for(uint8_t op = 0; op < 16u; op += 5u) {
      const uint8_t oct = uint8_t((d + 8) * 15 + op);
      const uint16_t packed = ClusterVoxels::packVoxelAttr(oct, d, op);
      uint8_t octOut = 0u, opOut = 0u;
      int dOut = 0;
      ClusterVoxels::unpackVoxelAttr(packed, octOut, dOut, opOut);
      require(octOut == oct && dOut == d && opOut == op, "packVoxelAttr round-trip failed");
      }
    }

  // 3. voxelRank over 64-bit mask boundaries.
  const uint64_t mask = (1ull << 0u) | (1ull << 7u) | (1ull << 31u) | (1ull << 32u) | (1ull << 63u);
  require(ClusterVoxels::voxelRank(mask, 0u)  == 0u, "voxelRank bit 0");
  require(ClusterVoxels::voxelRank(mask, 7u)  == 1u, "voxelRank bit 7");
  require(ClusterVoxels::voxelRank(mask, 31u) == 2u, "voxelRank bit 31");
  require(ClusterVoxels::voxelRank(mask, 32u) == 3u, "voxelRank bit 32");
  require(ClusterVoxels::voxelRank(mask, 63u) == 4u, "voxelRank bit 63");
  }

void testToksvigRoughnessIncrease() {
  // Compare two synthetic foliage meshes: one with uniform flat normals vs one with opposed/varied normals.
  auto runMesh = [](bool variedNormals) -> uint8_t {
    std::vector<ClusterLod::Vertex> verts;
    std::vector<ClusterLod::Triangle> tris;
    for(int i = 0; i < 16; ++i) {
      const float x = float(i % 4) * 3.f;
      const float z = float(i / 4) * 3.f;
      const ClusterLod::Point n = variedNormals
                                    ? ((i & 1) ? ClusterLod::Point{0.f, 0.2f, 0.98f} : ClusterLod::Point{0.f, 0.2f, -0.98f})
                                    : ClusterLod::Point{0.f, 1.f, 0.f};
      const uint32_t b = uint32_t(verts.size());
      verts.push_back({{x, 0.f, z}, n, {0.f, 0.f}, 0xFFFFFFFFu});
      verts.push_back({{x + 2.5f, 0.f, z}, n, {1.f, 0.f}, 0xFFFFFFFFu});
      verts.push_back({{x, 0.f, z + 2.5f}, n, {0.f, 1.f}, 0xFFFFFFFFu});
      tris.push_back({{b, b + 1u, b + 2u}, 0u, false});
      }
    ClusterLod::BuildStats st;
    const auto g = ClusterLod::buildFoliage(verts, tris, std::vector<uint8_t>(verts.size(), 0u), st, false);
    const std::array<uint8_t, 1> fol = {1u};
    ClusterVoxels::BuildOptions opts;
    opts.baseVoxelSizeCm   = 4.0f;
    opts.levelCount        = 2u;
    opts.baseRoughness     = 0.60f;
    opts.materialIsFoliage = fol;
    const auto res = ClusterVoxels::buildFoliageVoxels(g, opts);
    require(!res.voxelClusters.empty() && !res.voxelClusters.back().bricks.empty(),
            "Toksvig test expected voxel bricks");
    return res.voxelClusters.back().bricks[0].roughnessToksvig;
    };
  const uint8_t flatR   = runMesh(false);
  const uint8_t variedR = runMesh(true);
  require(variedR > flatR + 20u, "Toksvig normal variance must increase brick roughness on noisy normals");
  }

void testSpruceVoxelPipeline() {
  const auto f = makeSyntheticSpruce();
  ClusterLod::BuildStats stats;
  const auto graph = ClusterLod::buildFoliage(f.vertices, f.triangles, f.boundary, stats, false, f.skin);
  require(!graph.clusters.empty(), "synthetic spruce foliage DAG must build");

  const std::array<uint8_t, 2> isFoliage = {0u, 1u};
  const std::array<ClusterVoxels::TextureSample, 2> textures = {{ {}, f.foliageTex }};
  ClusterVoxels::BuildOptions vOpts;
  vOpts.baseVoxelSizeCm   = 4.0f;
  vOpts.levelCount        = 4u;
  vOpts.baseRoughness     = 0.72f;
  vOpts.positionStep      = ClusterPages::MinObjectPositionStep;
  vOpts.materialIsFoliage = isFoliage;
  vOpts.materialTextures  = textures;
  vOpts.rigBones          = f.bones;

  const auto vox = ClusterVoxels::buildFoliageVoxels(graph, vOpts);
  require(!vox.voxelClusters.empty(), "expected voxel clusters for spruce foliage");
  require(vox.levelMetrics.size() == 4u, "expected 4 voxel levels V0..V3");

  // 1. Bark isolation & monotonicity across all voxel clusters.
  for(const auto& vc : vox.voxelClusters) {
    require(vc.material == 1u, "bark material 0 must never be voxelized");
    require(!vc.bricks.empty() && vc.bricks.size() <= ClusterVoxels::MaxBricksPerCluster, "brick count out of range");
    require(vc.refinedGroup != ClusterLod::NoGroup && vc.parentGroup < vox.graph.groups.size(), "voxel group links invalid");
    const float refErr = vox.graph.groups[vc.refinedGroup].errorCm;
    const float parErr = vox.graph.groups[vc.parentGroup].errorCm;
    require(std::isfinite(refErr) && parErr > refErr, "voxel DAG errorCm must be strictly monotonic");
    }

  // 2. Check offline tone conservation and decreasing brick count V0 > V1 > V2 > V3.
  for(size_t lvl = 0; lvl < vox.levelMetrics.size(); ++lvl) {
    const auto& m = vox.levelMetrics[lvl];
    require(m.brickCount > 0u && m.occupiedVoxels > 0u, "every voxel level must have occupied bricks");
    require(m.linearToneDiffPct <= 2.0f, "voxel linear tone drift exceeded 2%");
    if(lvl > 0u)
      require(m.brickCount < vox.levelMetrics[lvl - 1u].brickCount, "coarser voxel levels must reduce brick count");
    }

  // 3. Build paged ClusterPages::Asset (with rig + voxels) and verify determinism & validation.
  ClusterPages::BuildOptions pOpts;
  pOpts.minPositionStep = ClusterPages::MinObjectPositionStep;
  pOpts.minUvStep       = ClusterPages::MinUvStep;
  pOpts.vertexSkin      = vox.graph.skin;
  pOpts.rigBones        = f.bones;
  pOpts.rigHeightCm     = 1200.f;
  pOpts.voxelClusters   = vox.voxelClusters;

  const auto asset1 = ClusterPages::build(vox.graph, pOpts);
  const auto asset2 = ClusterPages::build(vox.graph, pOpts);
  require(ClusterPages::validate(asset1), "voxel ClusterPages::Asset must validate");
  require(asset1.hasVoxels(), "asset.hasVoxels() must be true");
  require(asset1.hasTreeRig(), "asset.hasTreeRig() must be true");
  require(asset1.rootPageCount == 1u, "synthetic spruce root should fit in 1 Root Page");
  require(ClusterPages::digest64(asset1) == ClusterPages::digest64(asset2), "voxel asset build must be bit-deterministic");

  // 4. Verify wind bound inflation vs unrigged voxel build.
  ClusterPages::BuildOptions noRigOpts = pOpts;
  noRigOpts.rigBones = {};
  const auto unriggedAsset = ClusterPages::build(vox.graph, noRigOpts);
  require(ClusterPages::validate(unriggedAsset), "unrigged voxel asset must validate");
  require(asset1.pages[0].bounds.radius > unriggedAsset.pages[0].bounds.radius + 1.0f,
          "rigged voxel cluster bounds must inflate conservatively for tree wind");

  // 5. Verify lossless encode/decode round-trip of every voxel cluster across all pages.
  size_t decodedVoxels = 0u;
  for(const auto& ph : asset1.pages) {
    std::span<const uint8_t> pageBytes(asset1.pageBlob.data() + ph.blobOffset, ph.byteSize);
    for(uint32_t ci = 0; ci < ph.clusterCount; ++ci) {
      ClusterPages::DecodedCluster dc;
      require(ClusterPages::decodeCluster(pageBytes, ci, dc), "decodeCluster failed on voxel asset page");
      if(!dc.isVoxel)
        continue;
      ClusterVoxels::VoxelCluster vc;
      uint32_t gIdx = 0u;
      require(ClusterVoxels::decodeVoxelCluster(pageBytes, ci, vc, gIdx), "decodeVoxelCluster failed");
      require(gIdx >= vox.graph.clusters.size() && gIdx - vox.graph.clusters.size() < vox.voxelClusters.size(),
              "decoded voxel globalClusterIndex out of range");
      const auto& src = vox.voxelClusters[gIdx - vox.graph.clusters.size()];
      require(vc.material == src.material && vc.level == src.level &&
              vc.refinedGroup == src.refinedGroup && vc.parentGroup == src.parentGroup &&
              vc.voxelSizeCm == src.voxelSizeCm && vc.bricks.size() == src.bricks.size(),
              "decoded voxel cluster metadata mismatch");
      for(size_t bi = 0; bi < src.bricks.size(); ++bi) {
        const auto& a = src.bricks[bi];
        const auto& b = vc.bricks[bi];
        require(a.occMask == b.occMask && a.bx == b.bx && a.by == b.by && a.bz == b.bz &&
                a.boneId == b.boneId && a.baseOpenness == b.baseOpenness &&
                a.baseNormalOct == b.baseNormalOct && a.roughnessToksvig == b.roughnessToksvig &&
                a.albedoSpread == b.albedoSpread && a.voxelAttrs == b.voxelAttrs,
                "decoded voxel brick payload mismatch");
        }
      ++decodedVoxels;
      }
    }
  require(decodedVoxels == vox.voxelClusters.size(), "must decode every encoded voxel cluster");

  // 6. Verify page validator rejects corrupted voxel mask (occMask == 0).
  {
    const auto& rootPh = asset1.pages[0];
    std::vector<uint8_t> corrupt(asset1.pageBlob.begin() + ptrdiff_t(rootPh.blobOffset),
                                 asset1.pageBlob.begin() + ptrdiff_t(rootPh.blobOffset + rootPh.byteSize));
    ClusterPages::InPageHeader hdr {};
    std::memcpy(&hdr, corrupt.data(), sizeof(hdr));
    bool mutated = false;
    for(uint32_t ci = 0; ci < hdr.clusterCount; ++ci) {
      ClusterPages::InPageCluster cl {};
      std::memcpy(&cl, corrupt.data() + size_t(hdr.clusterTableWordOffset) * 4u + size_t(ci) * sizeof(cl), sizeof(cl));
      if((cl.clusterFlags() & ClusterPages::ClusterFlagVoxel) != 0u) {
        const uint32_t brickWordOff = cl.vertexWordOffset();
        std::memset(corrupt.data() + size_t(brickWordOff) * 4u, 0, 8u); // zero occMask
        mutated = true;
        break;
        }
      }
    require(mutated, "Root Page must contain at least one V3 voxel cluster");
    require(!ClusterPages::validatePageBytes(corrupt, 0u, rootPh.clusterCount, asset1.positionStep,
                                             uint32_t(asset1.groups.size()), asset1.clusterCount),
            "validatePageBytes must reject empty voxel brick occMask");
    }

  // 7. Verify BVH cut transitions (5 m -> 35 m -> 80 m -> 220 m) and prefix residency fallback (0 holes).
  std::vector<uint8_t> isVoxelGlobal(asset1.clusterCount, 0u);
  for(size_t i = vox.graph.clusters.size(); i < asset1.clusterCount; ++i)
    isVoxelGlobal[i] = 1u;

  auto countCut = [&](float distCm, std::span<const uint8_t> resident) -> std::pair<size_t, size_t> {
    ClusterLod::View view {};
    view.camera             = {0.f, 500.f, distCm};
    view.viewportHeight     = 1440.f;
    view.verticalProjection = 1.428148f; // ~70 deg vertical FOV
    const auto cut = ClusterPages::selectCutBvh(asset1, view, 1.0f, resident);
    size_t triCnt = 0u, voxCnt = 0u;
    std::set<uint32_t> uniq(cut.begin(), cut.end());
    require(uniq.size() == cut.size(), "selectCutBvh emitted duplicate cluster IDs");
    for(uint32_t cid : cut) {
      if(isVoxelGlobal[cid]) ++voxCnt;
      else                   ++triCnt;
      }
    return {triCnt, voxCnt};
    };

  const auto [nearTri, nearVox] = countCut(500.f, {});    // 5 m: near 3D needles
  const auto [midTri,  midVox]  = countCut(8000.f, {});   // 80 m: voxel bricks
  const auto [farTri,  farVox]  = countCut(25000.f, {});  // 250 m: coarse V3 root voxels + bark
  require(nearTri > 0u && nearVox == 0u, "at 5 m foliage must render as 3D triangles");
  require(midVox > 0u && midTri < nearTri, "at 80 m foliage must switch to voxel clusters");
  require(farVox > 0u && farVox <= midVox, "at 250 m voxel cluster count must shrink toward root");

  // Prefix residency fallback (only Root Pages resident): must still emit root voxels + bark (0 holes!).
  std::vector<uint8_t> rootOnly(asset1.pages.size(), 0u);
  for(uint32_t p = 0; p < asset1.rootPageCount; ++p)
    rootOnly[p] = 1u;
  const auto [fbTri, fbVox] = countCut(500.f, rootOnly);
  require(fbTri > 0u && fbVox > 0u, "root-only streaming fallback at 5 m must emit root bark + root voxel clusters");

  // 8. Verify greedy-meshed RT Proxy-BLAS from Root Page voxel clusters.
  {
    ClusterLod::Graph proxyGraph;
    proxyGraph.groups.push_back({asset1.pages[0].bounds, std::numeric_limits<float>::infinity()});
    size_t rawOccVoxels = 0u;
    size_t proxyTris    = 0u;
    const auto& rootPh = asset1.pages[0];
    std::span<const uint8_t> pageBytes(asset1.pageBlob.data() + rootPh.blobOffset, rootPh.byteSize);
    for(uint32_t ci = 0; ci < rootPh.clusterCount; ++ci) {
      ClusterPages::DecodedCluster dc;
      require(ClusterPages::decodeCluster(pageBytes, ci, dc), "root decodeCluster failed");
      if(dc.isVoxel) {
        ClusterVoxels::VoxelCluster vc;
        uint32_t gIdx = 0u;
        require(ClusterVoxels::decodeVoxelCluster(pageBytes, ci, vc, gIdx), "root decodeVoxelCluster failed");
        for(const auto& b : vc.bricks)
          rawOccVoxels += size_t(std::popcount(b.occMask));
        proxyTris += ClusterVoxels::appendVoxelProxyToGraph(vc, proxyGraph, 0u);
        }
      }
    require(proxyTris > 0u && !proxyGraph.clusters.empty(), "greedy RT proxy must emit opaque triangles");
    require(proxyTris < rawOccVoxels * 12u, "greedy meshing must reduce triangles vs naive per-voxel cubes");
    for(const auto& c : proxyGraph.clusters) {
      require(c.vertexCount > 0u && c.vertexCount <= ClusterLod::MaxVertices &&
              c.triangleCount > 0u && c.triangleCount <= ClusterLod::MaxTriangles,
              "greedy RT proxy cluster exceeds meshlet limits");
      }
    }

  // 9. Verify .clod v5 disk round-trip via MeshClusterLod::writePagedAsset / readPaged / readPagedMetadata.
  {
    const auto tmpDir = std::filesystem::temp_directory_path() / "gothic_cluster_voxels_test";
    std::filesystem::create_directories(tmpDir);
    const auto fakeGlb = tmpDir / "spruce_v5.glb";
    const auto clodPath = tmpDir / "spruce_v5.clod";
    {
      std::ofstream fOut(fakeGlb, std::ios::binary);
      const char dummy[16] = "FAKEGLBVOXELV5!";
      fOut.write(dummy, sizeof(dummy));
      }
    MeshClusterLod::writePagedAsset(fakeGlb, 16u, 0x12345678u, asset1, MeshClusterLod::PagedFlagVoxels);

    // Confirm raw file version byte == 5 (VoxelVersion).
    {
      std::ifstream fIn(clodPath, std::ios::binary);
      char magic[4] = {};
      uint32_t ver = 0u;
      fIn.read(magic, 4);
      fIn.read(reinterpret_cast<char*>(&ver), 4);
      require(std::memcmp(magic, "GCLD", 4) == 0 && ver == MeshClusterLod::VoxelVersion,
              ".clod file version must be VoxelVersion (5)");
      }

    const auto loaded = MeshClusterLod::readPaged(fakeGlb, 16u, 0x12345678u);
    require(loaded.has_value() && loaded->version == MeshClusterLod::VoxelVersion,
            "MeshClusterLod::readPaged must read .clod v5");
    require(ClusterPages::digest64(loaded->asset) == ClusterPages::digest64(asset1),
            ".clod v5 round-trip digest mismatch");

    const auto meta = MeshClusterLod::readPagedMetadata(fakeGlb, 16u, 0x12345678u);
    require(meta.has_value() && meta->hasVoxels() && meta->hasTreeRig(),
            "MeshClusterLod::readPagedMetadata must read .clod v5 metadata & root pages");

    std::filesystem::remove_all(tmpDir);
    }

  std::cout << "cluster_voxels_test: OK (voxels=" << vox.voxelClusters.size()
            << " clusters, pages=" << asset1.pages.size()
            << ", rootPages=" << asset1.rootPageCount
            << ", V0 bricks=" << vox.levelMetrics[0].brickCount
            << ", V3 bricks=" << vox.levelMetrics[3].brickCount
            << ", V0 toneDiff=" << vox.levelMetrics[0].linearToneDiffPct << "%)\n";
  }

} // namespace

int main() {
  testBitHelpers();
  testToksvigRoughnessIncrease();
  testSpruceVoxelPipeline();
  return 0;
  }
