#include "anim_coverage.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <limits>
#include <memory>
#include <mutex>
#include <system_error>
#include <unordered_map>
#include <utility>

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#pragma GCC diagnostic ignored "-Wconversion"
#endif
#include <rapidjson/prettywriter.h>
#include <rapidjson/stringbuffer.h>
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace {

constexpr size_t PathCount = 3;

std::atomic<bool>& enabledFlag() {
  static std::atomic<bool> flag{[]() {
    const char* env = std::getenv("JIVAT_ANIM_COVERAGE_ENABLED");
    return env == nullptr || env[0] != '0';
  }()};
  return flag;
}

size_t pathIndex(AnimBackendPath path) noexcept {
  return static_cast<size_t>(path);
}

bool validInput(AnimBackendPath path, double dtSec) noexcept {
  return pathIndex(path) < PathCount && std::isfinite(dtSec) && dtSec >= 0.0;
}

double sanitizeDouble(double v) noexcept {
  return std::isfinite(v) ? v : 0.0;
}

struct StringHash final {
  using is_transparent = void;

  size_t operator()(std::string_view sv) const noexcept {
    return std::hash<std::string_view>{}(sv);
  }

  size_t operator()(const std::string& s) const noexcept {
    return std::hash<std::string_view>{}(s);
  }
};

struct EntryAccumulator final {
  uint64_t evalCount      = 0;
  uint64_t visibleFrames  = 0;
  double   activeTimeSec  = 0.0;
  double   visibleTimeSec = 0.0;
};

using EntryMap = std::unordered_map<std::string, EntryAccumulator, StringHash, std::equal_to<>>;

struct ShardData final {
  std::array<double, PathCount>   pathActiveSec{};
  std::array<double, PathCount>   pathVisibleSec{};
  std::array<uint64_t, PathCount> pathVisibleFrames{};
  std::array<EntryMap, PathCount> entriesByPath{};

  void clear() {
    pathActiveSec     = {};
    pathVisibleSec    = {};
    pathVisibleFrames = {};
    for(auto& map : entriesByPath)
      map.clear();
  }
};

struct Shard final {
  std::mutex shardSync;
  ShardData  data;
};

struct Registry final {
  std::mutex                          regSync;
  std::vector<std::shared_ptr<Shard>> shards;
  ShardData                           retired;
};

Registry& registry() {
  static Registry* r = new Registry();
  return *r;
}

void mergeShardData(ShardData& dst, const ShardData& src) {
  for(size_t i = 0; i < PathCount; ++i) {
    dst.pathActiveSec[i]     += src.pathActiveSec[i];
    dst.pathVisibleSec[i]    += src.pathVisibleSec[i];
    dst.pathVisibleFrames[i] += src.pathVisibleFrames[i];
    for(const auto& [key, acc] : src.entriesByPath[i]) {
      auto& dstAcc = dst.entriesByPath[i][key];
      dstAcc.evalCount      += acc.evalCount;
      dstAcc.visibleFrames  += acc.visibleFrames;
      dstAcc.activeTimeSec  += acc.activeTimeSec;
      dstAcc.visibleTimeSec += acc.visibleTimeSec;
    }
  }
}

void addPathSample(ShardData& data, size_t idx, double dtSec, bool visibleOnScreen) {
  data.pathActiveSec[idx] += dtSec;
  if(visibleOnScreen) {
    data.pathVisibleSec[idx] += dtSec;
    ++data.pathVisibleFrames[idx];
  }
}

void addClipSample(ShardData& data, size_t idx, std::string_view key, double dtSec, bool visibleOnScreen) {
  if(key.empty())
    return;
  auto& map = data.entriesByPath[idx];
#if defined(__cpp_lib_generic_unordered_lookup) && __cpp_lib_generic_unordered_lookup >= 201811L
  auto it = map.find(key);
#else
  auto it = map.find(std::string(key));
#endif
  if(it == map.end()) {
    auto [inserted, ok] = map.emplace(std::string(key), EntryAccumulator{});
    (void)ok;
    it = inserted;
  }
  auto& acc = it->second;
  ++acc.evalCount;
  acc.activeTimeSec += dtSec;
  if(visibleOnScreen) {
    ++acc.visibleFrames;
    acc.visibleTimeSec += dtSec;
  }
}

// A later TLS destructor can still record a sample after the guard is gone.
thread_local bool shardRetired = false;

struct ThreadShardGuard final {
  std::shared_ptr<Shard> shard;

  ThreadShardGuard() {
    shard = std::make_shared<Shard>();
    auto& reg = registry();
    std::lock_guard<std::mutex> lock(reg.regSync);
    reg.shards.push_back(shard);
  }

  ~ThreadShardGuard() {
    shardRetired = true;
    if(shard) {
      auto& reg = registry();
      std::lock_guard<std::mutex> regLock(reg.regSync);
      std::lock_guard<std::mutex> shardLock(shard->shardSync);
      mergeShardData(reg.retired, shard->data);
      shard->data.clear();
      const auto it = std::find(reg.shards.begin(), reg.shards.end(), shard);
      if(it != reg.shards.end()) {
        *it = std::move(reg.shards.back());
        reg.shards.pop_back();
      }
    }
    // Removing the registry reference can leave this thread as the only
    // owner. Release the mutex before destroying the shard that owns it.
    shard.reset();
  }
};

template<typename Fn>
void withThreadShardData(Fn&& fn) {
  if(!shardRetired) {
    thread_local ThreadShardGuard guard;
    std::lock_guard<std::mutex> lock(guard.shard->shardSync);
    fn(guard.shard->data);
    return;
  }
  auto& reg = registry();
  std::lock_guard<std::mutex> lock(reg.regSync);
  fn(reg.retired);
}

bool entryLess(const AnimCoverageEntry& a, const AnimCoverageEntry& b) noexcept {
  const double visA = sanitizeDouble(a.visibleTimeSec);
  const double visB = sanitizeDouble(b.visibleTimeSec);
  if(visA != visB)
    return visA > visB;
  if(a.key != b.key)
    return a.key < b.key;
  return static_cast<uint8_t>(a.path) < static_cast<uint8_t>(b.path);
}

} // namespace

namespace AnimCoverage {

bool enabled() noexcept {
  return enabledFlag().load(std::memory_order_relaxed);
}

void setEnabled(bool enable) noexcept {
  enabledFlag().store(enable, std::memory_order_relaxed);
}

std::string_view pathName(AnimBackendPath path) noexcept {
  switch(path) {
    case AnimBackendPath::MotionMatch: return "motionmatch";
    case AnimBackendPath::XsomaNative: return "xsoma-native";
    case AnimBackendPath::LegacyBip01: return "legacy-bip01";
  }
  return "unknown";
}

void record(AnimBackendPath path, std::string_view key, double dtSec, bool visibleOnScreen) {
  if(!enabled() || !validInput(path, dtSec))
    return;
  const size_t idx = pathIndex(path);
  withThreadShardData([&](ShardData& data) {
    addPathSample(data, idx, dtSec, visibleOnScreen);
    addClipSample(data, idx, key, dtSec, visibleOnScreen);
  });
}

void recordFramePath(AnimBackendPath path, double dtSec, bool visibleOnScreen) {
  if(!enabled() || !validInput(path, dtSec))
    return;
  const size_t idx = pathIndex(path);
  withThreadShardData([&](ShardData& data) {
    addPathSample(data, idx, dtSec, visibleOnScreen);
  });
}

void recordClip(AnimBackendPath path, std::string_view key, double dtSec, bool visibleOnScreen) {
  if(!enabled() || !validInput(path, dtSec) || key.empty())
    return;
  const size_t idx = pathIndex(path);
  withThreadShardData([&](ShardData& data) {
    addClipSample(data, idx, key, dtSec, visibleOnScreen);
  });
}

AnimCoverageSnapshot snapshot() {
  ShardData total;
  {
    auto& reg = registry();
    std::lock_guard<std::mutex> regLock(reg.regSync);
    mergeShardData(total, reg.retired);
    for(const auto& shard : reg.shards) {
      std::lock_guard<std::mutex> shardLock(shard->shardSync);
      mergeShardData(total, shard->data);
    }
  }

  AnimCoverageSnapshot snap;
  snap.pathActiveSec     = total.pathActiveSec;
  snap.pathVisibleSec    = total.pathVisibleSec;
  snap.pathVisibleFrames = total.pathVisibleFrames;
  snap.totalVisibleSec   = total.pathVisibleSec[0] + total.pathVisibleSec[1] + total.pathVisibleSec[2];

  size_t entryCount = 0;
  for(const auto& map : total.entriesByPath)
    entryCount += map.size();
  snap.entries.reserve(entryCount);

  for(size_t i = 0; i < PathCount; ++i) {
    const auto path = static_cast<AnimBackendPath>(i);
    for(const auto& [key, acc] : total.entriesByPath[i]) {
      AnimCoverageEntry entry;
      entry.key            = key;
      entry.path           = path;
      entry.evalCount      = acc.evalCount;
      entry.visibleFrames  = acc.visibleFrames;
      entry.activeTimeSec  = acc.activeTimeSec;
      entry.visibleTimeSec = acc.visibleTimeSec;
      snap.entries.push_back(std::move(entry));
    }
  }

  std::sort(snap.entries.begin(), snap.entries.end(), entryLess);
  return snap;
}

void reset() {
  auto& reg = registry();
  std::lock_guard<std::mutex> regLock(reg.regSync);
  reg.retired.clear();
  for(const auto& shard : reg.shards) {
    std::lock_guard<std::mutex> shardLock(shard->shardSync);
    shard->data.clear();
  }
}

std::string toJson(const AnimCoverageSnapshot& snap) {
  rapidjson::StringBuffer buffer;
  rapidjson::PrettyWriter<rapidjson::StringBuffer> json(buffer);
  json.SetIndent(' ', 2);

  auto writeString = [&](std::string_view sv) {
    const size_t maxLen = std::numeric_limits<rapidjson::SizeType>::max();
    const rapidjson::SizeType len = static_cast<rapidjson::SizeType>(std::min(sv.size(), maxLen));
    json.String(sv.empty() ? "" : sv.data(), len);
  };

  double totalActiveSec     = 0.0;
  double sumPathVisibleSec  = 0.0;
  uint64_t totalVisFrames   = 0;
  for(size_t i = 0; i < PathCount; ++i) {
    totalActiveSec    += sanitizeDouble(snap.pathActiveSec[i]);
    sumPathVisibleSec += sanitizeDouble(snap.pathVisibleSec[i]);
    totalVisFrames    += snap.pathVisibleFrames[i];
  }
  const double snapVisible = sanitizeDouble(snap.totalVisibleSec);
  const double totalVisSec = (snapVisible > 0.0) ? snapVisible : sumPathVisibleSec;

  std::vector<size_t> order(snap.entries.size());
  for(size_t i = 0; i < order.size(); ++i)
    order[i] = i;
  std::sort(order.begin(), order.end(), [&](size_t lhs, size_t rhs) {
    return entryLess(snap.entries[lhs], snap.entries[rhs]);
  });

  json.StartObject();
  json.Key("format");
  writeString("gothic-anim-coverage");
  json.Key("version");
  json.Uint(1);
  json.Key("totalVisibleSec");
  json.Double(totalVisSec);
  json.Key("totalActiveSec");
  json.Double(totalActiveSec);
  json.Key("totalVisibleFrames");
  json.Uint64(totalVisFrames);

  json.Key("paths");
  json.StartObject();
  for(size_t i = 0; i < PathCount; ++i) {
    const auto path    = static_cast<AnimBackendPath>(i);
    const double act   = sanitizeDouble(snap.pathActiveSec[i]);
    const double vis   = sanitizeDouble(snap.pathVisibleSec[i]);
    const double share = (totalVisSec > 0.0) ? (vis / totalVisSec) : 0.0;

    json.Key(pathName(path).data(), rapidjson::SizeType(pathName(path).size()));
    json.StartObject();
    json.Key("activeTimeSec");
    json.Double(act);
    json.Key("visibleTimeSec");
    json.Double(vis);
    json.Key("visibleFrames");
    json.Uint64(snap.pathVisibleFrames[i]);
    json.Key("share");
    json.Double(share);
    json.EndObject();
  }
  json.EndObject();

  json.Key("entries");
  json.StartArray();
  for(const size_t idx : order) {
    const auto& entry  = snap.entries[idx];
    const double act   = sanitizeDouble(entry.activeTimeSec);
    const double vis   = sanitizeDouble(entry.visibleTimeSec);
    const double share = (totalVisSec > 0.0) ? (vis / totalVisSec) : 0.0;
    const auto   pName = pathName(entry.path);

    json.StartObject();
    json.Key("key");
    writeString(entry.key);
    json.Key("path");
    writeString(pName);
    json.Key("evalCount");
    json.Uint64(entry.evalCount);
    json.Key("visibleFrames");
    json.Uint64(entry.visibleFrames);
    json.Key("activeTimeSec");
    json.Double(act);
    json.Key("visibleTimeSec");
    json.Double(vis);
    json.Key("share");
    json.Double(share);
    json.EndObject();
  }
  json.EndArray();
  json.EndObject();

  std::string out(buffer.GetString(), buffer.GetSize());
  out.push_back('\n');
  return out;
}

bool writeToFile(const std::filesystem::path& outPath) {
  if(outPath.empty())
    return false;
  try {
    const std::string payload = toJson(snapshot());
    std::error_code ec;
    const auto parent = outPath.parent_path();
    if(!parent.empty()) {
      std::filesystem::create_directories(parent, ec);
      if(ec)
        return false;
    }

    auto temporary = outPath;
    temporary += ".tmp";
    {
      std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
      if(!stream)
        return false;
      stream.write(payload.data(), static_cast<std::streamsize>(payload.size()));
      stream.flush();
      if(!stream) {
        std::filesystem::remove(temporary, ec);
        return false;
      }
    }

#ifdef _WIN32
    std::filesystem::remove(outPath, ec);
#endif
    std::filesystem::rename(temporary, outPath, ec);
    if(ec) {
      std::filesystem::remove(temporary, ec);
      return false;
    }
    return true;
  } catch(...) {
    return false;
  }
}

} // namespace AnimCoverage
