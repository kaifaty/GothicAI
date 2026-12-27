#pragma once

#include <Tempest/CommandBuffer>
#include <Tempest/Encoder>
#include <Tempest/Matrix4x4>
#include <Tempest/StorageBuffer>
#include <Tempest/Vec>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <string_view>
#include <vector>

#include "resourcetypes.h"

class SceneGlobals;

// Stage 2 of docs/physics-fx-architecture.md: GPU XPBD compute cloth solver & vertex-pulling
// G-buffer / shadow renderer (Vulkan + Apple Metal, zero readback, 0 VRAM & 0 GPU work when idle).
namespace ClothGpuCfg {

inline constexpr uint32_t MaxCloths       = 512u;
inline constexpr uint32_t MaxVerts        = 65536u;
inline constexpr uint32_t MaxGridSide     = 16u;
inline constexpr uint32_t MaxCapsules     = 8u;
inline constexpr float    FadeStartM      = 55.f;
inline constexpr float    FadeEndM        = 75.f;
inline constexpr float    MaxVisibleDistM = 140.f;
inline constexpr float    ShadowDistM     = 65.f;
inline constexpr float    TeleportResetCm = 150.f;

enum PinMode : uint32_t {
  PinTop    = 0u, // cape, vertical banner, curtain (row == 0)
  PinLeft   = 1u, // horizontal flag on pole (col == 0)
  PinAwning = 2u, // overhead market canopy (row == 0 and row == rows - 1)
  };

enum Flags : uint32_t {
  FlagReset    = 1u << 0u,
  FlagHasFloor = 1u << 1u,
  };

enum class Preset : uint32_t {
  HeroCape  = 0u,
  SilkCape  = 1u,
  HeavyCape = 2u,
  Banner    = 3u,
  Flag      = 4u,
  Awning    = 5u,
  Curtain   = 6u,
  };

struct UInt4 final {
  uint32_t x = 0u;
  uint32_t y = 0u;
  uint32_t z = 0u;
  uint32_t w = 0u;
  };
static_assert(sizeof(UInt4) == 16);

// Mirrors ClothCapsuleGpu in shader/cloth/cloth_gpu_common.glsl
struct CapsuleGpu final {
  Tempest::Vec4 aRadius = {}; // xyz: world endpoint A (cm), w: radius (cm)
  Tempest::Vec4 bPad    = {}; // xyz: world endpoint B (cm), w: friction [0..1]
  };
static_assert(sizeof(CapsuleGpu) == 32);

// Mirrors ClothInstanceGpu in shader/cloth/cloth_gpu_common.glsl (27 x vec4 = 432 bytes)
struct InstanceGpu final {
  Tempest::Matrix4x4 anchorMat = Tempest::Matrix4x4::mkIdentity();
  Tempest::Vec4      dims      = {}; // widthTop, widthBot, height, floorY
  UInt4              grid      = {}; // cols, rows, vertOffset, pinMode | flags<<8 | preset<<16
  Tempest::Vec4      physics   = {}; // complianceStruct, complianceBend, damping, aeroDrag
  Tempest::Vec4      windFade  = {}; // windScale, flutterScale, lodBlend, frostStiffness
  Tempest::Vec4      colorMain = {}; // rgb albedo, a roughness
  Tempest::Vec4      colorTrim = {}; // rgb trim, a burnMask
  UInt4              capInfo   = {}; // capsuleCount, seed, reserved, reserved
  CapsuleGpu         capsules[MaxCapsules] = {};
  };
static_assert(sizeof(InstanceGpu) == 432);

struct ClothDesc final {
  Preset        preset           = Preset::HeroCape;
  uint32_t      cols             = 9u;
  uint32_t      rows             = 13u;
  float         widthTop         = 46.f;
  float         widthBot         = 78.f;
  float         height           = 112.f;
  uint32_t      pinMode          = PinTop;
  float         complianceStruct = 0.00015f;
  float         complianceBend   = 0.014f;
  float         damping          = 0.06f;
  float         aeroDrag         = 0.55f;
  float         windScale        = 1.0f;
  float         flutterScale     = 0.85f;
  Tempest::Vec4 colorMain        = {0.42f, 0.11f, 0.09f, 0.80f};
  Tempest::Vec4 colorTrim        = {0.72f, 0.55f, 0.24f, 0.0f};
  bool          hasFloor         = true;
  };

inline uint32_t clampSide(uint32_t n) {
  return std::clamp(n, 2u, MaxGridSide);
  }

inline uint32_t vertexCount(uint32_t cols, uint32_t rows) {
  return clampSide(cols) * clampSide(rows);
  }

inline uint32_t drawVertexCount(uint32_t cols, uint32_t rows) {
  return (clampSide(cols) - 1u) * (clampSide(rows) - 1u) * 6u;
  }

inline uint32_t triangleCount(uint32_t cols, uint32_t rows) {
  return (clampSide(cols) - 1u) * (clampSide(rows) - 1u) * 2u;
  }

// Smoothstep fade weight: 1.0 <= FadeStartM (55 m), 0.0 >= FadeEndM (75 m).
inline float fadeWeight(float distMeters) {
  if(distMeters <= FadeStartM)
    return 1.f;
  if(distMeters >= FadeEndM)
    return 0.f;
  const float t = (distMeters - FadeStartM) / (FadeEndM - FadeStartM);
  return 1.f - t * t * (3.f - 2.f * t);
  }

// Teleport / cut guard: reset cloth state instead of stretching across the map.
inline bool shouldReset(const Tempest::Vec3& prevAnchor, const Tempest::Vec3& currAnchor) {
  return (currAnchor - prevAnchor).length() > TeleportResetCm;
  }

// Exact CPU mirror of clothRestLocal in shader/cloth/cloth_gpu_common.glsl
inline Tempest::Vec3 restLocal(uint32_t c, uint32_t r, uint32_t cols, uint32_t rows,
                               const Tempest::Vec4& dims, uint32_t pinMode) {
  const float u = float(c) / float(std::max(cols - 1u, 1u));
  const float v = float(r) / float(std::max(rows - 1u, 1u));
  if(pinMode == PinLeft)
    return {u * dims.z, (0.5f - v) * dims.x, 0.f};
  if(pinMode == PinAwning)
    return {(u - 0.5f) * dims.x, 0.f, (v - 0.5f) * dims.z};
  const float wRow = dims.x + (dims.y - dims.x) * v;
  return {(u - 0.5f) * wRow, -v * dims.z, 0.f};
  }

// Exact CPU mirror of clothIsPinned in shader/cloth/cloth_gpu_common.glsl
inline bool isPinned(uint32_t c, uint32_t r, uint32_t cols, uint32_t rows, uint32_t pinMode) {
  (void)cols;
  if(pinMode == PinLeft)
    return c == 0u;
  if(pinMode == PinAwning)
    return (r == 0u) || (r + 1u == rows);
  return r == 0u;
  }

// Exact CPU mirror of clothProjectCapsule in shader/cloth/cloth_gpu_common.glsl
inline Tempest::Vec3 projectCapsule(Tempest::Vec3 p, Tempest::Vec3& pPrev, const CapsuleGpu& cap) {
  const Tempest::Vec3 ca(cap.aRadius.x, cap.aRadius.y, cap.aRadius.z);
  const float         rad = cap.aRadius.w;
  const Tempest::Vec3 cb(cap.bPad.x, cap.bPad.y, cap.bPad.z);
  const Tempest::Vec3 ab  = cb - ca;
  const float         ab2 = Tempest::Vec3::dotProduct(ab, ab);
  const float         t   = (ab2 > 1e-6f) ? std::clamp(Tempest::Vec3::dotProduct(p - ca, ab) / ab2, 0.f, 1.f) : 0.f;
  const Tempest::Vec3 cPt = ca + ab * t;
  const Tempest::Vec3 d   = p - cPt;
  const float         len = d.length();
  if(len < rad) {
    const Tempest::Vec3 n = (len > 1e-5f) ? (d / len) : Tempest::Vec3(0.f, 0.f, 1.f);
    p = cPt + n * rad;
    const Tempest::Vec3 v  = p - pPrev;
    const float         vn = Tempest::Vec3::dotProduct(v, n);
    if(vn < 0.f) {
      const float         fric = std::clamp(cap.bPad.w, 0.f, 0.95f);
      const Tempest::Vec3 vT   = v - n * vn;
      pPrev = p - vT * (1.f - fric);
      }
    }
  return p;
  }

inline ClothDesc presetDesc(Preset preset) {
  ClothDesc d;
  d.preset = preset;
  switch(preset) {
    case Preset::HeroCape:
      d.cols = 9u; d.rows = 13u;
      d.widthTop = 46.f; d.widthBot = 78.f; d.height = 112.f;
      d.pinMode = PinTop;
      d.complianceStruct = 0.00015f; d.complianceBend = 0.014f;
      d.damping = 0.06f; d.aeroDrag = 0.58f;
      d.windScale = 1.05f; d.flutterScale = 0.85f;
      d.colorMain = {0.42f, 0.11f, 0.09f, 0.80f};
      d.colorTrim = {0.72f, 0.55f, 0.24f, 0.0f};
      break;
    case Preset::SilkCape:
      d.cols = 11u; d.rows = 14u;
      d.widthTop = 44.f; d.widthBot = 84.f; d.height = 118.f;
      d.pinMode = PinTop;
      d.complianceStruct = 0.00020f; d.complianceBend = 0.040f;
      d.damping = 0.04f; d.aeroDrag = 0.82f;
      d.windScale = 1.25f; d.flutterScale = 1.25f;
      d.colorMain = {0.12f, 0.21f, 0.39f, 0.52f};
      d.colorTrim = {0.72f, 0.74f, 0.78f, 0.0f};
      break;
    case Preset::HeavyCape:
      d.cols = 9u; d.rows = 12u;
      d.widthTop = 48.f; d.widthBot = 72.f; d.height = 108.f;
      d.pinMode = PinTop;
      d.complianceStruct = 0.00010f; d.complianceBend = 0.004f;
      d.damping = 0.10f; d.aeroDrag = 0.36f;
      d.windScale = 0.80f; d.flutterScale = 0.45f;
      d.colorMain = {0.20f, 0.17f, 0.14f, 0.90f};
      d.colorTrim = {0.36f, 0.25f, 0.15f, 0.0f};
      break;
    case Preset::Banner:
      d.cols = 9u; d.rows = 15u;
      d.widthTop = 76.f; d.widthBot = 76.f; d.height = 180.f;
      d.pinMode = PinTop;
      d.complianceStruct = 0.00015f; d.complianceBend = 0.016f;
      d.damping = 0.05f; d.aeroDrag = 0.65f;
      d.windScale = 1.15f; d.flutterScale = 1.05f;
      d.colorMain = {0.46f, 0.12f, 0.10f, 0.78f};
      d.colorTrim = {0.76f, 0.58f, 0.22f, 0.0f};
      break;
    case Preset::Flag:
      d.cols = 15u; d.rows = 9u;
      d.widthTop = 86.f; d.widthBot = 86.f; d.height = 155.f;
      d.pinMode = PinLeft;
      d.complianceStruct = 0.00018f; d.complianceBend = 0.025f;
      d.damping = 0.035f; d.aeroDrag = 1.55f;
      d.windScale = 1.85f; d.flutterScale = 1.45f;
      d.colorMain = {0.13f, 0.24f, 0.44f, 0.72f};
      d.colorTrim = {0.78f, 0.62f, 0.24f, 0.0f};
      break;
    case Preset::Awning:
      d.cols = 13u; d.rows = 9u;
      d.widthTop = 240.f; d.widthBot = 240.f; d.height = 150.f;
      d.pinMode = PinAwning;
      d.complianceStruct = 0.00016f; d.complianceBend = 0.018f;
      d.damping = 0.07f; d.aeroDrag = 0.48f;
      d.windScale = 1.00f; d.flutterScale = 0.75f;
      d.colorMain = {0.56f, 0.44f, 0.28f, 0.86f};
      d.colorTrim = {0.36f, 0.22f, 0.14f, 0.0f};
      d.hasFloor  = false;
      break;
    case Preset::Curtain:
      d.cols = 11u; d.rows = 14u;
      d.widthTop = 110.f; d.widthBot = 115.f; d.height = 195.f;
      d.pinMode = PinTop;
      d.complianceStruct = 0.00018f; d.complianceBend = 0.020f;
      d.damping = 0.06f; d.aeroDrag = 0.60f;
      d.windScale = 1.05f; d.flutterScale = 0.95f;
      d.colorMain = {0.54f, 0.48f, 0.38f, 0.84f};
      d.colorTrim = {0.38f, 0.30f, 0.22f, 0.0f};
      break;
    }
  return d;
  }

inline bool parsePreset(std::string_view name, Preset& out) {
  if(name == "cape" || name == "hero" || name == "herocape") { out = Preset::HeroCape;  return true; }
  if(name == "silk" || name == "silkcape")                   { out = Preset::SilkCape;  return true; }
  if(name == "heavy" || name == "heavycape" || name == "cloak") { out = Preset::HeavyCape; return true; }
  if(name == "banner")                                       { out = Preset::Banner;    return true; }
  if(name == "flag")                                         { out = Preset::Flag;      return true; }
  if(name == "awning" || name == "canopy")                   { out = Preset::Awning;    return true; }
  if(name == "curtain")                                      { out = Preset::Curtain;   return true; }
  return false;
  }

// Global switch: [INTERNAL] clothGpu=1, overridden by OPENGOTHIC_CLOTH_GPU=0|1 and bench `clothgpu`.
inline int& iniSwitchStorage()   { static int v = 1;  return v; }
inline int& benchSwitchStorage() { static int v = -1; return v; }

inline void setSwitch(bool on)     { iniSwitchStorage()   = on ? 1 : 0; }
inline void setBenchSwitch(int sw) { benchSwitchStorage() = sw; }

inline bool enabled() {
  if(const int b = benchSwitchStorage(); b >= 0)
    return b != 0;
  static const int env = []() {
    const char* e = std::getenv("OPENGOTHIC_CLOTH_GPU");
    if(e == nullptr || *e == '\0')
      return -1;
    return std::string_view(e) != "0" ? 1 : 0;
    }();
  if(env >= 0)
    return env != 0;
  return iniSwitchStorage() != 0;
  }

} // namespace ClothGpuCfg

class ClothGpu final {
  public:
    struct Stats final {
      bool     enabled      = true;
      bool     initialized  = false;
      uint32_t slotCount    = 0u;
      uint32_t activeCloths = 0u;
      uint32_t activeVerts  = 0u;
      uint32_t activeTris   = 0u;
      uint64_t simUs        = 0u;
      size_t   vramBytes    = 0u;
      };

    class Item final {
      public:
        Item() = default;
        Item(Item&& other) noexcept : ownerGuard(std::move(other.ownerGuard)), id(other.id) {
          other.id = 0u;
          }
        Item& operator=(Item&& other) noexcept {
          if(this != &other) {
            reset();
            ownerGuard = std::move(other.ownerGuard);
            id         = other.id;
            other.id   = 0u;
            }
          return *this;
          }
        ~Item() { reset(); }

        Item(const Item&) = delete;
        Item& operator=(const Item&) = delete;

        bool isEmpty() const { return !ownerGuard || *ownerGuard == nullptr; }
        void reset();
        void setAnchor(const Tempest::Matrix4x4& mat);
        void setCapsules(const ClothGpuCfg::CapsuleGpu* caps, uint32_t count);
        void setFloorY(float y, bool hasFloor = true);
        void setFrostBurn(float frost, float burn);
        void setVisible(bool visible);
        void setColors(const Tempest::Vec4& mainColor, const Tempest::Vec4& trimColor);
        void forceReset();

      private:
        Item(std::shared_ptr<ClothGpu*> guard, uint32_t id) : ownerGuard(std::move(guard)), id(id) {}
        ClothGpu* liveOwner() const { return ownerGuard ? *ownerGuard : nullptr; }
        std::shared_ptr<ClothGpu*> ownerGuard;
        uint32_t                   id = 0u;
        friend class ClothGpu;
      };

    explicit ClothGpu(const SceneGlobals& scene);
    ~ClothGpu();

    Item add(const ClothGpuCfg::ClothDesc& desc, const Tempest::Matrix4x4& anchor);
    void clear();
    bool empty() const;

    void tick(uint64_t tickCount);
    // Takes the slots of the frame and uploads them; the recording after it reads none of them, so a tick may go on
    void prepare(uint8_t fId);
    void simulate(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId);
    bool hasDraws() const { return !activeDraws.empty(); }
    void drawGBuffer(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId, bool historyOwner);
    void drawShadow(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId, uint8_t layer);

    Stats stats() const {
      std::lock_guard<std::mutex> guard(sync);
      Stats s   = lastStats;
      s.enabled = ClothGpuCfg::enabled();
      return s;
      }

  private:
    struct Slice final {
      uint32_t offset = 0u;
      uint32_t count  = 0u;
      };

    struct Slot final {
      bool                   alive       = false;
      bool                   visible     = true;
      bool                   needsReset  = true;
      bool                   hasPrevPos  = false;
      uint32_t               vertOffset  = 0u;
      uint32_t               vertCount   = 0u;
      uint32_t               cols        = 0u;
      uint32_t               rows        = 0u;
      uint32_t               pinMode     = 0u;
      uint32_t               preset      = 0u;
      uint32_t               seed        = 0u;
      bool                   hasFloor    = true;
      float                  floorY      = -1e5f;
      float                  frost       = 0.f;
      float                  burn        = 0.f;
      Tempest::Vec3          prevAnchor  = {};
      ClothGpuCfg::ClothDesc desc        = {};
      Tempest::Matrix4x4     anchor      = Tempest::Matrix4x4::mkIdentity();
      uint32_t               capsuleCnt  = 0u;
      ClothGpuCfg::CapsuleGpu capsules[ClothGpuCfg::MaxCapsules] = {};
      };

    struct DrawEntry final {
      uint32_t instId    = 0u;
      uint32_t drawVerts = 0u;
      bool     castShadow = true;
      };

    void     ensureBuffers();
    bool     allocVertsLocked(uint32_t count, uint32_t& outOffset);
    void     freeVertsLocked(uint32_t offset, uint32_t count);
    void     freeSlot(uint32_t id);
    void     setSlotAnchor(uint32_t id, const Tempest::Matrix4x4& mat);
    void     setSlotCapsules(uint32_t id, const ClothGpuCfg::CapsuleGpu* caps, uint32_t count);
    void     setSlotFloorY(uint32_t id, float y, bool hasFloor);
    void     setSlotFrostBurn(uint32_t id, float frost, float burn);
    void     setSlotVisible(uint32_t id, bool visible);
    void     setSlotColors(uint32_t id, const Tempest::Vec4& mainColor, const Tempest::Vec4& trimColor);
    void     forceSlotReset(uint32_t id);

    const SceneGlobals& scene;
    std::shared_ptr<ClothGpu*> selfGuard = std::make_shared<ClothGpu*>(this);

    mutable std::mutex       sync;
    std::vector<Slot>        slots;
    std::vector<uint32_t>    freeIds;
    std::vector<Slice>       freeVerts;
    uint32_t                 aliveCount   = 0u;
    uint32_t                 seedCounter  = 1u;

    uint64_t                 lastTick     = 0u;
    float                    pendingDtSec = 0.f;
    double                   simTimeSec   = 0.0;
    float                    frameDtSec   = 0.f; // of the prepared frame
    float                    frameTimeSec = 0.f;

    bool                     buffersReady = false;
    Tempest::StorageBuffer   stateSsbo;
    Tempest::StorageBuffer   instUpload[ResourceTypes::MaxFramesInFlight];
    Tempest::StorageBuffer   activeUpload[ResourceTypes::MaxFramesInFlight];

    std::vector<ClothGpuCfg::InstanceGpu> cpuInstances;
    std::vector<uint32_t>                 cpuActiveIds;
    std::vector<DrawEntry>                activeDraws;
    Stats                                 lastStats;
  };
