#include "worldfartilebuild.h"

#include "gothicglb.h"
#include "graphics/mesh/clusterlod.h"
#include "physics/worldcloth.h"
#include "physics/worldclothbundle.h"
#include "worldchunkcook.h"

#include <meshoptimizer.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <stdexcept>
#include <thread>
#include <unordered_map>
#include <unordered_set>

namespace fs = std::filesystem;

namespace {

using Clock = std::chrono::steady_clock;

[[noreturn]] void fail(const std::string& reason) {
  throw std::runtime_error("world far tiles build: "+reason);
  }

int32_t floorDiv(int32_t v, int32_t d) {
  return v>=0 ? v/d : (v - d + 1)/d;
  }

uint32_t normBits(float v) {
  return std::bit_cast<uint32_t>(v==0.f ? 0.f : v);
  }

struct PosKey {
  uint32_t x = 0, y = 0, z = 0;
  bool operator==(const PosKey&) const = default;
  };

struct PosKeyHash {
  size_t operator()(const PosKey& k) const noexcept {
    uint64_t h = 0x9E3779B97F4A7C15ull;
    const auto mix = [&](uint32_t v) {
      h ^= uint64_t(v) + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2);
      };
    mix(k.x); mix(k.y); mix(k.z);
    return size_t(h);
    }
  };

PosKey posKey(float x, float y, float z) {
  return {normBits(x),normBits(y),normBits(z)};
  }

struct EdgeKey {
  uint32_t a = 0, b = 0;
  bool operator==(const EdgeKey&) const = default;
  };

struct EdgeKeyHash {
  size_t operator()(const EdgeKey& e) const noexcept {
    return size_t((uint64_t(e.a)*0x9E3779B185EBCA87ull) ^ (uint64_t(e.b)*0xC2B2AE3D27D4EB4Full));
    }
  };

struct WedgeKey {
  uint32_t pos = 0;
  uint32_t nx = 0, ny = 0, nz = 0;
  uint32_t u = 0, v = 0;
  uint32_t light = 0;
  uint32_t mat = 0;
  bool operator==(const WedgeKey&) const = default;
  };

struct WedgeKeyHash {
  size_t operator()(const WedgeKey& k) const noexcept {
    uint64_t h = 0x9E3779B97F4A7C15ull;
    const auto mix = [&](uint32_t val) {
      h ^= uint64_t(val) + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2);
      };
    mix(k.pos); mix(k.nx); mix(k.ny); mix(k.nz);
    mix(k.u); mix(k.v); mix(k.light); mix(k.mat);
    return size_t(h);
    }
  };

struct TileCoord {
  int32_t x = 0, z = 0;
  bool operator<(const TileCoord& o) const {
    return x!=o.x ? x<o.x : z<o.z;
    }
  bool operator==(const TileCoord&) const = default;
  };

struct RawCorner {
  uint32_t canonPos = 0;
  float    nx = 0.f, ny = 0.f, nz = 0.f;
  float    u = 0.f, v = 0.f;
  uint32_t light = 0xFFFFFFFFu;
  };

struct RawTriangle {
  RawCorner c[3];
  uint32_t  material = 0;
  };

struct TileInput {
  TileCoord                coord;
  std::vector<uint32_t>    cells;
  std::vector<RawTriangle> triangles;
  };

struct TileOutput {
  TileCoord                  coord;
  std::vector<uint32_t>      cells;
  float                      min[3] = {};
  float                      max[3] = {};
  std::vector<wft::Vertex>   vertices;
  std::vector<wft::Triangle> triangles;
  float                      maxErrorCm = 0.f;
  };

struct WedgeAttr {
  float data[9]; // nx, ny, nz, u, v, r, g, b, a
  };

WedgeAttr makeWedgeAttr(const RawCorner& c) {
  const float inv255 = 1.f/255.f;
  const float b = float((c.light >> 0) & 0xFFu) * inv255;
  const float g = float((c.light >> 8) & 0xFFu) * inv255;
  const float r = float((c.light >> 16) & 0xFFu) * inv255;
  const float a = float((c.light >> 24) & 0xFFu) * inv255;
  return {{c.nx,c.ny,c.nz,c.u,c.v,r,g,b,a}};
  }

bool isDegenerateTri(const asset::Vec3& p0, const asset::Vec3& p1, const asset::Vec3& p2) {
  const double e1x = double(p1.x)-p0.x, e1y = double(p1.y)-p0.y, e1z = double(p1.z)-p0.z;
  const double e2x = double(p2.x)-p0.x, e2y = double(p2.y)-p0.y, e2z = double(p2.z)-p0.z;
  const double cx = e1y*e2z - e1z*e2y;
  const double cy = e1z*e2x - e1x*e2z;
  const double cz = e1x*e2y - e1y*e2x;
  return (cx*cx + cy*cy + cz*cz) < 1e-6;
  }

// Simplifies one domain (either opaque terrain or locked/water/alpha-test geometry) inside a tile.
// Positions are shifted to the tile center so float32 quadrics keep sub-millimetre precision.
void simplifyDomain(std::span<const size_t> triIndices,
                    const std::vector<RawTriangle>& tileTris,
                    const std::vector<asset::Vec3>& canonicalPos,
                    const std::unordered_set<uint32_t>& hardLockedCanon,
                    const asset::Vec3& tileCenter,
                    float tileExtentCm,
                    float errorLimitCm,
                    std::vector<wft::Vertex>& outVertices,
                    std::vector<wft::Triangle>& outTriangles,
                    float& outMaxErrCm) {
  if(triIndices.empty())
    return;

  std::unordered_map<uint32_t,uint32_t> canonToLocal;
  canonToLocal.reserve(triIndices.size()*2);
  std::vector<uint32_t> localCanon;
  localCanon.reserve(triIndices.size()*2);
  auto toLocal = [&](uint32_t c) -> uint32_t {
    auto [it,ins] = canonToLocal.emplace(c,uint32_t(localCanon.size()));
    if(ins)
      localCanon.push_back(c);
    return it->second;
    };

  std::unordered_map<WedgeKey,uint32_t,WedgeKeyHash> wedgeMap;
  wedgeMap.reserve(triIndices.size()*2);
  std::vector<std::array<float,3>> wedgePos;
  std::vector<WedgeAttr>           wedgeAttr;
  std::vector<wft::Vertex>         wedgeOrig;
  std::vector<uint32_t>            wedgeLocal;
  std::vector<uint32_t>            wedgeMat;
  std::vector<uint32_t>            srcIndices;
  srcIndices.reserve(triIndices.size()*3);

  std::unordered_map<EdgeKey,ClusterLod::EdgeIncidence,EdgeKeyHash> edgeInc;
  edgeInc.reserve(triIndices.size()*2);
  std::unordered_map<EdgeKey,uint32_t,EdgeKeyHash> edgeMat;
  edgeMat.reserve(triIndices.size()*2);
  constexpr uint32_t SeamMat = 0xFFFFFFFFu;

  for(const size_t ti : triIndices) {
    const auto& tr = tileTris[ti];
    const uint32_t lv[3] = {toLocal(tr.c[0].canonPos),toLocal(tr.c[1].canonPos),toLocal(tr.c[2].canonPos)};
    if(lv[0]==lv[1] || lv[1]==lv[2] || lv[2]==lv[0])
      continue;
    const auto f = ClusterLod::canonicalFace(lv[0],lv[1],lv[2]);
    for(unsigned k=0;k<3;++k) {
      const uint32_t a = lv[k], b = lv[(k+1)%3];
      const EdgeKey ek{std::min(a,b),std::max(a,b)};
      edgeInc[ek].add(a,b,f);
      auto [mit,mins] = edgeMat.emplace(ek,tr.material);
      if(!mins && mit->second!=tr.material)
        mit->second = SeamMat;
      }
    for(unsigned k=0;k<3;++k) {
      const auto& c = tr.c[k];
      const WedgeKey wk{lv[k],normBits(c.nx),normBits(c.ny),normBits(c.nz),
                        normBits(c.u),normBits(c.v),c.light,tr.material};
      auto [it,ins] = wedgeMap.emplace(wk,uint32_t(wedgePos.size()));
      if(ins) {
        const auto& p = canonicalPos[c.canonPos];
        wedgePos.push_back({p.x - tileCenter.x, p.y - tileCenter.y, p.z - tileCenter.z});
        wedgeAttr.push_back(makeWedgeAttr(c));
        wedgeOrig.push_back({p.x,p.y,p.z,c.nx,c.ny,c.nz,c.u,c.v,c.light});
        wedgeLocal.push_back(lv[k]);
        wedgeMat.push_back(tr.material);
        }
      srcIndices.push_back(it->second);
      }
    }

  if(srcIndices.empty())
    return;

  const size_t nv = localCanon.size();
  std::vector<uint8_t> localLock(nv,0);
  for(size_t i=0;i<nv;++i) {
    if(hardLockedCanon.find(localCanon[i])!=hardLockedCanon.end())
      localLock[i] |= meshopt_SimplifyVertex_Lock;
    }

  std::vector<std::array<uint32_t,2>> openNbr(nv,{0xFFFFFFFFu,0xFFFFFFFFu});
  std::vector<uint8_t>                openDeg(nv,0);
  std::vector<std::array<uint32_t,2>> seamNbr(nv,{0xFFFFFFFFu,0xFFFFFFFFu});
  std::vector<uint8_t>                seamDeg(nv,0);
  auto recordNbr = [&](std::vector<std::array<uint32_t,2>>& nbr, std::vector<uint8_t>& deg,
                       uint32_t u, uint32_t v) {
    if(deg[u]<2)
      nbr[u][deg[u]] = v;
    if(deg[u]<3)
      ++deg[u];
    };

  for(const auto& [ek,inc] : edgeInc) {
    // Lock 3+ face non-manifold junctions unconditionally. For internal open/sheet borders
    // (e.g. subdivided alpha-test foliage cards), lock corners and junctions while allowing
    // strictly collinear mid-edge vertices (dot < -0.9999) to collapse back to x1 with 0 cm
    // silhouette change. Outer 256 m tile perimeters stay bit-exact via hardLockedCanon.
    if(inc.distinctFaces>=3) {
      localLock[ek.a] |= meshopt_SimplifyVertex_Lock;
      localLock[ek.b] |= meshopt_SimplifyVertex_Lock;
      }
    else if(!inc.isInterior()) {
      recordNbr(openNbr,openDeg,ek.a,ek.b);
      recordNbr(openNbr,openDeg,ek.b,ek.a);
      }
    const auto mit = edgeMat.find(ek);
    if(mit!=edgeMat.end() && mit->second==SeamMat) {
      recordNbr(seamNbr,seamDeg,ek.a,ek.b);
      recordNbr(seamNbr,seamDeg,ek.b,ek.a);
      }
    }

  auto isCollinear = [&](uint32_t v, uint32_t a, uint32_t b, double cosLimit) -> bool {
    const auto& pv = canonicalPos[localCanon[v]];
    const auto& pa = canonicalPos[localCanon[a]];
    const auto& pb = canonicalPos[localCanon[b]];
    const double ax = double(pa.x)-pv.x, ay = double(pa.y)-pv.y, az = double(pa.z)-pv.z;
    const double bx = double(pb.x)-pv.x, by = double(pb.y)-pv.y, bz = double(pb.z)-pv.z;
    const double la = std::sqrt(ax*ax + ay*ay + az*az);
    const double lb = std::sqrt(bx*bx + by*by + bz*bz);
    if(la<1e-6 || lb<1e-6)
      return false;
    const double dot = (ax*bx + ay*by + az*bz)/(la*lb);
    return dot < cosLimit;
    };

  for(uint32_t v=0;v<nv;++v) {
    if(openDeg[v]>0 && (openDeg[v]!=2 || seamDeg[v]>0 || !isCollinear(v,openNbr[v][0],openNbr[v][1],-0.9999)))
      localLock[v] |= meshopt_SimplifyVertex_Lock;
    if(seamDeg[v]>0 && (seamDeg[v]!=2 || openDeg[v]>0 || !isCollinear(v,seamNbr[v][0],seamNbr[v][1],-0.985)))
      localLock[v] |= meshopt_SimplifyVertex_Lock;
    }

  std::vector<unsigned char> wedgeLock(wedgePos.size(),0);
  for(size_t w=0;w<wedgePos.size();++w)
    wedgeLock[w] = localLock[wedgeLocal[w]];

  // Convert D6 absolute cm attribute weights (50 normal, 25 UV, 20 color) into normalized meshopt weights.
  const float invExtent = 1.f / std::max(tileExtentCm, 1.f);
  const float attrWeights[9] = {
    50.f*invExtent, 50.f*invExtent, 50.f*invExtent,
    25.f*invExtent, 25.f*invExtent,
    20.f*invExtent, 20.f*invExtent, 20.f*invExtent, 20.f*invExtent
    };

  std::vector<unsigned int> dstIndices(srcIndices.size());
  const unsigned int options = meshopt_SimplifyErrorAbsolute | meshopt_SimplifyPreserveFolds;
  float resultErr = 0.f;
  size_t simplifiedCount = srcIndices.size();
  if(errorLimitCm>0.f && srcIndices.size()>3) {
    simplifiedCount = meshopt_simplifyWithAttributes(
      dstIndices.data(),
      srcIndices.data(),srcIndices.size(),
      wedgePos.front().data(),wedgePos.size(),sizeof(std::array<float,3>),
      wedgeAttr.front().data,sizeof(WedgeAttr),attrWeights,9,
      wedgeLock.data(),
      /*target_index_count=*/3,
      errorLimitCm,
      options,
      &resultErr);
    dstIndices.resize(simplifiedCount);
    } else {
    dstIndices = srcIndices;
    }

  // Defensive check: if any triangle mixed materials across a weird corner, fall back to srcIndices.
  bool matOk = (simplifiedCount>0);
  for(size_t i=0;i<dstIndices.size() && matOk;i+=3) {
    const uint32_t m0 = wedgeMat[dstIndices[i+0]];
    const uint32_t m1 = wedgeMat[dstIndices[i+1]];
    const uint32_t m2 = wedgeMat[dstIndices[i+2]];
    if(m0!=m1 || m1!=m2)
      matOk = false;
    }
  const auto& chosen = matOk ? dstIndices : srcIndices;
  if(matOk && std::isfinite(resultErr))
    outMaxErrCm = std::max(outMaxErrCm, resultErr);

  std::vector<uint32_t> remap(wedgeOrig.size(),wcb::None);
  for(size_t i=0;i<chosen.size();i+=3) {
    const uint32_t w0 = chosen[i+0], w1 = chosen[i+1], w2 = chosen[i+2];
    const uint32_t c0 = localCanon[wedgeLocal[w0]];
    const uint32_t c1 = localCanon[wedgeLocal[w1]];
    const uint32_t c2 = localCanon[wedgeLocal[w2]];
    if(c0==c1 || c1==c2 || c2==c0)
      continue;
    if(isDegenerateTri(canonicalPos[c0],canonicalPos[c1],canonicalPos[c2]))
      continue;
    uint32_t ov[3];
    const uint32_t ws[3] = {w0,w1,w2};
    for(unsigned k=0;k<3;++k) {
      if(remap[ws[k]]==wcb::None) {
        remap[ws[k]] = uint32_t(outVertices.size());
        outVertices.push_back(wedgeOrig[ws[k]]);
        }
      ov[k] = remap[ws[k]];
      }
    outTriangles.push_back({{ov[0],ov[1],ov[2]},wedgeMat[w0]});
    }
  }

TileOutput buildSingleTile(const TileInput& input,
                           const std::vector<asset::Vec3>& canonicalPos,
                           const std::vector<uint8_t>& outsideTileShared,
                           std::span<const uint8_t> lockedMaterials,
                           const FarTileBuildOptions& opts) {
  TileOutput out;
  out.coord = input.coord;
  out.cells = input.cells;
  if(input.triangles.empty())
    return out;

  float bmin[3] = { std::numeric_limits<float>::infinity(),
                    std::numeric_limits<float>::infinity(),
                    std::numeric_limits<float>::infinity() };
  float bmax[3] = { -std::numeric_limits<float>::infinity(),
                    -std::numeric_limits<float>::infinity(),
                    -std::numeric_limits<float>::infinity() };

  std::vector<size_t> opaqueTris, lockedTris;
  opaqueTris.reserve(input.triangles.size());
  std::unordered_set<uint32_t> opaqueVerts, lockedVerts;
  for(size_t i=0;i<input.triangles.size();++i) {
    const auto& tr = input.triangles[i];
    const bool locked = tr.material<lockedMaterials.size() && lockedMaterials[tr.material]!=0;
    if(locked)
      lockedTris.push_back(i);
    else
      opaqueTris.push_back(i);
    for(unsigned k=0;k<3;++k) {
      const uint32_t cp = tr.c[k].canonPos;
      const auto& p = canonicalPos[cp];
      bmin[0] = std::min(bmin[0],p.x); bmin[1] = std::min(bmin[1],p.y); bmin[2] = std::min(bmin[2],p.z);
      bmax[0] = std::max(bmax[0],p.x); bmax[1] = std::max(bmax[1],p.y); bmax[2] = std::max(bmax[2],p.z);
      if(locked)
        lockedVerts.insert(cp);
      else
        opaqueVerts.insert(cp);
      }
    }

  for(int k=0;k<3;++k) {
    out.min[k] = bmin[k];
    out.max[k] = bmax[k];
    }
  const asset::Vec3 center = {0.5f*(bmin[0]+bmax[0]), 0.5f*(bmin[1]+bmax[1]), 0.5f*(bmin[2]+bmax[2])};
  const float extent = std::max({bmax[0]-bmin[0], bmax[1]-bmin[1], bmax[2]-bmin[2], 1.f});

  // Lock every vertex shared with another tile (outer 256 m perimeter + cross-tile contacts)
  // AND every vertex shared between opaque terrain and locked (water / alpha-test) geometry.
  std::unordered_set<uint32_t> hardLock;
  for(uint32_t cp : opaqueVerts) {
    if(outsideTileShared[cp]!=0 || lockedVerts.find(cp)!=lockedVerts.end())
      hardLock.insert(cp);
    }
  for(uint32_t cp : lockedVerts) {
    if(outsideTileShared[cp]!=0 || opaqueVerts.find(cp)!=opaqueVerts.end())
      hardLock.insert(cp);
    }

  simplifyDomain(opaqueTris,input.triangles,canonicalPos,hardLock,center,extent,
                 opts.targetErrorCm,out.vertices,out.triangles,out.maxErrorCm);
  simplifyDomain(lockedTris,input.triangles,canonicalPos,hardLock,center,extent,
                 opts.lockedErrorCm,out.vertices,out.triangles,out.maxErrorCm);
  return out;
  }

FarTileBuildResult buildFromInputs(std::vector<TileInput>& tileInputs,
                                   const std::vector<asset::Vec3>& canonicalPos,
                                   const std::vector<uint8_t>& outsideTileShared,
                                   std::span<const asset::Material> materials,
                                   std::span<const uint8_t> lockedMaterials,
                                   uint32_t totalCells,
                                   const FarTileBuildOptions& opts,
                                   Clock::time_point started) {
  FarTileBuildResult result;
  result.inputVertices = canonicalPos.size();
  for(const auto& ti : tileInputs)
    result.inputTriangles += ti.triangles.size();

  std::vector<TileOutput> outputs(tileInputs.size());
  const unsigned hw = std::max(1u, std::thread::hardware_concurrency());
  const size_t threadCount = std::min<size_t>(hw, std::max<size_t>(1, tileInputs.size()));

  if(threadCount<=1 || tileInputs.size()<=1) {
    for(size_t i=0;i<tileInputs.size();++i)
      outputs[i] = buildSingleTile(tileInputs[i],canonicalPos,outsideTileShared,lockedMaterials,opts);
    } else {
    std::atomic<size_t> next{0};
    std::vector<std::thread> pool;
    pool.reserve(threadCount);
    for(size_t t=0;t<threadCount;++t) {
      pool.emplace_back([&]() {
        for(;;) {
          const size_t i = next.fetch_add(1, std::memory_order_relaxed);
          if(i>=tileInputs.size())
            break;
          outputs[i] = buildSingleTile(tileInputs[i],canonicalPos,outsideTileShared,lockedMaterials,opts);
          }
        });
      }
    for(auto& th : pool)
      th.join();
    }

  auto& data = result.data;
  data.header.cells         = totalCells;
  data.header.tileCells     = opts.tileCells;
  data.header.flags         = wft::OuterBorderLocked;
  data.header.targetErrorCm = opts.targetErrorCm;

  // Compact global materials to only those actually referenced by output triangles.
  std::vector<uint32_t> matRemap(materials.size(),wcb::None);
  for(auto& out : outputs) {
    if(out.triangles.empty())
      continue;
    wft::Tile rec;
    rec.tileX         = out.coord.x;
    rec.tileZ         = out.coord.z;
    for(int k=0;k<3;++k) {
      rec.min[k] = out.min[k];
      rec.max[k] = out.max[k];
      }
    rec.cellFirst     = wcb::count32(data.tileCells.size(),"tile cells");
    rec.cellCount     = wcb::count32(out.cells.size(),"tile cell count");
    data.tileCells.insert(data.tileCells.end(),out.cells.begin(),out.cells.end());

    rec.vertexFirst   = wcb::count32(data.vertices.size(),"vertices");
    rec.vertexCount   = wcb::count32(out.vertices.size(),"tile vertices");
    data.vertices.insert(data.vertices.end(),out.vertices.begin(),out.vertices.end());

    rec.triangleFirst = wcb::count32(data.triangles.size(),"triangles");
    rec.triangleCount = wcb::count32(out.triangles.size(),"tile triangles");
    for(auto tr : out.triangles) {
      uint32_t m = matRemap[tr.material];
      if(m==wcb::None) {
        m = uint32_t(data.materials.size());
        matRemap[tr.material] = m;
        data.materials.emplace_back(tr.material, materials[tr.material]);
        }
      tr.material = m;
      data.triangles.push_back(tr);
      }
    rec.maxErrorCm = out.maxErrorCm;
    data.tiles.push_back(rec);
    result.maxErrorCm = std::max(result.maxErrorCm, out.maxErrorCm);
    }

  data.header.maxErrorCm = result.maxErrorCm;
  result.outputTriangles = data.triangles.size();
  result.outputVertices  = data.vertices.size();
  result.ms = std::chrono::duration<double,std::milli>(Clock::now()-started).count();
  return result;
  }

// Computes which canonical positions appear in more than one tile (outer tile boundary + cross-tile contacts).
std::vector<uint8_t> computeOutsideTileShared(size_t canonCount, const std::vector<TileInput>& tileInputs) {
  std::vector<uint32_t> owner(canonCount, wcb::None);
  std::vector<uint8_t>  shared(canonCount, 0);
  for(size_t ti=0;ti<tileInputs.size();++ti) {
    const uint32_t tid = uint32_t(ti);
    for(const auto& tr : tileInputs[ti].triangles) {
      for(unsigned k=0;k<3;++k) {
        const uint32_t cp = tr.c[k].canonPos;
        if(owner[cp]==wcb::None)
          owner[cp] = tid;
        else if(owner[cp]!=tid)
          shared[cp] = 1;
        }
      }
    }
  return shared;
  }

}

FarTileBuildResult buildFarTileBundle(const asset::WorldMesh& postClothMesh,
                                      const ChunkTable& table,
                                      std::span<const uint8_t> lockedMaterials,
                                      const FarTileBuildOptions& opts) {
  const auto started = Clock::now();
  if(opts.tileCells==0 || opts.tileCells>64)
    fail("tileCells must be in 1..64");
  const size_t triCount = postClothMesh.polygons.material_indices.size();
  if(table.triangleChunks.size()!=triCount)
    fail("ChunkTable::triangleChunks count does not match mesh triangles");
  if(postClothMesh.polygons.vertex_indices.size()!=triCount*3 ||
     postClothMesh.polygons.feature_indices.size()!=triCount*3)
    fail("mesh polygon index arrays do not match triangle count");

  std::unordered_map<PosKey,uint32_t,PosKeyHash> posMap;
  posMap.reserve(postClothMesh.vertices.size());
  std::vector<asset::Vec3> canonicalPos;
  canonicalPos.reserve(postClothMesh.vertices.size());
  std::vector<uint32_t> vertToCanon(postClothMesh.vertices.size(),0);
  for(size_t i=0;i<postClothMesh.vertices.size();++i) {
    const auto& v = postClothMesh.vertices[i];
    auto [it,ins] = posMap.emplace(posKey(v.x,v.y,v.z),uint32_t(canonicalPos.size()));
    if(ins)
      canonicalPos.push_back(v);
    vertToCanon[i] = it->second;
    }

  const int32_t stride = int32_t(opts.tileCells);
  std::map<TileCoord,size_t> coordToIdx;
  std::vector<TileInput> tileInputs;
  std::vector<size_t> cellToTile(table.entries.size(),size_t(-1));

  for(size_t c=0;c<table.entries.size();++c) {
    const auto id = table.entries[c].id;
    const TileCoord tc{floorDiv(id.x,stride), floorDiv(id.z,stride)};
    auto [it,ins] = coordToIdx.emplace(tc,tileInputs.size());
    if(ins) {
      TileInput ti;
      ti.coord = tc;
      tileInputs.push_back(std::move(ti));
      }
    cellToTile[c] = it->second;
    }

  std::vector<uint8_t> cellHasTris(table.entries.size(),0);
  for(size_t t=0;t<triCount;++t) {
    const uint32_t cell = table.triangleChunks[t];
    if(cell>=table.entries.size())
      fail("triangle cell index out of range");
    cellHasTris[cell] = 1;
    auto& ti = tileInputs[cellToTile[cell]];
    RawTriangle rt;
    rt.material = postClothMesh.polygons.material_indices[t];
    for(unsigned k=0;k<3;++k) {
      const uint32_t vi = postClothMesh.polygons.vertex_indices[t*3+k];
      const uint32_t fi = postClothMesh.polygons.feature_indices[t*3+k];
      const auto& f = postClothMesh.features[fi];
      rt.c[k] = {vertToCanon[vi], f.normal.x, f.normal.y, f.normal.z, f.texture.x, f.texture.y, f.light};
      }
    ti.triangles.push_back(rt);
    }

  for(size_t c=0;c<table.entries.size();++c) {
    if(cellHasTris[c]!=0)
      tileInputs[cellToTile[c]].cells.push_back(uint32_t(c));
    }

  // Drop empty tiles and sort deterministically by (tileX, tileZ).
  std::erase_if(tileInputs,[](const TileInput& t) { return t.triangles.empty(); });
  std::sort(tileInputs.begin(),tileInputs.end(),[](const TileInput& a, const TileInput& b) {
    return a.coord < b.coord;
    });

  const auto outsideTileShared = computeOutsideTileShared(canonicalPos.size(),tileInputs);
  return buildFromInputs(tileInputs,canonicalPos,outsideTileShared,postClothMesh.materials,
                         lockedMaterials,wcb::count32(table.entries.size(),"cells"),opts,started);
  }

CookedFarTilesStats cookFarTileBundle(const fs::path& dir,
                                      const fs::path& overrideDir,
                                      const fs::path& outDir,
                                      const FarTileBuildOptions& opts) {
  const auto started = Clock::now();
  if(opts.tileCells==0 || opts.tileCells>64)
    fail("tileCells must be in 1..64");

  const auto indexPath = cookedIndexPath(dir,overrideDir,outDir);
  const auto clothPath = cookedClothPath(dir,overrideDir,outDir);
  const auto ftPath    = cookedFarTilesPath(dir,overrideDir,outDir);

  const auto indexBytes = gothicglb::readFile(indexPath);
  const auto cooked     = readCookedWorld(dir,overrideDir,outDir);
  const auto cloth      = ClothBundle::read(clothPath);

  // Build global material table matching CookedIndex (manifest materials + appended materials).
  std::vector<asset::Material> materials = cooked.manifest.materials;
  const size_t appendedCount = cooked.index.appendedMaterials();
  materials.reserve(materials.size()+appendedCount);
  for(size_t i=0;i<appendedCount;++i)
    materials.push_back(cooked.index.appended(i));

  const auto lockedMaterials = clusterLodLockedMaterials(dir,materials);

  // Stream per-cell from .wcb + cloth exclusions directly into tile buckets (no full-world WorldMesh needed!).
  std::unordered_map<PosKey,uint32_t,PosKeyHash> posMap;
  std::vector<asset::Vec3> canonicalPos;

  const int32_t stride = int32_t(opts.tileCells);
  std::map<TileCoord,size_t> coordToIdx;
  std::vector<TileInput> tileInputs;

  for(size_t cell=0;cell<cooked.cells.size();++cell) {
    const auto& chunk = cooked.cells[cell];
    const auto tris = chunk.triangles();
    if(tris.empty())
      continue;
    const auto excl = cloth.exclusions(cell);
    if(excl.size()>=tris.size())
      continue;

    const auto id = cooked.manifest.cells[cell].id;
    const TileCoord tc{floorDiv(id.x,stride), floorDiv(id.z,stride)};
    auto [it,ins] = coordToIdx.emplace(tc,tileInputs.size());
    if(ins) {
      TileInput ti;
      ti.coord = tc;
      tileInputs.push_back(std::move(ti));
      }
    auto& tile = tileInputs[it->second];

    // Resolve local material indices -> global stitched material IDs using index exceptions.
    const auto chunkMats = chunk.materials();
    std::vector<uint32_t> localMatToGlobal(chunkMats.size(),0);
    const auto matExc = cooked.index.materialExceptions(cell);
    size_t excIdx = 0;
    for(size_t m=0;m<chunkMats.size();++m) {
      while(excIdx<matExc.size() && matExc[excIdx].local<m)
        ++excIdx;
      if(excIdx<matExc.size() && matExc[excIdx].local==m)
        localMatToGlobal[m] = matExc[excIdx].id;
      else
        localMatToGlobal[m] = chunkMats[m].source;
      if(localMatToGlobal[m]>=materials.size())
        fail("material index out of range in cell "+std::to_string(cell));
      }

    // Resolve chunk positions -> canonical world position IDs.
    const auto chunkPos = chunk.positions();
    std::vector<uint32_t> localPosToCanon(chunkPos.size(),0);
    for(size_t p=0;p<chunkPos.size();++p) {
      const auto& v = chunkPos[p];
      auto [pit,pins] = posMap.emplace(posKey(v.x,v.y,v.z),uint32_t(canonicalPos.size()));
      if(pins)
        canonicalPos.push_back({v.x,v.y,v.z});
      localPosToCanon[p] = pit->second;
      }

    const auto chunkFeats = chunk.features();
    size_t exPos = 0;
    bool addedAny = false;
    for(size_t t=0;t<tris.size();++t) {
      if(exPos<excl.size() && excl[exPos]==t) {
        ++exPos;
        continue;
        }
      const auto& tr = tris[t];
      RawTriangle rt;
      rt.material = localMatToGlobal[tr.material];
      for(unsigned k=0;k<3;++k) {
        const auto& f = chunkFeats[tr.feature[k]];
        rt.c[k] = {localPosToCanon[tr.vertex[k]], f.nx, f.ny, f.nz, f.u, f.v, f.light};
        }
      tile.triangles.push_back(rt);
      addedAny = true;
      }
    if(addedAny)
      tile.cells.push_back(uint32_t(cell));
    }

  std::erase_if(tileInputs,[](const TileInput& t) { return t.triangles.empty(); });
  std::sort(tileInputs.begin(),tileInputs.end(),[](const TileInput& a, const TileInput& b) {
    return a.coord < b.coord;
    });

  const auto outsideTileShared = computeOutsideTileShared(canonicalPos.size(),tileInputs);
  auto built = buildFromInputs(tileInputs,canonicalPos,outsideTileShared,materials,
                               lockedMaterials,wcb::count32(cooked.cells.size(),"cells"),opts,started);

  built.data.header.worldSize      = cooked.manifest.source.size;
  built.data.header.worldCrc32     = cooked.manifest.source.crc32;
  built.data.header.clothAlgorithm = WorldCloth::Algorithm;
  built.data.header.indexSha256    = sha256Bytes(indexBytes);
  built.data.header.rulesSha256    = WorldCloth::rulesSha256();

  const auto encoded = encodeFarTileBundle(built.data);
  CookedFarTilesStats stats;
  stats.written         = writeCookedFile(ftPath,encoded);
  stats.tileCount       = uint32_t(built.data.tiles.size());
  stats.cellCount       = uint32_t(built.data.tileCells.size());
  stats.bytes           = encoded.size();
  stats.inputTriangles  = built.inputTriangles;
  stats.outputTriangles = built.outputTriangles;
  stats.inputVertices   = built.inputVertices;
  stats.outputVertices  = built.outputVertices;
  stats.maxErrorCm      = built.maxErrorCm;
  stats.ms = std::chrono::duration<double,std::milli>(Clock::now()-started).count();
  return stats;
  }
