#include "worldcollisionbuild.h"

#include "gothicglb.h"
#include "graphics/mesh/clusterlod.h"
#include "physics/worldcloth.h"
#include "physics/worldclothbundle.h"
#include "physics/worldcollisionbundle.h"
#include "physics/worldcollisionmesh.h"
#include "physics/worldcollisionpages.h"
#include "worldchunkcook.h"
#include "worldchunkcookedsource.h"
#include "worldchunksruntime.h"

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
#include <tuple>
#include <type_traits>
#include <utility>

namespace fs = std::filesystem;

namespace {

using Clock = std::chrono::steady_clock;

[[noreturn]] void fail(const std::string& reason) {
  throw std::runtime_error("world collision build: "+reason);
  }

inline uint64_t splitmix64(uint64_t x) noexcept {
  x += 0x9e3779b97f4a7c15ull;
  x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
  x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
  return x ^ (x >> 31);
  }

struct HashU32 {
  size_t operator()(uint32_t v) const noexcept {
    return static_cast<size_t>(splitmix64(uint64_t(v)));
    }
  };

template<class Key, class Value, class Hash, bool TrackActive = false>
class FlatHashMap {
  public:
    struct Slot {
      Key      key {};
      Value    value {};
      uint32_t stamp = 0; // 0 = empty/never used; occupied iff stamp == gen
      };

    size_t size() const noexcept { return count; }

    void reserve(size_t n) {
      if(n <= maxLoad(slots.size()))
        return;
      size_t cap = std::max<size_t>(16u, slots.size());
      const size_t target = std::max(n, count);
      while(maxLoad(cap) < target) {
        if(cap > std::numeric_limits<size_t>::max() / 2u)
          fail("hash table capacity overflow");
        cap *= 2u;
        }
      rehash(cap);
      }

    void clear() noexcept {
      count = 0;
      if constexpr(TrackActive)
        active.clear();
      if(gen < std::numeric_limits<uint32_t>::max()) {
        ++gen;
        }
      else {
        for(auto& slot : slots)
          slot.stamp = 0u;
        gen = 1u;
        }
      }

    Value* find(const Key& key) noexcept {
      if(count == 0 || slots.empty())
        return nullptr;
      const size_t mask = slots.size() - 1u;
      size_t idx = static_cast<size_t>(uint64_t(Hash{}(key)) & uint64_t(mask));
      while(slots[idx].stamp == gen) {
        if(slots[idx].key == key)
          return &slots[idx].value;
        idx = (idx + 1u) & mask;
        }
      return nullptr;
      }

    const Value* find(const Key& key) const noexcept {
      if(count == 0 || slots.empty())
        return nullptr;
      const size_t mask = slots.size() - 1u;
      size_t idx = static_cast<size_t>(uint64_t(Hash{}(key)) & uint64_t(mask));
      while(slots[idx].stamp == gen) {
        if(slots[idx].key == key)
          return &slots[idx].value;
        idx = (idx + 1u) & mask;
        }
      return nullptr;
      }

    template<class... Args>
    std::pair<Value*, bool> tryEmplace(const Key& key, Args&&... args) {
      if(slots.empty())
        rehash(16u);
      else if(count + 1u > maxLoad(slots.size())) {
        if(slots.size() > std::numeric_limits<size_t>::max() / 2u)
          fail("hash table capacity overflow");
        rehash(slots.size() * 2u);
        }
      const size_t mask = slots.size() - 1u;
      size_t idx = static_cast<size_t>(uint64_t(Hash{}(key)) & uint64_t(mask));
      while(slots[idx].stamp == gen) {
        if(slots[idx].key == key)
          return {&slots[idx].value, false};
        idx = (idx + 1u) & mask;
        }
      slots[idx].stamp = gen;
      slots[idx].key = key;
      slots[idx].value = Value(std::forward<Args>(args)...);
      ++count;
      if constexpr(TrackActive)
        active.push_back(static_cast<uint32_t>(idx));
      return {&slots[idx].value, true};
      }

    const std::vector<uint32_t>& activeIndices() const noexcept
      requires TrackActive {
      return active;
      }

    const Slot& slotAt(uint32_t idx) const noexcept {
      return slots[idx];
      }

  private:
    struct EmptyActive {};
    using ActiveStorage = std::conditional_t<TrackActive, std::vector<uint32_t>, EmptyActive>;

    static constexpr size_t maxLoad(size_t cap) noexcept {
      return (cap / 10u) * 7u + ((cap % 10u) * 7u) / 10u;
      }

    void rehash(size_t newCap) {
      if constexpr(TrackActive) {
        if(newCap > std::numeric_limits<uint32_t>::max())
          fail("hash table active index overflow");
        }
      const uint32_t oldGen = gen;
      gen = 1u;
      std::vector<Slot> next(newCap);
      if constexpr(TrackActive) {
        active.clear();
        active.reserve(count);
        }
      const size_t mask = newCap - 1u;
      for(auto& slot : slots) {
        if(slot.stamp != oldGen)
          continue;
        size_t idx = static_cast<size_t>(uint64_t(Hash{}(slot.key)) & uint64_t(mask));
        while(next[idx].stamp == 1u)
          idx = (idx + 1u) & mask;
        next[idx].key = std::move(slot.key);
        next[idx].value = std::move(slot.value);
        next[idx].stamp = 1u;
        if constexpr(TrackActive)
          active.push_back(static_cast<uint32_t>(idx));
        }
      slots = std::move(next);
      }

    std::vector<Slot> slots;
    ActiveStorage     active {};
    size_t            count = 0;
    uint32_t          gen   = 1u;
  };

struct PosKey {
  uint32_t x = 0, y = 0, z = 0;
  bool operator==(const PosKey&) const = default;
  };

struct PosKeyHash {
  size_t operator()(const PosKey& k) const noexcept {
    uint64_t h = splitmix64((uint64_t(k.x) << 32) | uint64_t(k.y));
    h = splitmix64(h ^ uint64_t(k.z));
    return static_cast<size_t>(h);
    }
  };

uint32_t normBits(float v) {
  return std::bit_cast<uint32_t>(v==0.f ? 0.f : v);
  }

PosKey posKey(const asset::Vec3& v) {
  return {normBits(v.x),normBits(v.y),normBits(v.z)};
  }

struct EdgeKey {
  uint32_t a = 0, b = 0;
  bool operator==(const EdgeKey&) const = default;
  };

struct EdgeKeyHash {
  size_t operator()(const EdgeKey& e) const noexcept {
    return static_cast<size_t>(splitmix64((uint64_t(e.a) << 32) | uint64_t(e.b)));
    }
  };

struct PairKey {
  uint32_t pos = 0;
  uint32_t mat = 0;
  bool operator==(const PairKey&) const = default;
  };

struct PairKeyHash {
  size_t operator()(const PairKey& k) const noexcept {
    return static_cast<size_t>(splitmix64((uint64_t(k.pos) << 32) | uint64_t(k.mat)));
    }
  };

struct TileKey {
  int32_t x = 0, z = 0;
  bool operator==(const TileKey&) const = default;
  bool operator<(const TileKey& o) const noexcept {
    return x < o.x || (x == o.x && z < o.z);
    }
  };

struct TileKeyHash {
  size_t operator()(const TileKey& k) const noexcept {
    return static_cast<size_t>(
      splitmix64((uint64_t(static_cast<uint32_t>(k.x)) << 32) | uint64_t(static_cast<uint32_t>(k.z))));
    }
  };

struct PhysicsMatKey {
  asset::MaterialGroup group = asset::MaterialGroup::UNDEFINED;
  std::string          sector; // empty unless material name contains ':' (PackedMesh::packPhysics)
  bool operator<(const PhysicsMatKey& o) const {
    return std::tie(group,sector) < std::tie(o.group,o.sector);
    }
  };

struct DomainInput {
  std::vector<std::array<uint32_t,3>> tris; // canonical position IDs
  std::vector<uint32_t>               mats; // output physics material index per triangle
  };

int32_t floorDiv(int32_t v, int32_t d) {
  return v>=0 ? v/d : (v - d + 1)/d;
  }

// Simplifies a single local tile (extent <= 128 m so meshoptimizer's float32 quadrics keep
// sub-centimeter precision even on multi-kilometer worlds). Canonical vertex IDs listed in
// fixedCanonLock stay frozen so adjacent tiles remain watertight with zero cracks.
DomainInput simplifyTile(const std::vector<size_t>& triIds,
                         const DomainInput& src,
                         const std::vector<asset::Vec3>& canonicalPos,
                         const std::vector<uint8_t>& fixedCanonLock,
                         float errLimitCm,
                         bool lockOpenBorders,
                         float& outErrCm) {
  DomainInput dst;
  outErrCm = 0.f;
  if(triIds.empty())
    return dst;

  // Compact canonical vertices referenced by this tile to [0..localCanon.size()-1].
  FlatHashMap<uint32_t,uint32_t,HashU32> canonToLocal;
  canonToLocal.reserve(triIds.size()*2u);
  std::vector<uint32_t> localCanon;
  localCanon.reserve(triIds.size()*2u);
  auto toLocal = [&](uint32_t c) -> uint32_t {
    auto [valPtr,inserted] = canonToLocal.tryEmplace(c,uint32_t(localCanon.size()));
    if(inserted)
      localCanon.push_back(c);
    return *valPtr;
    };

  // Build (localVert, physicsMat) wedge vertices so meshoptimizer classifies
  // material/sector/water boundaries as Kind_Seam and collapses collinear edges
  // along seams in lockstep without T-junctions or cross-material mixing.
  FlatHashMap<PairKey,uint32_t,PairKeyHash> wedgeMap;
  wedgeMap.reserve(triIds.size()*2u);
  std::vector<std::array<float,3>> wedgePos;
  std::vector<uint32_t>            wedgeLocal;
  std::vector<uint32_t>            wedgeMat;
  std::vector<uint32_t>            srcIndices;
  srcIndices.reserve(triIds.size()*3u);

  struct EdgeRec {
    ClusterLod::EdgeIncidence inc {};
    uint32_t mat = 0;
    };
  FlatHashMap<EdgeKey,EdgeRec,EdgeKeyHash,true> edgeMap;
  edgeMap.reserve(triIds.size()*2u);
  constexpr uint32_t SeamMat = 0xFFFFFFFFu;

  for(const size_t ti:triIds) {
    const auto& tc = src.tris[ti];
    const uint32_t mat = src.mats[ti];
    const uint32_t lv[3] = {toLocal(tc[0]),toLocal(tc[1]),toLocal(tc[2])};
    const auto f = ClusterLod::canonicalFace(lv[0],lv[1],lv[2]);
    for(unsigned c=0;c<3;++c) {
      const uint32_t a = lv[c], b = lv[(c+1)%3];
      const EdgeKey ek{std::min(a,b),std::max(a,b)};
      auto [rec,inserted] = edgeMap.tryEmplace(ek,EdgeRec{{},mat});
      rec->inc.add(a,b,f);
      if(!inserted && rec->mat!=mat)
        rec->mat = SeamMat;
      }
    for(unsigned c=0;c<3;++c) {
      const PairKey pk{lv[c],mat};
      auto [valPtr,inserted] = wedgeMap.tryEmplace(pk,uint32_t(wedgePos.size()));
      if(inserted) {
        const auto& p = canonicalPos[tc[c]];
        wedgePos.push_back({p.x,p.y,p.z});
        wedgeLocal.push_back(lv[c]);
        wedgeMat.push_back(mat);
        }
      srcIndices.push_back(*valPtr);
      }
    }

  const size_t nv = localCanon.size();
  std::vector<uint8_t> localLock(nv,0);
  if(!fixedCanonLock.empty()) {
    for(size_t i=0;i<nv;++i)
      localLock[i] = fixedCanonLock[localCanon[i]];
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

  for(const uint32_t slotIdx:edgeMap.activeIndices()) {
    const auto& slot = edgeMap.slotAt(slotIdx);
    const EdgeKey& ek = slot.key;
    const EdgeRec& rec = slot.value;
    if(rec.inc.distinctFaces>=3) {
      localLock[ek.a] |= meshopt_SimplifyVertex_Lock;
      localLock[ek.b] |= meshopt_SimplifyVertex_Lock;
      }
    else if(!rec.inc.isInterior()) {
      recordNbr(openNbr,openDeg,ek.a,ek.b);
      recordNbr(openNbr,openDeg,ek.b,ek.a);
      }
    if(rec.mat==SeamMat) {
      recordNbr(seamNbr,seamDeg,ek.a,ek.b);
      recordNbr(seamNbr,seamDeg,ek.b,ek.a);
      }
    }

  auto isCollinear = [&](uint32_t v, uint32_t a, uint32_t b) -> bool {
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
    return dot < -0.9999; // straight line within ~0.8 deg
    };

  for(uint32_t v=0;v<nv;++v) {
    if(openDeg[v]>0 && (openDeg[v]!=2 || seamDeg[v]>0 || !isCollinear(v,openNbr[v][0],openNbr[v][1])))
      localLock[v] |= meshopt_SimplifyVertex_Lock;
    if(seamDeg[v]>0 && (seamDeg[v]!=2 || openDeg[v]>0 || !isCollinear(v,seamNbr[v][0],seamNbr[v][1])))
      localLock[v] |= meshopt_SimplifyVertex_Lock;
    }

  std::vector<unsigned char> wedgeLock(wedgePos.size(),0);
  for(size_t w=0;w<wedgePos.size();++w)
    wedgeLock[w] = localLock[wedgeLocal[w]];

  std::vector<unsigned int> dstIndices(srcIndices.size());
  unsigned int options = meshopt_SimplifyErrorAbsolute | meshopt_SimplifyPreserveFolds;
  if(lockOpenBorders)
    options |= meshopt_SimplifyLockBorder;
  float resultErr = 0.f;
  const size_t simplifiedCount = meshopt_simplifyWithAttributes(
    dstIndices.data(),
    srcIndices.data(),srcIndices.size(),
    wedgePos.front().data(),wedgePos.size(),sizeof(std::array<float,3>),
    nullptr,0,nullptr,0,
    wedgeLock.data(),
    /*target_index_count=*/3,
    std::max(0.f,errLimitCm),
    options,
    &resultErr);
  dstIndices.resize(simplifiedCount);
  if(std::isfinite(resultErr))
    outErrCm = resultErr;

  auto isDegenerateTri = [&](uint32_t c0, uint32_t c1, uint32_t c2) -> bool {
    const auto& p0 = canonicalPos[c0];
    const auto& p1 = canonicalPos[c1];
    const auto& p2 = canonicalPos[c2];
    const double e1x = double(p1.x)-p0.x, e1y = double(p1.y)-p0.y, e1z = double(p1.z)-p0.z;
    const double e2x = double(p2.x)-p0.x, e2y = double(p2.y)-p0.y, e2z = double(p2.z)-p0.z;
    const double e3x = double(p2.x)-p1.x, e3y = double(p2.y)-p1.y, e3z = double(p2.z)-p1.z;
    const double cx = e1y*e2z - e1z*e2y;
    const double cy = e1z*e2x - e1x*e2z;
    const double cz = e1x*e2y - e1y*e2x;
    const double crossSq = cx*cx + cy*cy + cz*cz;
    const double maxEdgeSq = std::max({e1x*e1x+e1y*e1y+e1z*e1z, e2x*e2x+e2y*e2y+e2z*e2z, e3x*e3x+e3y*e3y+e3z*e3z});
    // Reject zero-area or sub-0.1 mm altitude slivers that collapse under Jolt's 23-bit mesh quantization.
    return !(crossSq > 1e-2) || !(crossSq > 1e-4 * maxEdgeSq);
    };

  dst.tris.reserve(dstIndices.size()/3);
  dst.mats.reserve(dstIndices.size()/3);
  for(size_t i=0;i+2<dstIndices.size();i+=3) {
    const uint32_t w0 = dstIndices[i+0];
    const uint32_t w1 = dstIndices[i+1];
    const uint32_t w2 = dstIndices[i+2];
    const uint32_t c0 = localCanon[wedgeLocal[w0]];
    const uint32_t c1 = localCanon[wedgeLocal[w1]];
    const uint32_t c2 = localCanon[wedgeLocal[w2]];
    if(c0==c1 || c1==c2 || c2==c0 || isDegenerateTri(c0,c1,c2))
      continue;
    dst.tris.push_back({c0,c1,c2});
    dst.mats.push_back(wedgeMat[w0]);
    }
  return dst;
  }

DomainInput simplifyTiledPass(const DomainInput& dom,
                              const std::vector<asset::Vec3>& canonicalPos,
                              const std::vector<uint8_t>& globalPosLock,
                              int32_t tileCells, int32_t shiftX, int32_t shiftZ,
                              float errLimitCm, bool lockOpenBorders,
                              float& passMaxErrCm) {
  passMaxErrCm = 0.f;
  if(dom.tris.empty())
    return {};

  // Partition triangles into disjoint spatial tiles by centroid cell.
  FlatHashMap<TileKey,uint32_t,TileKeyHash,true> tileMap;
  std::vector<std::vector<size_t>> rawTiles;
  for(size_t t=0;t<dom.tris.size();++t) {
    const auto& p0 = canonicalPos[dom.tris[t][0]];
    const auto& p1 = canonicalPos[dom.tris[t][1]];
    const auto& p2 = canonicalPos[dom.tris[t][2]];
    const float cxF = (p0.x+p1.x+p2.x)*(1.f/3.f);
    const float czF = (p0.z+p1.z+p2.z)*(1.f/3.f);
    const int32_t cx = int32_t(std::floor(cxF/float(ChunkId::Size)));
    const int32_t cz = int32_t(std::floor(czF/float(ChunkId::Size)));
    const TileKey key{floorDiv(cx+shiftX,tileCells),floorDiv(cz+shiftZ,tileCells)};
    auto [idxPtr,inserted] = tileMap.tryEmplace(key,uint32_t(rawTiles.size()));
    if(inserted)
      rawTiles.emplace_back();
    rawTiles[*idxPtr].push_back(t);
    }

  struct OrderedTile {
    TileKey  key;
    uint32_t rawIdx = 0;
    };
  std::vector<OrderedTile> ordered;
  ordered.reserve(tileMap.size());
  for(const uint32_t slotIdx:tileMap.activeIndices()) {
    const auto& s = tileMap.slotAt(slotIdx);
    ordered.push_back({s.key,s.value});
    }
  std::sort(ordered.begin(),ordered.end(),[](const OrderedTile& a, const OrderedTile& b) {
    return a.key < b.key;
    });

  std::vector<std::vector<size_t>> tiles;
  tiles.reserve(ordered.size());
  for(const auto& o:ordered)
    tiles.push_back(std::move(rawTiles[o.rawIdx]));

  // Lock every canonical vertex referenced by >= 2 tiles so tile boundaries stay watertight.
  constexpr uint32_t NoTile    = 0xFFFFFFFFu;
  constexpr uint32_t MultiTile = 0xFFFFFFFEu;
  std::vector<uint32_t> owner(canonicalPos.size(),NoTile);
  for(uint32_t ti=0;ti<tiles.size();++ti) {
    for(const size_t t:tiles[ti]) {
      for(unsigned c=0;c<3;++c) {
        const uint32_t cp = dom.tris[t][c];
        if(owner[cp]==NoTile)
          owner[cp] = ti;
        else if(owner[cp]!=ti)
          owner[cp] = MultiTile;
        }
      }
    }

  std::vector<uint8_t> passLock(canonicalPos.size(),0);
  for(size_t i=0;i<canonicalPos.size();++i) {
    uint8_t fl = globalPosLock.empty() ? 0 : globalPosLock[i];
    if(owner[i]==MultiTile)
      fl |= meshopt_SimplifyVertex_Lock;
    passLock[i] = fl;
    }

  std::vector<DomainInput> tileOut(tiles.size());
  std::vector<float>       tileErr(tiles.size(),0.f);

  const unsigned hw = std::max(1u,std::thread::hardware_concurrency());
  const unsigned numThreads = std::min<unsigned>(std::min(hw,8u),unsigned(std::max<size_t>(1,tiles.size())));
  if(numThreads<=1 || tiles.size()<=2) {
    for(size_t ti=0;ti<tiles.size();++ti)
      tileOut[ti] = simplifyTile(tiles[ti],dom,canonicalPos,passLock,errLimitCm,lockOpenBorders,tileErr[ti]);
    }
  else {
    std::atomic<size_t> next{0};
    std::vector<std::thread> workers;
    workers.reserve(numThreads);
    for(unsigned w=0;w<numThreads;++w) {
      workers.emplace_back([&]() {
        for(;;) {
          const size_t ti = next.fetch_add(1,std::memory_order_relaxed);
          if(ti>=tiles.size())
            break;
          tileOut[ti] = simplifyTile(tiles[ti],dom,canonicalPos,passLock,errLimitCm,lockOpenBorders,tileErr[ti]);
          }
        });
      }
    for(auto& th:workers)
      th.join();
    }

  DomainInput merged;
  size_t totalTris = 0;
  for(size_t ti=0;ti<tiles.size();++ti) {
    totalTris += tileOut[ti].tris.size();
    passMaxErrCm = std::max(passMaxErrCm,tileErr[ti]);
    }
  merged.tris.reserve(totalTris);
  merged.mats.reserve(totalTris);
  for(size_t ti=0;ti<tiles.size();++ti) {
    merged.tris.insert(merged.tris.end(),tileOut[ti].tris.begin(),tileOut[ti].tris.end());
    merged.mats.insert(merged.mats.end(),tileOut[ti].mats.begin(),tileOut[ti].mats.end());
    }
  return merged;
  }

void simplifyDomain(const DomainInput& dom,
                    const std::vector<asset::Vec3>& canonicalPos,
                    const std::vector<uint8_t>& globalPosLock,
                    const CollisionBuildOptions& opts,
                    std::vector<asset::Vec3>& outVerts,
                    std::vector<uint32_t>& outIndices,
                    std::vector<uint32_t>& outMaterials,
                    float& maxErrorCm) {
  if(dom.tris.empty())
    return;

  // Measure spatial extent to choose single-tile (<= 128 m) vs multi-pass local tiles (64/128 m).
  asset::Vec3 mn = canonicalPos[dom.tris[0][0]];
  asset::Vec3 mx = mn;
  for(const auto& t:dom.tris) {
    for(unsigned c=0;c<3;++c) {
      const auto& p = canonicalPos[t[c]];
      mn.x = std::min(mn.x,p.x); mn.y = std::min(mn.y,p.y); mn.z = std::min(mn.z,p.z);
      mx.x = std::max(mx.x,p.x); mx.y = std::max(mx.y,p.y); mx.z = std::max(mx.z,p.z);
      }
    }
  const float extent = std::max({mx.x-mn.x,mx.y-mn.y,mx.z-mn.z});
  const float budget = std::max(0.f,opts.targetErrorCm);

  DomainInput cur;
  if(extent <= float(ChunkId::Size)*2.01f) {
    std::vector<size_t> all(dom.tris.size());
    for(size_t i=0;i<dom.tris.size();++i)
      all[i] = i;
    float err = 0.f;
    cur = simplifyTile(all,dom,canonicalPos,globalPosLock,budget,opts.lockOpenBorders,err);
    maxErrorCm = std::max(maxErrorCm,err);
    }
  else if(opts.lockChunkBorders) {
    float err0 = 0.f;
    cur = simplifyTiledPass(dom,canonicalPos,globalPosLock,1,0,0,budget,opts.lockOpenBorders,err0);
    maxErrorCm = std::max(maxErrorCm,err0);
    }
  else {
    // 3-pass local simplification:
    //   Pass 0: 1x1 (64 m) cells in parallel, budget 50% (collapses interior detail, locks cell seams)
    //   Pass 1: 2x2 (128 m) tiles shift (0,0), budget 25% (unlocks even chunk borders)
    //   Pass 2: 2x2 (128 m) tiles shift (1,1), budget 25% (unlocks odd chunk borders)
    // Cumulative error <= err0 + err1 + err2 <= 100% of targetErrorCm, float32 quadric extent <= 128 m.
    float err0 = 0.f, err1 = 0.f, err2 = 0.f;
    cur = simplifyTiledPass(dom,canonicalPos,globalPosLock,1,0,0,budget*0.50f,opts.lockOpenBorders,err0);
    cur = simplifyTiledPass(cur,canonicalPos,globalPosLock,2,0,0,budget*0.25f,opts.lockOpenBorders,err1);
    cur = simplifyTiledPass(cur,canonicalPos,globalPosLock,2,1,1,budget*0.25f,opts.lockOpenBorders,err2);
    maxErrorCm = std::max(maxErrorCm,err0+err1+err2);
    }

  constexpr uint32_t InvalidVert = std::numeric_limits<uint32_t>::max();
  std::vector<uint32_t> canonToOutVert(canonicalPos.size(),InvalidVert);
  const auto outVert = [&](uint32_t canonId) -> uint32_t {
    uint32_t& dst = canonToOutVert[canonId];
    if(dst==InvalidVert) {
      dst = uint32_t(outVerts.size());
      outVerts.push_back(canonicalPos[canonId]);
      }
    return dst;
    };

  outIndices.reserve(outIndices.size()+cur.tris.size()*3);
  outMaterials.reserve(outMaterials.size()+cur.mats.size());
  for(size_t i=0;i<cur.tris.size();++i) {
    outIndices.push_back(outVert(cur.tris[i][0]));
    outIndices.push_back(outVert(cur.tris[i][1]));
    outIndices.push_back(outVert(cur.tris[i][2]));
    outMaterials.push_back(cur.mats[i]);
    }
  }

}

CollisionBuildResult buildWorldCollisionMesh(const asset::WorldMesh& postClothMesh,
                                             const CollisionBuildOptions& opts,
                                             const ChunkTable* chunks) {
  const auto started = Clock::now();
  CollisionBuildResult out;
  const auto& p = postClothMesh.polygons;
  const size_t triCount = p.material_indices.size();
  if(p.vertex_indices.size()!=triCount*3)
    fail("polygon vertex_indices size disagrees with material_indices");
  out.inputTriangles = triCount;
  out.inputVertices  = postClothMesh.vertices.size();

  if(!opts.simplify) {
    // Exact post-cloth copy: keep vertices, vertex_indices, material_indices and materials verbatim
    // so PackedMesh PK_Physic produces bit-identical output (Д4 Half A: "сначала того же").
    out.mesh.name = postClothMesh.name;
    out.mesh.bbox = postClothMesh.bbox;
    out.mesh.vertices = postClothMesh.vertices;
    out.mesh.materials = postClothMesh.materials;
    out.mesh.polygons.vertex_indices = p.vertex_indices;
    out.mesh.polygons.material_indices = p.material_indices;
    out.outputTriangles = triCount;
    out.outputVertices  = out.mesh.vertices.size();
    out.maxErrorCm      = 0.f;
    out.ms = std::chrono::duration<double,std::milli>(Clock::now()-started).count();
    return out;
    }

  // Canonicalize vertex positions and map materials to PackedMesh::packPhysics keys.
  FlatHashMap<PosKey,uint32_t,PosKeyHash> posMap;
  posMap.reserve(postClothMesh.vertices.size());
  std::vector<asset::Vec3> canonicalPos;
  canonicalPos.reserve(postClothMesh.vertices.size());
  std::vector<uint32_t> vertToCanon(postClothMesh.vertices.size(),0);
  for(size_t i=0;i<postClothMesh.vertices.size();++i) {
    const auto& v = postClothMesh.vertices[i];
    auto [valPtr,inserted] = posMap.tryEmplace(posKey(v),uint32_t(canonicalPos.size()));
    if(inserted)
      canonicalPos.push_back(v);
    vertToCanon[i] = *valPtr;
    }

  std::map<PhysicsMatKey,uint32_t> physMatMap;
  std::vector<asset::Material> physMaterials;
  std::vector<int32_t> matToPhys(postClothMesh.materials.size(),-1);
  for(size_t m=0;m<postClothMesh.materials.size();++m) {
    const auto& src = postClothMesh.materials[m];
    if(src.disable_collision)
      continue;
    PhysicsMatKey key;
    key.group = src.group;
    if(src.name.find(':')!=std::string::npos)
      key.sector = src.name;
    auto [it,inserted] = physMatMap.emplace(key,uint32_t(physMaterials.size()));
    if(inserted) {
      asset::Material dst {};
      dst.name              = key.sector;
      dst.group             = key.group;
      dst.disable_collision = false;
      physMaterials.push_back(std::move(dst));
      }
    matToPhys[m] = int32_t(it->second);
    }

  // Optional chunk-border locks (when simplifying per-cell or protecting chunk seams explicitly).
  std::vector<uint8_t> globalPosLock;
  if(opts.lockChunkBorders && chunks!=nullptr && chunks->triangleChunks.size()==triCount) {
    constexpr uint32_t NoCell = 0xFFFFFFFFu;
    constexpr uint32_t MultiCell = 0xFFFFFFFEu;
    std::vector<uint32_t> owner(canonicalPos.size(),NoCell);
    for(size_t t=0;t<triCount;++t) {
      const uint32_t cell = chunks->triangleChunks[t];
      for(unsigned c=0;c<3;++c) {
        const uint32_t cp = vertToCanon[p.vertex_indices[t*3+c]];
        if(owner[cp]==NoCell)
          owner[cp] = cell;
        else if(owner[cp]!=cell)
          owner[cp] = MultiCell;
        }
      }
    globalPosLock.assign(canonicalPos.size(),0);
    for(size_t i=0;i<canonicalPos.size();++i)
      if(owner[i]==MultiCell)
        globalPosLock[i] = meshopt_SimplifyVertex_Lock;
    }

  DomainInput unifiedDom;
  unifiedDom.tris.reserve(triCount);
  unifiedDom.mats.reserve(triCount);
  for(size_t t=0;t<triCount;++t) {
    const uint32_t srcMat = p.material_indices[t];
    if(srcMat>=matToPhys.size())
      fail("triangle material index out of range");
    const int32_t pm = matToPhys[srcMat];
    if(pm<0)
      continue;
    const uint32_t c0 = vertToCanon[p.vertex_indices[t*3+0]];
    const uint32_t c1 = vertToCanon[p.vertex_indices[t*3+1]];
    const uint32_t c2 = vertToCanon[p.vertex_indices[t*3+2]];
    if(c0==c1 || c1==c2 || c2==c0)
      continue;
    unifiedDom.tris.push_back({c0,c1,c2});
    unifiedDom.mats.push_back(uint32_t(pm));
    }

  out.mesh.name      = postClothMesh.name;
  out.mesh.bbox      = postClothMesh.bbox;
  out.mesh.materials = std::move(physMaterials);

  float maxErr = 0.f;
  simplifyDomain(unifiedDom,canonicalPos,globalPosLock,opts,
                 out.mesh.vertices,
                 out.mesh.polygons.vertex_indices,out.mesh.polygons.material_indices,maxErr);

  out.outputTriangles = out.mesh.polygons.material_indices.size();
  out.outputVertices  = out.mesh.vertices.size();
  out.maxErrorCm      = maxErr;
  out.ms = std::chrono::duration<double,std::milli>(Clock::now()-started).count();
  return out;
  }

void writeCollisionGlb(const asset::WorldMesh& mesh, const fs::path& path) {
  using namespace gothicglb;
  const auto& p = mesh.polygons;
  const size_t n = p.material_indices.size();
  if(p.vertex_indices.size()!=n*3)
    fail("writeCollisionGlb: polygon vertex_indices size mismatch");

  std::vector<std::vector<uint32_t>> byMat(mesh.materials.size());
  for(size_t i=0;i<n;++i) {
    if(p.material_indices[i]>=mesh.materials.size())
      fail("writeCollisionGlb: material index out of range");
    byMat[p.material_indices[i]].push_back(uint32_t(i));
    }

  std::vector<float> positions;
  positions.reserve(mesh.vertices.size()*3);
  constexpr uint32_t InvalidVert = std::numeric_limits<uint32_t>::max();
  std::vector<uint32_t> vmap(mesh.vertices.size(),InvalidVert);

  auto mapV = [&](uint32_t v) -> uint32_t {
    const auto& pv = mesh.vertices.at(v);
    uint32_t& dst = vmap[v];
    if(dst==InvalidVert) {
      dst = uint32_t(positions.size()/3);
      positions.push_back(-pv.x);
      positions.push_back(pv.y);
      positions.push_back(pv.z);
      }
    return dst;
    };

  struct PrimRec {
    uint32_t matIdx = 0;
    std::vector<uint32_t> idx;
    };
  std::vector<PrimRec> prims;
  for(size_t mId=0;mId<byMat.size();++mId) {
    const auto& tris = byMat[mId];
    if(tris.empty())
      continue;
    PrimRec rec;
    rec.matIdx = uint32_t(mId);
    rec.idx.reserve(tris.size()*3);
    for(const auto t:tris) {
      rec.idx.push_back(mapV(p.vertex_indices[t*3+0]));
      rec.idx.push_back(mapV(p.vertex_indices[t*3+1]));
      rec.idx.push_back(mapV(p.vertex_indices[t*3+2]));
      }
    prims.push_back(std::move(rec));
    }

  GlbBuilder glb;
  std::string minMax;
  if(!positions.empty()) {
    float mn[3] = {positions[0],positions[1],positions[2]};
    float mx[3] = {positions[0],positions[1],positions[2]};
    for(size_t i=0;i<positions.size();i+=3)
      for(unsigned ax=0;ax<3;++ax) {
        mn[ax] = std::min(mn[ax],positions[i+ax]);
        mx[ax] = std::max(mx[ax],positions[i+ax]);
        }
    minMax = ",\"min\":["+jsonFloat(mn[0])+","+jsonFloat(mn[1])+","+jsonFloat(mn[2])+
             "],\"max\":["+jsonFloat(mx[0])+","+jsonFloat(mx[1])+","+jsonFloat(mx[2])+"]";
    }
  const size_t posAcc = positions.empty() ? 0 : glb.accessor(positions,5126,"VEC3",3,false,34962,minMax);

  std::string matsJson, primsJson;
  for(size_t i=0;i<prims.size();++i) {
    const auto& pr = prims[i];
    const auto& mat = mesh.materials[pr.matIdx];
    const size_t idxAcc = glb.accessor(pr.idx,5125,"SCALAR",1,false,34963);
    if(i!=0) {
      matsJson  += ",";
      primsJson += ",";
      }
    matsJson += "{\"name\":"+jsonString(mat.name)+",\"extras\":{\"gothic\":"+materialJson(mat,pr.matIdx)+"}}";
    primsJson += "{\"attributes\":{\"POSITION\":"+std::to_string(posAcc)+"},\"indices\":"+std::to_string(idxAcc)+
                 ",\"material\":"+std::to_string(i)+"}";
    }

  std::string json = "{\"asset\":{\"version\":\"2.0\",\"generator\":\"gothic-collision-d4\"}";
  if(!prims.empty()) {
    json += ",\"scene\":0,\"scenes\":[{\"nodes\":[0]}]"
            ",\"nodes\":[{\"mesh\":0,\"scale\":[0.01,0.01,0.01]}]"
            ",\"meshes\":[{\"primitives\":["+primsJson+"]}]"
            ",\"materials\":["+matsJson+"]";
    } else {
    json += ",\"scene\":0,\"scenes\":[{\"nodes\":[]}]";
    }
  if(!glb.bin.empty()) {
    json += ",\"buffers\":[{\"byteLength\":"+std::to_string(glb.bin.size())+"}]";
    json += ",\"bufferViews\":[";
    for(size_t i=0;i<glb.views.size();++i) {
      if(i!=0) json += ",";
      json += glb.views[i];
      }
    json += "],\"accessors\":[";
    for(size_t i=0;i<glb.accessors.size();++i) {
      if(i!=0) json += ",";
      json += glb.accessors[i];
      }
    json += "]";
    }
  json += "}";

  const auto bytes = glb.finish(json);
  if(!path.parent_path().empty())
    fs::create_directories(path.parent_path());
  writeFile(path,bytes.data(),bytes.size());
  }

asset::WorldMesh readCollisionGlb(const fs::path& path) {
  using namespace gothicglb;
  const auto parsed = parseGlb(path);
  const auto& d = *parsed.data;

  asset::WorldMesh out;
  FlatHashMap<PosKey,uint32_t,PosKeyHash> posMap;
  std::map<std::string,uint32_t> matMap;

  auto getMat = [&](const cgltf_material* m) -> uint32_t {
    if(m==nullptr)
      fail(path.string()+": primitive without material");
    const auto extras = parseExtras(d,m->extras);
    if(extras==nullptr || !extras->HasMember("gothic"))
      fail(path.string()+": material has no extras.gothic");
    auto rec = materialFromJson((*extras)["gothic"]);
    const std::string key = std::to_string(uint32_t(rec.group)) + "|" +
                            (rec.disable_collision ? "1" : "0") + "|" + rec.name;
    auto [it,inserted] = matMap.emplace(key,uint32_t(out.materials.size()));
    if(inserted)
      out.materials.push_back(std::move(rec));
    return it->second;
    };

  auto addPos = [&](const asset::Vec3& v) -> uint32_t {
    auto [valPtr,inserted] = posMap.tryEmplace(posKey(v),uint32_t(out.vertices.size()));
    if(inserted)
      out.vertices.push_back(v);
    return *valPtr;
    };

  constexpr float baseScale = 0.01f;
  const auto readNode = [&](const cgltf_node& node) {
    float m[16];
    cgltf_node_transform_world(&node,m);
    const bool raw = m[0]==baseScale && m[5]==baseScale && m[10]==baseScale && m[15]==1.f &&
                     m[1]==0 && m[2]==0 && m[3]==0 && m[4]==0 && m[6]==0 && m[7]==0 &&
                     m[8]==0 && m[9]==0 && m[11]==0 && m[12]==0 && m[13]==0 && m[14]==0;
    const auto& mesh = *node.mesh;
    for(size_t pi=0;pi<mesh.primitives_count;++pi) {
      const auto& p = mesh.primitives[pi];
      if(p.type!=cgltf_primitive_type_triangles)
        fail(path.string()+": only triangle primitives are supported");
      const auto* pos = findAttribute(p,cgltf_attribute_type_position);
      if(pos==nullptr)
        fail(path.string()+": POSITION attribute is required");
      const size_t count = p.indices!=nullptr ? p.indices->count : pos->count;
      if(count%3!=0)
        fail(path.string()+": triangle index count is not a multiple of 3");
      const uint32_t matIdx = getMat(p.material);
      for(size_t i=0;i<count;i+=3) {
        uint32_t tri[3];
        for(unsigned c=0;c<3;++c) {
          const size_t idx = p.indices!=nullptr ? cgltf_accessor_read_index(p.indices,i+c) : (i+c);
          float v[3] = {};
          if(!cgltf_accessor_read_float(pos,idx,v,3))
            fail(path.string()+": cannot read POSITION");
          asset::Vec3 wpos {};
          if(raw) {
            wpos = {-v[0],v[1],v[2]};
            } else {
            for(unsigned ax=0;ax<3;++ax) {
              const double w = double(m[ax])*v[0] + double(m[ax+4])*v[1] + double(m[ax+8])*v[2] + m[ax+12];
              wpos[ax] = float(w * (ax==0 ? -100.0 : 100.0));
              }
            }
          tri[c] = addPos(wpos);
          }
        out.polygons.vertex_indices.push_back(tri[0]);
        out.polygons.vertex_indices.push_back(tri[1]);
        out.polygons.vertex_indices.push_back(tri[2]);
        out.polygons.material_indices.push_back(matIdx);
        }
      }
    };

  if(d.scenes_count>0) {
    const auto& scene = d.scene!=nullptr ? *d.scene : d.scenes[0];
    std::vector<const cgltf_node*> pending(scene.nodes,scene.nodes+scene.nodes_count);
    while(!pending.empty()) {
      const auto* node = pending.back();
      pending.pop_back();
      if(node->mesh!=nullptr)
        readNode(*node);
      for(size_t i=0;i<node->children_count;++i)
        pending.push_back(node->children[i]);
      }
    }
  return out;
  }

RoleCollisionGlbResult readRoleCollisionMeshes(const fs::path& dir,
                                               const fs::path& overrideDir,
                                               const WorldCellManifest& manifest,
                                               const std::function<asset::WorldMesh(size_t cell)>& fallbackCell) {
  const auto started = Clock::now();
  RoleCollisionGlbResult out;
  std::vector<fs::path> cellGlbs(manifest.cells.size());
  size_t found = 0;
  std::error_code error;
  for(size_t i=0;i<manifest.cells.size();++i) {
    const auto* col = manifest.cells[i].collisionFile();
    if(col==nullptr)
      continue;
    const auto candidate = chunkGlbPath(dir,overrideDir,*col);
    if(fs::is_regular_file(candidate,error)) {
      cellGlbs[i] = candidate;
      ++found;
      }
    }
  if(found==0) {
    out.ms = std::chrono::duration<double,std::milli>(Clock::now()-started).count();
    return out;
    }

  asset::WorldMesh merged;
  FlatHashMap<PosKey,uint32_t,PosKeyHash> posMap;
  std::map<std::string,uint32_t> matMap;
  auto appendMesh = [&](const asset::WorldMesh& part) {
    std::vector<uint32_t> vRemap(part.vertices.size(),0);
    for(size_t i=0;i<part.vertices.size();++i) {
      auto [valPtr,inserted] = posMap.tryEmplace(posKey(part.vertices[i]),uint32_t(merged.vertices.size()));
      if(inserted)
        merged.vertices.push_back(part.vertices[i]);
      vRemap[i] = *valPtr;
      }
    std::vector<uint32_t> mRemap(part.materials.size(),0);
    for(size_t i=0;i<part.materials.size();++i) {
      const auto& mat = part.materials[i];
      const std::string key = std::to_string(uint32_t(mat.group)) + "|" +
                              (mat.disable_collision ? "1" : "0") + "|" + mat.name;
      auto [it,inserted] = matMap.emplace(key,uint32_t(merged.materials.size()));
      if(inserted)
        merged.materials.push_back(mat);
      mRemap[i] = it->second;
      }
    const size_t nt = part.polygons.material_indices.size();
    merged.polygons.vertex_indices.reserve(merged.polygons.vertex_indices.size()+nt*3);
    merged.polygons.material_indices.reserve(merged.polygons.material_indices.size()+nt);
    for(size_t t=0;t<nt;++t) {
      merged.polygons.vertex_indices.push_back(vRemap[part.polygons.vertex_indices[t*3+0]]);
      merged.polygons.vertex_indices.push_back(vRemap[part.polygons.vertex_indices[t*3+1]]);
      merged.polygons.vertex_indices.push_back(vRemap[part.polygons.vertex_indices[t*3+2]]);
      merged.polygons.material_indices.push_back(mRemap[part.polygons.material_indices[t]]);
      }
    };

  for(size_t i=0;i<manifest.cells.size();++i) {
    if(!cellGlbs[i].empty()) {
      appendMesh(readCollisionGlb(cellGlbs[i]));
      ++out.collisionCells;
      } else if(fallbackCell) {
      appendMesh(fallbackCell(i));
      ++out.fallbackCells;
      }
    }
  out.mesh = std::move(merged);
  out.ms = std::chrono::duration<double,std::milli>(Clock::now()-started).count();
  return out;
  }

CookedCollisionStats cookCollisionBundle(const fs::path& dir,
                                         const fs::path& overrideDir,
                                         const fs::path& outDir,
                                         const CollisionBuildOptions& opts) {
  const auto started = Clock::now();
  const auto indexPath = cookedIndexPath(dir,overrideDir,outDir);
  const auto clothPath = cookedClothPath(dir,overrideDir,outDir);
  const auto colPath   = cookedCollisionPath(dir,overrideDir,outDir);

  const auto indexBytes = gothicglb::readFile(indexPath);
  const auto cooked     = readCookedWorld(dir,overrideDir,outDir);
  const auto cloth      = ClothBundle::read(clothPath);
  CookedSet set;
  set.index = indexPath;
  set.indexSha256 = sha256Bytes(indexBytes);
  set.source = cooked.manifest.source;
  set.cells = cooked.cells.size();
  checkClothBundle(cloth,set);
  const auto postCloth  = assembleCollisionMesh(cooked,cloth);
  auto built            = buildWorldCollisionMesh(postCloth,opts);

  CollisionBundleData data;
  data.header.worldSize      = cooked.manifest.source.size;
  data.header.worldCrc32     = cooked.manifest.source.crc32;
  data.header.cells          = wcb::count32(cooked.cells.size(),"cells");
  data.header.flags          = opts.simplify ? wcol::Coarse : wcol::SameAsDraw;
  data.header.clothAlgorithm = WorldCloth::Algorithm;
  data.header.targetErrorCm  = opts.simplify ? opts.targetErrorCm : 0.f;
  data.header.maxErrorCm     = built.maxErrorCm;
  data.header.indexSha256    = set.indexSha256;
  data.header.rulesSha256    = WorldCloth::rulesSha256();
  data.mesh                  = std::move(built.mesh);

  const auto encoded = encodeCollisionBundle(data);
  CookedCollisionStats stats;
  stats.written         = writeCookedFile(colPath,encoded);
  stats.bytes           = encoded.size();
  stats.sourceSha256    = sha256Bytes(encoded);
  stats.pagesWritten    = CollisionPages::cook(set,data.mesh,stats.sourceSha256);
  stats.pagesBytes      = fs::file_size(indexPath.parent_path()/CollisionPages::FileName);
  stats.inputTriangles  = built.inputTriangles;
  stats.outputTriangles = built.outputTriangles;
  stats.inputVertices   = built.inputVertices;
  stats.outputVertices  = built.outputVertices;
  stats.maxErrorCm      = built.maxErrorCm;
  stats.ms = std::chrono::duration<double,std::milli>(Clock::now()-started).count();
  return stats;
  }
