#include "asset/modeltypes.h"
#include "asset/staticmesh.h"
#include "graphics/mesh/morphblock.h"
#include "graphics/mesh/protomesh.h"
#include "graphics/mesh/skeleton.h"
#include "graphics/mesh/skinblock.h"
#include "graphics/mesh/skinrig.h"
#include "graphics/mesh/submesh/packedmesh.h"
#include "graphics/treeboughasset.h"
#include "graphics/visualobjectslayout.h"
#include "physics/physicmeshshape.h"
#include "resources.h"

#include <Tempest/Matrix4x4>
#include <Tempest/Vec>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <limits>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <malloc.h>
#endif

#if defined(__has_feature)
#  if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer) || __has_feature(memory_sanitizer)
#    define GOTHIC_PROTO_HAS_ASAN 1
#  endif
#endif
#if !defined(GOTHIC_PROTO_HAS_ASAN) && (defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__))
#  define GOTHIC_PROTO_HAS_ASAN 1
#endif
#if !defined(GOTHIC_PROTO_HAS_ASAN)
#  define GOTHIC_PROTO_HAS_ASAN 0
#endif

namespace {

constexpr bool kCanCountAllocs = (GOTHIC_PROTO_HAS_ASAN == 0);

#if !GOTHIC_PROTO_HAS_ASAN
struct AllocTrackerState final {
  bool     active = false;
  uint64_t count  = 0;
  uint64_t bytes  = 0;
  };

thread_local AllocTrackerState g_allocTracker{};

void* trackedMallocNoThrow(std::size_t size) noexcept {
  if(size == 0)
    size = 1;
  void* p = std::malloc(size);
  if(p != nullptr && g_allocTracker.active) {
    ++g_allocTracker.count;
    g_allocTracker.bytes += uint64_t(size);
    }
  return p;
  }

void* trackedMalloc(std::size_t size) {
  void* p = trackedMallocNoThrow(size);
  if(p == nullptr)
    throw std::bad_alloc();
  return p;
  }

void* trackedAlignedMallocNoThrow(std::size_t size, std::align_val_t al) noexcept {
  if(size == 0)
    size = 1;
  const std::size_t align = std::max(static_cast<std::size_t>(al), sizeof(void*));
  if(size > std::numeric_limits<std::size_t>::max() - align + 1u)
    return nullptr;
  const std::size_t padded = ((size + align - 1u) / align) * align;
#if defined(_WIN32)
  void* p = _aligned_malloc(padded, align);
#else
  void* p = std::aligned_alloc(align, padded);
#endif
  if(p != nullptr && g_allocTracker.active) {
    ++g_allocTracker.count;
    g_allocTracker.bytes += uint64_t(size);
    }
  return p;
  }

void* trackedAlignedMalloc(std::size_t size, std::align_val_t al) {
  void* p = trackedAlignedMallocNoThrow(size, al);
  if(p == nullptr)
    throw std::bad_alloc();
  return p;
  }

void trackedFree(void* ptr) noexcept {
  std::free(ptr);
  }

void trackedAlignedFree(void* ptr) noexcept {
#if defined(_WIN32)
  _aligned_free(ptr);
#else
  std::free(ptr);
#endif
  }

struct ScopedAllocCounter final {
  uint64_t& outCount;
  uint64_t& outBytes;

  ScopedAllocCounter(uint64_t& countDst, uint64_t& bytesDst) noexcept
    : outCount(countDst), outBytes(bytesDst) {
    g_allocTracker.count = 0;
    g_allocTracker.bytes = 0;
    std::atomic_signal_fence(std::memory_order_acq_rel);
    g_allocTracker.active = true;
    std::atomic_signal_fence(std::memory_order_acq_rel);
    }

  ~ScopedAllocCounter() noexcept {
    std::atomic_signal_fence(std::memory_order_acq_rel);
    g_allocTracker.active = false;
    std::atomic_signal_fence(std::memory_order_acq_rel);
    outCount = g_allocTracker.count;
    outBytes = g_allocTracker.bytes;
    }

  ScopedAllocCounter(const ScopedAllocCounter&)            = delete;
  ScopedAllocCounter& operator=(const ScopedAllocCounter&) = delete;
  };
#else
struct ScopedAllocCounter final {
  uint64_t& outCount;
  uint64_t& outBytes;

  ScopedAllocCounter(uint64_t& countDst, uint64_t& bytesDst) noexcept
    : outCount(countDst), outBytes(bytesDst) {
    outCount = 0;
    outBytes = 0;
    }

  ~ScopedAllocCounter() noexcept                         = default;
  ScopedAllocCounter(const ScopedAllocCounter&)            = delete;
  ScopedAllocCounter& operator=(const ScopedAllocCounter&) = delete;
  };
#endif

} // namespace

#if !GOTHIC_PROTO_HAS_ASAN
void* operator new(std::size_t size) { return trackedMalloc(size); }
void* operator new[](std::size_t size) { return trackedMalloc(size); }
void* operator new(std::size_t size, const std::nothrow_t&) noexcept { return trackedMallocNoThrow(size); }
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept { return trackedMallocNoThrow(size); }
void* operator new(std::size_t size, std::align_val_t al) { return trackedAlignedMalloc(size, al); }
void* operator new[](std::size_t size, std::align_val_t al) { return trackedAlignedMalloc(size, al); }
void* operator new(std::size_t size, std::align_val_t al, const std::nothrow_t&) noexcept {
  return trackedAlignedMallocNoThrow(size, al);
  }
void* operator new[](std::size_t size, std::align_val_t al, const std::nothrow_t&) noexcept {
  return trackedAlignedMallocNoThrow(size, al);
  }

void operator delete(void* ptr) noexcept { trackedFree(ptr); }
void operator delete[](void* ptr) noexcept { trackedFree(ptr); }
void operator delete(void* ptr, std::size_t) noexcept { trackedFree(ptr); }
void operator delete[](void* ptr, std::size_t) noexcept { trackedFree(ptr); }
void operator delete(void* ptr, const std::nothrow_t&) noexcept { trackedFree(ptr); }
void operator delete[](void* ptr, const std::nothrow_t&) noexcept { trackedFree(ptr); }
void operator delete(void* ptr, std::align_val_t) noexcept { trackedAlignedFree(ptr); }
void operator delete[](void* ptr, std::align_val_t) noexcept { trackedAlignedFree(ptr); }
void operator delete(void* ptr, std::size_t, std::align_val_t) noexcept { trackedAlignedFree(ptr); }
void operator delete[](void* ptr, std::size_t, std::align_val_t) noexcept { trackedAlignedFree(ptr); }
void operator delete(void* ptr, std::align_val_t, const std::nothrow_t&) noexcept { trackedAlignedFree(ptr); }
void operator delete[](void* ptr, std::align_val_t, const std::nothrow_t&) noexcept { trackedAlignedFree(ptr); }
#endif

struct ProtoMeshContractAccess final {
  using VertIdIndex = ProtoMesh::VertIdIndex;

  template <class T>
  static bool isDense(const T& idx) noexcept {
    if constexpr (requires { idx.isDense(); })
      return idx.isDense();
    else
      return idx.dense;
    }

  static void remap(const asset::MorphAnimation& a,
                    const std::vector<uint32_t>& vertId,
                    std::vector<int32_t>& remapId,
                    std::vector<Tempest::Vec4>& samples,
                    size_t idOffset) {
    ProtoMesh::remap(a, vertId, remapId, samples, idOffset);
    }

  static void remap(const asset::MorphAnimation& a,
                    const std::vector<uint32_t>& vertId,
                    const VertIdIndex& vertIndex,
                    std::vector<int32_t>& remapId,
                    std::vector<Tempest::Vec4>& samples,
                    size_t idOffset) {
    ProtoMesh::remap(a, vertId, vertIndex, remapId, samples, idOffset);
    }

  static void bindAttachIds(std::vector<ProtoMesh::Node>& nodes,
                            const std::vector<ProtoMesh::Attach>& attach,
                            const Skeleton* skeleton) {
    ProtoMesh::bindAttachIds(nodes, attach, skeleton);
    }

  static void shapeOfAttach(ProtoMesh& pm, std::vector<std::vector<Tempest::Vec3>>&& pt) {
    pm.shapeOfAttach(std::move(pt));
    }

  static void shapeOfSkin(ProtoMesh& pm, const PackedMesh& pkg) {
    pm.shapeOfSkin(pkg);
    }
  };

namespace {

using Clock = std::chrono::steady_clock;

void require(bool condition, const char* message) {
  if(condition)
    return;
  std::fprintf(stderr, "FAIL: %s\n", message);
  std::exit(EXIT_FAILURE);
  }

template <class T>
inline void doNotOptimize(const T& value) {
#if defined(__clang__) || defined(__GNUC__)
  asm volatile("" : : "g"(&value) : "memory");
#else
  std::atomic_signal_fence(std::memory_order_seq_cst);
  (void)value;
#endif
  }

bool floatBitsEqual(float a, float b) noexcept {
  uint32_t ua = 0, ub = 0;
  std::memcpy(&ua, &a, sizeof(ua));
  std::memcpy(&ub, &b, sizeof(ub));
  return ua == ub;
  }

bool vec3BitsEqual(const Tempest::Vec3& a, const Tempest::Vec3& b) noexcept {
  return floatBitsEqual(a.x, b.x) && floatBitsEqual(a.y, b.y) && floatBitsEqual(a.z, b.z);
  }

bool vec4BitsEqual(const Tempest::Vec4& a, const Tempest::Vec4& b) noexcept {
  return floatBitsEqual(a.x, b.x) && floatBitsEqual(a.y, b.y) &&
         floatBitsEqual(a.z, b.z) && floatBitsEqual(a.w, b.w);
  }

bool mat4BitsEqual(const Tempest::Matrix4x4& a, const Tempest::Matrix4x4& b) noexcept {
  const float* da = a.data();
  const float* db = b.data();
  for(size_t i = 0; i < 16; ++i)
    if(!floatBitsEqual(da[i], db[i]))
      return false;
  return true;
  }

bool texelBitsEqual(const TexelDensity& a, const TexelDensity& b) noexcept {
  return floatBitsEqual(a.uvPerMetre, b.uvPerMetre) &&
         vec3BitsEqual(a.min, b.min) &&
         vec3BitsEqual(a.max, b.max) &&
         a.flat == b.flat;
  }

bool boundsBitsEqual(const Bounds& a, const Bounds& b) noexcept {
  return vec3BitsEqual(a.bbox[0], b.bbox[0]) &&
         vec3BitsEqual(a.bbox[1], b.bbox[1]) &&
         floatBitsEqual(a.rConservative, b.rConservative);
  }

bool vertexABitsEqual(const Resources::VertexA& a, const Resources::VertexA& b) noexcept {
  for(int i = 0; i < 3; ++i)
    if(!floatBitsEqual(a.norm[i], b.norm[i]))
      return false;
  for(int i = 0; i < 2; ++i)
    if(!floatBitsEqual(a.uv[i], b.uv[i]))
      return false;
  if(a.color != b.color)
    return false;
  for(int i = 0; i < 4; ++i) {
    for(int c = 0; c < 3; ++c)
      if(!floatBitsEqual(a.pos[i][c], b.pos[i][c]))
        return false;
    if(a.boneId[i] != b.boneId[i])
      return false;
    if(!floatBitsEqual(a.weights[i], b.weights[i]))
      return false;
    if(a.normalLocal[i] != b.normalLocal[i])
      return false;
    }
  return true;
  }

// ============================================================================
// Section 1: Layout & ProtoMeshContractAccess checks
// ============================================================================

struct ExpectedProtoMeshLayout final {
  std::unique_ptr<Skeleton>               skeleton;
  std::vector<AnimMesh>                   skined;
  std::vector<ProtoMesh::Morph>           morph;
  Tempest::StorageBuffer                  morphIndex;
  Tempest::StorageBuffer                  morphSamples;
  std::vector<ProtoMesh::Attach>          attach;
  std::vector<ProtoMesh::Node>            nodes;
  std::vector<ProtoMesh::SubMeshId>       submeshId;
  std::vector<ProtoMesh::Pos>             pos;
  Tempest::Vec3                           bboxMesh[2];
  std::vector<Tempest::Vec3>              points;
  std::vector<std::vector<Tempest::Vec3>> nodePoints;
  std::vector<std::vector<Tempest::Vec3>> attachPoints;
  std::string                             scheme;
  std::string                             fname;
  std::unique_ptr<int>                    head;
  std::unique_ptr<int>                    face;
  uint64_t                                cacheUid;
  std::vector<ProtoMesh::Vertex>          skinVertices;
  };

static_assert(sizeof(ProtoMeshContractAccess::VertIdIndex) > 0,
              "ProtoMesh::VertIdIndex must be a complete nested type");
static_assert(sizeof(ProtoMesh) == sizeof(ExpectedProtoMeshLayout),
              "ProtoMesh must not embed VertIdIndex or add inline member fields");

// ============================================================================
// Exact pre-change baseline oracles (from origin/main protomesh.cpp)
// ============================================================================

constexpr size_t kBaselineMaxPoints = 400;

void baselineThin(std::vector<Tempest::Vec3>& pt, size_t maxN) {
  if(pt.size() <= maxN)
    return;
  std::vector<Tempest::Vec3> out(maxN);
  for(size_t i = 0; i < maxN; ++i)
    out[i] = pt[(i * pt.size()) / maxN];
  pt = std::move(out);
  }

std::vector<Tempest::Vec3> baselinePointsOf(const PackedMesh& pm) {
  std::vector<Tempest::Vec3> pt;
  for(const auto& v : pm.vertices)
    if(v.pos[0] != 0.f || v.pos[1] != 0.f || v.pos[2] != 0.f)
      pt.emplace_back(v.pos[0], v.pos[1], v.pos[2]);
  baselineThin(pt, kBaselineMaxPoints);
  return pt;
  }

std::vector<Tempest::Vec3> baselineHullVerticesOf(const PackedMesh& pm) {
  std::vector<Tempest::Vec3> vertices;
  std::vector<bool> used(pm.vertices.size(), false);
  for(size_t i = 0; i + 2 < pm.indices.size(); i += 3) {
    if(pm.indices[i] == pm.indices[i + 1] ||
       pm.indices[i + 1] == pm.indices[i + 2] ||
       pm.indices[i] == pm.indices[i + 2])
      continue;
    for(size_t j = 0; j < 3; ++j) {
      const auto index = pm.indices[i + j];
      if(index >= pm.vertices.size() || used[index])
        continue;
      used[index] = true;
      const auto& point = pm.vertices[index];
      vertices.emplace_back(point.pos[0], point.pos[1], point.pos[2]);
      }
    }
  return vertices;
  }

std::string baselineSetupScheme(std::string_view s) {
  auto sep = s.find("_");
  if(sep != std::string_view::npos)
    return std::string(s.substr(0, sep));
  sep = s.rfind(".");
  if(sep != std::string_view::npos)
    return std::string(s.substr(0, sep));
  return std::string(s);
  }

#if defined(__GNUC__) || defined(__clang__)
[[gnu::noinline]]
#endif
void baselineRemap(const asset::MorphAnimation& a,
                   const std::vector<uint32_t>& vertId,
                   std::vector<int32_t>&        remap,
                   std::vector<Tempest::Vec4>&  samples,
                   size_t                       idOffset) {
  const size_t indexSz = ((vertId.size() + 3u) / 4u) * 4u;
  remap.resize(indexSz);
  for(auto& i : remap)
    i = -1;
  for(size_t i = 0; i < vertId.size(); ++i) {
    const uint32_t id = vertId[i];
    for(size_t r = 0; r < a.vertices.size(); ++r)
      if(a.vertices[r] == id) {
        remap[i] = static_cast<int32_t>(r + idOffset);
        break;
        }
    }

  samples.resize(a.samples.size());
  for(size_t i = 0; i < a.samples.size(); ++i) {
    const auto& s = a.samples[i];
    samples[i] = Tempest::Vec4(s.x, s.y, s.z, 0.f);
    }
  }

ProtoMesh::Morph baselineMkAnimation(const asset::MorphAnimation& a) {
  ProtoMesh::Morph ret;
  ret.name            = a.name;
  ret.numFrames       = a.frame_count;
  ret.samplesPerFrame = a.samples.size() / a.frame_count;
  ret.layer           = a.layer;
  ret.duration        = uint64_t(a.duration > 0 ? a.duration : 0);
  ret.blendIn         = std::abs(a.blend_in);
  ret.blendOut        = std::abs(a.blend_out);

  if((a.flags & 0x2) || a.duration <= 0)
    ret.tickPerFrame = size_t(1.f / a.speed);
  else
    ret.tickPerFrame = size_t(a.duration / float(a.frame_count));

  if(ret.tickPerFrame == 0)
    ret.tickPerFrame = 1;

  float maxStrength = 0.f;
  ret.strength.resize(ret.numFrames);
  for(size_t f = 0; f < ret.numFrames && ret.samplesPerFrame > 0; ++f) {
    float sum = 0.f;
    for(size_t i = 0; i < ret.samplesPerFrame; ++i) {
      const auto& s = a.samples[f * ret.samplesPerFrame + i];
      const float d = std::sqrt(s.x * s.x + s.y * s.y + s.z * s.z);
      sum     += d;
      ret.peak = std::max(ret.peak, d);
      ret.moveMin.x = std::min(ret.moveMin.x, s.x);
      ret.moveMin.y = std::min(ret.moveMin.y, s.y);
      ret.moveMin.z = std::min(ret.moveMin.z, s.z);
      ret.moveMax.x = std::max(ret.moveMax.x, s.x);
      ret.moveMax.y = std::max(ret.moveMax.y, s.y);
      ret.moveMax.z = std::max(ret.moveMax.z, s.z);
      }
    ret.strength[f] = sum / float(ret.samplesPerFrame);
    maxStrength     = std::max(maxStrength, ret.strength[f]);
    }
  for(auto& i : ret.strength)
    i = maxStrength > 0.f ? i / maxStrength : 0.f;
  return ret;
  }

struct BaselineProtoMesh final {
  std::unique_ptr<Skeleton>               skeleton;
  std::vector<AnimMesh>                   skined;
  std::vector<ProtoMesh::Morph>           morph;
  std::vector<ProtoMesh::Attach>          attach;
  std::vector<ProtoMesh::Node>            nodes;
  std::vector<ProtoMesh::SubMeshId>       submeshId;
  std::vector<ProtoMesh::Pos>             pos;
  Tempest::Vec3                           bboxMesh[2] = {};
  std::vector<Tempest::Vec3>              points;
  std::vector<std::vector<Tempest::Vec3>> nodePoints;
  std::vector<std::vector<Tempest::Vec3>> attachPoints;
  std::string                             scheme;
  std::string                             fname;
  std::vector<Resources::VertexA>         skinVertices;

  void shapeOfAttach(const std::vector<std::vector<Tempest::Vec3>>& pt) {
    attachPoints = pt;
    nodePoints.resize(nodes.size());
    for(size_t i = 0; i < nodes.size(); ++i)
      if(nodes[i].attachId < attachPoints.size())
        nodePoints[i] = attachPoints[nodes[i].attachId];
    }

  void shapeOfSkin(const PackedMesh& pkg) {
    std::vector<bool> used(pkg.verticesA.size(), false);
    for(const auto index : pkg.indices)
      if(index < pkg.verticesA.size() && !used[index]) {
        used[index] = true;
        skinVertices.push_back(pkg.verticesA[index]);
        }
    for(const auto& v : pkg.verticesA) {
      int best = -1;
      for(int r = 0; r < 4; ++r)
        if(v.weights[r] > 0.f && (best < 0 || v.weights[r] > v.weights[best]))
          best = r;
      if(best < 0)
        continue;
      if(v.boneId[best] >= nodePoints.size())
        nodePoints.resize(size_t(v.boneId[best]) + 1u);
      nodePoints[v.boneId[best]].emplace_back(v.pos[best][0], v.pos[best][1], v.pos[best][2]);
      }
    }

  void buildFromMorph(PackedMesh&& pm, const std::vector<asset::MorphAnimation>& aniList, std::string_view name) {
    fname = std::string(name);
    attach.emplace_back(pm);
    submeshId.resize(attach[0].sub.size());
    auto& att = attach[0];
    pm.dropLevels();
    points = baselinePointsOf(pm);
    att.hullVertices = baselineHullVerticesOf(pm);
    att.shape.reset(PhysicMeshShape::load(std::move(pm)));

    size_t count = 0;
    for(size_t r = 0; r < att.sub.size(); ++r) {
      if(att.sub[r].material.tex == nullptr && !Resources::isHeadless())
        continue;
      submeshId[count].id    = 0;
      submeshId[count].subId = r;
      ++count;
      }
    submeshId.resize(count);

    nodes.emplace_back();
    nodes.back().attachId   = 0;
    nodes.back().submeshIdB = 0;
    nodes.back().submeshIdE = submeshId.size();
    nodes.back().transform.identity();

    bboxMesh[0] = pm.bbox().first;
    bboxMesh[1] = pm.bbox().second;
    scheme = baselineSetupScheme(name);

    std::vector<int32_t>      remapId;
    std::vector<Tempest::Vec4> samples;
    size_t                    samplesCnt = 0;
    morph.resize(aniList.size());
    for(size_t i = 0; i < aniList.size(); ++i) {
      baselineRemap(aniList[i], pm.verticesId, remapId, samples, samplesCnt);
      morph[i]       = baselineMkAnimation(aniList[i]);
      morph[i].index = (i * sizeof(int32_t[4]) * ((pm.verticesId.size() + 3u) / 4u)) / sizeof(int32_t);
      samplesCnt    += samples.size();
      }
    }

  void buildFromModel(const asset::ModelMesh* library,
                      std::unique_ptr<Skeleton>&& sk,
                      std::string_view name,
                      bool explicitAlphaTest) {
    skeleton = std::move(sk);
    fname    = std::string(name);

    std::vector<std::vector<Tempest::Vec3>> localAttachPoints;
    if(library != nullptr) {
      for(const auto& m : library->attachments) {
        PackedMesh pack(m.second, PackedMesh::PK_Visual, explicitAlphaTest);
        localAttachPoints.push_back(baselinePointsOf(pack));
        attach.emplace_back(pack);
        auto& att = attach.back();
        att.name         = m.first;
        att.hullVertices = baselineHullVerticesOf(pack);
        att.shape.reset(PhysicMeshShape::load(std::move(pack)));
        }
      }

    nodes.resize(skeleton == nullptr ? 0 : skeleton->nodes.size());
    for(size_t i = 0; i < nodes.size(); ++i) {
      ProtoMesh::Node& n   = nodes[i];
      const auto&      src = skeleton->nodes[i];
      for(size_t r = 0; r < attach.size(); ++r)
        if(attach[r].name == src.name) {
          n.attachId = r;
          break;
          }
      n.parentId  = src.parent;
      n.transform = src.tr;
      }

    for(auto& i : nodes)
      if(i.parentId < nodes.size())
        nodes[i.parentId].hasChild = true;

    size_t subCount = 0;
    for(auto& i : nodes)
      if(i.attachId < attach.size()) {
        attach[i.attachId].hasNode = true;
        subCount += attach[i.attachId].sub.size();
        }
    for(auto& a : attach)
      if(!a.hasNode)
        subCount += a.sub.size();
    submeshId.resize(subCount);

    subCount = 0;
    for(auto& i : nodes) {
      i.submeshIdB = subCount;
      if(i.attachId < attach.size()) {
        auto& att = attach[i.attachId];
        for(size_t r = 0; r < att.sub.size(); ++r) {
          if(att.sub[r].material.tex == nullptr && !Resources::isHeadless())
            continue;
          submeshId[subCount].id    = i.attachId;
          submeshId[subCount].subId = r;
          ++subCount;
          }
        }
      i.submeshIdE = subCount;
      }
    submeshId.resize(subCount);

    if(library != nullptr) {
      shapeOfAttach(localAttachPoints);
      for(const auto& mesh : library->meshes) {
        PackedMesh pkg(mesh);
        shapeOfSkin(pkg);
        skined.emplace_back(pkg);
        }
      for(auto& n : nodePoints)
        baselineThin(n, kBaselineMaxPoints);
      }

    if(skeleton != nullptr) {
      for(size_t i = 0; i < skeleton->nodes.size(); ++i) {
        const auto& n = skeleton->nodes[i];
        if(n.name.find("ZS_POS") == 0) {
          ProtoMesh::Pos p;
          p.name      = n.name;
          p.node      = i;
          p.transform = n.tr;
          pos.push_back(p);
          }
        }
      }
    scheme = baselineSetupScheme(name);
    }
  };

// ============================================================================
// Synthetic Asset Builders (Headless, Zero Gothic II files)
// ============================================================================

asset::Mat4 makeTranslationMat4(float tx, float ty, float tz) {
  asset::Mat4 m;
  m.columns[0] = {1.f, 0.f, 0.f, 0.f};
  m.columns[1] = {0.f, 1.f, 0.f, 0.f};
  m.columns[2] = {0.f, 0.f, 1.f, 0.f};
  m.columns[3] = {tx, ty, tz, 1.f};
  return m;
  }

asset::StaticMesh makeStaticMesh(size_t vertCount,
                                 size_t submeshCount,
                                 bool   includeSeams,
                                 float  offsetSeed = 0.f,
                                 bool   withAlphaTestMat = false) {
  asset::StaticMesh mesh;
  mesh.alpha_test = 1;
  mesh.positions.reserve(vertCount);
  mesh.normals.reserve(vertCount);

  asset::Vec3 lo{1e9f, 1e9f, 1e9f};
  asset::Vec3 hi{-1e9f, -1e9f, -1e9f};
  for(size_t i = 0; i < vertCount; ++i) {
    const float fi = static_cast<float>(i);
    const float x  = 1.5f + offsetSeed + fi * 0.35f;
    const float y  = 2.25f + static_cast<float>((i * 7u) % 19u) * 0.8f;
    const float z  = -3.0f + static_cast<float>((i * 5u) % 23u) * 0.6f;
    mesh.positions.push_back({x, y, z});
    mesh.normals.push_back({0.f, 1.f, 0.f});
    lo = {std::min(lo.x, x), std::min(lo.y, y), std::min(lo.z, z)};
    hi = {std::max(hi.x, x), std::max(hi.y, y), std::max(hi.z, z)};
    }
  if(vertCount == 0)
    lo = hi = {0.f, 0.f, 0.f};
  mesh.bbox = {lo, hi};

  mesh.sub_meshes.resize(submeshCount);
  for(size_t s = 0; s < submeshCount; ++s) {
    auto& sm = mesh.sub_meshes[s];
    sm.mat.name    = "MAT_" + std::to_string(s);
    sm.mat.texture = "TEST_" + std::to_string(s) + ".TGA";
    sm.mat.group   = asset::MaterialGroup::WOOD;
    sm.mat.alpha_func = withAlphaTestMat ? asset::AlphaFunction::BLEND : asset::AlphaFunction::NONE;

    if(vertCount < 3)
      continue;

    const size_t triCount = vertCount - 2u;
    sm.wedges.reserve(vertCount + (includeSeams ? std::min<size_t>(vertCount, 12u) : 0u));
    for(size_t i = 0; i < vertCount; ++i) {
      asset::MeshWedge w{};
      w.normal  = {0.f, 1.f, 0.f};
      w.texture = {static_cast<float>(i % 16u) * 0.0625f, static_cast<float>(i / 16u) * 0.0625f};
      w.index   = static_cast<uint16_t>(i);
      w.color   = 0xFFFFFFFFu;
      sm.wedges.push_back(w);
      }
    if(includeSeams) {
      const size_t seamCount = std::min<size_t>(vertCount, 12u);
      for(size_t i = 0; i < seamCount; ++i) {
        asset::MeshWedge w{};
        w.normal  = {0.f, 0.f, 1.f};
        w.texture = {0.5f + static_cast<float>(i) * 0.02f, 0.9f};
        w.index   = static_cast<uint16_t>(i); // duplicate source vertex ID for seam testing
        w.color   = 0xFF808080u;
        sm.wedges.push_back(w);
        }
      }

    sm.triangles.reserve(triCount + (includeSeams && vertCount >= 6 ? 2u : 0u));
    for(size_t t = 0; t < triCount; ++t) {
      asset::MeshTriangle tri{};
      tri.wedges[0] = static_cast<uint16_t>(t);
      tri.wedges[1] = static_cast<uint16_t>(t + 1u);
      tri.wedges[2] = static_cast<uint16_t>(t + 2u);
      sm.triangles.push_back(tri);
      }
    if(includeSeams && vertCount >= 6) {
      asset::MeshTriangle s0{{static_cast<uint16_t>(vertCount),
                              static_cast<uint16_t>(vertCount + 1u),
                              static_cast<uint16_t>(vertCount + 2u)}};
      sm.triangles.push_back(s0);
      if(sm.wedges.size() > vertCount + 5u) {
        asset::MeshTriangle s1{{static_cast<uint16_t>(vertCount + 3u),
                                static_cast<uint16_t>(vertCount + 4u),
                                static_cast<uint16_t>(vertCount + 5u)}};
        sm.triangles.push_back(s1);
        }
      }
    }
  return mesh;
  }

asset::SoftSkinMesh makeSoftSkinMesh(size_t  vertCount,
                                     uint8_t boneCount,
                                     size_t  submeshCount,
                                     bool    includeSeams = true) {
  asset::SoftSkinMesh skin;
  skin.mesh = makeStaticMesh(vertCount, submeshCount, includeSeams, 5.f);
  skin.weights.resize(vertCount);
  for(size_t i = 0; i < vertCount; ++i) {
    const uint8_t b0 = static_cast<uint8_t>(i % boneCount);
    const uint8_t b1 = static_cast<uint8_t>((i + 1u) % boneCount);
    const auto&   p  = skin.mesh.positions[i];
    if((i % 3u) == 0u || boneCount == 1) {
      skin.weights[i].push_back({1.0f, p, b0});
      } else {
      skin.weights[i].push_back({0.75f, p, b0});
      skin.weights[i].push_back({0.25f, {p.x + 0.5f, p.y - 0.25f, p.z + 0.1f}, b1});
      }
    }
  skin.bboxes.resize(boneCount);
  for(uint8_t b = 0; b < boneCount; ++b) {
    auto& obb = skin.bboxes[b];
    obb.center     = {0.f, static_cast<float>(b) * 2.f, 0.f};
    obb.axes[0]    = {1.f, 0.f, 0.f};
    obb.axes[1]    = {0.f, 1.f, 0.f};
    obb.axes[2]    = {0.f, 0.f, 1.f};
    obb.half_width = {10.f, 10.f, 10.f};
    }
  return skin;
  }

asset::MorphAnimation makeMorphAnim(std::string              name,
                                    uint32_t                 frameCount,
                                    std::vector<uint32_t>    vertices,
                                    uint8_t                  flags = 0,
                                    float                    duration = 250.f,
                                    float                    speed = 0.04f,
                                    float                    scale = 1.f) {
  asset::MorphAnimation a{};
  a.name        = std::move(name);
  a.layer       = 1;
  a.blend_in    = 0.15f;
  a.blend_out   = -0.25f;
  a.duration    = duration;
  a.speed       = speed;
  a.flags       = flags;
  a.frame_count = frameCount;
  a.vertices    = std::move(vertices);
  const size_t totalSamples = size_t(frameCount) * a.vertices.size();
  a.samples.resize(totalSamples);
  for(size_t i = 0; i < totalSamples; ++i) {
    const float fi = static_cast<float>(i + 1u);
    a.samples[i] = {
      scale * std::sin(fi * 0.37f) * 1.5f,
      scale * std::cos(fi * 0.23f) * 0.8f,
      scale * std::sin(fi * 0.11f) * 0.4f,
      };
    }
  return a;
  }

struct RigSpec final {
  asset::ModelHierarchy hierarchy;
  asset::ModelMesh      mesh;
  };

RigSpec buildSyntheticRig(size_t numNodes,
                          size_t numAttachments,
                          size_t numSkins,
                          bool   includeEdgeCases) {
  RigSpec spec{};
  spec.hierarchy.bbox     = {{-50.f, 0.f, -50.f}, {50.f, 180.f, 50.f}};
  spec.hierarchy.collision_bbox = {{-30.f, 0.f, -30.f}, {30.f, 175.f, 30.f}};
  spec.hierarchy.nodes.reserve(numNodes);

  for(size_t i = 0; i < numNodes; ++i) {
    asset::ModelHierarchyNode node{};
    node.parent_index = (i == 0) ? int16_t(-1) : static_cast<int16_t>((i - 1u) / 2u);
    node.transform    = makeTranslationMat4(static_cast<float>(i) * 0.5f,
                                            static_cast<float>(i % 7u) * 1.5f,
                                            static_cast<float>(i / 7u) * 0.25f);
    if(includeEdgeCases) {
      if(i == 0)
        node.name = "BIP01";
      else if(i == 1)
        node.name = ""; // empty name match test
      else if(i == 2 || i == 3)
        node.name = "BIP01_SHARED_NODE"; // multi-node shared attachment
      else if(i == 4)
        node.name = "ZS_POS_RIGHTHAND";
      else if(i == 5)
        node.name = "ZS_POS_HEAD";
      else if((i % 5u) == 0u)
        node.name = "UNMATCHED_NODE_" + std::to_string(i);
      else
        node.name = "BONE_" + std::to_string(i);
      } else {
      node.name = (i == 0) ? "BIP01" : ("BONE_" + std::to_string(i));
      }
    spec.hierarchy.nodes.push_back(std::move(node));
    }

  spec.mesh.attachments.reserve(numAttachments);
  for(size_t a = 0; a < numAttachments; ++a) {
    std::string attName;
    if(includeEdgeCases) {
      if(a == 0)
        attName = ""; // empty attachment name
      else if(a == 1)
        attName = "BIP01_SHARED_NODE";
      else if(a == 2)
        attName = "BONE_6";
      else if(a == 3)
        attName = "BONE_6"; // duplicate attachment name -> first match (a == 2) wins
      else if(a == 4)
        attName = "UNATTACHED_STONE"; // !hasNode -> attachPoints preserved
      else if(a == 5)
        attName = "ZS_POS_RIGHTHAND";
      else
        attName = "BONE_" + std::to_string(6u + a);
      } else {
      attName = (a < numNodes) ? spec.hierarchy.nodes[a].name : ("EXTRA_ATT_" + std::to_string(a));
      }
    const size_t vc = (a % 3u == 0u) ? 72u : 18u;
    spec.mesh.attachments.emplace_back(std::move(attName),
                                       makeStaticMesh(vc, (a % 2u) + 1u, (a % 2u) == 0u, static_cast<float>(a)));
    }

  const uint8_t boneCount = static_cast<uint8_t>(std::max<size_t>(1u, std::min<size_t>(numNodes, 64u)));
  spec.mesh.meshes.reserve(numSkins);
  for(size_t s = 0; s < numSkins; ++s)
    spec.mesh.meshes.push_back(makeSoftSkinMesh(80u + s * 16u, boneCount, (s % 2u) + 1u, true));

  return spec;
  }

// ============================================================================
// Comparison Helpers
// ============================================================================

void checkRemapParity(const asset::MorphAnimation& a,
                      const std::vector<uint32_t>& vertId,
                      size_t                       idOffset,
                      const char*                  label) {
  std::vector<int32_t>       baseRemap;
  std::vector<Tempest::Vec4> baseSamples;
  baselineRemap(a, vertId, baseRemap, baseSamples, idOffset);

  // 1) Pre-dirtied 5-arg overload
  std::vector<int32_t>       opt5Remap(baseRemap.size() + 19u, 0x12345678);
  std::vector<Tempest::Vec4> opt5Samples(baseSamples.size() + 13u, Tempest::Vec4(99.f, -88.f, 77.f, 66.f));
  ProtoMeshContractAccess::remap(a, vertId, opt5Remap, opt5Samples, idOffset);

  // 2) Pre-dirtied 6-arg overload with VertIdIndex
  ProtoMeshContractAccess::VertIdIndex idx(vertId);
  std::vector<int32_t>       opt6Remap(baseRemap.size() + 7u, -777);
  std::vector<Tempest::Vec4> opt6Samples(baseSamples.size() + 5u, Tempest::Vec4(-1.f, 2.f, -3.f, 4.f));
  ProtoMeshContractAccess::remap(a, vertId, idx, opt6Remap, opt6Samples, idOffset);

  require(opt5Remap.size() == baseRemap.size(), label);
  require(opt6Remap.size() == baseRemap.size(), label);
  require((opt5Remap.size() % 4u) == 0u, label);
  for(size_t i = 0; i < baseRemap.size(); ++i) {
    require(opt5Remap[i] == baseRemap[i], label);
    require(opt6Remap[i] == baseRemap[i], label);
    if(i >= vertId.size())
      require(opt6Remap[i] == -1, label);
    }

  require(opt5Samples.size() == baseSamples.size(), label);
  require(opt6Samples.size() == baseSamples.size(), label);
  for(size_t i = 0; i < baseSamples.size(); ++i) {
    require(vec4BitsEqual(opt5Samples[i], baseSamples[i]), label);
    require(vec4BitsEqual(opt6Samples[i], baseSamples[i]), label);
    }
  }

size_t computeExpectedProbeCpuBytes(const ProtoMesh& pm) {
  size_t bytes = sizeof(pm) +
                 pm.skined.capacity() * sizeof(pm.skined[0]) +
                 pm.morph.capacity() * sizeof(pm.morph[0]) +
                 pm.attach.capacity() * sizeof(pm.attach[0]) +
                 pm.nodes.capacity() * sizeof(pm.nodes[0]) +
                 pm.submeshId.capacity() * sizeof(pm.submeshId[0]) +
                 pm.pos.capacity() * sizeof(pm.pos[0]) +
                 pm.points.capacity() * sizeof(pm.points[0]) +
                 pm.skinVertexData().capacity() * sizeof(pm.skinVertexData()[0]);
  for(const auto& channel : pm.morph)
    bytes += channel.name.size() + channel.strength.capacity() * sizeof(float);
  for(const auto& skin : pm.skined)
    bytes += skin.sub.capacity() * sizeof(skin.sub[0]) + skin.rigFingerprint.size();
  for(const auto& part : pm.attach)
    bytes += part.hullVertices.capacity() * sizeof(part.hullVertices[0]);
  for(const auto* lists : {&pm.nodePoints, &pm.attachPoints}) {
    bytes += lists->capacity() * sizeof((*lists)[0]);
    for(const auto& list : *lists)
      bytes += list.capacity() * sizeof(list[0]);
    }
  return bytes;
  }

void checkMorphEqual(const ProtoMesh::Morph& opt, const ProtoMesh::Morph& base, const char* label) {
  require(opt.name == base.name, label);
  require(opt.numFrames == base.numFrames, label);
  require(opt.samplesPerFrame == base.samplesPerFrame, label);
  require(opt.layer == base.layer, label);
  require(opt.tickPerFrame == base.tickPerFrame, label);
  require(opt.duration == base.duration, label);
  require(floatBitsEqual(opt.blendIn, base.blendIn), label);
  require(floatBitsEqual(opt.blendOut, base.blendOut), label);
  require(opt.index == base.index, label);
  require(opt.strength.size() == base.strength.size(), label);
  for(size_t i = 0; i < base.strength.size(); ++i)
    require(floatBitsEqual(opt.strength[i], base.strength[i]), label);
  require(floatBitsEqual(opt.peak, base.peak), label);
  require(vec3BitsEqual(opt.peakAt, base.peakAt), label);
  require(vec3BitsEqual(opt.peakMove, base.peakMove), label);
  require(vec3BitsEqual(opt.moveMin, base.moveMin), label);
  require(vec3BitsEqual(opt.moveMax, base.moveMax), label);
  }

void checkProtoMeshParity(const ProtoMesh& opt, const BaselineProtoMesh& base, const char* label) {
  require(opt.fname == base.fname, label);
  require(opt.scheme == base.scheme, label);
  require(vec3BitsEqual(opt.bboxMesh[0], base.bboxMesh[0]), label);
  require(vec3BitsEqual(opt.bboxMesh[1], base.bboxMesh[1]), label);

  require(opt.nodes.size() == base.nodes.size(), label);
  for(size_t i = 0; i < base.nodes.size(); ++i) {
    require(opt.nodes[i].attachId == base.nodes[i].attachId, label);
    require(opt.nodes[i].parentId == base.nodes[i].parentId, label);
    require(opt.nodes[i].hasChild == base.nodes[i].hasChild, label);
    require(opt.nodes[i].submeshIdB == base.nodes[i].submeshIdB, label);
    require(opt.nodes[i].submeshIdE == base.nodes[i].submeshIdE, label);
    require(mat4BitsEqual(opt.nodes[i].transform, base.nodes[i].transform), label);
    }

  require(opt.submeshId.size() == base.submeshId.size(), label);
  for(size_t i = 0; i < base.submeshId.size(); ++i) {
    require(opt.submeshId[i].id == base.submeshId[i].id, label);
    require(opt.submeshId[i].subId == base.submeshId[i].subId, label);
    }

  require(opt.attach.size() == base.attach.size(), label);
  require(opt.attach.capacity() == opt.attach.size(), label);
  for(size_t i = 0; i < base.attach.size(); ++i) {
    const auto& oa = opt.attach[i];
    const auto& ba = base.attach[i];
    require(oa.name == ba.name, label);
    require(oa.hasNode == ba.hasNode, label);
    require(bool(oa.shape) == bool(ba.shape), label);
    if(oa.shape != nullptr)
      require(floatBitsEqual(oa.shape->friction(), ba.shape->friction()), label);
    require(oa.hullVertices.size() == ba.hullVertices.size(), label);
    for(size_t v = 0; v < ba.hullVertices.size(); ++v)
      require(vec3BitsEqual(oa.hullVertices[v], ba.hullVertices[v]), label);
    require(oa.sub.size() == ba.sub.size(), label);
    for(size_t s = 0; s < ba.sub.size(); ++s) {
      require(oa.sub[s].iboOffset == ba.sub[s].iboOffset, label);
      require(oa.sub[s].iboLength == ba.sub[s].iboLength, label);
      require(oa.sub[s].texName == ba.sub[s].texName, label);
      require(oa.sub[s].rtOffset == ba.sub[s].rtOffset, label);
      require(oa.sub[s].rtLength == ba.sub[s].rtLength, label);
      require(texelBitsEqual(oa.sub[s].texel, ba.sub[s].texel), label);
      }
    }

  require(opt.pos.size() == base.pos.size(), label);
  for(size_t i = 0; i < base.pos.size(); ++i) {
    require(opt.pos[i].name == base.pos[i].name, label);
    require(opt.pos[i].node == base.pos[i].node, label);
    require(mat4BitsEqual(opt.pos[i].transform, base.pos[i].transform), label);
    }

  require(opt.points.size() == base.points.size(), label);
  for(size_t i = 0; i < base.points.size(); ++i)
    require(vec3BitsEqual(opt.points[i], base.points[i]), label);

  require(opt.attachPoints.size() == base.attachPoints.size(), label);
  require(opt.attachPoints.capacity() == opt.attachPoints.size(), label);
  for(size_t i = 0; i < base.attachPoints.size(); ++i) {
    require(opt.attachPoints[i].size() == base.attachPoints[i].size(), label);
    for(size_t j = 0; j < base.attachPoints[i].size(); ++j)
      require(vec3BitsEqual(opt.attachPoints[i][j], base.attachPoints[i][j]), label);
    }

  require(opt.nodePoints.size() == base.nodePoints.size(), label);
  for(size_t i = 0; i < base.nodePoints.size(); ++i) {
    require(opt.nodePoints[i].size() == base.nodePoints[i].size(), label);
    for(size_t j = 0; j < base.nodePoints[i].size(); ++j)
      require(vec3BitsEqual(opt.nodePoints[i][j], base.nodePoints[i][j]), label);
    }

  const auto& oSkinV = opt.skinVertexData();
  require(oSkinV.size() == base.skinVertices.size(), label);
  for(size_t i = 0; i < base.skinVertices.size(); ++i)
    require(vertexABitsEqual(oSkinV[i], base.skinVertices[i]), label);

  require(opt.skined.size() == base.skined.size(), label);
  require(opt.skined.capacity() == opt.skined.size(), label);
  for(size_t i = 0; i < base.skined.size(); ++i) {
    const auto& os = opt.skined[i];
    const auto& bs = base.skined[i];
    require(os.bonesCount == bs.bonesCount, label);
    require(boundsBitsEqual(os.bbox, bs.bbox), label);
    require(os.sub.size() == bs.sub.size(), label);
    for(size_t s = 0; s < bs.sub.size(); ++s) {
      require(os.sub[s].iboOffset == bs.sub[s].iboOffset, label);
      require(os.sub[s].iboSize == bs.sub[s].iboSize, label);
      require(os.sub[s].texName == bs.sub[s].texName, label);
      require(texelBitsEqual(os.sub[s].texel, bs.sub[s].texel), label);
      }
    }

  require(opt.morph.size() == base.morph.size(), label);
  for(size_t i = 0; i < base.morph.size(); ++i)
    checkMorphEqual(opt.morph[i], base.morph[i], label);

  require(opt.probeCpuBytes() == computeExpectedProbeCpuBytes(opt), label);
  }

// ============================================================================
// Section 2: remap & VertIdIndex Bitwise Parity Tests
// ============================================================================

void testRemapAndVertIdIndexParity() {
  // 1) Empty vertId + non-empty animation
  {
    const asset::MorphAnimation a = makeMorphAnim("EMPTY_VID", 2, {0u, 1u, 2u}, 0, 100.f, 0.05f);
    const std::vector<uint32_t> vertId{};
    const ProtoMeshContractAccess::VertIdIndex idx(vertId);
    require(!ProtoMeshContractAccess::isDense(idx), "empty vertId should not use dense tables");
    checkRemapParity(a, vertId, 0u, "remap empty vertId");
    checkRemapParity(a, vertId, 17u, "remap empty vertId offset");
  }

  // 2) Empty a.vertices + non-empty vertId (also frame_count == 0 / empty samples on direct remap)
  {
    asset::MorphAnimation a{};
    a.name        = "EMPTY_VERTS";
    a.frame_count = 0;
    a.vertices    = {};
    a.samples     = {};
    const std::vector<uint32_t> vertId{1u, 2u, 3u, 4u, 5u};
    checkRemapParity(a, vertId, 12u, "remap empty a.vertices and frame_count=0");

    asset::MorphAnimation b = makeMorphAnim("EMPTY_VERTS_WITH_SAMPLES", 1, {99u}, 0, 100.f, 0.05f);
    b.vertices.clear();
    checkRemapParity(b, vertId, 3u, "remap empty a.vertices non-empty samples");
  }

  // 3) Non-multiple-of-4 vertId.size() (1, 2, 3, 5, 63, 65, 130)
  for(const size_t n : {size_t(1), size_t(2), size_t(3), size_t(5), size_t(63), size_t(65), size_t(130)}) {
    std::vector<uint32_t> vertId(n);
    for(size_t i = 0; i < n; ++i)
      vertId[i] = static_cast<uint32_t>((i * 3u) % 40u);
    const asset::MorphAnimation a = makeMorphAnim("ODD_SIZE", 2, {0u, 3u, 6u, 15u, 39u, 999u}, 0, 200.f, 0.04f);
    checkRemapParity(a, vertId, 0u, "remap non-multiple-of-4 size");
    checkRemapParity(a, vertId, 41u, "remap non-multiple-of-4 size with idOffset");
    }

  // 4) uint32_t(-1) meshlet padding in vertId (excluding, single, repeated -1 in a.vertices, and all-padding vertId)
  {
    const uint32_t kPad = uint32_t(-1);
    std::vector<uint32_t> vertId = {0u, 4u, 2u, 4u, kPad, kPad, 7u, kPad, 0u, 11u};
    const ProtoMeshContractAccess::VertIdIndex idx(vertId);
    require(ProtoMeshContractAccess::isDense(idx), "small dense vertId with padding must use dense CSR");

    const auto aNoPad   = makeMorphAnim("PAD_EXCL", 1, {4u, 11u, 99u});
    const auto aOnePad  = makeMorphAnim("PAD_ONE", 1, {4u, kPad, 11u});
    const auto aDupPad  = makeMorphAnim("PAD_DUP", 1, {4u, kPad, 11u, kPad, 4u});
    checkRemapParity(aNoPad,  vertId, 0u,  "remap padding excluded");
    checkRemapParity(aOnePad, vertId, 5u,  "remap padding single -1 in a.vertices");
    checkRemapParity(aDupPad, vertId, 13u, "remap padding repeated -1 in a.vertices");

    const std::vector<uint32_t> allPad(64u, kPad);
    const ProtoMeshContractAccess::VertIdIndex allPadIdx(allPad);
    require(!ProtoMeshContractAccess::isDense(allPadIdx), "all-padding vertId must stay non-dense");
    checkRemapParity(aNoPad,  allPad, 0u, "remap all-padding excluded");
    checkRemapParity(aDupPad, allPad, 9u, "remap all-padding repeated -1");
  }

  // 5) Duplicate vertId + duplicate a.vertices (first-match) + unmatched IDs + non-zero idOffset
  {
    const std::vector<uint32_t> vertId = {10u, 20u, 10u, 30u, 20u, 40u, 10u, 50u, 30u};
    const auto a = makeMorphAnim("DUP_FIRST", 3, {20u, 999u, 10u, 20u, 40u, 10u, 777u}, 0x2, 0.f, 0.02f);
    checkRemapParity(a, vertId, 0u, "remap duplicate vertId and duplicate a.vertices");
    checkRemapParity(a, vertId, 1024u, "remap duplicate with large idOffset");
  }

  // 6) Sparse high-ID fallback (vertIndex.isDense() == false) + DenseMaxHardLimit boundary
  {
    const uint32_t kPad = uint32_t(-1);
    const std::vector<uint32_t> sparseIds = {0u, 100000000u, 500000000u, kPad, 100000000u, 42u};
    const ProtoMeshContractAccess::VertIdIndex sparseIdx(sparseIds);
    require(!ProtoMeshContractAccess::isDense(sparseIdx), "sparse high IDs must use sparse sorted fallback");

    const auto a1 = makeMorphAnim("SPARSE_1", 1, {500000000u, 100000000u, 777u, 100000000u, 0u});
    const auto a2 = makeMorphAnim("SPARSE_2", 1, {kPad, 42u, kPad, 999999999u});
    checkRemapParity(a1, sparseIds, 0u,   "remap sparse high IDs");
    checkRemapParity(a2, sparseIds, 33u,  "remap sparse high IDs with -1");

    // Just above DenseMaxHardLimit (1u << 20)
    const std::vector<uint32_t> hardLimitIds = {1u, 1u << 20, 2u, 1u << 20, kPad};
    const ProtoMeshContractAccess::VertIdIndex hardIdx(hardLimitIds);
    require(!ProtoMeshContractAccess::isDense(hardIdx), "maxId >= DenseMaxHardLimit must use sparse fallback");
    checkRemapParity(makeMorphAnim("HARD_LIMIT", 1, {1u << 20, 2u, 1u << 20}),
                     hardLimitIds, 7u, "remap DenseMaxHardLimit boundary");

    // Exact dense/sparse boundary matrix:
    // Dense iff maxId < DenseMaxHardLimit && uint64_t(maxId) < max(8192, uint64_t(nonPadCount) * 8)
    {
      const std::vector<uint32_t> b8191_1 = {8191u};
      const ProtoMeshContractAccess::VertIdIndex idx8191_1(b8191_1);
      require(ProtoMeshContractAccess::isDense(idx8191_1), "maxId=8191, nonPadCount=1 must be dense");
      checkRemapParity(makeMorphAnim("B_8191_1", 1, {8191u, 0u}), b8191_1, 3u, "boundary 8191/1");

      const std::vector<uint32_t> b8192_1 = {8192u};
      const ProtoMeshContractAccess::VertIdIndex idx8192_1(b8192_1);
      require(!ProtoMeshContractAccess::isDense(idx8192_1), "maxId=8192, nonPadCount=1 must be sparse");
      checkRemapParity(makeMorphAnim("B_8192_1", 1, {8192u, 1u}), b8192_1, 5u, "boundary 8192/1");

      std::vector<uint32_t> b8192_1024(1024u, 0u);
      b8192_1024.back() = 8192u;
      const ProtoMeshContractAccess::VertIdIndex idx8192_1024(b8192_1024);
      require(!ProtoMeshContractAccess::isDense(idx8192_1024), "maxId=8192, nonPadCount=1024 must be sparse");
      checkRemapParity(makeMorphAnim("B_8192_1024", 1, {8192u, 0u}), b8192_1024, 2u, "boundary 8192/1024");

      std::vector<uint32_t> b8192_1025(1025u, 0u);
      b8192_1025.back() = 8192u;
      const ProtoMeshContractAccess::VertIdIndex idx8192_1025(b8192_1025);
      require(ProtoMeshContractAccess::isDense(idx8192_1025), "maxId=8192, nonPadCount=1025 must be dense");
      checkRemapParity(makeMorphAnim("B_8192_1025", 1, {8192u, 0u}), b8192_1025, 2u, "boundary 8192/1025");

      constexpr uint32_t kMaxBelowHard = (1u << 20) - 1u;
      const std::vector<uint32_t> bHard_2 = {0u, kMaxBelowHard};
      const ProtoMeshContractAccess::VertIdIndex idxHard_2(bHard_2);
      require(!ProtoMeshContractAccess::isDense(idxHard_2), "maxId=(1<<20)-1, nonPadCount=2 must be sparse");
      checkRemapParity(makeMorphAnim("B_HARD_2", 1, {kMaxBelowHard, 0u}), bHard_2, 11u, "boundary hard-1/2");

      std::vector<uint32_t> bHard_131072(131072u, 0u);
      bHard_131072.back() = kMaxBelowHard;
      const ProtoMeshContractAccess::VertIdIndex idxHard_131072(bHard_131072);
      require(ProtoMeshContractAccess::isDense(idxHard_131072),
              "maxId=(1<<20)-1, nonPadCount=131072 must be dense");
      checkRemapParity(makeMorphAnim("B_HARD_131072", 1, {kMaxBelowHard, 0u}),
                       bHard_131072, 1u, "boundary hard-1/131072");

      // uint32_t(-2) alongside uint32_t(-1)
      const uint32_t kMaxNonPad = uint32_t(-2);
      const std::vector<uint32_t> nearMaxIds = {0u, kMaxNonPad, kPad, 7u, kMaxNonPad};
      const ProtoMeshContractAccess::VertIdIndex nearMaxIdx(nearMaxIds);
      require(!ProtoMeshContractAccess::isDense(nearMaxIdx), "uint32_t(-2) must use sparse fallback");
      checkRemapParity(makeMorphAnim("NEAR_U32_MAX", 1, {kMaxNonPad, kPad, 7u, kMaxNonPad}),
                       nearMaxIds, 4u, "remap uint32_t(-2) alongside uint32_t(-1)");
    }

    // idOffset near INT32_MAX (max r + idOffset <= INT32_MAX)
    {
      const std::vector<uint32_t> vertId = {0u, 1u, 2u, 3u, kPad};
      constexpr size_t kNearMaxOffset = size_t(std::numeric_limits<int32_t>::max()) - 8u;
      checkRemapParity(makeMorphAnim("NEAR_I32_MAX", 1, {2u, 99u, 0u, 2u}),
                       vertId, kNearMaxOffset, "remap idOffset near INT32_MAX");
    }
  }

  // 7) End-to-end PackedMesh(StaticMesh, PK_VisualMorph) -> ProtoMesh(std::move(pm), aniList, "MORPH_TEST.MMB")
  {
    const asset::StaticMesh sm = makeStaticMesh(140u, 2u, true, 0.f);
    PackedMesh pmOpt(sm, PackedMesh::PK_VisualMorph);
    PackedMesh pmBase(sm, PackedMesh::PK_VisualMorph);
    require(!pmOpt.verticesId.empty(), "PK_VisualMorph must populate verticesId");

    std::vector<asset::MorphAnimation> aniList;
    aniList.push_back(makeMorphAnim("M_OPEN",  1, {0u, 5u, 10u, 5u, 139u, 9999u}, 0,   300.f, 0.04f, 1.0f));
    aniList.push_back(makeMorphAnim("M_BLINK", 3, {1u, 2u, 3u, 11u, 22u, 33u, 44u}, 0x2, 0.f,   0.02f, 0.6f));
    aniList.push_back(makeMorphAnim("M_EMPTY", 1, {}, 0, 120.f, 0.05f, 0.f));
    aniList.push_back(makeMorphAnim("M_PAD",   2, {7u, uint32_t(-1), 8u, uint32_t(-1), 7u}, 0, 200.f, 0.03f, 2.f));

    const std::vector<uint32_t> capturedVertId = pmOpt.verticesId;
    ProtoMesh         optMesh(std::move(pmOpt), aniList, "MORPH_TEST.MMB");
    BaselineProtoMesh baseMesh;
    baseMesh.buildFromMorph(std::move(pmBase), aniList, "MORPH_TEST.MMB");

    checkProtoMeshParity(optMesh, baseMesh, "e2e morph ProtoMesh parity");
    require(optMesh.attach[0].morph.anim == &optMesh.morph, "attach[0].morph.anim must point to morph");
    require(optMesh.attach[0].morph.index == &optMesh.morphIndex, "attach[0].morph.index must point to morphIndex");
    require(optMesh.attach[0].morph.samples == &optMesh.morphSamples, "attach[0].morph.samples must point to morphSamples");

    size_t offset = 0;
    for(const auto& a : aniList) {
      checkRemapParity(a, capturedVertId, offset, "e2e captured verticesId remap parity");
      offset += a.samples.size();
      }

    // Also test empty aniList
    PackedMesh pmNoAnim(sm, PackedMesh::PK_VisualMorph);
    ProtoMesh  noAnimMesh(std::move(pmNoAnim), std::vector<asset::MorphAnimation>{}, "EMPTY_MORPH.MMB");
    require(noAnimMesh.morph.empty(), "empty aniList must leave morph empty");
    require(noAnimMesh.probeCpuBytes() == computeExpectedProbeCpuBytes(noAnimMesh), "empty aniList probeCpuBytes");
  }
  }

// ============================================================================
// Section 3: ProtoMesh Constructor & Helper Parity vs Baseline Oracle
// ============================================================================

void testPreparedMorph() {
  constexpr std::string_view id = "HEAD.MMB";
  asset::MorphMesh source;
  source.mesh = makeStaticMesh(16, 2, true);
  // Both layers affect source vertex zero, split at a UV seam and across materials.
  source.animations.push_back(makeMorphAnim("M_MOUTH", 2, {0, 3, 0}, 0, 200.f));
  source.animations.push_back(makeMorphAnim("R_EYESBLINK", 2, {7, 0}, 2, 0.f, 0.02f));
  source.animations[0].samples = {{}, {}, {}, {4,0,0}, {1,0,0}, {2,0,0}};
  source.animations[1].samples = {{}, {}, {0,1,0}, {0,3,0}};
  source.animations[1].layer = 2;
  auto bytes = MorphBlock::encode(source, id);
  auto data = MorphBlock::decode(bytes, id);
  const PackedMesh original(source.mesh, PackedMesh::PK_VisualMorph);
  require(data.mesh.verticesId == original.verticesId && data.mesh.indices == original.indices,
          "prepared morph topology");
  require(std::count(original.verticesId.begin(), original.verticesId.end(), 0u) >= 4, "missing seam copies");
  require(data.channels.size() == 2 && data.indices.size() == 2 * original.verticesId.size(),
          "prepared morph table sizes");
  size_t offset = 0;
  for(size_t i = 0; i < source.animations.size(); ++i) {
    const auto& a = source.animations[i];
    auto expected = baselineMkAnimation(a);
    expected.index = i * original.verticesId.size();
    const auto& p = source.mesh.positions[0];
    expected.peakAt = Tempest::Vec3(p.x, p.y, p.z);
    expected.peakMove = i == 0 ? Tempest::Vec3(4,0,0) : Tempest::Vec3(0,3,0);
    checkMorphEqual(data.channels[i], expected, "prepared morph timeline, strength and bounds");
    std::vector<int32_t> indices;
    std::vector<Tempest::Vec4> samples;
    baselineRemap(a, original.verticesId, indices, samples, offset);
    for(size_t j = 0; j < indices.size(); ++j)
      require(data.indices.at(expected.index + j) == indices[j], "prepared morph index and seam parity");
    for(size_t j = 0; j < samples.size(); ++j)
      require(vec4BitsEqual(data.samples.at(offset + j), samples[j]), "prepared morph sample parity");
    offset += samples.size();
    }
  require(data.samples.size() == offset, "unexpected trailing morph samples");

  // Mirror morphOffset in vertex_process.glsl with independent per-instance layer weights.
  const auto displacement = [&](size_t vertex, const VisualObjectsLayout::MorphState& state) {
    Tempest::Vec4 sum;
    for(const auto& layer : state.morphAnim) {
      if(layer.intensity == 0.f)
        continue;
      const auto& channel = data.channels.at(layer.id);
      const int32_t base = data.indices.at(channel.index + vertex);
      if(base < 0)
        continue;
      const auto& a = data.samples.at(size_t(base) + layer.frame0 * channel.samplesPerFrame);
      const auto& b = data.samples.at(size_t(base) + layer.frame1 * channel.samplesPerFrame);
      const auto unorm = [](float x) { return float(uint16_t(x * 65535.f)) / 65535.f; };
      const float t = unorm(layer.alpha);
      sum += (a * (1.f - t) + b * t) * unorm(layer.intensity);
      }
    return sum;
    };
  VisualObjectsLayout::MorphState neutral{}, speaking{};
  speaking.morphAnim[0] = {0,0,0,0,1,1.f,1.f,true};
  const size_t seam = size_t(std::find(original.verticesId.begin(), original.verticesId.end(), 0u) -
                             original.verticesId.begin());
  require(displacement(seam, speaking) == Tempest::Vec4(4,0,0,0), "mouth at full weight");
  speaking.morphAnim[1] = {1,0,0,0,1,0.5f,0.5f,true};
  const float half = 32767.f / 65535.f;
  for(size_t v = 0; v < original.verticesId.size(); ++v) {
    const auto src = original.verticesId[v];
    const float mouth = src == 0 ? 4.f : src == 3 ? 1.f : 0.f;
    const float blink = src == 0 ? 3.f : src == 7 ? 1.f : 0.f;
    require(displacement(v, neutral) == Tempest::Vec4{}, "neutral instance changed");
    require(displacement(v, speaking) == Tempest::Vec4(mouth, blink * half * half, 0, 0),
            "mixed mouth and eyelid displacement");
    }
  speaking.morphAnim[0].intensity = speaking.morphAnim[1].intensity = 0.f;
  require(displacement(seam, speaking) == Tempest::Vec4{}, "back to neutral");
  {
    ProtoMesh published(std::move(data), id);
    require(published.attach.at(0).morph.anim == &published.morph, "prepared morph owner");
  }
  ProtoMesh reloaded(MorphBlock::decode(bytes, id), id);
  require(reloaded.morph.size() == 2 && reloaded.attach.at(0).morph.index == &reloaded.morphIndex &&
          reloaded.attach.at(0).morph.samples == &reloaded.morphSamples, "prepared morph after reload");
  const auto reject = [&](std::string_view name, const char* message) {
    try { MorphBlock::decode(bytes, name); }
    catch(const std::runtime_error&) { return; }
    require(false, message);
    };
  reject("OTHER.MMB", "morph for a different head");
  bytes.at(12) ^= 1; // JMP1 sample count
  reject(id, "sample count inconsistent with channels");
  bytes.at(12) ^= 1;
  bytes.at(16) ^= 1; // JMP1 topology digest
  reject(id, "wrong topology with matching counts");
  bytes.at(16) ^= 1;
  const uint8_t last = bytes.back();
  bytes.pop_back();
  reject(id, "truncated morph block");
  bytes.push_back(last);
  const int32_t bad = INT32_MAX;
  std::memcpy(bytes.data() + bytes.size() - sizeof(bad), &bad, sizeof(bad));
  reject(id, "out-of-range morph index");
  }

void testPreparedModel() {
  auto spec = buildSyntheticRig(12, 4, 2, false);
  spec.hierarchy.root_translation = {3.f, -2.f, 7.f};
  spec.hierarchy.nodes[1].name = spec.mesh.attachments[1].first = "ZS_POS_RIGHTHAND";
  spec.hierarchy.nodes[2].name = spec.mesh.attachments[2].first = "BIP01 HEAD";
  auto& weights = spec.mesh.meshes[0].weights[0];
  const auto point = weights.front().position;
  weights = {{0.4f,point,0}, {0.3f,point,1}, {0.2f,point,2}, {0.1f,point,3}};

  const size_t count = spec.hierarchy.nodes.size();
  auto rigBytes = SkinRig::encode(spec.hierarchy);
  const auto rig = SkinRig::decode(rigBytes);
  require(rig.fingerprint == SkinRig::fingerprint(spec.hierarchy), "rig fingerprint");
  require(rig.bind.size() == count && rig.inverseBind.size() == count, "bind matrix count");
  auto bytes = SkinBlock::encode(spec.mesh, rig.fingerprint, count, true);
  auto block = SkinBlock::decode(bytes, rig.fingerprint, count);
  require(block.skins.size() == spec.mesh.meshes.size(), "prepared skin count");
  for(size_t i = 0; i < block.skins.size(); ++i) {
    const auto& skin = block.skins[i];
    const PackedMesh original(spec.mesh.meshes[i], true);
    require(skin.indices == original.indices && skin.indices8 == original.indices8, "skin indices");
    require(skin.meshletBounds.size() == original.meshletBounds.size(), "skin meshlet count");
    for(size_t j = 0; j < skin.meshletBounds.size(); ++j)
      require(vec3BitsEqual(skin.meshletBounds[j].pos, original.meshletBounds[j].pos) &&
              floatBitsEqual(skin.meshletBounds[j].r, original.meshletBounds[j].r), "skin meshlet bounds");
    require(skin.verticesId == original.verticesId && skin.verticesId.size() == skin.verticesA.size(),
            "logical vertex map including seams");
    for(size_t j = 0; j < skin.verticesId.size(); ++j) {
      const auto id = skin.verticesId[j];
      if(id == UINT32_MAX)
        continue;
      require(id < spec.mesh.meshes[i].weights.size(), "logical source index");
      const auto& w = spec.mesh.meshes[i].weights[id].front();
      const auto& v = skin.verticesA[j];
      require(w.node_index == v.boneId[0] && std::abs(w.weight - v.weights[0]) <= 1.e-6f &&
              w.position.x == v.pos[0][0] && w.position.y == v.pos[0][1] && w.position.z == v.pos[0][2],
              "logical source influence");
      }
    }

  BaselineProtoMesh base;
  base.buildFromModel(&spec.mesh, std::make_unique<Skeleton>(spec.hierarchy, nullptr, "HUM.MDH"), "HUM.MDL", true);
  ProtoMesh cooked(std::move(block), std::make_unique<Skeleton>(rig, nullptr, "HUM.MDH"), "HUM.MDL");
  for(const auto& skin : cooked.skined)
    require(skin.rigFingerprint == rig.fingerprint, "published rig identity");
  checkProtoMeshParity(cooked, base, "prepared skin, attachments and hit zones");
  for(size_t i = 0; i < SkeletonProfile::RoleCount; ++i)
    require(cooked.skeleton->findRole(BoneRole(i)) == base.skeleton->findRole(BoneRole(i)), "bone role");
  const auto identity = Tempest::Matrix4x4::mkIdentity();
  for(size_t i = 0; i < count; ++i) {
    require(cooked.skeleton->findNode(spec.hierarchy.nodes[i].name) == i, "prepared bone lookup");
    require(mat4BitsEqual(cooked.skeleton->tr[i], base.skeleton->tr[i]), "bind pose");
    auto product = rig.bind[i];
    product.mul(rig.inverseBind[i]);
    for(size_t j = 0; j < 16; ++j)
      require(std::abs(product.data()[j] - identity.data()[j]) <= 1.e-4f, "inverse bind pose");
    }
  for(size_t i = 0; i < 2; ++i) {
    require(vec3BitsEqual(cooked.bbox()[i], base.skeleton->bbox[i]), "model bounds");
    require(vec3BitsEqual(cooked.skeleton->bboxCol[i], base.skeleton->bboxCol[i]), "collision bounds");
    }

  ProtoMesh source(spec.mesh, std::make_unique<Skeleton>(spec.hierarchy, nullptr, "HUM.MDH"), "HUM.MDL", true);
  for(float angle : {0.f, 35.f, -70.f}) {
    auto pose = [&](ProtoMesh& model) {
      auto& transforms = model.skeleton->tr;
      transforms[1].rotateOY(angle);
      transforms[2].translate(0.f, angle, 0.f);
      std::vector<Tempest::Vec3> points;
      model.appendItemVertices(points);
      Tempest::Vec3 low;
      require(model.minSkinnedVertex(transforms.data(), count, identity, 0.5f, low), "posed support point");
      points.push_back(low);
      return points;
      };
    const auto actual = pose(cooked);
    const auto expected = pose(source);
    require(actual.size() == expected.size() && actual.size() > 1, "posed point count");
    for(size_t j = 0; j < expected.size(); ++j)
      require(vec3BitsEqual(actual[j], expected[j]), "posed attachment and weighted skin geometry");
    }

  auto reject = [](auto action, const char* message) {
    try { action(); }
    catch(const std::runtime_error&) { return; }
    require(false, message);
    };
  spec.hierarchy.nodes[1].name = "OTHER_HAND";
  const auto otherRig = SkinRig::fingerprint(spec.hierarchy);
  reject([&] { SkinBlock::decode(bytes, otherRig, count); }, "wrong rig with matching palette size");
  reject([&] { SkinBlock::decode(bytes, rig.fingerprint, count - 1); }, "bone outside palette");
  const auto standalone = SkinBlock::encode(spec.mesh, {}, count);
  ProtoMesh body(SkinBlock::decode(standalone, {}, count), nullptr, "BODY.MDM");
  Skeleton other(spec.hierarchy, nullptr, "OTHER.MDH");
  require(!cooked.fitsSkin(other) && cooked.fitsSkin(*cooked.skeleton), "bound rig identity");
  require(body.fitsSkin(other), "deferred binding");
  other.nodes.pop_back();
  require(!body.fitsSkin(other) && body.fitsSkin(*cooked.skeleton), "rebind standalone skin");
  BaselineProtoMesh detached;
  detached.buildFromModel(&spec.mesh, nullptr, "BODY.MDM", false);
  checkProtoMeshParity(body, detached, "standalone skin awaiting a skeleton");
  spec.hierarchy.nodes[1].parent_index = 3;
  reject([&] { SkinRig::encode(spec.hierarchy); }, "cyclic hierarchy");
  weights.push_back({0.1f, point, 4});
  reject([&] { SkinBlock::encode(spec.mesh, rig.fingerprint, count); }, "too many influences");
  weights.pop_back();
  weights[0].weight = std::numeric_limits<float>::quiet_NaN();
  reject([&] { SkinBlock::encode(spec.mesh, rig.fingerprint, count); }, "non-finite weight");
  bytes.pop_back();
  rigBytes.pop_back();
  reject([&] { SkinBlock::decode(bytes, rig.fingerprint, count); }, "truncated skin");
  reject([&] { SkinRig::decode(rigBytes); }, "truncated rig");
  }

void testConstructorAndHelperParity() {
  // 1) Small rig (attach <= 8) via (ModelHierarchy, ModelMesh, ...) and (ModelMesh, ...)
  {
    const RigSpec rig = buildSyntheticRig(12u, 6u, 1u, true);

    auto skOpt1  = std::make_unique<Skeleton>(rig.hierarchy, nullptr, "SMALL_RIG.MDH");
    auto skBase1 = std::make_unique<Skeleton>(rig.hierarchy, nullptr, "SMALL_RIG.MDH");
    ProtoMesh         opt1(rig.hierarchy, rig.mesh, std::move(skOpt1), "SMALL_HUM.MDL", false);
    BaselineProtoMesh base1;
    base1.buildFromModel(&rig.mesh, std::move(skBase1), "SMALL_HUM.MDL", false);
    checkProtoMeshParity(opt1, base1, "small rig (ModelHierarchy, ModelMesh)");

    // Verify multi-node shared attachment copied without moving attachPoints
    require(opt1.nodes[2].attachId == 1u && opt1.nodes[3].attachId == 1u, "shared nodes must share attachId=1");
    require(!opt1.attachPoints[1].empty(), "attachPoints[1] must remain intact after multi-node copy");
    require(opt1.nodePoints[2].size() >= opt1.attachPoints[1].size(),
            "nodePoints[2] must retain copied attachPoints[1] prefix alongside skin points");
    require(opt1.nodePoints[3].size() >= opt1.attachPoints[1].size(),
            "nodePoints[3] must retain copied attachPoints[1] prefix alongside skin points");
    for(size_t p = 0; p < opt1.attachPoints[1].size(); ++p) {
      require(vec3BitsEqual(opt1.nodePoints[2][p], opt1.attachPoints[1][p]),
              "nodePoints[2] prefix must match attachPoints[1]");
      require(vec3BitsEqual(opt1.nodePoints[3][p], opt1.attachPoints[1][p]),
              "nodePoints[3] prefix must match attachPoints[1]");
      }
    // Verify rigid-only (numSkins = 0) exact nodePoints == attachPoints equality
    {
      const RigSpec rigidRig = buildSyntheticRig(12u, 6u, 0u, true);
      auto skRigidOpt  = std::make_unique<Skeleton>(rigidRig.hierarchy, nullptr, "RIGID_RIG.MDH");
      auto skRigidBase = std::make_unique<Skeleton>(rigidRig.hierarchy, nullptr, "RIGID_RIG.MDH");
      ProtoMesh         optRigid(rigidRig.hierarchy, rigidRig.mesh, std::move(skRigidOpt), "RIGID_HUM.MDL", false);
      BaselineProtoMesh baseRigid;
      baseRigid.buildFromModel(&rigidRig.mesh, std::move(skRigidBase), "RIGID_HUM.MDL", false);
      checkProtoMeshParity(optRigid, baseRigid, "rigid-only rig (ModelHierarchy, ModelMesh)");
      require(!optRigid.attachPoints[1].empty(), "rigid attachPoints[1] must be non-empty");
      require(optRigid.nodePoints[2].size() == optRigid.attachPoints[1].size(),
              "rigid nodePoints[2] must match attachPoints[1] size exactly");
      require(optRigid.nodePoints[3].size() == optRigid.attachPoints[1].size(),
              "rigid nodePoints[3] must match attachPoints[1] size exactly");
      for(size_t p = 0; p < optRigid.attachPoints[1].size(); ++p) {
        require(vec3BitsEqual(optRigid.nodePoints[2][p], optRigid.attachPoints[1][p]),
                "rigid nodePoints[2] must match attachPoints[1] bit-for-bit");
        require(vec3BitsEqual(optRigid.nodePoints[3][p], optRigid.attachPoints[1][p]),
                "rigid nodePoints[3] must match attachPoints[1] bit-for-bit");
        }
    }
    // Verify duplicate attachment first-match (a=2 won over a=3)
    require(opt1.attach[2].hasNode && !opt1.attach[3].hasNode, "duplicate attachment first-match hasNode");
    // Verify empty-name match (node 1 -> attach 0)
    require(opt1.nodes[1].attachId == 0u && opt1.attach[0].hasNode, "empty-name attachment must match empty-name node");
    // Verify unattached !hasNode preserves attachPoints
    require(!opt1.attach[4].hasNode && !opt1.attachPoints[4].empty(), "unattached !hasNode must preserve attachPoints");
    // Verify ZS_POS* -> pos
    require(opt1.pos.size() == 2u && opt1.pos[0].name == "ZS_POS_RIGHTHAND" && opt1.pos[1].name == "ZS_POS_HEAD",
            "ZS_POS* must populate pos");

    auto skOpt2  = std::make_unique<Skeleton>(rig.hierarchy, nullptr, "SMALL_RIG.MDH");
    auto skBase2 = std::make_unique<Skeleton>(rig.hierarchy, nullptr, "SMALL_RIG.MDH");
    ProtoMesh         opt2(rig.mesh, std::move(skOpt2), "SMALL_MESH.MDM", true);
    BaselineProtoMesh base2;
    base2.buildFromModel(&rig.mesh, std::move(skBase2), "SMALL_MESH.MDM", true);
    checkProtoMeshParity(opt2, base2, "small rig (ModelMesh, explicitAlphaTest=true)");
  }

  // 2) Large rig (attach = 48, nodes = 96, multiple skins + edge cases)
  {
    const RigSpec rig = buildSyntheticRig(96u, 48u, 3u, true);

    auto skOpt  = std::make_unique<Skeleton>(rig.hierarchy, nullptr, "LARGE_RIG.MDH");
    auto skBase = std::make_unique<Skeleton>(rig.hierarchy, nullptr, "LARGE_RIG.MDH");
    ProtoMesh         opt(rig.hierarchy, rig.mesh, std::move(skOpt), "LARGE_ARMOR.MDL", false);
    BaselineProtoMesh base;
    base.buildFromModel(&rig.mesh, std::move(skBase), "LARGE_ARMOR.MDL", false);
    checkProtoMeshParity(opt, base, "large rig (96 nodes, 48 attachments, 3 skins)");

    auto skOptM  = std::make_unique<Skeleton>(rig.hierarchy, nullptr, "LARGE_RIG.MDH");
    auto skBaseM = std::make_unique<Skeleton>(rig.hierarchy, nullptr, "LARGE_RIG.MDH");
    ProtoMesh         optM(rig.mesh, std::move(skOptM), "LARGE_ARMOR.MDM", false);
    BaselineProtoMesh baseM;
    baseM.buildFromModel(&rig.mesh, std::move(skBaseM), "LARGE_ARMOR.MDM", false);
    checkProtoMeshParity(optM, baseM, "large rig ModelMesh-only (96 nodes, 48 attachments)");
  }

  // 3) ModelHierarchy-only constructor + nullptr skeleton
  {
    const RigSpec rig = buildSyntheticRig(16u, 0u, 0u, true);
    auto skOpt  = std::make_unique<Skeleton>(rig.hierarchy, nullptr, "HIER_ONLY.MDH");
    auto skBase = std::make_unique<Skeleton>(rig.hierarchy, nullptr, "HIER_ONLY.MDH");
    ProtoMesh         opt(rig.hierarchy, std::move(skOpt), "HIER_ONLY.MDH");
    BaselineProtoMesh base;
    base.buildFromModel(nullptr, std::move(skBase), "HIER_ONLY.MDH", false);
    checkProtoMeshParity(opt, base, "ModelHierarchy-only constructor");

    ProtoMesh         optNull(rig.hierarchy, rig.mesh, nullptr, "NULL_SKEL.MDL", false);
    BaselineProtoMesh baseNull;
    baseNull.buildFromModel(&rig.mesh, nullptr, "NULL_SKEL.MDL", false);
    checkProtoMeshParity(optNull, baseNull, "nullptr skeleton with ModelMesh");
  }

  // 4) Degenerate triangles, meshlet padding, duplicate & OOB indices in hullVerticesOf and shapeOfSkin
  {
    const asset::StaticMesh sm = makeStaticMesh(16u, 1u, true, 1.f);
    PackedMesh hullOpt(sm, PackedMesh::PK_Visual);
    // Inject degenerate triangles and out-of-bounds indices into the packed mesh
    const uint32_t oob = static_cast<uint32_t>(hullOpt.vertices.size() + 7u);
    hullOpt.indices.push_back(0u);
    hullOpt.indices.push_back(0u);
    hullOpt.indices.push_back(1u); // degenerate
    hullOpt.indices.push_back(1u);
    hullOpt.indices.push_back(oob);
    hullOpt.indices.push_back(2u); // OOB vertex index inside valid triangle
    PackedMesh hullBase = hullOpt;

    ProtoMesh optHull(std::move(hullOpt), "HULL_OOB.3DS", true);
    const std::vector<Tempest::Vec3> baseHull = baselineHullVerticesOf(hullBase);
    require(optHull.attach[0].hullVertices.size() == baseHull.size(), "hullVertices OOB/degenerate size");
    for(size_t i = 0; i < baseHull.size(); ++i)
      require(vec3BitsEqual(optHull.attach[0].hullVertices[i], baseHull[i]), "hullVertices OOB/degenerate bits");

    const asset::SoftSkinMesh skinAsset = makeSoftSkinMesh(24u, 8u, 1u, true);
    PackedMesh skinPkg(skinAsset);
    // Append duplicate indices, OOB indices, and a vertex pointing at a bone beyond initial nodePoints.size()
    skinPkg.indices.push_back(0u);
    skinPkg.indices.push_back(static_cast<uint32_t>(skinPkg.verticesA.size() + 5u));
    skinPkg.indices.push_back(2u);
    Resources::VertexA extraV = skinPkg.verticesA[0];
    extraV.boneId[0]  = 19u;
    extraV.weights[0] = 1.0f;
    extraV.weights[1] = extraV.weights[2] = extraV.weights[3] = 0.f;
    skinPkg.verticesA.push_back(extraV);
    skinPkg.indices.push_back(static_cast<uint32_t>(skinPkg.verticesA.size() - 1u));

    ProtoMesh         optSkin(asset::ModelHierarchy{}, nullptr, "SKIN_TEST.MDL");
    BaselineProtoMesh baseSkin;
    ProtoMeshContractAccess::shapeOfSkin(optSkin, skinPkg);
    baseSkin.shapeOfSkin(skinPkg);

    require(optSkin.skinVertexData().size() == baseSkin.skinVertices.size(), "shapeOfSkin skinVertices size");
    for(size_t i = 0; i < baseSkin.skinVertices.size(); ++i)
      require(vertexABitsEqual(optSkin.skinVertexData()[i], baseSkin.skinVertices[i]),
              "shapeOfSkin skinVertices bits");
    require(optSkin.nodePoints.size() == baseSkin.nodePoints.size(), "shapeOfSkin nodePoints size");
    for(size_t b = 0; b < baseSkin.nodePoints.size(); ++b) {
      require(optSkin.nodePoints[b].size() == baseSkin.nodePoints[b].size(), "shapeOfSkin nodePoints[b] size");
      for(size_t j = 0; j < baseSkin.nodePoints[b].size(); ++j)
        require(vec3BitsEqual(optSkin.nodePoints[b][j], baseSkin.nodePoints[b][j]),
                "shapeOfSkin nodePoints[b][j] bits");
      }
  }
  }

// ============================================================================
// Section 4: ScopedAllocCounter Zero-Alloc & Single-Alloc Invariants
// ============================================================================

void testScopedAllocInvariants() {
  if(!kCanCountAllocs)
    return;

  // 1) Pre-reserved remapId + samples with VertIdIndex across M = 64 animations: 0 allocs
  {
    constexpr size_t V = 8192u;
    constexpr size_t M = 64u;
    std::vector<uint32_t> vertId(V, uint32_t(-1));
    for(size_t i = 0; i < V; ++i)
      if((i % 64u) < 56u)
        vertId[i] = static_cast<uint32_t>((i / 64u) * 56u + (i % 64u));

    std::vector<asset::MorphAnimation> aniList;
    aniList.reserve(M);
    size_t maxSamples = 0;
    for(size_t m = 0; m < M; ++m) {
      std::vector<uint32_t> verts(2000u);
      for(size_t k = 0; k < verts.size(); ++k)
        verts[k] = (k == 10u || k == 500u) ? uint32_t(-1) : static_cast<uint32_t>((k * 3u + m) % 7000u);
      aniList.push_back(makeMorphAnim("ALLOC_ANI_" + std::to_string(m), 2u, std::move(verts)));
      maxSamples = std::max(maxSamples, aniList.back().samples.size());
      }

    const ProtoMeshContractAccess::VertIdIndex vertIndex(vertId);
    std::vector<int32_t>       remapId;
    std::vector<Tempest::Vec4> samples;
    remapId.reserve(((vertId.size() + 3u) / 4u) * 4u);
    samples.reserve(maxSamples);

    uint64_t allocCnt = 0, allocBytes = 0;
    size_t   idOffset = 0;
    {
      ScopedAllocCounter counter(allocCnt, allocBytes);
      for(size_t m = 0; m < M; ++m) {
        ProtoMeshContractAccess::remap(aniList[m], vertId, vertIndex, remapId, samples, idOffset);
        idOffset += samples.size();
        doNotOptimize(remapId.data());
        doNotOptimize(samples.data());
        }
    }
    require(allocCnt == 0 && allocBytes == 0,
            "pre-reserved VertIdIndex + remap across M=64 animations must perform 0 heap allocations");

    // Shrinking from larger pre-populated remapId/samples down to smaller non-empty and empty calls: 0 allocs
    {
      const std::vector<uint32_t> vertIdSmall = {1u, 3u, 5u, uint32_t(-1), 7u};
      const std::vector<uint32_t> vertIdEmpty{};
      const ProtoMeshContractAccess::VertIdIndex idxSmall(vertIdSmall);
      const ProtoMeshContractAccess::VertIdIndex idxEmpty(vertIdEmpty);
      const asset::MorphAnimation aSmall = makeMorphAnim("SHRINK_SMALL", 1u, {3u, 7u});
      asset::MorphAnimation       aEmpty{};
      aEmpty.name        = "SHRINK_EMPTY";
      aEmpty.frame_count = 0u;

      std::vector<int32_t>       baseSmallRemap, baseEmptyRemap;
      std::vector<Tempest::Vec4> baseSmallSamples, baseEmptySamples;
      baselineRemap(aSmall, vertIdSmall, baseSmallRemap, baseSmallSamples, 4u);
      baselineRemap(aEmpty, vertIdEmpty, baseEmptyRemap, baseEmptySamples, 0u);

      uint64_t shrinkAllocs = 0, shrinkBytes = 0;
      {
        ScopedAllocCounter sc(shrinkAllocs, shrinkBytes);
        ProtoMeshContractAccess::remap(aSmall, vertIdSmall, idxSmall, remapId, samples, 4u);
        require(remapId.size() == baseSmallRemap.size() && samples.size() == baseSmallSamples.size(),
                "shrunk non-empty remap size mismatch");
        for(size_t i = 0; i < baseSmallRemap.size(); ++i)
          require(remapId[i] == baseSmallRemap[i], "shrunk non-empty remapId mismatch");
        for(size_t i = 0; i < baseSmallSamples.size(); ++i)
          require(vec4BitsEqual(samples[i], baseSmallSamples[i]), "shrunk non-empty samples mismatch");

        ProtoMeshContractAccess::remap(aEmpty, vertIdEmpty, idxEmpty, remapId, samples, 0u);
        require(remapId.empty() && samples.empty(), "shrunk empty remap must be empty");
      }
      require(shrinkAllocs == 0 && shrinkBytes == 0,
              "shrinking pre-reserved remapId and samples must perform 0 heap allocations");
    }
  }

  // 2) shapeOfAttach(std::move(pt)) with empty nodes: 0 allocs
  {
    ProtoMesh emptyPm(asset::ModelHierarchy{}, nullptr, "EMPTY_SHAPE.MDH");
    require(emptyPm.nodes.empty(), "emptyPm.nodes must be empty");

    std::vector<std::vector<Tempest::Vec3>> pt(48u);
    for(size_t k = 0; k < pt.size(); ++k)
      pt[k].assign(50u, Tempest::Vec3(1.f, 2.f, 3.f));

    uint64_t allocCnt = 0, allocBytes = 0;
    {
      ScopedAllocCounter counter(allocCnt, allocBytes);
      ProtoMeshContractAccess::shapeOfAttach(emptyPm, std::move(pt));
    }
    require(allocCnt == 0 && allocBytes == 0,
            "shapeOfAttach(std::move(pt)) with empty nodes must perform 0 heap allocations");
    require(emptyPm.attachPoints.size() == 48u && emptyPm.attachPoints[0].size() == 50u,
            "shapeOfAttach move must transfer all attachment point vectors");
  }

  // 3) bindAttachIds(nodes, attach, skeleton) allocation counts
  {
    const RigSpec rig = buildSyntheticRig(96u, 48u, 0u, true);
    const Skeleton skel(rig.hierarchy, nullptr, "BIND_ALLOC.MDH");

    std::vector<ProtoMesh::Attach> attach;
    attach.reserve(48u);
    for(const auto& entry : rig.mesh.attachments) {
      attach.emplace_back(Material{}, std::vector<Resources::Vertex>{}, std::vector<uint32_t>{});
      attach.back().name = entry.first;
      }

    auto makeNodes = [&](size_t count) {
      std::vector<ProtoMesh::Node> out(count);
      for(size_t i = 0; i < count; ++i) {
        out[i].parentId  = skel.nodes[i].parent;
        out[i].transform = skel.nodes[i].tr;
        out[i].attachId  = size_t(-1);
        }
      return out;
      };

    // Case A: skeleton == nullptr -> 0 allocs
    {
      auto nodes = makeNodes(96u);
      uint64_t cnt = 0, bytes = 0;
      {
        ScopedAllocCounter c(cnt, bytes);
        ProtoMeshContractAccess::bindAttachIds(nodes, attach, nullptr);
      }
      require(cnt == 0 && bytes == 0, "bindAttachIds(nullptr) must perform 0 heap allocations");
    }

    // Case B: attach.size() <= 8 -> 0 allocs
    {
      std::vector<ProtoMesh::Attach> smallAttach;
      smallAttach.reserve(8u);
      for(size_t i = 0; i < 8u; ++i) {
        smallAttach.emplace_back(Material{}, std::vector<Resources::Vertex>{}, std::vector<uint32_t>{});
        smallAttach.back().name = attach[i].name;
        }
      auto nodes = makeNodes(96u);
      uint64_t cnt = 0, bytes = 0;
      {
        ScopedAllocCounter c(cnt, bytes);
        ProtoMeshContractAccess::bindAttachIds(nodes, smallAttach, &skel);
      }
      require(cnt == 0 && bytes == 0, "bindAttachIds with attach.size() <= 8 must perform 0 heap allocations");
    }

    // Case C: nodes.size() <= 4 -> 0 allocs
    {
      auto nodes = makeNodes(4u);
      uint64_t cnt = 0, bytes = 0;
      {
        ScopedAllocCounter c(cnt, bytes);
        ProtoMeshContractAccess::bindAttachIds(nodes, attach, &skel);
      }
      require(cnt == 0 && bytes == 0, "bindAttachIds with nodes.size() <= 4 must perform 0 heap allocations");
    }

    // Case D: attach.size() > 8 && nodes.size() > 4 -> exactly 1 alloc (flat open-addressed table)
    {
      auto nodes = makeNodes(96u);
      uint64_t cnt = 0, bytes = 0;
      {
        ScopedAllocCounter c(cnt, bytes);
        ProtoMeshContractAccess::bindAttachIds(nodes, attach, &skel);
      }
      require(cnt == 1 && bytes > 0,
              "bindAttachIds with attach.size() > 8 && nodes.size() > 4 must perform exactly 1 heap allocation");
      require(nodes[1].attachId == 0u && nodes[2].attachId == 1u && nodes[3].attachId == 1u,
              "bindAttachIds hash table must preserve empty-name and shared-node matches");
    }

    // Case E: exact threshold boundary (9,5)=1 alloc (cap=32) vs (9,4)=0 allocs vs (8,5)=0 allocs
    {
      struct SlotMirror final {
        std::string_view name;
        size_t           attachId = size_t(-1);
        };
      std::vector<ProtoMesh::Attach> attach9;
      attach9.reserve(9u);
      for(size_t i = 0; i < 9u; ++i) {
        attach9.emplace_back(Material{}, std::vector<Resources::Vertex>{}, std::vector<uint32_t>{});
        attach9.back().name = attach[i].name;
        }
      std::vector<ProtoMesh::Attach> attach8;
      attach8.reserve(8u);
      for(size_t i = 0; i < 8u; ++i) {
        attach8.emplace_back(Material{}, std::vector<Resources::Vertex>{}, std::vector<uint32_t>{});
        attach8.back().name = attach[i].name;
        }

      auto nodes5 = makeNodes(5u);
      uint64_t c95 = 0, b95 = 0;
      {
        ScopedAllocCounter c(c95, b95);
        ProtoMeshContractAccess::bindAttachIds(nodes5, attach9, &skel);
      }
      require(c95 == 1 && b95 == 32u * sizeof(SlotMirror),
              "bindAttachIds(attach=9, nodes=5) must allocate exactly 1 flat table of cap=32");

      auto nodes4 = makeNodes(4u);
      uint64_t c94 = 0, b94 = 0;
      {
        ScopedAllocCounter c(c94, b94);
        ProtoMeshContractAccess::bindAttachIds(nodes4, attach9, &skel);
      }
      require(c94 == 0 && b94 == 0, "bindAttachIds(attach=9, nodes=4) must perform 0 heap allocations");

      auto nodes5b = makeNodes(5u);
      uint64_t c85 = 0, b85 = 0;
      {
        ScopedAllocCounter c(c85, b85);
        ProtoMeshContractAccess::bindAttachIds(nodes5b, attach8, &skel);
      }
      require(c85 == 0 && b85 == 0, "bindAttachIds(attach=8, nodes=5) must perform 0 heap allocations");
    }

    // Case F: nodes.size() != skeleton->nodes.size() (< and >) on both linear and hash paths
    {
      auto checkBindMatchesBaseline = [&](size_t nodeCount, size_t attachCount, const char* label) {
        std::vector<ProtoMesh::Attach> subAttach;
        subAttach.reserve(attachCount);
        for(size_t i = 0; i < attachCount; ++i) {
          subAttach.emplace_back(Material{}, std::vector<Resources::Vertex>{}, std::vector<uint32_t>{});
          subAttach.back().name = attach[i].name;
          }
        std::vector<ProtoMesh::Node> optNodes(nodeCount);
        for(size_t i = 0; i < nodeCount; ++i)
          optNodes[i].attachId = size_t(-1);
        ProtoMeshContractAccess::bindAttachIds(optNodes, subAttach, &skel);

        const size_t nCount = std::min(nodeCount, skel.nodes.size());
        for(size_t i = 0; i < nodeCount; ++i) {
          size_t expected = size_t(-1);
          if(i < nCount) {
            for(size_t r = 0; r < subAttach.size(); ++r)
              if(subAttach[r].name == skel.nodes[i].name) {
                expected = r;
                break;
                }
            }
          require(optNodes[i].attachId == expected, label);
          }
        };

      checkBindMatchesBaseline(12u, 6u,  "linear nodes < skel.nodes");
      checkBindMatchesBaseline(120u, 6u, "linear nodes > skel.nodes");
      checkBindMatchesBaseline(12u, 16u, "hash nodes < skel.nodes");
      checkBindMatchesBaseline(120u, 16u, "hash nodes > skel.nodes");
    }

    // Case G: 16 colliding hash keys (identical hash & 31u) with duplicate attachment name
    {
      std::vector<std::string> collidingKeys;
      collidingKeys.reserve(16u); // 15 matched/dup keys + 1 unmatched colliding key
      const std::hash<std::string_view> hasher;
      for(uint32_t k = 0; collidingKeys.size() < 16u; ++k) {
        std::string candidate = "COL_" + std::to_string(k);
        if((hasher(candidate) & 31u) == 0u)
          collidingKeys.push_back(std::move(candidate));
        }

      asset::ModelHierarchy colHier;
      colHier.bbox = {{-10.f, 0.f, -10.f}, {10.f, 10.f, 10.f}};
      colHier.nodes.reserve(16u);
      for(size_t i = 0; i < 16u; ++i) {
        asset::ModelHierarchyNode n{};
        n.parent_index = (i == 0u) ? int16_t(-1) : int16_t(0);
        n.name         = collidingKeys[i];
        n.transform    = makeTranslationMat4(0.f, 0.f, 0.f);
        colHier.nodes.push_back(std::move(n));
        }
      const Skeleton colSkel(colHier, nullptr, "COL_SKEL.MDH");

      std::vector<ProtoMesh::Attach> colAttach;
      colAttach.reserve(16u);
      for(size_t i = 0; i < 15u; ++i) {
        colAttach.emplace_back(Material{}, std::vector<Resources::Vertex>{}, std::vector<uint32_t>{});
        colAttach.back().name = collidingKeys[i];
        }
      // 16th entry duplicates key 3 so all 16 entries collide into bucket 0 on cap=32
      colAttach.emplace_back(Material{}, std::vector<Resources::Vertex>{}, std::vector<uint32_t>{});
      colAttach.back().name = collidingKeys[3];

      std::vector<ProtoMesh::Node> colNodes(colSkel.nodes.size());
      for(size_t i = 0; i < colNodes.size(); ++i)
        colNodes[i].attachId = size_t(-1);

      uint64_t cnt = 0, bytes = 0;
      {
        ScopedAllocCounter c(cnt, bytes);
        ProtoMeshContractAccess::bindAttachIds(colNodes, colAttach, &colSkel);
      }
      require(cnt == 1, "16 colliding attachments must allocate 1 flat hash table");
      for(size_t i = 0; i < 15u; ++i)
        require(colNodes[i].attachId == i, "colliding hash keys must preserve exact first-match attachId");
      require(colNodes[15].attachId == size_t(-1),
              "unmatched colliding hash key must remain size_t(-1) across full probe chain");
    }
  }
  }

// ============================================================================
// Section 5: Paired A/B/B/A Microbenchmark Suite
// ============================================================================

struct BenchStats final {
  double p50Us = 0.0;
  double p95Us = 0.0;
  };

BenchStats computeStatsUs(std::vector<double> samplesUs) {
  std::sort(samplesUs.begin(), samplesUs.end());
  const size_t n = samplesUs.size();
  const auto atPct = [&](double p) -> double {
    if(n == 0)
      return 0.0;
    const double idx = p * double(n - 1);
    const size_t lo  = size_t(idx);
    const size_t hi  = std::min(lo + 1u, n - 1u);
    const double f   = idx - double(lo);
    return samplesUs[lo] * (1.0 - f) + samplesUs[hi] * f;
    };
  return {atPct(0.50), atPct(0.95)};
  }

template <class BeforeFn, class BeforePrep, class AfterFn, class AfterPrep>
void runPairedBench(const char* name,
                    size_t      warmup,
                    size_t      rounds,
                    BeforeFn&&  beforeFn,
                    BeforePrep&& beforePrep,
                    AfterFn&&   afterFn,
                    AfterPrep&& afterPrep) {
  for(size_t w = 0; w < warmup; ++w) {
    beforePrep();
    doNotOptimize(beforeFn());
    afterPrep();
    doNotOptimize(afterFn());
    }

  uint64_t beforeAllocs = 0, beforeBytes = 0;
  uint64_t afterAllocs  = 0, afterBytes  = 0;

  beforePrep();
  {
    ScopedAllocCounter c(beforeAllocs, beforeBytes);
    doNotOptimize(beforeFn());
  }
  afterPrep();
  {
    ScopedAllocCounter c(afterAllocs, afterBytes);
    doNotOptimize(afterFn());
  }

  std::vector<double> beforeUs(rounds * 2u);
  std::vector<double> afterUs(rounds * 2u);
  for(size_t r = 0; r < rounds; ++r) {
    // Interleaved A/B/B/A round
    beforePrep();
    beforeUs[2u * r + 0u] = beforeFn();
    afterPrep();
    afterUs[2u * r + 0u]  = afterFn();
    afterPrep();
    afterUs[2u * r + 1u]  = afterFn();
    beforePrep();
    beforeUs[2u * r + 1u] = beforeFn();
    }

  const BenchStats sb = computeStatsUs(std::move(beforeUs));
  const BenchStats sa = computeStatsUs(std::move(afterUs));
  const double speedup = sa.p50Us > 0.0 ? (sb.p50Us / sa.p50Us) : 0.0;

  std::printf("[bench %-18s] before p50=%9.2f us (p95=%9.2f us, allocs=%llu, %llu B) | "
              "after p50=%9.2f us (p95=%9.2f us, allocs=%llu, %llu B) | speedup=%.2fx\n",
              name,
              sb.p50Us, sb.p95Us,
              static_cast<unsigned long long>(beforeAllocs),
              static_cast<unsigned long long>(beforeBytes),
              sa.p50Us, sa.p95Us,
              static_cast<unsigned long long>(afterAllocs),
              static_cast<unsigned long long>(afterBytes),
              speedup);
  std::fflush(stdout);
  }

void runMicrobenchmarks() {
  // 1) remap_batch: V = 8192 (with meshlet padding), A = 2000, M = 64 animations
  {
    constexpr size_t V = 8192u;
    constexpr size_t A = 2000u;
    constexpr size_t M = 64u;
    std::vector<uint32_t> vertId(V, uint32_t(-1));
    for(size_t i = 0; i < V; ++i)
      if((i % 64u) < 56u)
        vertId[i] = static_cast<uint32_t>((i / 64u) * 56u + (i % 64u));

    std::vector<asset::MorphAnimation> aniList;
    aniList.reserve(M);
    size_t maxSamples = 0;
    for(size_t m = 0; m < M; ++m) {
      std::vector<uint32_t> verts(A);
      for(size_t k = 0; k < A; ++k)
        verts[k] = static_cast<uint32_t>((k * 7u + m * 13u) % 7168u);
      aniList.push_back(makeMorphAnim("BENCH_RB_" + std::to_string(m), 1u, std::move(verts)));
      maxSamples = std::max(maxSamples, aniList.back().samples.size());
      }

    std::vector<int32_t>       baseRemap, optRemap;
    std::vector<Tempest::Vec4> baseSamples, optSamples;
    volatile int64_t           sink = 0;

    runPairedBench(
      "remap_batch",
      1u, 3u,
      [&]() -> double {
        baseRemap.clear();
        baseSamples.clear();
        std::vector<int32_t>().swap(baseRemap);
        std::vector<Tempest::Vec4>().swap(baseSamples);
        const auto t0 = Clock::now();
        std::atomic_signal_fence(std::memory_order_acq_rel);
        size_t off = 0;
        for(size_t m = 0; m < M; ++m) {
          baselineRemap(aniList[m], vertId, baseRemap, baseSamples, off);
          off += baseSamples.size();
          sink = baseRemap[0] + int64_t(baseSamples.size());
          }
        std::atomic_signal_fence(std::memory_order_acq_rel);
        const auto t1 = Clock::now();
        return std::chrono::duration<double, std::micro>(t1 - t0).count();
        },
      []() {},
      [&]() -> double {
        optRemap.clear();
        optSamples.clear();
        std::vector<int32_t>().swap(optRemap);
        std::vector<Tempest::Vec4>().swap(optSamples);
        const auto t0 = Clock::now();
        std::atomic_signal_fence(std::memory_order_acq_rel);
        const ProtoMeshContractAccess::VertIdIndex idx(vertId);
        optRemap.reserve(((vertId.size() + 3u) / 4u) * 4u);
        optSamples.reserve(maxSamples);
        size_t off = 0;
        for(size_t m = 0; m < M; ++m) {
          ProtoMeshContractAccess::remap(aniList[m], vertId, idx, optRemap, optSamples, off);
          off += optSamples.size();
          sink = optRemap[0] + int64_t(optSamples.size());
          }
        std::atomic_signal_fence(std::memory_order_acq_rel);
        const auto t1 = Clock::now();
        return std::chrono::duration<double, std::micro>(t1 - t0).count();
        },
      []() {});
    doNotOptimize(sink);
  }

  // 2) morph_ctor: full ProtoMesh(PackedMesh&&, aniList, fname) (V ~ 4096, M = 48)
  {
    const asset::StaticMesh sm = makeStaticMesh(3600u, 1u, true, 0.f);
    const PackedMesh pmTpl(sm, PackedMesh::PK_VisualMorph);
    std::vector<asset::MorphAnimation> aniList;
    constexpr size_t M = 48u;
    aniList.reserve(M);
    for(size_t m = 0; m < M; ++m) {
      std::vector<uint32_t> verts(1200u);
      for(size_t k = 0; k < verts.size(); ++k)
        verts[k] = static_cast<uint32_t>((k * 3u + m * 5u) % 3600u);
      aniList.push_back(makeMorphAnim("BENCH_MC_" + std::to_string(m), 1u, std::move(verts)));
      }

    PackedMesh        pmWork(sm, PackedMesh::PK_VisualMorph);
    volatile size_t   sink = 0;

    runPairedBench(
      "morph_ctor",
      1u, 3u,
      [&]() -> double {
        const auto t0 = Clock::now();
        std::atomic_signal_fence(std::memory_order_acq_rel);
        BaselineProtoMesh base;
        base.buildFromMorph(std::move(pmWork), aniList, "MORPH_BENCH.MMB");
        sink = base.morph.size() + base.attach[0].hullVertices.size();
        std::atomic_signal_fence(std::memory_order_acq_rel);
        const auto t1 = Clock::now();
        return std::chrono::duration<double, std::micro>(t1 - t0).count();
        },
      [&]() { pmWork = pmTpl; },
      [&]() -> double {
        const auto t0 = Clock::now();
        std::atomic_signal_fence(std::memory_order_acq_rel);
        ProtoMesh opt(std::move(pmWork), aniList, "MORPH_BENCH.MMB");
        sink = opt.morph.size() + opt.attach[0].hullVertices.size();
        std::atomic_signal_fence(std::memory_order_acq_rel);
        const auto t1 = Clock::now();
        return std::chrono::duration<double, std::micro>(t1 - t0).count();
        },
      [&]() { pmWork = pmTpl; });
    doNotOptimize(sink);
  }

  // 3) model_ctor_attach: ProtoMesh(ModelHierarchy, ModelMesh, ...) (N = 96, A = 48, skinned + rigid)
  {
    const RigSpec             rig = buildSyntheticRig(96u, 48u, 2u, true);
    std::unique_ptr<Skeleton> skWork;
    volatile size_t           sink = 0;

    runPairedBench(
      "model_ctor_attach",
      1u, 3u,
      [&]() -> double {
        const auto t0 = Clock::now();
        std::atomic_signal_fence(std::memory_order_acq_rel);
        BaselineProtoMesh base;
        base.buildFromModel(&rig.mesh, std::move(skWork), "MODEL_BENCH.MDL", false);
        sink = base.attach.size() + base.nodePoints.size() + base.skinVertices.size();
        std::atomic_signal_fence(std::memory_order_acq_rel);
        const auto t1 = Clock::now();
        return std::chrono::duration<double, std::micro>(t1 - t0).count();
        },
      [&]() { skWork = std::make_unique<Skeleton>(rig.hierarchy, nullptr, "MODEL_BENCH.MDH"); },
      [&]() -> double {
        const auto t0 = Clock::now();
        std::atomic_signal_fence(std::memory_order_acq_rel);
        ProtoMesh opt(rig.hierarchy, rig.mesh, std::move(skWork), "MODEL_BENCH.MDL", false);
        sink = opt.attach.size() + opt.nodePoints.size() + opt.skinVertexData().size();
        std::atomic_signal_fence(std::memory_order_acq_rel);
        const auto t1 = Clock::now();
        return std::chrono::duration<double, std::micro>(t1 - t0).count();
        },
      [&]() { skWork = std::make_unique<Skeleton>(rig.hierarchy, nullptr, "MODEL_BENCH.MDH"); });
    doNotOptimize(sink);
  }
  }

} // namespace

int main() {
#if !GOTHIC_PROTO_HAS_ASAN
  g_allocTracker.active = false;
#endif
  Resources res;

  testRemapAndVertIdIndexParity();
  testConstructorAndHelperParity();
  testPreparedMorph();
  testPreparedModel();
  testScopedAllocInvariants();
  runMicrobenchmarks();

  std::printf("ProtoMesh contract: all checks passed\n");
  return EXIT_SUCCESS;
  }
