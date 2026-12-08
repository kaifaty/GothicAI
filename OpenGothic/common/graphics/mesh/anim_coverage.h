#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

enum class AnimBackendPath : uint8_t {
  MotionMatch = 0,
  XsomaNative = 1,
  LegacyBip01 = 2,
};

struct AnimCoverageEntry final {
  std::string     key;            // "STEM:ANI_NAME", "LOCOMATCH:<clipName>", or "PARKOUR:<clipName>"
  AnimBackendPath path            = AnimBackendPath::LegacyBip01;
  uint64_t        evalCount       = 0;
  uint64_t        visibleFrames   = 0;
  double          activeTimeSec   = 0.0;
  double          visibleTimeSec  = 0.0;
};

struct AnimCoverageSnapshot final {
  std::array<double, 3>          pathActiveSec{};
  std::array<double, 3>          pathVisibleSec{};
  std::array<uint64_t, 3>        pathVisibleFrames{};
  double                         totalVisibleSec = 0.0;
  std::vector<AnimCoverageEntry> entries; // sorted deterministically by visibleTimeSec desc, key asc
};

namespace AnimCoverage {

// Enabled by default; OPENGOTHIC_ANIM_COVERAGE_ENABLED=0 disables recording.
bool enabled() noexcept;
void setEnabled(bool enable) noexcept;

// Canonical JSON identifier for a backend path ("motionmatch", "xsoma-native", "legacy-bip01").
std::string_view pathName(AnimBackendPath path) noexcept;

// Records both the actor's active base backend path and the clip entry in a single call.
void record(AnimBackendPath path, std::string_view key, double dtSec, bool visibleOnScreen);

// Records only the actor-frame path totals (pair with recordClip for multi-layer overlays so
// sum(pathVisibleSec) == totalVisibleSec without double-counting actor screen time).
void recordFramePath(AnimBackendPath path, double dtSec, bool visibleOnScreen);

// Records only a per-clip entry (e.g., layer > 1 overlays) without modifying path totals.
void recordClip(AnimBackendPath path, std::string_view key, double dtSec, bool visibleOnScreen);

// Aggregates all active and exited worker shards into a deterministically sorted snapshot.
AnimCoverageSnapshot snapshot();

// Clears all accumulated telemetry across all active and exited worker shards.
void reset();

// Formats a snapshot as deterministic JSON (path shares + sorted entries).
std::string toJson(const AnimCoverageSnapshot& snap);

// Atomically writes toJson(snapshot()) to `outPath` (creating parent directories if needed).
bool writeToFile(const std::filesystem::path& outPath);

} // namespace AnimCoverage
