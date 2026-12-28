// Headless contract test, Baseline parity/error oracle, allocation invariants,
// and paired A/B/B/A microbenchmarks for WorldData::read / WorldData::parseZen
// and gothicglb::utf8ToBytes (zero Gothic II files, zero GPU/window).

#include "worlddata.h"
#include "definitionjson.h"
#include "gothicglb.h"

#include <rapidjson/document.h>
#include <rapidjson/error/en.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <typeinfo>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#if defined(_WIN32)
#include <malloc.h>
#endif

#if defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define GOTHIC_WORLDDATA_READ_HAS_ASAN 1
#  endif
#endif
#if !defined(GOTHIC_WORLDDATA_READ_HAS_ASAN) && defined(__SANITIZE_ADDRESS__)
#  define GOTHIC_WORLDDATA_READ_HAS_ASAN 1
#endif
#if !defined(GOTHIC_WORLDDATA_READ_HAS_ASAN)
#  define GOTHIC_WORLDDATA_READ_HAS_ASAN 0
#endif

namespace {

constexpr bool kCanCountAllocs = (GOTHIC_WORLDDATA_READ_HAS_ASAN == 0);

#if !GOTHIC_WORLDDATA_READ_HAS_ASAN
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

#if !GOTHIC_WORLDDATA_READ_HAS_ASAN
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

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

volatile uint64_t benchSink = 0;
int g_failCount = 0;

void checkImpl(bool cond, const char* expr, int line) {
  if(!cond) {
    std::fprintf(stderr, "FAIL line %d: %s\n", line, expr);
    ++g_failCount;
    }
  }

#define CHECK(expr) checkImpl(bool(expr), #expr, __LINE__)

template<class T>
inline void doNotOptimize(const T& value) {
#if defined(__clang__) || defined(__GNUC__)
  asm volatile("" : : "g"(&value) : "memory");
#else
  std::atomic_signal_fence(std::memory_order_seq_cst);
  (void)value;
#endif
  }

struct TempDirGuard final {
  fs::path path;
  explicit TempDirGuard(std::string_view prefix) {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    path = fs::temp_directory_path() / (std::string(prefix) + "-" + std::to_string(stamp));
    fs::create_directories(path);
    }
  ~TempDirGuard() {
    std::error_code ec;
    fs::remove_all(path, ec);
    }
  TempDirGuard(const TempDirGuard&)            = delete;
  TempDirGuard& operator=(const TempDirGuard&) = delete;
  };

std::vector<uint8_t> toBytes(std::string_view s) {
  return {reinterpret_cast<const uint8_t*>(s.data()), reinterpret_cast<const uint8_t*>(s.data() + s.size())};
  }

void writeFileText(const fs::path& file, std::string_view text) {
  gothicglb::writeFile(file, text.data(), text.size());
  }

void writeFileBytes(const fs::path& file, const std::vector<uint8_t>& bytes) {
  gothicglb::writeFile(file, bytes.data(), bytes.size());
  }

// ============================================================================
// Pre-optimization reader for the component schema (gothicglb::utf8ToBytes + WorldData::read/parseZen)
// ============================================================================
namespace Baseline {

using namespace asset;
using Json = rapidjson::Value;

#if defined(__GNUC__) || defined(__clang__)
[[gnu::noinline]]
#endif
std::string utf8ToBytes(std::string_view s) {
  std::string out;
  for(size_t i = 0; i < s.size(); ++i) {
    const auto c = static_cast<unsigned char>(s[i]);
    if(c < 0x80) {
      out.push_back(char(c));
      continue;
      }
    if((c & 0xE0) == 0xC0 && i + 1 < s.size()) {
      const unsigned cp = ((c & 0x1Fu) << 6) | (static_cast<unsigned char>(s[i + 1]) & 0x3Fu);
      if(cp < 0x100) {
        out.push_back(char(cp));
        ++i;
        continue;
        }
      }
    return std::string(s);
    }
  return out;
  }

#if defined(__GNUC__) || defined(__clang__)
[[gnu::noinline]]
#endif
std::string jsonToString(const Json& v, const char* name) {
  if(!v.IsString())
    gothicglb::reject(std::string(name) + " must be a string");
  return utf8ToBytes(std::string_view(v.GetString(), v.GetStringLength()));
  }

[[noreturn]] void fail(const std::string& reason) {
  throw std::runtime_error("world data: " + reason);
  }
void require(bool ok, const std::string& reason) { if(!ok) fail(reason); }
const Json& member(const Json& obj, const char* name) {
  require(obj.IsObject() && obj.HasMember(name), std::string("missing field ") + name);
  return obj[name];
  }
void array(const Json& v) { require(v.IsArray(), "expected array"); }
void array(const Json& v, size_t count) {
  array(v);
  require(v.Size() == count, "expected array of " + std::to_string(count) + " elements");
  }

template<class E> const std::vector<std::pair<E, const char*>>& enumNames();

using WorldData::DialogCamera;
using WorldData::Attachment;

template<> const std::vector<std::pair<VisualType,const char*>>& enumNames<VisualType>() {
  static const std::vector<std::pair<VisualType,const char*>> names = {
    {VisualType::DECAL,"DECAL"},
    {VisualType::MESH,"MESH"},
    {VisualType::MULTI_RESOLUTION_MESH,"MULTI_RESOLUTION_MESH"},
    {VisualType::PARTICLE_EFFECT,"PARTICLE_EFFECT"},
    {VisualType::AI_CAMERA,"AI_CAMERA"},
    {VisualType::MODEL,"MODEL"},
    {VisualType::MORPH_MESH,"MORPH_MESH"},
    {VisualType::UNKNOWN,"UNKNOWN"},
    };
  return names;
  }

template<> const std::vector<std::pair<SpriteAlignment,const char*>>& enumNames<SpriteAlignment>() {
  static const std::vector<std::pair<SpriteAlignment,const char*>> names = {
    {SpriteAlignment::NONE,"NONE"},
    {SpriteAlignment::YAW,"YAW"},
    {SpriteAlignment::FULL,"FULL"},
    };
  return names;
  }

template<> const std::vector<std::pair<AnimationType,const char*>>& enumNames<AnimationType>() {
  static const std::vector<std::pair<AnimationType,const char*>> names = {
    {AnimationType::NONE,"NONE"},
    {AnimationType::WIND,"WIND"},
    {AnimationType::WIND_ALT,"WIND_ALT"},
    };
  return names;
  }

template<> const std::vector<std::pair<CameraMotion,const char*>>& enumNames<CameraMotion>() {
  static const std::vector<std::pair<CameraMotion,const char*>> names = {
    {CameraMotion::UNDEFINED,"UNDEFINED"},
    {CameraMotion::SMOOTH,"SMOOTH"},
    {CameraMotion::LINEAR,"LINEAR"},
    {CameraMotion::STEP,"STEP"},
    {CameraMotion::SLOW,"SLOW"},
    {CameraMotion::FAST,"FAST"},
    {CameraMotion::CUSTOM,"CUSTOM"},
    };
  return names;
  }

template<> const std::vector<std::pair<CameraCoordinateReference,const char*>>& enumNames<CameraCoordinateReference>() {
  static const std::vector<std::pair<CameraCoordinateReference,const char*>> names = {
    {CameraCoordinateReference::WORLD,"WORLD"},
    {CameraCoordinateReference::OBJECT,"OBJECT"},
    };
  return names;
  }

template<> const std::vector<std::pair<CameraLerpType,const char*>>& enumNames<CameraLerpType>() {
  static const std::vector<std::pair<CameraLerpType,const char*>> names = {
    {CameraLerpType::UNDEFINED,"UNDEFINED"},
    {CameraLerpType::PATH,"PATH"},
    {CameraLerpType::PATH_IGNORE_ROLL,"PATH_IGNORE_ROLL"},
    {CameraLerpType::PATH_ROTATION_SAMPLES,"PATH_ROTATION_SAMPLES"},
    };
  return names;
  }

template<> const std::vector<std::pair<CameraLoop,const char*>>& enumNames<CameraLoop>() {
  static const std::vector<std::pair<CameraLoop,const char*>> names = {
    {CameraLoop::NONE,"NONE"},
    {CameraLoop::RESTART,"RESTART"},
    {CameraLoop::PINGPONG,"PINGPONG"},
    };
  return names;
  }

template<> const std::vector<std::pair<LightType,const char*>>& enumNames<LightType>() {
  static const std::vector<std::pair<LightType,const char*>> names = {
    {LightType::POINT,"POINT"},
    {LightType::SPOT,"SPOT"},
    {LightType::RESERVED0,"RESERVED0"},
    {LightType::RESERVED1,"RESERVED1"},
    };
  return names;
  }

template<> const std::vector<std::pair<LightQuality,const char*>>& enumNames<LightQuality>() {
  static const std::vector<std::pair<LightQuality,const char*>> names = {
    {LightQuality::HIGH,"HIGH"},
    {LightQuality::MEDIUM,"MEDIUM"},
    {LightQuality::LOW,"LOW"},
    };
  return names;
  }

template<> const std::vector<std::pair<MessageFilterAction,const char*>>& enumNames<MessageFilterAction>() {
  static const std::vector<std::pair<MessageFilterAction,const char*>> names = {
    {MessageFilterAction::NONE,"NONE"},
    {MessageFilterAction::TRIGGER,"TRIGGER"},
    {MessageFilterAction::UNTRIGGER,"UNTRIGGER"},
    {MessageFilterAction::ENABLE,"ENABLE"},
    {MessageFilterAction::DISABLE,"DISABLE"},
    {MessageFilterAction::TOGGLE,"TOGGLE"},
    };
  return names;
  }

template<> const std::vector<std::pair<TriggerBatchMode,const char*>>& enumNames<TriggerBatchMode>() {
  static const std::vector<std::pair<TriggerBatchMode,const char*>> names = {
    {TriggerBatchMode::ALL,"ALL"},
    {TriggerBatchMode::NEXT,"NEXT"},
    {TriggerBatchMode::RANDOM,"RANDOM"},
    };
  return names;
  }

template<> const std::vector<std::pair<AlphaFunction,const char*>>& enumNames<AlphaFunction>() {
  static const std::vector<std::pair<AlphaFunction,const char*>> names = {
    {AlphaFunction::DEFAULT,"DEFAULT"},
    {AlphaFunction::NONE,"NONE"},
    {AlphaFunction::BLEND,"BLEND"},
    {AlphaFunction::ADD,"ADD"},
    {AlphaFunction::SUBTRACT,"SUBTRACT"},
    {AlphaFunction::MULTIPLY,"MULTIPLY"},
    {AlphaFunction::MULTIPLY_ALT,"MULTIPLY_ALT"},
    };
  return names;
  }

template<> const std::vector<std::pair<BspTreeType,const char*>>& enumNames<BspTreeType>() {
  static const std::vector<std::pair<BspTreeType,const char*>> names = {
    {BspTreeType::INDOOR,"INDOOR"},
    {BspTreeType::OUTDOOR,"OUTDOOR"},
    };
  return names;
  }

// Explicit C++ member names: the JSON schema does not depend on ZenKit archive keys.
template<class IO> void fields(IO& io, Aabb& v) {
  io("min",v.min);
  io("max",v.max);
  }

template<class IO> void fields(IO& io, Visual& v) {
  io("type",v.type);
  io("name",v.name);
  }

template<class IO> void fields(IO& io, VisualDecal& v) {
  fields(io,static_cast<Visual&>(v));
  io("dimension",v.dimension);
  io("offset",v.offset);
  io("two_sided",v.two_sided);
  io("alpha_func",v.alpha_func);
  io("texture_anim_fps",v.texture_anim_fps);
  io("alpha_weight",v.alpha_weight);
  io("ignore_daylight",v.ignore_daylight);
  }

template<class IO> void fields(IO& io, CameraKey& v) {
  io("time",v.time);
  io("roll_angle",v.roll_angle);
  io("fov_scale",v.fov_scale);
  io("motion_type",v.motion_type);
  io("motion_type_fov",v.motion_type_fov);
  io("motion_type_roll",v.motion_type_roll);
  io("motion_type_time_scale",v.motion_type_time_scale);
  io("tension",v.tension);
  io("cam_bias",v.cam_bias);
  io("continuity",v.continuity);
  io("time_scale",v.time_scale);
  io("time_fixed",v.time_fixed);
  io("original_pose",v.original_pose);
  }

template<class IO> void cameraSettings(IO& io, CameraSettings& v) {
  io("trajectory_for",v.trajectory_for);
  io("target_trajectory_for",v.target_trajectory_for);
  io("loop_mode",v.loop_mode);
  io("lerp_mode",v.lerp_mode);
  io("ignore_rotation",v.ignore_rotation);
  io("ignore_target_rotation",v.ignore_target_rotation);
  io("adapt",v.adapt);
  io("ease_first",v.ease_first);
  io("ease_last",v.ease_last);
  io("total_duration",v.total_duration);
  io("focus",v.focus);
  io("auto_player_movable",v.auto_player_movable);
  io("auto_untrigger_last",v.auto_untrigger_last);
  io("auto_untrigger_last_delay",v.auto_untrigger_last_delay);
  }

template<class IO> void fields(IO& io, DialogCamera& v) {
  io("name",v.name);
  io("position",v.position);
  io("rotation",v.rotation);
  cameraSettings(io,v.settings);
  io("positions",v.positions);
  io("targets",v.targets);
  }

template<class IO> void fields(IO& io, LightPreset& v) {
  io("preset",v.preset);
  io("light_type",v.light_type);
  io("range",v.range);
  io("color",v.color);
  io("cone_angle",v.cone_angle);
  io("is_static",v.is_static);
  io("quality",v.quality);
  io("lensflare_fx",v.lensflare_fx);
  io("on",v.on);
  io("range_animation_scale",v.range_animation_scale);
  io("range_animation_fps",v.range_animation_fps);
  io("range_animation_smooth",v.range_animation_smooth);
  io("color_animation_list",v.color_animation_list);
  io("color_animation_fps",v.color_animation_fps);
  io("color_animation_smooth",v.color_animation_smooth);
  io("can_move",v.can_move);
  }

template<class IO> void fields(IO& io, WorldEntities::Sound& v) {
  io("name",v.name);
  io("clip",v.clip);
  io("radius",v.radius);
  io("volume",v.volume);
  io("enabled",v.enabled);
  io("ambient",v.ambient);
  io("obstruction",v.obstruction);
  io("mode",v.mode);
  io("delay",v.delay);
  io("variation",v.variation);
  io("cone",v.cone);
  io("volume_type",v.volumeType);
  }

template<class IO> void fields(IO& io, Attachment& v) {
  io("key",v.key);
  io("parent",v.parent);
  io("position",v.pose.position);
  io("rotation",v.pose.rotation);
  io("mesh",v.mesh);
  io("collision",v.collision);
  io("particle",v.particle);
  io("sprite",v.sprite);
  io("facing",v.facing);
  io("bias",v.bias);
  io("light",v.light);
  io("sound",v.sound);
  }

template<> const std::vector<std::pair<WorldEntities::Role,const char*>>& enumNames<WorldEntities::Role>() {
  using Role=WorldEntities::Role;
  static const std::vector<std::pair<Role,const char*>> names = {
    {Role::Model,"Model"},
    {Role::Anchor,"Anchor"},
    {Role::Pickup,"Pickup"},
    {Role::Control,"Control"},
    {Role::Scenery,"Scenery"},
    {Role::Emitter,"Emitter"},
    {Role::Light,"Light"},
    {Role::Point,"Point"},
    {Role::Filter,"Filter"},
    {Role::Sequence,"Sequence"},
    {Role::StartEvent,"StartEvent"},
    {Role::Camera,"Camera"},
    {Role::Damage,"Damage"},
    {Role::Quake,"Quake"},
    {Role::Target,"Target"},
    {Role::Use,"Use"},
    {Role::Bed,"Bed"},
    {Role::Hearth,"Hearth"},
    {Role::Ladder,"Ladder"},
    {Role::Switch,"Switch"},
    {Role::Container,"Container"},
    {Role::Door,"Door"},
    {Role::Relay,"Relay"},
    {Role::Batch,"Batch"},
    {Role::Script,"Script"},
    {Role::Level,"Level"},
    {Role::Platform,"Platform"},
    {Role::Sound,"Sound"},
    {Role::Music,"Music"},
    {Role::Effect,"Effect"},
    };
  return names;
  }

template<class IO> void fields(IO& io, WorldEntities::SignalTarget& v) {
  io("name",v.name);
  io("delay",v.delay);
  }

template<class IO> void fields(IO& io, WorldEntities::SceneEntry& v) {
  using Role=WorldEntities::Role;
  io("key",v.placement.path);
  io("parent",v.parent);
  io("role",v.role);
  require(v.role<=Role::Platform,"unknown scene role");
  io("name",v.name);
  io("position",v.position);
  io("rotation",v.rotation);
  io("bounds",v.bounds);
  io("visible",v.visible);
  io("collision",v.solid);
  io("fixed",v.fixed);
  io("wind",v.wind);
  io("strength",v.strength);
  io("facing",v.facing);
  io("bias",v.bias);
  io("model",v.visual);
  if(v.role==Role::Light) {
    if constexpr(IO::reading) v.lamp=std::make_shared<LightPreset>();
    io("light",*v.lamp);
    }
  if(v.interactive()) {
    if constexpr(IO::reading) v.use=std::make_shared<WorldEntities::UseDetails>();
    auto& use=*v.use;
    io("focus",use.focus);
    io("overrideFocus",use.overrideFocus);
    io("owner",use.owner);
    io("guild",use.guild);
    io("item",use.item);
    io("condition",use.condition);
    io("onState",use.onState);
    io("contents",use.contents);
    io("socket",use.socket);
    io("group",use.group);
    io("states",use.states);
    }
  if(v.role>=Role::Control) {
    if constexpr(IO::reading) v.action=std::make_shared<WorldEntities::Action>();
    auto& action=*v.action;
    io("target",action.target);
    io("failure",action.failure);
    io("function",action.function);
    io("inputs",action.inputs);
    io("targets",action.targets);
    io("mode",action.mode);
    io("activate",action.activate);
    io("deactivate",action.deactivate);
    io("ordered",action.ordered);
    io("failFirst",action.failFirst);
    io("cancel",action.cancel);
    io("once",action.once);
    io("openStart",action.openStart);
    io("openEnd",action.openEnd);
    io("closeStart",action.closeStart);
    io("closeEnd",action.closeEnd);
    io("moving",action.moving);
    }
  }

template<class IO> void fields(IO& io, ConversationMessageEvent& v) {
  io("type", v.type);
  io.subtitle(v.text);
  io("name", v.name);
  io("high_priority", v.high_priority);
  io("used", v.used);
  io("deleted", v.deleted);
  }

template<class IO> void fields(IO& io, CutsceneAtomicBlock& v) {
  io("message", v.message);
  io("synchronized", v.synchronized);
  }

template<class IO> void fields(IO& io, CutsceneBlock& v) {
  io("name", v.name);
  io("block", v.block);
  }

template<class IO> void fields(IO& io, Cutscene& v) {
  fields(io, static_cast<CutsceneBlock&>(v));
  }

template<class IO> void fields(IO& io, CutsceneProps& v) {
  io("name", v.name);
  io("global", v.global);
  io("loop", v.loop);
  io("has_to_be_triggered", v.has_to_be_triggered);
  io("distance", v.distance);
  io("range", v.range);
  io("locked_block_count", v.locked_block_count);
  io("run_behaviour", v.run_behaviour);
  io("run_behaviour_value", v.run_behaviour_value);
  io("stage_name", v.stage_name);
  io("script_function_on_stop", v.script_function_on_stop);
  }

template<class IO> void fields(IO& io, WayPoint& v) {
  io("name", v.name);
  io("water_depth", v.water_depth);
  io("under_water", v.under_water);
  io("position", v.position);
  io("direction", v.direction);
  io("free_point", v.free_point);
  }

template<class IO> void fields(IO& io, WorldChunkSource& v) {
  io("world", v.world);
  io("size", v.size);
  io("crc32", v.crc32);
  }

template<class IO> void fields(IO& io, BspSector& v) {
  io("name", v.name);
  io("node_indices", v.node_indices);
  io("portal_polygon_indices", v.portal_polygon_indices);
  }

template<class IO> void fields(IO& io, WayNet& v) {
  io("points", v.points);
  std::vector<std::array<uint32_t, 2>> edges;
  io("edges", edges);
  for(const auto& e : edges) {
    require(e[0] < v.points.size() && e[1] < v.points.size(), "waypoint edge outside points");
    v.edges.emplace_back(v.points[e[0]], v.points[e[1]]);
    }
  }

#define BASELINE_WORLD_DATA_OBJECTS(X) \
  X(zCDecal,VisualDecal) \
  X(zCMesh,VisualMesh) \
  X(zCProgMeshProto,VisualMultiResolutionMesh) \
  X(zCParticleFX,VisualParticleEffect) \
  X(zCAICamera,VisualCamera) \
  X(zCModel,VisualModel) \
  X(zCMorphMesh,VisualMorphMesh) \
  X(zCCutscene,Cutscene) \
  X(zCCSBlock,CutsceneBlock) \
  X(zCCSAtomicBlock,CutsceneAtomicBlock) \
  X(oCMsgConversation,ConversationMessageEvent) \
  X(zCCSProps,CutsceneProps) \
  X(zCWayNet,WayNet) \
  X(zCWaypoint,WayPoint)

template<class IO> void objectFields(IO& io, Object& v) {
  switch(v.get_object_type()) {
#define VISIT(tag,cpp) case ObjectType::tag: { \
    auto* typed=dynamic_cast<cpp*>(&v); \
    if(typed==nullptr) fail(std::string("class/type mismatch: ")+#tag); \
    fields(io,*typed); return; }
    BASELINE_WORLD_DATA_OBJECTS(VISIT)
#undef VISIT
    default:
      if(typeid(v)==typeid(Visual)) { fields(io,static_cast<Visual&>(v)); return; }
      fail(std::string("unsupported archive class ")+typeid(v).name()+" (type "+
           std::to_string(int(v.get_object_type()))+")");
    }
  }
std::shared_ptr<Object> makeObject(std::string_view name) {
#define MAKE(tag,cpp) if(name==#tag) return std::make_shared<cpp>();
  BASELINE_WORLD_DATA_OBJECTS(MAKE)
#undef MAKE
  if(name=="Visual") return std::make_shared<Visual>();
  fail("unknown archive class "+std::string(name));
  }

struct ReadContext {
  std::unordered_map<uint64_t, std::shared_ptr<Object>> objects;
  bool legacySubtitles = false;
  };

struct JsonReader {
  static constexpr bool reading = true;
  ReadContext& context;
  const Json& in;

  void subtitle(std::string& text) {
    const auto& v = member(in, "text");
    text = context.legacySubtitles ? GothicText::fromWindows1251(DefinitionJson::bytes(v), true)
                                   : DefinitionJson::string(v);
    }

  template<class T> void operator()(const char* name, T& v) {
    try { value(member(in, name), v); }
    catch(const std::exception& e) { fail(std::string(name) + ": " + e.what()); }
    }
  template<class T> void value(const Json& j, T& v) {
    if constexpr(std::is_same_v<T, bool>) {
      require(j.IsBool(), "expected boolean"); v = j.GetBool();
      }
    else if constexpr(std::is_integral_v<T>) {
      if constexpr(std::is_unsigned_v<T>) {
        require(j.IsUint64() && j.GetUint64() <= std::numeric_limits<T>::max(), "unsigned integer out of range");
        v = static_cast<T>(j.GetUint64());
        } else {
        require(j.IsInt64() && j.GetInt64() >= std::numeric_limits<T>::min() &&
                j.GetInt64() <= std::numeric_limits<T>::max(), "integer out of range");
        v = static_cast<T>(j.GetInt64());
        }
      }
    else if constexpr(std::is_enum_v<T>) {
      if(j.IsString()) {
        for(const auto& [e, name] : enumNames<T>()) if(j == name) { v = e; return; }
        fail("unknown enum name " + std::string(j.GetString()));
        }
      std::underlying_type_t<T> raw{};
      value(j, raw);
      v = static_cast<T>(raw);
      }
    else {
      require(j.IsObject(), "expected object");
      JsonReader reader{context, j}; fields(reader, v);
      }
    }
  void value(const Json& j, float& v) {
    require(j.IsNumber(), "expected float");
    v = float(j.GetDouble());
    require(std::isfinite(v), "float out of range");
    }
  void value(const Json& j, std::string& v) {
    require(j.IsString(), "expected string");
    v = Baseline::jsonToString(j, "string");
    }
  template<class T> void value(const Json& j, std::vector<T>& v) {
    array(j); v.resize(j.Size());
    for(rapidjson::SizeType i = 0; i < j.Size(); ++i) value(j[i], v[i]);
    }
  template<class T, size_t N> void value(const Json& j, T (&v)[N]) {
    array(j, N); for(unsigned i = 0; i < N; ++i) value(j[i], v[i]);
    }
  template<class T, size_t N> void value(const Json& j, std::array<T, N>& v) {
    array(j, N); for(unsigned i = 0; i < N; ++i) value(j[i], v[i]);
    }
  template<class T> void value(const Json& j, std::optional<T>& v) {
    if(j.IsNull()) v.reset(); else value(j, v.emplace());
    }
  template<class T> void value(const Json& j, std::unique_ptr<T>& v) {
    if(j.IsNull()) v.reset(); else { v = std::make_unique<T>(); value(j, *v); }
    }
  void value(const Json& j, std::shared_ptr<WorldEntities::SceneEntry>& v) {
    require(j.IsObject() && !j.HasMember("children") && !j.HasMember("vob_function") && !j.HasMember("id"),
            "invalid scene placement");
    v=std::make_shared<WorldEntities::SceneEntry>();
    value(j,*v);
    }
  template<class T> void value(const Json& j, std::shared_ptr<T>& v) {
    if(j.IsNull()) { v.reset(); return; }
    require(j.IsObject(), "expected archive object");
    std::shared_ptr<Object> p;
    uint64_t id = 0;
    if(j.HasMember("ref")) {
      value(j["ref"], id);
      require(context.objects.count(id) != 0, "unresolved object reference " + std::to_string(id));
      p = context.objects.at(id);
      } else {
      value(member(j, "object_id"), id);
      std::string name; value(member(j, "class"), name);
      p = makeObject(name);
      require(context.objects.emplace(id, p).second, "duplicate object_id " + std::to_string(id));
      JsonReader reader{context, j}; objectFields(reader, *p);
      }
    v = std::dynamic_pointer_cast<T>(p);
    require(v != nullptr, "object reference has the wrong class");
    }
  void value(const Json& j, Vec2& v) { array(j, 2); value(j[0], v.x); value(j[1], v.y); }
  void value(const Json& j, Vec3& v) { array(j, 3); value(j[0], v.x); value(j[1], v.y); value(j[2], v.z); }
  void value(const Json& j, Quat& v) { array(j, 4); value(j[0], v.x); value(j[1], v.y); value(j[2], v.z); value(j[3], v.w); }
  void value(const Json& j, Color& v) { array(j, 4); value(j[0], v.r); value(j[1], v.g); value(j[2], v.b); value(j[3], v.a); }
  void value(const Json& j, Mat3& v) {
    float rows[3][3]{}; value(j, rows);
    for(unsigned r = 0; r < 3; ++r) for(unsigned c = 0; c < 3; ++c) v[c][r] = rows[r][c];
    }
  void value(const Json& j, Mat4& v) {
    float rows[4][4]{}; value(j, rows);
    for(unsigned r = 0; r < 4; ++r) for(unsigned c = 0; c < 4; ++c) v[c][r] = rows[r][c];
    }
  void value(const Json& j, std::variant<std::shared_ptr<CutsceneAtomicBlock>, std::shared_ptr<CutsceneBlock>>& v) {
    std::shared_ptr<Object> p; value(j, p);
    if(auto a = std::dynamic_pointer_cast<CutsceneAtomicBlock>(p)) v = a;
    else {
      auto b = std::dynamic_pointer_cast<CutsceneBlock>(p);
      require(b != nullptr, "invalid cutscene block"); v = b;
      }
    }
  };

rapidjson::Document document(const std::vector<uint8_t>& bytes, const std::string& what) {
  rapidjson::Document d;
  d.Parse<rapidjson::kParseFullPrecisionFlag | rapidjson::kParseValidateEncodingFlag>(
      reinterpret_cast<const char*>(bytes.data()), bytes.size());
  require(!d.HasParseError(), what + ": JSON error at " + std::to_string(d.GetErrorOffset()) +
          ": " + rapidjson::GetParseError_En(d.GetParseError()));
  require(d.IsObject(), what + ": expected object");
  const auto& version = member(d, "format");
  require(version.IsInt() && (version.GetInt() == 1 || (version.GetInt() == 2 && d.HasMember("kind") &&
          d["kind"] == "cutscene_library")), what + ": unsupported format");
  return d;
  }

rapidjson::Document document(const fs::path& path) {
  return document(gothicglb::readFile(path), path.string());
  }

void sameSource(const WorldChunkSource& a, const WorldChunkSource& b) {
  require(a.world == b.world && a.size == b.size && a.crc32 == b.crc32, "source name, size or CRC32 differs");
  }

std::vector<WorldData::Room> readRooms(const fs::path& file, size_t sectorCount) {
  const auto bytes = gothicglb::readFile(file);
  require(bytes.size() >= 12 && std::equal(bytes.begin(), bytes.begin() + 4, "GWRM"), "rooms.bin: invalid GWRM header");
  size_t at = 4;
  auto u32 = [&]() {
    require(at + 4 <= bytes.size(), "rooms.bin: truncated u32");
    uint32_t v = 0;
    for(unsigned i = 0; i < 4; ++i) v |= uint32_t(bytes[at++]) << (8 * i);
    return v;
    };
  auto vec = [&](Vec3& v) {
    for(unsigned i = 0; i < 3; ++i) {
      v[i] = std::bit_cast<float>(u32());
      require(std::isfinite(v[i]), "rooms.bin: non-finite coordinate");
      }
    };
  require(u32() == 1, "rooms.bin: unsupported version");
  const auto count = u32();
  require(count == sectorCount, "rooms.bin: room/sector count differs");
  require(count <= (bytes.size() - at) / 28, "rooms.bin: truncated rooms");
  std::vector<WorldData::Room> rooms(count);
  for(auto& room : rooms) {
    vec(room.min); vec(room.max);
    const auto triangles = u32();
    require(triangles <= (bytes.size() - at) / 36, "rooms.bin: truncated triangles");
    room.triangles.resize(triangles);
    for(auto& triangle : room.triangles)
      for(auto& point : triangle.point) vec(point);
    }
  require(at == bytes.size(), "rooms.bin: trailing bytes");
  return rooms;
  }

void readBsp(BspTree& bsp, const fs::path& file) {
  const auto bytes = gothicglb::readFile(file);
  require(bytes.size() >= 16 && std::equal(bytes.begin(), bytes.begin() + 4, "GWBS"), "bsp.bin: invalid GWBS header");
  size_t at = 4;
  auto u32 = [&]() {
    require(at + 4 <= bytes.size(), "bsp.bin: truncated u32");
    uint32_t v = 0;
    for(unsigned i = 0; i < 4; ++i) v |= uint32_t(bytes[at++]) << (8 * i);
    return v;
    };
  auto f32 = [&]() { return std::bit_cast<float>(u32()); };
  require(u32() == 1, "bsp.bin: unsupported version");
  const auto count = u32();
  require(count <= (bytes.size() - 16) / 53, "bsp.bin: truncated nodes");
  bsp.nodes.resize(count);
  for(auto& n : bsp.nodes) {
    for(unsigned i = 0; i < 3; ++i) n.bbox.min[i] = f32();
    for(unsigned i = 0; i < 3; ++i) n.bbox.max[i] = f32();
    for(unsigned i = 0; i < 4; ++i) n.plane[i] = f32();
    n.front_index = std::bit_cast<int32_t>(u32());
    n.back_index  = std::bit_cast<int32_t>(u32());
    n.parent_index = std::bit_cast<int32_t>(u32());
    n.lod = bytes.at(at++);
    for(const auto i : {n.front_index, n.back_index, n.parent_index})
      require(i == -1 || (i >= 0 && uint32_t(i) < count), "bsp.bin: node reference out of range");
    }
  const auto leaves = u32();
  require(leaves == (bytes.size() - at) / 4 && static_cast<uint64_t>(at) + uint64_t(leaves) * 4u == static_cast<uint64_t>(bytes.size()),
          "bsp.bin: invalid leaf count or trailing bytes");
  for(uint32_t i = 0; i < leaves; ++i) {
    const auto n = u32();
    require(n < count && bsp.nodes[n].is_leaf(), "bsp.bin: leaf reference is not a leaf node");
    bsp.leaf_node_indices.push_back(n);
    }
  }

#if defined(__GNUC__) || defined(__clang__)
[[gnu::noinline]]
#endif
WorldData::Data read(const fs::path& dir, const fs::path& overrideDir = {}) {
  WorldData::Data d;
  const auto editable = [&](const char* name) {
    return !overrideDir.empty() && fs::exists(overrideDir / name) ? overrideDir / name : dir / name;
    };
  {
    require(!fs::exists(editable("vobs.json")),"unexpected source object file");
    auto doc=document(editable("scene.json")); ReadContext ctx; JsonReader r{ctx,doc};
    r("source",d.source); require(!doc.HasMember("vobs"),"source objects in a compiled scene");
    r("placements",d.scene);
    std::set<std::string_view> keys;
    for(uint32_t i=0;i<d.scene.size();++i) {
      auto& row=*d.scene[i];
      row.handle=i;
      require(row.parent==WorldEntities::NoParent || row.parent<i,"invalid transform parent");
      require(row.placement.path.starts_with(d.source.world+"/") && keys.insert(row.placement.path).second,
              "invalid or duplicate placement key "+row.placement.path);
      }
  }
  {
    auto doc = document(editable("waynet.json")); ReadContext ctx; JsonReader r{ctx, doc};
    WorldChunkSource source; r("source", source); sameSource(d.source, source);
    r("waynet", d.waynet);
  }
  {
    auto doc = document(dir / "sectors.json"); ReadContext ctx; JsonReader r{ctx, doc};
    WorldChunkSource source; r("source", source); sameSource(d.source, source);
    r("name", d.name); r("bbox", d.bbox); r("mode", d.bsp.mode);
    const auto& sectors = member(doc, "sectors"); array(sectors);
    for(const auto& j : sectors.GetArray()) {
      JsonReader sector{ctx, j};
      fields(sector, d.bsp.sectors.emplace_back());
      size_t room = 0; sector("room", room);
      require(room == d.bsp.sectors.size() - 1, "sector room index differs from sector order");
      }
  }
  readBsp(d.bsp, dir / "bsp.bin");
  d.rooms = readRooms(dir / "rooms.bin", d.bsp.sectors.size());
  for(const auto& sector : d.bsp.sectors)
    for(const auto leaf : sector.node_indices)
      require(leaf < d.bsp.leaf_node_indices.size(), "sector " + sector.name + ": leaf index out of range");
  return d;
  }

#if defined(__GNUC__) || defined(__clang__)
[[gnu::noinline]]
#endif
WorldData::ZenFile parseZen(const std::vector<uint8_t>& bytes, const std::string& what) {
  auto doc = document(bytes, what); ReadContext ctx; JsonReader r{ctx, doc};
  ctx.legacySubtitles = doc["format"] == 1;
  WorldData::ZenFile d; r("source", d.source); r("kind", d.kind);
  if(d.kind=="attachments") {
    require(!doc.HasMember("vobs") && !doc.HasMember("waynet"),"unexpected world data in attachments");
    r("nodes",d.group.nodes);
    std::set<std::string> keys;
    for(size_t i=0;i<d.group.nodes.size();++i) {
      const auto& node=d.group.nodes[i];
      require(!node.key.empty() && keys.insert(node.key).second,"invalid attachment key");
      require(node.parent==UINT32_MAX || node.parent<i,"invalid attachment parent: "+node.key);
      require(!node.collision || !node.mesh.empty(),"attachment collision without mesh: "+node.key);
      require(!node.sound || (node.sound->mode==uint8_t(asset::SoundMode::LOOP) &&
              !node.sound->clip.empty() && node.sound->radius>0),"invalid attachment sound: "+node.key);
      }
    } else if(d.kind=="cameras") {
    require(!doc.HasMember("vobs") && !doc.HasMember("waynet"),"unexpected world data in dialog cameras");
    r("cameras",d.cameras); r("keys",d.cameraKeys);
    for(const auto& camera:d.cameras)
      for(const auto* track:{&camera.positions,&camera.targets})
        for(auto index:*track)
          require(index<d.cameraKeys.size(),"invalid dialog camera key in "+camera.name);
    } else if(d.kind == "cutscene_library") {
    r("blocks", d.blocks);
    for(const auto& block : d.blocks) require(block != nullptr, "null cutscene library root");
    } else {
    require(d.kind == "light_presets", "unknown ZEN kind " + d.kind);
    r("light_presets", d.light_presets);
    }
  return d;
  }

#if defined(__GNUC__) || defined(__clang__)
[[gnu::noinline]]
#endif
WorldData::ZenFile readZen(const fs::path& file) {
  return parseZen(gothicglb::readFile(file), file.string());
  }

} // namespace Baseline

// ============================================================================
// Deterministic fixture builders (zero-initialized fields; no uninit floats)
// ============================================================================

std::shared_ptr<asset::WayNet> makeSampleWayNet() {
  auto wn = std::make_shared<asset::WayNet>();
  for(int i = 0; i < 4; ++i) {
    auto wp = std::make_shared<asset::WayPoint>();
    wp->name        = "WP_" + std::to_string(i);
    wp->water_depth = i;
    wp->under_water = (i == 3);
    wp->position    = {float(i) * 100.f, 0.f, float(i) * -50.f};
    wp->direction   = {0.f, 0.f, 1.f};
    wp->free_point  = (i == 2);
    wn->points.push_back(wp);
    }
  // Self-loop, bidirectional, duplicate edges.
  wn->edges.emplace_back(wn->points[0], wn->points[0]);
  wn->edges.emplace_back(wn->points[0], wn->points[1]);
  wn->edges.emplace_back(wn->points[1], wn->points[0]);
  wn->edges.emplace_back(wn->points[0], wn->points[1]);
  wn->edges.emplace_back(wn->points[2], wn->points[3]);
  return wn;
  }

WorldData::ZenFile makeCamerasZen() {
  WorldData::ZenFile z;
  z.source = {"CAMERAS.ZEN", 4096ULL, 0xCAFEBABEu};
  z.kind   = "cameras";

  auto& frame = z.cameraKeys.emplace_back();
  frame.time                       = 0.5f;
  frame.roll_angle                 = 0.f;
  frame.fov_scale                  = 1.f;
  frame.motion_type                = asset::CameraMotion::SMOOTH;
  frame.motion_type_fov            = asset::CameraMotion::LINEAR;
  frame.motion_type_roll           = asset::CameraMotion::STEP;
  frame.motion_type_time_scale     = asset::CameraMotion::SLOW;
  frame.tension                    = 0.f;
  frame.cam_bias                   = 0.f;
  frame.continuity                 = 0.f;
  frame.time_scale                 = 1.f;
  frame.time_fixed                 = false;
  frame.original_pose              = asset::Mat4{};

  auto& camera = z.cameras.emplace_back();
  camera.name = "CAM_INTRO";
  auto& cam = camera.settings;
  cam.trajectory_for               = asset::CameraCoordinateReference::WORLD;
  cam.target_trajectory_for        = asset::CameraCoordinateReference::OBJECT;
  cam.loop_mode                    = asset::CameraLoop::PINGPONG;
  cam.lerp_mode                    = asset::CameraLerpType::PATH;
  cam.ignore_rotation              = false;
  cam.ignore_target_rotation       = true;
  cam.adapt                        = false;
  cam.ease_first                   = true;
  cam.ease_last                    = true;
  cam.total_duration               = 5.f;
  cam.focus                        = "PC_HERO";
  cam.auto_player_movable          = false;
  cam.auto_untrigger_last          = true;
  cam.auto_untrigger_last_delay    = 0.5f;
  camera.positions.push_back(0);
  camera.targets.push_back(0);
  return z;
  }

WorldData::ZenFile makeLightPresetsZen() {
  WorldData::ZenFile z;
  z.source = {"LIGHTPRESETS.ZEN", 2048ULL, 0x12345678u};
  z.kind   = "light_presets";
  asset::LightPreset lp{};
  lp.preset       = "FIREPLACE";
  lp.light_type   = asset::LightType::POINT;
  lp.range        = 900.f;
  lp.color        = {255, 140, 40, 255};
  lp.on           = true;
  lp.quality      = asset::LightQuality::HIGH;
  z.light_presets.push_back(lp);
  return z;
  }

WorldData::ZenFile makeAttachmentsZen(size_t count) {
  WorldData::ZenFile z;
  z.source = {"LAMP.ZEN", 2048ULL, 0x12345678u};
  z.kind = "attachments";
  for(size_t i = 0; i < count; ++i) {
    auto& node = z.group.nodes.emplace_back();
    node.key = "LAMP.ZEN/ATTACHMENT_" + std::to_string(i);
    if(i == 0) {
      node.mesh = "LAMP.3DS";
      node.collision = true;
      } else {
      node.parent = 0;
      node.particle = "LAMP_FIRE";
      }
    }
  return z;
  }

WorldData::ZenFile makeCutsceneZen(size_t count) {
  WorldData::ZenFile z;
  z.source = {"OU.BIN", 8192ULL, 0xABCD1234u};
  z.kind   = "cutscene_library";


  for(size_t i = 0; i < count; ++i) {
    auto atomic = std::make_shared<asset::CutsceneAtomicBlock>();
    atomic->synchronized          = (i % 2 == 0);
    atomic->message->type         = uint32_t(i % 4);
    atomic->message->name         = "DIA_LINE_" + std::to_string(i) + ".WAV";
    atomic->message->text         = (i % 3 == 0) ? "UTF8 \xD0\xA2\xD0\xB5\xD0\xBA\xD1\x81\xD1\x82 " + std::to_string(i)
                                                 : "Pure ASCII dialogue subtitle line " + std::to_string(i);
    atomic->message->high_priority = (i % 5 == 0);
    atomic->message->used         = false;
    atomic->message->deleted      = false;

    auto blk = std::make_shared<asset::CutsceneBlock>();
    blk->name  = "DIA_BLK_" + std::to_string(i);
    blk->block = atomic;
    z.blocks.push_back(blk);
    }
  return z;
  }

void addClosedCubeRoom(WorldData::Room& room, float cx, float cy, float cz, float half) {
  const float x0 = cx - half, x1 = cx + half;
  const float y0 = cy - half, y1 = cy + half;
  const float z0 = cz - half, z1 = cz + half;
  room.min = {x0, y0, z0};
  room.max = {x1, y1, z1};
  const asset::Vec3 v[8] = {
    {x0, y0, z0}, {x1, y0, z0}, {x1, y1, z0}, {x0, y1, z0},
    {x0, y0, z1}, {x1, y0, z1}, {x1, y1, z1}, {x0, y1, z1},
    };
  auto quad = [&](int a, int b, int c, int d) {
    room.triangles.push_back({{{v[a], v[b], v[c]}}});
    room.triangles.push_back({{{v[a], v[c], v[d]}}});
    };
  quad(0, 1, 2, 3);
  quad(4, 5, 6, 7);
  quad(0, 1, 5, 4);
  quad(2, 3, 7, 6);
  quad(0, 3, 7, 4);
  quad(1, 2, 6, 5);
  }

WorldData::Data makeWorldData(size_t count, asset::BspTreeType mode = asset::BspTreeType::OUTDOOR) {
  WorldData::Data d;
  d.source   = {"SYNTH_WORLD.ZEN", 654321ULL, 0x13572468u};
  d.name     = "SYNTH_WORLD";
  d.bbox     = {{-800.f, -400.f, -800.f}, {800.f, 400.f, 800.f}};
  d.bsp.mode = mode;

  // Build 3-node BSP tree: root (0) -> leaf1 (1), leaf2 (2)
  asset::BspNode root{};
  root.bbox = d.bbox; root.plane = {1.f, 0.f, 0.f, 0.f};
  root.front_index = 1; root.back_index = 2; root.parent_index = -1; root.lod = 0;

  asset::BspNode leaf1{};
  leaf1.bbox = {{-800.f, -400.f, -800.f}, {0.f, 400.f, 800.f}};
  leaf1.plane = {0.f, 1.f, 0.f, 0.f};
  leaf1.front_index = -1; leaf1.back_index = -1; leaf1.parent_index = 0; leaf1.lod = 1;

  asset::BspNode leaf2{};
  leaf2.bbox = {{0.f, -400.f, -800.f}, {800.f, 400.f, 800.f}};
  leaf2.plane = {0.f, 1.f, 0.f, 0.f};
  leaf2.front_index = -1; leaf2.back_index = -1; leaf2.parent_index = 0; leaf2.lod = 2;

  d.bsp.nodes             = {root, leaf1, leaf2};
  d.bsp.leaf_node_indices = {1, 2};

  asset::BspSector s0;
  s0.name                   = "SECTOR_ROOM_0";
  s0.node_indices           = {0};
  s0.portal_polygon_indices = {0, 1};
  asset::BspSector s1;
  s1.name                   = "SECTOR_EMPTY_1";
  s1.node_indices           = {1};
  d.bsp.sectors             = {s0, s1};

  WorldData::Room r0{};
  addClosedCubeRoom(r0, -200.f, 0.f, 0.f, 150.f);
  WorldData::Room r1{};
  r1.min = {100.f, -50.f, 100.f};
  r1.max = {200.f, 50.f, 200.f};
  d.rooms = {r0, r1};

  auto mesh = std::make_shared<asset::VisualMesh>();
  mesh->type = asset::VisualType::MESH;
  mesh->name = "SHARED_MESH.3DS";
  d.scene.reserve(count);
  for(size_t i = 0; i < count; ++i) {
    auto& row = *d.scene.emplace_back(std::make_shared<WorldEntities::SceneEntry>());
    row.placement.path = d.source.world + "/placement_" + std::to_string(i);
    row.position = {float(int(i % 40) - 20) * 35.f, 0.f, float(int(i / 40) - 20) * 35.f};
    row.name = "LONG_ASCII_NAME_" + std::to_string(i);
    row.role = WorldEntities::Role(i % (size_t(WorldEntities::Role::Platform) + 1));
    if(i != 0) row.parent = 0;
    row.visual = mesh;
    if(row.role == WorldEntities::Role::Light)
      row.lamp = std::make_shared<asset::LightPreset>();
    if(row.interactive()) {
      row.use = std::make_shared<WorldEntities::UseDetails>();
      row.use->focus = "DOOR";
      row.use->states = 2;
      }
    if(row.role >= WorldEntities::Role::Control) {
      row.action = std::make_shared<WorldEntities::Action>();
      row.action->targets.push_back({"DOOR", 0.5f});
      }
    }
  d.waynet = makeSampleWayNet();
  return d;
  }

// ============================================================================
// 1. Direct gothicglb::jsonString / jsonToString parity & ScopedAllocCounter
// ============================================================================
void testUtf8AndJsonStrings() {
  std::puts("[1/5] Testing gothicglb::jsonString / jsonToString parity and allocation invariants...");

  auto parseRapidJsonString = [](std::string_view jsonQuoted) -> rapidjson::Document {
    rapidjson::Document doc;
    doc.Parse<rapidjson::kParseFullPrecisionFlag>(jsonQuoted.data(), jsonQuoted.size());
    CHECK(!doc.HasParseError());
    CHECK(doc.IsString());
    return doc;
    };

  auto checkRoundTrip = [&](const std::string& rawBytes) {
    const std::string jsonLiteral = gothicglb::jsonString(rawBytes);
    const auto doc = parseRapidJsonString(jsonLiteral);
    const std::string base = Baseline::jsonToString(doc, "s");
    const std::string act  = gothicglb::jsonToString(doc, "s");
    CHECK(act == base);
    CHECK(act == rawBytes);
    };

  checkRoundTrip("");
  checkRoundTrip("a");
  checkRoundTrip("SSO_15_CHARS_OK"); // 15 bytes
  checkRoundTrip("SIXTEEN_BYTES_16"); // 16 bytes
  checkRoundTrip(std::string(64, 'A'));
  checkRoundTrip(std::string(257, 'Z'));

  // All byte values 0x00..0xFF individually and in one string
  std::string allBytes;
  allBytes.reserve(256);
  for(unsigned b = 0; b < 256; ++b) {
    const std::string single(1, char(b));
    checkRoundTrip(single);
    allBytes.push_back(char(b));
    }
  checkRoundTrip(allBytes);

  // Mixed ASCII prefix + Latin-1
  for(size_t prefixLen : {size_t(0), size_t(4), size_t(15), size_t(16), size_t(31), size_t(40)}) {
    std::string s(prefixLen, 'x');
    for(size_t j = 0; j < 20; ++j)
      s.push_back(char(0x80u + (j * 7u) % 0x80u));
    checkRoundTrip(s);
    }

  // Raw UTF-8 (> U+00FF), overlong/non-Latin-1 2-byte, and truncated/invalid UTF-8
  const std::vector<std::string> rawUtf8Cases = {
    "\xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82",             // Cyrillic (> U+00FF)
    "prefix_\xE2\x82\xAC_euro",                                      // 3-byte UTF-8
    "emoji_\xF0\x9F\x98\x80",                                        // 4-byte UTF-8
    "ascii_\xC4\x80_cp256",                                          // U+0100 (cp == 0x100)
    "ascii_\xC3\xBF_cp255",                                          // U+00FF (decoded to 0xFF)
    "trailing_\xC3",                                                 // truncated 2-byte sequence
    "bad_lead_\x80_here",                                            // stray continuation byte
    std::string("nul\0mid_\xC3\xA4", 10),                            // embedded NUL + Latin-1
    std::string("nul\0mid_\xD0\xAF", 10),                            // embedded NUL + Cyrillic
    };
  for(const auto& raw : rawUtf8Cases) {
    rapidjson::Document doc;
    rapidjson::Value val;
    val.SetString(raw.data(), rapidjson::SizeType(raw.size()), doc.GetAllocator());
    const std::string base = Baseline::jsonToString(val, "s");
    const std::string act  = gothicglb::jsonToString(val, "s");
    CHECK(act == base);
    }

  if constexpr(kCanCountAllocs) {
    // 1. Pure-ASCII SSO (<= 15 chars): afterCount == 0
    {
      rapidjson::Document doc;
      rapidjson::Value val;
      const std::string s = "hello_key_123"; // 13 chars
      val.SetString(s.data(), rapidjson::SizeType(s.size()), doc.GetAllocator());
      std::string out;
      uint64_t afterCount = 0, afterBytes = 0;
      {
        ScopedAllocCounter c(afterCount, afterBytes);
        out = gothicglb::jsonToString(val, "s");
      }
      doNotOptimize(out);
      CHECK(out == s);
      CHECK(afterCount == 0);
    }

    // 2. Long pure-ASCII (64 chars): afterCount == 1 && afterCount < beforeCount && afterBytes < beforeBytes
    {
      rapidjson::Document doc;
      rapidjson::Value val;
      const std::string s(64, 'K');
      val.SetString(s.data(), rapidjson::SizeType(s.size()), doc.GetAllocator());
      std::string baseOut, actOut;
      uint64_t beforeCount = 0, beforeBytes = 0, afterCount = 0, afterBytes = 0;
      {
        ScopedAllocCounter c(beforeCount, beforeBytes);
        baseOut = Baseline::jsonToString(val, "s");
      }
      {
        ScopedAllocCounter c(afterCount, afterBytes);
        actOut = gothicglb::jsonToString(val, "s");
      }
      doNotOptimize(baseOut);
      doNotOptimize(actOut);
      CHECK(actOut == baseOut);
      CHECK(afterCount == 1);
      CHECK(afterCount < beforeCount);
      CHECK(afterBytes < beforeBytes);
    }

    // 3a. SSO Latin-1 (<= 15 decoded chars, 24 UTF-8 bytes <= 30): afterCount == 0
    {
      std::string latin1;
      for(unsigned i = 0; i < 12; ++i) latin1.push_back(char(0xE0u + i));
      const std::string jsonLit = gothicglb::jsonString(latin1);
      const auto doc = parseRapidJsonString(jsonLit);
      std::string out;
      uint64_t afterCount = 0, afterBytes = 0;
      {
        ScopedAllocCounter c(afterCount, afterBytes);
        out = gothicglb::jsonToString(doc, "s");
      }
      doNotOptimize(out);
      CHECK(out == latin1);
      CHECK(afterCount == 0);
    }

    // 3b. Long Latin-1 (64 decoded chars = 128 UTF-8 bytes): afterCount <= 1 && afterCount < beforeCount && afterBytes <= beforeBytes
    {
      std::string latin1;
      for(unsigned i = 0; i < 64; ++i) latin1.push_back(char(0x80u + (i % 0x80u)));
      const std::string jsonLit = gothicglb::jsonString(latin1);
      const auto doc = parseRapidJsonString(jsonLit);
      std::string baseOut, actOut;
      uint64_t beforeCount = 0, beforeBytes = 0, afterCount = 0, afterBytes = 0;
      {
        ScopedAllocCounter c(beforeCount, beforeBytes);
        baseOut = Baseline::jsonToString(doc, "s");
      }
      {
        ScopedAllocCounter c(afterCount, afterBytes);
        actOut = gothicglb::jsonToString(doc, "s");
      }
      doNotOptimize(baseOut);
      doNotOptimize(actOut);
      CHECK(actOut == baseOut);
      CHECK(afterCount <= 1);
      CHECK(afterCount < beforeCount);
      CHECK(afterBytes <= beforeBytes);
    }
    }
  }

// ============================================================================
// 2. Field-for-field parity across all WorldData types, ZEN kinds, and overrides
// ============================================================================
void testParityAllTypesAndKinds() {
  std::puts("[2/5] Testing field-for-field parity across scene roles, ZEN kinds, and overrides...");
  TempDirGuard tmp("worlddata-parity");

  // Attachment hierarchy
  {
    const auto original = makeAttachmentsZen(3);
    const auto zenPath  = tmp.path / "attachments.zen.json";
    WorldData::writeZen(original, zenPath);
    const auto bytes    = gothicglb::readFile(zenPath);
    const auto baseZen  = Baseline::parseZen(bytes, "attachments.zen.json");
    const auto baseFile = Baseline::readZen(zenPath);
    const auto actZen   = WorldData::parseZen(bytes, "attachments.zen.json");
    const auto actFile  = WorldData::readZen(zenPath);
    CHECK(WorldData::compareZen(original, actZen).empty());
    CHECK(WorldData::compareZen(baseZen, actZen).empty());
    CHECK(WorldData::compareZen(baseFile, actFile).empty());
  }

  // Cameras ZEN
  {
    const auto original = makeCamerasZen();
    const auto zenPath  = tmp.path / "cameras.zen.json";
    WorldData::writeZen(original, zenPath);
    const auto bytes   = gothicglb::readFile(zenPath);
    const auto baseZen = Baseline::parseZen(bytes, "cameras.zen.json");
    const auto actZen  = WorldData::parseZen(bytes, "cameras.zen.json");
    CHECK(WorldData::compareZen(original, actZen).empty());
    CHECK(WorldData::compareZen(baseZen, actZen).empty());
  }

  // Light presets ZEN
  {
    const auto original = makeLightPresetsZen();
    const auto zenPath  = tmp.path / "light_presets.zen.json";
    WorldData::writeZen(original, zenPath);
    const auto bytes   = gothicglb::readFile(zenPath);
    const auto baseZen = Baseline::parseZen(bytes, "light_presets.zen.json");
    const auto actZen  = WorldData::parseZen(bytes, "light_presets.zen.json");
    CHECK(WorldData::compareZen(original, actZen).empty());
    CHECK(WorldData::compareZen(baseZen, actZen).empty());
  }

  // Cutscene library ZEN: format=2 UTF-8
  {
    const auto original = makeCutsceneZen(24);
    const auto zenPath  = tmp.path / "cutscene_v2.zen.json";
    WorldData::writeZen(original, zenPath);
    const auto bytes   = gothicglb::readFile(zenPath);
    const auto baseZen = Baseline::parseZen(bytes, "cutscene_v2.zen.json");
    const auto actZen  = WorldData::parseZen(bytes, "cutscene_v2.zen.json");
    CHECK(WorldData::compareZen(original, actZen).empty());
    CHECK(WorldData::compareZen(baseZen, actZen).empty());
  }

  // Cutscene library ZEN: format=1 legacy Windows-1251 subtitles
  {
    const std::string legacyWin1251Bytes = "\xCF\xF0\xE8\xE2\xE5\xF2"; // "Привет" in CP1251
    const std::string encodedText = DefinitionJson::encode(legacyWin1251Bytes);
    const std::string json =
      std::string(R"({"format":1,"source":{"world":"OU.DAT","size":1024,"crc32":42},"kind":"cutscene_library","blocks":[)") +
      R"({"object_id":0,"class":"zCCSBlock","name":"BLK_1251","block":{"object_id":1,"class":"zCCSAtomicBlock","message":{"object_id":2,"class":"oCMsgConversation","type":0,"text":")" +
      encodedText +
      R"(","name":"L1.WAV","high_priority":false,"used":false,"deleted":false},"synchronized":true}}]})";
    const auto bytes   = toBytes(json);
    const auto baseZen = Baseline::parseZen(bytes, "legacy_ou");
    const auto actZen  = WorldData::parseZen(bytes, "legacy_ou");
    CHECK(WorldData::compareZen(baseZen, actZen).empty());
    CHECK(actZen.blocks.size() == 1);
    auto atomic = std::get<std::shared_ptr<asset::CutsceneAtomicBlock>>(actZen.blocks[0]->block);
    CHECK(atomic->message->text == "\xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82");
  }

  // WorldData::write + read (OUTDOOR and INDOOR) + overrideDir + WayNet empty
  for(const auto mode : {asset::BspTreeType::OUTDOOR, asset::BspTreeType::INDOOR}) {
    const auto worldDir = tmp.path / (mode == asset::BspTreeType::OUTDOOR ? "world_outdoor" : "world_indoor");
    const auto original = makeWorldData(40, mode);
    WorldData::write(original, worldDir);

    const auto baseData = Baseline::read(worldDir);
    const auto actData  = WorldData::read(worldDir);
    CHECK(WorldData::compare(original, actData).empty());
    CHECK(actData.scene.size() == original.scene.size());
    for(size_t i = 0; i < actData.scene.size(); ++i) {
      CHECK(actData.scene[i]->handle == i);
      CHECK(actData.scene[i]->visual == actData.scene.front()->visual);
      }
    CHECK(WorldData::compare(baseData, actData).empty());

    // isIndoor sanity on OUTDOOR closed cube
    if(mode == asset::BspTreeType::OUTDOOR) {
      CHECK(WorldData::isIndoor(actData.bsp.mode, actData.rooms, {-200.f, 0.f, 0.f}));
      CHECK(!WorldData::isIndoor(actData.bsp.mode, actData.rooms, {400.f, 0.f, 400.f}));
      }
    }

  // overrideDir (replacing scene.json and waynet.json with empty placements / empty waynet)
  {
    const auto baseDir     = tmp.path / "override_base";
    const auto overrideDir = tmp.path / "override_layer";
    fs::create_directories(overrideDir);
    WorldData::write(makeWorldData(12), baseDir);
    writeFileText(overrideDir / "scene.json",
                  R"({"format":1,"source":{"world":"SYNTH_WORLD.ZEN","size":654321,"crc32":324478056},"placements":[]})");
    writeFileText(overrideDir / "waynet.json",
                  R"({"format":1,"source":{"world":"SYNTH_WORLD.ZEN","size":654321,"crc32":324478056},"waynet":{"object_id":0,"class":"zCWayNet","points":[],"edges":[]}})");
    const auto baseOv = Baseline::read(baseDir, overrideDir);
    const auto actOv  = WorldData::read(baseDir, overrideDir);
    CHECK(WorldData::compare(baseOv, actOv).empty());
    CHECK(actOv.scene.empty());
    CHECK(actOv.waynet != nullptr && actOv.waynet->points.empty() && actOv.waynet->edges.empty());
  }
  }

// ============================================================================
// 3. Object ID topologies (out-of-order, sparse, dense/sparse coexistence, aliases)
// ============================================================================
std::string makePointJson(uint64_t id, const std::string& name) {
  return R"({"object_id":)" + std::to_string(id) + R"(,"class":"zCWaypoint","name":")" + name +
         R"(","water_depth":0,"under_water":false,"position":[0,0,0],"direction":[0,0,1],"free_point":false})";
  }

std::string wrapWayNet(const std::string& net) {
  return R"({"format":1,"source":{"world":"SYNTH_WORLD.ZEN","size":654321,"crc32":324478056},"waynet":)" + net + "}";
  }

std::string wrapPoints(const std::string& points) {
  // Reserve a sparse ID for the network itself, outside all point ID fixtures.
  return wrapWayNet(R"({"object_id":90000000,"class":"zCWayNet","points":)" + points + R"(,"edges":[]})");
  }

void testObjectIdTopologiesAndAliases() {
  std::puts("[3/5] Testing out-of-order, sparse, dense/sparse coexistence, and ref precedence...");

  TempDirGuard tmp("worlddata-refs");
  WorldData::write(makeWorldData(0), tmp.path);
  auto readPoints = [&](const std::string& points) {
    writeFileText(tmp.path / "waynet.json", wrapPoints(points));
    const auto base = Baseline::read(tmp.path);
    const auto act = WorldData::read(tmp.path);
    CHECK(WorldData::compare(base, act).empty());
    return act.waynet->points;
    };

  // 1. Out-of-order within dense window (5, 0, 3, 1, 2, 4) + aliases
  {
    const std::string points = "[" +
      makePointJson(5, "ID5") + "," +
      makePointJson(0, "ID0") + "," +
      makePointJson(3, "ID3") + "," +
      makePointJson(1, "ID1") + "," +
      makePointJson(2, "ID2") + "," +
      makePointJson(4, "ID4") +
      R"(,{"ref":5},{"ref":0},{"ref":2}] )";
    const auto decoded = readPoints(points);
    CHECK(decoded.size() == 9);
    CHECK(decoded[6] == decoded[0]);
    CHECK(decoded[7] == decoded[1]);
    CHECK(decoded[8] == decoded[4]);
  }

  // 2. Huge sparse IDs (0, 1000000, 1000000000ULL, UINT64_MAX) + refs
  {
    const std::string points = "[" +
      makePointJson(0ULL, "S0") + "," +
      makePointJson(1000000ULL, "S1M") + "," +
      makePointJson(1000000000ULL, "S1B") + "," +
      makePointJson(std::numeric_limits<uint64_t>::max(), "SMAX") + "," +
      R"({"ref":18446744073709551615},{"ref":1000000000}])";
    const auto decoded = readPoints(points);
    CHECK(decoded.size() == 6);
    CHECK(decoded[4] == decoded[3]);
    CHECK(decoded[5] == decoded[2]);
  }

  // 3. Early sparse ID (2000) when denseObjects is empty, then dense IDs 0..2005 (denseObjects grows past 2000)
  {
    std::string points = "[" + makePointJson(2000ULL, "EARLY_SPARSE");
    for(uint64_t id = 0; id <= 2005; ++id) {
      if(id == 2000) continue;
      points += "," + makePointJson(id, "DENSE_" + std::to_string(id));
      }
    points += R"(,{"ref":2000},{"ref":1999},{"ref":2005}])";
    const auto decoded = readPoints(points);
    CHECK(decoded[2006] == decoded[0]);
  }

  // 4. "ref" precedence over "object_id"
  {
    std::string points = "[" + makePointJson(0, "TARGET_0") +
                       R"(,{"ref":0,"object_id":999,"class":"zCFakeIgnored"})" + "]";
    const auto decoded = readPoints(points);
    CHECK(decoded.size() == 2 && decoded[1] == decoded[0]);
  }
  }

// ============================================================================
// 4. Exact std::runtime_error::what() parity across malformed inputs
// ============================================================================
void testErrorParity() {
  std::puts("[4/5] Testing exact std::runtime_error::what() parity across malformed inputs...");

  auto checkZenErr = [](std::string_view jsonText, const std::string& what, std::string_view mustContain) {
    const auto bytes = toBytes(jsonText);
    bool baseThrew = false, actThrew = false;
    std::string baseWhat, actWhat;
    try { (void)Baseline::parseZen(bytes, what); }
    catch(const std::runtime_error& e) { baseThrew = true; baseWhat = e.what(); }
    try { (void)WorldData::parseZen(bytes, what); }
    catch(const std::runtime_error& e) { actThrew = true; actWhat = e.what(); }
    if(!baseThrew || !actThrew || baseWhat != actWhat || actWhat.find(mustContain) == std::string::npos) {
      std::fprintf(stderr, "Error parity mismatch (%s):\n  baseThrew=%d base='%s'\n  actThrew=%d act='%s'\n  expect='%.*s'\n",
                   what.c_str(), int(baseThrew), baseWhat.c_str(), int(actThrew), actWhat.c_str(),
                   int(mustContain.size()), mustContain.data());
      CHECK(false);
      }
    };

  auto checkDirErr = [](const fs::path& dir, std::string_view mustContain, const char* label) {
    bool baseThrew = false, actThrew = false;
    std::string baseWhat, actWhat;
    try { (void)Baseline::read(dir); }
    catch(const std::runtime_error& e) { baseThrew = true; baseWhat = e.what(); }
    try { (void)WorldData::read(dir); }
    catch(const std::runtime_error& e) { actThrew = true; actWhat = e.what(); }
    if(!baseThrew || !actThrew || baseWhat != actWhat || actWhat.find(mustContain) == std::string::npos) {
      std::fprintf(stderr, "Dir error parity mismatch (%s):\n  baseThrew=%d base='%s'\n  actThrew=%d act='%s'\n  expect='%.*s'\n",
                   label, int(baseThrew), baseWhat.c_str(), int(actThrew), actWhat.c_str(),
                   int(mustContain.size()), mustContain.data());
      CHECK(false);
      }
    };

  // Document/format/kind errors
  checkZenErr("{bad", "bad_json", "JSON error at");
  checkZenErr("[]", "top_arr", "expected object");
  checkZenErr("123", "top_num", "expected object");
  checkZenErr(R"({"source":{"world":"W","size":1,"crc32":1}})", "no_fmt", "missing field format");
  checkZenErr(R"({"format":"1","source":{"world":"W","size":1,"crc32":1}})", "str_fmt", "unsupported format");
  checkZenErr(R"({"format":3,"source":{"world":"W","size":1,"crc32":1}})", "fmt3", "unsupported format");
  checkZenErr(R"({"format":2,"source":{"world":"W","size":1,"crc32":1},"kind":"world"})", "fmt2_world", "unsupported format");
  checkZenErr(R"({"format":1,"source":{"world":"W","size":1,"crc32":1},"kind":"bogus"})", "bad_kind", "unknown ZEN kind bogus");
  checkZenErr(R"({"format":2,"source":{"world":"W","size":1,"crc32":1},"kind":"cutscene_library","blocks":[null]})",
              "null_cs", "null cutscene library root");

  // Missing fields & wrong types
  checkZenErr(R"({"format":1,"source":{"world":"W","size":1,"crc32":1},"kind":"world","vobs":[]})", "old_world", "unknown ZEN kind world");
  checkZenErr(R"({"format":1,"source":{"world":"W","size":1,"crc32":1},"kind":"cameras","vobs":[]})", "old_camera", "unexpected world data");
  checkZenErr(R"({"format":1,"source":123,"kind":"attachments"})", "bad_src", "expected object");
  checkZenErr(R"({"format":1,"source":{"world":"W","size":1,"crc32":1},"kind":"attachments"})", "no_nodes", "missing field nodes");
  checkZenErr(R"({"format":2,"source":{"world":"OU.BIN","size":1,"crc32":1},"kind":"cutscene_library","blocks":[{"object_id":0,"class":"zCCSBlock","name":"B","block":{"object_id":1,"class":"zCWayNet","points":[],"edges":[]}}]})",
              "bad_cs_blk", "invalid cutscene block");

  // Directory-based errors: source mismatch, sectors.json, bsp.bin, rooms.bin
  TempDirGuard tmp("worlddata-errs");
  const auto validDir = tmp.path / "valid";
  WorldData::write(makeWorldData(4), validDir);

  auto makeMutatedCopy = [&](const std::string& name) {
    const auto dir = tmp.path / name;
    fs::create_directories(dir);
    for(const auto* f : {"scene.json", "waynet.json", "sectors.json", "bsp.bin", "rooms.bin"})
      fs::copy_file(validDir / f, dir / f, fs::copy_options::overwrite_existing);
    return dir;
    };

  {
    const auto d = makeMutatedCopy("source_objects");
    writeFileText(d / "vobs.json", "{}");
    checkDirErr(d, "unexpected source object file", "old_file");
  }
  auto checkPlacement = [&](const std::string& json, const char* label, std::string_view reason) {
    const auto d = makeMutatedCopy(label);
    writeFileText(d / "scene.json", R"({"format":1,"source":{"world":"SYNTH_WORLD.ZEN","size":654321,"crc32":324478056},"placements":[)" + json + "]}");
    checkDirErr(d, reason, label);
    };
  checkPlacement("null", "null_placement", "invalid scene placement");
  checkPlacement(R"({"key":"W/0","parent":-1})", "bad_parent", "unsigned integer out of range");
  checkPlacement(R"({"key":"W/0","parent":0,"role":"FAKE"})", "bad_enum", "unknown enum name FAKE");
  const std::string prefix = R"({"key":"W/0","parent":0,"role":1,"name":"A",)";
  checkPlacement(prefix + R"("position":[0]})", "bad_vec3", "expected array of 3 elements");
  checkPlacement(prefix + R"("position":["x",0,0]})", "bad_float", "expected float");
  checkPlacement(prefix + R"("position":[1e100,0,0]})", "inf_float", "float out of range");

  auto checkNet = [&](const std::string& json, const char* label, std::string_view reason) {
    const auto d = makeMutatedCopy(label);
    writeFileText(d / "waynet.json", json);
    checkDirErr(d, reason, label);
    };
  checkNet(wrapPoints("{}"), "points_obj", "expected array");
  checkNet(wrapPoints("[123]"), "point_num", "expected archive object");
  checkNet(wrapPoints(R"([{"object_id":0,"class":"zCWaypoint","name":false}])"), "bad_str", "expected string");
  checkNet(wrapPoints(R"([{"object_id":0,"class":"zCWaypoint","name":"A","water_depth":1.2}])"), "bad_i32", "integer out of range");
  checkNet(wrapPoints(R"([{"object_id":0,"class":"zCWaypoint","name":"A","water_depth":0,"under_water":123}])"), "bad_bool", "expected boolean");

  // Archive class & object_id/ref errors
  checkNet(wrapPoints(R"([{"object_id":0,"class":"zCFakeClass"}])"), "unk_class_ascii", "unknown archive class zCFakeClass");
  checkNet(wrapPoints("[" + std::string(R"({"object_id":0,"class":"zCFake_)") + "\xC3\xA4\"}]"),
              "unk_class_nonascii", "unknown archive class zCFake_\xE4");
  checkNet(wrapPoints(R"([{"object_id":0,"class":42}])"), "class_non_str", "expected string");
  checkNet(wrapPoints(R"([{"ref":42}])"), "unres_dense", "unresolved object reference 42");
  checkNet(wrapPoints(R"([{"ref":9999999999}])"), "unres_sparse", "unresolved object reference 9999999999");
  checkNet(wrapPoints("[" + makePointJson(0, "A") + "," + makePointJson(0, "B") + "]"),
              "dup_dense", "duplicate object_id 0");
  checkNet(wrapPoints("[" + makePointJson(1000000000ULL, "A") + "," + makePointJson(1000000000ULL, "B") + "]"),
              "dup_sparse", "duplicate object_id 1000000000");
  // Early sparse ID (2000) then dense 0..2000 (duplicate 2000 after denseObjects grew past 2000!)
  {
    std::string points = "[" + makePointJson(2000ULL, "EARLY");
    for(uint64_t id = 0; id <= 2000; ++id) points += "," + makePointJson(id, "D");
    points += "]";
    checkNet(wrapPoints(points), "dup_early_sparse_then_dense", "duplicate object_id 2000");
  }
  // Unknown class throws BEFORE duplicate object_id check
  checkNet(wrapPoints("[" + makePointJson(0, "A") + R"(,{"object_id":0,"class":"zCFakeBeforeDup"}])"),
              "unk_before_dup", "unknown archive class zCFakeBeforeDup");
  checkNet(wrapPoints(R"([{"object_id":0,"class":"zCWayNet","points":[],"edges":[]}])"),
              "wrong_class", "object reference has the wrong class");
  // WayNet errors
  checkNet(wrapWayNet(R"({"object_id":0,"class":"zCWayNet","points":[]})"), "wn_miss_edges", "missing field edges");
  checkNet(wrapWayNet(R"({"object_id":0,"class":"zCWayNet","points":[],"edges":"bad"})"), "wn_bad_edges", "expected array");
  checkNet(wrapWayNet(R"({"object_id":0,"class":"zCWayNet","points":[],"edges":[[0]]})"), "wn_edge_len", "expected array of 2 elements");
  checkNet(wrapWayNet(R"({"object_id":0,"class":"zCWayNet","points":[],"edges":[[0,"x"]]})"), "wn_edge_type", "unsigned integer out of range");
  checkNet(wrapWayNet(R"({"object_id":0,"class":"zCWayNet","points":[{"object_id":1,"class":"zCWaypoint","name":"W0","water_depth":0,"under_water":false,"position":[0,0,0],"direction":[0,0,1],"free_point":false}],"edges":[[0,1]]})"),
              "wn_oob", "waypoint edge outside points");
  // OOB edge followed by malformed element must throw edges: expected array (not OOB!)
  checkNet(wrapWayNet(R"({"object_id":0,"class":"zCWayNet","points":[{"object_id":1,"class":"zCWaypoint","name":"W0","water_depth":0,"under_water":false,"position":[0,0,0],"direction":[0,0,1],"free_point":false}],"edges":[[0,999],"bad"]})"),
              "wn_oob_then_malformed", "edges: world data: expected array");

  // Source mismatch in waynet.json
  {
    const auto d = makeMutatedCopy("src_mismatch");
    writeFileText(d / "waynet.json", R"({"format":1,"source":{"world":"OTHER.ZEN","size":654321,"crc32":324478056},"waynet":null})");
    checkDirErr(d, "source name, size or CRC32 differs", "source_mismatch");
  }
  // sectors.json missing sectors
  {
    const auto d = makeMutatedCopy("miss_sectors");
    writeFileText(d / "sectors.json", R"({"format":1,"source":{"world":"SYNTH_WORLD.ZEN","size":654321,"crc32":324478056},"name":"SYNTH_WORLD","bbox":{"min":[0,0,0],"max":[1,1,1]},"mode":"OUTDOOR"})");
    checkDirErr(d, "missing field sectors", "miss_sectors");
  }
  // sector room index mismatch
  {
    const auto d = makeMutatedCopy("bad_room_idx");
    writeFileText(d / "sectors.json", R"({"format":1,"source":{"world":"SYNTH_WORLD.ZEN","size":654321,"crc32":324478056},"name":"SYNTH_WORLD","bbox":{"min":[0,0,0],"max":[1,1,1]},"mode":"OUTDOOR","sectors":[{"name":"S0","node_indices":[0],"portal_polygon_indices":[],"room":1}]})");
    checkDirErr(d, "sector room index differs from sector order", "bad_room_idx");
  }
  // sector leaf index OOB
  {
    const auto d = makeMutatedCopy("bad_sector_leaf");
    writeFileText(d / "sectors.json", R"({"format":1,"source":{"world":"SYNTH_WORLD.ZEN","size":654321,"crc32":324478056},"name":"SYNTH_WORLD","bbox":{"min":[0,0,0],"max":[1,1,1]},"mode":"OUTDOOR","sectors":[{"name":"SECTOR_ROOM_0","node_indices":[99],"portal_polygon_indices":[],"room":0},{"name":"SECTOR_EMPTY_1","node_indices":[1],"portal_polygon_indices":[],"room":1}]})");
    checkDirErr(d, "sector SECTOR_ROOM_0: leaf index out of range", "bad_sector_leaf");
  }

  // bsp.bin errors
  {
    const auto d = makeMutatedCopy("bsp_hdr");
    writeFileText(d / "bsp.bin", "NOPE000000000000");
    checkDirErr(d, "bsp.bin: invalid GWBS header", "bsp_hdr");
  }
  {
    const auto d = makeMutatedCopy("bsp_ver");
    auto b = gothicglb::readFile(d / "bsp.bin");
    b[4] = 2;
    writeFileBytes(d / "bsp.bin", b);
    checkDirErr(d, "bsp.bin: unsupported version", "bsp_ver");
  }
  {
    const auto d = makeMutatedCopy("bsp_trunc");
    auto b = gothicglb::readFile(d / "bsp.bin");
    b.resize(20);
    writeFileBytes(d / "bsp.bin", b);
    checkDirErr(d, "bsp.bin: truncated nodes", "bsp_trunc");
  }
  {
    const auto d = makeMutatedCopy("bsp_noderef");
    auto b = gothicglb::readFile(d / "bsp.bin");
    // node 0 front_index is at offset 12 + 40 = 52
    b[52] = 99; b[53] = 0; b[54] = 0; b[55] = 0;
    writeFileBytes(d / "bsp.bin", b);
    checkDirErr(d, "bsp.bin: node reference out of range", "bsp_noderef");
  }
  {
    const auto d = makeMutatedCopy("bsp_trailing");
    auto b = gothicglb::readFile(d / "bsp.bin");
    b.push_back(0xAA);
    writeFileBytes(d / "bsp.bin", b);
    checkDirErr(d, "bsp.bin: invalid leaf count or trailing bytes", "bsp_trailing");
  }
  {
    const auto d = makeMutatedCopy("bsp_nonleaf");
    auto b = gothicglb::readFile(d / "bsp.bin");
    // first leaf index is 8 bytes from end; set to node 0 (non-leaf)
    const size_t leaf0 = b.size() - 8;
    b[leaf0] = 0; b[leaf0 + 1] = 0; b[leaf0 + 2] = 0; b[leaf0 + 3] = 0;
    writeFileBytes(d / "bsp.bin", b);
    checkDirErr(d, "bsp.bin: leaf reference is not a leaf node", "bsp_nonleaf");
  }

  // rooms.bin errors
  {
    const auto d = makeMutatedCopy("rooms_hdr");
    writeFileText(d / "rooms.bin", "NOPE00000000");
    checkDirErr(d, "rooms.bin: invalid GWRM header", "rooms_hdr");
  }
  {
    const auto d = makeMutatedCopy("rooms_ver");
    auto b = gothicglb::readFile(d / "rooms.bin");
    b[4] = 2;
    writeFileBytes(d / "rooms.bin", b);
    checkDirErr(d, "rooms.bin: unsupported version", "rooms_ver");
  }
  {
    const auto d = makeMutatedCopy("rooms_cnt");
    auto b = gothicglb::readFile(d / "rooms.bin");
    b[8] = 5;
    writeFileBytes(d / "rooms.bin", b);
    checkDirErr(d, "rooms.bin: room/sector count differs", "rooms_cnt");
  }
  {
    const auto d = makeMutatedCopy("rooms_trunc_rooms");
    auto b = gothicglb::readFile(d / "rooms.bin");
    b.resize(40); // 12 + 28 -> room count=2 > (40-12)/28
    writeFileBytes(d / "rooms.bin", b);
    checkDirErr(d, "rooms.bin: truncated rooms", "rooms_trunc_rooms");
  }
  {
    const auto d = makeMutatedCopy("rooms_trunc_tri");
    auto b = gothicglb::readFile(d / "rooms.bin");
    b.resize(440); // 12 + 28 + 400 -> 12 triangles > 400/36
    writeFileBytes(d / "rooms.bin", b);
    checkDirErr(d, "rooms.bin: truncated triangles", "rooms_trunc_tri");
  }
  {
    const auto d = makeMutatedCopy("rooms_nan");
    auto b = gothicglb::readFile(d / "rooms.bin");
    // room[0].min.x is at byte offset 12
    const uint32_t nanBits = 0x7FC00000u;
    for(size_t i = 0; i < 4; ++i) b[12 + i] = uint8_t(nanBits >> (8 * i));
    writeFileBytes(d / "rooms.bin", b);
    checkDirErr(d, "rooms.bin: non-finite coordinate", "rooms_nan");
  }
  {
    const auto d = makeMutatedCopy("rooms_trailing");
    auto b = gothicglb::readFile(d / "rooms.bin");
    b.push_back(0xBB);
    writeFileBytes(d / "rooms.bin", b);
    checkDirErr(d, "rooms.bin: trailing bytes", "rooms_trailing");
  }
  }

// ============================================================================
// 5. ScopedAllocCounter invariants & Paired A/B/B/A microbenchmarks
// ============================================================================
double percentileMs(std::vector<double> samples, double q) {
  if(samples.empty())
    return 0.0;
  std::sort(samples.begin(), samples.end());
  const double idx = q * double(samples.size() - 1u);
  const size_t lo  = static_cast<size_t>(idx);
  const size_t hi  = std::min(lo + 1u, samples.size() - 1u);
  const double f   = idx - double(lo);
  return samples[lo] * (1.0 - f) + samples[hi] * f;
  }

template<class ResultT, class BaselineFn, class ActualFn, class VerifyFn>
void runPairedBench(const char* name,
                    size_t warmupRounds,
                    size_t measureRounds,
                    BaselineFn&& runBaseline,
                    ActualFn&& runActual,
                    VerifyFn&& verify) {
  uint64_t beforeAllocs = 0, beforeBytes = 0;
  uint64_t afterAllocs  = 0, afterBytes  = 0;

  // Parity + allocation check
  {
    ResultT baseRes{};
    ResultT actRes{};
    {
      ScopedAllocCounter c(beforeAllocs, beforeBytes);
      baseRes = runBaseline();
    }
    {
      ScopedAllocCounter c(afterAllocs, afterBytes);
      actRes = runActual();
    }
    verify(baseRes, actRes);
    if constexpr(kCanCountAllocs) {
      CHECK(afterAllocs < beforeAllocs);
      CHECK(afterBytes < beforeBytes);
      }
  }

  for(size_t w = 0; w < warmupRounds; ++w) {
    auto a = runBaseline();
    doNotOptimize(a);
    benchSink ^= uint64_t(w);
    auto b = runActual();
    doNotOptimize(b);
    benchSink ^= uint64_t(w + 1u);
    }

  std::vector<double> beforeMs;
  std::vector<double> afterMs;
  beforeMs.reserve(measureRounds * 2u);
  afterMs.reserve(measureRounds * 2u);

  auto timeBefore = [&]() {
    std::atomic_signal_fence(std::memory_order_acq_rel);
    const auto t0 = Clock::now();
    auto res = runBaseline();
    doNotOptimize(res);
    std::atomic_signal_fence(std::memory_order_acq_rel);
    const auto t1 = Clock::now();
    beforeMs.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
    };
  auto timeAfter = [&]() {
    std::atomic_signal_fence(std::memory_order_acq_rel);
    const auto t0 = Clock::now();
    auto res = runActual();
    doNotOptimize(res);
    std::atomic_signal_fence(std::memory_order_acq_rel);
    const auto t1 = Clock::now();
    afterMs.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
    };

  // Interleaved A/B/B/A schedule
  for(size_t r = 0; r < measureRounds; ++r) {
    timeBefore();
    timeAfter();
    timeAfter();
    timeBefore();
    }

  const double beforeP50 = percentileMs(beforeMs, 0.50);
  const double afterP50  = percentileMs(afterMs, 0.50);
  const double beforeP95 = percentileMs(beforeMs, 0.95);
  const double afterP95  = percentileMs(afterMs, 0.95);

  std::printf("BENCH %-22s rounds=%zu before_allocs=%llu after_allocs=%llu before_bytes=%llu after_bytes=%llu "
              "before_p50_ms=%.3f after_p50_ms=%.3f before_p95_ms=%.3f after_p95_ms=%.3f\n",
              name, measureRounds * 2u,
              static_cast<unsigned long long>(beforeAllocs),
              static_cast<unsigned long long>(afterAllocs),
              static_cast<unsigned long long>(beforeBytes),
              static_cast<unsigned long long>(afterBytes),
              beforeP50, afterP50, beforeP95, afterP95);
  }

void testAllocInvariantsAndBenchmarks() {
  std::puts("[5/5] Running ScopedAllocCounter invariants and paired A/B/B/A microbenchmarks...");
  TempDirGuard tmp("worlddata-bench");

  auto verifyZen = [](const WorldData::ZenFile& base, const WorldData::ZenFile& act) {
    const auto diff = WorldData::compareZen(base, act);
    if(!diff.empty()) {
      std::fprintf(stderr, "Benchmark Zen parity diff: %s\n", diff.c_str());
      CHECK(false);
      }
    };

  {
    const auto path = tmp.path / "attachments_2k.zen.json";
    WorldData::writeZen(makeAttachmentsZen(2000), path);
    const auto bytes = gothicglb::readFile(path);
    runPairedBench<WorldData::ZenFile>(
      "2k_attachments_parseZen", 2, 6,
      [&]() { return Baseline::parseZen(bytes, "2k_attachments_parseZen"); },
      [&]() { return WorldData::parseZen(bytes, "2k_attachments_parseZen"); },
      verifyZen);
  }

  for(size_t count : {2000u, 10000u}) {
    const auto dir = tmp.path / ("scene_" + std::to_string(count));
    WorldData::write(makeWorldData(count), dir);
    runPairedBench<WorldData::Data>(
      count == 2000 ? "2k_world_read_dir" : "10k_world_read_dir", count == 2000 ? 2 : 1, 4,
      [&]() { return Baseline::read(dir); },
      [&]() { return WorldData::read(dir); },
      [](const WorldData::Data& base, const WorldData::Data& act) {
        const auto diff = WorldData::compare(base, act);
        if(!diff.empty()) {
          std::fprintf(stderr, "Benchmark Dir parity diff: %s\n", diff.c_str());
          CHECK(false);
          }
      });
  }

  // 1k_cutscene_parseZen
  {
    const auto z    = makeCutsceneZen(1000);
    const auto path = tmp.path / "cutscene_1k.zen.json";
    WorldData::writeZen(z, path);
    const auto bytes = gothicglb::readFile(path);

    runPairedBench<WorldData::ZenFile>(
      "1k_cutscene_parseZen", 2, 6,
      [&]() { return Baseline::parseZen(bytes, "1k_cutscene_parseZen"); },
      [&]() { return WorldData::parseZen(bytes, "1k_cutscene_parseZen"); },
      verifyZen);
  }
  }

} // namespace

int main() {
  testUtf8AndJsonStrings();
  testParityAllTypesAndKinds();
  testObjectIdTopologiesAndAliases();
  testErrorParity();
  testAllocInvariantsAndBenchmarks();

  if(g_failCount != 0) {
    std::fprintf(stderr, "gothic-worlddata-read-contract FAILED (%d failures)\n", g_failCount);
    return 1;
    }
  std::puts("gothic-worlddata-read-contract PASSED");
  return 0;
  }
