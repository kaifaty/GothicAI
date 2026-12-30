#include "landscapeseamfield.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <unordered_map>

#include "graphics/material.h"
#include "graphics/mesh/submesh/packedmesh.h"
#include "graphics/sceneglobals.h"
#include "resources.h"

namespace {

struct EdgeEntry final {
  float                  ax = 0.f, ay = 0.f, az = 0.f;
  float                  bx = 0.f, by = 0.f, bz = 0.f;
  uint32_t               bucket = UINT32_MAX;
  uint16_t               matKey = 0u;
  LandscapeBlend::Class  cls    = LandscapeBlend::Class::None;
  bool                   matched = false;
  bool                   shared  = false;
  };

struct RawEdgeEntry final {
  float                  ax = 0.f, ay = 0.f, az = 0.f;
  float                  bx = 0.f, by = 0.f, bz = 0.f;
  uint32_t               subIdx = UINT32_MAX;
  uint32_t               texId  = 0u;
  LandscapeBlend::Class  cls    = LandscapeBlend::Class::None;
  bool                   matched = false;
  bool                   shared  = false;
  };

struct LocalQuantPt final {
  int32_t x = 0, y = 0, z = 0;
  bool operator==(const LocalQuantPt&) const = default;
  bool operator<(const LocalQuantPt& o) const {
    if(x!=o.x) return x<o.x;
    if(y!=o.y) return y<o.y;
    return z<o.z;
    }
  };

struct LocalEdgeKey final {
  LocalQuantPt a, b;
  bool operator==(const LocalEdgeKey&) const = default;
  };

struct LocalEdgeKeyHash final {
  size_t operator()(const LocalEdgeKey& k) const noexcept {
    auto mix = [](uint64_t h, int32_t v) {
      h ^= uint64_t(uint32_t(v)) + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2);
      return h;
      };
    uint64_t h = 0;
    h = mix(h, k.a.x); h = mix(h, k.a.y); h = mix(h, k.a.z);
    h = mix(h, k.b.x); h = mix(h, k.b.y); h = mix(h, k.b.z);
    return size_t(h);
    }
  };

// Quantize vertex coordinates to a 2 cm grid so shared seam vertices match across submeshes/chunks.
LocalQuantPt quantizeLocal(const float p[3]) {
  return {
    int32_t(std::lround(p[0] * 0.5f)),
    int32_t(std::lround(p[1] * 0.5f)),
    int32_t(std::lround(p[2] * 0.5f)),
    };
  }

LocalEdgeKey makeLocalEdgeKey(const float p0[3], const float p1[3]) {
  LocalQuantPt a = quantizeLocal(p0);
  LocalQuantPt b = quantizeLocal(p1);
  if(b < a)
    std::swap(a, b);
  return {a, b};
  }

bool nearChunkBorder(float coordCm) {
  const float cell = float(ChunkId::Size);
  const float rem  = std::fabs(std::fmod(coordCm, cell));
  return rem <= 12.f || (cell - rem) <= 12.f;
  }

bool isBorderCoords(float ax, float az, float bx, float bz) {
  return (nearChunkBorder(ax) && nearChunkBorder(bx)) ||
         (nearChunkBorder(az) && nearChunkBorder(bz));
  }

constexpr uint64_t WholeWorldKey       = 0xFFFFFFFFFFFFFFFFull;
constexpr size_t   FarCoalesceBatch    = 16u;

} // namespace

LandscapeSeamField::~LandscapeSeamField() {
  packing = {};
  seamGpu.clear();
  }

uint64_t LandscapeSeamField::chunkKey(ChunkId id) {
  return (uint64_t(uint32_t(id.x)) << 32u) | uint64_t(uint32_t(id.z));
  }

uint16_t LandscapeSeamField::internMaterial(const Tempest::Texture2d* tex) {
  if(tex==nullptr)
    return 0u;
  const auto it = matKeys.find(tex);
  if(it!=matKeys.end())
    return it->second;
  if(nextMatKey > LandscapeBlend::MaxMatKey)
    return 0u;
  const uint16_t id = nextMatKey++;
  matKeys.emplace(tex, id);
  return id;
  }

uint16_t LandscapeSeamField::internRelief(const Material& material) {
  const auto& d = material.displacement;
  const Relief key{d.params.source==Displacement::Source::HeightMap ? d.height : material.orm,
                   d.params, material.projectionUvScale()};
  const auto it = std::find(reliefs.begin(), reliefs.end(), key);
  const size_t id = LandscapeBlend::MaxMatKey + 1u + size_t(it-reliefs.begin());
  if(id>UINT16_MAX)
    throw std::overflow_error("Too many landscape height fields");
  if(it==reliefs.end())
    reliefs.push_back(key);
  return uint16_t(id);
  }

LandscapeSeamField::RawChunk LandscapeSeamField::extractRaw(const PackedMesh& packed, bool withRelief) {
  RawChunk out;
  if(packed.vertices.empty() || packed.indices.empty() || packed.subMeshes.empty())
    return out;

  const bool hierarchy = !packed.clusterLevels.empty();
  const size_t subCount = packed.subMeshes.size();

  // Classify each submesh purely from asset::Material metadata (zero GPU/Resources access).
  std::vector<LandscapeBlend::Class> subCls(subCount, LandscapeBlend::Class::None);
  std::vector<uint32_t>              subTexId(subCount, 0u);
  std::unordered_map<std::string_view, uint32_t> texIds;
  uint32_t nextTexId = 1u;
  bool anyCandidate = false;
  for(size_t s = 0; s<subCount; ++s) {
    const auto& sub = packed.subMeshes[s];
    if(sub.iboLength==0u)
      continue;
    const auto cls = sub.material.landscapeClass;
    if(!withRelief && cls==LandscapeBlend::Class::None)
      continue;
    subCls[s] = cls;
    auto [it, ins] = texIds.emplace(sub.material.texture, nextTexId);
    if(ins)
      ++nextTexId;
    subTexId[s] = it->second;
    anyCandidate = true;
    }
  if(!anyCandidate)
    return out;

  std::unordered_map<LocalEdgeKey, RawEdgeEntry, LocalEdgeKeyHash> edges;
  edges.reserve(packed.indices.size() / 6u + 64u);

  for(size_t s = 0; s<subCount; ++s) {
    if(subTexId[s]==0u)
      continue;
    const auto& sub = packed.subMeshes[s];
    const size_t len = hierarchy ? sub.clusterL0Length : sub.iboLength;
    if(len<3u || sub.iboOffset + len > packed.indices.size())
      continue;

    for(size_t i = sub.iboOffset; i + 2u < sub.iboOffset + len; i += 3u) {
      const uint32_t i0 = packed.indices[i + 0u];
      const uint32_t i1 = packed.indices[i + 1u];
      const uint32_t i2 = packed.indices[i + 2u];
      if(i0==i1 || i1==i2 || i2==i0)
        continue;
      if(i0>=packed.vertices.size() || i1>=packed.vertices.size() || i2>=packed.vertices.size())
        continue;

      const uint32_t tri[3] = {i0, i1, i2};
      for(int e = 0; e<3; ++e) {
        const auto& v0 = packed.vertices[tri[e]];
        const auto& v1 = packed.vertices[tri[(e + 1) % 3]];
        const float dx = v1.pos[0] - v0.pos[0];
        const float dy = v1.pos[1] - v0.pos[1];
        const float dz = v1.pos[2] - v0.pos[2];
        if(dx*dx + dy*dy + dz*dz < 16.f) // ignore tiny < 4 cm sliver edges
          continue;

        const LocalEdgeKey key = makeLocalEdgeKey(v0.pos, v1.pos);
        auto [it, inserted] = edges.try_emplace(key);
        it->second.shared = !inserted;
        if(inserted) {
          it->second = {v0.pos[0], v0.pos[1], v0.pos[2], v1.pos[0], v1.pos[1], v1.pos[2],
                        uint32_t(s), subTexId[s], subCls[s], false};
          } else if(!it->second.matched && it->second.subIdx!=s) {
          // A package can displace an unclassified material. Decide using the actual
          // height fields in addPrecomputedChunk once both buckets are available.
          if(withRelief || (it->second.texId!=subTexId[s] && LandscapeBlend::canSeamBlend(it->second.cls,subCls[s]))) {
            RawSeg seg;
            seg.ax   = it->second.ax;
            seg.ay   = it->second.ay;
            seg.az   = it->second.az;
            seg.bx   = it->second.bx;
            seg.by   = it->second.by;
            seg.bz   = it->second.bz;
            seg.subA = it->second.subIdx;
            seg.subB = uint32_t(s);
            out.seams.push_back(seg);
            it->second.matched = true;
            }
          }
        }
      }
    }

  for(const auto& [key, e] : edges) {
    if(e.matched || ((!withRelief || e.shared) && !isBorderCoords(e.ax, e.az, e.bx, e.bz)))
      continue;
    RawSeg seg;
    seg.ax   = e.ax;
    seg.ay   = e.ay;
    seg.az   = e.az;
    seg.bx   = e.bx;
    seg.by   = e.by;
    seg.bz   = e.bz;
    seg.subA = e.subIdx;
    out.borderEdges.push_back(seg);
    }
  return out;
  }

void LandscapeSeamField::extractFromMesh(const PackedMesh& packed, std::span<const SubInfo> subs,
                                         std::vector<LandscapeBlend::SeamSeg>& outSeams,
                                         std::vector<LandscapeBlend::SeamSeg>* outBorderEdges) {
  outSeams.clear();
  if(outBorderEdges!=nullptr)
    outBorderEdges->clear();
  if(packed.vertices.empty() || packed.indices.empty() || subs.empty())
    return;

  const bool hierarchy = !packed.clusterLevels.empty();
  const size_t subCount = std::min(packed.subMeshes.size(), subs.size());

  std::unordered_map<LocalEdgeKey, EdgeEntry, LocalEdgeKeyHash> edges;
  edges.reserve(packed.indices.size() / 6u + 64u);

  for(size_t s = 0; s<subCount; ++s) {
    const auto& info = subs[s];
    if(info.bucketId==UINT32_MAX)
      continue;
    const auto& sub = packed.subMeshes[s];
    const size_t len = hierarchy ? sub.clusterL0Length : sub.iboLength;
    if(len<3u || sub.iboOffset + len > packed.indices.size())
      continue;

    for(size_t i = sub.iboOffset; i + 2u < sub.iboOffset + len; i += 3u) {
      const uint32_t i0 = packed.indices[i + 0u];
      const uint32_t i1 = packed.indices[i + 1u];
      const uint32_t i2 = packed.indices[i + 2u];
      if(i0==i1 || i1==i2 || i2==i0)
        continue;
      if(i0>=packed.vertices.size() || i1>=packed.vertices.size() || i2>=packed.vertices.size())
        continue;

      const uint32_t tri[3] = {i0, i1, i2};
      for(int e = 0; e<3; ++e) {
        const auto& v0 = packed.vertices[tri[e]];
        const auto& v1 = packed.vertices[tri[(e + 1) % 3]];
        const float dx = v1.pos[0] - v0.pos[0];
        const float dy = v1.pos[1] - v0.pos[1];
        const float dz = v1.pos[2] - v0.pos[2];
        if(dx*dx + dy*dy + dz*dz < 16.f) // ignore tiny < 4 cm sliver edges
          continue;

        const LocalEdgeKey key = makeLocalEdgeKey(v0.pos, v1.pos);
        auto [it, inserted] = edges.try_emplace(key);
        it->second.shared = !inserted;
        if(inserted) {
          it->second = {v0.pos[0], v0.pos[1], v0.pos[2], v1.pos[0], v1.pos[1], v1.pos[2],
                        info.bucketId, info.matKey, info.cls, false};
          } else if(!it->second.matched && it->second.matKey!=info.matKey) {
          if(LandscapeBlend::needsSeam(it->second.cls,it->second.matKey,info.cls,info.matKey)) {
            LandscapeBlend::SeamSeg seg;
            seg.ax      = it->second.ax;
            seg.ay      = it->second.ay;
            seg.az      = it->second.az;
            seg.bx      = it->second.bx;
            seg.by      = it->second.by;
            seg.bz      = it->second.bz;
            seg.bucketA = it->second.bucket;
            seg.bucketB = info.bucketId;
            seg.matKeyA = it->second.matKey;
            seg.matKeyB = info.matKey;
            seg.clsA    = it->second.cls;
            seg.clsB    = info.cls;
            outSeams.push_back(seg);
            it->second.matched = true;
            }
          }
        }
      }
    }

  if(outBorderEdges!=nullptr) {
    for(const auto& [key, e] : edges) {
      if(e.matched || (e.shared && !isBorderCoords(e.ax, e.az, e.bx, e.bz)))
        continue;
      LandscapeBlend::SeamSeg seg;
      seg.ax      = e.ax;
      seg.ay      = e.ay;
      seg.az      = e.az;
      seg.bx      = e.bx;
      seg.by      = e.by;
      seg.bz      = e.bz;
      seg.bucketA = e.bucket;
      seg.matKeyA = e.matKey;
      seg.clsA    = e.cls;
      outBorderEdges->push_back(seg);
      }
    }
  }

void LandscapeSeamField::refreshBorderSlot(BorderSlot& slot) {
  bool found = false;
  LandscapeBlend::SeamSeg seg;
  for(size_t i = 0; i<slot.entries.size() && !found; ++i) {
    const auto& a = slot.entries[i];
    for(size_t j = i + 1u; j<slot.entries.size(); ++j) {
      const auto& b = slot.entries[j];
      // Chunks own whole triangles by centroid. A shared edge can lie off the grid.
      // Keep the original grid filter for color blending only.
      if(a.matKey<=LandscapeBlend::MaxMatKey && b.matKey<=LandscapeBlend::MaxMatKey &&
         !isBorderCoords(a.ax,a.az,a.bx,a.bz))
        continue;
      if(LandscapeBlend::needsSeam(a.cls,a.matKey,b.cls,b.matKey)) {
        seg.ax      = a.ax;
        seg.ay      = a.ay;
        seg.az      = a.az;
        seg.bx      = a.bx;
        seg.by      = a.by;
        seg.bz      = a.bz;
        seg.bucketA = a.bucket;
        seg.bucketB = b.bucket;
        seg.matKeyA = a.matKey;
        seg.matKeyB = b.matKey;
        seg.clsA    = a.cls;
        seg.clsB    = b.cls;
        found = true;
        break;
        }
      }
    }
  if(found) {
    if(slot.seamIndex!=size_t(-1)) {
      crossSeams[slot.seamIndex] = seg;
      } else {
      slot.seamIndex = crossSeams.size();
      crossSeams.push_back(seg);
      crossSeamKeys.emplace_back(); // filled by caller when inserting new cross seam
      }
    } else if(slot.seamIndex!=size_t(-1)) {
    const size_t rm = slot.seamIndex;
    slot.seamIndex = size_t(-1);
    const size_t last = crossSeams.size() - 1u;
    if(rm!=last) {
      crossSeams[rm]    = crossSeams[last];
      crossSeamKeys[rm] = crossSeamKeys[last];
      if(auto it = borderIndex.find(crossSeamKeys[rm]); it!=borderIndex.end())
        it->second.seamIndex = rm;
      }
    crossSeams.pop_back();
    crossSeamKeys.pop_back();
    }
  }

void LandscapeSeamField::attachBorderEdges(uint64_t key, const std::vector<LandscapeBlend::SeamSeg>& borderEdges, ChunkData& data) {
  data.borderKeys.reserve(borderEdges.size());
  for(const auto& b : borderEdges) {
    const float p0[3] = {b.ax, b.ay, b.az};
    const float p1[3] = {b.bx, b.by, b.bz};
    const auto lp0 = quantizeLocal(p0);
    const auto lp1 = quantizeLocal(p1);
    QuantPt qa{lp0.x, lp0.y, lp0.z};
    QuantPt qb{lp1.x, lp1.y, lp1.z};
    if(qb < qa)
      std::swap(qa, qb);
    const EdgeKey ek{qa, qb};
    data.borderKeys.push_back(ek);
    auto& slot = borderIndex[ek];
    const size_t prevCount = crossSeams.size();
    slot.entries.push_back({key, b.ax, b.ay, b.az, b.bx, b.by, b.bz, b.bucketA, b.matKeyA, b.clsA});
    refreshBorderSlot(slot);
    if(crossSeams.size() > prevCount)
      crossSeamKeys.back() = ek;
    }
  }

void LandscapeSeamField::detachBorderEdges(uint64_t key, const ChunkData& data) {
  for(const auto& ek : data.borderKeys) {
    auto it = borderIndex.find(ek);
    if(it==borderIndex.end())
      continue;
    auto& entries = it->second.entries;
    entries.erase(std::remove_if(entries.begin(), entries.end(),
                                 [key](const BorderHalf& h) { return h.chunk==key; }),
                  entries.end());
    refreshBorderSlot(it->second);
    if(entries.empty())
      borderIndex.erase(it);
    }
  }

void LandscapeSeamField::commitChunkData(uint64_t key, std::vector<LandscapeBlend::SeamSeg>&& seams,
                                         const std::vector<LandscapeBlend::SeamSeg>& borderEdges, bool immediateCommit) {
  if(auto old = chunks.find(key); old!=chunks.end()) {
    detachBorderEdges(key, old->second);
    chunks.erase(old);
    dirty = true;
    if(immediateCommit)
      dirtyImmediate = true;
    else
      ++pendingCoalesced;
    }
  if(seams.empty() && borderEdges.empty())
    return;
  ChunkData data;
  data.seams = std::move(seams);
  attachBorderEdges(key, borderEdges, data);
  chunks.emplace(key, std::move(data));
  dirty = true;
  if(immediateCommit)
    dirtyImmediate = true;
  else
    ++pendingCoalesced;
  }

void LandscapeSeamField::addChunk(ChunkId id, const PackedMesh& packed, std::span<const SubInfo> subs, bool immediateCommit) {
  std::vector<LandscapeBlend::SeamSeg> seams, borderEdges;
  extractFromMesh(packed, subs, seams, &borderEdges);
  commitChunkData(chunkKey(id), std::move(seams), borderEdges, immediateCommit);
  }

void LandscapeSeamField::addPrecomputedChunk(ChunkId id, const RawChunk& raw, std::span<const SubInfo> subs, bool immediateCommit) {
  std::vector<LandscapeBlend::SeamSeg> seams;
  seams.reserve(raw.seams.size());
  for(const auto& r : raw.seams) {
    if(r.subA>=subs.size() || r.subB>=subs.size())
      continue;
    const auto& a = subs[r.subA];
    const auto& b = subs[r.subB];
    if(a.bucketId==UINT32_MAX || b.bucketId==UINT32_MAX ||
       !LandscapeBlend::needsSeam(a.cls,a.matKey,b.cls,b.matKey))
      continue;
    LandscapeBlend::SeamSeg seg;
    seg.ax      = r.ax; seg.ay = r.ay; seg.az = r.az;
    seg.bx      = r.bx; seg.by = r.by; seg.bz = r.bz;
    seg.bucketA = a.bucketId;
    seg.bucketB = b.bucketId;
    seg.matKeyA = a.matKey;
    seg.matKeyB = b.matKey;
    seg.clsA    = a.cls;
    seg.clsB    = b.cls;
    seams.push_back(seg);
    }

  std::vector<LandscapeBlend::SeamSeg> borderEdges;
  borderEdges.reserve(raw.borderEdges.size());
  for(const auto& r : raw.borderEdges) {
    if(r.subA>=subs.size())
      continue;
    const auto& a = subs[r.subA];
    if(a.bucketId==UINT32_MAX)
      continue;
    LandscapeBlend::SeamSeg seg;
    seg.ax      = r.ax; seg.ay = r.ay; seg.az = r.az;
    seg.bx      = r.bx; seg.by = r.by; seg.bz = r.bz;
    seg.bucketA = a.bucketId;
    seg.matKeyA = a.matKey;
    seg.clsA    = a.cls;
    borderEdges.push_back(seg);
    }
  commitChunkData(chunkKey(id), std::move(seams), borderEdges, immediateCommit);
  }

void LandscapeSeamField::addWholeWorld(const PackedMesh& packed, std::span<const SubInfo> subs) {
  std::vector<LandscapeBlend::SeamSeg> seams;
  extractFromMesh(packed, subs, seams, nullptr);
  commitChunkData(WholeWorldKey, std::move(seams), {}, true);
  }

void LandscapeSeamField::dropChunk(ChunkId id, bool immediateCommit) {
  const uint64_t key = chunkKey(id);
  auto it = chunks.find(key);
  if(it==chunks.end())
    return;
  detachBorderEdges(key, it->second);
  chunks.erase(it);
  dirty = true;
  if(immediateCommit)
    dirtyImmediate = true;
  else
    ++pendingCoalesced;
  }

void LandscapeSeamField::clear(SceneGlobals* scene) {
  chunks.clear();
  borderIndex.clear();
  crossSeams.clear();
  crossSeamKeys.clear();
  matKeys.clear();
  reliefs.clear();
  nextMatKey = 1u;
  dirty = false;
  dirtyImmediate = false;
  pendingCoalesced = 0u;
  hasGpu = false;
  if(scene!=nullptr)
    scene->landscapeSeams = nullptr;
  packing = {};
  seamGpu.clear();
  }

void LandscapeSeamField::commit(SceneGlobals& scene, bool forceFlush) {
  if(!dirty) {
    scene.landscapeSeams = hasGpu ? &seamGpu.ssbo() : nullptr;
    return;
    }
  if(!forceFlush && !dirtyImmediate && pendingCoalesced < FarCoalesceBatch) {
    scene.landscapeSeams = hasGpu ? &seamGpu.ssbo() : nullptr;
    return;
    }
  dirty = false;
  dirtyImmediate = false;
  pendingCoalesced = 0u;

  size_t totalSeams = crossSeams.size();
  for(const auto& [k, c] : chunks)
    totalSeams += c.seams.size();

  if(totalSeams==0u) {
    packing = {};
    hasGpu = false;
    scene.landscapeSeams = nullptr;
    return;
    }

  std::vector<LandscapeBlend::SeamSeg> allSeams;
  allSeams.reserve(totalSeams);
  for(const auto& [k, c] : chunks)
    allSeams.insert(allSeams.end(), c.seams.begin(), c.seams.end());
  allSeams.insert(allSeams.end(), crossSeams.begin(), crossSeams.end());

  // Packing the whole grid takes over a millisecond: it runs beside the rest of the frame's preparation, upload()
  // takes the result before anything is recorded with it.
  packing = std::async(std::launch::async, [allSeams = std::move(allSeams), relief = !reliefs.empty()]() mutable {
    auto firstContact = allSeams.end();
    if(relief)
      firstContact = std::stable_partition(allSeams.begin(),allSeams.end(),[](const auto& s) {
        return s.matKeyA<=LandscapeBlend::MaxMatKey && s.matKeyB<=LandscapeBlend::MaxMatKey;
        });
    return LandscapeBlend::packSeamGrid({allSeams.begin(),firstContact},{firstContact,allSeams.end()});
    });
  }

void LandscapeSeamField::upload(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId, SceneGlobals& scene) {
  if(!packing.valid())
    return;
  seamGpu.commit(cmd, fId, packing.get());
  hasGpu = true;
  scene.landscapeSeams = &seamGpu.ssbo();
  }
