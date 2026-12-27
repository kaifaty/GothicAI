#include "graphics/mesh/clusterlod.h"
#include "graphics/mesh/clusterpages.h"
#include "graphics/mesh/clustervoxels.h"
#include "graphics/mesh/shootdata.h"
#include "meshclusterlod.h"

#include <algorithm>
#include <array>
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
#include <string_view>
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
  auto runMesh = [](bool variedNormals) {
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
    return res.voxelClusters.back().bricks[0];
    };
  const auto flat   = runMesh(false);
  const auto varied = runMesh(true);
  require(varied.occMask == flat.occMask, "shading normals must not change projected coverage");
  require(varied.roughnessToksvig > flat.roughnessToksvig + 20u, "Toksvig normal variance must increase brick roughness on noisy normals");
  }

void testClosedFoliageCoverage() {
  // The tetrahedron fits in one 4 cm voxel. Each axis sees a 2 cm² triangle,
  // although the sum of absolute face projections is 4 cm².
  const std::array<ClusterLod::Vertex, 4> vertices = {{
    {{0, 0, 0}, {0, 1, 0}, {}, 0xFFFFFFFFu},
    {{2, 0, 0}, {0, 1, 0}, {}, 0xFFFFFFFFu},
    {{0, 2, 0}, {0, 1, 0}, {}, 0xFFFFFFFFu},
    {{0, 0, 2}, {0, 1, 0}, {}, 0xFFFFFFFFu},
    }};
  const std::array<ClusterLod::Triangle, 4> faces = {{
    {{0, 2, 1}, 1}, {{0, 1, 3}, 1}, {{0, 3, 2}, 1}, {{1, 2, 3}, 1},
    }};
  ClusterLod::BuildStats stats;
  const auto graph = ClusterLod::buildFoliage(vertices, faces, std::array<uint8_t, 4>{}, stats, false);
  const std::array<uint8_t, 2> foliage = {0, 1};
  ClusterVoxels::BuildOptions opts;
  opts.materialIsFoliage = foliage;
  opts.baseVoxelSizeCm = 4.f;
  opts.levelCount = 1;
  const auto coverage = [&] {
    const auto vox = ClusterVoxels::buildFoliageVoxels(graph, opts);
    return vox.voxelClusters.at(0).bricks.at(0).meanCoverage;
    };
  require(coverage() == std::lround(255 * (1 - std::exp(-4.0 / 16))), "sheet coverage changed");
  opts.closedFoliage = true;
  require(coverage() == std::lround(255 * (1 - std::exp(-2.0 / 16))), "closed canopy counted exit faces twice");

  // Two copies of one bough replace (rather than add to) the source at the origin.
  std::array<ClusterVoxels::FoliageInstance, 2> instances = {{
    {vertices, faces, {1,0,0,16, 0,1,0,0, 0,0,1,0}, 3, 192},
    {vertices, faces, {1,0,0,32, 0,1,0,0, 0,0,1,0}, 3, 192},
    }};
  opts.closedFoliage = false;
  opts.instances = instances;
  const auto streamed = ClusterVoxels::buildFoliageVoxels(graph, opts);
  require(streamed.levelMetrics[0].occupiedVoxels == 2 && streamed.levelMetrics[0].brickCount == 2,
          "voxel source must replace the near mesh and transform each bough");
  for(const auto& vc : streamed.voxelClusters)
    for(const auto& brick : vc.bricks) {
      require(brick.meanCoverage == std::lround(255 * (1 - std::exp(-2.0 / 16))), "bough coverage changed");
      require(brick.boneId == 3 && brick.baseOpenness == 192, "bough wind or openness lost");
      }

  auto repeated = graph;
  auto leaf = *std::find_if(graph.clusters.begin(), graph.clusters.end(), [](auto& c){return c.level==0;});
  leaf.parentGroup = ClusterLod::NoGroup;
  repeated.clusters.assign(2, leaf);
  opts.maxTriClustersPerGroup = 1;
  opts.instances = std::span(instances).first(1);
  const auto sparse = ClusterVoxels::buildFoliageVoxels(repeated, opts);
  require(sparse.graph.clusters[0].parentGroup==sparse.graph.clusters[1].parentGroup,
          "empty transition should share the neighboring brick");
  require(sparse.voxelClusters.size()==1 && sparse.voxelClusters.front().bricks.size()==1 &&
          sparse.voxelClusters.front().bricks.front().boneId==3 && sparse.levelMetrics[0].occupiedVoxels==1,
          "an empty group must not insert an unreported voxel");

  // Two shoots merge into one root cluster. Their weights and wind limits
  // must survive the shared brick table, independently of the cell attributes.
  {
    auto sources = instances;
    sources[1].transform[3] = 160.f;
    const std::array<ClusterPages::TreeBone,4> rig = {{
      {}, {{},0,{1,0,0},1}, {{},1,{1,0,0},2}, {{},2,{1,0,0},3}
      }};
    const std::array<ClusterLod::Skin,2> skin = {{{3,1,220},{3,1,2}}};
    const std::array<uint32_t,2> ids = {1,2};
    auto crown = opts;
    crown.instances = sources;
    crown.shootIds = ids;
    crown.crownSkin = skin;
    crown.rigBones = rig;
    crown.levelCount = ClusterVoxels::MaxVoxelLevels;
    crown.adaptiveMotion = true;
    crown.transitionErrorMult = 0.35f;
    crown.crownLevelMult = 0.65f;
    const auto baked = ClusterVoxels::buildFoliageVoxels(repeated,crown);
    const auto& first = baked.voxelClusters.at(0);
    require(baked.graph.groups.at(first.refinedGroup).errorCm==0.7f &&
            baked.graph.groups.at(first.parentGroup).errorCm==2.6f,
            "triangle and crown level thresholds must be independent");
    require(baked.levelMetrics.size()==ClusterVoxels::CrownLevels && baked.motionErrors.size()==2 &&
            baked.motionErrors[0]>baked.motionErrors[1] && baked.motionErrors[0]<ClusterVoxels::KeepBothBones,
            "missing adaptive crown motion bounds");
    ClusterPages::BuildOptions pack;
    pack.rigBones = rig;
    pack.rigHeightCm = 200.f;
    pack.voxelClusters = baked.voxelClusters;
    auto asset = ClusterPages::build(baked.graph,pack);
    require(ClusterPages::validate(asset),"invalid skinned crown pages");
    const auto& root = asset.pages.front();
    auto bytes = std::span(asset.pageBlob).subspan(root.blobOffset,root.byteSize);
    ClusterVoxels::VoxelCluster vc;
    uint32_t global = 0;
    require(ClusterVoxels::decodeVoxelCluster(bytes,0,vc,global) && vc.bricks.size()==2 &&
            vc.bricks[0].bx!=vc.bricks[1].bx,"expected both crown bricks");
    const auto& clusters = baked.voxelClusters;
    const auto match = std::find_if(clusters.begin(),clusters.end(),[&](const auto& v){ return v.level==vc.level; });
    require(match!=clusters.end() && match->bricks.size()==2,"missing source of root bricks");
    for(const auto& b : vc.bricks) {
      const size_t i = b.bx==0 ? 0u : 1u;
      require(b.boneId==skin[i].first && b.secondBone==skin[i].second && b.weight==skin[i].weight &&
              b.motionError==baked.motionErrors[i],"crown brick lost its skin");
      const auto& src = match->bricks;
      const auto it = std::find_if(src.begin(),src.end(),[&](const auto& v){ return v.bx==b.bx; });
      require(it!=src.end() && b.surfaces.size()==b.voxelAttrs.size() && !b.surfaces.empty() &&
              it->surfaces==b.surfaces && it->voxelAttrs==b.voxelAttrs,"crown surface lost during packing");
      }
    ClusterPages::InPageHeader page {};
    ClusterPages::InPageCluster cl {};
    std::memcpy(&page,bytes.data(),sizeof(page));
    std::memcpy(&cl,bytes.data()+4*page.clusterTableWordOffset,sizeof(cl));
    {
      // The sphere at rest must hold every occupied cell without the wind travel of the stored one.
      std::vector<uint8_t> upload(bytes.begin(),bytes.end());
      ClusterVoxels::writeRestBounds(upload);
      ClusterPages::InPageCluster rest {};
      std::memcpy(&rest,upload.data()+4*page.clusterTableWordOffset,sizeof(rest));
      const uint32_t bones = rest.bitCounts & 0xFFFFFFu;
      require((rest.bitCounts>>24u & 1u)!=0u && rest.level()==cl.level() && (bones==(3u|1u<<12u) || bones==(1u|3u<<12u)),
              "missing bones of the bounds at rest");
      const float radius = std::bit_cast<float>(rest.qUvOrigin[1])/rest.uvStep;
      require(radius>0.f && radius*rest.uvStep<cl.bounds.radius,"the bounds at rest must be tighter");
      for(const auto& b : vc.bricks)
        for(uint32_t v=0; v<ClusterVoxels::VoxelsPerBrick; ++v)
          for(uint32_t corner=0; corner<8u && (b.occMask>>v & 1u)!=0u; ++corner) {
            const uint32_t at[] = {b.bx+(v&3u), b.by+(v>>2u&3u), b.bz+(v>>4u)};
            float d2 = 0.f;
            for(uint32_t a=0; a<3u; ++a) {
              const float d = float(at[a]+(corner>>a&1u)) - 0.5f*float(uint32_t(rest.qUvOrigin[0])>>(8u*a) & 255u);
              d2 += d*d;
              }
            require(d2<=radius*radius*1.0001f,"a cell sticks out of the bounds at rest");
            }
    }
    --cl.qUvOrigin[0];
    std::memcpy(bytes.data()+4*page.clusterTableWordOffset,&cl,sizeof(cl));
    require(!ClusterPages::validate(asset),"truncated crown surface accepted");
    ++cl.qUvOrigin[0];
    std::memcpy(bytes.data()+4*page.clusterTableWordOffset,&cl,sizeof(cl));
    std::memset(bytes.data()+4*(cl.indexWordOffset()-1),0xff,4); // second bone is now NoBone
    require(!ClusterPages::validate(asset),"missing second bone accepted");
    }

  // With a closed sector, the same source list describes the rest of the crown.
  // Place it well outside the sector so incorrect group bounds or origins are visible.
  instances[0].transform[3] = -320.f;
  opts.closedFoliage = true;
  opts.levelCount = 4;
  const auto sector = ClusterVoxels::buildFoliageVoxels(graph, opts);
  require(sector.sectorMetrics.size()==4 && sector.sectorMetrics.front().voxelSizeCm==0.5f &&
          sector.sectorMetrics.back().voxelSizeCm==sector.levelMetrics.front().voxelSizeCm,
          "sector must reach the base crown resolution at its coarsest level");
  for(const auto& level : sector.levelMetrics)
    require(level.clusterCount==1 && level.occupiedVoxels==1, "sector and remaining crown need separate levels");
  ClusterPages::BuildOptions packing;
  packing.fixedPositionStep = true;
  packing.voxelClusters = sector.voxelClusters;
  const auto packed = ClusterPages::build(sector.graph, packing);
  require(ClusterPages::validate(packed), "sector asset failed page validation");
  ClusterLod::View view {};
  view.camera = {0.f, 0.f, 300.f};
  view.viewportHeight = 1440.f;
  view.verticalProjection = 1.f;
  const auto near = ClusterPages::selectCutBvh(packed, view, 1.f, {});
  const auto firstVoxel = sector.graph.clusters.size();
  require(near.size() == 2 && std::min(near[0], near[1]) < firstVoxel && std::max(near[0], near[1]) >= firstVoxel,
          "near cut must have sector triangles and the remaining crown");
  const auto& v0 = sector.voxelClusters.at(std::max(near[0], near[1]) - firstVoxel);
  require(v0.refinedGroup == ClusterLod::NoGroup && v0.voxelSizeCm == 4.f && v0.originCm[0] == -320.f &&
          v0.bounds.center[0] + v0.bounds.radius < -290.f, "voxel-only V0 must have independent bounds and no children");
  std::vector<uint8_t> roots(packed.pages.size(), 0u);
  std::fill_n(roots.begin(), packed.rootPageCount, uint8_t(1));
  const auto fallback = ClusterPages::selectCutBvh(packed, view, 1.f, roots);
  require(fallback.size() == 2 && fallback[0] != fallback[1], "both parts need a resident fallback");
  std::array<float,2> sizes {};
  for(size_t i=0; i<sizes.size(); ++i) {
    require(fallback[i]>=firstVoxel,"coarse cut contains triangles");
    sizes[i] = sector.voxelClusters.at(fallback[i]-firstVoxel).voxelSizeCm;
    }
  std::sort(sizes.begin(),sizes.end());
  require(sizes==std::array<float,2>{4.f,32.f},"both parts must fall back to their own V3");

  // A contour replaces the voxel-only remainder at close range. The two
  // independent transitions must not replace each other's triangles.
  repeated.clusters[1].material = 2;
  const std::array<uint8_t,3> mixedFoliage = {0,1,1};
  opts.materialIsFoliage = mixedFoliage;
  opts.sectorMaterial = 2;
  const auto mixed = ClusterVoxels::buildFoliageVoxels(repeated, opts);
  packing.voxelClusters = mixed.voxelClusters;
  const auto asset = ClusterPages::build(mixed.graph, packing);
  require(ClusterPages::validate(asset), "mixed foliage asset failed validation");
  const auto close = ClusterPages::selectCutBvh(asset, view, 1.f, {});
  require(close.size()==2 && close[0]!=close[1] && close[0]<2 && close[1]<2,
          "both near surfaces must be triangles");
  view.camera[2] = 1200.f;
  const auto mid = ClusterPages::selectCutBvh(asset, view, 1.f, {});
  require(mid.size()==2 && std::min(mid[0],mid[1])==0 && std::max(mid[0],mid[1])>=2,
          "only the fine sector should switch to voxels first");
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

  // Keep the vertex openness unchanged while cutting holes in the atlas.
  auto cutouts = textures;
  auto& rgba = cutouts[1].rgba8;
  for(size_t i=3;i<rgba.size();i+=8)
    rgba[i] = 0;
  auto cardOpts = vOpts;
  cardOpts.materialTextures = cutouts;
  const auto cards = ClusterVoxels::buildFoliageVoxels(graph, cardOpts);
  require(!cards.voxelClusters.empty() &&
          cards.levelMetrics.front().occupiedVoxels < vox.levelMetrics.front().occupiedVoxels,
          "transparent card texels must not fill the voxel grid");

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

// Rays meet a crown with the density of its needles: closed bodies whose mean shadow is the covered share of the cell.
void testCrownTufts() {
  ClusterVoxels::VoxelCluster vc;
  vc.voxelSizeCm = 32.f;
  vc.originCm    = {100.f, 200.f, 300.f};
  vc.material    = 1u;
  for(uint32_t i=0; i<3u; ++i) {
    ClusterVoxels::Brick b;
    b.bx            = uint8_t(4u*i);
    b.occMask       = 0xF00F00F00F00F00Full;
    b.baseAlbedo[0] = 10u;
    b.baseAlbedo[1] = 200u;
    b.baseAlbedo[2] = 30u;
    b.surfaces.assign(size_t(std::popcount(b.occMask)), uint16_t(0x8888u)); // centre of the cell, code 8 of 0..15
    vc.bricks.push_back(b);
    }
  const size_t voxels = 3u*size_t(std::popcount(vc.bricks.front().occMask));

  ClusterLod::Graph graph;
  const size_t added = ClusterVoxels::appendVoxelTuftsToGraph(vc, graph, 0u);
  require(added==voxels*8u, "every voxel must become one octahedron");

  double surface = 0.0, volume = 0.0;
  size_t triangles = 0u;
  for(const auto& c : graph.clusters) {
    require(c.vertexCount>0u && c.vertexCount<=ClusterLod::MaxVertices &&
            c.triangleCount>0u && c.triangleCount<=ClusterLod::MaxTriangles && c.material==vc.material,
            "tuft cluster exceeds meshlet limits");
    triangles += c.triangleCount;
    for(uint32_t t=0; t<c.triangleCount; ++t) {
      double p[3][3] = {};
      for(uint32_t k=0; k<3u; ++k) {
        const auto& v = graph.vertices[graph.vertexIndices[c.vertexOffset + graph.indices[c.indexOffset + t*3u + k]]];
        require(v.uv[0]==float(10u + 200u*256u + 30u*65536u), "the colour of the brick must survive a float coordinate");
        double d2 = 0.0;
        for(size_t a=0; a<3u; ++a) {
          p[k][a] = double(v.position[a]) - double(vc.originCm[a]);
          const double d = double(v.position[a]) - double(c.bounds.center[a]);
          d2 += d*d;
          }
        require(std::sqrt(d2)<=double(c.bounds.radius)*1.0001, "tuft vertex outside the bounds of its cluster");
        }
      const double u[3] = {p[1][0]-p[0][0], p[1][1]-p[0][1], p[1][2]-p[0][2]};
      const double w[3] = {p[2][0]-p[0][0], p[2][1]-p[0][1], p[2][2]-p[0][2]};
      const double n[3] = {u[1]*w[2]-u[2]*w[1], u[2]*w[0]-u[0]*w[2], u[0]*w[1]-u[1]*w[0]};
      const auto& front = graph.vertices[graph.vertexIndices[c.vertexOffset + graph.indices[c.indexOffset + t*3u]]].normal;
      require(n[0]*double(front[0]) + n[1]*double(front[1]) + n[2]*double(front[2])<0.0, "a tuft shows rays its back");
      surface += 0.5*std::sqrt(n[0]*n[0]+n[1]*n[1]+n[2]*n[2]);
      volume  += (p[0][0]*n[0]+p[0][1]*n[1]+p[0][2]*n[2])/6.0;
      }
    }
  require(triangles==added, "clusters must hold every triangle that was counted");
  // the engine's front face: the cross product of the edges opposes the normal (frontFaces of mesh_gltf_test.cpp)
  require(volume<0.0, "tufts must be closed with their fronts outwards: rays from inside leave them");
  // a convex body of random orientation covers a quarter of its surface
  const double share = std::pow(9.0/(24.0*0.78), 2.0), cell = 32.0*32.0;
  require(std::abs(surface/4.0/double(voxels)/cell - share)<0.01, "a tuft must stop the light its needles stop");

  // without surfaces there is nothing to build them from: the caller falls back to boxes, with the same colour
  for(auto& b : vc.bricks)
    b.surfaces.clear();
  ClusterLod::Graph boxes;
  require(ClusterVoxels::appendVoxelTuftsToGraph(vc, boxes, 0u)==0u && boxes.vertices.empty(), "no surfaces, no tufts");
  vc.baseColor = 0xFF1EC80Au;
  require(ClusterVoxels::appendVoxelProxyToGraph(vc, boxes, 0u, 768u, true)>0u, "boxes must stand in for tufts");
  for(const auto& v : boxes.vertices)
    require(v.uv[0]==float(10u + 200u*256u + 30u*65536u), "boxes must carry the colour of the cluster");
  for(const auto& c : boxes.clusters)
    for(uint32_t t=0; t<c.triangleCount; ++t) {
      const auto at = [&](uint32_t k) -> const ClusterLod::Vertex& {
        return boxes.vertices[boxes.vertexIndices[c.vertexOffset + boxes.indices[c.indexOffset + t*3u + k]]];
        };
      const auto &a = at(0u).position, &b = at(1u).position, &d = at(2u).position, &n = at(0u).normal;
      const float x = (b[1]-a[1])*(d[2]-a[2]) - (b[2]-a[2])*(d[1]-a[1]);
      const float y = (b[2]-a[2])*(d[0]-a[0]) - (b[0]-a[0])*(d[2]-a[2]);
      const float z = (b[0]-a[0])*(d[1]-a[1]) - (b[1]-a[1])*(d[0]-a[0]);
      require(x*n[0] + y*n[1] + z*n[2]<0.f, "a box shows rays its back");
      }
  }

void testClosedShoots() {
  // One placement, five levels of one tetrahedron each. The faces of a level are split between two groups.
  using namespace ShootData;
  const float corner[4][3] = {{0,0,0},{1,0,0},{0,1,0},{0,0,1}};
  using Faces = std::array<std::array<uint32_t,3>,4>;
  const Faces outside {{{0,1,2},{0,3,1},{0,2,3},{1,3,2}}}; // clockwise, seen from outside
  const auto build = [&](const Faces& last, float zero, uint32_t version) {
    constexpr uint32_t groups = 10, p = HeaderWords, g = p+PlacementWords+2;
    std::vector<uint32_t> w {Magic,version,0,0,1,p,groups,g};
    w.resize(g+groups*GroupWords);
    w[p+15] = groups;
    w[g-2]  = 2u | (4u<<16);
    w[g-1]  = 6u | (8u<<16);
    for(uint32_t i=0; i<groups; ++i) {
      w[g+i*GroupWords+3] = uint32_t(w.size());
      w[g+i*GroupWords+7] = 6u | (2u<<8);
      const Faces& faces = i+2<groups ? outside : last;
      for(uint32_t t=0; t<2; ++t)
        for(uint32_t v : faces[2*(i%2)+t]) {
          for(float x : corner[v])
            w.push_back(std::bit_cast<uint32_t>(x==0.f && i%2==1 ? zero : x));
          w.insert(w.end(),3,0u);
          }
      w.insert(w.end(),{0x020100u,0x050403u});
      }
    return w;
    };
  Faces flipped = outside, open = outside, inside = outside;
  std::swap(flipped[3][0],flipped[3][1]);
  open[3] = open[2];
  for(auto& f : inside)
    std::swap(f[0],f[1]);
  require(isClosed(build(outside,0.f,ThinnedVersion)),"closed needles must be recognised across groups");
  require(isClosed(build(outside,-0.f,ThinnedVersion)),"a signed zero must not open an edge");
  require(!isClosed(build(flipped,0.f,ThinnedVersion)),"a flipped face needs both sides");
  require(!isClosed(build(open,0.f,ThinnedVersion)),"an open level needs both sides");
  require(!isClosed(build(inside,0.f,ThinnedVersion)),"needles wound inside out need both sides");
  require(!isClosed(build(outside,0.f,MaskVersion)),"assets with fields keep both sides");
  }

void testCrownCuts(const std::filesystem::path& path) {
  // The GLB is not required here. Use its recorded identity and validate the
  // page payload, shoot payload and their cross-file checksum through the loaders.
  uint32_t header[6] = {};
  std::ifstream in(path,std::ios::binary);
  require(path.extension()==".clod" && bool(in.read(reinterpret_cast<char*>(header),sizeof(header))),
          "cannot read crown .clod header");
  const auto file = MeshClusterLod::readPaged(path,header[4],header[5]);
  require(file && file->version==MeshClusterLod::VoxelVersion,"invalid crown .clod");
  const auto& asset = file->asset;
  const auto words = ShootData::load(path,asset.clusterCount,uint32_t(asset.rigBones.size()));
  require(!words.empty() && words[1]>=ShootData::MaskVersion,"expected paired crown .shoots v7 or v8");
  if(words[1]==ShootData::ThinnedVersion) {
    auto bad = words;
    const size_t index = words[7]-2*words[4];
    bad[index] &= ~65535u;
    bad.back() = ShootData::imageCrc(std::span(bad).first(bad.size()-1));
    bool rejected = false;
    try {
      ShootData::validate(bad,asset.clusterCount,uint32_t(asset.rigBones.size()));
      } catch(const std::runtime_error&) {
      rejected = true;
      }
    require(rejected,"empty first needle range must fail validation");
    }
  auto graph = ClusterPages::decodeToGraph(asset);

  // A replacement may contain many clusters. Count the whole replacement
  // once per shoot, including all contour fragments at the finest level.
  struct Node {
    uint32_t parent = ClusterLod::NoGroup;
    uint32_t level = 0, count = 0, selected = 0;
    bool hasChildren = false;
    };
  const auto firstShoot = uint32_t(graph.groups.size());
  std::vector<Node> nodes(firstShoot+words[4]);
  std::vector<uint32_t> owner(asset.clusterCount,ClusterLod::NoGroup);
  const ClusterLod::View view{{0.f,asset.rigHeightCm*0.5f,4500.f},1440.f,1.428148f};
  std::set<float> boundaries;
  for(uint32_t i=0; i<asset.clusterCount; ++i) {
    const auto& c = graph.clusters[i];
    const uint32_t shoot = words[ShootData::HeaderWords+i] & ~ShootData::Leader;
    if(c.material==0 && shoot==0)
      continue;
    require(c.material==1 && (shoot!=0)==(c.level==0) && (shoot!=0)==(c.refinedGroup==ClusterLod::NoGroup),
            "invalid crown contour ownership");
    if(shoot==0) {
      require(c.refinedGroup<c.parentGroup,"crown transitions must be topological");
      const auto& child = graph.groups.at(c.refinedGroup);
      const auto& parent = graph.groups.at(c.parentGroup);
      require(std::isfinite(child.errorCm) && child.errorCm>0 && child.errorCm<=parent.errorCm,
              "non-monotonic crown error");
      const auto& a = child.bounds.center;
      const auto& b = parent.bounds.center;
      require(std::hypot(a[0]-b[0],a[1]-b[1],a[2]-b[2])+child.bounds.radius<=parent.bounds.radius+asset.positionStep,
              "parent does not enclose the child transition");
      boundaries.insert(ClusterLod::projectError(child,view));
      }
    owner[i] = shoot ? firstShoot+shoot-1 : c.refinedGroup;
    auto& node = nodes.at(owner[i]);
    require(node.count==0 || (node.parent==c.parentGroup && node.level==c.level),
            "one replacement split across independent crown transitions");
    node.parent = c.parentGroup;
    node.level = c.level;
    nodes.at(c.parentGroup).hasChildren = true;
    ++node.count;
    }
  std::array<bool,ClusterVoxels::CrownLevels+1> levels {};
  for(const auto& node : nodes) {
    if(node.count==0)
      continue;
    require(node.level==0 || node.hasChildren,"crown replacement without shoots");
    const auto& parent = nodes.at(node.parent);
    require(parent.count==0 ? std::isinf(graph.groups.at(node.parent).errorCm) : parent.level==node.level+1,
            "crown hierarchy skipped a level");
    }
  auto check = [&](float px, std::span<const uint8_t> resident) {
    const auto cut = ClusterPages::selectCutBvh(asset,view,px,resident);
    if(cut!=ClusterLod::selectCut(graph,view,px)) {
      const size_t pages = resident.empty() ? asset.pages.size() : size_t(std::count(resident.begin(),resident.end(),1));
      std::cerr << "thresholdPx=" << std::hexfloat << px << " residentPages=" << pages << '\n';
      throw std::runtime_error("crown BVH cut differs from linear cut");
      }
    for(auto& n : nodes)
      n.selected = 0;
    for(auto id : cut)
      if(owner.at(id)!=ClusterLod::NoGroup) {
        auto& node = nodes[owner[id]];
        ++node.selected;
        levels.at(node.level) = true;
        }
    for(uint32_t s=firstShoot; s<nodes.size(); ++s) {
      uint32_t owners = 0;
      for(auto i=s; i!=ClusterLod::NoGroup; i=nodes.at(i).parent) {
        const auto& n = nodes.at(i);
        require(n.selected==0 || n.selected==n.count,"incomplete crown replacement");
        owners += uint32_t(n.selected!=0);
        }
      require(owners==1,"missing or duplicated shoot in crown cut");
      }
    };
  for(float px : boundaries) {
    check(std::nextafter(px,0.f),{});
    check(px,{});
    check(std::nextafter(px,std::numeric_limits<float>::infinity()),{});
    }
  require(std::ranges::all_of(levels,[](bool active){return active;}),"unreachable crown level");
  // A missing child page makes its replacement terminal at any positive
  // threshold. Restore one page at a time and compare every intermediate cut.
  std::vector<uint8_t> resident(asset.pages.size());
  std::fill_n(resident.begin(),asset.rootPageCount,uint8_t(1));
  for(size_t p=asset.rootPageCount; p<=asset.pages.size(); ++p) {
    for(size_t g=0; g<graph.groups.size(); ++g) {
      const auto page = asset.groupChildPage[g];
      graph.groups[g].errorCm = page==ClusterPages::InvalidIndex || page<p ? asset.groups[g].errorCm : 0.f;
      }
    check(std::numeric_limits<float>::epsilon(),resident);
    check(1.f,resident);
    if(p<resident.size())
      resident[p] = 1;
    }
  std::cout << "crown cuts: OK shoots=" << words[4] << " voxelLevels=" << ClusterVoxels::CrownLevels
            << " boundaries=" << boundaries.size() << " pages=" << asset.pages.size()
            << " roots=" << asset.rootPageCount << "\n";
  }

} // namespace

int main(int argc, char** argv) {
  try {
    if(argc>1) {
      require(argc==3 && std::string_view(argv[1])=="--crown","usage: gothic-cluster-voxels-test [--crown file.clod]");
      testCrownCuts(argv[2]);
      return 0;
      }
    testBitHelpers();
    testToksvigRoughnessIncrease();
    testClosedFoliageCoverage();
    testSpruceVoxelPipeline();
    testCrownTufts();
    testClosedShoots();
    return 0;
    }
  catch(const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
    }
  }
