#include "landscapeseamfield.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

#include "graphics/mesh/submesh/packedmesh.h"
#include "graphics/sceneglobals.h"
#include "resources.h"

namespace {

struct QuantPt final {
  int32_t x = 0, y = 0, z = 0;
  bool operator==(const QuantPt&) const = default;
  bool operator<(const QuantPt& o) const {
    if(x!=o.x) return x<o.x;
    if(y!=o.y) return y<o.y;
    return z<o.z;
    }
  };

struct EdgeKey final {
  QuantPt a, b;
  bool operator==(const EdgeKey&) const = default;
  };

struct EdgeKeyHash final {
  size_t operator()(const EdgeKey& k) const noexcept {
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

struct EdgeEntry final {
  float                  ax = 0.f, ay = 0.f, az = 0.f;
  float                  bx = 0.f, by = 0.f, bz = 0.f;
  uint16_t               bucket = 0xFFFFu;
  uint16_t               matKey = 0u;
  LandscapeBlend::Class  cls    = LandscapeBlend::Class::None;
  bool                   matched = false;
  };

// Quantize vertex coordinates to a 2 cm grid so shared seam vertices match across submeshes/chunks.
QuantPt quantize(const float p[3]) {
  return {
    int32_t(std::lround(p[0] * 0.5f)),
    int32_t(std::lround(p[1] * 0.5f)),
    int32_t(std::lround(p[2] * 0.5f)),
    };
  }

EdgeKey makeEdgeKey(const float p0[3], const float p1[3]) {
  QuantPt a = quantize(p0);
  QuantPt b = quantize(p1);
  if(b < a)
    std::swap(a, b);
  return {a, b};
  }

bool nearChunkBorder(float coordCm) {
  const float cell = float(ChunkId::Size);
  const float rem  = std::fabs(std::fmod(coordCm, cell));
  return rem <= 12.f || (cell - rem) <= 12.f;
  }

bool isBorderEdge(const EdgeEntry& e) {
  return (nearChunkBorder(e.ax) && nearChunkBorder(e.bx)) ||
         (nearChunkBorder(e.az) && nearChunkBorder(e.bz));
  }

constexpr uint64_t WholeWorldKey = 0xFFFFFFFFFFFFFFFFull;

} // namespace

LandscapeSeamField::~LandscapeSeamField() {
  if(!seamGpu.isEmpty())
    Resources::recycle(std::move(seamGpu));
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

  std::unordered_map<EdgeKey, EdgeEntry, EdgeKeyHash> edges;
  edges.reserve(packed.indices.size() / 6u + 64u);

  for(size_t s = 0; s<subCount; ++s) {
    const auto& info = subs[s];
    if(info.cls==LandscapeBlend::Class::None || info.matKey==0u || info.bucketId==0xFFFFu)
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

        const EdgeKey key = makeEdgeKey(v0.pos, v1.pos);
        auto [it, inserted] = edges.try_emplace(key);
        if(inserted) {
          it->second = {v0.pos[0], v0.pos[1], v0.pos[2], v1.pos[0], v1.pos[1], v1.pos[2],
                        info.bucketId, info.matKey, info.cls, false};
          } else if(!it->second.matched && it->second.matKey!=info.matKey) {
          if(LandscapeBlend::canSeamBlend(it->second.cls, info.cls)) {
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
      if(e.matched || !isBorderEdge(e))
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

void LandscapeSeamField::addChunk(ChunkId id, const PackedMesh& packed, std::span<const SubInfo> subs) {
  ChunkData data;
  extractFromMesh(packed, subs, data.seams, &data.borderEdges);
  const uint64_t key = chunkKey(id);
  if(data.seams.empty() && data.borderEdges.empty()) {
    if(chunks.erase(key)>0)
      dirty = true;
    return;
    }
  chunks[key] = std::move(data);
  dirty = true;
  }

void LandscapeSeamField::addWholeWorld(const PackedMesh& packed, std::span<const SubInfo> subs) {
  ChunkData data;
  extractFromMesh(packed, subs, data.seams, nullptr);
  if(data.seams.empty()) {
    if(chunks.erase(WholeWorldKey)>0)
      dirty = true;
    return;
    }
  chunks[WholeWorldKey] = std::move(data);
  dirty = true;
  }

void LandscapeSeamField::dropChunk(ChunkId id) {
  if(chunks.erase(chunkKey(id))>0)
    dirty = true;
  }

void LandscapeSeamField::clear(SceneGlobals* scene) {
  chunks.clear();
  matKeys.clear();
  nextMatKey = 1u;
  dirty = false;
  hasGpu = false;
  if(scene!=nullptr)
    scene->landscapeSeams = nullptr;
  if(!seamGpu.isEmpty())
    Resources::recycle(std::move(seamGpu));
  }

void LandscapeSeamField::commit(SceneGlobals& scene) {
  if(!dirty) {
    scene.landscapeSeams = hasGpu ? &seamGpu : nullptr;
    return;
    }
  dirty = false;

  std::vector<LandscapeBlend::SeamSeg> allSeams;
  size_t totalSeams = 0;
  size_t totalBorders = 0;
  for(const auto& [k, c] : chunks) {
    totalSeams += c.seams.size();
    totalBorders += c.borderEdges.size();
    }
  allSeams.reserve(totalSeams + totalBorders / 4u);
  for(const auto& [k, c] : chunks)
    allSeams.insert(allSeams.end(), c.seams.begin(), c.seams.end());

  // Match open edges lying along 64 m chunk borders across neighboring loaded chunks.
  if(totalBorders>1u) {
    std::unordered_map<EdgeKey, EdgeEntry, EdgeKeyHash> borderMap;
    borderMap.reserve(totalBorders);
    for(const auto& [k, c] : chunks) {
      for(const auto& b : c.borderEdges) {
        const float p0[3] = {b.ax, b.ay, b.az};
        const float p1[3] = {b.bx, b.by, b.bz};
        const EdgeKey ek = makeEdgeKey(p0, p1);
        auto [it, inserted] = borderMap.try_emplace(ek);
        if(inserted) {
          it->second = {b.ax, b.ay, b.az, b.bx, b.by, b.bz, b.bucketA, b.matKeyA, b.clsA, false};
          } else if(!it->second.matched && it->second.matKey!=b.matKeyA) {
          if(LandscapeBlend::canSeamBlend(it->second.cls, b.clsA)) {
            LandscapeBlend::SeamSeg seg;
            seg.ax      = it->second.ax;
            seg.ay      = it->second.ay;
            seg.az      = it->second.az;
            seg.bx      = it->second.bx;
            seg.by      = it->second.by;
            seg.bz      = it->second.bz;
            seg.bucketA = it->second.bucket;
            seg.bucketB = b.bucketA;
            seg.matKeyA = it->second.matKey;
            seg.matKeyB = b.matKeyA;
            seg.clsA    = it->second.cls;
            seg.clsB    = b.clsA;
            allSeams.push_back(seg);
            it->second.matched = true;
            }
          }
        }
      }
    }

  if(!seamGpu.isEmpty())
    Resources::recycle(std::move(seamGpu));

  if(allSeams.empty()) {
    hasGpu = false;
    scene.landscapeSeams = nullptr;
    return;
    }

  const auto packed = LandscapeBlend::packSeamGrid(allSeams);
  seamGpu = Resources::ssbo(packed.data(), packed.size() * sizeof(uint32_t));
  hasGpu = true;
  scene.landscapeSeams = &seamGpu;
  }
