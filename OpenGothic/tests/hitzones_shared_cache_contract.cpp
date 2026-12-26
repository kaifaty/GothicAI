#include "asset/modeltypes.h"
#include "asset/staticmesh.h"
#include "graphics/mdlvisual.h"
#include "graphics/mdlvisual_internal.h"
#include "graphics/meshobjects.h"
#include "graphics/mesh/hitzones.h"
#include "graphics/mesh/ikmath.h"
#include "graphics/mesh/pose.h"
#include "graphics/mesh/protomesh.h"
#include "graphics/mesh/renderrig.h"
#include "graphics/mesh/skeleton.h"
#include "graphics/mesh/submesh/packedmesh.h"
#include "resources.h"

#include <Tempest/Matrix4x4>
#include <Tempest/Vec>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <limits>
#include <memory>
#include <new>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <malloc.h>
#endif

static_assert(std::is_copy_constructible_v<HitZones> && std::is_copy_assignable_v<HitZones>,
              "HitZones must preserve value copy semantics");
static_assert(std::is_nothrow_move_constructible_v<HitZones> && std::is_nothrow_move_assignable_v<HitZones>,
              "HitZones must support nothrow move semantics");
static_assert(sizeof(HitZones) <= 64,
              "HitZones instance footprint must be <= 64 bytes (expected 48 B on 64-bit)");

struct HitZonesSharedCacheContract final {
  using End     = HitZones::End;
  using Capsule = HitZones::Capsule;

  static const void* basePtr(const HitZones& hz) noexcept { return hz.base.get(); }
  static const void* fittedPtr(const HitZones& hz) noexcept { return hz.fitted.get(); }
  static const Skeleton* skeletonPtr(const HitZones& hz) noexcept { return hz.skeleton; }
  static size_t capsuleCount(const HitZones& hz) noexcept { return hz.capsuleCount(); }
  static Capsule capsuleAt(const HitZones& hz, size_t i) noexcept { return hz.capsuleAt(i); }
  static float creatureSize(const HitZones& hz) noexcept { return hz.creatureSize(); }
  static Tempest::Vec3 point(const Tempest::Matrix4x4* tr, const End& e) { return HitZones::point(tr, e); }

  static const HitZones& hitZones(const MdlVisual& v) noexcept { return v.hitZones; }
  static HitZones& hitZonesMut(MdlVisual& v) noexcept { return v.hitZones; }
  static Pose& pose(MdlVisual& v) noexcept { return *v.skInst; }
  static const Skeleton* visualSkeleton(const MdlVisual& v) noexcept { return v.skeleton; }
  static const RenderRig* bodyRig(const MdlVisual& v) noexcept { return v.bodyRig; }

  static void bindVisual(MdlVisual& v, const Skeleton* sk, MeshObjects& meshOwner,
                         const ProtoMesh* body, const ProtoMesh* head, const RenderRig* rig) {
    v.setVisual(sk);
    v.view      = body != nullptr ? MeshObjects::Mesh(meshOwner, *body, 0, 0, 0, false) : MeshObjects::Mesh();
    v.head.view = head != nullptr ? MeshObjects::Mesh(meshOwner, *head, 0, 0, 0, false) : MeshObjects::Mesh();
    v.bodyRig   = rig;
    if(rig != nullptr) {
      auto& gr = v.ensureGroomRig();
      gr.rigGait = gr.rigGaitNow = RenderRig::Gait();
      gr.rigPaletteValid = false;
      gr.rigPalette.resize(rig->bones());
      } else if(v.groomRig) {
      v.groomRig->rigPalette.clear();
      }
    v.view.setSkeleton(rig != nullptr ? &rig->skeleton() : sk);
    if(sk != nullptr) {
      v.skInst->update(0, true);
      v.setObjMatrix(Tempest::Matrix4x4::mkIdentity(), false);
      }
    }

  static void setHands(MdlVisual& v, float hold, float world) noexcept {
    v.rigHold  = hold;
    v.rigWorld = world;
    }

  static void setObjMatrix(MdlVisual& v, const Tempest::Matrix4x4& m) {
    v.setObjMatrix(m, true);
    }
  };

#if defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define GOTHIC_HITZONES_CACHE_HAS_ASAN 1
#  endif
#endif
#if !defined(GOTHIC_HITZONES_CACHE_HAS_ASAN) && defined(__SANITIZE_ADDRESS__)
#  define GOTHIC_HITZONES_CACHE_HAS_ASAN 1
#endif
#if !defined(GOTHIC_HITZONES_CACHE_HAS_ASAN)
#  define GOTHIC_HITZONES_CACHE_HAS_ASAN 0
#endif

namespace {

constexpr bool kCanCountAllocs = (GOTHIC_HITZONES_CACHE_HAS_ASAN == 0);

#if !GOTHIC_HITZONES_CACHE_HAS_ASAN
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
    }

  ~ScopedAllocCounter() noexcept {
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

  ~ScopedAllocCounter() noexcept = default;
  ScopedAllocCounter(const ScopedAllocCounter&)            = delete;
  ScopedAllocCounter& operator=(const ScopedAllocCounter&) = delete;
  };
#endif

} // namespace

#if !GOTHIC_HITZONES_CACHE_HAS_ASAN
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

namespace {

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

bool vecBitsEqual(const Tempest::Vec3& a, const Tempest::Vec3& b) noexcept {
  return floatBitsEqual(a.x, b.x) && floatBitsEqual(a.y, b.y) && floatBitsEqual(a.z, b.z);
  }

struct FitEnabledGuard final {
  bool prev = true;
  explicit FitEnabledGuard(bool enabled) noexcept : prev(HitZones::isFitEnabled()) {
    HitZones::setFitEnabled(enabled);
    }
  ~FitEnabledGuard() noexcept {
    HitZones::setFitEnabled(prev);
    }
  FitEnabledGuard(const FitEnabledGuard&)            = delete;
  FitEnabledGuard& operator=(const FitEnabledGuard&) = delete;
  };

// ============================================================================
// Exact pre-change BaselineHitZones oracle (from origin/main hitzones.{h,cpp})
// ============================================================================

class BaselineHitZones final {
  public:
    using Zone  = HitZones::Zone;
    using Shape = HitZones::Shape;
    using Posed = HitZones::Posed;

    struct End final {
      size_t        bone = 0;
      Tempest::Vec3 at   = {};
      };

    struct Capsule final {
      End           a, b;
      float         r      = 0;
      float         guess  = 0;
      Zone          zone   = HitZones::None;
      size_t        owner  = size_t(-1);
      bool          fitted = false;
      };

    struct Point final {
      size_t        node = 0;
      Tempest::Vec3 at   = {};
      };

    static constexpr float  RefSize = 160.f;
    static constexpr float  FitPart = 0.8f;
    static constexpr float  FitHead = 0.9f;
    static constexpr size_t FitMin  = 3;
    static constexpr float  FitMax  = 0.35f;

    struct Kind final {
      Zone  zone;
      float r;
      };

    static bool has(std::string_view name, std::string_view part) {
      return name.find(part) != std::string_view::npos;
      }

    static bool isSlot(std::string_view name) {
      return name.substr(0, 3) == "ZS_";
      }

    static Kind kindOf(std::string_view raw) {
      std::string upper;
      upper.reserve(raw.size());
      for(char c : raw)
        upper.push_back(char(std::toupper(static_cast<unsigned char>(c))));
      const std::string_view n = upper;
      if(has(n, "HEAD"))
        return {HitZones::Head, 11};
      if(has(n, "KIEFER") || has(n, "JAW"))
        return {HitZones::Head, 8};
      if(has(n, "NECK"))
        return {HitZones::Body, 7};
      if(has(n, "CLAVICLE") || has(n, "SHOULDER"))
        return {HitZones::Body, 8};
      if(has(n, "UPPERARM"))
        return {HitZones::Limb, 6};
      if(has(n, "FOREARM") || has(n, "LOWERARM"))
        return {HitZones::Limb, 5};
      if(has(n, "FINGER") || has(n, "INDEX") || has(n, "THUMB"))
        return {HitZones::Limb, 3};
      if(has(n, "HAND"))
        return {HitZones::Limb, 4};
      if(has(n, "THIGH") || has(n, "UPLEG") || has(n, "UPPERLEG"))
        return {HitZones::Limb, 8};
      if(has(n, "CALF") || has(n, "SHIN") || has(n, "LOWERLEG"))
        return {HitZones::Limb, 6};
      if(has(n, "TOE") || has(n, "BALL"))
        return {HitZones::Limb, 4};
      if(has(n, "FOOT") || has(n, "PAW"))
        return {HitZones::Limb, 5};
      if(has(n, "TAIL"))
        return {HitZones::Limb, 5};
      if(has(n, "LEG") || has(n, "ARM") || has(n, "CLAW") || has(n, "ZANGE") ||
         has(n, "PINCER") || has(n, "FUEHLER") || has(n, "WING"))
        return {HitZones::Limb, 4};
      if(has(n, "PELVIS") || has(n, "HIPS"))
        return {HitZones::Body, 14};
      if(has(n, "SPINE") || has(n, "CHEST"))
        return {HitZones::Body, 15};
      return {HitZones::Body, 12};
      }

    static float segmentDist(const Tempest::Vec3& p, const Tempest::Vec3& a, const Tempest::Vec3& b) {
      const Tempest::Vec3 ab = b - a;
      const float         l  = IkMath::dot(ab, ab);
      const float         t  = l > 1e-6f ? std::clamp(IkMath::dot(p - a, ab) / l, 0.f, 1.f) : 0.f;
      return IkMath::length(a + ab * t - p);
      }

    static float sphereHit(const Tempest::Vec3& ro, const Tempest::Vec3& rd, const Tempest::Vec3& c, float r) {
      const Tempest::Vec3 oc = ro - c;
      const float         b  = IkMath::dot(oc, rd);
      const float         cc = IkMath::dot(oc, oc) - r * r;
      if(cc <= 0.f)
        return 0.f;
      const float h = b * b - cc;
      if(h < 0.f)
        return -1.f;
      const float t = -b - std::sqrt(h);
      return t >= 0.f ? t : -1.f;
      }

    static float capsuleHit(const Tempest::Vec3& ro, const Tempest::Vec3& rd,
                            const Tempest::Vec3& pa, const Tempest::Vec3& pb, float r) {
      const Tempest::Vec3 ba   = pb - pa;
      const float         baba = IkMath::dot(ba, ba);
      float               best = -1.f;
      auto take = [&](float t) {
        if(t >= 0.f && (best < 0.f || t < best))
          best = t;
        };
      if(baba > 1e-4f) {
        const Tempest::Vec3 oa = ro - pa;
        const float         k  = std::clamp(IkMath::dot(oa, ba) / baba, 0.f, 1.f);
        if(IkMath::length(oa - ba * k) <= r)
          return 0.f;
        const float bard = IkMath::dot(ba, rd);
        const float baoa = IkMath::dot(ba, oa);
        const float a    = baba - bard * bard;
        if(a > 1e-6f) {
          const float b = baba * IkMath::dot(rd, oa) - baoa * bard;
          const float c = baba * IkMath::dot(oa, oa) - baoa * baoa - r * r * baba;
          const float h = b * b - a * c;
          if(h < 0.f)
            return -1.f;
          const float t = (-b - std::sqrt(h)) / a;
          const float y = baoa + t * bard;
          if(y > 0.f && y < baba)
            take(t);
          }
        take(sphereHit(ro, rd, pb, r));
        }
      take(sphereHit(ro, rd, pa, r));
      return best;
      }

    static Tempest::Vec3 point(const Tempest::Matrix4x4* tr, const End& e) {
      const float* m = tr[e.bone].data();
      const float  x = e.at.x, y = e.at.y, z = e.at.z;
      if(x == 0.f && y == 0.f && z == 0.f)
        return Tempest::Vec3(m[12], m[13], m[14]);
      const float w  = m[3] * x + m[7] * y + m[11] * z + m[15];
      const float rx = m[0] * x + m[4] * y + m[8] * z + m[12];
      const float ry = m[1] * x + m[5] * y + m[9] * z + m[13];
      const float rz = m[2] * x + m[6] * y + m[10] * z + m[14];
      if(w == 1.f)
        return Tempest::Vec3(rx, ry, rz);
      return Tempest::Vec3(rx / w, ry / w, rz / w);
      }

    void setSkeleton(const Skeleton* sk) {
      ++rev;
      caps.clear();
      shape.clear();
      skeleton = sk;
      if(sk == nullptr || sk->tr.size() != sk->nodes.size())
        return;

      auto& nodes = sk->nodes;
      auto  skip  = [&](size_t i) {
        return nodes[i].parent == size_t(-1) || isSlot(nodes[i].name) || has(nodes[i].name, "FOOTSTEPS");
        };
      auto  pos = [&](size_t i) {
        return IkMath::position(sk->tr[i]);
        };
      auto  local = [&](size_t bone, const Tempest::Vec3& p) {
        Tempest::Matrix4x4 inv = sk->tr[bone];
        inv.inverse();
        Tempest::Vec3 at = p;
        inv.project(at);
        return End{bone, at};
        };

      Tempest::Vec3 lo = {}, hi = {};
      bool          any = false;
      for(size_t i = 0; i < nodes.size(); ++i) {
        if(skip(i))
          continue;
        const Tempest::Vec3 p = pos(i);
        lo  = any ? Tempest::Vec3(std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)) : p;
        hi  = any ? Tempest::Vec3(std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)) : p;
        any = true;
        }
      if(!any)
        return;
      const float k = std::max({hi.x - lo.x, hi.y - lo.y, hi.z - lo.z}) / RefSize;
      if(k <= 0.01f)
        return;

      for(size_t i = 0; i < nodes.size(); ++i) {
        if(skip(i))
          continue;
        const Kind          ki = kindOf(nodes[i].name);
        const Tempest::Vec3 pi = pos(i);

        const size_t p = nodes[i].parent;
        if(p < nodes.size() && !skip(p)) {
          const Kind          kp = kindOf(nodes[p].name);
          const Tempest::Vec3 pp = pos(p);
          Capsule             c;
          c.a     = End{p, Tempest::Vec3()};
          c.b     = End{i, Tempest::Vec3()};
          c.r     = kp.r * k;
          c.zone  = kp.zone;
          c.owner = p;
          const float len = IkMath::length(pi - pp);
          if(kp.zone == HitZones::Body && (ki.zone == HitZones::Head || has(nodes[i].name, "NECK")) && len > 0.f)
            c.b = local(i, pi - (pi - pp) * (std::min(c.r, len) / len));
          caps.push_back(c);
          }

        bool children = false;
        End  helmet   = {size_t(-1), Tempest::Vec3()};
        for(size_t j = 0; j < nodes.size(); ++j) {
          if(nodes[j].parent != i)
            continue;
          if(!skip(j))
            children = true;
          else if(nodes[j].name == "ZS_HELMET")
            helmet = End{j, Tempest::Vec3()};
          }

        if(ki.zone == HitZones::Head && has(nodes[i].name, "HEAD")) {
          Capsule c;
          c.a     = End{i, Tempest::Vec3()};
          c.r     = ki.r * k;
          c.zone  = HitZones::Head;
          c.owner = i;
          if(helmet.bone != size_t(-1)) {
            c.b = local(i, pos(helmet.bone));
            } else {
            Tempest::Vec3 dir = p < nodes.size() ? IkMath::normalize(pi - pos(p)) : Tempest::Vec3(0, 1, 0);
            if(IkMath::length(dir) < 0.5f)
              dir = Tempest::Vec3(0, 1, 0);
            c.b = local(i, pi + dir * (c.r * 1.2f));
            }
          caps.push_back(c);
          }
        else if(!children) {
          Capsule c;
          c.a     = End{i, Tempest::Vec3()};
          c.b     = c.a;
          c.r     = ki.r * k;
          c.zone  = ki.zone;
          c.owner = i;
          caps.push_back(c);
          }
        }
      for(auto& c : caps)
        c.guess = c.r;
      size = k * RefSize;
      }

    void fit(const std::vector<Shape>& sh) {
      ++rev;
      shape.clear();
      for(auto& c : caps) {
        c.r      = c.guess;
        c.fitted = false;
        }
      if(skeleton == nullptr || caps.empty())
        return;
      const size_t numNodes = skeleton->tr.size();
      for(const auto& s : sh) {
        if(s.byNode != nullptr)
          for(size_t n = 0; n < s.byNode->size() && n < numNodes; ++n)
            for(const auto& p : (*s.byNode)[n])
              shape.push_back({n, p});
        if(s.points != nullptr && s.node < numNodes)
          for(const auto& p : *s.points)
            shape.push_back({s.node, p});
        }

      std::vector<std::vector<float>> dist(caps.size());
      const auto&                     bind = skeleton->tr;
      for(const auto& pt : shape) {
        Tempest::Vec3 q = pt.at;
        bind[pt.node].project(q);
        size_t best = size_t(-1);
        float  bd   = 0;
        for(int pass = 0; pass < 2 && best == size_t(-1); ++pass)
          for(size_t i = 0; i < caps.size(); ++i) {
            const auto& c = caps[i];
            if(pass == 0 && c.owner != pt.node)
              continue;
            const float d = segmentDist(q, point(bind.data(), c.a), point(bind.data(), c.b));
            if(best == size_t(-1) || d < bd) {
              best = i;
              bd   = d;
              }
            }
        if(best != size_t(-1))
          dist[best].push_back(bd);
        }
      if(!HitZones::isFitEnabled())
        return;
      for(size_t i = 0; i < caps.size(); ++i) {
        auto& d = dist[i];
        if(d.size() < FitMin)
          continue;
        std::sort(d.begin(), d.end());
        const float part = caps[i].zone == HitZones::Head ? FitHead : FitPart;
        const float r    = d[std::min(d.size() - 1, size_t(float(d.size()) * part))];
        caps[i].r        = std::clamp(r, 0.5f, size * FitMax);
        caps[i].fitted   = true;
        }
      }

    Zone rayTest(const Tempest::Matrix4x4* tr, size_t numBones, float scale,
                 const Tempest::Vec3& from, const Tempest::Vec3& to, float& t, size_t* bone = nullptr) const {
      t = 0;
      if(bone != nullptr)
        *bone = size_t(-1);
      const Tempest::Vec3 d   = to - from;
      const float         len = IkMath::length(d);
      if(tr == nullptr || len < 1e-3f)
        return HitZones::None;
      const Tempest::Vec3 rd   = d * (1.f / len);
      float               best = len;
      Zone                ret  = HitZones::None;
      for(const auto& c : caps) {
        if(c.a.bone >= numBones || c.b.bone >= numBones)
          continue;
        const float h = capsuleHit(from, rd, point(tr, c.a), point(tr, c.b), c.r * scale);
        if(h >= 0.f && h < best) {
          best = h;
          ret  = c.zone;
          if(bone != nullptr)
            *bone = c.owner;
          }
        }
      t = best;
      return ret;
      }

    size_t closestBone(const Tempest::Matrix4x4* tr, size_t numBones, float scale, const Tempest::Vec3& at) const {
      if(tr == nullptr)
        return size_t(-1);
      float  best = std::numeric_limits<float>::infinity();
      size_t bone = size_t(-1);
      for(const auto& c : caps) {
        if(c.a.bone >= numBones || c.b.bone >= numBones || c.owner >= numBones)
          continue;
        const auto  a       = point(tr, c.a), b = point(tr, c.b), ab = b - a;
        const float length2 = ab.quadLength();
        const float t       = length2 > 1.e-6f ? std::clamp(Tempest::Vec3::dotProduct(at - a, ab) / length2, 0.f, 1.f) : 0.f;
        const float distance = std::abs((at - (a + ab * t)).length() - c.r * scale);
        if(distance < best) {
          best = distance;
          bone = c.owner;
          }
        }
      return bone;
      }

    bool center(const Tempest::Matrix4x4* tr, size_t numBones, Zone z, Tempest::Vec3& at) const {
      if(tr == nullptr)
        return false;
      Tempest::Vec3 sum  = {};
      float         wsum = 0, wmax = 0;
      for(const auto& c : caps) {
        if(c.zone != z || c.a.bone >= numBones || c.b.bone >= numBones)
          continue;
        const Tempest::Vec3 pa = point(tr, c.a), pb = point(tr, c.b);
        const float         w  = (IkMath::length(pb - pa) + 2.f * c.r) * c.r * c.r;
        if(z == HitZones::Limb) {
          if(w > wmax) {
            wmax = w;
            at   = (pa + pb) * 0.5f;
            }
          continue;
          }
        sum  += (pa + pb) * (0.5f * w);
        wsum += w;
        }
      if(z == HitZones::Limb)
        return wmax > 0.f;
      if(wsum <= 0.f)
        return false;
      at = sum * (1.f / wsum);
      return true;
      }

    void posed(const Tempest::Matrix4x4* tr, size_t numBones, float scale, std::vector<Posed>& out) const {
      out.clear();
      if(tr == nullptr)
        return;
      out.reserve(caps.size());
      for(const auto& c : caps) {
        if(c.a.bone >= numBones || c.b.bone >= numBones)
          continue;
        out.push_back({point(tr, c.a), point(tr, c.b), c.r * scale, c.zone, c.owner});
        }
      }

    std::string dump(const Tempest::Matrix4x4* tr, size_t numBones, float scale) const {
      std::string out;
      if(tr == nullptr)
        return out;
      for(const auto& c : caps) {
        if(c.a.bone >= numBones || c.b.bone >= numBones)
          continue;
        const Tempest::Vec3 a = point(tr, c.a), b = point(tr, c.b);
        char                buf[200];
        std::snprintf(buf, sizeof(buf), "  %s %zu-%zu: %.0f %.0f %.0f - %.0f %.0f %.0f r %.1f (guess %.1f)\n",
                      std::string(HitZones::name(c.zone)).c_str(), c.a.bone, c.b.bone,
                      double(a.x), double(a.y), double(a.z), double(b.x), double(b.y), double(b.z),
                      double(c.r * scale), double(c.guess * scale));
        out += buf;
        }
      return out;
      }

    std::string coverage(const Tempest::Matrix4x4* tr, size_t numBones, float scale) const {
      struct Count { size_t n = 0, own = 0, wrong = 0; };
      Count cnt[4];
      if(tr != nullptr && !caps.empty()) {
        for(const auto& pt : shape) {
          if(pt.node >= numBones)
            continue;
          Tempest::Vec3 q = pt.at;
          tr[pt.node].project(q);
          Zone  zone = HitZones::None, any = HitZones::None;
          float bd   = 0;
          bool  in   = false;
          for(const auto& c : caps) {
            if(c.a.bone >= numBones || c.b.bone >= numBones)
              continue;
            const float d = segmentDist(q, point(tr, c.a), point(tr, c.b));
            if(c.owner == pt.node && (zone == HitZones::None || d < bd)) {
              zone = c.zone;
              bd   = d;
              }
            if(d <= c.r * scale)
              any = any == HitZones::None ? c.zone : any;
            }
          if(zone == HitZones::None)
            continue;
          for(const auto& c : caps)
            if(c.zone == zone && c.a.bone < numBones && c.b.bone < numBones &&
               segmentDist(q, point(tr, c.a), point(tr, c.b)) <= c.r * scale)
              in = true;
          auto& k = cnt[zone];
          ++k.n;
          if(in)
            ++k.own;
          else if(any != HitZones::None)
            ++k.wrong;
          }
        }
      std::string out = "  coverage (points in their zone / in another / in none):";
      for(Zone z : {HitZones::Head, HitZones::Body, HitZones::Limb}) {
        auto& k = cnt[z];
        if(k.n == 0)
          continue;
        char buf[96];
        std::snprintf(buf, sizeof(buf), " %s %zu: %.0f%% / %.0f%% / %.0f%%;",
                      std::string(HitZones::name(z)).c_str(), k.n,
                      100.0 * double(k.own) / double(k.n),
                      100.0 * double(k.wrong) / double(k.n),
                      100.0 * double(k.n - k.own - k.wrong) / double(k.n));
        out += buf;
        }
      size_t fitted = 0;
      for(const auto& c : caps)
        if(c.fitted)
          ++fitted;
      char buf[96];
      std::snprintf(buf, sizeof(buf), " %zu of %zu capsules fitted (%s)",
                    fitted, caps.size(), HitZones::isFitEnabled() ? "fit on" : "fit off");
      return out + buf;
      }

    size_t retainedBytes() const noexcept {
      return sizeof(*this) + caps.capacity() * sizeof(Capsule) + shape.capacity() * sizeof(Point);
      }

    std::vector<Capsule> caps;
    std::vector<Point>   shape;
    const Skeleton*      skeleton = nullptr;
    float                size     = 0;
    uint64_t             rev      = 0;
  };

void baselineFitVisual(BaselineHitZones& out, const Skeleton* skeleton,
                       const ProtoMesh* bodyProto, const ProtoMesh* headProto,
                       const RenderRig* bodyRig, const RenderRig::Hands& hands) {
  std::vector<HitZones::Shape>            shape;
  std::vector<std::vector<Tempest::Vec3>> byNode;
  std::vector<Tempest::Matrix4x4>         rigBind;
  size_t                                  rigCount = 0;
  if(bodyProto != nullptr && bodyRig != nullptr && skeleton != nullptr) {
    rigBind.resize(bodyRig->bones());
    rigCount = bodyRig->solve(skeleton->tr.data(), skeleton->tr.size(), rigBind.data(), hands)
               ? rigBind.size() : size_t(0);
    byNode.resize(skeleton->tr.size());
    for(size_t r = 0; r < bodyProto->nodePoints.size() && r < rigCount; ++r) {
      const size_t node = bodyRig->sourceOf(r);
      if(node >= byNode.size())
        continue;
      auto toNode = skeleton->tr[node];
      toNode.inverse();
      toNode.mul(rigBind[r]);
      for(auto pt : bodyProto->nodePoints[r]) {
        toNode.project(pt);
        byNode[node].push_back(pt);
        }
      }
    }
  if(bodyProto != nullptr) {
    shape.push_back({bodyRig != nullptr && skeleton != nullptr ? &byNode : &bodyProto->nodePoints, size_t(-1), nullptr});
    for(size_t i = 0; skeleton != nullptr && i < bodyProto->attach.size() && i < bodyProto->attachPoints.size(); ++i)
      if(!bodyProto->attach[i].hasNode)
        shape.push_back({nullptr, skeleton->findNode(bodyProto->attach[i].name), &bodyProto->attachPoints[i]});
    }
  if(headProto != nullptr && skeleton != nullptr)
    shape.push_back({nullptr, skeleton->BIP01_HEAD, &headProto->points});
  out.fit(shape);
  }

// ============================================================================
// Synthetic skeletons, ProtoMesh, and RenderRig builders (no game base / GPU)
// ============================================================================

struct BoneDef final {
  const char* name;
  int16_t     parent;
  float       x;
  float       y;
  float       z;
  };

Tempest::Matrix4x4 makeTranslate(float x, float y, float z) {
  auto m = Tempest::Matrix4x4::mkIdentity();
  m.translate(x, y, z);
  return m;
  }

void assignMat4(asset::Mat4& dst, const Tempest::Matrix4x4& src) noexcept {
  for(unsigned col = 0; col < 4; ++col) {
    dst[col].x = src.at(int(col), 0);
    dst[col].y = src.at(int(col), 1);
    dst[col].z = src.at(int(col), 2);
    dst[col].w = src.at(int(col), 3);
    }
  }

asset::ModelHierarchy buildHierarchy(const BoneDef* defs, size_t count) {
  asset::ModelHierarchy h{};
  h.nodes.resize(count);
  for(size_t i = 0; i < count; ++i) {
    h.nodes[i].name         = defs[i].name;
    h.nodes[i].parent_index = defs[i].parent;
    const auto m            = makeTranslate(defs[i].x, defs[i].y, defs[i].z);
    assignMat4(h.nodes[i].transform, m);
    }
  h.bbox.min           = {-60.f, 0.f, -30.f};
  h.bbox.max           = {60.f, 185.f, 30.f};
  h.collision_bbox     = h.bbox;
  return h;
  }

asset::ModelHierarchy humanoidHierarchy() {
  static constexpr BoneDef kBones[] = {
    {"BIP01",           -1,   0.f,   0.f,  0.f}, // 0
    {"BIP01 FOOTSTEPS",  0,   0.f,   0.f,  0.f}, // 1
    {"BIP01 PELVIS",     0,   0.f,  95.f,  0.f}, // 2
    {"BIP01 SPINE",      2,   0.f,  14.f,  0.f}, // 3
    {"BIP01 SPINE1",     3,   0.f,  15.f,  0.f}, // 4
    {"BIP01 SPINE2",     4,   0.f,  16.f,  0.f}, // 5
    {"BIP01 NECK",       5,   0.f,  12.f,  0.f}, // 6
    {"BIP01 HEAD",       6,   0.f,  12.f,  0.f}, // 7
    {"ZS_HELMET",        7,   0.f,  16.f,  0.f}, // 8
    {"BIP01 L CLAVICLE", 5, -10.f,   8.f,  0.f}, // 9
    {"BIP01 L UPPERARM", 9,  -8.f,   0.f,  0.f}, // 10
    {"BIP01 L FOREARM", 10, -26.f,   0.f,  0.f}, // 11
    {"BIP01 L HAND",    11, -24.f,   0.f,  0.f}, // 12
    {"BIP01 L FINGER0", 12,  -6.f,   0.f,  0.f}, // 13
    {"BIP01 R CLAVICLE", 5,  10.f,   8.f,  0.f}, // 14
    {"BIP01 R UPPERARM",14,   8.f,   0.f,  0.f}, // 15
    {"BIP01 R FOREARM", 15,  26.f,   0.f,  0.f}, // 16
    {"BIP01 R HAND",    16,  24.f,   0.f,  0.f}, // 17
    {"BIP01 R FINGER0", 17,   6.f,   0.f,  0.f}, // 18
    {"ZS_RIGHTHAND",    17,   3.f,   0.f,  2.f}, // 19
    {"BIP01 L THIGH",    2, -10.f,  -4.f,  0.f}, // 20
    {"BIP01 L CALF",    20,   0.f, -42.f,  0.f}, // 21
    {"BIP01 L FOOT",    21,   0.f, -42.f,  0.f}, // 22
    {"BIP01 L TOE0",    22,   0.f,  -4.f, 12.f}, // 23
    {"BIP01 R THIGH",    2,  10.f,  -4.f,  0.f}, // 24
    {"BIP01 R CALF",    24,   0.f, -42.f,  0.f}, // 25
    {"BIP01 R FOOT",    25,   0.f, -42.f,  0.f}, // 26
    {"BIP01 R TOE0",    26,   0.f,  -4.f, 12.f}, // 27
    };
  return buildHierarchy(kBones, std::size(kBones));
  }

asset::ModelHierarchy monsterHierarchy() {
  static constexpr BoneDef kBones[] = {
    {"BIP01",         -1,   0.f,  0.f,  0.f}, // 0
    {"BIP01 PELVIS",   0,   0.f, 70.f,-25.f}, // 1
    {"BIP01 SPINE",    1,   0.f,  5.f, 25.f}, // 2
    {"BIP01 CHEST",    2,   0.f,  5.f, 25.f}, // 3
    {"BIP01 NECK",     3,   0.f,  8.f, 18.f}, // 4
    {"BIP01 HEAD",     4,   0.f,  6.f, 16.f}, // 5
    {"BIP01 KIEFER",   5,   0.f, -5.f, 14.f}, // 6
    {"BIP01 L WING",   3, -15.f,  8.f,  0.f}, // 7
    {"BIP01 R WING",   3,  15.f,  8.f,  0.f}, // 8
    {"BIP01 L THIGH",  1, -12.f, -8.f,  0.f}, // 9
    {"BIP01 L CALF",   9,   0.f,-28.f, -4.f}, // 10
    {"BIP01 L PAW",   10,   0.f,-28.f,  6.f}, // 11
    {"BIP01 TAIL",     1,   0.f,  2.f,-26.f}, // 12
    };
  return buildHierarchy(kBones, std::size(kBones));
  }

asset::ModelHierarchy unorderedHierarchy() {
  // Children placed before parents to test non-topological Skeleton::ordered == false
  static constexpr BoneDef kBones[] = {
    {"BIP01 HEAD",     3,   0.f,  15.f, 0.f}, // 0 -> parent 3
    {"BIP01 L HAND",   2, -22.f,   0.f, 0.f}, // 1 -> parent 2
    {"BIP01 L ARM",    3, -18.f,   0.f, 0.f}, // 2 -> parent 3
    {"BIP01 SPINE",    4,   0.f,  28.f, 0.f}, // 3 -> parent 4
    {"BIP01 PELVIS",   5,   0.f,  95.f, 0.f}, // 4 -> parent 5
    {"BIP01",         -1,   0.f,   0.f, 0.f}, // 5
    {"BIP01 L THIGH",  4, -10.f,  -4.f, 0.f}, // 6 -> parent 4
    {"BIP01 L FOOT",   6,   0.f, -80.f, 0.f}, // 7 -> parent 6
    };
  return buildHierarchy(kBones, std::size(kBones));
  }

Skeleton makeSkeleton(const asset::ModelHierarchy& h, std::string_view name) {
  return Skeleton(h, nullptr, name);
  }

void appendBoxTriangles(asset::StaticMesh& sm, const std::vector<Tempest::Vec3>& pts) {
  const size_t base = sm.positions.size();
  for(const auto& p : pts)
    sm.positions.push_back({p.x, p.y, p.z});
  if(sm.sub_meshes.empty())
    sm.sub_meshes.resize(1);
  auto& sub = sm.sub_meshes[0];
  for(size_t i = 0; i < pts.size(); ++i) {
    asset::MeshWedge w{};
    w.normal  = {0.f, 1.f, 0.f};
    w.texture = {0.f, 0.f};
    w.index   = uint16_t(base + i);
    sub.wedges.push_back(w);
    }
  // Ensure every wedge is referenced by at least one non-degenerate triangle
  for(size_t i = 0; i + 2 < pts.size(); i += 3) {
    asset::MeshTriangle tri{};
    tri.wedges[0] = uint16_t(base + i);
    tri.wedges[1] = uint16_t(base + i + 1);
    tri.wedges[2] = uint16_t(base + i + 2);
    sub.triangles.push_back(tri);
    }
  if((pts.size() % 3) != 0 && pts.size() >= 3) {
    const size_t last = pts.size() - 1;
    asset::MeshTriangle tri{};
    tri.wedges[0] = uint16_t(base + last - 2);
    tri.wedges[1] = uint16_t(base + last - 1);
    tri.wedges[2] = uint16_t(base + last);
    sub.triangles.push_back(tri);
    }
  }

std::vector<Tempest::Vec3> ringPointsAroundBone(float r, float yLen, size_t count) {
  std::vector<Tempest::Vec3> out;
  out.reserve(count);
  constexpr float kTwoPi = 6.283185307f;
  for(size_t i = 0; i < count; ++i) {
    const float ang = kTwoPi * float(i) / float(count);
    const float frac = float((i % 3)) * 0.4f;
    out.emplace_back(std::cos(ang) * r, yLen * frac, std::sin(ang) * r);
    }
  return out;
  }

std::unique_ptr<ProtoMesh> makeBodyProto(const Skeleton& sk, float bodyRadius, float limbRadius,
                                         std::string_view fname, bool withUnattachedAttach) {
  asset::ModelMesh lib;
  asset::SoftSkinMesh skin;
  skin.mesh.sub_meshes.resize(1);
  skin.mesh.bbox.min = {-60.f, -5.f, -30.f};
  skin.mesh.bbox.max = {60.f, 185.f, 30.f};

  for(size_t b = 0; b < sk.nodes.size(); ++b) {
    if(sk.nodes[b].parent == size_t(-1) || sk.nodes[b].name.rfind("ZS_", 0) == 0 ||
       sk.nodes[b].name.find("FOOTSTEPS") != std::string::npos)
      continue;
    const bool isBody = sk.nodes[b].name.find("PELVIS") != std::string::npos ||
                        sk.nodes[b].name.find("SPINE") != std::string::npos ||
                        sk.nodes[b].name.find("CHEST") != std::string::npos ||
                        sk.nodes[b].name.find("NECK") != std::string::npos;
    const float r = isBody ? bodyRadius : limbRadius;
    const auto localPts = ringPointsAroundBone(r, 8.f, 9);
    std::vector<Tempest::Vec3> modelPts;
    modelPts.reserve(localPts.size());
    for(const auto& lp : localPts) {
      Tempest::Vec3 mp = lp;
      sk.tr[b].project(mp);
      modelPts.push_back(mp);
      skin.weights.push_back({asset::SkinWeight{1.f, {lp.x, lp.y, lp.z}, uint8_t(b)}});
      }
    appendBoxTriangles(skin.mesh, modelPts);
    }

  lib.meshes.push_back(std::move(skin));
  if(withUnattachedAttach) {
    asset::StaticMesh att;
    const auto pts = ringPointsAroundBone(bodyRadius * 1.15f, 6.f, 6);
    appendBoxTriangles(att, pts);
    att.bbox.min = {-bodyRadius, -2.f, -bodyRadius};
    att.bbox.max = {bodyRadius, 8.f, bodyRadius};
    lib.attachments.emplace_back("BIP01 SPINE2", std::move(att));
    }

  return std::make_unique<ProtoMesh>(lib, nullptr, fname);
  }

std::unique_ptr<ProtoMesh> makeFastBodyProto(const Skeleton& sk, float radius, std::string_view fname) {
  asset::ModelMesh lib;
  asset::SoftSkinMesh skin;
  skin.mesh.sub_meshes.resize(1);
  skin.mesh.bbox.min = {-30.f, 0.f, -30.f};
  skin.mesh.bbox.max = {30.f, 180.f, 30.f};

  for(const char* boneName : {"BIP01 PELVIS", "BIP01 SPINE2", "BIP01 HEAD"}) {
    const size_t b = sk.findNode(boneName);
    if(b >= sk.nodes.size())
      continue;
    const auto localPts = ringPointsAroundBone(radius, 6.f, 6);
    std::vector<Tempest::Vec3> modelPts;
    modelPts.reserve(localPts.size());
    for(const auto& lp : localPts) {
      Tempest::Vec3 mp = lp;
      sk.tr[b].project(mp);
      modelPts.push_back(mp);
      skin.weights.push_back({asset::SkinWeight{1.f, {lp.x, lp.y, lp.z}, uint8_t(b)}});
      }
    appendBoxTriangles(skin.mesh, modelPts);
    }
  lib.meshes.push_back(std::move(skin));
  return std::make_unique<ProtoMesh>(lib, nullptr, fname);
  }

std::unique_ptr<ProtoMesh> makeHeadProto(float radius, std::string_view fname) {
  asset::StaticMesh sm;
  const auto pts = ringPointsAroundBone(radius, 10.f, 9);
  appendBoxTriangles(sm, pts);
  sm.bbox.min = {-radius, 0.f, -radius};
  sm.bbox.max = {radius, 12.f, radius};
  PackedMesh pm(sm, PackedMesh::PK_Visual);
  return std::make_unique<ProtoMesh>(std::move(pm), fname, true);
  }

std::unique_ptr<RenderRig> makeHumanoidRenderRig(const asset::ModelHierarchy& srcHier, float armSpreadScale) {
  // Rig skeleton mirrors humanoidHierarchy with slightly shifted arm lengths so non-zero Hands differs from Hands{}
  asset::ModelHierarchy rigHier = srcHier;
  for(auto& n : rigHier.nodes) {
    if(n.name == "BIP01 L FOREARM" || n.name == "BIP01 L HAND" ||
       n.name == "BIP01 R FOREARM" || n.name == "BIP01 R HAND") {
      n.transform[3].x *= armSpreadScale;
      }
    }

  RenderRigSpec spec;
  spec.name       = "TEST_HUMANOID_RIG";
  spec.skeleton   = "TEST_RIG.MDH";
  spec.source     = "HUMANS.MDH";
  spec.rootBone   = "BIP01 PELVIS";
  spec.rootSource = "BIP01 PELVIS";
  for(const auto& n : srcHier.nodes) {
    if(n.parent_index < 0 || n.name.rfind("ZS_", 0) == 0 || n.name.find("FOOTSTEPS") != std::string::npos)
      continue;
    spec.bones.push_back({n.name, n.name, IkMath::Quat{1.f, 0.f, 0.f, 0.f}});
    }
  spec.arms.push_back({"BIP01 R UPPERARM", "BIP01 R FOREARM", "BIP01 R HAND", "BIP01 R HAND", "", 2.f});
  spec.arms.push_back({"BIP01 L UPPERARM", "BIP01 L FOREARM", "BIP01 L HAND", "BIP01 L HAND", "BIP01 R HAND", 2.f});
  return RenderRig::build(spec, rigHier, srcHier);
  }

// ============================================================================
// Criterion 1: Footprint & Value Semantics
// ============================================================================

void testFootprintAndValueSemantics() {
  require(sizeof(HitZones) <= 64, "sizeof(HitZones) must be <= 64 bytes");
  std::printf("[footprint] sizeof(HitZones) = %zu B (<= 64 B, baseline 72 B + inline vectors)\n", sizeof(HitZones));
  }

// ============================================================================
// Criterion 2: Zero-Allocation Invariants
// ============================================================================

void testZeroAllocInvariants(MeshObjects& meshOwner) {
  const FitEnabledGuard fitGuard(true);
  const auto            hier = humanoidHierarchy();
  const Skeleton        skel = makeSkeleton(hier, "HUMANS.MDS");

  require(skel.hitZonesCache().cachedBytes() == 0, "fresh Skeleton must have hitZonesCache().cachedBytes() == 0");
  require(skel.hitZonesFitCache().cachedBytes() == 0, "fresh Skeleton must have hitZonesFitCache().cachedBytes() == 0");

  // 1) Invalid / empty / degenerate skeletons must perform 0 heap allocations and 0 cached bytes
  {
    HitZones hz;
    uint64_t allocs = 0, bytes = 0;
    {
      ScopedAllocCounter c(allocs, bytes);
      hz.setSkeleton(nullptr);
    }
    require(!hz.isValid(), "nullptr skeleton must produce !isValid()");
    if(kCanCountAllocs)
      require(allocs == 0, "HitZones::setSkeleton(nullptr) must allocate 0 bytes");
    }

  {
    // tr.size() != nodes.size()
    Skeleton badTr = makeSkeleton(hier, "BAD_TR.MDS");
    badTr.tr.pop_back();
    HitZones hz;
    uint64_t allocs = 0, bytes = 0;
    {
      ScopedAllocCounter c(allocs, bytes);
      hz.setSkeleton(&badTr);
    }
    require(!hz.isValid(), "mismatched tr/nodes skeleton must be !isValid()");
    require(badTr.hitZonesCache().cachedBytes() == 0, "mismatched skeleton must cache 0 bytes");
    if(kCanCountAllocs)
      require(allocs == 0, "mismatched tr/nodes skeleton must allocate 0 bytes");
    }

  {
    // Root-only skeleton (all nodes skipped)
    static constexpr BoneDef kRootOnly[] = {{"BIP01", -1, 0.f, 0.f, 0.f}};
    const Skeleton           rootSkel    = makeSkeleton(buildHierarchy(kRootOnly, 1), "ROOT_ONLY.MDS");
    HitZones                 hz;
    uint64_t                 allocs = 0, bytes = 0;
    {
      ScopedAllocCounter c(allocs, bytes);
      hz.setSkeleton(&rootSkel);
    }
    require(!hz.isValid(), "root-only skeleton must be !isValid()");
    require(rootSkel.hitZonesCache().cachedBytes() == 0, "root-only skeleton must cache 0 bytes");
    if(kCanCountAllocs)
      require(allocs == 0, "root-only skeleton must allocate 0 bytes");
    }

  {
    // Degenerate tiny scale k <= 0.01f (extents < 1.6 cm)
    static constexpr BoneDef kTiny[] = {
      {"BIP01",       -1, 0.f, 0.f, 0.f},
      {"BIP01 PELVIS", 0, 0.f, 0.5f, 0.f},
      {"BIP01 HEAD",   1, 0.f, 0.5f, 0.f},
      };
    const Skeleton tinySkel = makeSkeleton(buildHierarchy(kTiny, 3), "TINY.MDS");
    HitZones       hz;
    uint64_t       allocs = 0, bytes = 0;
    {
      ScopedAllocCounter c(allocs, bytes);
      hz.setSkeleton(&tinySkel);
    }
    require(!hz.isValid(), "tiny k <= 0.01f skeleton must be !isValid()");
    require(tinySkel.hitZonesCache().cachedBytes() == 0, "tiny skeleton must cache 0 bytes");
    if(kCanCountAllocs)
      require(allocs == 0, "tiny skeleton must allocate 0 bytes");
    }

  {
    // Slot-only children (caps.empty())
    static constexpr BoneDef kSlotsOnly[] = {
      {"BIP01",        -1,   0.f,   0.f, 0.f},
      {"ZS_RIGHTHAND",  0,   0.f, 100.f, 0.f},
      {"BIP01 FOOTSTEPS", 0, 0.f,   0.f, 0.f},
      };
    const Skeleton slotSkel = makeSkeleton(buildHierarchy(kSlotsOnly, 3), "SLOTS_ONLY.MDS");
    HitZones       hz;
    uint64_t       allocs = 0, bytes = 0;
    {
      ScopedAllocCounter c(allocs, bytes);
      hz.setSkeleton(&slotSkel);
    }
    require(!hz.isValid(), "slot-only skeleton must be !isValid()");
    require(slotSkel.hitZonesCache().cachedBytes() == 0, "slot-only skeleton must cache 0 bytes");
    if(kCanCountAllocs)
      require(allocs == 0, "slot-only skeleton must allocate 0 bytes");
    }

  // 2) Warm HitZones::setSkeleton, copy, move, and fit(< FitMin / !isFitEnabled) -> 0 heap allocations
  HitZones hz1;
  hz1.setSkeleton(&skel);
  require(hz1.isValid(), "humanoid HitZones must be valid");
  require(skel.hitZonesCache().cachedBytes() > 0, "base cache must be populated after first setSkeleton");

  {
    HitZones hz2;
    uint64_t allocs = 0, bytes = 0;
    {
      ScopedAllocCounter c(allocs, bytes);
      hz2.setSkeleton(&skel);
      hz2.setSkeleton(&skel);
    }
    require(hz2.isValid(), "warm setSkeleton must produce valid HitZones");
    if(kCanCountAllocs)
      require(allocs == 0, "warm HitZones::setSkeleton must perform 0 heap allocations");

    HitZones hzCopy(hz1);
    {
      ScopedAllocCounter c(allocs, bytes);
      HitZones hzCtorCopy(hz1);
      hz2 = hz1;
      HitZones hzMoved(std::move(hzCtorCopy));
      hzCopy = std::move(hzMoved);
      doNotOptimize(hzCopy);
      doNotOptimize(hz2);
      require(!hzMoved.isValid(), "moved-from HitZones must be !isValid()");
      require(HitZonesSharedCacheContract::skeletonPtr(hzMoved) == nullptr, "moved-from HitZones skeleton must be null");
      require(hzMoved.revision() == 0, "moved-from HitZones revision must be 0");
    }
    if(kCanCountAllocs)
      require(allocs == 0, "HitZones copy/move constructors and assignments must perform 0 heap allocations");
    }

  {
    // fit() with < FitMin points (0 points, 2 points) and with !isFitEnabled()
    const std::vector<Tempest::Vec3> twoPts = {{1.f, 0.f, 0.f}, {0.f, 1.f, 0.f}};
    const std::vector<HitZones::Shape> emptyShape;
    const std::vector<HitZones::Shape> twoPtShape = {{nullptr, skel.BIP01_HEAD, &twoPts}};
    uint64_t allocs = 0, bytes = 0;
    {
      ScopedAllocCounter c(allocs, bytes);
      hz1.fit(emptyShape);
      hz1.fit(twoPtShape);
      HitZones::setFitEnabled(false);
      hz1.fit(twoPtShape);
      HitZones::setFitEnabled(true);
    }
    if(kCanCountAllocs)
      require(allocs == 0, "HitZones::fit with < FitMin points or !isFitEnabled must perform 0 heap allocations");
    }

  // 3) Warm MdlVisual::fitHitZones() 0-alloc invariants
  const auto bodyProto = makeBodyProto(skel, 16.f, 7.f, "BODY_ZERO_ALLOC", true);
  const auto headProto = makeHeadProto(12.f, "HEAD_ZERO_ALLOC");
  const auto rig       = makeHumanoidRenderRig(hier, 1.05f);

  // Case A: bodyRig == nullptr
  {
    MdlVisual vis1, vis2;
    HitZonesSharedCacheContract::bindVisual(vis1, &skel, meshOwner, bodyProto.get(), headProto.get(), nullptr);
    HitZonesSharedCacheContract::bindVisual(vis2, &skel, meshOwner, bodyProto.get(), headProto.get(), nullptr);

    vis1.fitHitZones();
    require(HitZonesSharedCacheContract::fittedPtr(HitZonesSharedCacheContract::hitZones(vis1)) != nullptr,
            "cold MdlVisual::fitHitZones(bodyRig==nullptr) must produce FittedRadii");

    uint64_t allocs = 0, bytes = 0;
    {
      ScopedAllocCounter c(allocs, bytes);
      vis2.fitHitZones();
      vis1.fitHitZones();
    }
    if(kCanCountAllocs)
      require(allocs == 0, "warm MdlVisual::fitHitZones(bodyRig==nullptr) must perform 0 heap allocations");
    }

  // Case B: bodyRig != nullptr & zero Hands
  {
    MdlVisual vis1, vis2;
    HitZonesSharedCacheContract::bindVisual(vis1, &skel, meshOwner, bodyProto.get(), headProto.get(), rig.get());
    HitZonesSharedCacheContract::bindVisual(vis2, &skel, meshOwner, bodyProto.get(), headProto.get(), rig.get());

    vis1.fitHitZones();
    require(HitZonesSharedCacheContract::fittedPtr(HitZonesSharedCacheContract::hitZones(vis1)) != nullptr,
            "cold MdlVisual::fitHitZones(bodyRig!=nullptr) must produce FittedRadii");

    uint64_t allocs = 0, bytes = 0;
    {
      ScopedAllocCounter c(allocs, bytes);
      vis2.fitHitZones();
      vis1.fitHitZones();
    }
    if(kCanCountAllocs)
      require(allocs == 0, "warm MdlVisual::fitHitZones(bodyRig!=nullptr, zero Hands) must perform 0 heap allocations");

    // Case C: setFitEnabled(false) -> fitHitZones() -> setFitEnabled(true) -> fitHitZones()
    {
      ScopedAllocCounter c(allocs, bytes);
      HitZones::setFitEnabled(false);
      vis2.fitHitZones();
      HitZones::setFitEnabled(true);
      vis2.fitHitZones();
    }
    if(kCanCountAllocs)
      require(allocs == 0, "fitHitZones across fit off/on toggle on warm cache must perform 0 heap allocations");
    require(HitZonesSharedCacheContract::fittedPtr(HitZonesSharedCacheContract::hitZones(vis2)) ==
            HitZonesSharedCacheContract::fittedPtr(HitZonesSharedCacheContract::hitZones(vis1)),
            "re-enabling fit must re-attach shared FittedRadii");
    }

  // Case D: bodyProto == nullptr && headProto == nullptr -> 0 allocs
  {
    MdlVisual visEmpty;
    HitZonesSharedCacheContract::bindVisual(visEmpty, &skel, meshOwner, nullptr, nullptr, nullptr);
    uint64_t allocs = 0, bytes = 0;
    {
      ScopedAllocCounter c(allocs, bytes);
      visEmpty.fitHitZones();
    }
    if(kCanCountAllocs)
      require(allocs == 0, "MdlVisual::fitHitZones with null body & head must perform 0 heap allocations");
    require(HitZonesSharedCacheContract::fittedPtr(HitZonesSharedCacheContract::hitZones(visEmpty)) == nullptr,
            "null body & head must leave fitted == nullptr");
    }
  }

// ============================================================================
// Criterion 3: Sharing, Lifetime & Cache Accounting
// ============================================================================

void testSharingLifetimeAndCacheAccounting(MeshObjects& meshOwner) {
  const FitEnabledGuard fitGuard(true);
  const auto            hier      = humanoidHierarchy();
  auto otherRigCacheBytes = [](const Skeleton& s) noexcept -> size_t {
    return s.reachRigCache().cachedBytes() + s.footIkRigCache().cachedBytes() +
           s.aimWalkRigCache().cachedBytes() + s.bowDrawRigCache().cachedBytes() +
           s.gazeRigCache().cachedBytes() + s.flinchRigCache().cachedBytes() +
           s.leanRigCache().cachedBytes() + s.aimRigCache().cachedBytes() +
           s.quiverHandRigCache().cachedBytes();
    };

  // Isolated direct HitZones::setSkeleton() accounting without Pose/MdlVisual rig caches
  {
    Skeleton     isoSkel      = makeSkeleton(hier, "HUMANS_ISO.MDS");
    const size_t isoBaseBytes = isoSkel.probeCpuBytes();
    HitZones     hzIso;
    hzIso.setSkeleton(&isoSkel);
    const size_t isoHzBytes = isoSkel.hitZonesCache().cachedBytes();
    require(isoHzBytes > 0 && otherRigCacheBytes(isoSkel) == 0 && isoSkel.hitZonesFitCache().cachedBytes() == 0,
            "isolated HitZones::setSkeleton must populate only hitZonesCache");
    require(isoSkel.probeCpuBytes() == isoBaseBytes + isoHzBytes,
            "isolated Skeleton::probeCpuBytes() must increase by exact hitZonesCache().cachedBytes()");
    }

  Skeleton   skel      = makeSkeleton(hier, "HUMANS_SHARE.MDS");
  const auto bodyProto = makeBodyProto(skel, 15.f, 6.5f, "BODY_SHARE", true);
  const auto headProto = makeHeadProto(11.f, "HEAD_SHARE");
  const auto rig       = makeHumanoidRenderRig(hier, 1.1f);

  const size_t baseCpuBytes = skel.probeCpuBytes();
  require(skel.hitZonesCache().cachedBytes() == 0 && skel.hitZonesFitCache().cachedBytes() == 0 &&
          otherRigCacheBytes(skel) == 0,
          "fresh Skeleton caches must report 0 bytes");

  MdlVisual vis1, vis2;
  HitZonesSharedCacheContract::bindVisual(vis1, &skel, meshOwner, bodyProto.get(), headProto.get(), rig.get());
  HitZonesSharedCacheContract::bindVisual(vis2, &skel, meshOwner, bodyProto.get(), headProto.get(), rig.get());

  const size_t hzCacheBytes   = skel.hitZonesCache().cachedBytes();
  const size_t bindOtherBytes = otherRigCacheBytes(skel);
  require(hzCacheBytes > 0, "hitZonesCache().cachedBytes() must be > 0 after bind");
  require(skel.probeCpuBytes() == baseCpuBytes + bindOtherBytes + hzCacheBytes,
          "Skeleton::probeCpuBytes() must increase by exact otherRigCaches + hitZonesCache().cachedBytes()");

  vis1.fitHitZones();
  vis2.fitHitZones();

  const size_t fitCacheBytes = skel.hitZonesFitCache().cachedBytes();
  const size_t fitOtherBytes = otherRigCacheBytes(skel);
  require(fitCacheBytes > 0, "hitZonesFitCache().cachedBytes() must be > 0 after fitHitZones");
  require(fitOtherBytes == bindOtherBytes, "fitHitZones must not alter other rig caches");
  require(skel.probeCpuBytes() == baseCpuBytes + fitOtherBytes + hzCacheBytes + fitCacheBytes,
          "Skeleton::probeCpuBytes() must increase by exact otherRigCaches + hitZonesCache() + hitZonesFitCache()");

  const auto& hz1 = HitZonesSharedCacheContract::hitZones(vis1);
  const auto& hz2 = HitZonesSharedCacheContract::hitZones(vis2);
  require(HitZonesSharedCacheContract::basePtr(hz1) != nullptr &&
          HitZonesSharedCacheContract::basePtr(hz1) == HitZonesSharedCacheContract::basePtr(hz2),
          "MdlVisual instances on same Skeleton must share BaseModel pointer");
  require(HitZonesSharedCacheContract::fittedPtr(hz1) != nullptr &&
          HitZonesSharedCacheContract::fittedPtr(hz1) == HitZonesSharedCacheContract::fittedPtr(hz2),
          "MdlVisual instances with same (skel,body,head,rig) must share FittedRadii pointer");

  // Copy construction / copy assignment of Skeleton must clear caches; move must transfer them cleanly
  {
    Skeleton skCopy(skel);
    require(skCopy.hitZonesCache().cachedBytes() == 0, "Skeleton copy ctor must clear hitZonesCache");
    require(skCopy.hitZonesFitCache().cachedBytes() == 0, "Skeleton copy ctor must clear hitZonesFitCache");
    require(skCopy.probeCpuBytes() == baseCpuBytes, "Skeleton copy ctor probeCpuBytes must equal base");

    Skeleton skAssign = makeSkeleton(hier, "HUMANS_OTHER.MDS");
    {
      MdlVisual tmp;
      HitZonesSharedCacheContract::bindVisual(tmp, &skAssign, meshOwner, bodyProto.get(), headProto.get(), rig.get());
      tmp.fitHitZones();
      require(skAssign.hitZonesCache().cachedBytes() > 0 && skAssign.hitZonesFitCache().cachedBytes() > 0,
              "pre-assign target Skeleton caches must be populated");
    }
    skAssign = skel;
    require(skAssign.hitZonesCache().cachedBytes() == 0, "Skeleton copy assign must clear hitZonesCache");
    require(skAssign.hitZonesFitCache().cachedBytes() == 0, "Skeleton copy assign must clear hitZonesFitCache");
    require(skAssign.probeCpuBytes() == baseCpuBytes, "Skeleton copy assign probeCpuBytes must equal base");

    Skeleton skMoved(std::move(skel));
    require(skMoved.hitZonesCache().cachedBytes() == hzCacheBytes,
            "Skeleton move ctor must transfer hitZonesCache bytes");
    require(skMoved.hitZonesFitCache().cachedBytes() == fitCacheBytes,
            "Skeleton move ctor must transfer hitZonesFitCache bytes");
    require(skel.hitZonesCache().cachedBytes() == 0 && skel.hitZonesFitCache().cachedBytes() == 0,
            "moved-from Skeleton caches must be 0");

    HitZones hzOnMoved;
    hzOnMoved.setSkeleton(&skMoved);
    require(HitZonesSharedCacheContract::basePtr(hzOnMoved) == HitZonesSharedCacheContract::basePtr(hz1),
            "moved Skeleton must retain exact same BaseModel pointer");

    Skeleton skMoveAssign = makeSkeleton(hier, "HUMANS_MOVE_ASSIGN.MDS");
    skMoveAssign = std::move(skMoved);
    require(skMoveAssign.hitZonesCache().cachedBytes() == hzCacheBytes &&
            skMoveAssign.hitZonesFitCache().cachedBytes() == fitCacheBytes,
            "Skeleton move assign must transfer both caches");
    require(skMoved.hitZonesCache().cachedBytes() == 0 && skMoved.hitZonesFitCache().cachedBytes() == 0,
            "moved-from Skeleton after move assign must have 0 cache bytes");
    }

  // Temporary Skeleton destruction safety: HitZones survives Skeleton destruction for all read methods
  {
    HitZones                hzSurvive;
    std::vector<Tempest::Matrix4x4> posedTr;
    std::vector<HitZones::Posed>    posedBefore, posedAfter;
    std::string                     dumpBefore, dumpAfter, covBefore, covAfter;
    Tempest::Vec3                   headCenterBefore, headCenterAfter;
    float                           rayTBefore = 0.f, rayTAfter = 0.f;
    size_t                          rayBoneBefore = 0, rayBoneAfter = 0;
    HitZones::Zone                  rayZoneBefore = HitZones::None, rayZoneAfter = HitZones::None;
    size_t                          closestBefore = 0, closestAfter = 0;

    std::vector<HitZones::Shape>    covShape;
    const std::vector<Tempest::Vec3> covPts = {{0.f, 0.f, 0.f}, {5.f, 4.f, 0.f}, {-5.f, 4.f, 0.f}, {0.f, 4.f, 5.f}};

    {
      Skeleton tempSkel = makeSkeleton(hier, "TEMP_SKEL.MDS");
      posedTr           = tempSkel.tr;
      const auto tempBody = makeBodyProto(tempSkel, 15.f, 6.5f, "TEMP_BODY", false);
      covShape.push_back({&tempBody->nodePoints, size_t(-1), nullptr});
      covShape.push_back({nullptr, tempSkel.BIP01_HEAD, &covPts});

      hzSurvive.setSkeleton(&tempSkel);
      hzSurvive.fit(covShape);
      require(hzSurvive.isValid(), "HitZones bound to temp Skeleton must be valid");

      rayZoneBefore = hzSurvive.rayTest(posedTr.data(), posedTr.size(), 1.f,
                                        {0.f, 120.f, -80.f}, {0.f, 120.f, 80.f}, rayTBefore, &rayBoneBefore);
      closestBefore = hzSurvive.closestBone(posedTr.data(), posedTr.size(), 1.f, {0.f, 120.f, 5.f});
      require(hzSurvive.center(posedTr.data(), posedTr.size(), HitZones::Head, headCenterBefore),
              "center(Head) must succeed before Skeleton destruction");
      hzSurvive.posed(posedTr.data(), posedTr.size(), 1.f, posedBefore);
      dumpBefore = hzSurvive.dump(posedTr.data(), posedTr.size(), 1.f);
      covBefore  = hzSurvive.coverage(posedTr.data(), posedTr.size(), 1.f, covShape);

      // tempSkel and tempBody destroyed at scope exit (keep a copy of nodePoints for covShape)
      covShape.clear();
      covShape.push_back({nullptr, posedTr.size() > 7 ? size_t(7) : size_t(0), &covPts});
      covBefore = hzSurvive.coverage(posedTr.data(), posedTr.size(), 1.f, covShape);
    }

    require(hzSurvive.isValid(), "HitZones must remain valid after Skeleton destruction");
    rayZoneAfter = hzSurvive.rayTest(posedTr.data(), posedTr.size(), 1.f,
                                     {0.f, 120.f, -80.f}, {0.f, 120.f, 80.f}, rayTAfter, &rayBoneAfter);
    closestAfter = hzSurvive.closestBone(posedTr.data(), posedTr.size(), 1.f, {0.f, 120.f, 5.f});
    require(hzSurvive.center(posedTr.data(), posedTr.size(), HitZones::Head, headCenterAfter),
            "center(Head) must succeed after Skeleton destruction");
    hzSurvive.posed(posedTr.data(), posedTr.size(), 1.f, posedAfter);
    dumpAfter = hzSurvive.dump(posedTr.data(), posedTr.size(), 1.f);
    covAfter  = hzSurvive.coverage(posedTr.data(), posedTr.size(), 1.f, covShape);

    require(rayZoneAfter == rayZoneBefore && floatBitsEqual(rayTAfter, rayTBefore) && rayBoneAfter == rayBoneBefore,
            "rayTest must remain identical after Skeleton destruction");
    require(closestAfter == closestBefore, "closestBone must remain identical after Skeleton destruction");
    require(vecBitsEqual(headCenterAfter, headCenterBefore), "center must remain identical after Skeleton destruction");
    require(posedAfter.size() == posedBefore.size(), "posed count must remain identical after Skeleton destruction");
    require(dumpAfter == dumpBefore, "dump must remain identical after Skeleton destruction");
    require(covAfter == covBefore, "coverage must remain identical after Skeleton destruction");
    }
  }

// ============================================================================
// Criterion 4: ABA-Safety & Bounded Eviction
// ============================================================================

void testAbaSafetyAndBoundedEviction(MeshObjects& meshOwner) {
  const FitEnabledGuard fitGuard(true);
  const auto            hier = humanoidHierarchy();
  const Skeleton        skel = makeSkeleton(hier, "HUMANS_ABA.MDS");

  // 1) Monotonic non-zero cacheId() on ProtoMesh and RenderRig
  const auto p1  = makeFastBodyProto(skel, 8.f, "ABA_P1");
  const auto p2  = makeFastBodyProto(skel, 12.f, "ABA_P2");
  const auto p3  = makeHeadProto(10.f, "ABA_H3");
  require(p1->cacheId() != 0 && p2->cacheId() > p1->cacheId() && p3->cacheId() > p2->cacheId(),
          "ProtoMesh::cacheId() must be strictly monotonic and non-zero");

  auto rig1 = makeHumanoidRenderRig(hier, 1.0f);
  auto rig2 = makeHumanoidRenderRig(hier, 1.2f);
  require(rig1->cacheId() != 0 && rig2->cacheId() > rig1->cacheId(),
          "RenderRig::cacheId() must be strictly monotonic and non-zero");

  // 2) Placement-new ProtoMesh ABA-safety test at the EXACT same memory address
  {
    alignas(ProtoMesh) std::byte protoStorage[sizeof(ProtoMesh)];

    asset::ModelMesh libThin;
    {
      asset::SoftSkinMesh skin;
      skin.mesh.sub_meshes.resize(1);
      skin.mesh.bbox.min = {-30.f, 0.f, -30.f};
      skin.mesh.bbox.max = {30.f, 180.f, 30.f};
      const size_t pelvis = skel.findNode("BIP01 PELVIS");
      const auto   pts    = ringPointsAroundBone(4.f, 6.f, 9);
      std::vector<Tempest::Vec3> mpts;
      for(const auto& lp : pts) {
        Tempest::Vec3 mp = lp;
        skel.tr[pelvis].project(mp);
        mpts.push_back(mp);
        skin.weights.push_back({asset::SkinWeight{1.f, {lp.x, lp.y, lp.z}, uint8_t(pelvis)}});
        }
      appendBoxTriangles(skin.mesh, mpts);
      libThin.meshes.push_back(std::move(skin));
    }

    asset::ModelMesh libWide;
    {
      asset::SoftSkinMesh skin;
      skin.mesh.sub_meshes.resize(1);
      skin.mesh.bbox.min = {-40.f, 0.f, -40.f};
      skin.mesh.bbox.max = {40.f, 180.f, 40.f};
      const size_t pelvis = skel.findNode("BIP01 PELVIS");
      const auto   pts    = ringPointsAroundBone(22.f, 6.f, 9);
      std::vector<Tempest::Vec3> mpts;
      for(const auto& lp : pts) {
        Tempest::Vec3 mp = lp;
        skel.tr[pelvis].project(mp);
        mpts.push_back(mp);
        skin.weights.push_back({asset::SkinWeight{1.f, {lp.x, lp.y, lp.z}, uint8_t(pelvis)}});
        }
      appendBoxTriangles(skin.mesh, mpts);
      libWide.meshes.push_back(std::move(skin));
    }

    ProtoMesh* pA = new (protoStorage) ProtoMesh(libThin, nullptr, "ABA_THIN");
    const void*    addrA     = pA;
    const uint64_t idA       = pA->cacheId();
    const void*    fittedA   = nullptr;
    float          pelvisRadA = 0.f;
    {
      MdlVisual visA;
      HitZonesSharedCacheContract::bindVisual(visA, &skel, meshOwner, pA, nullptr, nullptr);
      visA.fitHitZones();
      const auto& hz = HitZonesSharedCacheContract::hitZones(visA);
      fittedA        = HitZonesSharedCacheContract::fittedPtr(hz);
      require(fittedA != nullptr, "ABA thin ProtoMesh must produce FittedRadii");
      for(size_t i = 0; i < HitZonesSharedCacheContract::capsuleCount(hz); ++i) {
        const auto c = HitZonesSharedCacheContract::capsuleAt(hz, i);
        if(c.owner == skel.findNode("BIP01 PELVIS") && c.fitted) {
          pelvisRadA = c.r;
          break;
          }
        }
      require(pelvisRadA > 0.f && pelvisRadA < 8.f, "thin ProtoMesh pelvis fitted radius must be ~4 cm");
    }
    pA->~ProtoMesh();

    ProtoMesh* pB = std::launder(new (protoStorage) ProtoMesh(libWide, nullptr, "ABA_WIDE"));
    require(static_cast<const void*>(pB) == addrA, "placement-new ProtoMesh B must occupy exact same address as A");
    require(pB->cacheId() > idA, "re-used address ProtoMesh B must have strictly greater cacheId()");
    {
      MdlVisual visB;
      HitZonesSharedCacheContract::bindVisual(visB, &skel, meshOwner, pB, nullptr, nullptr);
      visB.fitHitZones();
      const auto& hz      = HitZonesSharedCacheContract::hitZones(visB);
      const void* fittedB = HitZonesSharedCacheContract::fittedPtr(hz);
      require(fittedB != nullptr && fittedB != fittedA,
              "placement-new ProtoMesh B at same address must NOT hit stale FittedRadii of A");
      float pelvisRadB = 0.f;
      for(size_t i = 0; i < HitZonesSharedCacheContract::capsuleCount(hz); ++i) {
        const auto c = HitZonesSharedCacheContract::capsuleAt(hz, i);
        if(c.owner == skel.findNode("BIP01 PELVIS") && c.fitted) {
          pelvisRadB = c.r;
          break;
          }
        }
      require(pelvisRadB > 18.f, "wide ProtoMesh pelvis fitted radius must reflect B (~22 cm), not A");
    }
    pB->~ProtoMesh();
    }

  // 3) RenderRig destruction & reallocation ABA-safety test
  {
    const uint64_t rig1Id = rig1->cacheId();
    MdlVisual visR1;
    HitZonesSharedCacheContract::bindVisual(visR1, &skel, meshOwner, p1.get(), nullptr, rig1.get());
    visR1.fitHitZones();
    const void* fittedR1 = HitZonesSharedCacheContract::fittedPtr(HitZonesSharedCacheContract::hitZones(visR1));
    require(fittedR1 != nullptr, "RenderRig 1 fit must succeed");

    rig1.reset();
    auto rig3 = makeHumanoidRenderRig(hier, 1.35f);
    require(rig3->cacheId() > rig1Id, "newly built RenderRig after destruction must have strictly greater cacheId()");

    MdlVisual visR3;
    HitZonesSharedCacheContract::bindVisual(visR3, &skel, meshOwner, p1.get(), nullptr, rig3.get());
    visR3.fitHitZones();
    const void* fittedR3 = HitZonesSharedCacheContract::fittedPtr(HitZonesSharedCacheContract::hitZones(visR3));
    require(fittedR3 != nullptr && fittedR3 != fittedR1,
            "newly built RenderRig must NOT hit stale FittedRadii of destroyed RenderRig");
    }

  // 4) Bounded eviction (> MaxEntries = 128) + hot re-fit 0-alloc hit
  {
    const Skeleton skelEvict = makeSkeleton(hier, "HUMANS_EVICT.MDS");
    constexpr size_t kTotalDistinct = 200;
    std::vector<std::unique_ptr<ProtoMesh>> protos;
    protos.reserve(kTotalDistinct);
    for(size_t i = 0; i < kTotalDistinct; ++i) {
      const float r = 4.f + 0.1f * float(i);
      protos.push_back(makeFastBodyProto(skelEvict, r, "EVICT_" + std::to_string(i)));
      }

    // Fit entry 0 as hot entry
    MdlVisual visHot;
    HitZonesSharedCacheContract::bindVisual(visHot, &skelEvict, meshOwner, protos[0].get(), nullptr, nullptr);
    visHot.fitHitZones();
    const void* fittedHot = HitZonesSharedCacheContract::fittedPtr(HitZonesSharedCacheContract::hitZones(visHot));
    require(fittedHot != nullptr, "hot entry must produce FittedRadii");

    // Fit entries 1..100
    MdlVisual visWork;
    for(size_t i = 1; i <= 100; ++i) {
      HitZonesSharedCacheContract::bindVisual(visWork, &skelEvict, meshOwner, protos[i].get(), nullptr, nullptr);
      visWork.fitHitZones();
      }
    // Refresh hot entry 0 so its lastUse is newer than entries 1..100
    visHot.fitHitZones();
    // Fit entries 101..199 (total 200 distinct entries -> evicts oldest 72 cold entries)
    for(size_t i = 101; i < kTotalDistinct; ++i) {
      HitZonesSharedCacheContract::bindVisual(visWork, &skelEvict, meshOwner, protos[i].get(), nullptr, nullptr);
      visWork.fitHitZones();
      }

    const size_t cachedCount = skelEvict.hitZonesFitCache().entries.size();
    require(cachedCount <= Skeleton::HitZonesFitCache::MaxEntries,
            "hitZonesFitCache entry count must be bounded by MaxEntries (128)");
    require(cachedCount == Skeleton::HitZonesFitCache::MaxEntries,
            "after 200 distinct fits, hitZonesFitCache should hold exactly MaxEntries (128)");

    const size_t boundedBytes = skelEvict.hitZonesFitCache().cachedBytes();
    require(boundedBytes > 0 && boundedBytes < 512 * 1024,
            "hitZonesFitCache().cachedBytes() must stay strictly bounded after 200 distinct fits");

    // Re-fit hot entry 0: must still be in cache and perform 0 heap allocations
    uint64_t allocs = 0, bytes = 0;
    {
      ScopedAllocCounter c(allocs, bytes);
      visHot.fitHitZones();
    }
    if(kCanCountAllocs)
      require(allocs == 0, "hot entry re-fit after 200-entry eviction pressure must perform 0 heap allocations");
    require(HitZonesSharedCacheContract::fittedPtr(HitZonesSharedCacheContract::hitZones(visHot)) == fittedHot,
            "hot entry must still share exact FittedRadii pointer after eviction");
    }
  }

// ============================================================================
// Criterion 5: Concurrent First-Bind & Fit Stress (8 threads)
// ============================================================================

void testConcurrentFirstBindAndFit(MeshObjects& meshOwner) {
  const FitEnabledGuard fitGuard(true);
  const auto            hier = humanoidHierarchy();
  const Skeleton        freshSkel = makeSkeleton(hier, "HUMANS_CONCURRENT.MDS");

  constexpr size_t kCombos  = 4;
  constexpr size_t kThreads = 8;

  std::array<std::unique_ptr<ProtoMesh>, 2> bodies = {
    makeBodyProto(freshSkel, 14.f, 6.f, "CONC_BODY_0", true),
    makeBodyProto(freshSkel, 19.f, 8.f, "CONC_BODY_1", false),
    };
  std::array<std::unique_ptr<ProtoMesh>, 2> heads = {
    makeHeadProto(10.f, "CONC_HEAD_0"),
    makeHeadProto(13.f, "CONC_HEAD_1"),
    };
  const auto rig = makeHumanoidRenderRig(hier, 1.08f);

  struct ComboDef final {
    const ProtoMesh* body;
    const ProtoMesh* head;
    const RenderRig* rig;
    };
  const std::array<ComboDef, kCombos> combos = {{
    {bodies[0].get(), heads[0].get(), nullptr},
    {bodies[1].get(), heads[1].get(), nullptr},
    {bodies[0].get(), heads[1].get(), rig.get()},
    {bodies[1].get(), heads[0].get(), rig.get()},
    }};

  struct ThreadResult final {
    const void*                    basePtr = nullptr;
    std::array<const void*, kCombos> fittedPtrs{};
    std::array<float, kCombos>       rayT{};
    std::array<HitZones::Zone, kCombos> rayZ{};
    };
  std::array<ThreadResult, kThreads> results{};
  std::atomic<size_t>                ready{0};
  std::atomic<bool>                  go{false};

  std::vector<std::thread> threads;
  threads.reserve(kThreads);
  for(size_t tid = 0; tid < kThreads; ++tid) {
    threads.emplace_back([&, tid]() {
      ready.fetch_add(1, std::memory_order_acq_rel);
      while(!go.load(std::memory_order_acquire))
        std::this_thread::yield();

      HitZones hzDirect;
      hzDirect.setSkeleton(&freshSkel);
      results[tid].basePtr = HitZonesSharedCacheContract::basePtr(hzDirect);

      for(size_t iter = 0; iter < 4; ++iter) {
        for(size_t step = 0; step < kCombos; ++step) {
          const size_t idx = (step + tid) % kCombos;
          MdlVisual    vis;
          HitZonesSharedCacheContract::bindVisual(vis, &freshSkel, meshOwner,
                                                  combos[idx].body, combos[idx].head, combos[idx].rig);
          vis.fitHitZones();
          const auto& hz = HitZonesSharedCacheContract::hitZones(vis);
          results[tid].fittedPtrs[idx] = HitZonesSharedCacheContract::fittedPtr(hz);

          float t = 0.f;
          results[tid].rayZ[idx] = vis.rayHitZone({0.f, 120.f, -80.f}, {0.f, 120.f, 80.f}, t);
          results[tid].rayT[idx] = t;

          Tempest::Vec3 cPos;
          doNotOptimize(vis.hitZoneCenter(HitZones::Body, cPos));
          }
        }
      });
    }

  while(ready.load(std::memory_order_acquire) < kThreads)
    std::this_thread::yield();
  go.store(true, std::memory_order_release);

  for(auto& th : threads)
    th.join();

  for(size_t tid = 0; tid < kThreads; ++tid) {
    require(results[tid].basePtr != nullptr && results[tid].basePtr == results[0].basePtr,
            "all 8 threads must observe identical BaseModel pointer on concurrent first bind");
    for(size_t c = 0; c < kCombos; ++c) {
      require(results[tid].fittedPtrs[c] != nullptr && results[tid].fittedPtrs[c] == results[0].fittedPtrs[c],
              "all 8 threads must observe identical FittedRadii pointer for each combo");
      require(results[tid].rayZ[c] == results[0].rayZ[c] && floatBitsEqual(results[tid].rayT[c], results[0].rayT[c]),
              "all 8 threads must observe identical rayTest results");
      }
    }
  }

// ============================================================================
// Criterion 6: Bitwise / Exact Numerical Parity vs Reference Uncached Baseline
// ============================================================================

void compareHitZonesExact(const BaselineHitZones& baseHz, const HitZones& optHz,
                          const Tempest::Matrix4x4* tr, size_t numBones, float scale,
                          const Tempest::Matrix4x4* otherTr, size_t otherBones,
                          const char* label) {
  require(optHz.isValid() == !baseHz.caps.empty(), label);
  require(HitZonesSharedCacheContract::capsuleCount(optHz) == baseHz.caps.size(),
          "capsuleCount must match baseline");
  require(floatBitsEqual(HitZonesSharedCacheContract::creatureSize(optHz), baseHz.size),
          "creatureSize must be bitwise identical to baseline");

  for(size_t i = 0; i < baseHz.caps.size(); ++i) {
    const auto& bc = baseHz.caps[i];
    const auto  oc = HitZonesSharedCacheContract::capsuleAt(optHz, i);
    require(oc.a.bone == bc.a.bone && vecBitsEqual(oc.a.at, bc.a.at), "capsule a must match baseline");
    require(oc.b.bone == bc.b.bone && vecBitsEqual(oc.b.at, bc.b.at), "capsule b must match baseline");
    require(floatBitsEqual(oc.r, bc.r), "capsule r must be bitwise identical to baseline");
    require(floatBitsEqual(oc.guess, bc.guess), "capsule guess must be bitwise identical to baseline");
    require(oc.zone == bc.zone, "capsule zone must match baseline");
    require(oc.owner == bc.owner, "capsule owner must match baseline");
    require(oc.fitted == bc.fitted, "capsule fitted flag must match baseline");
    }

  // rayTest across head, body, limb, miss, inside-sphere, degenerate, nullptr, truncated numBones
  struct RayCase final {
    Tempest::Vec3 from, to;
    float         s;
    size_t        nBones;
    bool          nullTr;
    };
  const std::array<RayCase, 9> rays = {{
    {{  0.f, 165.f, -80.f}, {  0.f, 165.f,  80.f}, scale, numBones, false}, // Head
    {{  0.f, 115.f, -80.f}, {  0.f, 115.f,  80.f}, scale, numBones, false}, // Body
    {{ -10.f, 60.f, -80.f}, { -10.f, 60.f,  80.f}, scale, numBones, false}, // Limb
    {{ 200.f, 200.f, -80.f},{ 200.f, 200.f, 80.f}, scale, numBones, false}, // Miss
    {{   0.f, 115.f,   0.f},{   0.f, 115.f, 80.f}, scale, numBones, false}, // Inside capsule (t == 0)
    {{   0.f, 115.f,   0.f},{   0.f, 115.f, 0.0005f}, scale, numBones, false}, // Degenerate ray
    {{   0.f, 115.f, -80.f},{   0.f, 115.f,  80.f}, scale, numBones > 6 ? 6 : numBones, false}, // Truncated numBones
    {{   0.f, 115.f, -80.f},{   0.f, 115.f,  80.f}, 1.35f, numBones, false}, // Scaled != 1
    {{   0.f, 115.f, -80.f},{   0.f, 115.f,  80.f}, scale, numBones, true},  // Null tr
    }};

  for(const auto& rc : rays) {
    const Tempest::Matrix4x4* useTr = rc.nullTr ? nullptr : tr;
    float  tb = -999.f, to = -999.f;
    size_t bb = 999,    bo = 999;
    const auto zb = baseHz.rayTest(useTr, rc.nBones, rc.s, rc.from, rc.to, tb, &bb);
    const auto zo = optHz.rayTest(useTr, rc.nBones, rc.s, rc.from, rc.to, to, &bo);
    require(zo == zb && floatBitsEqual(to, tb) && bo == bb,
            "rayTest must be bitwise identical to baseline");
    }

  // closestBone
  for(const auto& pt : std::array<Tempest::Vec3, 4>{{
        {0.f, 165.f, 3.f}, {0.f, 115.f, 8.f}, {-20.f, 140.f, 2.f}, {10.f, 30.f, 4.f}}}) {
    require(optHz.closestBone(tr, numBones, scale, pt) == baseHz.closestBone(tr, numBones, scale, pt),
            "closestBone must match baseline");
    }
  require(optHz.closestBone(nullptr, numBones, scale, {0.f, 0.f, 0.f}) ==
          baseHz.closestBone(nullptr, numBones, scale, {0.f, 0.f, 0.f}),
          "closestBone(nullptr) must match baseline");

  // center
  for(const HitZones::Zone z : {HitZones::Head, HitZones::Body, HitZones::Limb, HitZones::None}) {
    Tempest::Vec3 cb{1.f, 2.f, 3.f}, co{1.f, 2.f, 3.f};
    const bool    okB = baseHz.center(tr, numBones, z, cb);
    const bool    okO = optHz.center(tr, numBones, z, co);
    require(okO == okB && (!okB || vecBitsEqual(co, cb)), "center() must be bitwise identical to baseline");
    }

  // posed & horizontalBodyGap
  std::vector<HitZones::Posed> pb, po;
  baseHz.posed(tr, numBones, scale, pb);
  optHz.posed(tr, numBones, scale, po);
  require(po.size() == pb.size(), "posed size must match baseline");
  for(size_t i = 0; i < pb.size(); ++i) {
    require(vecBitsEqual(po[i].a, pb[i].a) && vecBitsEqual(po[i].b, pb[i].b) &&
            floatBitsEqual(po[i].r, pb[i].r) && po[i].zone == pb[i].zone && po[i].bone == pb[i].bone,
            "posed capsule must be bitwise identical to baseline");
    }

  if(otherTr != nullptr) {
    std::vector<HitZones::Posed> pb2, po2;
    baseHz.posed(otherTr, otherBones, 1.f, pb2);
    optHz.posed(otherTr, otherBones, 1.f, po2);
    const float gapB = HitZones::horizontalBodyGap(pb, pb2, {40.f, 0.f, 15.f});
    const float gapO = HitZones::horizontalBodyGap(po, po2, {40.f, 0.f, 15.f});
    require(floatBitsEqual(gapO, gapB), "horizontalBodyGap must be bitwise identical to baseline");
    }

  // dump
  require(optHz.dump(tr, numBones, scale) == baseHz.dump(tr, numBones, scale),
          "dump() string must match baseline");
  }

void testExactParityVsBaseline(MeshObjects& meshOwner) {
  const FitEnabledGuard fitGuard(true);

  // 1) Multi-rig direct HitZones parity (humanoid, monster, unordered)
  const auto humHier  = humanoidHierarchy();
  const auto monHier  = monsterHierarchy();
  const auto unordHier = unorderedHierarchy();

  const Skeleton humSkel   = makeSkeleton(humHier, "HUMANS_PAR.MDS");
  const Skeleton monSkel   = makeSkeleton(monHier, "MONSTER_PAR.MDS");
  const Skeleton unordSkel = makeSkeleton(unordHier, "UNORD_PAR.MDS");

  for(const Skeleton* sk : {&humSkel, &monSkel, &unordSkel}) {
    BaselineHitZones baseHz;
    HitZones         optHz;
    baseHz.setSkeleton(sk);
    optHz.setSkeleton(sk);

    // Posed transform with rotation + translation + scale
    std::vector<Tempest::Matrix4x4> posedTr = sk->tr;
    Tempest::Matrix4x4 rot;
    rot.identity();
    rot.translate(15.f, 0.f, -10.f);
    rot.rotateOY(32.f);
    for(auto& m : posedTr) {
      Tempest::Matrix4x4 tmp = rot;
      tmp.mul(m);
      m = tmp;
      }

    compareHitZonesExact(baseHz, optHz, posedTr.data(), posedTr.size(), 1.15f,
                         sk->tr.data(), sk->tr.size(), sk->name().data());

    const auto body = makeBodyProto(*sk, 15.5f, 6.2f, "PAR_BODY", false);
    const std::vector<HitZones::Shape> sh = {{&body->nodePoints, size_t(-1), nullptr}};
    baseHz.fit(sh);
    optHz.fit(sh);
    compareHitZonesExact(baseHz, optHz, posedTr.data(), posedTr.size(), 1.f,
                         sk->tr.data(), sk->tr.size(), sk->name().data());
    require(optHz.coverage(posedTr.data(), posedTr.size(), 1.f, sh) ==
            baseHz.coverage(posedTr.data(), posedTr.size(), 1.f),
            "coverage() must match baseline string exactly");
    }

  // 2) Full MdlVisual::fitHitZones() & MdlVisual::hitZonesDump() parity across all modes:
  //    fit on/off, bodyRig == nullptr, bodyRig != nullptr zero Hands, bodyRig != nullptr non-zero Hands
  const auto bodyProto = makeBodyProto(humSkel, 16.f, 7.f, "PAR_VIS_BODY", true);
  const auto headProto = makeHeadProto(11.5f, "PAR_VIS_HEAD");
  const auto rig       = makeHumanoidRenderRig(humHier, 1.12f);

  struct ModeCase final {
    const RenderRig* rig;
    float            hold;
    float            world;
    bool             fitOn;
    float            scale;
    const char*      name;
    };
  const std::array<ModeCase, 6> modes = {{
    {nullptr,   0.f, 0.f, true,  1.0f, "noRig_fitOn"},
    {nullptr,   0.f, 0.f, false, 1.0f, "noRig_fitOff"},
    {rig.get(), 0.f, 0.f, true,  1.0f, "withRig_zeroHands_fitOn"},
    {rig.get(), 0.f, 0.f, false, 1.0f, "withRig_zeroHands_fitOff"},
    {rig.get(), 0.8f, 0.5f, true, 1.15f, "withRig_activeHands_fitOn"},
    {rig.get(), 0.f, 1.0f, false, 0.9f, "withRig_activeHands_fitOff"},
    }};

  for(const auto& mc : modes) {
    HitZones::setFitEnabled(mc.fitOn);

    MdlVisual vis;
    HitZonesSharedCacheContract::bindVisual(vis, &humSkel, meshOwner, bodyProto.get(), headProto.get(), mc.rig);
    HitZonesSharedCacheContract::setHands(vis, mc.hold, mc.world);
    Tempest::Matrix4x4 obj = Tempest::Matrix4x4::mkIdentity();
    obj.translate(10.f, 0.f, -5.f);
    obj.rotateOY(25.f);
    obj.scale(mc.scale, mc.scale, mc.scale);
    HitZonesSharedCacheContract::setObjMatrix(vis, obj);
    vis.fitHitZones();

    BaselineHitZones baseHz;
    baseHz.setSkeleton(&humSkel);
    const RenderRig::Hands hands{mc.hold, {mc.world, mc.world}, 0.f, 0.f};
    baselineFitVisual(baseHz, &humSkel, bodyProto.get(), headProto.get(), mc.rig, hands);

    const auto& pose = HitZonesSharedCacheContract::pose(vis);
    const Tempest::Vec3 sx(obj.at(0, 0), obj.at(0, 1), obj.at(0, 2));
    const float         s = sx.length();

    compareHitZonesExact(baseHz, HitZonesSharedCacheContract::hitZones(vis),
                         pose.transform(), pose.boneCount(), s,
                         humSkel.tr.data(), humSkel.tr.size(), mc.name);

    const std::string expectedDump =
      baseHz.dump(pose.transform(), pose.boneCount(), s) +
      baseHz.coverage(pose.transform(), pose.boneCount(), s) +
      " body " + bodyProto->fname;
    const std::string actualDump = vis.hitZonesDump();
    require(actualDump == expectedDump, "MdlVisual::hitZonesDump() must match pre-change baseline string exactly");
    }
  }

// ============================================================================
// Criterion 7: Paired Before/After Headless CI Benchmark (1k & 10k NPCs)
// ============================================================================

struct BenchStats final {
  double p50Ms = 0.0;
  double p95Ms = 0.0;
  };

BenchStats computeStatsMs(std::vector<double> samplesMs) {
  std::sort(samplesMs.begin(), samplesMs.end());
  const size_t n = samplesMs.size();
  const auto   atPct = [&](double p) -> double {
    if(n == 0)
      return 0.0;
    const double idx = p * double(n - 1);
    const size_t lo  = size_t(idx);
    const size_t hi  = std::min(lo + 1, n - 1);
    const double f   = idx - double(lo);
    return samplesMs[lo] * (1.0 - f) + samplesMs[hi] * f;
    };
  return {atPct(0.50), atPct(0.95)};
  }

void runPairedNpcBench(size_t npcCount, MeshObjects& meshOwner) {
  using Clock = std::chrono::steady_clock;
  const size_t rounds = (npcCount <= 1000) ? 9 : 5;

  const auto     hier = humanoidHierarchy();
  const Skeleton skelTpl = makeSkeleton(hier, "HUMANS_BENCH.MDS");

  constexpr size_t kVariants = 4;
  std::array<std::unique_ptr<ProtoMesh>, kVariants> bodies;
  std::array<std::unique_ptr<ProtoMesh>, 2>         heads;
  for(size_t v = 0; v < kVariants; ++v)
    bodies[v] = makeBodyProto(skelTpl, 14.f + float(v) * 1.5f, 6.f + float(v) * 0.4f,
                              "BENCH_BODY_" + std::to_string(v), (v % 2) == 0);
  heads[0] = makeHeadProto(10.5f, "BENCH_HEAD_0");
  heads[1] = makeHeadProto(12.0f, "BENCH_HEAD_1");
  const auto rig = makeHumanoidRenderRig(hier, 1.08f);

  std::vector<BaselineHitZones> baseN(npcCount);
  std::vector<HitZones>         optN(npcCount);

  // Build a pool of MdlVisuals (exact npcCount for 1k; 1,000-entry pool cycled 10x for 10k to keep test RSS modest)
  const size_t           visPoolSize = std::min(npcCount, size_t(1000));
  std::vector<MdlVisual> visPool(visPoolSize);
  const Skeleton         warmPoolSkel = makeSkeleton(hier, "HUMANS_BENCH_POOL.MDS");
  for(size_t i = 0; i < visPoolSize; ++i) {
    const ProtoMesh* b = bodies[i % kVariants].get();
    const ProtoMesh* h = heads[i % 2].get();
    const RenderRig* r = (i % 2 == 0) ? rig.get() : nullptr;
    HitZonesSharedCacheContract::bindVisual(visPool[i], &warmPoolSkel, meshOwner, b, h, r);
    }

  uint64_t beforeAllocs = 0, beforeAllocBytes = 0;
  uint64_t afterAllocs  = 0, afterAllocBytes  = 0;
  uint64_t copyBeforeAllocs = 0, copyBeforeBytes = 0;
  uint64_t copyAfterAllocs  = 0, copyAfterBytes  = 0;
  uint64_t visAfterAllocs   = 0, visAfterBytes   = 0;

  double sink = 0.0;
  size_t retainedBeforeTotal = 0;
  size_t retainedAfterTotal  = 0;

  auto runBeforeOnce = [&](bool countAllocs) -> double {
    const auto t0 = Clock::now();
    if(countAllocs) {
      ScopedAllocCounter c(beforeAllocs, beforeAllocBytes);
      for(size_t i = 0; i < npcCount; ++i) {
        const ProtoMesh* b = bodies[i % kVariants].get();
        const ProtoMesh* h = heads[i % 2].get();
        const RenderRig* r = (i % 2 == 0) ? rig.get() : nullptr;
        baseN[i].setSkeleton(&skelTpl);
        baselineFitVisual(baseN[i], &skelTpl, b, h, r, RenderRig::Hands{});
        sink += double(baseN[i].caps[0].r);
        }
      } else {
      for(size_t i = 0; i < npcCount; ++i) {
        const ProtoMesh* b = bodies[i % kVariants].get();
        const ProtoMesh* h = heads[i % 2].get();
        const RenderRig* r = (i % 2 == 0) ? rig.get() : nullptr;
        baseN[i].setSkeleton(&skelTpl);
        baselineFitVisual(baseN[i], &skelTpl, b, h, r, RenderRig::Hands{});
        sink += double(baseN[i].caps[0].r);
        }
      }
    std::atomic_signal_fence(std::memory_order_seq_cst);
    const auto t1 = Clock::now();
    return std::chrono::duration<double, std::milli>(t1 - t0).count();
    };

  auto runAfterOnce = [&](bool countAllocs) -> double {
    Skeleton freshSkel = makeSkeleton(hier, "HUMANS_BENCH_OPT.MDS");
    auto exec = [&]() {
      for(size_t i = 0; i < npcCount; ++i) {
        const ProtoMesh* b = bodies[i % kVariants].get();
        const ProtoMesh* h = heads[i % 2].get();
        const RenderRig* r = (i % 2 == 0) ? rig.get() : nullptr;
        optN[i].setSkeleton(&freshSkel);
        const Skeleton::HitZonesFitKey key{
          b != nullptr ? b->cacheId() : uint64_t(0),
          h != nullptr ? h->cacheId() : uint64_t(0),
          (b != nullptr && r != nullptr) ? r->cacheId() : uint64_t(0)
          };
        auto cached = freshSkel.hitZonesFitCache().getOrBuild<HitZones::FittedRadii>(
          key,
          [&](size_t& bytes) {
            std::vector<HitZones::Shape>            shape;
            std::vector<std::vector<Tempest::Vec3>> byNode;
            std::vector<Tempest::Matrix4x4>         rigBind;
            if(b != nullptr && r != nullptr) {
              rigBind.resize(r->bones());
              const size_t rigCount = r->solve(freshSkel.tr.data(), freshSkel.tr.size(),
                                               rigBind.data(), RenderRig::Hands{})
                                      ? rigBind.size() : size_t(0);
              byNode.resize(freshSkel.tr.size());
              for(size_t j = 0; j < b->nodePoints.size() && j < rigCount; ++j) {
                const size_t node = r->sourceOf(j);
                if(node >= byNode.size())
                  continue;
                auto toNode = freshSkel.tr[node];
                toNode.inverse();
                toNode.mul(rigBind[j]);
                for(auto pt : b->nodePoints[j]) {
                  toNode.project(pt);
                  byNode[node].push_back(pt);
                  }
                }
              }
            if(b != nullptr) {
              shape.push_back({r != nullptr ? &byNode : &b->nodePoints, size_t(-1), nullptr});
              for(size_t a = 0; a < b->attach.size() && a < b->attachPoints.size(); ++a)
                if(!b->attach[a].hasNode)
                  shape.push_back({nullptr, freshSkel.findNode(b->attach[a].name), &b->attachPoints[a]});
              }
            if(h != nullptr)
              shape.push_back({nullptr, freshSkel.BIP01_HEAD, &h->points});
            return optN[i].buildFit(shape, bytes);
            });
        optN[i].applyFit(std::move(cached));
        sink += double(HitZonesSharedCacheContract::capsuleAt(optN[i], 0).r);
        }
      };

    const auto t0 = Clock::now();
    if(countAllocs) {
      ScopedAllocCounter c(afterAllocs, afterAllocBytes);
      exec();
      } else {
      exec();
      }
    std::atomic_signal_fence(std::memory_order_seq_cst);
    const auto t1 = Clock::now();
    if(countAllocs) {
      retainedAfterTotal = npcCount * sizeof(HitZones) +
                           freshSkel.hitZonesCache().cachedBytes() +
                           freshSkel.hitZonesFitCache().cachedBytes();
      }
    return std::chrono::duration<double, std::milli>(t1 - t0).count();
    };

  auto runMdlVisualWarmOnce = [&](bool countAllocs) -> double {
    // Prime cache first before counting warm steady-state
    for(size_t i = 0; i < std::min(visPoolSize, kVariants * 2); ++i)
      visPool[i].fitHitZones();

    const auto t0 = Clock::now();
    if(countAllocs) {
      ScopedAllocCounter c(visAfterAllocs, visAfterBytes);
      for(size_t i = 0; i < npcCount; ++i) {
        auto& v = visPool[i % visPoolSize];
        v.fitHitZones();
        sink += double(HitZonesSharedCacheContract::capsuleAt(HitZonesSharedCacheContract::hitZones(v), 0).r);
        }
      } else {
      for(size_t i = 0; i < npcCount; ++i) {
        auto& v = visPool[i % visPoolSize];
        v.fitHitZones();
        sink += double(HitZonesSharedCacheContract::capsuleAt(HitZonesSharedCacheContract::hitZones(v), 0).r);
        }
      }
    std::atomic_signal_fence(std::memory_order_seq_cst);
    const auto t1 = Clock::now();
    return std::chrono::duration<double, std::milli>(t1 - t0).count();
    };

  // Warmup & allocation count capture
  doNotOptimize(runBeforeOnce(true));
  retainedBeforeTotal = 0;
  for(const auto& b : baseN)
    retainedBeforeTotal += b.retainedBytes();

  doNotOptimize(runAfterOnce(true));
  doNotOptimize(runMdlVisualWarmOnce(true));

  if(kCanCountAllocs)
    require(visAfterAllocs == 0, "warm MdlVisual::fitHitZones() benchmark must perform 0 heap allocations");

  // Copy benchmark (N copies of fitted instances)
  std::vector<BaselineHitZones> baseCopyDst(npcCount);
  std::vector<HitZones>         optCopyDst(npcCount);

  auto runCopyBeforeOnce = [&](bool countAllocs) -> double {
    const auto t0 = Clock::now();
    if(countAllocs) {
      ScopedAllocCounter c(copyBeforeAllocs, copyBeforeBytes);
      for(size_t i = 0; i < npcCount; ++i) {
        baseCopyDst[i] = baseN[i];
        sink += double(baseCopyDst[i].caps[0].r);
        }
      } else {
      for(size_t i = 0; i < npcCount; ++i) {
        baseCopyDst[i] = baseN[i];
        sink += double(baseCopyDst[i].caps[0].r);
        }
      }
    std::atomic_signal_fence(std::memory_order_seq_cst);
    const auto t1 = Clock::now();
    return std::chrono::duration<double, std::milli>(t1 - t0).count();
    };

  auto runCopyAfterOnce = [&](bool countAllocs) -> double {
    const auto t0 = Clock::now();
    if(countAllocs) {
      ScopedAllocCounter c(copyAfterAllocs, copyAfterBytes);
      for(size_t i = 0; i < npcCount; ++i) {
        optCopyDst[i] = optN[i];
        sink += double(HitZonesSharedCacheContract::capsuleAt(optCopyDst[i], 0).r);
        }
      } else {
      for(size_t i = 0; i < npcCount; ++i) {
        optCopyDst[i] = optN[i];
        sink += double(HitZonesSharedCacheContract::capsuleAt(optCopyDst[i], 0).r);
        }
      }
    std::atomic_signal_fence(std::memory_order_seq_cst);
    const auto t1 = Clock::now();
    return std::chrono::duration<double, std::milli>(t1 - t0).count();
    };

  doNotOptimize(runCopyBeforeOnce(true));
  doNotOptimize(runCopyAfterOnce(true));
  if(kCanCountAllocs)
    require(copyAfterAllocs == 0, "HitZones copy benchmark must perform 0 heap allocations");

  std::vector<double> bindBefore(rounds), bindAfter(rounds), visWarmAfter(rounds);
  std::vector<double> copyBefore(rounds), copyAfter(rounds);
  for(size_t r = 0; r < rounds; ++r) {
    if((r % 2) == 0) {
      bindAfter[r]    = runAfterOnce(false);
      bindBefore[r]   = runBeforeOnce(false);
      visWarmAfter[r] = runMdlVisualWarmOnce(false);
      copyAfter[r]    = runCopyAfterOnce(false);
      copyBefore[r]   = runCopyBeforeOnce(false);
      } else {
      bindBefore[r]   = runBeforeOnce(false);
      bindAfter[r]    = runAfterOnce(false);
      visWarmAfter[r] = runMdlVisualWarmOnce(false);
      copyBefore[r]   = runCopyBeforeOnce(false);
      copyAfter[r]    = runCopyAfterOnce(false);
      }
    }

  const BenchStats sbBind = computeStatsMs(bindBefore);
  const BenchStats saBind = computeStatsMs(bindAfter);
  const BenchStats saVis  = computeStatsMs(visWarmAfter);
  const BenchStats sbCopy = computeStatsMs(copyBefore);
  const BenchStats saCopy = computeStatsMs(copyAfter);

  const double retainedBeforePerNpc = double(retainedBeforeTotal) / double(npcCount);
  const double retainedAfterPerNpc  = double(retainedAfterTotal) / double(npcCount);

  std::printf("[bench %zu NPCs] (%zu rounds, sink=%.3f):\n", npcCount, rounds, sink);
  std::printf("  bind+fit   before p50=%7.3f ms (p95=%7.3f ms, allocs=%llu, %llu B, retained=%.1f B/NPC)\n",
              sbBind.p50Ms, sbBind.p95Ms,
              static_cast<unsigned long long>(beforeAllocs),
              static_cast<unsigned long long>(beforeAllocBytes),
              retainedBeforePerNpc);
  std::printf("  bind+fit   after  p50=%7.3f ms (p95=%7.3f ms, allocs=%llu, %llu B, retained=%.1f B/NPC)\n",
              saBind.p50Ms, saBind.p95Ms,
              static_cast<unsigned long long>(afterAllocs),
              static_cast<unsigned long long>(afterAllocBytes),
              retainedAfterPerNpc);
  std::printf("  vis_warm   after  p50=%7.3f ms (p95=%7.3f ms, allocs=%llu, %llu B)\n",
              saVis.p50Ms, saVis.p95Ms,
              static_cast<unsigned long long>(visAfterAllocs),
              static_cast<unsigned long long>(visAfterBytes));
  std::printf("  copy       before p50=%7.3f ms (p95=%7.3f ms, allocs=%llu, %llu B)\n",
              sbCopy.p50Ms, sbCopy.p95Ms,
              static_cast<unsigned long long>(copyBeforeAllocs),
              static_cast<unsigned long long>(copyBeforeBytes));
  std::printf("  copy       after  p50=%7.3f ms (p95=%7.3f ms, allocs=%llu, %llu B)\n",
              saCopy.p50Ms, saCopy.p95Ms,
              static_cast<unsigned long long>(copyAfterAllocs),
              static_cast<unsigned long long>(copyAfterBytes));

  require(retainedAfterPerNpc * 10.0 < retainedBeforePerNpc,
          "optimized retained bytes/NPC must be >10x smaller than baseline");
  }

void testPairedNpcScaleBenchmark(MeshObjects& meshOwner) {
  const FitEnabledGuard fitGuard(true);
  runPairedNpcBench(1000, meshOwner);
  runPairedNpcBench(10000, meshOwner);
  }

} // namespace

int main() {
  Resources   res;
  MeshObjects cpuMeshObjects;

  testFootprintAndValueSemantics();
  testZeroAllocInvariants(cpuMeshObjects);
  testSharingLifetimeAndCacheAccounting(cpuMeshObjects);
  testAbaSafetyAndBoundedEviction(cpuMeshObjects);
  testConcurrentFirstBindAndFit(cpuMeshObjects);
  testExactParityVsBaseline(cpuMeshObjects);
  testPairedNpcScaleBenchmark(cpuMeshObjects);

  std::printf("HitZones shared cache contract: all checks passed\n");
  return EXIT_SUCCESS;
  }
