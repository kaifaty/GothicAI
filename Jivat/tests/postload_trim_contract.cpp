// Headless contract test for post-load glibc malloc_trim(0) policy, env switches,
// [loadprobe-malloc] diagnostics, and Gothic::finishLoading lifecycle (zero Gothic II files).

#include "commandline.h"
#include "gamemusic.h"
#include "gothic.h"
#include "loadprobe.h"
#include "meadow_fixture.h"
#include "resources.h"
#include "worldchunks.h"
#include "game/gamesession.h"

#include <Tempest/Log>
#include <Tempest/Texture2d>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <utility>
#include <vector>

#if defined(__SANITIZE_ADDRESS__)
#  define POSTLOAD_TRIM_HAS_ASAN 1
#elif defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define POSTLOAD_TRIM_HAS_ASAN 1
#  else
#    define POSTLOAD_TRIM_HAS_ASAN 0
#  endif
#else
#  define POSTLOAD_TRIM_HAS_ASAN 0
#endif

#if defined(__GLIBC__)
#  if __GLIBC_PREREQ(2, 33) && !POSTLOAD_TRIM_HAS_ASAN
#    define POSTLOAD_TRIM_CHECK_MALLINFO2 1
#  else
#    define POSTLOAD_TRIM_CHECK_MALLINFO2 0
#  endif
#else
#  define POSTLOAD_TRIM_CHECK_MALLINFO2 0
#endif

namespace fs = std::filesystem;

namespace {

int failCount = 0;

void checkImpl(bool cond, const char* expr, int line) {
  if(!cond) {
    std::fprintf(stderr, "FAIL line %d: %s\n", line, expr);
    ++failCount;
    }
  }

#define CHECK(expr) checkImpl(bool(expr), #expr, __LINE__)

class ScopedEnvGuard final {
  public:
    explicit ScopedEnvGuard(const char* name) : envName(name) {
      if(const char* val = std::getenv(name); val != nullptr)
        saved = std::string(val);
      }
    ScopedEnvGuard(const char* name, const char* newValue) : ScopedEnvGuard(name) {
      set(newValue);
      }
    ~ScopedEnvGuard() {
      if(saved.has_value())
        ::setenv(envName.c_str(), saved->c_str(), 1);
      else
        ::unsetenv(envName.c_str());
      }
    ScopedEnvGuard(const ScopedEnvGuard&) = delete;
    ScopedEnvGuard& operator=(const ScopedEnvGuard&) = delete;

    void set(const char* val) const {
      if(val == nullptr)
        ::unsetenv(envName.c_str());
      else
        ::setenv(envName.c_str(), val, 1);
      }

  private:
    std::string                envName;
    std::optional<std::string> saved;
  };

class ScopedTempDir final {
  public:
    explicit ScopedTempDir(fs::path p) : dir(std::move(p)) {
      std::error_code ec;
      fs::remove_all(dir, ec);
      fs::create_directories(dir, ec);
      }
    ~ScopedTempDir() {
      std::error_code ec;
      fs::remove_all(dir, ec);
      }
    ScopedTempDir(const ScopedTempDir&) = delete;
    ScopedTempDir& operator=(const ScopedTempDir&) = delete;

    const fs::path& path() const noexcept { return dir; }

  private:
    fs::path dir;
  };

struct CapturedLogLine final {
  Tempest::Log::Mode mode = Tempest::Log::Info;
  std::string        text;
  };

class ScopedLogCapture final {
  public:
    ScopedLogCapture() {
      Tempest::Log::setOutputCallback([this](Tempest::Log::Mode mode, const char* text) {
        std::lock_guard<std::mutex> lock(sync);
        lines.push_back({mode, text != nullptr ? std::string(text) : std::string{}});
        });
      }
    ~ScopedLogCapture() {
      Tempest::Log::setOutputCallback({});
      }
    ScopedLogCapture(const ScopedLogCapture&) = delete;
    ScopedLogCapture& operator=(const ScopedLogCapture&) = delete;

    void clear() {
      std::lock_guard<std::mutex> lock(sync);
      lines.clear();
      }

    std::vector<CapturedLogLine> snapshot() const {
      std::lock_guard<std::mutex> lock(sync);
      return lines;
      }

    std::vector<CapturedLogLine> trimLines() const {
      std::lock_guard<std::mutex> lock(sync);
      std::vector<CapturedLogLine> out;
      for(const auto& entry : lines) {
        if(entry.text.rfind("malloc_trim after world load: ", 0) == 0)
          out.push_back(entry);
        }
      return out;
      }

  private:
    mutable std::mutex           sync;
    std::vector<CapturedLogLine> lines;
  };

std::atomic<uintptr_t> gAllocSink{0};

struct RetainedBuffers final {
  void*              large = nullptr;
  std::vector<void*> small;

  explicit RetainedBuffers(size_t largeBytes) {
    large = std::malloc(largeBytes);
    if(large != nullptr) {
      auto* bytes = static_cast<volatile uint8_t*>(large);
      for(size_t i = 0; i < largeBytes; i += 4096u)
        bytes[i] = static_cast<uint8_t>((i >> 12) & 0xFFu);
      bytes[largeBytes - 1u] = 0x5Au;
      gAllocSink.store(reinterpret_cast<uintptr_t>(large), std::memory_order_release);
      }

    small.reserve(16u);
    for(size_t i = 0; i < 16u; ++i) {
      void* p = std::malloc(4096u);
      if(p != nullptr) {
        static_cast<volatile uint8_t*>(p)[0] = static_cast<uint8_t>(i + 1u);
        small.push_back(p);
        }
      }
    if(void* tmp = std::malloc(64u * 1024u); tmp != nullptr) {
      static_cast<volatile uint8_t*>(tmp)[0] = 0xA5u;
      gAllocSink.store(reinterpret_cast<uintptr_t>(tmp), std::memory_order_release);
      std::free(tmp);
      }
    if(!small.empty())
      gAllocSink.store(reinterpret_cast<uintptr_t>(small.back()), std::memory_order_release);
    }

  ~RetainedBuffers() {
    for(void* p : small)
      std::free(p);
    std::free(large);
    gAllocSink.store(0, std::memory_order_release);
    }

  RetainedBuffers(const RetainedBuffers&) = delete;
  RetainedBuffers& operator=(const RetainedBuffers&) = delete;
  };

bool findTokenValue(std::string_view line, std::string_view key, std::string_view& valueOut) {
  size_t pos = 0;
  while((pos = line.find(key, pos)) != std::string_view::npos) {
    if(pos == 0 || line[pos - 1u] == ' ') {
      const size_t valStart = pos + key.size();
      const size_t valEnd   = line.find(' ', valStart);
      valueOut = (valEnd == std::string_view::npos)
        ? line.substr(valStart)
        : line.substr(valStart, valEnd - valStart);
      return !valueOut.empty();
      }
    pos += key.size();
    }
  return false;
  }

bool parseDoubleStrict(std::string_view token, double& out) {
  if(token.empty())
    return false;
  const std::string buf(token);
  char* end = nullptr;
  errno = 0;
  const double val = std::strtod(buf.c_str(), &end);
  if(errno != 0 || end == buf.c_str() || *end != '\0' || !std::isfinite(val))
    return false;
  out = val;
  return true;
  }

bool parseUint64Strict(std::string_view token, uint64_t& out) {
  if(token.empty())
    return false;
  for(char ch : token) {
    if(ch < '0' || ch > '9')
      return false;
    }
  const std::string buf(token);
  char* end = nullptr;
  errno = 0;
  const unsigned long long val = std::strtoull(buf.c_str(), &end, 10);
  if(errno != 0 || end == buf.c_str() || *end != '\0')
    return false;
  out = static_cast<uint64_t>(val);
  return true;
  }

bool parseDoubleField(std::string_view line, std::string_view key, double& out) {
  std::string_view tok;
  return findTokenValue(line, key, tok) && parseDoubleStrict(tok, out);
  }

bool parseUint64Field(std::string_view line, std::string_view key, uint64_t& out) {
  std::string_view tok;
  return findTokenValue(line, key, tok) && parseUint64Strict(tok, out);
  }

[[maybe_unused]] void verifyTrimLogLine(std::string_view line, const LoadProbe::PostLoadTrimMetrics* expectedMetrics) {
  constexpr std::string_view prefix = "malloc_trim after world load: ";
  CHECK(line.size() < 255u);
  CHECK(line.rfind(prefix, 0) == 0);
  const size_t msPos = line.find(" ms ", prefix.size());
  CHECK(msPos != std::string_view::npos);

  double trimMs = -1.0;
  if(msPos != std::string_view::npos && line.size() >= prefix.size()) {
    CHECK(parseDoubleStrict(line.substr(prefix.size(), msPos - prefix.size()), trimMs));
    }

  double   peakRss  = 0.0;
  double   preRss   = 0.0;
  double   postRss  = 0.0;
  uint64_t uordblks = 0;
  uint64_t hblkhd   = 0;

  CHECK(parseDoubleField(line, "peak_rss_mb=", peakRss));
  CHECK(parseDoubleField(line, "pre_rss_mb=", preRss));
  CHECK(parseDoubleField(line, "post_rss_mb=", postRss));
  CHECK(parseUint64Field(line, "uordblks_bytes=", uordblks));
  CHECK(parseUint64Field(line, "hblkhd_bytes=", hblkhd));

  CHECK(trimMs >= 0.0);
  CHECK(preRss > 0.0);
  CHECK(postRss > 0.0);
  CHECK(peakRss >= postRss);
  CHECK(peakRss > 0.0);

#if POSTLOAD_TRIM_CHECK_MALLINFO2
  CHECK(uordblks > 0u);
#endif

  if(expectedMetrics != nullptr) {
    CHECK(std::fabs(trimMs - expectedMetrics->trimMs) <= 0.002);
    CHECK(std::fabs(peakRss - expectedMetrics->peakRssMb) <= 0.002);
    CHECK(std::fabs(preRss - expectedMetrics->preRssMb) <= 0.002);
    CHECK(std::fabs(postRss - expectedMetrics->postRssMb) <= 0.002);
    CHECK(uordblks == expectedMetrics->uordblksBytes);
    CHECK(hblkhd == expectedMetrics->hblkhdBytes);
    }
  }

struct FixedMallocLogCapture final {
  char   lines[16][256]{};
  size_t lengths[16]{};
  size_t count = 0;
  };

FixedMallocLogCapture* gFixedMallocCapture = nullptr;

// Must run first while single-threaded, before tempestLoadProbeEnabled() caches JIVAT_LOADPROBE
// and before CommandLine/Resources/Gothic are constructed.
void testLoadProbeMallocForkSubtest() {
  const pid_t pid = ::fork();
  CHECK(pid >= 0);
  if(pid < 0)
    return;

  if(pid == 0) {
    ::setenv("JIVAT_LOADPROBE", "1", 1);

    RetainedBuffers retained(size_t(40) * 1024u * 1024u);
    bool childOk = (retained.large != nullptr);

    FixedMallocLogCapture capture;
    gFixedMallocCapture = &capture;
    Tempest::Log::setOutputCallback([](Tempest::Log::Mode mode, const char* text) {
      if(gFixedMallocCapture == nullptr || text == nullptr || mode != Tempest::Log::Info)
        return;
      const std::string_view sv(text);
      if(sv.rfind("[loadprobe-malloc]", 0) != 0)
        return;
      if(gFixedMallocCapture->count < 16u) {
        const size_t n = std::min<size_t>(sv.size(), 255u);
        std::memcpy(gFixedMallocCapture->lines[gFixedMallocCapture->count], sv.data(), n);
        gFixedMallocCapture->lines[gFixedMallocCapture->count][n] = '\0';
        gFixedMallocCapture->lengths[gFixedMallocCapture->count] = sv.size();
        ++gFixedMallocCapture->count;
        }
      });

    Tempest::Log::i("loadprobe_child_warmup");
    capture.count = 0;

    const auto   beforeMb   = LoadProbe::mallocBytes();
    const double beforePeak = LoadProbe::peakRssMb();
    LoadProbe::mark("session_end");
    const auto   afterMb    = LoadProbe::mallocBytes();
    const double afterPeak  = LoadProbe::peakRssMb();

    Tempest::Log::setOutputCallback({});
    gFixedMallocCapture = nullptr;

    auto requireChild = [&](bool cond, const char* msg) {
      if(!cond) {
        std::fprintf(stderr, "FAIL [loadprobe child]: %s\n", msg);
        childOk = false;
        }
      };

    requireChild(capture.count == 1u, "expected exactly 1 [loadprobe-malloc] line");
    if(capture.count >= 1u) {
      requireChild(capture.lengths[0] < 255u, "[loadprobe-malloc] line >= 255 bytes");
      const std::string_view line(capture.lines[0], std::min<size_t>(capture.lengths[0], 255u));
      requireChild(line.find("stage=session_end") != std::string_view::npos, "missing stage=session_end");
      requireChild(line.find("malloc_in_use_mb=") != std::string_view::npos, "missing malloc_in_use_mb=");
      requireChild(line.find("malloc_allocated_mb=") != std::string_view::npos, "missing malloc_allocated_mb=");
      requireChild(line.find("uordblks_bytes=") != std::string_view::npos, "missing uordblks_bytes=");
      requireChild(line.find("hblkhd_bytes=") != std::string_view::npos, "missing hblkhd_bytes=");
      requireChild(line.find("peak_rss_mb=") != std::string_view::npos, "missing peak_rss_mb=");

      double   inUseMb  = -1.0;
      double   allocMb  = -1.0;
      uint64_t uordblks = 0;
      uint64_t hblkhd   = 0;
      double   peakRss  = -1.0;

      requireChild(parseDoubleField(line, "malloc_in_use_mb=", inUseMb), "parse malloc_in_use_mb");
      requireChild(parseDoubleField(line, "malloc_allocated_mb=", allocMb), "parse malloc_allocated_mb");
      requireChild(parseUint64Field(line, "uordblks_bytes=", uordblks), "parse uordblks_bytes");
      requireChild(parseUint64Field(line, "hblkhd_bytes=", hblkhd), "parse hblkhd_bytes");
      requireChild(parseDoubleField(line, "peak_rss_mb=", peakRss), "parse peak_rss_mb");

      const size_t minInUse = std::min(beforeMb.inUse, afterMb.inUse);
      const size_t maxInUse = std::max(beforeMb.inUse, afterMb.inUse);
      requireChild(uordblks >= minInUse && uordblks <= maxInUse, "uordblks_bytes mismatch vs LoadProbe::mallocBytes()");
      requireChild(hblkhd == beforeMb.mmapBytes && hblkhd == afterMb.mmapBytes,
                   "hblkhd_bytes mismatch vs LoadProbe::mallocBytes()");
      requireChild(peakRss >= beforePeak - 0.002 && peakRss <= afterPeak + 0.002,
                   "peak_rss_mb mismatch vs LoadProbe::peakRssMb()");
      requireChild(std::fabs(inUseMb - static_cast<double>(uordblks) / 1048576.0) <= 0.002,
                   "malloc_in_use_mb inconsistent with uordblks_bytes");
      requireChild(allocMb >= inUseMb - 0.002, "malloc_allocated_mb < malloc_in_use_mb");

#if POSTLOAD_TRIM_CHECK_MALLINFO2
      requireChild(uordblks > 0u, "expected uordblks_bytes > 0");
      requireChild(hblkhd >= size_t(40) * 1024u * 1024u, "expected hblkhd_bytes >= 40 MiB");
      requireChild(peakRss > 0.0, "expected peak_rss_mb > 0");
#endif
      }

    std::fflush(stderr);
    ::_exit(childOk ? 0 : 1);
    }

  int status = 0;
  pid_t waited = -1;
  do {
    waited = ::waitpid(pid, &status, 0);
    } while(waited == -1 && errno == EINTR);
  CHECK(waited == pid);
  CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
  std::printf("PASS: [loadprobe-malloc] fork child subtest\n");
  }

void testPolicyAndEnvSwitches() {
  using LoadProbe::PostLoadTrimSkipReason;
  using LoadProbe::evaluatePostLoadTrimPolicy;
  using LoadProbe::postLoadMallocTrimEnabled;
  using LoadProbe::reclaimPostLoadMemory;

  ScopedEnvGuard jivatGuard("JIVAT_MALLOC_TRIM", nullptr);
  ScopedEnvGuard ogGuard("OPENGOTHIC_MALLOC_TRIM", nullptr);
  ScopedLogCapture capture;

  CHECK(postLoadMallocTrimEnabled());
  CHECK(evaluatePostLoadTrimPolicy({.isLoad = false, .succeeded = true,  .gameParity = true},  true)  == PostLoadTrimSkipReason::NotWorldLoad);
  CHECK(evaluatePostLoadTrimPolicy({.isLoad = false, .succeeded = false, .gameParity = false}, false) == PostLoadTrimSkipReason::NotWorldLoad);
  CHECK(evaluatePostLoadTrimPolicy({.isLoad = true,  .succeeded = false, .gameParity = true},  true)  == PostLoadTrimSkipReason::LoadFailed);
  CHECK(evaluatePostLoadTrimPolicy({.isLoad = true,  .succeeded = false, .gameParity = false}, false) == PostLoadTrimSkipReason::LoadFailed);
  CHECK(evaluatePostLoadTrimPolicy({.isLoad = true,  .succeeded = true,  .gameParity = false}, true)  == PostLoadTrimSkipReason::NonParity);
  CHECK(evaluatePostLoadTrimPolicy({.isLoad = true,  .succeeded = true,  .gameParity = true},  false) == PostLoadTrimSkipReason::UnsupportedPlatform);
  CHECK(evaluatePostLoadTrimPolicy({.isLoad = true,  .succeeded = true,  .gameParity = true},  true)  == PostLoadTrimSkipReason::None);

  {
    const auto r = reclaimPostLoadMemory({.isLoad = false, .succeeded = true, .gameParity = true});
    CHECK(!r.trimmed && r.skipReason == PostLoadTrimSkipReason::NotWorldLoad);
  }
  {
    const auto r = reclaimPostLoadMemory({.isLoad = true, .succeeded = false, .gameParity = true});
    CHECK(!r.trimmed && r.skipReason == PostLoadTrimSkipReason::LoadFailed);
  }
  {
    const auto r = reclaimPostLoadMemory({.isLoad = true, .succeeded = true, .gameParity = false});
    CHECK(!r.trimmed && r.skipReason == PostLoadTrimSkipReason::NonParity);
  }
  CHECK(capture.snapshot().empty());

  // OPENGOTHIC_MALLOC_TRIM=0 disables trim when JIVAT_MALLOC_TRIM is unset or empty.
  ogGuard.set("0");
  jivatGuard.set(nullptr);
  CHECK(!postLoadMallocTrimEnabled());
  CHECK(evaluatePostLoadTrimPolicy({.isLoad = true, .succeeded = true, .gameParity = true}, true) == PostLoadTrimSkipReason::DisabledByEnv);
  {
    const auto r = reclaimPostLoadMemory({.isLoad = true, .succeeded = true, .gameParity = true});
    CHECK(!r.trimmed && r.skipReason == PostLoadTrimSkipReason::DisabledByEnv);
  }

  jivatGuard.set("");
  CHECK(!postLoadMallocTrimEnabled());
  CHECK(evaluatePostLoadTrimPolicy({.isLoad = true, .succeeded = true, .gameParity = true}, true) == PostLoadTrimSkipReason::DisabledByEnv);
  {
    const auto r = reclaimPostLoadMemory({.isLoad = true, .succeeded = true, .gameParity = true});
    CHECK(!r.trimmed && r.skipReason == PostLoadTrimSkipReason::DisabledByEnv);
  }

  // JIVAT_MALLOC_TRIM=0 disables trim regardless of OPENGOTHIC_MALLOC_TRIM.
  ogGuard.set(nullptr);
  jivatGuard.set("0");
  CHECK(!postLoadMallocTrimEnabled());
  CHECK(evaluatePostLoadTrimPolicy({.isLoad = true, .succeeded = true, .gameParity = true}, true) == PostLoadTrimSkipReason::DisabledByEnv);
  {
    const auto r = reclaimPostLoadMemory({.isLoad = true, .succeeded = true, .gameParity = true});
    CHECK(!r.trimmed && r.skipReason == PostLoadTrimSkipReason::DisabledByEnv);
  }

  ogGuard.set("1");
  CHECK(!postLoadMallocTrimEnabled());
  CHECK(evaluatePostLoadTrimPolicy({.isLoad = true, .succeeded = true, .gameParity = true}, true) == PostLoadTrimSkipReason::DisabledByEnv);

  // JIVAT_MALLOC_TRIM=1 overrides OPENGOTHIC_MALLOC_TRIM=0.
  ogGuard.set("0");
  jivatGuard.set("1");
  CHECK(postLoadMallocTrimEnabled());
  CHECK(evaluatePostLoadTrimPolicy({.isLoad = true, .succeeded = true, .gameParity = true}, true) == PostLoadTrimSkipReason::None);
  CHECK(evaluatePostLoadTrimPolicy({.isLoad = true, .succeeded = true, .gameParity = true}, false) == PostLoadTrimSkipReason::UnsupportedPlatform);

  CHECK(capture.snapshot().empty());
  std::printf("PASS: Policy gate and env switches\n");
  }

void testDiagnosticsAndMetricSeparation() {
  ScopedEnvGuard jivatGuard("JIVAT_MALLOC_TRIM", nullptr);
  ScopedEnvGuard ogGuard("OPENGOTHIC_MALLOC_TRIM", nullptr);
  ScopedLogCapture capture;

  RetainedBuffers retained(size_t(40) * 1024u * 1024u);
  CHECK(retained.large != nullptr);

  const auto result = LoadProbe::reclaimPostLoadMemory({.isLoad = true, .succeeded = true, .gameParity = true});

#if defined(__GLIBC__)
  CHECK(result.trimmed);
  CHECK(result.skipReason == LoadProbe::PostLoadTrimSkipReason::None);
  CHECK(result.metrics.trimMs >= 0.0);
  CHECK(result.metrics.preRssMb > 0.0);
  CHECK(result.metrics.postRssMb > 0.0);
  CHECK(result.metrics.peakRssMb >= result.metrics.postRssMb);
  CHECK(result.metrics.peakRssMb > 0.0);
#if POSTLOAD_TRIM_CHECK_MALLINFO2
  CHECK(result.metrics.uordblksBytes > 0u);
  CHECK(result.metrics.hblkhdBytes >= size_t(40) * 1024u * 1024u);
#endif
  const auto lines = capture.snapshot();
  CHECK(lines.size() == 1u);
  if(!lines.empty()) {
    CHECK(lines[0].mode == Tempest::Log::Info);
    verifyTrimLogLine(lines[0].text, &result.metrics);
    }
#else
  CHECK(!result.trimmed);
  CHECK(result.skipReason == LoadProbe::PostLoadTrimSkipReason::UnsupportedPlatform);
  CHECK(capture.snapshot().empty());
#endif

  std::printf("PASS: Post-load trim diagnostics & metric separation\n");
  }

void prepareStandaloneEmptyGame(const fs::path& repoRoot, const fs::path& outDir) {
  std::error_code ec;
  fs::remove_all(outDir, ec);
  fs::create_directories(outDir);
  fs::copy(repoRoot / "mods" / "examples" / "empty_game", outDir,
           fs::copy_options::recursive | fs::copy_options::overwrite_existing);

  const fs::path worldDir = outDir / "content" / "worlds" / "meadow";
  const auto mesh = buildMeadowMesh();
  const auto manifest = writeWorldChunks(mesh, WorldChunkSource{"MEADOW.ZEN", 0, 0}, worldDir, 6400);
  if(manifest.chunks.empty())
    throw std::runtime_error("writeWorldChunks produced zero chunks");
  }

void testGothicFinishLoadingLifecycle(const fs::path& repoRoot, const fs::path& tmpDir) {
  prepareStandaloneEmptyGame(repoRoot, tmpDir);

  ScopedEnvGuard gMods("JIVAT_MODS", nullptr);
  ScopedEnvGuard gModsDis("JIVAT_MODS_DISABLED", nullptr);
  ScopedEnvGuard gBase("JIVAT_BASE", nullptr);
  ScopedEnvGuard gGame("JIVAT_GAME", nullptr);
  ScopedEnvGuard gCore("JIVAT_ENGINE_CORE", nullptr);
  ScopedEnvGuard gContent("JIVAT_CONTENT", "");
  ScopedEnvGuard gBaseStore("JIVAT_BASE_STORE", "");
  ScopedEnvGuard gJivatTrim("JIVAT_MALLOC_TRIM", nullptr);
  ScopedEnvGuard gOgTrim("OPENGOTHIC_MALLOC_TRIM", nullptr);

  const std::string gameArg = tmpDir.string();
  const std::string coreArg = (repoRoot / "assets" / "engine-core").string();
  const char* argv[] = {
    "gothic-postload-trim-contract",
    "--game", gameArg.c_str(),
    "--engine-core", coreArg.c_str(),
    "-nomenu",
    "-nointro",
  };

  CommandLine cmd(int(sizeof(argv) / sizeof(argv[0])), argv);
  CHECK(cmd.isStandaloneGame());

  Resources resources;
  Gothic    gothic;
  GameMusic music;
  gothic.isNpcInDialogFn = [](const Npc*) { return false; };
  gothic.setupGlobalScripts();

  CHECK(gothic.isStandaloneGame());
  CHECK(Resources::hasWorld("meadow.zen"));

  ScopedLogCapture capture;

  auto waitForAsyncLoad = [&gothic]() {
    while(gothic.checkLoading() == Gothic::LoadState::Loading ||
          gothic.checkLoading() == Gothic::LoadState::Saving)
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
    };

  auto loadMeadowSession = [&](std::unique_ptr<GameSession>&&) -> std::unique_ptr<GameSession> {
    return gothic.createRpgSession("meadow.zen");
    };

  // 1. Valid world load with gameParity=true and trim enabled -> trims once and emits 1 log line.
  {
    capture.clear();
    gothic.startLoad("", loadMeadowSession);
    waitForAsyncLoad();
    CHECK(gothic.checkLoading() == Gothic::LoadState::Finalize);
    CHECK(gothic.finishLoading(true));
    CHECK(gothic.gameSession() != nullptr);
    const auto lines = capture.trimLines();
#if defined(__GLIBC__)
    CHECK(lines.size() == 1u);
    if(!lines.empty()) {
      CHECK(lines[0].mode == Tempest::Log::Info);
      verifyTrimLogLine(lines[0].text, nullptr);
      }
#else
    CHECK(lines.empty());
#endif
  }

  // 2. Valid world load with OPENGOTHIC_MALLOC_TRIM=0 -> succeeds, 0 trim log lines.
  {
    ScopedEnvGuard ogDisable("OPENGOTHIC_MALLOC_TRIM", "0");
    capture.clear();
    gothic.startLoad("", loadMeadowSession);
    waitForAsyncLoad();
    CHECK(gothic.finishLoading(true));
    CHECK(gothic.gameSession() != nullptr);
    CHECK(capture.trimLines().empty());
  }

  // 3. Valid world load with JIVAT_MALLOC_TRIM=0 -> succeeds, 0 trim log lines.
  {
    ScopedEnvGuard jivatDisable("JIVAT_MALLOC_TRIM", "0");
    capture.clear();
    gothic.startLoad("", loadMeadowSession);
    waitForAsyncLoad();
    CHECK(gothic.finishLoading(true));
    CHECK(gothic.gameSession() != nullptr);
    CHECK(capture.trimLines().empty());
  }

  // 4. Valid world load with finishLoading(false) (non-parity) -> succeeds, 0 trim log lines.
  {
    capture.clear();
    gothic.startLoad("", loadMeadowSession);
    waitForAsyncLoad();
    CHECK(gothic.finishLoading(false));
    CHECK(gothic.gameSession() != nullptr);
    CHECK(capture.trimLines().empty());
  }

  // 5. startSave returning passed-in GameSession -> succeeds, preserves session, 0 trim log lines.
  {
    capture.clear();
    gothic.startSave(Tempest::Texture2d{}, [](std::unique_ptr<GameSession>&& s) -> std::unique_ptr<GameSession> {
      return std::move(s);
      });
    waitForAsyncLoad();
    CHECK(gothic.checkLoading() == Gothic::LoadState::Finalize);
    CHECK(gothic.finishLoading(true));
    CHECK(gothic.gameSession() != nullptr);
    CHECK(capture.trimLines().empty());
  }

  // 6a. Failed startLoad returning nullptr -> finishLoading(true) returns true, 0 trim log lines.
  {
    capture.clear();
    gothic.startLoad("", [](std::unique_ptr<GameSession>&&) -> std::unique_ptr<GameSession> {
      return nullptr;
      });
    waitForAsyncLoad();
    CHECK(gothic.checkLoading() == Gothic::LoadState::Finalize);
    CHECK(gothic.finishLoading(true));
    CHECK(gothic.gameSession() == nullptr);
    CHECK(capture.trimLines().empty());
  }

  // 6b. Failed startLoad throwing std::runtime_error -> finishLoading(true) returns true, 0 trim log lines.
  {
    capture.clear();
    gothic.startLoad("", [](std::unique_ptr<GameSession>&&) -> std::unique_ptr<GameSession> {
      throw std::runtime_error("synthetic load failure");
      });
    waitForAsyncLoad();
    CHECK(gothic.checkLoading() == Gothic::LoadState::FailedLoad);
    CHECK(gothic.finishLoading(true));
    CHECK(gothic.gameSession() == nullptr);
    CHECK(capture.trimLines().empty());
  }

  gothic.clearGame().reset();
  std::printf("PASS: Gothic::finishLoading lifecycle\n");
  }

} // namespace

int main() {
  ScopedEnvGuard clearMods("JIVAT_MODS", nullptr);
  ScopedEnvGuard clearModsDisabled("JIVAT_MODS_DISABLED", nullptr);

  const fs::path repoRoot(MODKIT_REPO_ROOT);
  const ScopedTempDir tmpDir(fs::temp_directory_path() /
                             ("gothic_postload_trim_contract_" + std::to_string(::getpid())));

  try {
    // Run the forked JIVAT_LOADPROBE=1 child subtest first, while single-threaded and before
    // tempestLoadProbeEnabled() caches JIVAT_LOADPROBE or Gothic/Resources are initialized.
    testLoadProbeMallocForkSubtest();
    testPolicyAndEnvSwitches();
    testDiagnosticsAndMetricSeparation();
    testGothicFinishLoadingLifecycle(repoRoot, tmpDir.path());
    }
  catch(const std::exception& ex) {
    std::fprintf(stderr, "UNCAUGHT EXCEPTION: %s\n", ex.what());
    ++failCount;
    }

  if(failCount != 0) {
    std::fprintf(stderr, "gothic-postload-trim-contract: %d failure(s)\n", failCount);
    return 1;
    }
  std::printf("gothic-postload-trim-contract: ALL PASSED\n");
  return 0;
  }
