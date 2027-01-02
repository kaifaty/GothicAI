// Headless contract test, ScopedAllocCounter, baseline parity oracle, save/load check,
// and 4k-scale paired A/B/B/A microbenchmarks for WorldSound::tick(), WorldSound::execTriggerEvent(),
// and Sound::Sound() (zero Gothic II assets, zero GPU/window).

#include "commandline.h"
#include "game/gamerules.h"
#include "game/gamehost.h"
#include "game/gamesession.h"
#include "game/serialize.h"
#include "gothic.h"
#include "physics/collisionworld.h"
#include "physics/dynamicworld.h"
#include "resources.h"
#include "settings.h"
#include "sound/soundfx.h"
#include "world/objects/npc.h"
#include "world/objects/sound.h"
#include "world/triggers/abstracttrigger.h"
#include "world/world.h"
#include "world/componentstream.h"
#include "world/watersound.h"
#include "world/worldsound.h"
#include "world/worldsound_internal.h"
#include "world/worldsoundcomponents.h"
#include "worldentities.h"
#include "worldchunks.h"

#include <Tempest/MemReader>
#include <Tempest/MemWriter>
#include <Tempest/Pixmap>
#include <Tempest/SoundDevice>

#include <Jolt/Physics/Collision/Shape/BoxShape.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <new>
#if defined(_WIN32)
#include <random>
#else
#include <unistd.h>
#endif
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace {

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

} // namespace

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

struct WorldSoundContract final {
  using Effect                = WorldSound::Effect;
  using PEffect               = WorldSound::PEffect;
  using FreeSlotMap           = WorldSound::FreeSlotMap;
  using WorldEffDebugSnapshot = WorldSound::WorldEffDebugSnapshot;

  static constexpr size_t invalidIdx() noexcept { return WorldSound::kInvalidIdx; }

  static FreeSlotMap& freeSlot(WorldSound& ws) noexcept { return ws.freeSlot; }
  static const FreeSlotMap& freeSlot(const WorldSound& ws) noexcept { return ws.freeSlot; }

  static std::vector<PEffect>& effect(WorldSound& ws) noexcept { return ws.effect; }
  static const std::vector<PEffect>& effect(const WorldSound& ws) noexcept { return ws.effect; }

  static std::vector<PEffect>& effect3d(WorldSound& ws) noexcept { return ws.effect3d; }
  static const std::vector<PEffect>& effect3d(const WorldSound& ws) noexcept { return ws.effect3d; }

  static const auto& worldEffByName(const WorldSound& ws) noexcept { return ws.worldEffByName; }
  static const std::vector<size_t>& activeWorldEff(const WorldSound& ws) noexcept { return ws.activeWorldEff; }
  static const std::vector<size_t>& nearbyWorldEff(const WorldSound& ws) noexcept { return ws.nearbyWorldEff; }
  static size_t reactivatedHead(const WorldSound& ws) noexcept { return ws.reactivatedHead; }

  static const Tempest::Vec3& cachedEffPos(const WorldSound& ws) noexcept { return ws.cachedEffPos; }
  static const Tempest::Vec3& plPos(const WorldSound& ws) noexcept { return ws.plPos; }
  static bool worldEffDirty(const WorldSound& ws) noexcept { return ws.worldEffDirty; }
  static bool worldSoundsDirty(const WorldSound& ws) noexcept { return ws.worldSoundsDirty; }
  static bool worldSoundsEnabled(const WorldSound& ws) noexcept { return ws.worldSoundsEnabled; }

  static size_t lastTickFreeSlotVisited(const WorldSound& ws) noexcept { return ws.lastTickFreeSlotVisited; }
  static size_t lastTickWorldEffVisited(const WorldSound& ws) noexcept { return ws.lastTickWorldEffVisited; }
  static size_t lastExecTriggerVisited(const WorldSound& ws) noexcept { return ws.lastExecTriggerVisited; }
  static uint64_t nextSoundUpdate(const WorldSound& ws) noexcept { return ws.nextSoundUpdate; }

  static void snapshots(const WorldSound& ws, std::vector<WorldEffDebugSnapshot>& out) {
    ws.debugWorldEffSnapshots(out);
    }

  static Sound implAddSound(WorldSound& ws, const SoundFx& sfx, const Tempest::Vec3& pos, float rangeMax) {
    return ws.implAddSound(sfx, pos, rangeMax);
    }

  static void tickSlot(WorldSound& ws, std::vector<PEffect>& eff) { ws.tickSlot(eff); }
  static void tickSlot(WorldSound& ws, Effect& slot) { ws.tickSlot(slot); }
  static void tickSoundZone(WorldSound& ws, Npc& player) { ws.tickSoundZone(player); }
  static GameSession& game(WorldSound& ws) noexcept { return ws.game; }
  static World& owner(WorldSound& ws) noexcept { return ws.owner; }
  static std::mutex& syncMutex(WorldSound& ws) noexcept { return ws.sync; }

  using CompOrderedEntry   = WorldSound::Components::OrderedEntry;
  using CompTicketSnapshot = WorldSound::Components::TicketSnapshot;

  static std::unique_ptr<WorldSound::Components> makeHeadlessComponents(WorldEntities::Simulation& sim) {
    return std::unique_ptr<WorldSound::Components>(new WorldSound::Components(sim, nullptr, nullptr));
    }
  static void requestComponentsAt(WorldSound::Components& comp, WorldEntities::ComponentStream& stream,
                                  const Tempest::Vec3& listener, bool enabled) {
    comp.requestAt(stream, listener, enabled);
    }
  static void applyComponentChanges(WorldSound::Components& comp,
                                    std::span<const WorldEntities::ComponentStream::SoundLocation> batch,
                                    bool reset, WorldEntities::ComponentStream* stream = nullptr) {
    comp.applyLocationChanges(batch, reset, stream);
    }
  static void snapshotComponentOrder(const WorldSound::Components& comp, std::vector<CompOrderedEntry>& out) {
    comp.snapshotOrder(out);
    }
  static void snapshotComponentTickets(const WorldSound::Components& comp, std::vector<CompTicketSnapshot>& out) {
    comp.snapshotTickets(out);
    }
  static void setComponentLiveVoice(WorldSound::Components& comp, WorldEntities::EntityId id, bool active) {
    comp.setLiveVoiceForTest(id, active);
    }

  static PEffect makeFinishedSimEffect(World& world, uint64_t durationMs = 100) {
    auto ex = std::make_shared<Effect>();
    ex->simulationWorld     = &world;
    ex->simulationDuration  = durationMs;
    ex->simulationStartedAt = 0;
    ex->simulationPlaying   = true;
    ex->loop                = false;
    ex->active              = true;
    ex->ambient             = true;
    ex->maxDist             = 2500.f;
    ex->pos                 = Tempest::Vec3{0.f, 200.f, 0.f};
    return ex;
    }

  // Exact pre-optimization WorldSound::tick() freeSlot path (scans every entry without pruning).
#if defined(__GNUC__) || defined(__clang__)
  [[gnu::noinline]]
#endif
  static size_t baselineTickWithFullFreeSlot(WorldSound& ws,
                                             Npc& player,
                                             std::unordered_map<std::string, PEffect>& baselineFreeSlot) {
    std::lock_guard<std::mutex> guard(ws.sync);
    auto* camera = GameHost::inst().sessionCamera(ws.game);
    if(camera == nullptr)
      return 0;
    auto cx = camera->listenerPosition();
    ws.plPos = cx.pos;
    GameHost::inst().updateListenerPos(ws.game, cx);

    if(ws.worldSoundsDirty) {
      ws.worldSoundsEnabled = Settings::getI("SOUND", "worldSounds") != 0;
      ws.worldSoundsDirty   = false;
      }

    ws.tickSlot(ws.effect);
    ws.tickSlot(ws.effect3d);
    size_t visited = 0;
    for(auto& i : baselineFreeSlot) {
      ++visited;
      ws.tickSlot(*i.second);
      }
    ws.tickSoundZone(player);
    std::atomic_signal_fence(std::memory_order_acq_rel);
    return visited;
    }
  };

namespace {

int failCount = 0;

void expect(bool cond, const char* what, int line) {
  if(!cond) {
    std::fprintf(stderr, "FAIL line %d: %s\n", line, what);
    ++failCount;
    }
  }

#define CHECK(expr) expect(bool(expr), #expr, __LINE__)

volatile size_t g_benchSink = 0;

struct TempDirGuard final {
  fs::path path;

  TempDirGuard() = default;
  explicit TempDirGuard(fs::path p) noexcept : path(std::move(p)) {}
  TempDirGuard(const TempDirGuard&)            = delete;
  TempDirGuard& operator=(const TempDirGuard&) = delete;
  TempDirGuard(TempDirGuard&& other) noexcept : path(std::move(other.path)) {
    other.path.clear();
    }
  TempDirGuard& operator=(TempDirGuard&& other) noexcept {
    if(this != &other) {
      cleanup();
      path = std::move(other.path);
      other.path.clear();
      }
    return *this;
    }
  ~TempDirGuard() { cleanup(); }

  void cleanup() noexcept {
    if(path.empty())
      return;
    std::error_code       ec;
    const fs::file_status st = fs::symlink_status(path, ec);
    if(!ec && fs::is_directory(st) && !fs::is_symlink(st))
      fs::remove_all(path, ec);
    path.clear();
    }

  static TempDirGuard create() {
    const fs::path base = fs::temp_directory_path();
#if !defined(_WIN32)
    std::string       tmpl = (base / "gothic_world_sound_contract_XXXXXX").string();
    std::vector<char> buf(tmpl.begin(), tmpl.end());
    buf.push_back('\0');
    char* created = ::mkdtemp(buf.data());
    if(created == nullptr)
      throw std::runtime_error(std::string("mkdtemp failed: ") + std::strerror(errno));
    fs::path p(created);
#else
    std::random_device rd;
    fs::path           p;
    bool               ok = false;
    for(int attempt = 0; attempt < 64; ++attempt) {
      const uint64_t  suffix = (static_cast<uint64_t>(rd()) << 32) ^ static_cast<uint64_t>(rd());
      fs::path        cand   = base / ("gothic_world_sound_contract_" + std::to_string(suffix));
      std::error_code ec;
      if(fs::create_directory(cand, ec)) {
        p  = std::move(cand);
        ok = true;
        break;
        }
      }
    if(!ok)
      throw std::runtime_error("Failed to create unique temporary test directory");
#endif
    std::error_code       ec;
    const fs::file_status st = fs::symlink_status(p, ec);
    if(ec || !fs::is_directory(st) || fs::is_symlink(st)) {
      if(!ec && fs::is_directory(st) && !fs::is_symlink(st))
        fs::remove_all(p, ec);
      throw std::runtime_error("Created temp workspace is not a real directory");
      }
    return TempDirGuard(std::move(p));
    }
  };

struct TimingStats final {
  double medianUs = 0.0;
  double p95Us    = 0.0;
  double totalMs  = 0.0;
  };

TimingStats summarizeTimings(std::vector<double>& samplesUs) {
  TimingStats stats;
  if(samplesUs.empty())
    return stats;
  double sumUs = 0.0;
  for(double x : samplesUs)
    sumUs += x;
  stats.totalMs = sumUs * 0.001;
  std::sort(samplesUs.begin(), samplesUs.end());
  const size_t n = samplesUs.size();
  stats.medianUs = (n % 2 == 1) ? samplesUs[n / 2] : 0.5 * (samplesUs[n / 2 - 1] + samplesUs[n / 2]);
  const size_t p95Idx = std::min((n * 95) / 100, n - 1);
  stats.p95Us         = samplesUs[p95Idx];
  return stats;
  }

void writeBinaryFile(const fs::path& path, const void* data, size_t size) {
  const fs::path parent = path.parent_path();
  if(!parent.empty()) {
    std::error_code       ec;
    const fs::file_status preSt = fs::symlink_status(parent, ec);
    if(!ec && fs::is_symlink(preSt))
      throw std::runtime_error("Refusing symlink parent directory: " + parent.string());
    if(ec && ec != std::errc::no_such_file_or_directory)
      throw std::runtime_error("Failed to inspect parent directory: " + ec.message());
    if(!fs::exists(preSt)) {
      ec.clear();
      if(!fs::create_directories(parent, ec) || ec)
        throw std::runtime_error("Failed to create parent directory: " + ec.message());
      }
    const fs::file_status postSt = fs::symlink_status(parent, ec);
    if(ec || !fs::is_directory(postSt) || fs::is_symlink(postSt))
      throw std::runtime_error("Invalid parent directory: " + parent.string());
    }
  {
    std::error_code       ec;
    const fs::file_status fileSt = fs::symlink_status(path, ec);
    if(!ec && fs::is_symlink(fileSt))
      throw std::runtime_error("Refusing symlink output file: " + path.string());
    if(ec && ec != std::errc::no_such_file_or_directory)
      throw std::runtime_error("Failed to inspect output file: " + ec.message());
  }
  std::ofstream f(path, std::ios::binary | std::ios::trunc);
  if(!f)
    throw std::runtime_error("failed to open output file: " + path.string());
  if(size > 0)
    f.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(size));
  if(!f)
    throw std::runtime_error("failed to write output file: " + path.string());
  }

void writeWav16Frames(const fs::path& path,
                      double freqHz,
                      uint32_t frames,
                      uint32_t sampleRate,
                      uint16_t channels) {
  const uint32_t dataSize   = frames * uint32_t(channels) * 2u;
  const uint32_t riffSize   = 36u + dataSize;
  const uint32_t byteRate   = sampleRate * uint32_t(channels) * 2u;
  const uint16_t blockAlign = static_cast<uint16_t>(channels * 2u);

  std::vector<uint8_t> buf;
  buf.reserve(44u + dataSize);
  auto putBytes = [&](const void* p, size_t n) {
    const auto* b = static_cast<const uint8_t*>(p);
    buf.insert(buf.end(), b, b + n);
    };
  auto put16 = [&](uint16_t v) {
    buf.push_back(static_cast<uint8_t>(v & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
    };
  auto put32 = [&](uint32_t v) {
    buf.push_back(static_cast<uint8_t>(v & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 16) & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 24) & 0xFFu));
    };

  putBytes("RIFF", 4);
  put32(riffSize);
  putBytes("WAVE", 4);
  putBytes("fmt ", 4);
  put32(16u);
  put16(1u); // PCM
  put16(channels);
  put32(sampleRate);
  put32(byteRate);
  put16(blockAlign);
  put16(16u);
  putBytes("data", 4);
  put32(dataSize);

  constexpr double twoPi = 6.28318530717958647692;
  for(uint32_t i = 0; i < frames; ++i) {
    const double   s   = std::sin(twoPi * freqHz * double(i) / double(sampleRate));
    const int16_t  pcm = static_cast<int16_t>(std::lround(s * 16000.0));
    const uint16_t u   = static_cast<uint16_t>(pcm);
    for(uint16_t c = 0; c < channels; ++c)
      put16(u);
    }
  writeBinaryFile(path, buf.data(), buf.size());
  }

void writeWav16(const fs::path& path, double freqHz, double durationSec, uint32_t sampleRate, uint16_t channels) {
  const uint32_t frames = static_cast<uint32_t>(std::llround(durationSec * double(sampleRate)));
  writeWav16Frames(path, freqHz, frames, sampleRate, channels);
  }

asset::WorldMesh buildMeadowMesh() {
  asset::WorldMesh mesh;
  mesh.name = "MEADOW.ZEN";

  asset::Material grass{};
  grass.name              = "MEADOW_GRASS";
  grass.group             = asset::MaterialGroup::EARTH;
  grass.color             = asset::Color{76, 118, 62, 255};
  grass.texture           = "DEFAULT.TGA";
  grass.disable_collision = false;
  mesh.materials.push_back(grass);

  constexpr int   N    = 32;
  constexpr float Half = 6400.f;
  constexpr float Step = (2.f * Half) / float(N);

  mesh.vertices.reserve(size_t((N + 1) * (N + 1)));
  mesh.features.reserve(size_t((N + 1) * (N + 1)));

  asset::Vec3 bmin{ 1e9f,  1e9f,  1e9f};
  asset::Vec3 bmax{-1e9f, -1e9f, -1e9f};

  for(int iz = 0; iz <= N; ++iz) {
    for(int ix = 0; ix <= N; ++ix) {
      const float x = -Half + float(ix) * Step;
      const float z = -Half + float(iz) * Step;
      const float y = 40.f * std::sin(x * 0.0007f) * std::cos(z * 0.0007f);
      mesh.vertices.push_back(asset::Vec3{x, y, z});
      bmin.x = std::min(bmin.x, x); bmin.y = std::min(bmin.y, y); bmin.z = std::min(bmin.z, z);
      bmax.x = std::max(bmax.x, x); bmax.y = std::max(bmax.y, y); bmax.z = std::max(bmax.z, z);

      asset::VertexFeature f{};
      f.texture = asset::Vec2{float(ix) * 0.5f, float(iz) * 0.5f};
      f.light   = 0xFFFFFFFFu;
      f.normal  = asset::Vec3{0.f, 1.f, 0.f};
      mesh.features.push_back(f);
      }
    }

  mesh.bbox = asset::Aabb{bmin, bmax};

  const int stride = N + 1;
  for(int iz = 0; iz < N; ++iz) {
    for(int ix = 0; ix < N; ++ix) {
      const uint32_t v00 = uint32_t(iz * stride + ix);
      const uint32_t v10 = uint32_t(iz * stride + ix + 1);
      const uint32_t v01 = uint32_t((iz + 1) * stride + ix);
      const uint32_t v11 = uint32_t((iz + 1) * stride + ix + 1);

      auto addTri = [&](uint32_t a, uint32_t b, uint32_t c) {
        mesh.polygons.vertex_indices.push_back(a);
        mesh.polygons.vertex_indices.push_back(b);
        mesh.polygons.vertex_indices.push_back(c);
        mesh.polygons.feature_indices.push_back(a);
        mesh.polygons.feature_indices.push_back(b);
        mesh.polygons.feature_indices.push_back(c);
        mesh.polygons.material_indices.push_back(0);
        mesh.polygons.lightmap_indices.push_back(-1);
        asset::PolygonFlagSet flg{};
        flg.is_outdoor   = 1;
        flg.sector_index = -1;
        mesh.polygons.flags.push_back(flg);
        };
      addTri(v00, v11, v01);
      addTri(v00, v10, v11);
      }
    }

  return mesh;
  }

void prepareStandalonePackage(const fs::path& repoRoot, const fs::path& outDir) {
  std::error_code       ec;
  const fs::file_status outSt = fs::symlink_status(outDir, ec);
  if(ec || !fs::is_directory(outSt) || fs::is_symlink(outSt))
    throw std::runtime_error("Invalid temporary workspace directory: " + outDir.string());

  auto ensureNotSymlink = [](const fs::path& p) {
    std::error_code       stEc;
    const fs::file_status st = fs::symlink_status(p, stEc);
    if(!stEc && fs::is_symlink(st))
      throw std::runtime_error("Refusing symlink path in test workspace: " + p.string());
    };

  const fs::path srcDir = repoRoot / "mods" / "examples" / "empty_game";
  ensureNotSymlink(srcDir);
  for(const auto& entry : fs::recursive_directory_iterator(srcDir, fs::directory_options::skip_permission_denied)) {
    if(entry.is_symlink())
      throw std::runtime_error("Refusing symlink in empty_game template: " + entry.path().string());
    }

  fs::copy(srcDir, outDir, fs::copy_options::recursive | fs::copy_options::skip_symlinks, ec);
  if(ec)
    throw std::runtime_error("Failed to copy empty_game template: " + ec.message());

  const fs::path contentDir = outDir / "content";
  const fs::path worldDir   = contentDir / "worlds" / "meadow";
  ensureNotSymlink(contentDir);
  ensureNotSymlink(contentDir / "worlds");
  ensureNotSymlink(worldDir);
  const auto     mesh     = buildMeadowMesh();
  const auto     manifest = writeWorldChunks(mesh, WorldChunkSource{"MEADOW.ZEN", 0, 0}, worldDir, 6400);
  if(manifest.chunks.empty())
    throw std::runtime_error("writeWorldChunks produced zero chunks");

  const fs::path soundDir = contentDir / "sounds";
  ensureNotSymlink(soundDir);
  // 48 kHz yields exact integer millisecond durations (48 frames/ms).
  writeWav16(soundDir / "TEST_100MS.WAV",                             440.0, 0.1, 48000, 1);
  writeWav16(soundDir / "TEST_LOOP_100MS.WAV",                        523.0, 0.1, 48000, 1);
  writeWav16(soundDir / "TEST_DAY_100MS.WAV",                         660.0, 0.1, 48000, 1);
  writeWav16(soundDir / "TEST_NIGHT_100MS.WAV",                       330.0, 0.1, 48000, 1);
  writeWav16(soundDir / "LONG_WARM_CACHED_WAV_OVER_SSO_1.WAV",          587.0, 0.1, 48000, 1);
  writeWav16(soundDir / "LONG_ACTIVE_THROTTLED_SOUND_NAME_OVER_SSO.WAV",784.0, 0.2, 48000, 1);
  writeWav16Frames(soundDir / "TEST_0MS.WAV",                         440.0, 1u,  48000, 1);
  }

void configureHeadlessCamera(GameSession& session, const Tempest::Vec3& pos) {
  auto& cam = session.camera();
  cam.setViewport(1280, 720);
  cam.setMarvinMode(Camera::M_Free);
  cam.setPosition(pos);
  cam.setAngles(Tempest::PointF{0.f, 0.f});
  }

struct SoundPlacement {
  WorldEntities::Sound sound;
  Tempest::Vec3 position;
  };

void addSound(WorldSound& world,const SoundPlacement& source) {
  world.addSound(source.sound,source.position);
  }

SoundPlacement makeSound(std::string name, std::string clip, const Tempest::Vec3& pos,
                         float radius, asset::SoundMode mode, bool initiallyPlaying,
                         float randomDelay = 0.f, float randomDelayVar = 0.f) {
  WorldEntities::Sound sound;
  sound.name = std::move(name);
  sound.clip = std::move(clip);
  sound.radius = radius;
  sound.mode = uint8_t(mode);
  sound.enabled = initiallyPlaying;
  sound.delay = randomDelay;
  sound.variation = randomDelayVar;
  return {std::move(sound),pos};
  }

SoundPlacement makeDaytimeSound(std::string name, std::string daySound, std::string nightSound,
                                const Tempest::Vec3& pos, float radius, asset::SoundMode mode,
                                bool initiallyPlaying, float startTime, float endTime,
                                float randomDelay = 0.f, float randomDelayVar = 0.f) {
  auto source = makeSound(std::move(name),std::move(daySound),pos,radius,mode,initiallyPlaying,
                          randomDelay,randomDelayVar);
  source.sound.alternate = std::move(nightSound);
  source.sound.startHour = startTime;
  source.sound.endHour = endTime;
  return source;
  }

// Exact pre-optimization WorldSound::WSound + WorldSound::tick() / execTriggerEvent() oracle.
class BaselineWorldSoundOracle final {
  public:
    struct SimEffect final {
      uint64_t duration  = 0;
      uint64_t startedAt = 0;
      bool     playing   = false;
      bool     loop      = false;
      bool     active    = true;

      bool isFinished(uint64_t now) const noexcept {
        return !playing || (now >= startedAt && now - startedAt >= duration);
        }
      void play(uint64_t now) noexcept {
        startedAt = now;
        playing   = true;
        }
      };

    struct BaselineWSound final {
      std::shared_ptr<SimEffect> current;
      const SoundFx*             eff[2] = {};
      std::string                pending[2];

      std::string                vobName;
      Tempest::Vec3              pos;
      float                      sndRadius      = 2500.f;

      bool                       loop           = false;
      bool                       active         = false;
      uint64_t                   delay          = 0;
      uint64_t                   delayVar       = 0;
      uint64_t                   restartTimeout = 0;

      gtime                      sndStart;
      gtime                      sndEnd;
      };

    void addSound(const SoundPlacement& source) {
      const auto& sound = source.sound;
      const char* envVal = std::getenv("JIVAT_LAZY_VOB_SOUNDS");
      const bool  lazy   = (envVal == nullptr || std::string_view(envVal) != "0");

      BaselineWSound s;
      s.vobName   = sound.name;
      s.loop      = sound.mode == uint8_t(asset::SoundMode::LOOP);
      s.active    = sound.enabled;
      s.delay     = uint64_t(sound.delay * 1000);
      s.delayVar  = uint64_t(sound.variation * 1000);
      if(lazy)
        s.pending[0] = sound.clip;
      else
        s.eff[0] = GameHost::inst().loadSoundFx(sound.clip);

      s.pos       = source.position;
      s.sndRadius = sound.radius;

      if(!sound.alternate.empty()) {
        const float b     = sound.startHour;
        const float e     = sound.endHour;
        s.sndStart        = gtime(int(b), int(b * 60) % 60);
        s.sndEnd          = gtime(int(e), int(e * 60) % 60);
        if(lazy)
          s.pending[1] = sound.alternate;
        else
          s.eff[1] = GameHost::inst().loadSoundFx(sound.alternate);
        } else {
        s.sndStart = gtime(0, 0);
        s.sndEnd   = gtime(24, 0);
        }

      worldEff.emplace_back(std::move(s));
      worldEffDirty = true;
      }

    std::pair<bool, size_t> execTriggerEvent(const TriggerEvent& e) {
      bool   emitted = false;
      size_t visited = 0;
      for(auto& i : worldEff) {
        ++visited;
        if(i.vobName == e.target) {
          i.active = true;
          emitted  = true;
          }
        }
      return {emitted, visited};
      }

    size_t tick(const Tempest::Vec3& camPos, uint64_t tickCount, gtime worldTime, bool worldSounds) {
      size_t visited = 0;
      plPos = camPos;

      if(worldSounds) {
        constexpr float margin = 500.f;
        if(worldEffDirty || (plPos - cachedEffPos).quadLength() > margin * margin) {
          cachedEffPos  = plPos;
          worldEffDirty = false;
          nearbyWorldEff.clear();
          for(size_t idx = 0; idx < worldEff.size(); ++idx) {
            ++visited;
            const auto& i     = worldEff[idx];
            const float reach = i.sndRadius + 2000.f + margin;
            if(i.current != nullptr || (i.pos - cachedEffPos).quadLength() < reach * reach)
              nearbyWorldEff.push_back(idx);
            }
          }
        }

      unsigned loadsLeft = 2;
      for(size_t idx : nearbyWorldEff) {
        if(!worldSounds)
          break;
        ++visited;
        auto& i = worldEff[idx];

        const float preloadDist = i.sndRadius + 2000.f;
        if((i.pos - plPos).quadLength() < preloadDist * preloadDist) {
          for(size_t s = 0; s < 2 && loadsLeft > 0; ++s) {
            if(i.pending[s].empty())
              continue;
            i.eff[s] = GameHost::inst().loadSoundFx(i.pending[s]);
            i.pending[s].clear();
            --loadsLeft;
            }
          }

        const bool curFinished = (i.current == nullptr) ? true : i.current->isFinished(tickCount);
        if(!i.active || !curFinished)
          continue;
        if(curFinished)
          i.current.reset();

        if(i.restartTimeout > tickCount && !i.loop)
          continue;

        if(!isInListenerRange(i.pos, i.sndRadius))
          continue;

        const gtime t   = gtime(0, worldTime.hour(), worldTime.minute());
        const SoundFx* snd = (i.sndStart <= t && t < i.sndEnd) ? i.eff[0] : i.eff[1];
        if(snd == nullptr)
          continue;

        const auto sample = snd->selectSample();
        if(sample.sound != nullptr && !sample.sound->isEmpty()) {
          auto ex      = std::make_shared<SimEffect>();
          ex->duration = sample.sound->timeLength();
          ex->loop     = sample.loop;
          ex->active   = true;
          i.current    = ex;
          effect.emplace_back(ex);
          i.current->play(tickCount);
          }

        i.restartTimeout = tickCount + i.delay;
        if(i.delayVar > 0)
          i.restartTimeout += uint64_t(std::rand()) % i.delayVar;

        if(!i.loop)
          i.active = false;
        }

      // Baseline two-pass tickSlot(effect)
      for(size_t k = 0; k < effect.size();) {
        auto& e = *effect[k];
        if(e.isFinished(tickCount) && !(e.loop && e.active)) {
          effect[k] = std::move(effect.back());
          effect.pop_back();
          } else {
          ++k;
          }
        }
      for(auto& e : effect) {
        if(e->isFinished(tickCount) && e->loop)
          e->play(tickCount);
        }

      return visited;
      }

    // Paired Bench B helper: executes baseline worldEff scan + real WorldSound sync/slot/zone overhead.
#if defined(__GNUC__) || defined(__clang__)
    [[gnu::noinline]]
#endif
    size_t benchTickWithHost(WorldSound& ws, Npc& player, uint64_t tickCount, gtime worldTime) {
      std::lock_guard<std::mutex> guard(WorldSoundContract::syncMutex(ws));
      auto* camera = GameHost::inst().sessionCamera(WorldSoundContract::game(ws));
      if(camera == nullptr)
        return 0;
      auto cx = camera->listenerPosition();
      GameHost::inst().updateListenerPos(WorldSoundContract::game(ws), cx);
      const size_t visited = tick(cx.pos, tickCount, worldTime, true);
      WorldSoundContract::tickSlot(ws, WorldSoundContract::effect(ws));
      WorldSoundContract::tickSlot(ws, WorldSoundContract::effect3d(ws));
      WorldSoundContract::tickSoundZone(ws, player);
      std::atomic_signal_fence(std::memory_order_acq_rel);
      return visited;
      }

    void debugSnapshots(std::vector<WorldSoundContract::WorldEffDebugSnapshot>& out) const {
      out.clear();
      out.reserve(worldEff.size());
      for(const auto& w : worldEff) {
        WorldSoundContract::WorldEffDebugSnapshot snap;
        snap.active         = w.active;
        snap.restartTimeout = w.restartTimeout;
        snap.pending0       = w.pending[0].size();
        snap.pending1       = w.pending[1].size();
        snap.currentEmpty   = (w.current == nullptr);
        out.push_back(snap);
        }
      }

    size_t worldEffCount() const noexcept { return worldEff.size(); }
    size_t effectCount() const noexcept { return effect.size(); }

  private:
    bool isInListenerRange(const Tempest::Vec3& pos, float sndRgn) const noexcept {
      const float dist = sndRgn + 800.f;
      return (pos - plPos).quadLength() < dist * dist;
      }

    std::vector<BaselineWSound>             worldEff;
    std::vector<size_t>                     nearbyWorldEff;
    std::vector<std::shared_ptr<SimEffect>> effect;
    Tempest::Vec3                           plPos{-1000000.f, -1000000.f, -1000000.f};
    Tempest::Vec3                           cachedEffPos{-1000000.f, -1000000.f, -1000000.f};
    bool                                    worldEffDirty = true;
  };

// ============================================================================
// 1. freeSlot throttling, expiry pruning, looping retention & single-pass tickSlot
// ============================================================================
void testFreeSlotAndTickSlot(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  CHECK(session->world() != nullptr);
  CHECK(session->player() != nullptr);
  auto* world = session->world();
  if(world == nullptr || session->player() == nullptr)
    return;

  auto* wsound = world->sound();
  CHECK(wsound != nullptr);
  if(wsound == nullptr)
    return;

  const Tempest::Vec3 camOrigin{0.f, 200.f, 0.f};
  configureHeadlessCamera(*session, camOrigin);
  session->tick(16);

  CHECK(WorldSoundContract::freeSlot(*wsound).empty());
  CHECK(WorldSoundContract::lastTickFreeSlotVisited(*wsound) == 0);

  // 1a. Emit freeSlot=true 100 ms cue + play(); duplicate in [0, 100) ms is throttled.
  {
    Sound s1(*world, Sound::T_Regular, "TEST_100MS.WAV", camOrigin + Tempest::Vec3{10.f, 0.f, 0.f}, 2500.f, true);
    CHECK(!s1.isEmpty());
    CHECK(s1.effectPrefferedTime() == 100);
    CHECK(WorldSoundContract::freeSlot(*wsound).size() == 1);
    s1.play();
    CHECK(!s1.isFinished());

    session->tick(16); // elapsed = 16 ms < 100 ms
    CHECK(WorldSoundContract::freeSlot(*wsound).size() == 1);
    CHECK(WorldSoundContract::lastTickFreeSlotVisited(*wsound) == 1);

    Sound dup(*world, Sound::T_Regular, "TEST_100MS.WAV", camOrigin + Tempest::Vec3{10.f, 0.f, 0.f}, 2500.f, true);
    CHECK(dup.isEmpty());
    CHECK(WorldSoundContract::freeSlot(*wsound).size() == 1);

    // Advance to 96 ms (5 more ticks of 16 ms): still active and throttled.
    for(int i = 0; i < 5; ++i)
      session->tick(16);
    CHECK(!s1.isFinished());
    CHECK(WorldSoundContract::freeSlot(*wsound).size() == 1);
    CHECK(WorldSoundContract::lastTickFreeSlotVisited(*wsound) == 1);
    Sound dupNearEnd(*world, Sound::T_Regular, "TEST_100MS.WAV", camOrigin + Tempest::Vec3{10.f, 0.f, 0.f}, 2500.f, true);
    CHECK(dupNearEnd.isEmpty());

    // Tick past 100 ms (112 ms): pruned from freeSlot!
    session->tick(16);
    CHECK(s1.isFinished());
    CHECK(WorldSoundContract::freeSlot(*wsound).empty());
    CHECK(WorldSoundContract::lastTickFreeSlotVisited(*wsound) == 1);

    // Next tick visits 0 entries.
    session->tick(16);
    CHECK(WorldSoundContract::freeSlot(*wsound).empty());
    CHECK(WorldSoundContract::lastTickFreeSlotVisited(*wsound) == 0);

    // Re-emitting the same cue succeeds after expiry pruning.
    Sound s2(*world, Sound::T_Regular, "TEST_100MS.WAV", camOrigin + Tempest::Vec3{10.f, 0.f, 0.f}, 2500.f, true);
    CHECK(!s2.isEmpty());
    CHECK(WorldSoundContract::freeSlot(*wsound).size() == 1);
    s2.play();
    for(int i = 0; i < 7; ++i)
      session->tick(16);
    CHECK(WorldSoundContract::freeSlot(*wsound).empty());
    session->tick(16);
    CHECK(WorldSoundContract::lastTickFreeSlotVisited(*wsound) == 0);
  }

  // 1b. Looping freeSlot retention (including edge case setLooping(true); setActive(false); play();).
  {
    Sound loopActive(*world, Sound::T_Regular, "TEST_LOOP_100MS.WAV", camOrigin + Tempest::Vec3{20.f, 0.f, 0.f}, 2500.f, true);
    CHECK(!loopActive.isEmpty());
    loopActive.setLooping(true);
    loopActive.play();

    Sound loopInactive(*world, Sound::T_Regular, "TEST_100MS.WAV", camOrigin + Tempest::Vec3{30.f, 0.f, 0.f}, 2500.f, true);
    CHECK(!loopInactive.isEmpty());
    loopInactive.setLooping(true);
    loopInactive.setActive(false);
    loopInactive.play();

    CHECK(WorldSoundContract::freeSlot(*wsound).size() == 2);

    // Advance past 100 ms: NEITHER looping slot is pruned, and both restart via slot.play().
    for(int i = 0; i < 7; ++i)
      session->tick(16);
    CHECK(WorldSoundContract::freeSlot(*wsound).size() == 2);
    CHECK(WorldSoundContract::lastTickFreeSlotVisited(*wsound) == 2);
    CHECK(!loopActive.isFinished());
    CHECK(!loopInactive.isFinished());

    // Advance another 100 ms cycle to verify continued looping & occlusion updates.
    for(int i = 0; i < 7; ++i)
      session->tick(16);
    CHECK(WorldSoundContract::freeSlot(*wsound).size() == 2);
    CHECK(WorldSoundContract::lastTickFreeSlotVisited(*wsound) == 2);
    CHECK(!loopActive.isFinished());
    CHECK(!loopInactive.isFinished());

    // Clear loop flag so both prune cleanly.
    loopActive.setLooping(false);
    loopInactive.setLooping(false);
    for(int i = 0; i < 7; ++i)
      session->tick(16);
    CHECK(WorldSoundContract::freeSlot(*wsound).empty());
    session->tick(16);
    CHECK(WorldSoundContract::lastTickFreeSlotVisited(*wsound) == 0);
  }

  // 1c. freeSlot=false (T_Regular and T_3D) leaves freeSlot untouched & single-pass tickSlot parity.
  {
    Sound regFinish1(*world, Sound::T_Regular, "TEST_100MS.WAV", camOrigin, 2500.f, false);
    Sound regLoop(*world, Sound::T_Regular, "TEST_LOOP_100MS.WAV", camOrigin, 2500.f, false);
    Sound regLoopInactive(*world, Sound::T_Regular, "TEST_100MS.WAV", camOrigin, 2500.f, false);
    Sound regFinish2(*world, Sound::T_Regular, "TEST_100MS.WAV", camOrigin, 2500.f, false);

    Sound d3Finish(*world, Sound::T_3D, "TEST_100MS.WAV", camOrigin, 2500.f, false);
    Sound d3Loop(*world, Sound::T_3D, "TEST_LOOP_100MS.WAV", camOrigin, 2500.f, false);
    Sound d3LoopInactive(*world, Sound::T_3D, "TEST_100MS.WAV", camOrigin, 2500.f, false);

    CHECK(WorldSoundContract::freeSlot(*wsound).empty());
    CHECK(WorldSoundContract::effect(*wsound).size() == 4);
    CHECK(WorldSoundContract::effect3d(*wsound).size() == 3);

    regFinish1.setLooping(false);     regFinish1.play();
    regLoop.setLooping(true);         regLoop.setActive(true);       regLoop.play();
    regLoopInactive.setLooping(true); regLoopInactive.setActive(false); regLoopInactive.play();
    regFinish2.setLooping(false);     regFinish2.play();

    d3Finish.setLooping(false);       d3Finish.play();
    d3Loop.setLooping(true);          d3Loop.setActive(true);        d3Loop.play();
    d3LoopInactive.setLooping(true);  d3LoopInactive.setActive(false);  d3LoopInactive.play();

    session->tick(16);
    CHECK(WorldSoundContract::freeSlot(*wsound).empty());
    CHECK(WorldSoundContract::effect(*wsound).size() == 4);
    CHECK(WorldSoundContract::effect3d(*wsound).size() == 3);

    // Past 100 ms: single-pass tickSlot prunes finished and (loop && !active), keeps (loop && active).
    for(int i = 0; i < 6; ++i)
      session->tick(16);
    CHECK(WorldSoundContract::freeSlot(*wsound).empty());
    CHECK(WorldSoundContract::effect(*wsound).size() == 1);
    CHECK(WorldSoundContract::effect3d(*wsound).size() == 1);
    CHECK(regFinish1.isFinished());
    CHECK(regFinish2.isFinished());
    CHECK(regLoopInactive.isFinished());
    CHECK(!regLoop.isFinished());
    CHECK(d3Finish.isFinished());
    CHECK(d3LoopInactive.isFinished());
    CHECK(!d3Loop.isFinished());

    regLoop.setLooping(false);
    d3Loop.setLooping(false);
    for(int i = 0; i < 7; ++i)
      session->tick(16);
    CHECK(WorldSoundContract::effect(*wsound).empty());
    CHECK(WorldSoundContract::effect3d(*wsound).empty());
  }
  }

// ============================================================================
// 2. ScopedAllocCounter zero-allocation & paired reduction contracts
// ============================================================================
void testScopedAllocations(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  CHECK(session->world() != nullptr);
  CHECK(session->player() != nullptr);
  auto* world = session->world();
  auto* hero  = session->player();
  if(world == nullptr || hero == nullptr)
    return;

  auto* wsound = world->sound();
  CHECK(wsound != nullptr);
  if(wsound == nullptr)
    return;

  const Tempest::Vec3 camOrigin{0.f, 200.f, 0.f};
  configureHeadlessCamera(*session, camOrigin);
  session->tick(16);

  // 2a. Out-of-range Sound(...) -> 0 heap allocations.
  {
    const Tempest::Vec3 outOfRangePos = camOrigin + Tempest::Vec3{50000.f, 0.f, 0.f};
    uint64_t allocCnt = 0, allocBytes = 0;
    bool empty = false;
    {
      ScopedAllocCounter ac(allocCnt, allocBytes);
      Sound s(*world, Sound::T_Regular, "LONG_UNREGISTERED_SOUND_NAME_OVER_SSO_1.WAV", outOfRangePos, 2500.f, false);
      empty = s.isEmpty();
    }
    CHECK(empty);
    CHECK(allocCnt == 0 && allocBytes == 0);
  }

  // 2b. Pre-warmed sndWavCache with freeSlot=false -> exact -1 heap allocation vs baseline std::string(s).
  {
    constexpr std::string_view kWarmWav = "LONG_WARM_CACHED_WAV_OVER_SSO_1.WAV";
    // Pre-warm sndWavCache and drop unplayed effect on next tick.
    {
      Sound warm(*world, Sound::T_Regular, kWarmWav, camOrigin, 2500.f, false);
      CHECK(!warm.isEmpty());
    }
    session->tick(16);
    CHECK(WorldSoundContract::effect(*wsound).empty());

    uint64_t baseAllocs = 0, baseBytes = 0;
    bool baseOk = false;
    {
      ScopedAllocCounter ac(baseAllocs, baseBytes);
      // Baseline Sound::Sound unconditionally materialized `const auto cname = std::string(s);` before loadSoundWavFx.
      const auto cname = std::string(kWarmWav);
      Sound sBase(*world, Sound::T_Regular, cname, camOrigin, 2500.f, false);
      baseOk = !sBase.isEmpty();
    }
    session->tick(16);

    uint64_t optAllocs = 0, optBytes = 0;
    bool optOk = false;
    {
      ScopedAllocCounter ac(optAllocs, optBytes);
      Sound sOpt(*world, Sound::T_Regular, kWarmWav, camOrigin, 2500.f, false);
      optOk = !sOpt.isEmpty();
    }
    session->tick(16);

    CHECK(baseOk && optOk);
    CHECK(optAllocs + 1u == baseAllocs);
    CHECK(optBytes < baseBytes);
  }

  // 2c. Throttled freeSlot=true hit -> 0 heap allocations.
  {
    constexpr std::string_view kThrottledWav = "LONG_ACTIVE_THROTTLED_SOUND_NAME_OVER_SSO.WAV";
    Sound active(*world, Sound::T_Regular, kThrottledWav, camOrigin, 2500.f, true);
    CHECK(!active.isEmpty());
    active.play();
    session->tick(16);

    uint64_t allocCnt = 0, allocBytes = 0;
    bool throttledEmpty = false;
    {
      ScopedAllocCounter ac(allocCnt, allocBytes);
      Sound throttled(*world, Sound::T_Regular, kThrottledWav, camOrigin, 2500.f, true);
      throttledEmpty = throttled.isEmpty();
    }
    CHECK(throttledEmpty);
    CHECK(allocCnt == 0 && allocBytes == 0);

    // Expire throttled slot so freeSlot returns to empty.
    for(int i = 0; i < 13; ++i)
      session->tick(16);
    CHECK(WorldSoundContract::freeSlot(*wsound).empty());
  }

  // 2d. Steady-state WorldSound::tick(*hero) when idle -> 0 heap allocations.
  {
    // Warm nextSoundUpdate / worldEffDirty / worldSoundsDirty.
    session->tick(16);
    CHECK(WorldSoundContract::freeSlot(*wsound).empty());
    CHECK(WorldSoundContract::effect(*wsound).empty());
    CHECK(WorldSoundContract::activeWorldEff(*wsound).empty());
    CHECK(world->tickCount() < WorldSoundContract::nextSoundUpdate(*wsound));

    uint64_t allocCnt = 0, allocBytes = 0;
    {
      ScopedAllocCounter ac(allocCnt, allocBytes);
      wsound->tick(*hero);
    }
    CHECK(allocCnt == 0 && allocBytes == 0);
  }

  // 2e. Steady-state WorldSound::tick(*hero) with active pre-warmed loops -> 0 heap allocations.
  {
    Sound freeLoop(*world, Sound::T_Regular, "TEST_LOOP_100MS.WAV", camOrigin, 2500.f, true);
    CHECK(!freeLoop.isEmpty());
    freeLoop.setLooping(true);
    freeLoop.setAmbient(true);
    freeLoop.play();

    Sound effLoop(*world, Sound::T_Regular, "TEST_100MS.WAV", camOrigin, 2500.f, false);
    CHECK(!effLoop.isEmpty());
    effLoop.setLooping(true);
    effLoop.setAmbient(true);
    effLoop.play();

    addSound(*wsound, makeSound("LOOP_STEADY_VOB", "TEST_LOOP_100MS.WAV", camOrigin, 2500.f,
                                  asset::SoundMode::LOOP, true));

    // Also add an inactive triggered VOB with a >SSO vobName for 2f.
    addSound(*wsound, makeSound("LONG_TRIGGERED_VOB_NAME_OVER_SSO_LIMIT", "TEST_100MS.WAV",
                                  camOrigin, 2500.f, asset::SoundMode::ONCE, false));

    // Warm lazy loads + spatial rebuild + initial playback.
    session->tick(16);
    session->tick(16);
    CHECK(WorldSoundContract::freeSlot(*wsound).size() == 1);
    CHECK(WorldSoundContract::activeWorldEff(*wsound).size() == 1);
    CHECK(world->tickCount() < WorldSoundContract::nextSoundUpdate(*wsound));

    uint64_t allocCnt = 0, allocBytes = 0;
    {
      ScopedAllocCounter ac(allocCnt, allocBytes);
      wsound->tick(*hero);
    }
    CHECK(allocCnt == 0 && allocBytes == 0);

    // 2f. execTriggerEvent (matching >SSO vobName & missing >SSO vobName) -> 0 heap allocations.
    TriggerEvent hitEvt("LONG_TRIGGERED_VOB_NAME_OVER_SSO_LIMIT", "SRC", TriggerEvent::T_Trigger);
    TriggerEvent missEvt("LONG_MISSING_VOB_NAME_OVER_SSO_LIMIT", "SRC", TriggerEvent::T_Trigger);

    uint64_t hitAllocs = 0, hitBytes = 0;
    bool hitRes = false;
    {
      ScopedAllocCounter ac(hitAllocs, hitBytes);
      hitRes = wsound->execTriggerEvent(hitEvt);
    }
    CHECK(hitRes);
    CHECK(hitAllocs == 0 && hitBytes == 0);
    CHECK(WorldSoundContract::lastExecTriggerVisited(*wsound) == 1);

    uint64_t missAllocs = 0, missBytes = 0;
    bool missRes = true;
    {
      ScopedAllocCounter ac(missAllocs, missBytes);
      missRes = wsound->execTriggerEvent(missEvt);
    }
    CHECK(!missRes);
    CHECK(missAllocs == 0 && missBytes == 0);
    CHECK(WorldSoundContract::lastExecTriggerVisited(*wsound) == 0);
  }

  // 2g. #2715: Gothic::prepareSoundFx / loadSoundFx / loadSoundWavFx, SoundFx::selectSample(),
  //     and SoundFx::Cache::load() cache hits -> 0 heap allocations with >SSO string_view slices.
  {
    constexpr std::string_view kWarmWav = "LONG_WARM_CACHED_WAV_OVER_SSO_1.WAV";
    constexpr std::string_view kWarmSfx = "LONG_WARM_CACHED_WAV_OVER_SSO_1";

    SoundFx* fx  = gothic.loadSoundFx(kWarmSfx);
    SoundFx* wav = gothic.loadSoundWavFx(kWarmWav);
    CHECK(fx != nullptr && wav != nullptr);
    if(fx != nullptr && wav != nullptr) {
      CHECK(fx->selectSample().sound != nullptr);
      CHECK(wav->selectSample().sound != nullptr);

      SoundFx::Cache localCache;
      const auto     cachedBuf = localCache.load(kWarmWav);
      CHECK(cachedBuf != nullptr);

      const std::string      paddedWav = std::string("[") + std::string(kWarmWav) + "]";
      const std::string      paddedSfx = std::string("[") + std::string(kWarmSfx) + "]";
      const std::string_view wavSlice(paddedWav.data() + 1, kWarmWav.size());
      const std::string_view sfxSlice(paddedSfx.data() + 1, kWarmSfx.size());

      uint64_t allocCnt = 0, allocBytes = 0;
      {
        ScopedAllocCounter ac(allocCnt, allocBytes);
        for(int i = 0; i < 16; ++i) {
          CHECK(gothic.prepareSoundFx(sfxSlice));
          CHECK(gothic.loadSoundFx(sfxSlice) == fx);
          CHECK(gothic.loadSoundWavFx(wavSlice) == wav);
          CHECK(fx->selectSample().sound != nullptr);
          CHECK(wav->selectSample().sound != nullptr);
          CHECK(localCache.load(wavSlice) == cachedBuf);
          }
      }
      CHECK(allocCnt == 0 && allocBytes == 0);
      }
  }
  }

// ============================================================================
// 3. Baseline Oracle Bitwise Parity (worldEff, nearbyWorldEff, loadsLeft=2,
//    std::rand(), execTriggerEvent, worldSounds true->false->true toggle)
// ============================================================================
void testBaselineParityOracle(Gothic& gothic) {
  const Tempest::Vec3 camOrigin{0.f, 200.f, 0.f};
  const Tempest::Vec3 posFar{6000.f, 200.f, 0.f};
  const Tempest::Vec3 posOutOfRange{25000.f, 200.f, 0.f};

  std::vector<SoundPlacement>        vobs;
  std::vector<SoundPlacement> daytimeVobs;
  enum class VobKind : uint8_t { Regular, Daytime };
  std::vector<std::pair<VobKind, size_t>> fixtureOrder;

  auto pushRegular = [&](SoundPlacement v) {
    fixtureOrder.emplace_back(VobKind::Regular, vobs.size());
    vobs.push_back(std::move(v));
    };
  auto pushDaytime = [&](SoundPlacement v) {
    fixtureOrder.emplace_back(VobKind::Daytime, daytimeVobs.size());
    daytimeVobs.push_back(std::move(v));
    };

  // 0: Looping active VOB at origin with delay/delayVar.
  pushRegular(makeSound("SND_LOOP_0", "TEST_LOOP_100MS.WAV", camOrigin, 2500.f,
                           asset::SoundMode::LOOP, true, 0.05f, 0.03f));
  // 1: One-shot initially_playing VOB at origin with randomized delayVar (will retire, then reactivate).
  pushRegular(makeSound("SND_ONESHOT", "TEST_100MS.WAV", camOrigin, 2500.f,
                           asset::SoundMode::ONCE, true, 0.02f, 0.04f));
  // 2: Inactive triggered VOB at origin.
  pushRegular(makeSound("SND_GATE", "TEST_100MS.WAV", camOrigin, 2500.f,
                           asset::SoundMode::ONCE, false, 0.01f, 0.02f));
  // 3 & 4: Duplicate vob_name "SND_PAIR" (both at origin, different sounds).
  pushRegular(makeSound("SND_PAIR", "TEST_100MS.WAV", camOrigin, 2500.f,
                           asset::SoundMode::ONCE, false, 0.01f, 0.02f));
  pushRegular(makeSound("SND_PAIR", "TEST_LOOP_100MS.WAV", camOrigin, 2500.f,
                           asset::SoundMode::ONCE, false, 0.03f, 0.02f));
  // 5: Empty vob_name "" (inactive, triggered via empty target).
  pushRegular(makeSound("", "TEST_100MS.WAV", camOrigin, 2500.f,
                           asset::SoundMode::ONCE, false, 0.f, 0.02f));
  // 6: Daytime VOB at origin (has both sound_name and sound_name2 pending).
  pushDaytime(makeDaytimeSound("SND_DAYTIME_NEAR", "TEST_DAY_100MS.WAV", "TEST_NIGHT_100MS.WAV",
                                  camOrigin, 2500.f, asset::SoundMode::ONCE, true,
                                  6.f, 18.f, 0.01f, 0.02f));
  // 7: Active VOB with missing sound_name (loads empty SoundFx, plays nothing, retires).
  pushRegular(makeSound("SND_MISSING_SFX", "MISSING_UNREGISTERED_SFX.WAV", camOrigin, 2500.f,
                           asset::SoundMode::ONCE, true));
  // 8: Active VOB with empty sound_name "" (eff[0] == nullptr branch, stays active).
  pushRegular(makeSound("SND_EMPTY_SFX", "", camOrigin, 2500.f,
                           asset::SoundMode::ONCE, true));
  // 9: Far lazy active daytime VOB (outside preloadDist at camOrigin, loads after teleport to posFar).
  pushDaytime(makeDaytimeSound("SND_FAR_DAY", "TEST_DAY_100MS.WAV", "TEST_NIGHT_100MS.WAV",
                                  posFar, 2500.f, asset::SoundMode::ONCE, true,
                                  6.f, 18.f, 0.01f, 0.03f));
  // 10: Far lazy inactive VOB (outside preloadDist at camOrigin, loads after teleport to posFar).
  pushRegular(makeSound("SND_FAR_IDLE", "TEST_100MS.WAV", posFar, 2500.f,
                           asset::SoundMode::ONCE, false));
  // 11: Permanently out-of-range VOB (never prefetched, keeps pending[0] & activeWorldEff membership).
  pushRegular(makeSound("SND_OOR", "TEST_100MS.WAV", posOutOfRange, 2500.f,
                           asset::SoundMode::ONCE, true));

  struct StepRecord final {
    Tempest::Vec3                                     camPos;
    uint64_t                                          tickCount = 0;
    gtime                                             worldTime;
    bool                                              worldSounds = true;
    size_t                                            liveEffectSize = 0;
    size_t                                            liveWorldEffVisited = 0;
    std::vector<WorldSoundContract::WorldEffDebugSnapshot> liveSnaps;
    };

  std::vector<StepRecord>           steps;
  std::vector<std::pair<size_t, std::pair<std::string, bool>>> liveTriggerResults;
  constexpr unsigned int kParitySeed = 0x5EED1234u;

  // Run live WorldSound scenario.
  {
    auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
    CHECK(session->world() != nullptr);
    auto* world  = session->world();
    auto* wsound = world->sound();
    CHECK(wsound != nullptr);
    if(world == nullptr || wsound == nullptr)
      return;

    Settings::setI("SOUND", "worldSounds", 1);
    configureHeadlessCamera(*session, camOrigin);
    for(const auto& [kind, idx] : fixtureOrder) {
      if(kind == VobKind::Regular)
        addSound(*wsound, vobs[idx]);
      else
        addSound(*wsound, daytimeVobs[idx]);
      }

    std::srand(kParitySeed);
    bool curWorldSounds = true;
    Tempest::Vec3 curCam = camOrigin;

    auto doTick = [&]() {
      session->tick(16);
      StepRecord rec;
      rec.camPos              = curCam;
      rec.tickCount           = world->tickCount();
      rec.worldTime           = world->time();
      rec.worldSounds         = curWorldSounds;
      rec.liveEffectSize      = WorldSoundContract::effect(*wsound).size();
      rec.liveWorldEffVisited = WorldSoundContract::lastTickWorldEffVisited(*wsound);
      WorldSoundContract::snapshots(*wsound, rec.liveSnaps);
      if(curWorldSounds) {
        for(const auto& s : rec.liveSnaps) {
          const bool need = s.active || s.pending0 > 0 || s.pending1 > 0;
          CHECK(s.inActiveList == need);
          }
        }
      steps.push_back(std::move(rec));
      };

    auto doTrigger = [&](std::string_view target, size_t expectedVisited) {
      TriggerEvent evt(std::string(target), "PARITY_SRC", TriggerEvent::T_Trigger);
      const bool ok = wsound->execTriggerEvent(evt);
      CHECK(WorldSoundContract::lastExecTriggerVisited(*wsound) == expectedVisited);
      liveTriggerResults.push_back({steps.size(), {std::string(target), ok}});
      };

    // Steps 0..10: drain near pending (loadsLeft=2) and let one-shots fire and retire (>100 ms).
    for(int i = 0; i < 11; ++i)
      doTick();

    // Trigger retired one-shot, single gate, duplicate pair, empty target "", and unknown target.
    doTrigger("SND_ONESHOT", 1);
    doTrigger("SND_GATE", 1);
    doTrigger("SND_PAIR", 2);
    doTrigger("", 1);
    doTrigger("SND_UNKNOWN_MISS", 0);

    // Steps 11..18: let triggered cues fire and finish.
    for(int i = 0; i < 8; ++i)
      doTick();

    // Toggle SOUND.worldSounds true -> false -> true WITHOUT moving camera (<= 5 m).
    const size_t nearbyBeforeToggle = WorldSoundContract::nearbyWorldEff(*wsound).size();
    Settings::setI("SOUND", "worldSounds", 0);
    curWorldSounds = false;
    doTick();
    CHECK(!WorldSoundContract::worldSoundsEnabled(*wsound));
    // Critical parity invariant: nearbyWorldEff must remain intact when worldSounds is toggled off.
    CHECK(WorldSoundContract::nearbyWorldEff(*wsound).size() == nearbyBeforeToggle);
    doTick();
    CHECK(WorldSoundContract::lastTickWorldEffVisited(*wsound) == 0);

    // Trigger while worldSounds == false, tick once (reactivation drains), then re-enable without moving camera.
    doTrigger("SND_GATE", 1);
    doTick();
    CHECK(WorldSoundContract::lastTickWorldEffVisited(*wsound) == 1);

    Settings::setI("SOUND", "worldSounds", 1);
    curWorldSounds = true;
    // Move slightly (<= 5 m, within 500 cm margin) — must NOT lose nearbyWorldEff!
    curCam = camOrigin + Tempest::Vec3{50.f, 0.f, 0.f};
    configureHeadlessCamera(*session, curCam);
    for(int i = 0; i < 8; ++i)
      doTick();

    // Teleport > 5 m to posFar: lazy-load far VOBs under loadsLeft = 2 across ticks.
    curCam = posFar;
    configureHeadlessCamera(*session, curCam);
    for(int i = 0; i < 4; ++i)
      doTick();

    // Switch to nighttime (22:00) and retrigger daytime VOB near origin to exercise eff[1].
    curCam = camOrigin;
    configureHeadlessCamera(*session, curCam);
    world->setDayTime(22, 0);
    doTrigger("SND_DAYTIME_NEAR", 1);
    for(int i = 0; i < 9; ++i)
      doTick();

    // Verify once all one-shots retire, activeWorldEff holds only persistent entries (SND_LOOP_0 + SND_EMPTY_SFX + SND_OOR).
    CHECK(WorldSoundContract::activeWorldEff(*wsound).size() == 3);
    CHECK(WorldSoundContract::lastTickWorldEffVisited(*wsound) <= 3);

    Settings::setI("SOUND", "worldSounds", 1);
  }

  // Run exact BaselineWorldSoundOracle on the identical step & trigger script with same seed.
  {
    BaselineWorldSoundOracle oracle;
    for(const auto& [kind, idx] : fixtureOrder) {
      if(kind == VobKind::Regular)
        oracle.addSound(vobs[idx]);
      else
        oracle.addSound(daytimeVobs[idx]);
      }

    std::srand(kParitySeed);
    size_t trigCursor = 0;
    std::vector<WorldSoundContract::WorldEffDebugSnapshot> oracleSnaps;

    for(size_t s = 0; s < steps.size(); ++s) {
      while(trigCursor < liveTriggerResults.size() && liveTriggerResults[trigCursor].first == s) {
        TriggerEvent evt(liveTriggerResults[trigCursor].second.first, "PARITY_SRC", TriggerEvent::T_Trigger);
        const auto [ok, visited] = oracle.execTriggerEvent(evt);
        CHECK(ok == liveTriggerResults[trigCursor].second.second);
        CHECK(visited == oracle.worldEffCount());
        ++trigCursor;
        }

      const auto& rec = steps[s];
      oracle.tick(rec.camPos, rec.tickCount, rec.worldTime, rec.worldSounds);
      oracle.debugSnapshots(oracleSnaps);

      CHECK(oracle.effectCount() == rec.liveEffectSize);
      CHECK(oracleSnaps.size() == rec.liveSnaps.size());
      if(oracleSnaps.size() == rec.liveSnaps.size()) {
        for(size_t idx = 0; idx < oracleSnaps.size(); ++idx) {
          const auto& o = oracleSnaps[idx];
          const auto& l = rec.liveSnaps[idx];
          CHECK(o.active         == l.active);
          CHECK(o.restartTimeout == l.restartTimeout);
          CHECK(o.pending0       == l.pending0);
          CHECK(o.pending1       == l.pending1);
          CHECK(o.currentEmpty   == l.currentEmpty);
          }
        }
      }
    CHECK(trigCursor == liveTriggerResults.size());
  }
  }

// ============================================================================
// 4. Save/Load & Teardown Safety
// ============================================================================
void testSaveLoadAndTeardown(Gothic& gothic) {
  std::vector<uint8_t> saveBytes;
  const Tempest::Vec3  camOrigin{0.f, 200.f, 0.f};

  {
    auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
    CHECK(session->world() != nullptr);
    auto* world  = session->world();
    auto* wsound = world ? world->sound() : nullptr;
    CHECK(wsound != nullptr);
    if(world == nullptr || wsound == nullptr)
      return;

    configureHeadlessCamera(*session, camOrigin);
    session->tick(16);

    Sound freeLoop(*world, Sound::T_Regular, "TEST_LOOP_100MS.WAV", camOrigin, 2500.f, true);
    freeLoop.setLooping(true);
    freeLoop.play();

    addSound(*wsound, makeSound("SAVE_VOB", "TEST_100MS.WAV", camOrigin, 2500.f,
                                  asset::SoundMode::ONCE, true));
    session->tick(16);

    {
      Tempest::MemWriter writer(saveBytes);
      Serialize          fout(writer);
      Tempest::Pixmap    emptyThumb;
      session->save(fout, "WorldSound Contract Save", emptyThumb);
    }
    CHECK(!saveBytes.empty());
  }

  // After session destruction, Settings::onSettingsChanged must remain safe (no dangling WorldSound*).
  Settings::setI("SOUND", "worldSounds", 0);
  Settings::setI("SOUND", "worldSounds", 1);

  {
    Tempest::MemReader reader(saveBytes);
    Serialize          fin(reader);
    auto               reloaded = std::make_unique<GameSession>(fin, gothic.createStandaloneRules());
    CHECK(reloaded->world() != nullptr);
    CHECK(reloaded->player() != nullptr);
    auto* rw  = reloaded->world();
    auto* rws = rw ? rw->sound() : nullptr;
    CHECK(rws != nullptr);
    if(rw == nullptr || rws == nullptr)
      return;

    configureHeadlessCamera(*reloaded, camOrigin);
    reloaded->tick(16);

    CHECK(WorldSoundContract::freeSlot(*rws).empty());
    CHECK(WorldSoundContract::reactivatedHead(*rws) == WorldSoundContract::invalidIdx());

    Sound postLoad(*rw, Sound::T_Regular, "TEST_100MS.WAV", camOrigin, 2500.f, true);
    CHECK(!postLoad.isEmpty());
    postLoad.play();
    addSound(*rws, makeSound("RELOAD_VOB", "TEST_100MS.WAV", camOrigin, 2500.f,
                               asset::SoundMode::ONCE, false));

    reloaded->tick(16);
    CHECK(WorldSoundContract::freeSlot(*rws).size() == 1);
    TriggerEvent evt("RELOAD_VOB", "SAVE_TEST", TriggerEvent::T_Trigger);
    CHECK(rws->execTriggerEvent(evt));
    CHECK(WorldSoundContract::lastExecTriggerVisited(*rws) == 1);

    for(int i = 0; i < 8; ++i)
      reloaded->tick(16);
    CHECK(WorldSoundContract::freeSlot(*rws).empty());
    CHECK(WorldSoundContract::activeWorldEff(*rws).empty());
  }

  // Verify second session teardown also unbinds Settings::onSettingsChanged cleanly.
  Settings::setI("SOUND", "worldSounds", 0);
  Settings::setI("SOUND", "worldSounds", 1);
  }

// ============================================================================
// 5. Paired 4k-Scale Before/After Microbenchmarks (200 alternating A/B/B/A rounds)
// ============================================================================
void testPairedBenchmarks4k(Gothic& gothic) {
  using Clock = std::chrono::steady_clock;
  constexpr size_t kN            = 4000;
  constexpr size_t kSparseActive = 32;
  constexpr size_t kWarmupRounds = 10;
  constexpr size_t kBenchRounds  = 200;
  const Tempest::Vec3 camPosA{0.f, 200.f, 0.f};
  const Tempest::Vec3 camPosB{600.f, 200.f, 0.f}; // > 5 m (500 cm) shift, still within 2500 cm radius

  // --------------------------------------------------------------------------
  // Bench A: freeSlot idle after burst (N = 4,000 finished cues, K = 0 active)
  // --------------------------------------------------------------------------
  {
    auto beforeSession = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
    auto afterSession  = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
    auto* beforeWorld  = beforeSession->world();
    auto* afterWorld   = afterSession->world();
    auto* beforeHero   = beforeSession->player();
    auto* afterHero    = afterSession->player();
    CHECK(beforeWorld != nullptr && afterWorld != nullptr);
    CHECK(beforeHero != nullptr && afterHero != nullptr);
    if(beforeWorld == nullptr || afterWorld == nullptr || beforeHero == nullptr || afterHero == nullptr)
      return;

    auto* beforeWs = beforeWorld->sound();
    auto* afterWs  = afterWorld->sound();
    configureHeadlessCamera(*beforeSession, camPosA);
    configureHeadlessCamera(*afterSession, camPosA);
    // Advance tickCount past 100 ms (7 * 16 = 112 ms -> tickCount == 113) so simulationStartedAt=0 effects are finished.
    for(int i = 0; i < 7; ++i) {
      beforeSession->tick(16);
      afterSession->tick(16);
      }
    CHECK(beforeWorld->tickCount() >= 100);
    CHECK(afterWorld->tickCount() >= 100);

    // Populate N = 4,000 finished freeSlot cues in both baseline map and optimized freeSlot.
    std::unordered_map<std::string, WorldSoundContract::PEffect> baselineMap;
    baselineMap.reserve(kN);
    auto& afterMap = WorldSoundContract::freeSlot(*afterWs);
    afterMap.reserve(kN);

    bool allFinished = true;
    for(size_t i = 0; i < kN; ++i) {
      std::string key = "BURST_CUE_OVER_SSO_" + std::to_string(i);
      auto bEff = WorldSoundContract::makeFinishedSimEffect(*beforeWorld, 100);
      auto aEff = WorldSoundContract::makeFinishedSimEffect(*afterWorld, 100);
      allFinished = allFinished && bEff->isFinished() && aEff->isFinished();
      baselineMap.emplace(key, std::move(bEff));
      afterMap.emplace(std::move(key), std::move(aEff));
      }
    CHECK(allFinished);

    // One idle tick prunes all 4,000 finished entries from afterWs->freeSlot.
    afterWs->tick(*afterHero);
    CHECK(WorldSoundContract::lastTickFreeSlotVisited(*afterWs) == kN);
    CHECK(WorldSoundContract::freeSlot(*afterWs).empty());

    // Warmup.
    for(size_t r = 0; r < kWarmupRounds; ++r) {
      const size_t bv = WorldSoundContract::baselineTickWithFullFreeSlot(*beforeWs, *beforeHero, baselineMap);
      CHECK(bv == kN);
      afterWs->tick(*afterHero);
      CHECK(WorldSoundContract::lastTickFreeSlotVisited(*afterWs) == 0);
      }

    std::vector<double> beforeUs;
    std::vector<double> afterUs;
    beforeUs.reserve(kBenchRounds);
    afterUs.reserve(kBenchRounds);
    size_t lastBeforeVisited = 0;
    size_t lastAfterVisited  = 0;

    for(size_t r = 0; r < kBenchRounds; ++r) {
      auto runBefore = [&]() {
        const auto t0 = Clock::now();
        std::atomic_signal_fence(std::memory_order_acq_rel);
        const size_t bv = WorldSoundContract::baselineTickWithFullFreeSlot(*beforeWs, *beforeHero, baselineMap);
        std::atomic_signal_fence(std::memory_order_acq_rel);
        const auto t1 = Clock::now();
        lastBeforeVisited = bv;
        g_benchSink       = bv;
        CHECK(bv == kN);
        beforeUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
        };
      auto runAfter = [&]() {
        const auto t0 = Clock::now();
        std::atomic_signal_fence(std::memory_order_acq_rel);
        afterWs->tick(*afterHero);
        std::atomic_signal_fence(std::memory_order_acq_rel);
        const auto t1 = Clock::now();
        const size_t av = WorldSoundContract::lastTickFreeSlotVisited(*afterWs);
        lastAfterVisited = av;
        g_benchSink      = av;
        CHECK(av == 0);
        afterUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
        };

      if((r & 1u) == 0u) {
        runBefore();
        runAfter();
        } else {
        runAfter();
        runBefore();
        }
      }

    const TimingStats bStats = summarizeTimings(beforeUs);
    const TimingStats aStats = summarizeTimings(afterUs);
    CHECK(lastBeforeVisited == kN);
    CHECK(lastAfterVisited == 0);
    std::printf("BENCH freeslot_idle N=%zu K=0 rounds=%zu "
                "before_visited=%zu before_median_us=%.3f before_p95_us=%.3f before_total_ms=%.3f "
                "after_visited=%zu after_median_us=%.3f after_p95_us=%.3f after_total_ms=%.3f\n",
                kN, kBenchRounds,
                lastBeforeVisited, bStats.medianUs, bStats.p95Us, bStats.totalMs,
                lastAfterVisited,  aStats.medianUs, aStats.p95Us, aStats.totalMs);
  }

  // --------------------------------------------------------------------------
  // Bench B: worldEff sparse active + trigger reactivation (N = 4,000, K = 32)
  // --------------------------------------------------------------------------
  {
    auto beforeSession = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
    auto afterSession  = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
    auto* beforeWorld  = beforeSession->world();
    auto* afterWorld   = afterSession->world();
    auto* beforeHero   = beforeSession->player();
    auto* afterHero    = afterSession->player();
    CHECK(beforeWorld != nullptr && afterWorld != nullptr);
    CHECK(beforeHero != nullptr && afterHero != nullptr);
    if(beforeWorld == nullptr || afterWorld == nullptr || beforeHero == nullptr || afterHero == nullptr)
      return;

    auto* beforeWs = beforeWorld->sound();
    auto* afterWs  = afterWorld->sound();
    configureHeadlessCamera(*beforeSession, camPosA);
    configureHeadlessCamera(*afterSession, camPosA);
    beforeSession->tick(16);
    afterSession->tick(16);

    BaselineWorldSoundOracle oracle;
    auto addBenchVob = [&](const SoundPlacement& vob, bool addBefore) {
      oracle.addSound(vob);
      addSound(*afterWs, vob);
      if(addBefore)
        addSound(*beforeWs, vob);
      };
    for(size_t i = 0; i < kN; ++i) {
      if(i < kSparseActive) {
        addBenchVob(makeSound("BENCH_ACT_" + std::to_string(i), "TEST_LOOP_100MS.WAV",
                                 camPosA, 2500.f, asset::SoundMode::LOOP, true), true);
        } else if(i == kSparseActive) {
        addBenchVob(makeSound("SND_BENCH_REACTIVATE", "TEST_0MS.WAV",
                                 camPosA, 2500.f, asset::SoundMode::ONCE, true), false);
        } else if(i < 2000) {
        addBenchVob(makeSound("BENCH_ONESHOT_" + std::to_string(i), "TEST_0MS.WAV",
                                 camPosA, 2500.f, asset::SoundMode::ONCE, true), false);
        } else {
        addBenchVob(makeSound("BENCH_IDLE_" + std::to_string(i), "TEST_0MS.WAV",
                                 camPosA, 2500.f, asset::SoundMode::ONCE, false), false);
        }
      }

    // Warm the 32 active loops on beforeWs so beforeWs->effect matches afterWs->effect (size 32).
    for(size_t step = 0; step < 20; ++step)
      beforeWs->tick(*beforeHero);
    CHECK(WorldSoundContract::effect(*beforeWs).size() == kSparseActive);

    // Drain all lazy pending[0] slots (loadsLeft = 2/tick -> ~2000 ticks) until only K=32 active remain.
    for(size_t step = 0; step < 2100 && !WorldSoundContract::activeWorldEff(*afterWs).empty(); ++step) {
      oracle.tick(camPosA, afterWorld->tickCount(), afterWorld->time(), true);
      afterWs->tick(*afterHero);
      if(WorldSoundContract::activeWorldEff(*afterWs).size() == kSparseActive &&
         oracle.effectCount() == kSparseActive &&
         WorldSoundContract::effect(*afterWs).size() == kSparseActive)
        break;
      }

    // Verify both before and after have settled to K = 32 active loops + 3,968 retired/untriggered VOBs.
    CHECK(oracle.worldEffCount() == kN);
    CHECK(oracle.effectCount() == kSparseActive);
    CHECK(WorldSoundContract::activeWorldEff(*afterWs).size() == kSparseActive);
    CHECK(WorldSoundContract::effect(*afterWs).size() == kSparseActive);

    const TriggerEvent trigEvt("SND_BENCH_REACTIVATE", "BENCH_SRC", TriggerEvent::T_Trigger);

    // Warmup.
    for(size_t r = 0; r < kWarmupRounds; ++r) {
      const Tempest::Vec3& cam = ((r & 1u) == 0u) ? camPosB : camPosA;
      configureHeadlessCamera(*beforeSession, cam);
      configureHeadlessCamera(*afterSession, cam);

      const size_t bvMove = oracle.benchTickWithHost(*beforeWs, *beforeHero, beforeWorld->tickCount(), beforeWorld->time());
      afterWs->tick(*afterHero);
      const size_t avMove = WorldSoundContract::lastTickWorldEffVisited(*afterWs);
      CHECK(bvMove >= kN);
      CHECK(avMove <= 64);

      const auto [bOk, bTrigVis] = oracle.execTriggerEvent(trigEvt);
      const size_t bvTrig        = oracle.benchTickWithHost(*beforeWs, *beforeHero, beforeWorld->tickCount(), beforeWorld->time());
      const bool   aOk           = afterWs->execTriggerEvent(trigEvt);
      const size_t aTrigVis      = WorldSoundContract::lastExecTriggerVisited(*afterWs);
      afterWs->tick(*afterHero);
      const size_t avTrig        = WorldSoundContract::lastTickWorldEffVisited(*afterWs);
      CHECK(bOk && aOk);
      CHECK(bTrigVis == kN && aTrigVis == 1);
      CHECK(bvTrig >= kN);
      CHECK(avTrig <= 4u * (kSparseActive + 1u));
      }

    std::vector<double> beforeUs;
    std::vector<double> afterUs;
    beforeUs.reserve(kBenchRounds);
    afterUs.reserve(kBenchRounds);

    size_t lastBeforeMoveVis = 0;
    size_t lastAfterMoveVis  = 0;
    size_t lastBeforeTrigVis = 0;
    size_t lastAfterTrigVis  = 0;
    size_t lastBeforeExecVis = 0;
    size_t lastAfterExecVis  = 0;

    for(size_t r = 0; r < kBenchRounds; ++r) {
      const Tempest::Vec3& cam = ((r & 1u) == 0u) ? camPosB : camPosA;

      auto runBefore = [&]() {
        configureHeadlessCamera(*beforeSession, cam);
        const auto t0 = Clock::now();
        std::atomic_signal_fence(std::memory_order_acq_rel);
        const size_t bvMove        = oracle.benchTickWithHost(*beforeWs, *beforeHero, beforeWorld->tickCount(), beforeWorld->time());
        const auto [ok, bExecVis]  = oracle.execTriggerEvent(trigEvt);
        const size_t bvTrig        = oracle.benchTickWithHost(*beforeWs, *beforeHero, beforeWorld->tickCount(), beforeWorld->time());
        std::atomic_signal_fence(std::memory_order_acq_rel);
        const auto t1 = Clock::now();

        lastBeforeMoveVis = bvMove;
        lastBeforeExecVis = bExecVis;
        lastBeforeTrigVis = bvTrig;
        g_benchSink       = bvMove + bExecVis + bvTrig;
        CHECK(ok);
        CHECK(bvMove >= kN);
        CHECK(bExecVis == kN);
        CHECK(bvTrig >= kN);
        beforeUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
        };

      auto runAfter = [&]() {
        configureHeadlessCamera(*afterSession, cam);
        const auto t0 = Clock::now();
        std::atomic_signal_fence(std::memory_order_acq_rel);
        afterWs->tick(*afterHero);
        const size_t avMove   = WorldSoundContract::lastTickWorldEffVisited(*afterWs);
        const bool   ok       = afterWs->execTriggerEvent(trigEvt);
        const size_t aExecVis = WorldSoundContract::lastExecTriggerVisited(*afterWs);
        afterWs->tick(*afterHero);
        const size_t avTrig   = WorldSoundContract::lastTickWorldEffVisited(*afterWs);
        std::atomic_signal_fence(std::memory_order_acq_rel);
        const auto t1 = Clock::now();

        lastAfterMoveVis = avMove;
        lastAfterExecVis = aExecVis;
        lastAfterTrigVis = avTrig;
        g_benchSink      = avMove + aExecVis + avTrig;
        CHECK(ok);
        CHECK(avMove <= 64);
        CHECK(aExecVis == 1);
        CHECK(avTrig <= 4u * (kSparseActive + 1u));
        afterUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
        };

      if((r & 1u) == 0u) {
        runBefore();
        runAfter();
        } else {
        runAfter();
        runBefore();
        }
      }

    const TimingStats bStats = summarizeTimings(beforeUs);
    const TimingStats aStats = summarizeTimings(afterUs);
    CHECK(lastBeforeMoveVis >= kN);
    CHECK(lastAfterMoveVis <= 64);
    CHECK(lastBeforeExecVis == kN);
    CHECK(lastAfterExecVis == 1);
    CHECK(lastAfterTrigVis <= 4u * (kSparseActive + 1u));

    std::printf("BENCH worldeff_sparse N=%zu K=%zu rounds=%zu "
                "before_visited=%zu before_exec_visited=%zu before_trig_visited=%zu "
                "before_median_us=%.3f before_p95_us=%.3f before_total_ms=%.3f "
                "after_visited=%zu after_exec_visited=%zu after_trig_visited=%zu "
                "after_median_us=%.3f after_p95_us=%.3f after_total_ms=%.3f\n",
                kN, kSparseActive, kBenchRounds,
                lastBeforeMoveVis, lastBeforeExecVis, lastBeforeTrigVis,
                bStats.medianUs, bStats.p95Us, bStats.totalMs,
                lastAfterMoveVis,  lastAfterExecVis,  lastAfterTrigVis,
                aStats.medianUs, aStats.p95Us, aStats.totalMs);
  }
  }

// ============================================================================
// 6. Large Duplicate-Name Batch Reactivation Contract (sort + inplace_merge)
// ============================================================================
void testLargeDuplicateNameBatchReactivation(Gothic& gothic) {
  using Clock = std::chrono::steady_clock;
  constexpr size_t kDupCount        = 60000;
  constexpr size_t kPreActiveStride = 1000;
  const Tempest::Vec3 camOrigin{0.f, 200.f, 0.f};
  const Tempest::Vec3 posOutOfRange{25000.f, 200.f, 0.f};

  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  CHECK(session->world() != nullptr);
  CHECK(session->player() != nullptr);
  auto* world = session->world();
  auto* hero  = session->player();
  if(world == nullptr || hero == nullptr)
    return;

  auto* wsound = world->sound();
  CHECK(wsound != nullptr);
  if(wsound == nullptr)
    return;

  Settings::setI("SOUND", "worldSounds", 1);
  configureHeadlessCamera(*session, camOrigin);
  session->tick(16);

  // Index 0: inactive single VOB to exercise the 1-item lower_bound+insert fast path after the batch.
  addSound(*wsound, makeSound("DUP_BATCH_SINGLE_FRONT", "", posOutOfRange, 2500.f,
                                asset::SoundMode::ONCE, false));

  // Interleave pre-active VOBs across the full index range with 60,000 inactive duplicate-name VOBs.
  size_t preActiveCount = 0;
  for(size_t d = 0; d <= kDupCount; ++d) {
    if((d % kPreActiveStride) == 0) {
      addSound(*wsound, makeSound("INTERLEAVED_ACT_" + std::to_string(d), "", posOutOfRange, 2500.f,
                                    asset::SoundMode::LOOP, true));
      ++preActiveCount;
      }
    if(d < kDupCount) {
      addSound(*wsound, makeSound("DUP_BATCH_TARGET", "", posOutOfRange, 2500.f,
                                    asset::SoundMode::ONCE, false));
      }
    }

  const size_t totalVobs = 1u + preActiveCount + kDupCount;
  std::vector<WorldSoundContract::WorldEffDebugSnapshot> snaps;
  WorldSoundContract::snapshots(*wsound, snaps);
  CHECK(snaps.size() == totalVobs);
  CHECK(WorldSoundContract::activeWorldEff(*wsound).size() == preActiveCount);
  CHECK(WorldSoundContract::reactivatedHead(*wsound) == WorldSoundContract::invalidIdx());

  // Tick once so worldEffDirty clears and nextSoundUpdate is far ahead.
  wsound->tick(*hero);
  CHECK(WorldSoundContract::activeWorldEff(*wsound).size() == preActiveCount);
  CHECK(world->tickCount() < WorldSoundContract::nextSoundUpdate(*wsound));

  // Trigger all 60,000 duplicate-name VOBs (LIFO intrusive list ends up in descending order).
  const TriggerEvent batchEvt("DUP_BATCH_TARGET", "DUP_SRC", TriggerEvent::T_Trigger);
  CHECK(wsound->execTriggerEvent(batchEvt));
  CHECK(WorldSoundContract::lastExecTriggerVisited(*wsound) == kDupCount);
  CHECK(WorldSoundContract::reactivatedHead(*wsound) != WorldSoundContract::invalidIdx());

  // Re-triggering before tick() must be idempotent (no duplicate intrusive list nodes).
  CHECK(wsound->execTriggerEvent(batchEvt));
  CHECK(WorldSoundContract::lastExecTriggerVisited(*wsound) == kDupCount);
  WorldSoundContract::snapshots(*wsound, snaps);
  size_t queuedLen = 0;
  for(size_t cur = WorldSoundContract::reactivatedHead(*wsound);
      cur != WorldSoundContract::invalidIdx() && queuedLen <= snaps.size();
      cur = snaps[cur].nextReactivated) {
    CHECK(cur < snaps.size());
    if(cur >= snaps.size())
      break;
    ++queuedLen;
    }
  CHECK(queuedLen == kDupCount);

  // Drain + sort + inplace_merge must complete in sub-quadratic time and produce strictly sorted unique indices.
  const auto t0 = Clock::now();
  wsound->tick(*hero);
  const auto t1 = Clock::now();
  const double batchTickMs = std::chrono::duration<double, std::milli>(t1 - t0).count();

  CHECK(WorldSoundContract::reactivatedHead(*wsound) == WorldSoundContract::invalidIdx());
  WorldSoundContract::snapshots(*wsound, snaps);
  bool anyQueued = false;
  for(const auto& s : snaps) {
    if(s.queuedReactivate || s.nextReactivated != WorldSoundContract::invalidIdx()) {
      anyQueued = true;
      break;
      }
    }
  CHECK(!anyQueued);

  const auto& active = WorldSoundContract::activeWorldEff(*wsound);
  CHECK(active.size() == preActiveCount + kDupCount);
  CHECK(std::is_sorted(active.begin(), active.end()));
  bool exactDenseRange = (active.size() == totalVobs - 1u);
  if(exactDenseRange) {
    for(size_t k = 0; k < active.size(); ++k) {
      if(active[k] != k + 1u) {
        exactDenseRange = false;
        break;
        }
      }
    }
  CHECK(exactDenseRange);

  bool inActiveFlagsOk = !snaps.empty() && !snaps[0].inActiveList;
  for(size_t idx = 1; idx < snaps.size() && inActiveFlagsOk; ++idx) {
    if(!snaps[idx].inActiveList)
      inActiveFlagsOk = false;
    }
  CHECK(inActiveFlagsOk);
  CHECK(WorldSoundContract::lastTickWorldEffVisited(*wsound) == kDupCount + active.size());
  CHECK(batchTickMs < 5000.0);

  // Subsequent 0-item tick must visit 0 worldEff entries with 0 heap allocations.
  {
    uint64_t allocCnt = 0, allocBytes = 0;
    {
      ScopedAllocCounter ac(allocCnt, allocBytes);
      wsound->tick(*hero);
    }
    CHECK(allocCnt == 0 && allocBytes == 0);
    CHECK(WorldSoundContract::lastTickWorldEffVisited(*wsound) == 0);
  }

  // Subsequent 1-item reactivation (inserting index 0 at the front) uses the 0-alloc 1-item fast path.
  CHECK(active.capacity() > active.size());
  const TriggerEvent singleEvt("DUP_BATCH_SINGLE_FRONT", "DUP_SRC", TriggerEvent::T_Trigger);
  CHECK(wsound->execTriggerEvent(singleEvt));
  CHECK(WorldSoundContract::lastExecTriggerVisited(*wsound) == 1);
  CHECK(WorldSoundContract::reactivatedHead(*wsound) == 0u);
  {
    uint64_t allocCnt = 0, allocBytes = 0;
    {
      ScopedAllocCounter ac(allocCnt, allocBytes);
      wsound->tick(*hero);
    }
    CHECK(allocCnt == 0 && allocBytes == 0);
  }

  CHECK(WorldSoundContract::reactivatedHead(*wsound) == WorldSoundContract::invalidIdx());
  WorldSoundContract::snapshots(*wsound, snaps);
  anyQueued = false;
  for(const auto& s : snaps) {
    if(s.queuedReactivate || s.nextReactivated != WorldSoundContract::invalidIdx()) {
      anyQueued = true;
      break;
      }
    }
  CHECK(!anyQueued);
  CHECK(active.size() == totalVobs);
  CHECK(std::is_sorted(active.begin(), active.end()));
  bool fullExactRange = (active.size() == totalVobs);
  if(fullExactRange) {
    for(size_t k = 0; k < active.size(); ++k) {
      if(active[k] != k) {
        fullExactRange = false;
        break;
        }
      }
    }
  CHECK(fullExactRange);
  CHECK(!snaps.empty() && snaps[0].inActiveList);

  std::printf("CONTRACT duplicate_batch N=%zu pre_active=%zu tick_ms=%.3f\n",
              kDupCount, preActiveCount, batchTickMs);
  }

// A corridor of parallel walls across X, one every metre from x=0.
asset::WorldMesh wallRow(int walls) {
  asset::WorldMesh mesh;
  mesh.materials.resize(1);
  mesh.materials[0].group = asset::MaterialGroup::STONE;
  for(int i = 0; i < walls; ++i) {
    const float    x = float(i) * 100.f;
    const uint32_t v = uint32_t(mesh.vertices.size());
    mesh.vertices.insert(mesh.vertices.end(), {{x, -500, -500}, {x, -500, 500}, {x, 500, 500}, {x, 500, -500}});
    mesh.polygons.vertex_indices.insert(mesh.polygons.vertex_indices.end(), {v, v + 2, v + 1, v, v + 3, v + 2});
    mesh.polygons.material_indices.insert(mesh.polygons.material_indices.end(), {0, 0});
    }
  return mesh;
  }

// The formula before the fraction query: every hit with its normal and material.
float fullQueryOcclusion(const CollisionWorld& world, const Tempest::Vec3& from, const Tempest::Vec3& to) {
  constexpr uint32_t mask = (1u << DynamicWorld::C_Landscape) | (1u << DynamicWorld::C_Object) |
                            (1u << DynamicWorld::C_MovableQuery) | (1u << DynamicWorld::C_SmallVobQuery) |
                            (1u << DynamicWorld::C_Water);
  std::vector<CollisionWorld::QueryResult> hits;
  world.rayCast(from, to, mask, true, &hits);
  if(hits.size() < 2)
    return 0;
  if(hits.size() >= 16)
    return 1;
  std::sort(hits.begin(), hits.end(), [](const auto& a, const auto& b) { return a.fraction < b.fraction; });
  const float tlen = CollisionWorld::toMeters((from - to).length());
  float       tr   = 1.f;
  for(size_t i = 1; i < hits.size(); i += 2)
    tr *= std::exp(-(hits[i].fraction - hits[i - 1].fraction) * tlen / 3.5f);
  return std::clamp(1.f - tr, 0.f, 1.f);
  }

void testSoundOcclusion() {
  using Tempest::Vec3;
  DynamicWorld scene(nullptr, wallRow(20));
  auto&        world  = scene.collision();
  const auto   raysOf = [&](const auto& ask) {
    world.tick(17);
    ask();
    world.tick(17);
    return world.rayCount();
    };
  const auto at = [](const Vec3& p) {
    auto m = Tempest::Matrix4x4::mkIdentity();
    m.translate(p);
    return m;
    };
  const JPH::ShapeRefC box = new JPH::BoxShape({.2f, .2f, .2f});

  // 1. Same numbers as the full query, from no wall to more than the limit, both ways and slanted.
  size_t open = 0, muffled = 0, silent = 0;
  for(int walls = 0; walls <= 20; ++walls)
    for(float slant : {0.f, 37.f, 400.f}) {
      const Vec3  a{-50.f, 10.f, 20.f}, b{-50.f + float(walls) * 100.f, 10.f + slant, 20.f - slant};
      const float value = scene.soundOclusion(a, b);
      CHECK(value == fullQueryOcclusion(world, a, b));
      CHECK(scene.soundOclusion(b, a) == fullQueryOcclusion(world, b, a));
      CHECK(walls >= 2 || value == 0.f);
      CHECK(walls < 16 || value == 1.f);
      (value == 0.f ? open : value == 1.f ? silent : muffled)++;
      }
  CHECK(open > 0 && muffled > 0 && silent > 0);
  CHECK(scene.soundOclusion({-50, 0, 0}, {-50, 0, 0}) == 0.f);

  // 2. No allocation, cached or not.
  const Vec3                   ear{-50.f, 10.f, 20.f}, source{350.f, 10.f, 20.f};
  DynamicWorld::OcclusionCache cache;
  uint64_t                     allocs = 0, bytes = 0;
  {
    ScopedAllocCounter guard(allocs, bytes);
    scene.soundOclusion(ear, source);
    scene.soundOclusion(ear, source, cache);
    scene.soundOclusion(ear, source, cache);
  }
  CHECK(allocs == 0);

  // 3. One ray while both ends rest. Slow drift is measured from the last ray, not from the last question.
  const auto ask = [&](const Vec3& a, const Vec3& b) {
    float      value = -1.f;
    const auto rays  = raysOf([&] { value = scene.soundOclusion(a, b, cache); });
    CHECK(std::abs(value - fullQueryOcclusion(world, a, b)) < .01f);
    CHECK(rays == 0 || value == fullQueryOcclusion(world, a, b));
    return rays;
    };
  cache = {};
  CHECK(ask(ear, source) == 1);
  CHECK(ask(ear, source) == 0);
  CHECK(ask(ear + Vec3(.6f, 0, 0), source) == 0);
  CHECK(ask(ear + Vec3(1.2f, 0, 0), source) == 1);
  CHECK(ask(ear + Vec3(1.2f, 0, 0), source + Vec3(0, .6f, 0)) == 0);
  CHECK(ask(ear + Vec3(1.2f, 0, 0), source + Vec3(0, 1.2f, 0)) == 1);
  CHECK(ask(ear, source) == 1);

  // 4. Anything that stops sound and appears, moves, turns or goes away is noticed.
  const Vec3 between{150.f, 10.f, 20.f}, aside{150.f, 10.f, 320.f};
  for(int category : {int(DynamicWorld::C_Object), int(DynamicWorld::C_MovableQuery),
                      int(DynamicWorld::C_SmallVobQuery), int(DynamicWorld::C_Water)}) {
    const float before = scene.soundOclusion(ear, source);
    auto        body   = world.addCollisionBody(box, at(aside), 0, category, true);
    CHECK(ask(ear, source) == 1);
    CHECK(ask(ear, source) == 0);
    body->setObjMatrix(at(between));
    CHECK(ask(ear, source) == 1);
    CHECK(scene.soundOclusion(ear, source, cache) != before);
    body->setObjMatrix(at(aside));
    CHECK(ask(ear, source) == 1);
    CHECK(scene.soundOclusion(ear, source, cache) == before);
    body->setObjMatrix(at(between));
    CHECK(ask(ear, source) == 1);
    body->setShape(new JPH::BoxShape({.1f, .1f, .1f}));
    CHECK(ask(ear, source) == 1);
    body->setScale({2.f, 2.f, 2.f});
    CHECK(ask(ear, source) == 1);
    body->setPosition(aside);
    CHECK(ask(ear, source) == 1);
    body->setPosition(between);
    CHECK(ask(ear, source) == 1);
    body.reset();
    CHECK(ask(ear, source) == 1);
    CHECK(ask(ear, source) == 0);
    }

  // 5. A door that moves elsewhere does not cost this sound a ray, nor does an item.
  auto door = world.addCollisionBody(box, at({150.f, 10.f, 420.f}), 0, DynamicWorld::C_Object, true);
  auto item = world.addCollisionBody(box, at(between), 0, DynamicWorld::C_Item, true);
  CHECK(ask(ear, source) == 1);
  for(int i = 0; i < 5; ++i) {
    door->setObjMatrix(at({150.f, 10.f + float(i) * 7.f, 420.f}));
    CHECK(ask(ear, source) == 0);
    }

  // 6. A door across the way costs a ray per move, and none once it rests, wherever it stops.
  for(const Vec3& to : {between, Vec3{150.f, 10.f, 60.f}, aside, Vec3{250.f, 10.f, 20.f}}) {
    door->setObjMatrix(at(to));
    CHECK(ask(ear, source) == 1);
    CHECK(ask(ear, source) == 0);
    }
  std::puts("CONTRACT sound_occlusion parity=exact allocs=0 rest_rays=0");
  }

// The world's own sounds use the cache: a resting ear and source cast no ray.
void testRestingSoundCastsNoRay(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* world  = session->world();
  CHECK(world != nullptr);
  if(world == nullptr)
    return;
  configureHeadlessCamera(*session, {0.f, 200.f, 0.f});
  session->tick(16);
  auto&                       sounds = *world->sound();
  WorldSoundContract::Effect  slot;
  slot.maxDist = 2500.f;
  slot.loop    = true;
  slot.active  = true;
  slot.pos     = WorldSoundContract::plPos(sounds) + Tempest::Vec3{300.f, 0.f, 0.f};
  slot.simulationWorld    = world;
  slot.simulationDuration = 1000000;
  slot.play();
  auto&      physics = world->physic()->collision();
  const auto rays    = [&] {
    physics.tick(17);
    WorldSoundContract::tickSlot(sounds, slot);
    physics.tick(17);
    return physics.rayCount();
    };
  CHECK(rays() == 1);
  CHECK(rays() == 0);
  slot.pos.x += 50.f;
  CHECK(rays() == 1);
  CHECK(rays() == 0);
  }

// ============================================================================
// 7. #2952 WorldSound::Components flat spatial hash, 0-alloc & paired bench
// ============================================================================
struct BaselineSoundComponents final {
  using Stream   = WorldEntities::ComponentStream;
  using Id       = WorldEntities::EntityId;
  using Location = Stream::SoundLocation;
  using Cell     = std::pair<int32_t, int32_t>;
  struct Request {
    Stream::Ticket ticket  = 0;
    bool           audible = false;
    };

  static constexpr float Warmup   = 2000.f;
  static constexpr float Playback = 800.f;

  static Tempest::Vec3 point(const Location& src) {
    return {src.position.x, src.position.y, src.position.z};
    }

  static int64_t scale(const Location& source) {
    int64_t width = ChunkId::Size;
    while(double(width) < source.radius + Warmup && width < (int64_t(1) << 46))
      width *= 2;
    return width;
    }

  static Cell cell(const Tempest::Vec3& pos, int64_t width) {
    if(!std::isfinite(pos.x) || !std::isfinite(pos.z))
      return {0, 0};
    return {int32_t(std::floor(pos.x / double(width))), int32_t(std::floor(pos.z / double(width)))};
    }

  WorldEntities::Simulation&                         game;
  std::map<Id, Location>                             locations;
  std::map<int64_t, std::map<Cell, std::set<Id>>>    grid;
  std::vector<Location>                              changes;
  std::map<Id, Request>                              tickets;
  std::map<Id, bool>                                 inRange;
  std::vector<Id>                                    order;
  std::set<Id>                                       liveVoices;

  explicit BaselineSoundComponents(WorldEntities::Simulation& sim) : game(sim) {}

  Stream::Owner owner() {
    return {
      [](const Stream::Resource&, const WorldEntities::Instance&) {},
      [this](const Stream::Resource& r, WorldEntities::Simulation*) { liveVoices.erase(r.entity); }
      };
    }

  void updateIndex(Stream& stream) {
    if(stream.soundChanges(changes)) {
      grid.clear();
      locations.clear();
      tickets.clear();
      }
    for(const auto& src : changes) {
      if(auto it = tickets.find(src.id); it != tickets.end() && stream.status(it->second.ticket) == Stream::Status::Missing)
        tickets.erase(it);
      if(auto it = locations.find(src.id); it != locations.end()) {
        const auto width = scale(it->second);
        auto&      cells = grid.at(width);
        auto       b     = cells.find(cell(point(it->second), width));
        b->second.erase(src.id);
        if(b->second.empty())
          cells.erase(b);
        if(cells.empty())
          grid.erase(width);
        locations.erase(it);
        }
      if(src.radius < 0)
        continue;
      locations.emplace(src.id, src);
      const auto width = scale(src);
      grid[width][cell(point(src), width)].insert(src.id);
      }
    }

#if defined(__GNUC__) || defined(__clang__)
  [[gnu::noinline]]
#endif
  void request(Stream& stream, const Tempest::Vec3& listener, bool enabled) {
    updateIndex(stream);
    inRange.clear();
    if(enabled && std::isfinite(listener.x) && std::isfinite(listener.y) && std::isfinite(listener.z)) {
      for(const auto& [width, cells] : grid) {
        const auto [x, z] = cell(listener, width);
        for(int dx = -1; dx <= 1; ++dx) {
          for(int dz = -1; dz <= 1; ++dz) {
            auto it = cells.find({x + dx, z + dz});
            if(it == cells.end())
              continue;
            for(auto id : it->second) {
              const auto* inst = game.find(id);
              if(inst == nullptr || (!inst->sound.value() && !liveVoices.contains(id)))
                continue;
              const auto& loc     = locations.at(id);
              const auto  dist    = (point(loc) - listener).quadLength();
              const auto  warm    = loc.radius + Warmup;
              const auto  audible = loc.radius + Playback;
              if(dist < warm * warm)
                inRange[id] = dist < audible * audible;
              }
            }
          }
        }
      }
    std::erase_if(tickets, [&](const auto& entry) {
      if(inRange.contains(entry.first))
        return false;
      stream.cancel(entry.second.ticket);
      return true;
      });
    order.clear();
    for(const auto& [id, audible] : inRange)
      order.push_back(id);
    std::stable_sort(order.begin(), order.end(), [&](Id a, Id b) {
      if(inRange.at(a) != inRange.at(b))
        return inRange.at(a);
      return locations.at(a).order < locations.at(b).order;
      });
    for(auto id : order) {
      auto existing = tickets.find(id);
      if(existing != tickets.end() && existing->second.audible == inRange.at(id))
        continue;
      const auto ticket = stream.request(id, WorldEntities::Kind::Sound,
                                         {Stream::Reason::Listener, 0, inRange.at(id) ? 1 : 0});
      if(ticket)
        tickets[id] = {ticket, inRange.at(id)};
      }
    }
  };

void writeSyntheticSoundScene(const fs::path& dir, const std::string& worldName,
                              std::vector<WorldEntities::Placement> rows) {
  auto mesh = buildMeadowMesh();
  mesh.name = worldName + ".ZEN";
  const auto manifest = writeWorldChunks(mesh, {worldName, 1, 7}, dir);
  WorldEntities::Catalogue::write(dir / "entities", manifest, std::move(rows));
  }

WorldEntities::Placement makeSoundPlacement(const std::string& worldName, const std::string& idName,
                                            float x, float y, float z, float radius,
                                            uint32_t orderVal, bool enabled) {
  WorldEntities::Placement row;
  row.key            = WorldEntities::Key::placed(worldName, "fixture", idName);
  row.world.position = {x, y, z};
  row.bounds         = {{x - 10.f, y - 10.f, z - 10.f}, {x + 10.f, y + 10.f, z + 10.f}};
  row.soundOrder     = orderVal;
  WorldEntities::Sound snd;
  snd.name    = "SND_" + idName;
  snd.clip    = "TEST_LOOP_100MS.WAV";
  snd.radius  = radius;
  snd.enabled = enabled;
  snd.mode    = 1;
  row.components.emplace_back(std::move(snd));
  return row;
  }

void testWorldSoundComponentsContractAndBench(const fs::path& tmpRoot) {
  using namespace WorldEntities;
  using Stream = ComponentStream;
  using Clock  = std::chrono::steady_clock;

  const fs::path compRoot = tmpRoot / "sound_components_2952";
  std::error_code ec;
  fs::remove_all(compRoot, ec);
  fs::create_directories(compRoot, ec);

  const Stream::Limits limits{16384, 64 * 1024 * 1024, 1024 * 1024};
  const Stream::Frame  frame{1024 * 1024, 1024 * 1024, Stream::Clock::time_point::max()};

  // --------------------------------------------------------------------------
  // 7A. Exact parity against pre-optimization RB-tree BaselineSoundComponents:
  //     scale bands, cell seams, warmup/audible thresholds, equal-order ties,
  //     live-voice retention, disabled master switch, moves (same/cross cell),
  //     Status::Missing ticket invalidation, remove, create, NaN/Inf listener,
  //     and full world switch reset.
  // --------------------------------------------------------------------------
  {
    const fs::path dirA = compRoot / "parity_A";
    const fs::path dirB = compRoot / "parity_B";

    std::vector<Placement> rowsA;
    // Exact cell boundaries & multi-band radii (0, 4000 -> band 0; 5000 -> band 1; 12000 -> band 2; 30000 -> band 3; 80000 -> band 4)
    const float bandRadii[] = {0.f, 500.f, 4000.f, 5000.f, 12000.f, 30000.f, 80000.f};
    for(size_t i = 0; i < 14; ++i) {
      const float r = bandRadii[i % 7];
      // Deliberate equal-order ties on pairs (order = uint32_t(i / 2))
      rowsA.push_back(makeSoundPlacement("SOUND_A", "band_" + std::to_string(i),
                                         (i % 2 == 0) ? 6400.f : -6400.f, 0.f,
                                         float(int(i) - 7) * 600.f, r, uint32_t(i / 2), true));
      }
    // Exact warmup / playback boundary probes around origin (radius = 1000 -> audible < 1800, warm < 3000).
    rowsA.push_back(makeSoundPlacement("SOUND_A", "aud_in",   1799.f, 0.f, 0.f, 1000.f, 50u, true));
    rowsA.push_back(makeSoundPlacement("SOUND_A", "aud_out",  1801.f, 0.f, 0.f, 1000.f, 50u, true));
    rowsA.push_back(makeSoundPlacement("SOUND_A", "warm_in",  2999.f, 0.f, 0.f, 1000.f, 50u, true));
    rowsA.push_back(makeSoundPlacement("SOUND_A", "warm_out", 3001.f, 0.f, 0.f, 1000.f, 50u, true));
    // Disabled sound for active-voice retention test.
    rowsA.push_back(makeSoundPlacement("SOUND_A", "disabled_voice", 200.f, 0.f, 0.f, 1000.f, 10u, false));
    // Movable & removable targets.
    rowsA.push_back(makeSoundPlacement("SOUND_A", "mover_target",   100.f, 0.f, 100.f, 1200.f, 5u, true));
    rowsA.push_back(makeSoundPlacement("SOUND_A", "remove_target", -100.f, 0.f, 100.f, 1200.f, 5u, true));
    // Dense cluster of 240 sources with tied soundOrder values across multiple cells.
    uint32_t seed = 0x2952A1B2u;
    auto nextRand = [&]() -> float {
      seed = seed * 1664525u + 1013904223u;
      return float(seed & 0xFFFFu) / 65535.f;
      };
    for(size_t i = 0; i < 240; ++i) {
      const float x = -18000.f + nextRand() * 36000.f;
      const float z = -18000.f + nextRand() * 36000.f;
      const float r = bandRadii[i % 5];
      rowsA.push_back(makeSoundPlacement("SOUND_A", "dense_" + std::to_string(i),
                                         x, 0.f, z, r, uint32_t(i % 16), (i % 7) != 0));
      }
    writeSyntheticSoundScene(dirA, "SOUND_A", std::move(rowsA));

    std::vector<Placement> rowsB;
    for(size_t i = 0; i < 12; ++i) {
      rowsB.push_back(makeSoundPlacement("SOUND_B", "b_" + std::to_string(i),
                                         float(i) * 400.f, 0.f, 0.f, 1500.f, uint32_t(i % 3), true));
      }
    writeSyntheticSoundScene(dirB, "SOUND_B", std::move(rowsB));

    const std::array<Scene, 2> scenes = {
      Scene{dirA, {}, {}},
      Scene{dirB, {}, {}},
      };

    auto gameOpt  = Simulation::newGame("sound_parity", scenes, "SOUND_A");
    auto gameBase = Simulation::newGame("sound_parity", scenes, "SOUND_A");

    auto compOpt = WorldSoundContract::makeHeadlessComponents(gameOpt);
    BaselineSoundComponents compBase(gameBase);

    Stream streamOpt(gameOpt, limits, compOpt->owner());
    Stream streamBase(gameBase, limits, compBase.owner());

    std::vector<WorldSoundContract::CompOrderedEntry>   actualOrder;
    std::vector<WorldSoundContract::CompTicketSnapshot> actualTickets;

    auto verifyStep = [&](const Tempest::Vec3& listener, bool enabled) {
      WorldSoundContract::requestComponentsAt(*compOpt, streamOpt, listener, enabled);
      compBase.request(streamBase, listener, enabled);

      WorldSoundContract::snapshotComponentOrder(*compOpt, actualOrder);
      WorldSoundContract::snapshotComponentTickets(*compOpt, actualTickets);

      CHECK(actualOrder.size() == compBase.order.size());
      for(size_t i = 0; i < std::min(actualOrder.size(), compBase.order.size()); ++i) {
        const EntityId bid = compBase.order[i];
        CHECK(actualOrder[i].id == bid);
        CHECK(actualOrder[i].audible == compBase.inRange.at(bid));
        CHECK(actualOrder[i].order == compBase.locations.at(bid).order);
        }

      CHECK(actualTickets.size() == compBase.tickets.size());
      size_t ti = 0;
      for(const auto& [bid, breq] : compBase.tickets) {
        if(ti >= actualTickets.size())
          break;
        CHECK(actualTickets[ti].id == bid);
        CHECK(actualTickets[ti].audible == breq.audible);
        CHECK(actualTickets[ti].ticket != 0);
        ++ti;
        }

      const auto st = compOpt->stats();
      CHECK(st.sources == compBase.locations.size());
      CHECK(st.requested == compBase.tickets.size());
      };

    // 1. Multi-point listener sweep covering entry, priority upgrade/downgrade, exit, cell seams.
    const Tempest::Vec3 path[] = {
      {0.f, 0.f, 0.f},
      {1200.f, 0.f, 0.f},
      {6400.f, 0.f, 0.f},
      {-6400.f, 0.f, 1200.f},
      {12800.f, 0.f, -6400.f},
      {0.f, 0.f, 0.f},
      };
    for(const auto& p : path)
      verifyStep(p, true);

    // Confirm warmup/audible boundaries around origin.
    const EntityId audInId   = gameOpt.placed(Key::placed("SOUND_A", "fixture", "aud_in"));
    const EntityId audOutId  = gameOpt.placed(Key::placed("SOUND_A", "fixture", "aud_out"));
    const EntityId warmInId  = gameOpt.placed(Key::placed("SOUND_A", "fixture", "warm_in"));
    const EntityId warmOutId = gameOpt.placed(Key::placed("SOUND_A", "fixture", "warm_out"));
    auto findInActual = [&](EntityId id) -> const WorldSoundContract::CompOrderedEntry* {
      for(const auto& e : actualOrder)
        if(e.id == id)
          return &e;
      return nullptr;
      };
    CHECK(findInActual(audInId) != nullptr && findInActual(audInId)->audible);
    CHECK(findInActual(audOutId) != nullptr && !findInActual(audOutId)->audible);
    CHECK(findInActual(warmInId) != nullptr && !findInActual(warmInId)->audible);
    CHECK(findInActual(warmOutId) == nullptr);

    // 2. Disabled sound with live voice MUST stay in range; clearing voice removes it.
    const EntityId disId = gameOpt.placed(Key::placed("SOUND_A", "fixture", "disabled_voice"));
    CHECK(findInActual(disId) == nullptr);
    WorldSoundContract::setComponentLiveVoice(*compOpt, disId, true);
    compBase.liveVoices.insert(disId);
    verifyStep({0.f, 0.f, 0.f}, true);
    CHECK(findInActual(disId) != nullptr && findInActual(disId)->audible);
    WorldSoundContract::setComponentLiveVoice(*compOpt, disId, false);
    compBase.liveVoices.erase(disId);
    verifyStep({0.f, 0.f, 0.f}, true);
    CHECK(findInActual(disId) == nullptr);

    // 3. Pump both streams until reads settle to exercise owner().publish + owner().release,
    //    then test same-cell move, cross-cell move (Status::Missing), remove, and create.
    {
      const auto deadline = Clock::now() + std::chrono::seconds(5);
      do {
        streamOpt.pump(frame);
        streamBase.pump(frame);
        if(!streamOpt.stats().reading && !streamBase.stats().reading &&
           streamOpt.stats().pending == 0 && streamBase.stats().pending == 0)
          break;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        } while(Clock::now() < deadline);
      CHECK(!streamOpt.stats().reading && streamOpt.stats().pending == 0);
    }
    const EntityId moveId = gameOpt.placed(Key::placed("SOUND_A", "fixture", "mover_target"));
    const EntityId remId  = gameOpt.placed(Key::placed("SOUND_A", "fixture", "remove_target"));
    // Same-cell move (within cell (0,0)).
    const WorldEntities::Attachment moveSame{{}, {}, WorldEntities::Pose{{300.f, 0.f, 200.f}, asset::Mat3::identity()}};
    gameOpt.move(moveId, moveSame);
    gameBase.move(moveId, moveSame);
    verifyStep({0.f, 0.f, 0.f}, true);
    // Cross-cell move (cell (0,0) -> cell (1,0), triggers Status::Missing ticket invalidation & re-request).
    const WorldEntities::Attachment moveCross{{}, {}, WorldEntities::Pose{{6500.f, 0.f, 0.f}, asset::Mat3::identity()}};
    gameOpt.move(moveId, moveCross);
    gameBase.move(moveId, moveCross);
    verifyStep({6400.f, 0.f, 0.f}, true);
    CHECK(findInActual(moveId) != nullptr && findInActual(moveId)->audible);
    // Remove sound (negative radius sentinel).
    gameOpt.remove(remId);
    gameBase.remove(remId);
    verifyStep({0.f, 0.f, 0.f}, true);
    CHECK(findInActual(remId) == nullptr);
    // Clone sound (shares soundOrder with prototype, exercises ascending EntityId tie-break).
    const auto protoKey = Key::placed("SOUND_A", "fixture", "aud_in");
    const WorldEntities::Attachment cloneAt{{}, {}, WorldEntities::Pose{{500.f, 0.f, 0.f}, asset::Mat3::identity()}};
    gameOpt.create(protoKey, cloneAt);
    gameBase.create(protoKey, cloneAt);
    verifyStep({0.f, 0.f, 0.f}, true);

    // 4. Master disabled switch & non-finite listener (NaN / Inf) cleanly cancel tickets.
    verifyStep({0.f, 0.f, 0.f}, false);
    CHECK(actualOrder.empty() && actualTickets.empty());
    verifyStep({0.f, 0.f, 0.f}, true);
    CHECK(!actualOrder.empty());
    verifyStep({std::numeric_limits<float>::quiet_NaN(), 0.f, 0.f}, true);
    CHECK(actualOrder.empty() && actualTickets.empty());
    verifyStep({std::numeric_limits<float>::infinity(), 0.f, 0.f}, true);
    CHECK(actualOrder.empty() && actualTickets.empty());

    // 5. Full world switch reset (SOUND_A -> SOUND_B -> SOUND_A).
    gameOpt.enter("SOUND_B");
    gameBase.enter("SOUND_B");
    verifyStep({1000.f, 0.f, 0.f}, true);
    CHECK(compOpt->stats().sources == 12u);
    gameOpt.enter("SOUND_A");
    gameBase.enter("SOUND_A");
    verifyStep({0.f, 0.f, 0.f}, true);
    CHECK(compOpt->error(audInId).empty());
    std::puts("PASS: WorldSound::Components parity oracle (bands, seams, ties, voice, move/remove, reset)");
  }

  // --------------------------------------------------------------------------
  // 7B. ScopedAllocCounter 0-allocation contract on steady-state request() and
  //     updateIndex() (applyLocationChanges) across 4,000 sound sources.
  // --------------------------------------------------------------------------
  {
    constexpr size_t kN = 4000;
    const fs::path   dir4k = compRoot / "alloc_4k";
    std::vector<Placement> rows;
    rows.reserve(kN);
    const float radii[4] = {1000.f, 4000.f, 9000.f, 20000.f};
    uint32_t seed = 0x29524000u;
    auto nextF = [&]() -> float {
      seed = seed * 1664525u + 1013904223u;
      return float(seed & 0xFFFFu) / 65535.f;
      };
    for(size_t i = 0; i < kN; ++i) {
      const float x = -40000.f + nextF() * 80000.f;
      const float z = -40000.f + nextF() * 80000.f;
      const float r = (i < 80) ? radii[i % 4] : radii[(i % 10 == 0) ? (1 + (i % 3)) : 0];
      const float px = (i < 80) ? (-1500.f + nextF() * 3000.f) : x;
      const float pz = (i < 80) ? (-1500.f + nextF() * 3000.f) : z;
      rows.push_back(makeSoundPlacement("SOUND_4K", "s_" + std::to_string(i),
                                        px, 0.f, pz, r, uint32_t(i % 32), true));
      }
    writeSyntheticSoundScene(dir4k, "SOUND_4K", std::move(rows));
    const std::array<Scene, 1> scenes = {Scene{dir4k, {}, {}}};

    auto game = Simulation::newGame("sound_alloc4k", scenes, "SOUND_4K");
    auto comp = WorldSoundContract::makeHeadlessComponents(game);
    Stream stream(game, limits, comp->owner());

    // Warm up index, order capacity, and active tickets at origin.
    WorldSoundContract::requestComponentsAt(*comp, stream, {0.f, 0.f, 0.f}, true);
    WorldSoundContract::requestComponentsAt(*comp, stream, {0.f, 0.f, 0.f}, true);
    CHECK(comp->stats().sources == kN);
    CHECK(comp->stats().requested >= 80u);

    // Steady-state request() frames -> strictly 0 heap allocations.
    uint64_t reqAllocCnt = 0, reqAllocBytes = 0;
    {
      ScopedAllocCounter ac(reqAllocCnt, reqAllocBytes);
      for(int f = 0; f < 20; ++f)
        WorldSoundContract::requestComponentsAt(*comp, stream, {0.f, 0.f, 0.f}, true);
    }
    CHECK(reqAllocCnt == 0 && reqAllocBytes == 0);

    // Steady-state updateIndex() (applyLocationChanges) with same-cell moves, cross-cell moves,
    // cross-band updates, and remove+re-add cycles -> strictly 0 heap allocations after bucket warmup.
    std::vector<Stream::SoundLocation> batchA;
    std::vector<Stream::SoundLocation> batchB;
    batchA.reserve(200);
    batchB.reserve(200);
    for(size_t i = 0; i < 100; ++i) {
      const EntityId id = game.placed(Key::placed("SOUND_4K", "fixture", "s_" + std::to_string(100 + i)));
      const float    bx = -30000.f + float(i) * 200.f;
      // Same-cell jitter vs cross-cell move vs cross-band radius change.
      const float xA = (i < 50) ? (bx + 10.f) : (bx + 7000.f);
      const float xB = bx;
      const float rA = (i >= 80) ? 12000.f : 1000.f;
      const float rB = 1000.f;
      batchA.push_back({id, {xA, 0.f, 20000.f}, rA, uint32_t(i)});
      batchB.push_back({id, {xB, 0.f, 20000.f}, rB, uint32_t(i)});
      }
    // Remove + re-add 20 sources in batchA/batchB.
    for(size_t i = 0; i < 20; ++i) {
      const EntityId id = game.placed(Key::placed("SOUND_4K", "fixture", "s_" + std::to_string(250 + i)));
      batchA.push_back({id, {0.f, 0.f, 0.f}, -1.f, uint32_t(i)});
      batchB.push_back({id, {-25000.f + float(i) * 300.f, 0.f, -25000.f}, 1000.f, uint32_t(i)});
      }
    // Warm up bucket pool & freeBuckets across two full alternating cycles.
    for(int w = 0; w < 2; ++w) {
      WorldSoundContract::applyComponentChanges(*comp, batchA, false);
      WorldSoundContract::applyComponentChanges(*comp, batchB, false);
      }

    uint64_t updAllocCnt = 0, updAllocBytes = 0;
    {
      ScopedAllocCounter ac(updAllocCnt, updAllocBytes);
      for(int r = 0; r < 10; ++r) {
        WorldSoundContract::applyComponentChanges(*comp, batchA, false);
        WorldSoundContract::applyComponentChanges(*comp, batchB, false);
        }
    }
    CHECK(updAllocCnt == 0 && updAllocBytes == 0);
    std::printf("PASS: WorldSound::Components 0-alloc steady-state (request_allocs=%llu, updateIndex_allocs=%llu)\n",
                (unsigned long long)reqAllocCnt, (unsigned long long)updAllocCnt);
  }

  // --------------------------------------------------------------------------
  // 7C. Paired A/B/B/A Release microbenchmark (1,000 / 4,000 / 8,000 sources,
  //     32 moving-listener frames across 4 scale bands).
  // --------------------------------------------------------------------------
  const size_t benchSizes[]  = {1000u, 4000u, 8000u};
  const int    benchRounds[] = {9, 7, 5};
  volatile size_t benchSink  = 0;

  for(size_t sIdx = 0; sIdx < 3; ++sIdx) {
    const size_t n      = benchSizes[sIdx];
    const int    rounds = benchRounds[sIdx];
    const fs::path bDir = compRoot / ("bench_" + std::to_string(n));
    const std::string wName = "SND_BENCH_" + std::to_string(n);

    std::vector<Placement> rows;
    rows.reserve(n);
    const float radii[4] = {1200.f, 4000.f, 9000.f, 22000.f};
    uint32_t seed = uint32_t(0x29520000u + n);
    auto nextF = [&]() -> float {
      seed = seed * 1664525u + 1013904223u;
      return float(seed & 0xFFFFu) / 65535.f;
      };
    for(size_t i = 0; i < n; ++i) {
      const float x = (i == 0) ? 4000.f : (-32000.f + nextF() * 64000.f);
      const float z = (i == 0) ? 0.f    : (-32000.f + nextF() * 64000.f);
      const float r = (i == 0) ? radii[0] : radii[(i % 16 == 0) ? 3 : ((i % 8 == 0) ? 2 : ((i % 4 == 0) ? 1 : 0))];
      rows.push_back(makeSoundPlacement(wName, "s_" + std::to_string(i), x, 0.f, z, r, uint32_t(i % 64), true));
      }
    writeSyntheticSoundScene(bDir, wName, std::move(rows));
    const std::array<Scene, 1> scenes = {Scene{bDir, {}, {}}};

    // Moving listener trajectory: 32 smooth steps along an 80m x 80m loop (exercises cell crossings + ticket churn).
    std::vector<Tempest::Vec3> listenerPath;
    listenerPath.reserve(32);
    for(size_t f = 0; f < 32; ++f) {
      const double ang = (2.0 * 3.14159265358979323846 * double(f)) / 32.0;
      listenerPath.push_back({float(std::cos(ang) * 4000.0), 0.f, float(std::sin(ang) * 4000.0)});
      }

    auto gameBase = Simulation::newGame("sound_bench", scenes, wName);
    auto gameOpt  = Simulation::newGame("sound_bench", scenes, wName);
    BaselineSoundComponents compBase(gameBase);
    auto compOpt = WorldSoundContract::makeHeadlessComponents(gameOpt);
    Stream streamBase(gameBase, limits, compBase.owner());
    Stream streamOpt(gameOpt, limits, compOpt->owner());

    // Warm up both implementations across one full trajectory loop, then settle at listenerPath[0].
    for(const auto& p : listenerPath) {
      compBase.request(streamBase, p, true);
      WorldSoundContract::requestComponentsAt(*compOpt, streamOpt, p, true);
      }
    compBase.request(streamBase, listenerPath[0], true);
    WorldSoundContract::requestComponentsAt(*compOpt, streamOpt, listenerPath[0], true);

    // Measure steady-state single-frame allocations at listenerPath[0] for baseline vs optimized.
    uint64_t bAllocCnt = 0, bAllocBytes = 0, aAllocCnt = 0, aAllocBytes = 0;
    {
      ScopedAllocCounter ac(bAllocCnt, bAllocBytes);
      compBase.request(streamBase, listenerPath[0], true);
    }
    {
      ScopedAllocCounter ac(aAllocCnt, aAllocBytes);
      WorldSoundContract::requestComponentsAt(*compOpt, streamOpt, listenerPath[0], true);
    }
    CHECK(aAllocCnt == 0 && aAllocBytes == 0);
    CHECK(bAllocCnt > 0);

    // Paired A/B/B/A rounds across the 32-frame moving listener path.
    std::vector<double> beforeUs;
    std::vector<double> afterUs;
    beforeUs.reserve(size_t(rounds));
    afterUs.reserve(size_t(rounds));

    auto runBefore = [&]() -> double {
      size_t     acc = 0;
      const auto t0  = Clock::now();
      std::atomic_signal_fence(std::memory_order_acq_rel);
      for(const auto& p : listenerPath) {
        compBase.request(streamBase, p, true);
        acc += compBase.order.size();
        }
      std::atomic_signal_fence(std::memory_order_acq_rel);
      const auto t1 = Clock::now();
      benchSink     = acc;
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      };
    auto runAfter = [&]() -> double {
      size_t     acc = 0;
      const auto t0  = Clock::now();
      std::atomic_signal_fence(std::memory_order_acq_rel);
      for(const auto& p : listenerPath) {
        WorldSoundContract::requestComponentsAt(*compOpt, streamOpt, p, true);
        acc += compOpt->stats().requested;
        }
      std::atomic_signal_fence(std::memory_order_acq_rel);
      const auto t1 = Clock::now();
      benchSink     = acc;
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      };

    for(int r = 0; r < rounds; ++r) {
      if((r & 1) == 0) {
        beforeUs.push_back(runBefore());
        afterUs.push_back(runAfter());
        } else {
        afterUs.push_back(runAfter());
        beforeUs.push_back(runBefore());
        }
      }
    std::sort(beforeUs.begin(), beforeUs.end());
    std::sort(afterUs.begin(), afterUs.end());
    const double bMed  = beforeUs[beforeUs.size() / 2];
    const double aMed  = afterUs[afterUs.size() / 2];
    const double bP95  = beforeUs[(beforeUs.size() * 95) / 100];
    const double aP95  = afterUs[(afterUs.size() * 95) / 100];
    const double speed = aMed > 0.0 ? (bMed / aMed) : 0.0;
    std::printf("BENCH worldsound_components_request_32 N=%zu rounds=%d before_median_us=%.3f before_p95_us=%.3f "
                "after_median_us=%.3f after_p95_us=%.3f speedup=%.2fx before_steady_allocs=%llu before_steady_bytes=%llu "
                "after_steady_allocs=%llu after_steady_bytes=%llu\n",
                n, rounds, bMed, bP95, aMed, aP95, speed,
                (unsigned long long)bAllocCnt, (unsigned long long)bAllocBytes,
                (unsigned long long)aAllocCnt, (unsigned long long)aAllocBytes);
    }

  fs::remove_all(compRoot, ec);
  }

} // namespace

// A river along x: a slow reach, a rapid, still water.
std::vector<RiverState::Tile> soundingRiver() {
  constexpr int32_t N = RiverState::TileSize;
  std::vector<RiverState::Tile> tiles(3);
  for(int32_t t = 0; t < 3; ++t) {
    tiles[size_t(t)].x = t;
    for(int32_t z = 24; z < 40; ++z)
      for(int32_t x = 0; x < N; ++x) {
        auto& c  = tiles[size_t(t)].cells[size_t(z * N + x)];
        c.depth  = 500;
        c.speedX = t == 0 ? 700 : (t == 1 ? 2500 : 20);
        c.foam   = t == 1 ? 32768 : 0;
        }
    }
  return tiles;
  }

void testWaterSound() {
  using W = WaterSound;
  const auto tiles   = soundingRiver();
  const auto patches = W::gather(tiles);
  float power[W::Kinds] = {};
  for(const auto& p : patches) {
    power[p.kind] += p.power;
    CHECK(p.pos.x < 3200.f); // still water is silent
    CHECK((p.kind == W::Rapid) == (p.pos.x > 1600.f));
    }
  CHECK(power[W::Reach] > 0.f && power[W::Rapid] > 5.f * power[W::Reach]);
  CHECK(power[W::Fall] == 0.f);

  const auto kind = [](const W::Mix& m, W::Kind k) {
    float sum = 0.f;
    for(size_t i = 0; i < W::Sides; ++i)
      sum += m[size_t(k) * W::Sides + i].volume * m[size_t(k) * W::Sides + i].volume;
    return std::sqrt(sum);
    };
  // The bank of the rapid, of the reach, of the still water, and far away.
  const auto rapid = W::mix(patches, {2400, 170, 1100}), reach = W::mix(patches, {-400, 170, 800});
  CHECK(kind(rapid, W::Rapid) > 2.f * kind(rapid, W::Reach));
  CHECK(kind(reach, W::Reach) > 0.f);
  CHECK(kind(rapid, W::Rapid) > 3.f * kind(W::mix(patches, {5200, 170, 1100}), W::Rapid));
  CHECK(kind(W::mix(patches, {20000, 170, 1100}), W::Rapid) == 0.f);
  // The rapid is at +x of the reach, and so is its voice.
  size_t loudest = W::Rapid * W::Sides;
  for(size_t i = 1; i < W::Sides; ++i)
    if(reach[W::Rapid * W::Sides + i].volume > reach[loudest].volume)
      loudest = W::Rapid * W::Sides + i;
  CHECK(loudest == W::Rapid * W::Sides && reach[loudest].towards.x > 0.9f);

  // A walk along the river and across it: no step of 10 cm is heard as a jump, wherever the patches begin and end.
  auto  all = patches;
  all.push_back(W::fall({4200, 0, 800}, 400, 900));
  float jump = 0.f, turn = 0.f;
  for(int path = 0; path < 2; ++path) {
    W::Mix before;
    for(int i = 0; i < 1400; ++i) {
      const float s = float(i) * 10.f;
      const auto  m = W::mix(all, path == 0 ? Tempest::Vec3(s - 4000.f, 170, 1100) : Tempest::Vec3(2300, 170, s - 6000.f));
      for(size_t v = 0; v < W::Voices && i > 0; ++v) {
        jump = std::max(jump, std::abs(m[v].volume - before[v].volume));
        if(std::min(m[v].volume, before[v].volume) > 0.05f)
          turn = std::max(turn, (m[v].towards - before[v].towards).length());
        }
      before = m;
      }
    }
  std::printf("water sound: %zu patches, largest change in 10 cm: volume %.4f, direction %.3f\n", all.size(), double(jump), double(turn));
  CHECK(jump < 0.02f);
  CHECK(turn < 0.1f);

  std::vector<W::Patch> many;
  for(int i = 0; i < 20; ++i)
    many.insert(many.end(), all.begin(), all.end());
  float      sum = 0.f;
  const auto t   = std::chrono::steady_clock::now();
  for(int i = 0; i < 1000; ++i)
    sum += W::mix(many, {float(i), 170, 1100})[0].volume;
  const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t).count() / 1000.0;
  std::printf("water sound: %.2f us for %zu patches (%.1f)\n", us, many.size(), double(sum));
  }

// The voices of the water loop by themselves: they must stop with the world and go on with it.
void testWaterSoundPause() {
#if defined(_WIN32)
  _putenv_s("TEMPEST_AUDIO_LOOPBACK", "48000");
#else
  setenv("TEMPEST_AUDIO_LOOPBACK", "48000", 1);
#endif
  const std::array<WaterMap::Cell, 1> dry;
  const auto rivers = std::make_shared<const RiverStateLoad>(WaterMap::build(dry), WaterMap::Cache{}, true);
  Tempest::SoundDevice device;
  const auto rendered = [] {
    std::vector<int16_t> pcm(2 * 9600);
    CHECK(Tempest::SoundDevice::renderLoopback(pcm.data(), pcm.size() / 2));
    int most = 0;
    for(size_t i = pcm.size() / 2; i < pcm.size(); ++i) // the first half may still fade
      most = std::max(most, std::abs(int(pcm[i])));
    return most;
    };

  WaterSound water;
  water.setRivers(rivers);
  water.update();
  CHECK(water.ready());
  water.setFalls({WaterSound::fall({500, 0, 0}, 400, 900)});
  WaterSoundNames names;
  names.fall = "TEST_LOOP_100MS.WAV";
  uint64_t   now  = 1000;
  const auto tick = [&] {
    for(int i = 0; i < 60; ++i, now += 16)
      water.tick(names, {}, now, true, [&](const Tempest::Sound& s) { return device.load(s); },
                 [](const Tempest::Vec3&) { return 0.f; });
    };
  tick();
  const int before = rendered();
  water.setPaused(true);
  const int paused = rendered();
  water.setPaused(false);
  tick();
  const int after = rendered();
  std::printf("water sound: loudest sample %d, paused %d, again %d\n", before, paused, after);
  CHECK(before > 300 && paused <= 2 && after > 300); // the mixer dithers its last bit
  }

int main() {
  g_allocTracker.active = false;

  const fs::path repoRoot(MODKIT_REPO_ROOT);

  try {
    const TempDirGuard tmpGuard = TempDirGuard::create();
    prepareStandalonePackage(repoRoot, tmpGuard.path);

    const std::string gameArg = tmpGuard.path.string();
    const std::string coreArg = (repoRoot / "assets" / "engine-core").string();
    const char*       argv[]  = {
      "gothic-world-sound-contract",
      "--game", gameArg.c_str(),
      "--engine-core", coreArg.c_str(),
      "-nomenu",
      "-nointro",
      };

    CommandLine cmd(int(sizeof(argv) / sizeof(argv[0])), argv);
    CHECK(cmd.isStandaloneGame());
    CHECK(cmd.rootPath().empty());

    Resources resources;
    Gothic    gothic;
    gothic.setupGlobalScripts();
    CHECK(gothic.isStandaloneGame());

    testWaterSound();
    testWaterSoundPause();
    testSoundOcclusion();
    testRestingSoundCastsNoRay(gothic);
    testFreeSlotAndTickSlot(gothic);
    testScopedAllocations(gothic);
    testBaselineParityOracle(gothic);
    testSaveLoadAndTeardown(gothic);
    testPairedBenchmarks4k(gothic);
    testLargeDuplicateNameBatchReactivation(gothic);
    testWorldSoundComponentsContractAndBench(tmpGuard.path);
    }
  catch(const std::exception& e) {
    std::fprintf(stderr, "UNCAUGHT EXCEPTION: %s\n", e.what());
    ++failCount;
    }

  if(failCount != 0) {
    std::fprintf(stderr, "gothic-world-sound-contract: %d failure(s)\n", failCount);
    return 1;
    }
  std::printf("gothic-world-sound-contract: ALL PASSED\n");
  return 0;
  }
