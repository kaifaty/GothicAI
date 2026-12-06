#include "graphics/landscapefartiles.h"
#include "graphics/mesh/submesh/packedmesh.h"
#include "physics/worldcloth.h"
#include "worldchunkcookedsource.h"
#include "worldfartilebuild.h"
#include "worldfartilebundle.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

void require(bool cond, const std::string& msg) {
  if(!cond)
    throw std::runtime_error("fartiles_contract failed: "+msg);
  }

void setEnvVar(const char* name, const char* value) {
#ifdef _WIN32
  _putenv_s(name, value ? value : "");
#else
  if(value==nullptr)
    unsetenv(name);
  else
    setenv(name, value, 1);
#endif
  }

using PtBits = std::array<uint32_t,3>;
using EdgeBits = std::pair<PtBits,PtBits>;

PtBits ptBits(float x, float y, float z) {
  auto b = [](float v) { return std::bit_cast<uint32_t>(v==0.f ? 0.f : v); };
  return {b(x),b(y),b(z)};
  }

EdgeBits canonEdge(PtBits a, PtBits b) {
  return a<b ? EdgeBits{a,b} : EdgeBits{b,a};
  }

// Builds a dense 8 x 4 chunk world (two adjacent 4 x 4 = 256 m tiles) with:
//   - smooth rolling heightfield (continuous across all 64 m chunk borders)
//   - two opaque materials meeting along z = 128 m (an internal 64 m border!)
//   - one locked alpha-test card per tile inside cell (1,1) and (5,1)
void makeSyntheticWorld(asset::WorldMesh& mesh, ChunkTable& table, std::vector<uint8_t>& lockedMaterials) {
  constexpr int chunksX = 8;
  constexpr int chunksZ = 4;
  constexpr int subPerChunk = 12; // 12 x 12 quads = 288 tris/chunk -> 9,216 terrain tris
  constexpr float cellCm = float(ChunkId::Size);
  constexpr float stepCm = cellCm / float(subPerChunk);

  asset::Material grass;
  grass.name    = "NW_NATURE_GRASS_01";
  grass.texture = "NW_NATURE_GRASS_01.TGA";
  grass.group   = asset::MaterialGroup::EARTH;
  asset::Material rock;
  rock.name    = "NW_NATURE_ROCK_01";
  rock.texture = "NW_NATURE_ROCK_01.TGA";
  rock.group   = asset::MaterialGroup::STONE;
  asset::Material card;
  card.name       = "NW_NATURE_CARD_01";
  card.texture    = "NW_NATURE_CARD_01.TGA";
  card.group      = asset::MaterialGroup::WOOD;
  card.alpha_func = asset::AlphaFunction::BLEND;

  mesh.materials = {grass, rock, card};
  lockedMaterials = {0, 0, 1};

  const int gridX = chunksX * subPerChunk;
  const int gridZ = chunksZ * subPerChunk;
  const auto vid = [&](int gx, int gz) -> uint32_t { return uint32_t(gz*(gridX+1) + gx); };

  mesh.vertices.resize(size_t(gridX+1)*size_t(gridZ+1));
  mesh.features.resize(mesh.vertices.size());
  for(int gz=0; gz<=gridZ; ++gz) {
    for(int gx=0; gx<=gridX; ++gx) {
      const float x = float(gx)*stepCm;
      const float z = float(gz)*stepCm;
      // Gentle macro wave (~120 cm amplitude over 512 m -> tiny curvature inside 256 m, collapses deeply).
      const float y = 120.f * std::sin(x * 0.00012f) * std::cos(z * 0.00015f);
      const uint32_t id = vid(gx,gz);
      mesh.vertices[id] = {x,y,z};
      mesh.features[id] = {{x*0.002f,z*0.002f},0xFFFFFFFFu,{0.f,1.f,0.f}};
      }
    }

  table.entries.reserve(size_t(chunksX*chunksZ));
  for(int cz=0; cz<chunksZ; ++cz) {
    for(int cx=0; cx<chunksX; ++cx) {
      ChunkTable::Entry e;
      e.id   = {cx,cz};
      e.file = "chunks/"+std::to_string(cx)+"_"+std::to_string(cz)+".glb";
      e.min  = {float(cx)*cellCm,-200.f,float(cz)*cellCm};
      e.max  = {float(cx+1)*cellCm,200.f,float(cz+1)*cellCm};
      table.entries.push_back(std::move(e));
      }
    }

  auto addTri = [&](uint32_t a, uint32_t b, uint32_t c, uint32_t mat, uint32_t cell) {
    mesh.polygons.vertex_indices.push_back(a);
    mesh.polygons.vertex_indices.push_back(b);
    mesh.polygons.vertex_indices.push_back(c);
    mesh.polygons.feature_indices.push_back(a);
    mesh.polygons.feature_indices.push_back(b);
    mesh.polygons.feature_indices.push_back(c);
    mesh.polygons.material_indices.push_back(mat);
    mesh.polygons.lightmap_indices.push_back(-1);
    mesh.polygons.flags.emplace_back();
    table.triangleChunks.push_back(cell);
    ++table.entries[cell].triangleCount;
    };

  for(int cz=0; cz<chunksZ; ++cz) {
    for(int cx=0; cx<chunksX; ++cx) {
      const uint32_t cell = uint32_t(cz*chunksX + cx);
      const uint32_t mat  = (cz < 2) ? 0u : 1u;
      for(int lz=0; lz<subPerChunk; ++lz) {
        for(int lx=0; lx<subPerChunk; ++lx) {
          const int gx = cx*subPerChunk + lx;
          const int gz = cz*subPerChunk + lz;
          const uint32_t v00 = vid(gx,gz);
          const uint32_t v10 = vid(gx+1,gz);
          const uint32_t v01 = vid(gx,gz+1);
          const uint32_t v11 = vid(gx+1,gz+1);
          addTri(v00,v01,v11,mat,cell);
          addTri(v00,v11,v10,mat,cell);
          }
        }
      }
    }

  // Add a subdivided 4x4 flat alpha-test card inside cell (1,1) and cell (5,1).
  for(int tile=0; tile<2; ++tile) {
    const int cx = tile*4 + 1;
    const int cz = 1;
    const uint32_t cell = uint32_t(cz*chunksX + cx);
    const float x0 = (float(cx)+0.3f)*cellCm;
    const float z0 = (float(cz)+0.3f)*cellCm;
    const float y0 = 300.f;
    const float cardStep = 100.f;
    const uint32_t baseV = uint32_t(mesh.vertices.size());
    for(int iy=0; iy<=4; ++iy) {
      for(int ix=0; ix<=4; ++ix) {
        mesh.vertices.push_back({x0+float(ix)*cardStep, y0+float(iy)*cardStep, z0});
        mesh.features.push_back({{float(ix)*0.25f,float(iy)*0.25f},0xFFFFFFFFu,{0.f,0.f,1.f}});
        }
      }
    for(int iy=0; iy<4; ++iy) {
      for(int ix=0; ix<4; ++ix) {
        const uint32_t a = baseV + uint32_t(iy*5 + ix);
        const uint32_t b = baseV + uint32_t(iy*5 + ix + 1);
        const uint32_t c = baseV + uint32_t((iy+1)*5 + ix);
        const uint32_t d = baseV + uint32_t((iy+1)*5 + ix + 1);
        addTri(a,b,d,2u,cell);
        addTri(a,d,c,2u,cell);
        }
      }
    }
  }

void testBuildAndBoundaries() {
  asset::WorldMesh mesh;
  ChunkTable table;
  std::vector<uint8_t> locked;
  makeSyntheticWorld(mesh,table,locked);

  FarTileBuildOptions opts;
  opts.tileCells     = 4;
  opts.targetErrorCm = 15.0f;
  opts.lockedErrorCm = 1.0f;

  auto r1 = buildFarTileBundle(mesh,table,locked,opts);
  auto r2 = buildFarTileBundle(mesh,table,locked,opts);

  r1.data.header.worldSize      = 123456;
  r1.data.header.worldCrc32     = 0xAABBCCDDu;
  r1.data.header.clothAlgorithm = WorldCloth::Algorithm;
  r1.data.header.rulesSha256    = WorldCloth::rulesSha256();
  r2.data.header = r1.data.header;

  const auto bytes1 = encodeFarTileBundle(r1.data);
  const auto bytes2 = encodeFarTileBundle(r2.data);
  require(bytes1==bytes2, "buildFarTileBundle must be deterministic");
  require(r1.data.tiles.size()==2, "expected exactly 2 4x4 tiles for 8x4 chunks");
  require(r1.outputTriangles*4 < r1.inputTriangles,
          "expected >4x triangle reduction, got "+std::to_string(r1.inputTriangles)+" -> "+
          std::to_string(r1.outputTriangles));

  // Verify the shared 256 m seam (x = 4 * 6400 = 25600 cm) has bit-exact L0 edges on BOTH tiles!
  const float seamX = 4.f * float(ChunkId::Size);
  std::set<EdgeBits> expectedSeamEdges;
  for(size_t t=0; t<mesh.polygons.material_indices.size(); ++t) {
    for(unsigned k=0; k<3; ++k) {
      const auto& p0 = mesh.vertices[mesh.polygons.vertex_indices[t*3+k]];
      const auto& p1 = mesh.vertices[mesh.polygons.vertex_indices[t*3+(k+1)%3]];
      if(p0.x==seamX && p1.x==seamX)
        expectedSeamEdges.insert(canonEdge(ptBits(p0.x,p0.y,p0.z),ptBits(p1.x,p1.y,p1.z)));
      }
    }
  require(!expectedSeamEdges.empty(), "synthetic seam must have edges");

  const auto opened = FarTileBundle::open(bytes1,"mem.wft");
  for(size_t ti=0; ti<opened.tiles().size(); ++ti) {
    const auto tileMesh = opened.readTileMesh(ti);
    std::set<EdgeBits> tileSeamEdges;
    size_t cardTris = 0;
    for(size_t t=0; t<tileMesh.polygons.material_indices.size(); ++t) {
      const uint32_t m = tileMesh.polygons.material_indices[t];
      if(tileMesh.materials[m].alpha_func==asset::AlphaFunction::BLEND)
        ++cardTris;
      for(unsigned k=0; k<3; ++k) {
        const auto& p0 = tileMesh.vertices[tileMesh.polygons.vertex_indices[t*3+k]];
        const auto& p1 = tileMesh.vertices[tileMesh.polygons.vertex_indices[t*3+(k+1)%3]];
        if(p0.x==seamX && p1.x==seamX)
          tileSeamEdges.insert(canonEdge(ptBits(p0.x,p0.y,p0.z),ptBits(p1.x,p1.y,p1.z)));
        }
      }
    require(tileSeamEdges==expectedSeamEdges,
            "tile "+std::to_string(ti)+" outer 256 m seam must match L0 bit-for-bit");
    require(cardTris>0 && cardTris<=32, "alpha-test card must survive simplification");

    // Verify PackedMesh packs every tile cleanly without throwing.
    std::vector<uint32_t> triIds(tileMesh.polygons.material_indices.size());
    for(size_t i=0;i<triIds.size();++i) triIds[i] = uint32_t(i);
    PackedMesh packed(tileMesh,triIds);
    require(!packed.meshletBounds.empty(), "packed far tile must emit meshlets");
    require(packed.subMeshes.size()==3, "all 3 materials must remain present in tile");
    }

  // Verify internal 64 m borders (x = 6400, 12800, 19200) were unlocked and simplified!
  const auto tile0 = opened.readTileMesh(0);
  std::set<PtBits> internalPts;
  for(const auto& v : tile0.vertices) {
    if(v.x==float(ChunkId::Size) || v.x==2.f*float(ChunkId::Size) || v.x==3.f*float(ChunkId::Size))
      internalPts.insert(ptBits(v.x,v.y,v.z));
    }
  // Original had 3 lines * 49 vertices = 147 vertices along internal 64 m X borders.
  require(internalPts.size() < 80,
          "expected internal 64 m chunk borders to simplify, still have "+std::to_string(internalPts.size()));

  // Verify disk round-trip with openHeader() + on-demand readTileMesh() matches in-memory read().
  const fs::path tmpPath = fs::temp_directory_path() / "gothic_fartiles_contract_test.wft";
  {
  std::ofstream out(tmpPath, std::ios::binary);
  out.write(reinterpret_cast<const char*>(bytes1.data()), std::streamsize(bytes1.size()));
  }
  const auto fullDisk = FarTileBundle::read(tmpPath);
  const auto hdrDisk  = FarTileBundle::openHeader(tmpPath);
  require(hdrDisk.vertices().empty() && hdrDisk.triangles().empty(),
          "openHeader must not pin vertex/triangle buffers in RAM");
  require(hdrDisk.memoryBytes() < fullDisk.memoryBytes(), "openHeader must use less RAM than full read");
  for(size_t ti=0; ti<fullDisk.tiles().size(); ++ti) {
    const auto mFull = fullDisk.readTileMesh(ti);
    const auto mHdr  = hdrDisk.readTileMesh(ti);
    require(mFull.vertices.size()==mHdr.vertices.size(), "on-demand vertex count mismatch");
    require(mFull.polygons.vertex_indices==mHdr.polygons.vertex_indices, "on-demand indices mismatch");
    require(mFull.polygons.material_indices==mHdr.polygons.material_indices, "on-demand materials mismatch");
    }

  // Verify checkFarTileBundle accepts matching CookedSet and rejects mismatches.
  CookedSet set;
  set.source.world = "TEST";
  set.source.size  = 123456;
  set.source.crc32 = 0xAABBCCDDu;
  set.cells        = uint32_t(table.entries.size());
  set.indexSha256  = r1.data.header.indexSha256;
  checkFarTileBundle(hdrDisk,set);

  {
  auto badSet = set;
  badSet.indexSha256[0] ^= 0xFFu;
  bool threw = false;
  try { checkFarTileBundle(hdrDisk,badSet); }
  catch(const std::exception&) { threw = true; }
  require(threw, "checkFarTileBundle must reject mismatched indexSha256");
  }

  {
  // A chunk GLB changed after cooking (same totals, other length): the cell reads its current GLB,
  // so the tiles cooked from the old geometry must not be used.
  auto staleSet = set;
  staleSet.stale = "0_0.glb had 10 bytes at world load, the index lists the cell with a GLB of 9 bytes";
  bool threw = false;
  try { checkFarTileBundle(hdrDisk,staleSet); }
  catch(const std::exception&) { threw = true; }
  require(threw, "checkFarTileBundle must reject a cooked set with a stale chunk");
  }

  // Verify corrupted bytes are rejected cleanly.
  {
  auto bad = bytes1;
  bad[0] = 'X';
  bool threw = false;
  try { (void)FarTileBundle::open(bad,"corrupt.wft"); }
  catch(const std::exception&) { threw = true; }
  require(threw, "FarTileBundle::open must reject bad magic");
  }
  {
  auto trunc = std::vector<uint8_t>(bytes1.begin(), bytes1.begin()+100);
  bool threw = false;
  try { (void)FarTileBundle::open(trunc,"trunc.wft"); }
  catch(const std::exception&) { threw = true; }
  require(threw, "FarTileBundle::open must reject truncated file");
  }

  std::error_code ec;
  fs::remove(tmpPath, ec);
  }

void testHysteresisAndKillSwitches() {
  const float tmin[3] = {0.f, 0.f, 0.f};
  const float tmax[3] = {25600.f, 500.f, 25600.f};
  const FarTileHysteresis cfg;

  // Outside when no cell is Near or Far.
  require(evaluateFarTileMode(FarTileMode::FarTile, tmin, tmax, false, false,
                              {0.f,0.f,0.f}, {0.f,0.f,0.f}, cfg) == FarTileMode::Outside,
          "must be Outside when no cells are resident");

  // Near always forces Detail regardless of distance.
  require(evaluateFarTileMode(FarTileMode::FarTile, tmin, tmax, true, true,
                              {90000.f,0.f,0.f}, {90000.f,0.f,0.f}, cfg) == FarTileMode::Detail,
          "any Near cell must force Detail");

  // Hysteresis band: 220 m (= 22000 cm) outside tmax.x = 25600 -> x = 47600 cm.
  const Tempest::Vec3 midPt(25600.f + 22000.f, 0.f, 12800.f);
  require(evaluateFarTileMode(FarTileMode::FarTile, tmin, tmax, false, true, midPt, midPt, cfg) == FarTileMode::FarTile,
          "hysteresis must keep FarTile at 220 m");
  require(evaluateFarTileMode(FarTileMode::Detail, tmin, tmax, false, true, midPt, midPt, cfg) == FarTileMode::Detail,
          "hysteresis must keep Detail at 220 m");

  // Entering <= 192 m switches FarTile -> Detail.
  const Tempest::Vec3 nearPt(25600.f + 19000.f, 0.f, 12800.f);
  require(evaluateFarTileMode(FarTileMode::FarTile, tmin, tmax, false, true, nearPt, nearPt, cfg) == FarTileMode::Detail,
          "<= 192 m must enter Detail");

  // Exiting > 256 m switches Detail -> FarTile.
  const Tempest::Vec3 farPt(25600.f + 26000.f, 0.f, 12800.f);
  require(evaluateFarTileMode(FarTileMode::Detail, tmin, tmax, false, true, farPt, farPt, cfg) == FarTileMode::FarTile,
          "> 256 m must exit Detail to FarTile");

  // Kill-switch checks.
  setEnvVar("OPENGOTHIC_FAR_TILES", nullptr);
  setEnvVar("OPENGOTHIC_CLUSTER_LOD", nullptr);
  setEnvVar("OPENGOTHIC_CLUSTER_LOD_PX", nullptr);
  require(LandscapeFarTiles::enabled(), "enabled by default");

  setEnvVar("OPENGOTHIC_FAR_TILES", "0");
  require(!LandscapeFarTiles::enabled(), "OPENGOTHIC_FAR_TILES=0 must disable");

  setEnvVar("OPENGOTHIC_FAR_TILES", nullptr);
  setEnvVar("OPENGOTHIC_CLUSTER_LOD", "0");
  require(!LandscapeFarTiles::enabled(), "OPENGOTHIC_CLUSTER_LOD=0 must disable far tiles");

  setEnvVar("OPENGOTHIC_FAR_TILES", "1");
  require(LandscapeFarTiles::enabled(), "explicit OPENGOTHIC_FAR_TILES=1 overrides cluster lod off");

  setEnvVar("OPENGOTHIC_FAR_TILES", nullptr);
  setEnvVar("OPENGOTHIC_CLUSTER_LOD", nullptr);
  setEnvVar("OPENGOTHIC_CLUSTER_LOD_PX", "0");
  require(!LandscapeFarTiles::enabled(), "OPENGOTHIC_CLUSTER_LOD_PX=0 must disable far tiles for L0 masks");

  setEnvVar("OPENGOTHIC_FAR_TILES", "1");
  require(!LandscapeFarTiles::enabled(),
          "OPENGOTHIC_CLUSTER_LOD_PX=0 must win over explicit OPENGOTHIC_FAR_TILES=1 (L0 reference captures)");

  setEnvVar("OPENGOTHIC_FAR_TILES", nullptr);
  setEnvVar("OPENGOTHIC_CLUSTER_LOD_PX", nullptr);
  }

void testSwapWaitsForEveryCell() {
  using S = FarTileChildState;
  // Near cells published, a Far cell still packing: the tile must stay (no holes).
  const S nearDoneFarPending[] = {{false,true},{false,true},{false,false},{true,false}};
  require(!farTileSwapReady(nearDoneFarPending), "tile must stay while any non-Outside cell is unpublished");
  // Every non-Outside cell ready (failed cells count as ready): swap.
  const S allReady[] = {{false,true},{false,true},{true,false},{true,false}};
  require(farTileSwapReady(allReady), "tile must give way when every non-Outside cell is ready");
  // Only Outside cells: nothing to wait for.
  const S allOutside[] = {{true,false},{true,false}};
  require(farTileSwapReady(allOutside), "Outside cells must not hold the tile");
  }

}

int main() {
  try {
    testBuildAndBoundaries();
    testHysteresisAndKillSwitches();
    testSwapWaitsForEveryCell();
    std::cout << "gothic-fartiles-contract: OK\n";
    return 0;
    }
  catch(const std::exception& e) {
    std::cerr << e.what() << "\n";
    return 1;
    }
  }
