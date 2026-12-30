// Standalone contract test & single-core microbenchmark for SocNet (.socnet v2),
// Observation Encoder v2, C2/C4 policies, zero-allocation hot paths, and strict privacy/causality.
// Links ONLY society-core + smallnet.cpp + socnet.cpp — zero Jivat/Tempest/Jolt/Vulkan deps.

#include "nets/smallnet.h"
#include "nets/socnet.h"
#include "society/core.h"
#include "society/journal.h"
#include "society/society.h"

#include <rapidjson/document.h>
#include <rapidjson/error/en.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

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
#include <iomanip>
#include <iostream>
#include <limits>
#include <new>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#if defined(__linux__)
#include <sched.h>
#endif

#if defined(_WIN32)
#include <malloc.h>
#endif

#if defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define GOTHIC_SOCIETY_POLICY_HAS_ASAN 1
#  endif
#endif
#if !defined(GOTHIC_SOCIETY_POLICY_HAS_ASAN) && defined(__SANITIZE_ADDRESS__)
#  define GOTHIC_SOCIETY_POLICY_HAS_ASAN 1
#endif
#if !defined(GOTHIC_SOCIETY_POLICY_HAS_ASAN)
#  define GOTHIC_SOCIETY_POLICY_HAS_ASAN 0
#endif

namespace {

constexpr bool kCanCountAllocs = (GOTHIC_SOCIETY_POLICY_HAS_ASAN == 0);

#if !GOTHIC_SOCIETY_POLICY_HAS_ASAN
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
    g_allocTracker.bytes += static_cast<uint64_t>(size);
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
    g_allocTracker.bytes += static_cast<uint64_t>(size);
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

#if !GOTHIC_SOCIETY_POLICY_HAS_ASAN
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

void require(bool condition, const std::string& message) {
  if(!condition)
    throw std::runtime_error("society_policy_contract: " + message);
  }

int oneCpu() {
#if defined(__linux__)
  cpu_set_t allowed;
  CPU_ZERO(&allowed);
  require(sched_getaffinity(0, sizeof(allowed), &allowed) == 0, "cannot read benchmark CPU affinity");
  for(int cpu = 0; cpu < CPU_SETSIZE; ++cpu) {
    if(!CPU_ISSET(cpu, &allowed))
      continue;
    cpu_set_t selected;
    CPU_ZERO(&selected);
    CPU_SET(cpu, &selected);
    require(sched_setaffinity(0, sizeof(selected), &selected) == 0, "cannot pin benchmark to one CPU");
    return cpu;
    }
  throw std::runtime_error("society_policy_contract: benchmark has no available CPU");
#else
  return -1;
#endif
  }

std::string readCpuModel() {
#if defined(__linux__)
  std::ifstream cpuinfo("/proc/cpuinfo");
  std::string line;
  while(std::getline(cpuinfo, line)) {
    if(line.rfind("model name", 0) == 0) {
      const size_t colon = line.find(':');
      if(colon != std::string::npos) {
        std::string val = line.substr(colon + 1);
        const size_t first = val.find_first_not_of(" \t\r\n");
        const size_t last  = val.find_last_not_of(" \t\r\n");
        if(first != std::string::npos)
          return val.substr(first, last - first + 1);
        }
      }
    }
#endif
  return "unknown";
  }

double percentile(const std::vector<double>& sorted, double fraction) {
  const size_t idx = std::min(sorted.size() - 1, size_t(std::ceil(double(sorted.size()) * fraction)) - 1);
  return sorted[idx];
  }

std::string readTextFile(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  require(bool(in), "cannot open file: " + path.string());
  std::ostringstream ss;
  ss << in.rdbuf();
  require(bool(in) || in.eof(), "cannot read file: " + path.string());
  return ss.str();
  }

const rapidjson::Value& jsonField(const rapidjson::Value& obj, const char* name) {
  require(obj.IsObject() && obj.HasMember(name), std::string("missing JSON field: ") + name);
  return obj[name];
  }

bool sameBits(const std::vector<float>& a, const std::vector<float>& b) {
  if(a.size() != b.size())
    return false;
  for(size_t i = 0; i < a.size(); ++i) {
    if(std::bit_cast<uint32_t>(a[i]) != std::bit_cast<uint32_t>(b[i]))
      return false;
    }
  return true;
  }

struct TempDirGuard final {
  fs::path dir;
  explicit TempDirGuard(std::string_view tag) {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    dir = fs::temp_directory_path() / ("gothic-socnet-contract-" + std::string(tag) + "-" + std::to_string(stamp));
    fs::create_directories(dir);
    }
  ~TempDirGuard() {
    std::error_code ec;
    fs::remove_all(dir, ec);
    }
  };

void writeSyntheticSocnetV2(const fs::path& path, const Society::FeatureLayout& layout,
                            size_t rnnDim = 64, uint64_t seed = 2651) {
  constexpr size_t D = 64;
  require(rnnDim == 64 || rnnDim == 128, "invalid rnnDim for synthetic socnet");
  const size_t fSc = layout.selfDim + layout.ctxDim;
  const size_t fP  = layout.personaDim;
  const size_t fO  = layout.options.size();

  struct TensorDesc {
    std::string         name;
    std::vector<size_t> shape;
    };
  std::vector<TensorDesc> specs;
  if(fP > 0) {
    specs.push_back({"film.weight", {2 * D, fP}});
    specs.push_back({"film.bias", {2 * D}});
    }
  specs.push_back({"self_in.weight", {D, fSc}});
  specs.push_back({"self_in.bias", {D}});
  specs.push_back({"self_hid.weight", {D, D}});
  specs.push_back({"self_hid.bias", {D}});
  specs.push_back({"self_ln.weight", {D}});
  specs.push_back({"self_ln.bias", {D}});
  specs.push_back({"mingru_z.weight", {rnnDim, D}});
  specs.push_back({"mingru_z.bias", {rnnDim}});
  specs.push_back({"mingru_h.weight", {rnnDim, D}});
  specs.push_back({"mingru_h.bias", {rnnDim}});
  specs.push_back({"mingru_proj.weight", {D, rnnDim}});
  specs.push_back({"mingru_proj.bias", {D}});
  specs.push_back({"opt_enc.weight", {D, fO}});
  specs.push_back({"opt_enc.bias", {D}});
  specs.push_back({"pool_q.weight", {D, D}});
  specs.push_back({"pool_q.bias", {D}});
  specs.push_back({"set_fuse.weight", {D, 2 * D}});
  specs.push_back({"set_fuse.bias", {D}});
  specs.push_back({"opt_key.weight", {D, D}});
  specs.push_back({"opt_key.bias", {D}});

  uint64_t rng = seed ^ 0x9e3779b97f4a7c15ull;
  const auto nextFloat = [&](float scale, float bias) {
    rng += 0x9e3779b97f4a7c15ull;
    uint64_t z = rng;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    z ^= (z >> 31);
    const double u = double(z & 0xFFFFFFu) / double(0x1000000u) * 2.0 - 1.0;
    return float(u * double(scale)) + bias;
    };

  std::vector<uint8_t> payload;
  rapidjson::StringBuffer sb;
  rapidjson::Writer<rapidjson::StringBuffer> w(sb);
  w.StartObject();
  w.Key("format"); w.String("gothic-society-net");
  w.Key("version"); w.Uint(2);
  w.Key("architecture"); w.String("film-setpointer-mingru");
  w.Key("byte_order"); w.String("little");
  w.Key("offset_origin"); w.String("first byte after JSON header newline");
  w.Key("checkpoint_sha256"); w.String(std::string(64, 'a').c_str());
  w.Key("feature_version"); w.Uint(Society::FeatureVersion);
  w.Key("menu_size"); w.Uint(uint32_t(layout.stride));
  w.Key("self_dim"); w.Uint(uint32_t(layout.selfDim));
  w.Key("ctx_dim"); w.Uint(uint32_t(layout.ctxDim));
  w.Key("persona_dim"); w.Uint(uint32_t(layout.personaDim));
  w.Key("option_dim"); w.Uint(uint32_t(layout.options.size()));
  w.Key("model_dim"); w.Uint(uint32_t(D));
  w.Key("rnn_dim"); w.Uint(uint32_t(rnnDim));
  w.Key("own_feature_names");
  w.StartArray();
  for(const auto& s : layout.own)
    w.String(s.c_str());
  w.EndArray();
  w.Key("option_feature_names");
  w.StartArray();
  for(const auto& s : layout.options)
    w.String(s.c_str());
  w.EndArray();

  size_t offset = 0;
  w.Key("tensors");
  w.StartArray();
  for(const auto& spec : specs) {
    size_t count = 1;
    for(size_t dim : spec.shape)
      count *= dim;
    const size_t nbytes = count * sizeof(float);
    w.StartObject();
    w.Key("name"); w.String(spec.name.c_str());
    w.Key("shape");
    w.StartArray();
    for(size_t dim : spec.shape)
      w.Uint64(uint64_t(dim));
    w.EndArray();
    w.Key("dtype"); w.String("float32");
    w.Key("offset"); w.Uint64(uint64_t(offset));
    w.Key("nbytes"); w.Uint64(uint64_t(nbytes));
    w.EndObject();
    offset += nbytes;

    for(size_t i = 0; i < count; ++i) {
      float val = 0.0f;
      if(spec.name == "self_ln.weight")
        val = 1.0f;
      else if(spec.name == "self_ln.bias")
        val = 0.0f;
      else if(spec.name == "mingru_z.bias")
        val = 1.2f;
      else if(spec.name == "mingru_h.bias")
        val = (i % 2 == 0) ? 2.6f : -2.4f; // drives |h| > 1.0
      else if(spec.name.ends_with(".bias"))
        val = nextFloat(0.10f, 0.0f);
      else
        val = nextFloat(0.14f, 0.0f);
      const uint32_t bits = std::bit_cast<uint32_t>(val);
      payload.push_back(uint8_t(bits & 0xFFu));
      payload.push_back(uint8_t((bits >> 8) & 0xFFu));
      payload.push_back(uint8_t((bits >> 16) & 0xFFu));
      payload.push_back(uint8_t((bits >> 24) & 0xFFu));
      }
    }
  w.EndArray();
  w.Key("data_nbytes"); w.Uint64(uint64_t(offset));
  w.EndObject();

  std::ofstream out(path, std::ios::binary);
  require(bool(out), "cannot write synthetic socnet: " + path.string());
  out.write(sb.GetString(), std::streamsize(sb.GetSize()));
  out.put('\n');
  out.write(reinterpret_cast<const char*>(payload.data()), std::streamsize(payload.size()));
  require(bool(out), "failed writing synthetic socnet: " + path.string());
  }

// --- C1 Parity & C3 Single-Core Benchmark -------------------------------------------------------------

void runFixtureParityAndBenchmark(const fs::path& fixtureDir, bool benchmark) {
  int pinnedCpu = -1;
  std::string cpuModel;
  if(benchmark) {
    pinnedCpu = oneCpu();
    cpuModel  = readCpuModel();
    }

  for(const size_t rnnDim : {size_t(64), size_t(128)}) {
    const fs::path modelPath  = fixtureDir / ("model_" + std::to_string(rnnDim) + ".socnet");
    const fs::path goldenPath = fixtureDir / ("golden_" + std::to_string(rnnDim) + ".json");
    require(fs::is_regular_file(modelPath), "missing fixture model: " + modelPath.string());
    require(fs::is_regular_file(goldenPath), "missing fixture golden: " + goldenPath.string());

    const SmallNet::SocNet net(modelPath);
    require(net.featureVersion() == Society::FeatureVersion, "fixture featureVersion mismatch");
    require(net.modelDim() == 64, "fixture modelDim mismatch");
    require(net.rnnDim() == rnnDim, "fixture rnnDim mismatch");
    require(net.menuSize() == 32, "fixture menuSize mismatch");

    const std::string goldenText = readTextFile(goldenPath);
    rapidjson::Document doc;
    doc.Parse<rapidjson::kParseFullPrecisionFlag | rapidjson::kParseValidateEncodingFlag>(
      goldenText.data(), goldenText.size());
    require(!doc.HasParseError() && doc.IsObject(),
            "golden JSON parse error: " + std::string(rapidjson::GetParseError_En(doc.GetParseError())));
    require(jsonField(doc, "rnn_dim").GetUint64() == rnnDim, "golden rnn_dim mismatch");
    const auto& stepsVal = jsonField(doc, "steps");
    require(stepsVal.IsArray() && stepsVal.Size() >= 240, "golden must have >= 240 steps");

    const size_t menu   = net.menuSize();
    const size_t ownDim = net.ownDim();
    const size_t optDim = net.optionDim();
    SmallNet::SocNet::Workspace ws;
    std::vector<std::vector<float>> hiddenByActor;
    std::vector<float> ownBuf(ownDim);
    std::vector<float> optBuf(menu * optDim);
    std::vector<uint8_t> maskBuf(menu);
    std::vector<float> cppLogits(menu);

    bool haveBenchSample = false;
    std::vector<float> benchOwn;
    std::vector<float> benchOptions;
    std::vector<uint8_t> benchMask;

    size_t stepCount = 0;
    size_t differing = 0;
    size_t nearTies  = 0;
    double maxLogitDiff  = 0.0;
    double maxHiddenDiff = 0.0;
    double maxAbsHidden  = 0.0;

    for(rapidjson::SizeType sIdx = 0; sIdx < stepsVal.Size(); ++sIdx) {
      const auto& st = stepsVal[sIdx];
      const size_t actor = size_t(jsonField(st, "actor").GetUint64());
      const bool   reset = jsonField(st, "reset").GetBool();
      if(actor >= hiddenByActor.size())
        hiddenByActor.resize(actor + 1);
      auto& hidden = hiddenByActor[actor];
      if(hidden.size() != rnnDim || reset)
        hidden.assign(rnnDim, 0.0f);

      const auto& ownArr = jsonField(st, "own");
      require(ownArr.IsArray() && ownArr.Size() == ownDim, "golden own size mismatch");
      for(size_t i = 0; i < ownDim; ++i)
        ownBuf[i] = float(ownArr[rapidjson::SizeType(i)].GetDouble());

      const auto& optArr = jsonField(st, "options");
      require(optArr.IsArray() && optArr.Size() == menu, "golden options row count mismatch");
      for(size_t j = 0; j < menu; ++j) {
        const auto& row = optArr[rapidjson::SizeType(j)];
        require(row.IsArray() && row.Size() == optDim, "golden options col count mismatch");
        for(size_t c = 0; c < optDim; ++c)
          optBuf[j * optDim + c] = float(row[rapidjson::SizeType(c)].GetDouble());
        }

      const auto& maskArr = jsonField(st, "mask");
      require(maskArr.IsArray() && maskArr.Size() == menu, "golden mask size mismatch");
      size_t kValid = 0;
      for(size_t j = 0; j < menu; ++j) {
        const uint8_t m = uint8_t(maskArr[rapidjson::SizeType(j)].GetUint());
        maskBuf[j] = m;
        if(m != 0)
          ++kValid;
        }
      if(!haveBenchSample && kValid == 16) {
        benchOwn     = ownBuf;
        benchOptions = optBuf;
        benchMask    = maskBuf;
        haveBenchSample = true;
        }

      const uint16_t cppChoice = net.evaluate(
        ownBuf.data(), optBuf.data(), maskBuf.data(), hidden.data(), ws, cppLogits.data());

      // On the first step with masked-out slots, confirm NaN/Inf in invalid slots cannot alter C++ output.
      if(sIdx == 0 && kValid < menu) {
        std::vector<float> hCopy = hiddenByActor[actor]; // note: already mutated; test with a fresh zero/copied state
        std::fill(hCopy.begin(), hCopy.end(), 0.25f);
        std::vector<float> hPoison = hCopy;
        std::vector<float> cleanLogits(menu), poisonLogits(menu);
        std::vector<float> poisonOpt = optBuf;
        for(size_t j = 0; j < menu; ++j) {
          if(maskBuf[j] == 0) {
            poisonOpt[j * optDim + 0] = std::numeric_limits<float>::quiet_NaN();
            poisonOpt[j * optDim + 1] = std::numeric_limits<float>::infinity();
            }
          }
        const uint16_t c0 = net.evaluate(ownBuf.data(), optBuf.data(), maskBuf.data(), hCopy.data(), ws, cleanLogits.data());
        const uint16_t c1 = net.evaluate(ownBuf.data(), poisonOpt.data(), maskBuf.data(), hPoison.data(), ws, poisonLogits.data());
        require(c0 == c1 && sameBits(cleanLogits, poisonLogits) && sameBits(hCopy, hPoison),
                "SocNet::evaluate leaked NaN/Inf from masked-out option slots");
        }

      const auto& expLogits = jsonField(st, "expected_logits");
      require(expLogits.IsArray() && expLogits.Size() == menu, "golden expected_logits size mismatch");
      for(size_t j = 0; j < menu; ++j) {
        const auto& v = expLogits[rapidjson::SizeType(j)];
        if(maskBuf[j] != 0) {
          require(v.IsNumber() && std::isfinite(cppLogits[j]), "nonfinite or missing valid logit");
          maxLogitDiff = std::max(maxLogitDiff, std::abs(double(cppLogits[j]) - v.GetDouble()));
          } else {
          require(v.IsNull() && cppLogits[j] == -std::numeric_limits<float>::infinity(),
                  "masked-out logit must be -inf in C++ and null in golden");
          }
        }

      const auto& expHidden = jsonField(st, "expected_hidden");
      require(expHidden.IsArray() && expHidden.Size() == rnnDim, "golden expected_hidden size mismatch");
      for(size_t i = 0; i < rnnDim; ++i) {
        const double eh = expHidden[rapidjson::SizeType(i)].GetDouble();
        maxHiddenDiff = std::max(maxHiddenDiff, std::abs(double(hidden[i]) - eh));
        maxAbsHidden  = std::max(maxAbsHidden, std::abs(double(hidden[i])));
        }

      const uint16_t goldenChoice = uint16_t(jsonField(st, "expected_choice").GetUint());
      require(maskBuf[cppChoice] != 0, "C++ SocNet chose a masked-out action");
      if(cppChoice != goldenChoice) {
        ++differing;
        const float margin = std::abs(cppLogits[cppChoice] - cppLogits[goldenChoice]);
        if(margin < 1e-6f)
          ++nearTies;
        }
      ++stepCount;
      }

    const double argmaxMatch = double(stepCount - differing) / double(stepCount);
    std::cout << std::setprecision(10)
              << "{\"parity\":\"socnet_v2\",\"rnn_dim\":" << rnnDim
              << ",\"steps\":" << stepCount
              << ",\"max_logits_error\":" << maxLogitDiff
              << ",\"max_hidden_error\":" << maxHiddenDiff
              << ",\"max_abs_hidden\":" << maxAbsHidden
              << ",\"argmax_match\":" << argmaxMatch
              << ",\"differing\":" << differing
              << ",\"near_ties\":" << nearTies
              << ",\"simd\":\"" << SmallNet::simdBackendName() << "\"}\n";

    require(stepCount >= 240, "expected >= 240 parity steps");
    require(maxAbsHidden > 1.0, "parity fixture must exercise |hidden| > 1.0");
    require(maxLogitDiff < 1e-5, "C++ vs golden max_logits_error >= 1e-5");
    require(maxHiddenDiff < 1e-5, "C++ vs golden max_hidden_error >= 1e-5");
    require(argmaxMatch >= 0.9999, "C++ vs golden argmax_match < 99.99%");
    require(differing == nearTies, "C++ vs golden argmax mismatch outside <1e-6 tie");

    // Negative error checks on SocNet::evaluate
    {
      std::vector<uint8_t> zeroMask(menu, 0);
      std::vector<float> hTmp(rnnDim, 0.0f);
      bool threwMask = false;
      try {
        (void)net.evaluate(ownBuf.data(), optBuf.data(), zeroMask.data(), hTmp.data(), ws, cppLogits.data());
        } catch(const std::invalid_argument&) {
        threwMask = true;
        }
      require(threwMask, "SocNet::evaluate must throw std::invalid_argument on all-zero mask");

      bool threwNull = false;
      try {
        (void)net.evaluate(nullptr, optBuf.data(), maskBuf.data(), hTmp.data(), ws, nullptr);
        } catch(const std::invalid_argument&) {
        threwNull = true;
        }
      require(threwNull, "SocNet::evaluate must throw std::invalid_argument on null buffer");
    }

    if(benchmark) {
      require(haveBenchSample, "fixture missing K_valid == 16 step for benchmark");
      constexpr size_t kWarmup   = 200;
      constexpr size_t kMeasured = 2000;
      std::vector<float> benchHidden(rnnDim, 0.0f);
      std::vector<float> benchLogits(menu, 0.0f);

      for(size_t i = 0; i < kWarmup; ++i)
        (void)net.evaluate(benchOwn.data(), benchOptions.data(), benchMask.data(),
                           benchHidden.data(), ws, benchLogits.data());

      std::vector<double> timings;
      timings.reserve(kMeasured);
      for(size_t i = 0; i < kMeasured; ++i) {
        const auto t0 = std::chrono::steady_clock::now();
        const uint16_t pick = net.evaluate(benchOwn.data(), benchOptions.data(), benchMask.data(),
                                           benchHidden.data(), ws, benchLogits.data());
        const auto t1 = std::chrono::steady_clock::now();
        if(pick >= menu)
          throw std::runtime_error("unreachable");
        timings.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
        }
      for(float hv : benchHidden)
        require(std::isfinite(hv), "nonfinite hidden state after benchmark");

      std::sort(timings.begin(), timings.end());
      const double p50 = percentile(timings, 0.50);
      const double p95 = percentile(timings, 0.95);
      const double p99 = percentile(timings, 0.99);
      std::cout << std::setprecision(6)
                << "{\"benchmark\":\"socpolicy\",\"rnn_dim\":" << rnnDim
                << ",\"k_valid\":16,\"samples\":" << kMeasured
                << ",\"threads\":1,\"cpu\":" << pinnedCpu
                << ",\"cpu_model\":\"" << cpuModel << "\""
                << ",\"simd\":\"" << SmallNet::simdBackendName() << "\""
                << ",\"p50_us\":" << p50
                << ",\"p95_us\":" << p95
                << ",\"p99_us\":" << p99 << "}\n";

      if(rnnDim == 64)
        require(p50 <= 18.0, "SocPolicy single-core p50 latency exceeded 18.0 us budget");
      }
    }
  }

// --- Synthetic Social World for C2 & C4 ---------------------------------------------------------------

const char* PolicyTestWorld = R"JSON({
  "format": "society-world",
  "version": 3,
  "world": "POLICY_TEST.ZEN",
  "data_fingerprint": "0000000000000000000000000000000000000000000000000000000000002651",
  "engine_commit": "test",
  "start": {"day": 0, "minute": 480},
  "clock": {"game_seconds_per_real_second": 14.5},
  "movement": {"walk_cm_per_s": 115.0, "run_cm_per_s": 345.0, "source": "synthetic"},
  "waypoints": [
    {"id": 0, "name": "WP_SQUARE",  "pos": [0.0, 0.0, 0.0],    "freepoint": false, "near_waypoint": null, "room": null},
    {"id": 1, "name": "WP_TAVERN",  "pos": [600.0, 0.0, 0.0],  "freepoint": false, "near_waypoint": null, "room": "TAVERN"},
    {"id": 2, "name": "WP_GATE",    "pos": [-600.0, 0.0, 0.0], "freepoint": false, "near_waypoint": null, "room": null},
    {"id": 3, "name": "WP_BARRACKS","pos": [-900.0, 0.0, 0.0], "freepoint": false, "near_waypoint": null, "room": "BARRACKS"},
    {"id": 4, "name": "WP_FIELD",   "pos": [0.0, 0.0, 800.0],  "freepoint": false, "near_waypoint": null, "room": null},
    {"id": 5, "name": "FP_SMALLTALK_01", "pos": [100.0, 0.0, 0.0],  "freepoint": true, "near_waypoint": 0, "room": null},
    {"id": 6, "name": "FP_CAMPFIRE_01",  "pos": [550.0, 0.0, 50.0], "freepoint": true, "near_waypoint": 1, "room": null}
  ],
  "rooms": [
    {"name": "BARRACKS", "owner_npc": null, "owner_guild": 2},
    {"name": "TAVERN",   "owner_npc": null, "owner_guild": null}
  ],
  "edges": [
    [0, 1, 600], [0, 2, 600], [0, 4, 800],
    [1, 0, 600],
    [2, 0, 600], [2, 3, 300],
    [3, 2, 300],
    [4, 0, 800]
  ],
  "objects": [
    {"id": 0, "vob": "BED_1",  "scheme": "BEDHIGH", "focus": "", "pos": [-900.0, 0.0, 0.0], "waypoint": 3, "owner_npc": null, "owner_guild": null, "room": "BARRACKS", "container": false},
    {"id": 1, "vob": "BED_2",  "scheme": "BEDHIGH", "focus": "", "pos": [600.0, 0.0, 0.0],  "waypoint": 1, "owner_npc": null, "owner_guild": null, "room": "TAVERN",   "container": false},
    {"id": 2, "vob": "BENCH_1","scheme": "BENCH",   "focus": "", "pos": [0.0, 0.0, 0.0],    "waypoint": 0, "owner_npc": null, "owner_guild": null, "room": null,       "container": false},
    {"id": 3, "vob": "STOVE_1","scheme": "STOVE",   "focus": "", "pos": [600.0, 0.0, 0.0],  "waypoint": 1, "owner_npc": null, "owner_guild": null, "room": "TAVERN",   "container": false}
  ],
  "npcs": [
    {"id": "VLK_400_CARDIF", "key": "VLK_400_CARDIF#0", "name": "Cardif", "guild": 3, "person": true, "start_waypoint": 1, "start_aistate": null, "walk_cm_per_s": 115.0, "mm_schedule": null,
     "routine": [{"start": 0, "end": 0, "state": "ZS_STAND_WP", "waypoint": 1, "waypoint_name": "WP_TAVERN"}]},
    {"id": "VLK_409_ZURIS",  "key": "VLK_409_ZURIS#0",  "name": "Zuris",  "guild": 3, "person": true, "start_waypoint": 0, "start_aistate": null, "walk_cm_per_s": 115.0, "mm_schedule": null,
     "routine": [{"start": 0, "end": 0, "state": "ZS_STAND_WP", "waypoint": 0, "waypoint_name": "WP_SQUARE"}]},
    {"id": "BAU_900_LOBART", "key": "BAU_900_LOBART#0", "name": "Lobart", "guild": 8, "person": true, "start_waypoint": 4, "start_aistate": null, "walk_cm_per_s": 115.0, "mm_schedule": null,
     "routine": [
       {"start": 480,  "end": 960,  "state": "ZS_PICK_FP",  "waypoint": 4, "waypoint_name": "WP_FIELD"},
       {"start": 960,  "end": 1380, "state": "ZS_STAND_WP", "waypoint": 0, "waypoint_name": "WP_SQUARE"},
       {"start": 1380, "end": 480,  "state": "ZS_GOTOBED",  "waypoint": 1, "waypoint_name": "WP_TAVERN"}
     ]},
    {"id": "MIL_301_GUARD_A","key": "MIL_301_GUARD_A#0","name": "Pablo",  "guild": 2, "person": true, "start_waypoint": 2, "start_aistate": null, "walk_cm_per_s": 115.0, "mm_schedule": null,
     "routine": [{"start": 0, "end": 0, "state": "ZS_STAND_GUARDING", "waypoint": 2, "waypoint_name": "WP_GATE"}]},
    {"id": "MIL_302_GUARD_B","key": "MIL_302_GUARD_B#0","name": "Mika",   "guild": 2, "person": true, "start_waypoint": 2, "start_aistate": null, "walk_cm_per_s": 115.0, "mm_schedule": null,
     "routine": [{"start": 0, "end": 0, "state": "ZS_STAND_GUARDING", "waypoint": 2, "waypoint_name": "WP_GATE"}]},
    {"id": "VLK_410_DIEGO",  "key": "VLK_410_DIEGO#0",  "name": "Diego",  "guild": 3, "person": true, "start_waypoint": 0, "start_aistate": null, "walk_cm_per_s": 115.0, "mm_schedule": null,
     "routine": [{"start": 0, "end": 0, "state": "ZS_STAND_WP", "waypoint": 0, "waypoint_name": "WP_SQUARE"}]},
    {"id": "VLK_411_LESTER", "key": "VLK_411_LESTER#0", "name": "Lester", "guild": 3, "person": true, "start_waypoint": 0, "start_aistate": null, "walk_cm_per_s": 115.0, "mm_schedule": null,
     "routine": [{"start": 0, "end": 0, "state": "ZS_STAND_WP", "waypoint": 0, "waypoint_name": "WP_SQUARE"}]}
  ]
})JSON";

const char* PolicyTestConfig = R"JSON({
  "format": "society-config",
  "version": 1,
  "needs": [
    {"id": "food",    "name": "food",    "empty_hours": 16, "low": 0.4,  "critical": 0.15, "start": 1.0, "awake_only": false},
    {"id": "sleep",   "name": "sleep",   "empty_hours": 20, "low": 0.35, "critical": 0.1,  "start": 1.0, "awake_only": true},
    {"id": "safety",  "name": "safety",  "empty_hours": 96, "low": 0.4,  "critical": 0.15, "start": 1.0, "awake_only": true},
    {"id": "social",  "name": "social",  "empty_hours": 12, "low": 0.5,  "critical": 0.15, "start": 0.4, "awake_only": true},
    {"id": "work",    "name": "work",    "empty_hours": 14, "low": 0.3,  "critical": 0.1,  "start": 1.0, "awake_only": true},
    {"id": "leisure", "name": "leisure", "empty_hours": 24, "low": 0.3,  "critical": 0.1,  "start": 1.0, "awake_only": true}
  ],
  "states": [
    {"state": "ZS_GOTOBED",        "kind": "anchor", "asleep": false, "fill_hours": {}},
    {"state": "ZS_SLEEP",          "kind": "anchor", "asleep": true,  "fill_hours": {"sleep": 8}},
    {"state": "ZS_STAND_GUARDING", "kind": "anchor", "asleep": false, "fill_hours": {"work": 2}},
    {"state": "ZS_PICK_FP",        "kind": "anchor", "asleep": false, "fill_hours": {"work": 2}},
    {"state": "ZS_COOK_STOVE",     "kind": "anchor", "asleep": false, "fill_hours": {"work": 2, "food": 1}},
    {"state": "ZS_STAND_WP",       "kind": "free",   "asleep": false, "fill_hours": {}},
    {"state": "ZS_SMALLTALK",      "kind": "free",   "asleep": false, "fill_hours": {"social": 1}},
    {"state": "ZS_SIT_BENCH",      "kind": "free",   "asleep": false, "fill_hours": {"leisure": 3}},
    {"state": "ZS_SIT_CAMPFIRE",   "kind": "free",   "asleep": false, "fill_hours": {"social": 3, "leisure": 3}},
    {"state": "ZS_STAND_EATING",   "kind": "free",   "asleep": false, "fill_hours": {"food": 1}}
  ],
  "object_kinds": [
    {"kind": "bed",       "schemes": ["BEDHIGH"], "freepoints": [],              "state": "ZS_SLEEP",        "fill_hours": {"sleep": 8}, "capacity": 1, "minutes": 480},
    {"kind": "bench",     "schemes": ["BENCH"],   "freepoints": [],              "state": "ZS_SIT_BENCH",    "fill_hours": {"leisure": 3},"capacity": 1, "minutes": 60},
    {"kind": "stove",     "schemes": ["STOVE"],   "freepoints": [],              "state": "ZS_COOK_STOVE",   "fill_hours": {"work": 2, "food": 1}, "capacity": 2, "minutes": 60},
    {"kind": "smalltalk", "schemes": [],          "freepoints": ["FP_SMALLTALK"],"state": "ZS_SMALLTALK",    "fill_hours": {"social": 1},"capacity": 2, "minutes": 30},
    {"kind": "campfire",  "schemes": [],          "freepoints": ["FP_CAMPFIRE"], "state": "ZS_SIT_CAMPFIRE", "fill_hours": {"social": 3, "leisure": 3}, "capacity": 4, "minutes": 60}
  ],
  "decisions": {
    "menu": 32,
    "travel_limit_min": 60,
    "min_dwell_min": 10,
    "recheck_min": 30,
    "posts_release_for_needs": true,
    "post_states": ["ZS_STAND_GUARDING"],
    "no_needs_guilds": [59],
    "protected": null,
    "guild_names": {"GIL_PAL": 1, "GIL_MIL": 2, "GIL_VLK": 3, "GIL_BAU": 8},
    "teacher": {
      "n": 4, "m": 2,
      "weights": {"food": 1, "sleep": 1, "safety": 1, "social": 1, "work": 1, "leisure": 1},
      "horizon_min": 60, "travel_cost_per_min": 0.005, "inertia": 0.05, "temperature": 0.0, "top": 1
    }
  },
  "traits": {
    "cards": null,
    "scales": ["greed", "honesty", "courage", "talk", "pushy", "strangers"],
    "middle": 3,
    "noise": 0.0,
    "decay": [{"scale": "talk", "need": "social", "per_point": 0.15}]
  },
  "social": {
    "enabled": true,
    "off_duty_state": "ZS_STAND_WP",
    "talk_state": "ZS_SMALLTALK",
    "meal_state": "ZS_STAND_EATING",
    "merchant_ids": ["ZURIS"],
    "innkeeper_ids": ["CARDIF"],
    "food_states": ["PICK_FP"],
    "guild_roles": [
      {"guilds": [1, 2, 4, 5, 14], "role": "salaried", "duty": "guard"},
      {"guilds": [8], "role": "producer", "duty": "laborer"}
    ],
    "equal_simulation": true,
    "paired_social_only": true,
    "strict_economy": true,
    "private_hiring": true,
    "households": true,
    "supply_orders": true,
    "food_reserve": true,
    "food_lifetime_hours": 48,
    "start_gold": 30,
    "start_food": 2,
    "base_meal_price": 6,
    "base_food_price": 8,
    "base_goods_price": 16,
    "default_shift_pay": 25,
    "shift_hours": 8,
    "chat_range_min": 15,
    "gossip_range_min": 30,
    "task_range_min": 60,
    "pair_cooldown_min": 60,
    "steal_cooldown_hours": 12,
    "gossip_ttl_days": 3,
    "major_ttl_days": 14,
    "merchant_refuse_aff": -50,
    "merchant_target_food": 20
  }
})JSON";

const char* RoutineOnlyWorld = R"JSON({
  "format": "society-world",
  "version": 3,
  "world": "ROUTINE_ONLY.ZEN",
  "data_fingerprint": "0000000000000000000000000000000000000000000000000000000000002652",
  "engine_commit": "test",
  "start": {"day": 0, "minute": 480},
  "clock": {"game_seconds_per_real_second": 14.5},
  "movement": {"walk_cm_per_s": 115.0, "run_cm_per_s": 345.0, "source": "synthetic"},
  "waypoints": [
    {"id": 0, "name": "WP_ISOLATED", "pos": [0.0, 0.0, 0.0], "freepoint": false, "near_waypoint": null, "room": "OWN_HOUSE"}
  ],
  "rooms": [
    {"name": "OWN_HOUSE", "owner_npc": null, "owner_guild": null}
  ],
  "edges": [],
  "objects": [],
  "npcs": [
    {"id": "VLK_ALONE", "key": "VLK_ALONE#0", "name": "Alone", "guild": 3, "person": true, "start_waypoint": 0, "start_aistate": null, "walk_cm_per_s": 115.0, "mm_schedule": null,
     "routine": [{"start": 0, "end": 0, "state": "ZS_STAND_WP", "waypoint": 0, "waypoint_name": "WP_ISOLATED"}]}
  ]
})JSON";

const char* RoutineOnlyConfig = R"JSON({
  "format": "society-config",
  "version": 1,
  "needs": [
    {"id": "food", "name": "food", "empty_hours": 16, "low": 0.4, "critical": 0.15, "start": 0.3, "awake_only": false}
  ],
  "states": [
    {"state": "ZS_STAND_WP", "kind": "free", "asleep": false, "fill_hours": {}}
  ],
  "object_kinds": [],
  "traits": {
    "cards": null,
    "scales": [],
    "middle": 3,
    "noise": 0.0,
    "decay": []
  },
  "decisions": {
    "menu": 32,
    "travel_limit_min": 60,
    "min_dwell_min": 10,
    "recheck_min": 30,
    "posts_release_for_needs": true,
    "post_states": [],
    "no_needs_guilds": [],
    "protected": null,
    "guild_names": {"GIL_VLK": 3},
    "teacher": {
      "n": 4, "m": 2,
      "weights": {"food": 1},
      "horizon_min": 60, "travel_cost_per_min": 0.0, "inertia": 0.0, "temperature": 0.0, "top": 1
    }
  }
})JSON";

size_t colIndex(const std::vector<std::string>& cols, std::string_view name) {
  const auto it = std::find(cols.begin(), cols.end(), name);
  require(it != cols.end(), "missing feature column: " + std::string(name));
  return size_t(it - cols.begin());
  }

void writeLe32(std::string& buf, size_t offset, uint32_t value) {
  for(size_t i = 0; i < 4; ++i)
    buf[offset + i] = char(uint8_t((value >> (8 * i)) & 0xFFu));
  }

void appendLe64(std::string& buf, uint64_t value) {
  for(size_t i = 0; i < 8; ++i)
    buf.push_back(char(uint8_t((value >> (8 * i)) & 0xFFu)));
  }

std::string makeV13FromV14(const std::string& v14, const Society::Sim& sim) {
  const auto& w = *sim.world;
  const auto& s = sim.s;
  require(s.guests.empty() && s.freeGuests.empty() && s.travelGoals.empty(),
          "makeV13FromV14 requires no guests/travelGoals");
  require(v14.size() >= 8 + 4 + 8 + 8 + 1 + 8 + 12 + 8, "v14 checkpoint too small");
  require(v14.substr(0, 8) == "GSOCCKPT", "invalid v14 magic");

  const size_t nNpcs  = w.npcs.size();
  const size_t nNeeds = Society::needCount(w);
  const size_t needing = nNeeds != 0 ? nNpcs : 0;
  const size_t queueItems = size_t(s.seq - s.processed);
  const size_t transferV2Bytes =
    76 +
    nNpcs * (5 * 4 + 15 + 3 + 24 + 8 + 11) +
    nNpcs * nNeeds * 8 +
    nNpcs * Society::needZoneStride(nNeeds) +
    needing * (2 + 4 + 4 + 4) +
    w.objects.size() * 2 +
    w.points.size() * 2 +
    queueItems * 13;

  const size_t headerBeforeTransfer = 8 + 4 + 8 + 8 + 1 + 8 + 4 + 4 + 4;
  const size_t baseVerOffset = headerBeforeTransfer + transferV2Bytes;
  require(baseVerOffset < v14.size(), "v14 baseVerOffset out of bounds");
  require(uint8_t(v14[baseVerOffset]) == 13, "expected VersionV13 baseVersion inside v14");

  const size_t lastDecisionBytes = nNpcs * sizeof(Society::SimTime);
  const size_t checksumBytes = sizeof(uint64_t);
  require(v14.size() > baseVerOffset + 1 + lastDecisionBytes + checksumBytes,
          "v14 checkpoint too short for lastDecisionAt");

  // Strip 1-byte baseVersion at baseVerOffset and lastDecisionAt before trailing checksum.
  std::string v13;
  v13.reserve(v14.size() - 1 - lastDecisionBytes);
  v13.append(v14, 0, baseVerOffset);
  const size_t socialStart = baseVerOffset + 1;
  const size_t socialEnd   = v14.size() - checksumBytes - lastDecisionBytes;
  v13.append(v14, socialStart, socialEnd - socialStart);

  writeLe32(v13, 8, 13u);
  const uint64_t sum = Society::detail::fnv1a64(v13);
  appendLe64(v13, sum);
  return v13;
  }

void runC2Contracts(const Society::World& w, const Society::FeatureLayout& lay,
                    const SmallNet::SocNet& net) {
  Society::SimConfig cfg;
  cfg.seed      = 42;
  cfg.decisions = true;

  // 1. Single-option Routine auto-resolution (no row handed out; lastDecisionAt updated)
  {
    const auto rw = Society::parseWorld(RoutineOnlyWorld, RoutineOnlyConfig);
    auto rsim = Society::makeSim(rw, cfg);
    Society::DecisionBatch rb;
    const size_t rows = Society::advance(rsim, rb, rw.startTime() + 60);
    require(rows == 0 && rb.size() == 0, "sole-allowed Routine option must auto-resolve with 0 rows");
    require(rsim.s.lastDecisionAt[0] == Society::SimTime(rw.startTime()),
            "auto-resolved Routine decision must update lastDecisionAt");
    bool sawRoutineChoice = false;
    for(const auto& ev : Society::drainEvents(rsim))
      if(ev.kind == Society::EventKind::ActionChosen && ev.reason == uint8_t(Society::Chooser::Routine))
        sawRoutineChoice = true;
    require(sawRoutineChoice, "auto-resolved Routine must emit Chooser::Routine ActionChosen");
  }

  // 2. Single-option Social auto-resolution (anchored guard with only RespondDecline allowed)
  {
    auto simAnc = Society::makeSim(w, cfg);
    std::fill(simAnc.s.want.begin(), simAnc.s.want.end(), uint8_t(0));
    simAnc.s.asked.clear();
    simAnc.s.place[5] = 2;
    simAnc.s.place[3] = 2;
    Society::SocialProposal prop{};
    prop.fromNpc   = 5;
    prop.action    = Society::SocialAction::Chat;
    prop.point     = 2;
    prop.pairId    = 0;
    prop.expiresAt = Society::SimTime(w.startTime() + 600);
    Society::PairedSession ps{};
    ps.id              = 0;
    ps.action          = Society::SocialAction::Chat;
    ps.phase           = Society::PairedPhase::WaitingResponse;
    ps.initiator       = 5;
    ps.participants[0] = 5;
    ps.participants[1] = 3;
    ps.count           = 2;
    ps.point           = 2;
    ps.deadline        = prop.expiresAt;
    simAnc.s.social.pairs.push_back(ps);
    simAnc.s.social.pairOf[5] = 0;
    simAnc.s.social.proposals[3] = prop;
    simAnc.s.want[3] = Society::CauseFreeEntry;
    simAnc.s.asked.push_back(3);
    Society::drainEvents(simAnc);

    Society::DecisionBatch ab;
    (void)Society::advanceToMenu(simAnc, ab, w.startTime());
    bool sawDecline = false;
    for(const auto& ev : Society::drainEvents(simAnc))
      if(ev.kind == Society::EventKind::SocialResponded && ev.npc == 3 && ev.reason == 0)
        sawDecline = true;
    require(sawDecline && simAnc.s.lastDecisionAt[3] == Society::SimTime(w.startTime()),
            "sole-allowed Social RespondDecline must auto-resolve and update lastDecisionAt");
  }

  // 3. Empty menu & 0-row encode(), 2-option SocialProposal menu, populated K_valid > 1 menus,
  //    identical masks between teacher and SocNet, Snapshot save/restore + serialize v14/v13,
  //    and 0-alloc encode() + SocNet::evaluate() loops.
  auto sim = Society::makeSim(w, cfg);
  Society::DecisionBatch batch;
  std::vector<float> hidden(w.npcs.size() * net.rnnDim(), 0.0f);
  SmallNet::SocNet::Workspace ws;
  std::vector<float> logits(net.menuSize(), 0.0f);
  std::vector<Society::Choice> netChoices;
  std::vector<Society::Choice> teacherChoices;
  netChoices.reserve(w.npcs.size());
  teacherChoices.reserve(w.npcs.size());

  // Empty 0-row batch encode()
  batch.clear();
  Society::encode(sim, batch);
  require(batch.own.empty() && batch.options.empty(), "0-row encode() must produce empty feature buffers");

  // Multi-day episode using SocNet while verifying identical masks against teacher
  bool sawMultiOption = false;
  bool checkedSnapshot = false;
  size_t totalRows = 0;
  const Society::Time horizon = w.startTime() + 12 * 3600;
  while(Society::advance(sim, batch, horizon) > 0) {
    require(batch.size() > 0, "advance > 0 must yield rows");
    require(batch.own.size() == batch.size() * net.ownDim(), "batch.own size mismatch");
    require(batch.options.size() == batch.size() * net.menuSize() * net.optionDim(), "batch.options size mismatch");

    // Verify teacher accepts the exact same DecisionBatch::mask
    Society::teacher(sim, batch, teacherChoices);
    require(teacherChoices.size() == batch.size(), "teacher choice count mismatch");

    netChoices.clear();
    for(size_t r = 0; r < batch.size(); ++r) {
      const uint32_t npc = batch.npc[r];
      size_t kValid = 0;
      for(size_t j = 0; j < batch.stride; ++j)
        kValid += batch.mask[r * batch.stride + j] != 0 ? 1 : 0;
      require(kValid >= 2, "exposed menu row should have >= 2 allowed options");
      if(kValid > 2)
        sawMultiOption = true;

      const uint16_t pick = net.evaluate(
        batch.own.data() + r * net.ownDim(),
        batch.options.data() + r * net.menuSize() * net.optionDim(),
        batch.mask.data() + r * batch.stride,
        hidden.data() + size_t(npc) * net.rnnDim(),
        ws,
        logits.data());
      require(batch.mask[r * batch.stride + pick] != 0, "SocNet chose masked-out option");
      require(batch.mask[r * batch.stride + teacherChoices[r].option] != 0,
              "teacher chose masked-out option");
      netChoices.push_back({npc, pick, Society::Chooser::Net});
      ++totalRows;
      }

    Society::act(sim, netChoices);

    // Confirm empty horizon right after settling decisions (before next scheduled event) returns 0 rows
    if(!checkedSnapshot && totalRows >= 4 && sim.s.asked.empty()) {
      checkedSnapshot = true;

      // Save/Restore mid-episode (while lastDecisionAt is populated and |hidden| > 1.0)
      double maxAbsH = 0.0;
      for(float hv : hidden)
        maxAbsH = std::max(maxAbsH, std::abs(double(hv)));
      require(maxAbsH > 1.0, "expected |hidden| > 1.0 during SocNet rollout");

      const auto snap = Society::save(sim);
      const std::vector<float> savedHidden = hidden;
      auto simRestored = Society::makeSim(w, cfg);
      Society::restore(simRestored, snap);
      std::vector<float> restoredHidden = savedHidden;

      // Also test serialize (v14) + deserialize, and v13 backward compatibility!
      Society::drainEvents(simRestored);
      const std::string v14Bytes = Society::serialize(simRestored);
      auto simDeser = Society::makeSim(w, cfg);
      Society::deserialize(simDeser, v14Bytes);
      require(simDeser.s.lastDecisionAt == sim.s.lastDecisionAt,
              "v14 deserialize must restore lastDecisionAt bit-for-bit");

      // VersionV14 must be rejected if decisions mode is disabled
      {
        Society::SimConfig noDecCfg;
        noDecCfg.seed = 42;
        noDecCfg.decisions = false;
        auto simNoDec = Society::makeSim(w, noDecCfg);
        bool threw = false;
        try {
          Society::deserialize(simNoDec, v14Bytes);
          } catch(const std::invalid_argument&) {
          threw = true;
          }
        require(threw, "deserialize v14 with decisions=false must throw");
      }

      // VersionV13 compatibility check
      {
        const std::string v13Bytes = makeV13FromV14(v14Bytes, simRestored);
        auto simV13 = Society::makeSim(w, cfg);
        Society::deserialize(simV13, v13Bytes);
        for(Society::SimTime dt : simV13.s.lastDecisionAt)
          require(dt == Society::NoSimTime, "v13 deserialize must initialize lastDecisionAt to NoSimTime");
      }

      // Advance both `sim` and `simDeser` to the next menu and compare encode(), logits, hidden, and choices bit-for-bit!
      Society::DecisionBatch bA, bB;
      auto simA = Society::makeSim(w, cfg);
      Society::restore(simA, snap);
      std::vector<float> hA = savedHidden;
      std::vector<float> hB = restoredHidden;
      const size_t nA = Society::advance(simA, bA, horizon);
      const size_t nB = Society::advance(simDeser, bB, horizon);
      require(nA == nB && nA > 0, "restored/deserialized sim must stop at same decision count");
      require(sameBits(bA.own, bB.own) && sameBits(bA.options, bB.options) && bA.mask == bB.mask,
              "restored/deserialized encode() outputs must be bit-identical");

      std::vector<float> logA(net.menuSize()), logB(net.menuSize());
      for(size_t r = 0; r < nA; ++r) {
        const uint32_t npc = bA.npc[r];
        const uint16_t pA = net.evaluate(bA.own.data() + r * net.ownDim(),
                                         bA.options.data() + r * net.menuSize() * net.optionDim(),
                                         bA.mask.data() + r * bA.stride,
                                         hA.data() + size_t(npc) * net.rnnDim(), ws, logA.data());
        const uint16_t pB = net.evaluate(bB.own.data() + r * net.ownDim(),
                                         bB.options.data() + r * net.menuSize() * net.optionDim(),
                                         bB.mask.data() + r * bB.stride,
                                         hB.data() + size_t(npc) * net.rnnDim(), ws, logB.data());
        require(pA == pB && sameBits(logA, logB) && sameBits(hA, hB),
                "restored/deserialized SocNet logits, hidden state, and choice must be bit-identical");
        }

      // 0-allocation warm-up loop check for encode() and SocNet::evaluate() + pre-reserved choices
      if(kCanCountAllocs) {
        std::vector<Society::Choice> loopChoices;
        loopChoices.reserve(w.npcs.size());
        // Warm up once
        Society::encode(simA, bA);
        for(size_t r = 0; r < bA.size(); ++r) {
          const uint32_t npc = bA.npc[r];
          const uint16_t pick = net.evaluate(
            bA.own.data() + r * net.ownDim(),
            bA.options.data() + r * net.menuSize() * net.optionDim(),
            bA.mask.data() + r * bA.stride,
            hA.data() + size_t(npc) * net.rnnDim(), ws, logA.data());
          loopChoices.push_back({npc, pick, Society::Chooser::Net});
          }

        uint64_t allocCount = 0;
        uint64_t allocBytes = 0;
        {
          ScopedAllocCounter counter(allocCount, allocBytes);
          for(int iter = 0; iter < 50; ++iter) {
            Society::encode(simA, bA);
            loopChoices.clear();
            for(size_t r = 0; r < bA.size(); ++r) {
              const uint32_t npc = bA.npc[r];
              const uint16_t pick = net.evaluate(
                bA.own.data() + r * net.ownDim(),
                bA.options.data() + r * net.menuSize() * net.optionDim(),
                bA.mask.data() + r * bA.stride,
                hA.data() + size_t(npc) * net.rnnDim(), ws, logA.data());
              loopChoices.push_back({npc, pick, Society::Chooser::Net});
              }
            }
        }
        require(allocCount == 0 && allocBytes == 0,
                "warm-up encode() + SocNet::evaluate() loop performed heap allocations: count=" +
                std::to_string(allocCount));
        }
      }
    }

  require(sawMultiOption && checkedSnapshot && totalRows >= 6,
          "C2 rollout must exercise multi-option menus and snapshot checks");

  // 4. Empty advance horizon (no pending decisions in [now, now+1]) returns 0
  {
    Society::DecisionBatch eb;
    const size_t zeroRows = Society::advance(sim, eb, sim.s.now + 1);
    require(zeroRows == 0 && eb.size() == 0, "empty-horizon advance must return 0 rows");
  }

  // 5. 2-option SocialProposal menu [RespondAccept, RespondDecline]
  {
    auto simProp = Society::makeSim(w, cfg);
    std::fill(simProp.s.want.begin(), simProp.s.want.end(), uint8_t(0));
    simProp.s.asked.clear();
    Society::SocialProposal prop{};
    prop.fromNpc    = 6;
    prop.action     = Society::SocialAction::Chat;
    prop.point      = 0;
    prop.pairId     = 0;
    prop.goldAmount = 25;
    prop.foodAmount = 2;
    prop.expiresAt  = Society::SimTime(w.startTime() + 600);
    Society::PairedSession ps{};
    ps.id              = 0;
    ps.action          = Society::SocialAction::Chat;
    ps.phase           = Society::PairedPhase::WaitingResponse;
    ps.initiator       = 6;
    ps.participants[0] = 6;
    ps.participants[1] = 5;
    ps.count           = 2;
    ps.point           = 0;
    ps.deadline        = prop.expiresAt;
    simProp.s.social.pairs.push_back(ps);
    simProp.s.social.pairOf[6] = 0;
    simProp.s.social.proposals[5] = prop;
    simProp.s.want[5] = Society::CauseFreeEntry;
    simProp.s.asked.push_back(5);

    Society::DecisionBatch pb;
    const size_t n = Society::advance(simProp, pb, w.startTime());
    require(n == 1 && pb.npc[0] == 5 && pb.count[0] == 2,
            "SocialProposal must produce a 2-option menu row");
    require(pb.mask[0] == 1 && pb.mask[1] == 1, "both RespondAccept and RespondDecline must be masked in");
    require(pb.menu[0].type == Society::OptionType::Social &&
            pb.menu[0].socialAction == Society::SocialAction::RespondAccept &&
            pb.menu[1].type == Society::OptionType::Social &&
            pb.menu[1].socialAction == Society::SocialAction::RespondDecline,
            "2-option SocialProposal menu must be [RespondAccept, RespondDecline]");

    // Verify encode() populated proposal features cleanly
    const size_t C = lay.options.size();
    require(pb.own[colIndex(lay.own, "social.proposal.pending")] == 1.0f, "proposal.pending != 1");
    require(std::abs(pb.own[colIndex(lay.own, "social.proposal.action")] -
                     float(uint8_t(Society::SocialAction::Chat)) / 20.0f) < 1e-6f,
            "proposal.action mismatch");
    require(std::abs(pb.own[colIndex(lay.own, "social.proposal.gold_norm")] - 25.0f / 50.0f) < 1e-6f,
            "proposal.gold_norm mismatch");
    require(std::abs(pb.own[colIndex(lay.own, "social.proposal.food_norm")] - 2.0f * 0.25f) < 1e-6f,
            "proposal.food_norm mismatch");
    require(std::abs(pb.options[colIndex(lay.options, "social.term.proposal_kind")] -
                     float(uint8_t(Society::SocialAction::Chat)) / 20.0f) < 1e-6f,
            "RespondAccept proposal_kind mismatch");
    require(std::abs(pb.options[C + colIndex(lay.options, "social.term.proposal_kind")] -
                     float(uint8_t(Society::SocialAction::Chat)) / 20.0f) < 1e-6f,
            "RespondDecline proposal_kind mismatch");

    // Verify teacher and SocNet agree on mask validity
    Society::teacher(simProp, pb, teacherChoices);
    require(pb.mask[teacherChoices[0].option] == 1, "teacher selected invalid proposal option");
    std::vector<float> hProp(net.rnnDim(), 0.0f);
    const uint16_t netPick = net.evaluate(pb.own.data(), pb.options.data(), pb.mask.data(), hProp.data(), ws);
    require(pb.mask[netPick] == 1, "SocNet selected invalid proposal option");
  }
  }

void runC4Contracts(const Society::World& w, const Society::FeatureLayout& lay) {
  Society::SimConfig cfg;
  cfg.seed      = 2651;
  cfg.decisions = true;
  auto sim = Society::makeSim(w, cfg);

  const size_t F = lay.own.size();
  const size_t C = lay.options.size();
  require(Society::FeatureVersion == 2, "FeatureVersion must be 2");
  require(lay.selfDim + lay.ctxDim + lay.personaDim == F, "FeatureLayout split sum != own.size()");
  require(lay.stride == Society::MenuSize, "FeatureLayout stride != MenuSize");

  const auto ownCol = [&](std::string_view name) { return colIndex(lay.own, name); };
  const auto optCol = [&](std::string_view name) { return colIndex(lay.options, name); };

  // 1. dt_log1p_min causality & non-mutation inside encode()
  {
    Society::DecisionBatch dtBatch;
    dtBatch.stride = w.config.decisions.menu;
    dtBatch.npc = {5};
    dtBatch.cause = {Society::CauseFreeEntry};
    dtBatch.count = {1};
    dtBatch.menu.resize(dtBatch.stride);
    dtBatch.mask.resize(dtBatch.stride, 0);
    dtBatch.mask[0] = 1;

    Society::encode(sim, dtBatch);
    require(dtBatch.own[ownCol("dt_log1p_min")] == 0.0f, "initial unset dt_log1p_min must be 0");
    require(sim.s.lastDecisionAt[5] == Society::NoSimTime, "encode() must never mutate lastDecisionAt");

    sim.s.lastDecisionAt[5] = Society::SimTime(sim.s.now);
    Society::encode(sim, dtBatch);
    require(dtBatch.own[ownCol("dt_log1p_min")] == 0.0f, "same-second re-ask dt_log1p_min must be 0");

    sim.s.lastDecisionAt[5] = Society::SimTime(sim.s.now - 120); // 2 minutes ago
    Society::encode(sim, dtBatch);
    const float expectedDt = std::log1p(2.0f);
    require(std::abs(dtBatch.own[ownCol("dt_log1p_min")] - expectedDt) < 1e-6f,
            "dt_log1p_min mismatch for 2 minutes elapsed");
  }

  // 2. Inventories, Home pool, Own shop stock/reserve, Contracts (privateJobs, supplyOrders, consignments, Task),
  //    TradeTerms disambiguation (DeliverJob vs ToolLot/Consign/Reclaim, TradeBuyFood PeerBarter), and Beliefs.
  sim.s.now += 2 * Society::DaySeconds;
  sim.s.social.nextDailyAt = Society::SimTime(sim.s.now + Society::DaySeconds);

  constexpr uint32_t MerchantNpc = 1; // Zuris
  constexpr uint32_t FarmerNpc   = 2; // Lobart
  constexpr uint32_t DiegoNpc    = 5;
  constexpr uint32_t LesterNpc   = 6;

  // Setup household pool for Diego & Lester
  sim.s.social.homes[DiegoNpc].partner  = LesterNpc;
  sim.s.social.homes[DiegoNpc].food     = 6;
  sim.s.social.homes[DiegoNpc].gold     = 40;
  sim.s.social.homes[LesterNpc].partner = DiegoNpc;
  sim.s.social.homes[LesterNpc].food    = 6;
  sim.s.social.homes[LesterNpc].gold    = 40;

  // Setup inventories for Diego
  sim.s.social.foodStock[DiegoNpc]  = 3;
  sim.s.social.goodsStock[DiegoNpc] = 4;
  sim.s.social.foodCargo[DiegoNpc]  = 2;

  // Setup own shop stock & supply order for MerchantNpc (Zuris)
  sim.s.social.merchantFood[MerchantNpc]      = 10;
  sim.s.social.supply[MerchantNpc].remaining  = 1;
  sim.s.social.supply[MerchantNpc].reserve    = 4;
  sim.s.social.supply[MerchantNpc].deadline   = sim.s.now + 7200;
  sim.s.social.supply[MerchantNpc].wage       = 12;

  // Setup privateJob for FarmerNpc (Lobart) and consignment owned by Diego at MerchantNpc
  Society::PrivateJob pj{};
  pj.employer  = MerchantNpc;
  pj.wage      = 15;
  pj.deadline  = sim.s.now + 7200;
  pj.harvested = 0;
  sim.s.social.privateJobs[FarmerNpc] = pj;
  sim.s.social.setConsignment(MerchantNpc, Society::Consignment{DiegoNpc, 18, sim.s.now + 7200});
  require(sim.s.social.hasConsignmentOwner(DiegoNpc) && !sim.s.social.hasConsignmentOwner(LesterNpc),
          "setConsignment must populate consignmentByOwner");

  // Setup active Task for Diego
  Society::Task task{};
  task.id        = 0;
  task.parentId  = Society::NoTask;
  task.giver     = Society::PlayerId;
  task.executor  = Society::detail::residentIdOf(sim, DiegoNpc);
  task.targetNpc = Society::PlayerId;
  task.targetObj = 0;
  task.deadline  = Society::SimTime(sim.s.now + Society::DaySeconds / 2); // urgency = 0.5
  task.reward    = 20;
  task.kind      = uint8_t(Society::TaskKind::FetchFood); // 1 -> (1+1)/5 = 0.4
  task.status    = uint8_t(Society::TaskStatus::Active);
  sim.s.social.tasks.push_back(task);
  sim.s.social.activeTask[DiegoNpc] = 0;

  // Setup BeliefSlot for Diego (with BeliefIsLie set initially!)
  const uint32_t nowMin = uint32_t(sim.s.now / 60);
  Society::BeliefSlot belief{};
  belief.subject  = Society::detail::residentIdOf(sim, LesterNpc);
  belief.object   = 0;
  belief.timeMin  = nowMin - 1440; // 1 day old -> 1.0 / 14.0
  belief.kind     = uint8_t(Society::BeliefKind::Theft); // 1 / 13.0
  belief.source   = uint8_t(Society::BeliefSource::Heard); // 1 / 3.0
  belief.strength = 170; // 170 / 255.0
  belief.flags    = uint8_t(2u) | uint8_t(Society::BeliefIsLie); // toldCount=2, isLie=1
  Society::addBelief(sim, DiegoNpc, belief);

  // Also add ThreatAtPlace belief for ctx.local_threat check on Lester (without affecting Diego's slot 0)
  Society::BeliefSlot threat{};
  threat.subject  = Society::PlayerId;
  threat.object   = sim.s.place[LesterNpc];
  threat.timeMin  = nowMin;
  threat.kind     = uint8_t(Society::BeliefKind::ThreatAtPlace);
  threat.source   = uint8_t(Society::BeliefSource::Saw);
  threat.strength = 255;
  threat.flags    = uint8_t(Society::BeliefIsLie);
  Society::addBelief(sim, LesterNpc, threat);

  Society::DecisionBatch batch;
  batch.stride = w.config.decisions.menu;
  batch.npc    = {DiegoNpc, MerchantNpc, FarmerNpc, LesterNpc};
  batch.cause  = {Society::CauseFreeEntry, Society::CauseFreeEntry, Society::CauseFreeEntry, Society::CauseFreeEntry};
  batch.count  = {9, 1, 1, 1};
  batch.menu.resize(batch.npc.size() * batch.stride);
  batch.mask.resize(batch.npc.size() * batch.stride, 0);

  const auto setOpt = [&](size_t slot, Society::SocialAction act, uint32_t target, uint8_t payload, int16_t gd = 0, int8_t fd = 0) {
    auto& o = batch.menu[slot];
    o.type         = Society::OptionType::Social;
    o.socialAction = act;
    o.targetNpc    = target;
    o.payloadSlot  = payload;
    o.goldDelta    = gd;
    o.foodDelta    = fd;
    batch.mask[slot] = 1;
    };

  // Diego options (row 0, slots 0..8):
  setOpt(0, Society::SocialAction::TradeSellGoods, MerchantNpc, Society::DeliverJob, 15, 0);
  setOpt(1, Society::SocialAction::TradeSellGoods, MerchantNpc, Society::HireBase + 2, 12, 0);
  setOpt(2, Society::SocialAction::TradeSellGoods, MerchantNpc, Society::ToolLot, 16, 0);
  setOpt(3, Society::SocialAction::TradeSellGoods, MerchantNpc, Society::Consign, 0, 0);
  setOpt(4, Society::SocialAction::TradeSellGoods, MerchantNpc, Society::Reclaim, 0, 0);
  setOpt(5, Society::SocialAction::TradeBuyFood,   LesterNpc,   Society::PeerBarter, 0, 1);
  setOpt(6, Society::SocialAction::TaskWork,       Society::PlayerId, 0, 20, 0); // PlayerId target safety!
  setOpt(7, Society::SocialAction::TaskDelegate,   Society::NoNpc,    0, 0, 0);  // NoNpc target safety!
  setOpt(8, Society::SocialAction::Gossip,         LesterNpc,   0, 0, 0);

  batch.mask[1 * batch.stride] = 1; // MerchantNpc routine
  batch.mask[2 * batch.stride] = 1; // FarmerNpc routine
  batch.mask[3 * batch.stride] = 1; // LesterNpc routine

  Society::encode(sim, batch);

  // Verify Diego's own inventory, home pool, consignment, active task, and non-merchant own_shop zeros
  require(std::abs(batch.own[ownCol("social.food_stock")] - 3.0f * 0.25f) < 1e-6f, "food_stock mismatch");
  require(std::abs(batch.own[ownCol("social.goods_stock")] - 4.0f * 0.25f) < 1e-6f, "goods_stock mismatch");
  require(std::abs(batch.own[ownCol("social.food_cargo")] - 2.0f * 0.25f) < 1e-6f, "food_cargo mismatch");
  require(batch.own[ownCol("social.home.has_partner")] == 1.0f, "home.has_partner mismatch");
  require(std::abs(batch.own[ownCol("social.home.food")] - 6.0f * 0.25f) < 1e-6f, "home.food mismatch");
  require(std::abs(batch.own[ownCol("social.home.gold")] - std::log1p(40.0f)) < 1e-6f, "home.gold mismatch");
  require(batch.own[ownCol("social.own_shop.is_merchant")] == 0.0f &&
          batch.own[ownCol("social.own_shop.food")] == 0.0f &&
          batch.own[ownCol("social.own_shop.reserve")] == 0.0f,
          "non-merchant must have zero own_shop features");
  require(batch.own[ownCol("social.contract.consignment_own")] == 1.0f, "Diego consignment_own must be 1");
  require(batch.own[ownCol("social.contract.active_task")] == 1.0f, "Diego active_task must be 1");

  // Verify MerchantNpc (row 1) own shop stock, reserve, supply order, and consignment_own
  const float* merchOwn = batch.own.data() + 1 * F;
  require(merchOwn[ownCol("social.own_shop.is_merchant")] == 1.0f, "merchant is_merchant != 1");
  require(std::abs(merchOwn[ownCol("social.own_shop.food")] - 10.0f / 20.0f) < 1e-6f, "merchant food mismatch");
  require(std::abs(merchOwn[ownCol("social.own_shop.reserve")] - 4.0f * 0.25f) < 1e-6f, "merchant reserve mismatch");
  require(std::abs(merchOwn[ownCol("social.contract.supply_order")] - 0.5f) < 1e-6f, "supply_order mismatch");
  require(merchOwn[ownCol("social.contract.consignment_own")] == 1.0f, "shop consignment_own must be 1");

  // Verify FarmerNpc (row 2) privateJob accepted (0.5) -> harvested (1.0) & LesterNpc consignment_own == 0
  const float* farmerOwn = batch.own.data() + 2 * F;
  const float* lesterOwn = batch.own.data() + 3 * F;
  require(std::abs(farmerOwn[ownCol("social.contract.private_job")] - 0.5f) < 1e-6f, "private_job accepted != 0.5");
  require(lesterOwn[ownCol("social.contract.consignment_own")] == 0.0f, "unrelated NPC consignment_own != 0");
  require(lesterOwn[ownCol("ctx.local_threat")] == 1.0f, "local_threat must trigger on ThreatAtPlace belief even if BeliefIsLie");

  sim.s.social.privateJobs[FarmerNpc].harvested = 1;
  Society::encode(sim, batch);
  require(std::abs(batch.own[2 * F + ownCol("social.contract.private_job")] - 1.0f) < 1e-6f,
          "private_job harvested != 1.0");

  // Verify TradeTerms disambiguation on Diego's options (row 0, slots 0..5)
  const auto optAt = [&](size_t slot, std::string_view col) {
    return batch.options[slot * C + optCol(col)];
    };
  // Slot 0: DeliverJob (9) -> contract=1.0, trade_flag=0.0 (no ToolLot collision!), goods_delta=-0.5
  require(optAt(0, "social.term.contract") == 1.0f &&
          optAt(0, "social.term.trade_flag") == 0.0f &&
          optAt(0, "social.goods_delta") == -0.5f,
          "DeliverJob must encode contract=1, trade_flag=0, goods_delta=-0.5");
  // Slot 1: HireBase+2 (12) -> contract=1.0, trade_flag=0.0, goods_delta=0.0
  require(optAt(1, "social.term.contract") == 1.0f &&
          optAt(1, "social.term.trade_flag") == 0.0f &&
          optAt(1, "social.goods_delta") == 0.0f,
          "HireBase..HireMax must encode contract=1, trade_flag=0, goods_delta=0");
  // Slot 2: ToolLot (1) -> contract=0.0, trade_flag=0.25, goods_delta=-0.5
  require(optAt(2, "social.term.contract") == 0.0f &&
          optAt(2, "social.term.trade_flag") == 0.25f &&
          optAt(2, "social.goods_delta") == -0.5f,
          "ToolLot mismatch");
  // Slot 3: Consign (4) -> contract=0.0, trade_flag=0.5, goods_delta=-0.5
  require(optAt(3, "social.term.contract") == 0.0f &&
          optAt(3, "social.term.trade_flag") == 0.5f &&
          optAt(3, "social.goods_delta") == -0.5f,
          "Consign mismatch");
  // Slot 4: Reclaim (8) -> contract=0.0, trade_flag=0.75, goods_delta=0.0
  require(optAt(4, "social.term.contract") == 0.0f &&
          optAt(4, "social.term.trade_flag") == 0.75f &&
          optAt(4, "social.goods_delta") == 0.0f,
          "Reclaim mismatch");
  // Slot 5: TradeBuyFood PeerBarter (128) -> trade_flag=1.0
  require(optAt(5, "social.term.trade_flag") == 1.0f &&
          optAt(5, "social.food_delta") == 0.25f,
          "TradeBuyFood PeerBarter mismatch");
  // Slot 6 & 7: TaskWork (PlayerId) & TaskDelegate (NoNpc)
  require(optAt(6, "social.term.contract") == 0.5f &&
          std::abs(optAt(6, "social.task.kind") - 2.0f / 5.0f) < 1e-6f &&
          std::abs(optAt(6, "social.task.urgency") - 0.5f) < 1e-6f &&
          optAt(6, "social.rel.trust") == 0.5f,
          "TaskWork / PlayerId target encoding mismatch");
  require(optAt(7, "social.term.contract") == 0.5f &&
          std::abs(optAt(7, "social.task.kind") - 2.0f / 5.0f) < 1e-6f &&
          optAt(7, "social.rel.trust") == 0.5f,
          "TaskDelegate / NoNpc target encoding mismatch");
  // Slot 8: Gossip belief reliability
  require(std::abs(optAt(8, "social.belief.kind") - 1.0f / 13.0f) < 1e-6f &&
          std::abs(optAt(8, "social.belief.source") - 1.0f / 3.0f) < 1e-6f &&
          std::abs(optAt(8, "social.belief.strength") - 170.0f / 255.0f) < 1e-6f &&
          std::abs(optAt(8, "social.belief.age_days") - 1.0f / 14.0f) < 1e-6f &&
          std::abs(optAt(8, "social.belief.told_count") - 2.0f / 3.0f) < 1e-6f,
          "Gossip belief reliability encoding mismatch");

  // 3. Strict Privacy & Causality Adversarial Mutation Checks (bit-exact equality for row 0 = Diego)
  // Restrict batch to Diego only for clean whole-batch bit-exact comparison
  Society::DecisionBatch diegoBatch;
  diegoBatch.stride = batch.stride;
  diegoBatch.npc    = {DiegoNpc};
  diegoBatch.cause  = {Society::CauseFreeEntry};
  diegoBatch.count  = {9};
  diegoBatch.menu.assign(batch.menu.begin(), batch.menu.begin() + ptrdiff_t(batch.stride));
  diegoBatch.mask.assign(batch.mask.begin(), batch.mask.begin() + ptrdiff_t(batch.stride));

  Society::encode(sim, diegoBatch);
  const std::vector<float> baseOwn     = diegoBatch.own;
  const std::vector<float> baseOptions = diegoBatch.options;

  const auto assertEncodeUnchanged = [&](const char* label) {
    Society::encode(sim, diegoBatch);
    require(sameBits(diegoBatch.own, baseOwn),
            std::string("privacy/causality violation in own[]: ") + label);
    require(sameBits(diegoBatch.options, baseOptions),
            std::string("privacy/causality violation in options[]: ") + label);
    };

  // (a) Mutate global treasuryGold and sim.flows
  sim.s.social.treasuryGold += 99999;
  sim.flows.resize(w.npcs.size());
  sim.flows[DiegoNpc].goodsMade += 500;
  sim.flows[MerchantNpc].shopRevenue += 777;
  assertEncodeUnchanged("treasuryGold + sim.flows mutation");

  // (b) Mutate other NPCs' hidden state (gold, foodStock, goodsStock, merchantFood, needLevel)
  sim.s.social.gold[MerchantNpc]       += 12345;
  sim.s.social.gold[LesterNpc]         += 54321;
  sim.s.social.foodStock[LesterNpc]     = 15;
  sim.s.social.goodsStock[LesterNpc]    = 99;
  sim.s.social.merchantFood[MerchantNpc] = 0;
  const size_t nNeeds = Society::needCount(w);
  for(size_t k = 0; k < nNeeds; ++k) {
    sim.s.needLevel[size_t(LesterNpc) * nNeeds + k]   = 0.01;
    sim.s.needLevel[size_t(MerchantNpc) * nNeeds + k] = 0.02;
    }
  assertEncodeUnchanged("other NPCs' gold/foodStock/goodsStock/merchantFood/needLevel mutation");

  // (c) Flip BeliefIsLie flag across every belief bucket
  for(auto& bucket : sim.s.social.beliefBuckets) {
    for(uint8_t i = 0; i < bucket.count; ++i)
      bucket.slots[i].flags = uint8_t(bucket.slots[i].flags ^ uint8_t(Society::BeliefIsLie));
    }
  assertEncodeUnchanged("BeliefIsLie bit flip across beliefBuckets");

  // (d) Push future events into s.queue past s.now
  Society::detail::push(sim.s, sim.s.now + 1234, DiegoNpc, Society::Pending::Social);
  Society::detail::push(sim.s, sim.s.now + 5678, LesterNpc, Society::Pending::RoutineChange);
  assertEncodeUnchanged("future scheduled events in s.queue");

  // 4. Consignment lifecycle (setConsignment overwrite, eraseConsignmentAtShop, snapshot save/restore & serialize/deserialize)
  {
    auto simCons = Society::makeSim(w, cfg);
    Society::DecisionBatch sb;
    std::vector<Society::Choice> ch;
    while(Society::advanceToMenu(simCons, sb, w.startTime()) > 0) {
      Society::teacher(simCons, sb, ch);
      Society::act(simCons, ch);
      }
    while(simCons.s.social.merchantFood[MerchantNpc] > w.config.social.merchantTargetFood - 2) {
      Society::detail::takeFood(simCons, Society::FoodStore::Shelf, MerchantNpc);
      simCons.s.social.merchantFood[MerchantNpc] -= 1;
      }
    simCons.s.social.setConsignment(MerchantNpc, Society::Consignment{DiegoNpc, w.config.social.baseFoodPrice, simCons.s.social.nextDailyAt});
    Society::detail::addFood(simCons, Society::FoodStore::Consigned, MerchantNpc, {simCons.s.now}, 1);
    require(simCons.s.social.hasConsignmentOwner(DiegoNpc) && !simCons.s.social.hasConsignmentOwner(LesterNpc),
            "consignment owner index mismatch after setConsignment");

    Society::DecisionBatch cb;
    cb.stride = w.config.decisions.menu;
    cb.npc    = {DiegoNpc, MerchantNpc, FarmerNpc};
    cb.cause  = {Society::CauseFreeEntry, Society::CauseFreeEntry, Society::CauseFreeEntry};
    cb.count  = {1, 1, 1};
    cb.menu.resize(cb.npc.size() * cb.stride);
    cb.mask.resize(cb.npc.size() * cb.stride, 0);
    cb.mask[0 * cb.stride] = cb.mask[1 * cb.stride] = cb.mask[2 * cb.stride] = 1;
    Society::encode(simCons, cb);
    const size_t consCol = ownCol("social.contract.consignment_own");
    require(cb.own[0 * F + consCol] == 1.0f &&
            cb.own[1 * F + consCol] == 1.0f &&
            cb.own[2 * F + consCol] == 0.0f,
            "encode() must report consignment_own=1 for DiegoNpc and MerchantNpc");

    const auto snap = Society::save(simCons);
    auto simSnap = Society::makeSim(w, cfg);
    Society::restore(simSnap, snap);
    require(simSnap.s.social.hasConsignmentOwner(DiegoNpc) && !simSnap.s.social.hasConsignmentOwner(FarmerNpc),
            "save/restore must preserve consignmentByOwner");

    Society::drainEvents(simCons);
    const std::string ckpt = Society::serialize(simCons);
    auto simDeser = Society::makeSim(w, cfg);
    Society::deserialize(simDeser, ckpt);
    require(simDeser.s.social.hasConsignmentOwner(DiegoNpc) &&
            !simDeser.s.social.hasConsignmentOwner(LesterNpc) &&
            simDeser.s.social.consignments.contains(MerchantNpc),
            "serialize/deserialize must preserve consignmentByOwner and consignments");

    // Replace owner at same shop -> previous owner removed from consignmentByOwner
    simDeser.s.social.setConsignment(MerchantNpc, Society::Consignment{FarmerNpc, w.config.social.baseFoodPrice, simDeser.s.social.nextDailyAt});
    require(!simDeser.s.social.hasConsignmentOwner(DiegoNpc) && simDeser.s.social.hasConsignmentOwner(FarmerNpc),
            "setConsignment overwrite must clear old owner from consignmentByOwner");

    // Erase consignment -> both owner and shop report 0.0f
    simDeser.s.social.eraseConsignmentAtShop(MerchantNpc);
    require(!simDeser.s.social.hasConsignmentOwner(FarmerNpc) &&
            !simDeser.s.social.consignments.contains(MerchantNpc),
            "eraseConsignmentAtShop must clear consignments and consignmentByOwner");
    Society::encode(simDeser, cb);
    require(cb.own[0 * F + consCol] == 0.0f &&
            cb.own[1 * F + consCol] == 0.0f &&
            cb.own[2 * F + consCol] == 0.0f,
            "encode() must report consignment_own=0 after eraseConsignmentAtShop");
  }

  // 5. Explicit ctx.night polarity assertions across day/night boundaries
  {
    auto simNight = Society::makeSim(w, cfg);
    Society::DecisionBatch nb;
    nb.stride = w.config.decisions.menu;
    nb.npc    = {DiegoNpc};
    nb.cause  = {Society::CauseFreeEntry};
    nb.count  = {1};
    nb.menu.resize(nb.stride);
    nb.mask.resize(nb.stride, 0);
    nb.mask[0] = 1;
    const size_t nightCol = ownCol("ctx.night");

    struct NightCase { Society::Time todSec; float expected; const char* label; };
    const std::array<NightCase, 4> cases = {{
      {0 * 3600,  1.0f, "midnight 00:00"},
      {8 * 3600,  0.0f, "morning 08:00"},
      {12 * 3600, 0.0f, "noon 12:00"},
      {22 * 3600, 1.0f, "night 22:00"},
      }};
    for(const auto& c : cases) {
      simNight.s.now = c.todSec;
      Society::encode(simNight, nb);
      require(nb.own[nightCol] == c.expected,
              std::string("ctx.night mismatch at ") + c.label);
      }
  }
  }

std::string buildCrowdedWorldJson(size_t count) {
  std::string out = R"JSON({
  "format": "society-world",
  "version": 3,
  "world": "CROWDED_TEST.ZEN",
  "data_fingerprint": "0000000000000000000000000000000000000000000000000000000000002653",
  "engine_commit": "test",
  "start": {"day": 0, "minute": 480},
  "clock": {"game_seconds_per_real_second": 14.5},
  "movement": {"walk_cm_per_s": 115.0, "run_cm_per_s": 345.0, "source": "synthetic"},
  "waypoints": [
    {"id": 0, "name": "WP_SQUARE", "pos": [0.0, 0.0, 0.0], "freepoint": false, "near_waypoint": null, "room": null}
  ],
  "rooms": [],
  "edges": [],
  "objects": [],
  "npcs": [
)JSON";
  for(size_t i = 0; i < count; ++i) {
    out += "    {\"id\": \"VLK_CROWD_" + std::to_string(i) + "\", \"key\": \"VLK_CROWD_" + std::to_string(i) +
           "#0\", \"name\": \"Crowd\", \"guild\": 3, \"person\": true, \"start_waypoint\": 0, "
           "\"start_aistate\": null, \"walk_cm_per_s\": 115.0, \"mm_schedule\": null, "
           "\"routine\": [{\"start\": 0, \"end\": 0, \"state\": \"ZS_STAND_WP\", \"waypoint\": 0, \"waypoint_name\": \"WP_SQUARE\"}]}";
    out += (i + 1 < count) ? ",\n" : "\n";
    }
  out += "  ]\n}\n";
  return out;
  }

void runRegressionContracts(const Society::World& w, const Society::FeatureLayout& lay,
                            const SmallNet::SocNet& synthNet, const fs::path& tmpDir) {
  Society::SimConfig cfg;
  cfg.seed      = 2651;
  cfg.decisions = true;

  const auto ownCol = [&](std::string_view name) { return colIndex(lay.own, name); };
  const auto optCol = [&](std::string_view name) { return colIndex(lay.options, name); };
  const size_t C = lay.options.size();

  // 1. Guest NPC encode() + targetNpc = guestSlot & targetNpc = NoNpc
  {
    auto simSrc = Society::makeSim(w, cfg);
    auto simDst = Society::makeSim(w, cfg);
    auto trav = Society::exportTraveler(simSrc, 5, 9101);
    trav.flags    = uint8_t(trav.flags | Society::Guest::Decider);
    trav.needMask = 0x3Fu;
    const uint32_t guestSlot = Society::importTraveler(simDst, trav, 0, 0);
    require(guestSlot >= w.npcs.size() && Society::decides(simDst, guestSlot),
            "imported guest must be a valid decider slot");

    Society::DecisionBatch advBatch;
    (void)Society::advance(simDst, advBatch, simDst.s.now);
    for(float v : advBatch.own)
      require(std::isfinite(v), "nonfinite guest/resident advance own feature");
    for(float v : advBatch.options)
      require(std::isfinite(v), "nonfinite guest/resident advance option feature");

    Society::DecisionBatch gb;
    gb.stride = w.config.decisions.menu;
    gb.npc    = {guestSlot};
    gb.cause  = {Society::CauseFreeEntry};
    gb.count  = {3};
    gb.menu.resize(gb.stride);
    gb.mask.resize(gb.stride, 0);
    gb.mask[0] = 1; // Routine
    gb.menu[1].type         = Society::OptionType::Social;
    gb.menu[1].socialAction = Society::SocialAction::Chat;
    gb.menu[1].targetNpc    = guestSlot;
    gb.mask[1] = 1;
    gb.menu[2].type         = Society::OptionType::Social;
    gb.menu[2].socialAction = Society::SocialAction::Chat;
    gb.menu[2].targetNpc    = Society::NoNpc;
    gb.mask[2] = 1;

    Society::encode(simDst, gb);
    for(float v : gb.own)
      require(std::isfinite(v), "nonfinite value in guest encode() own");
    for(float v : gb.options)
      require(std::isfinite(v), "nonfinite value in guest encode() options");
    require(gb.own[ownCol("routine.anchor")] == 0.0f &&
            gb.own[ownCol("routine.time_limited")] == 0.0f &&
            gb.own[ownCol("routine.remaining_minutes")] == 0.0f,
            "guest NPC routine fields must be 0");
    require(gb.options[1 * C + optCol("social.rel.trust")] == 0.5f &&
            gb.options[2 * C + optCol("social.rel.trust")] == 0.5f,
            "guest/NoNpc target trust default mismatch");
  }

  // 2. Active paired social session encode() (begin >= 0, end == NeverSimTime, minEnd == deadline)
  {
    auto simPaired = Society::makeSim(w, cfg);
    simPaired.s.mode[5] = uint8_t(Society::Mode::Chosen);
    auto& act = Society::allocChosenActivity(simPaired.s, 5);
    act.type   = uint8_t(Society::OptionType::Social);
    act.kind   = uint16_t(Society::SocialAction::Chat);
    act.point  = 0;
    act.object = Society::NoObject;
    act.begin  = Society::SimTime(simPaired.s.now - 120);
    act.minEnd = Society::SimTime(simPaired.s.now + 900);
    act.end    = Society::NeverSimTime;

    Society::DecisionBatch pb;
    pb.stride = w.config.decisions.menu;
    pb.npc    = {5};
    pb.cause  = {Society::CauseFreeEntry};
    pb.count  = {1};
    pb.menu.resize(pb.stride);
    pb.mask.resize(pb.stride, 0);
    pb.mask[0] = 1;
    Society::encode(simPaired, pb);

    const float rem     = pb.own[ownCol("activity.remaining_minutes")];
    const float elapsed = pb.own[ownCol("activity.elapsed_minutes")];
    const float expRem  = float(double(act.minEnd - simPaired.s.now) / 60.0);
    require(pb.own[ownCol("activity.chosen")] == 1.0f &&
            std::isfinite(rem) &&
            std::abs(rem - expRem) < 1e-5f &&
            std::abs(elapsed - 2.0f) < 1e-5f,
            "active paired social session remaining_minutes must use minEnd when end == NeverSimTime");
  }

  // 3. persona_dim == 0 + social.enabled == false in SocNet
  {
    const auto rw   = Society::parseWorld(RoutineOnlyWorld, RoutineOnlyConfig);
    const auto rLay = Society::featureLayout(rw);
    require(rLay.personaDim == 0 && !rw.config.social.enabled,
            "RoutineOnlyWorld/Config must have personaDim == 0 and social.enabled == false");

    const fs::path npPath = tmpDir / "no_persona_64.socnet";
    writeSyntheticSocnetV2(npPath, rLay, 64, 777);
    const SmallNet::SocNet npNet(npPath);
    require(npNet.personaDim() == 0 && npNet.ownDim() == rLay.selfDim + rLay.ctxDim,
            "SocNet persona_dim == 0 header mismatch");

    auto rsim = Society::makeSim(rw, cfg);
    Society::DecisionBatch rb;
    rb.stride = rw.config.decisions.menu;
    rb.npc    = {0};
    rb.cause  = {Society::CauseFreeEntry};
    rb.count  = {1};
    rb.menu.resize(rb.stride);
    rb.mask.resize(rb.stride, 0);
    rb.mask[0] = 1;
    Society::encode(rsim, rb);

    std::vector<float> h(npNet.rnnDim(), 0.0f);
    std::vector<float> lg(npNet.menuSize(), 0.0f);
    SmallNet::SocNet::Workspace ws;
    const uint16_t pick = npNet.evaluate(rb.own.data(), rb.options.data(), rb.mask.data(), h.data(), ws, lg.data());
    require(pick == 0 && std::isfinite(lg[0]), "persona_dim == 0 SocNet evaluation failed");
    for(float hv : h)
      require(std::isfinite(hv), "nonfinite hidden state in persona_dim == 0 SocNet");
  }

  // 4. Boundary timestamps & stale/empty proposal
  {
    std::string midnightJson = PolicyTestWorld;
    const size_t pos = midnightJson.find("\"minute\": 480");
    require(pos != std::string::npos, "missing minute in PolicyTestWorld");
    midnightJson.replace(pos, 13, "\"minute\": 0");
    const auto mw = Society::parseWorld(midnightJson, PolicyTestConfig);
    auto msim = Society::makeSim(mw, cfg);
    require(msim.s.now == 0, "expected s.now == 0");
    msim.s.lastDecisionAt[5] = 0;

    // Future belief (timeMin > nowMin), past-due task (deadline < s.now), empty proposals
    const uint32_t nowMin = uint32_t(msim.s.now / 60);
    Society::BeliefSlot futureThreat{};
    futureThreat.subject  = Society::PlayerId;
    futureThreat.object   = msim.s.place[5];
    futureThreat.timeMin  = nowMin + 100;
    futureThreat.kind     = uint8_t(Society::BeliefKind::ThreatAtPlace);
    futureThreat.source   = uint8_t(Society::BeliefSource::Saw);
    futureThreat.strength = 200;
    Society::addBelief(msim, 5, futureThreat);

    Society::Task pastTask{};
    pastTask.id        = 0;
    pastTask.parentId  = Society::NoTask;
    pastTask.giver     = Society::PlayerId;
    pastTask.executor  = Society::detail::residentIdOf(msim, 5);
    pastTask.targetNpc = Society::PlayerId;
    pastTask.targetObj = 0;
    pastTask.deadline  = Society::SimTime(msim.s.now - 600);
    pastTask.reward    = 10;
    pastTask.kind      = uint8_t(Society::TaskKind::Directive);
    pastTask.status    = uint8_t(Society::TaskStatus::Active);
    msim.s.social.tasks.push_back(pastTask);
    msim.s.social.activeTask[5] = 0;

    Society::DecisionBatch bb;
    bb.stride = mw.config.decisions.menu;
    bb.npc    = {5};
    bb.cause  = {Society::CauseFreeEntry};
    bb.count  = {4};
    bb.menu.resize(bb.stride);
    bb.mask.resize(bb.stride, 0);
    bb.menu[0].type = Society::OptionType::Social; bb.menu[0].socialAction = Society::SocialAction::Gossip;
    bb.menu[0].targetNpc = 6; bb.menu[0].payloadSlot = 0; bb.mask[0] = 1;
    bb.menu[1].type = Society::OptionType::Social; bb.menu[1].socialAction = Society::SocialAction::TaskWork;
    bb.menu[1].targetNpc = Society::PlayerId; bb.mask[1] = 1;
    bb.menu[2].type = Society::OptionType::Social; bb.menu[2].socialAction = Society::SocialAction::RespondAccept;
    bb.menu[2].targetNpc = 6; bb.mask[2] = 1;
    bb.menu[3].type = Society::OptionType::Social; bb.menu[3].socialAction = Society::SocialAction::RespondDecline;
    bb.menu[3].targetNpc = 6; bb.mask[3] = 1;

    Society::encode(msim, bb);
    require(bb.own[ownCol("dt_log1p_min")] == 0.0f &&
            bb.own[ownCol("time.sin")] == 0.0f &&
            bb.own[ownCol("time.cos")] == 1.0f,
            "s.now == 0 with lastDecisionAt == 0 mismatch");
    require(bb.own[ownCol("ctx.local_threat")] == 1.0f, "future threat belief must set ctx.local_threat == 1");
    require(bb.options[0 * C + optCol("social.belief.age_days")] == 0.0f,
            "future b.timeMin > nowMin must clamp age_days to 0.0f");
    require(bb.options[1 * C + optCol("social.task.urgency")] == 1.0f,
            "past-due task deadline < s.now must clamp urgency to 1.0f");
    require(bb.own[ownCol("social.proposal.pending")] == 0.0f &&
            bb.options[2 * C + optCol("social.term.proposal_kind")] == 0.0f &&
            bb.options[3 * C + optCol("social.term.proposal_kind")] == 0.0f,
            "empty proposals must yield proposal_kind == 0.0f");
  }

  // 5. Crowded waypoint (> 48 occupants -> ctx.crowd_near == 1.0f and 0 allocs)
  {
    const auto cw   = Society::parseWorld(buildCrowdedWorldJson(60), PolicyTestConfig);
    const auto cLay = Society::featureLayout(cw);
    auto csim       = Society::makeSim(cw, cfg);
    Society::DecisionBatch cb;
    cb.stride = cw.config.decisions.menu;
    cb.npc    = {0};
    cb.cause  = {Society::CauseFreeEntry};
    cb.count  = {1};
    cb.menu.resize(cb.stride);
    cb.mask.resize(cb.stride, 0);
    cb.mask[0] = 1;

    Society::encode(csim, cb);
    require(cb.own[colIndex(cLay.own, "ctx.crowd_near")] == 1.0f,
            "crowded waypoint > 48 occupants must saturate ctx.crowd_near == 1.0f");
    require(cb.own[colIndex(cLay.own, "ctx.witnesses_near")] == 1.0f,
            "crowded waypoint > 48 occupants must saturate ctx.witnesses_near == 1.0f");

    if(kCanCountAllocs) {
      uint64_t allocCount = 0, allocBytes = 0;
      {
        ScopedAllocCounter counter(allocCount, allocBytes);
        for(int iter = 0; iter < 16; ++iter)
          Society::encode(csim, cb);
      }
      require(allocCount == 0 && allocBytes == 0,
              "crowded waypoint encode() performed heap allocations");
      }
  }

  // 6. SocNet & SmallNet micro-edge cases:
  //    (a) constant input to layerNorm (var == 0 -> beta)
  //    (b) scattered mask with only slot 31 valid (outLogits == nullptr vs non-null)
  //    (c) unaligned (+1 float offset) buffers in SmallNet::dot / linear / SocNet::evaluate
  {
    std::array<float, 64> constIn{};
    std::array<float, 64> lnOut{};
    std::array<float, 64> gamma{};
    std::array<float, 64> beta{};
    for(size_t i = 0; i < 64; ++i) {
      constIn[i] = 3.25f;
      gamma[i]   = 1.5f + 0.01f * float(i);
      beta[i]    = -0.75f + 0.02f * float(i);
      }
    SmallNet::layerNorm(constIn.data(), lnOut.data(), gamma.data(), beta.data(), 64, 1e-5f);
    for(size_t i = 0; i < 64; ++i)
      require(std::isfinite(lnOut[i]) && std::abs(lnOut[i] - beta[i]) < 1e-6f,
              "constant input to layerNorm must yield beta");

    const size_t ownDim = synthNet.ownDim();
    const size_t optDim = synthNet.optionDim();
    const size_t menu   = synthNet.menuSize();
    const size_t rnnDim = synthNet.rnnDim();

    std::vector<float> ownA(ownDim + 1, 0.0f);
    std::vector<float> optA(menu * optDim + 1, 0.0f);
    std::vector<uint8_t> maskA(menu + 1, 0);
    for(size_t i = 0; i < ownDim; ++i)
      ownA[i] = 0.1f * float(int(i % 7) - 3);
    for(size_t j = 0; j < menu; ++j) {
      for(size_t c = 0; c < optDim; ++c)
        optA[j * optDim + c] = (j == 31) ? 0.05f * float(int(c % 5) - 2)
                                         : (j % 2 == 0 ? std::numeric_limits<float>::quiet_NaN()
                                                       : std::numeric_limits<float>::infinity());
      }
    maskA[31] = 1;

    SmallNet::SocNet::Workspace ws;
    std::vector<float> hNull(rnnDim + 1, 0.25f);
    std::vector<float> hLog(rnnDim + 1, 0.25f);
    std::vector<float> logitsAligned(menu + 1, 0.0f);
    hNull[rnnDim] = hLog[rnnDim] = 0.0f;

    const uint16_t pickNull = synthNet.evaluate(ownA.data(), optA.data(), maskA.data(), hNull.data(), ws, nullptr);
    const uint16_t pickLog  = synthNet.evaluate(ownA.data(), optA.data(), maskA.data(), hLog.data(), ws, logitsAligned.data());
    require(pickNull == 31 && pickLog == 31, "only slot 31 valid must choose 31");
    require(sameBits(hNull, hLog), "outLogits == nullptr vs non-null produced differing hidden states");
    require(std::isfinite(logitsAligned[31]), "slot 31 logit must be finite");
    for(size_t j = 0; j < 31; ++j)
      require(logitsAligned[j] == -std::numeric_limits<float>::infinity(),
              "masked-out slots 0..30 must be -inf");

    // Unaligned (+1 element offset) buffers for SmallNet::dot, SmallNet::linear, and SocNet::evaluate
    SmallNet::Linear testLayer;
    testLayer.inputs  = 64;
    testLayer.outputs = 64;
    testLayer.weight.resize(64 * 64);
    testLayer.bias.resize(64);
    for(size_t i = 0; i < testLayer.weight.size(); ++i)
      testLayer.weight[i] = 0.01f * float(int(i % 13) - 6);
    for(size_t i = 0; i < 64; ++i)
      testLayer.bias[i] = 0.05f * float(int(i % 5) - 2);

    std::vector<float> dotL(65), dotR(65), linOutA(64), linOutU(65);
    for(size_t i = 0; i < 64; ++i) {
      dotL[i] = 0.1f * float(i + 1);
      dotR[i] = -0.05f * float((i % 9) + 1);
      }
    const float dAligned = SmallNet::dot(dotL.data(), dotR.data(), 64);
    SmallNet::linear(dotL.data(), linOutA.data(), testLayer, true);

    std::vector<float> dotLU(65, 0.0f), dotRU(65, 0.0f);
    std::copy_n(dotL.data(), 64, dotLU.data() + 1);
    std::copy_n(dotR.data(), 64, dotRU.data() + 1);
    const float dUnaligned = SmallNet::dot(dotLU.data() + 1, dotRU.data() + 1, 64);
    SmallNet::linear(dotLU.data() + 1, linOutU.data() + 1, testLayer, true);
    require(std::bit_cast<uint32_t>(dAligned) == std::bit_cast<uint32_t>(dUnaligned),
            "unaligned SmallNet::dot mismatch");
    for(size_t i = 0; i < 64; ++i)
      require(std::bit_cast<uint32_t>(linOutA[i]) == std::bit_cast<uint32_t>(linOutU[i + 1]),
              "unaligned SmallNet::linear mismatch");

    std::vector<float> ownU(ownDim + 1, 0.0f);
    std::vector<float> optU(menu * optDim + 1, 0.0f);
    std::vector<uint8_t> maskU(menu + 1, 0);
    std::vector<float> hU(rnnDim + 1, 0.25f);
    std::vector<float> logitsU(menu + 1, 0.0f);
    std::copy_n(ownA.data(), ownDim, ownU.data() + 1);
    std::copy_n(optA.data(), menu * optDim, optU.data() + 1);
    std::copy_n(maskA.data(), menu, maskU.data() + 1);

    const uint16_t pickU = synthNet.evaluate(ownU.data() + 1, optU.data() + 1, maskU.data() + 1,
                                             hU.data() + 1, ws, logitsU.data() + 1);
    require(pickU == pickLog, "unaligned SocNet::evaluate choice mismatch");
    for(size_t i = 0; i < rnnDim; ++i)
      require(std::bit_cast<uint32_t>(hLog[i]) == std::bit_cast<uint32_t>(hU[i + 1]),
              "unaligned SocNet::evaluate hidden mismatch");
    for(size_t j = 0; j < menu; ++j)
      require(std::bit_cast<uint32_t>(logitsAligned[j]) == std::bit_cast<uint32_t>(logitsU[j + 1]),
              "unaligned SocNet::evaluate logits mismatch");
  }
  }

} // namespace

int main(int argc, char** argv) {
  try {
    bool benchmark = false;
    fs::path fixtureDir;
    for(int i = 1; i < argc; ++i) {
      const std::string_view arg(argv[i]);
      if(arg == "--benchmark") {
        benchmark = true;
        } else if(arg == "--fixture") {
        require(i + 1 < argc, "--fixture requires a directory path");
        fixtureDir = argv[++i];
        } else if(!arg.empty() && arg[0] != '-' && fixtureDir.empty()) {
        fixtureDir = arg;
        } else {
        throw std::invalid_argument("unknown argument: " + std::string(arg));
        }
      }
    require(!benchmark || !fixtureDir.empty(), "--benchmark requires <fixture_dir>");

    if(!fixtureDir.empty())
      runFixtureParityAndBenchmark(fixtureDir, benchmark);

    const auto world  = Society::parseWorld(PolicyTestWorld, PolicyTestConfig);
    const auto layout = Society::featureLayout(world);

    TempDirGuard tmp("c2c4");
    const fs::path synthNetPath = tmp.dir / "synth_64.socnet";
    writeSyntheticSocnetV2(synthNetPath, layout, 64, 2651);
    const SmallNet::SocNet synthNet(synthNetPath);

    runC2Contracts(world, layout, synthNet);
    runC4Contracts(world, layout);
    runRegressionContracts(world, layout, synthNet, tmp.dir);

    std::cout << "PASS gothic-society-policy-contract\n";
    return 0;
    }
  catch(const std::exception& error) {
    std::cerr << "FAIL society_policy_contract: " << error.what() << '\n';
    return 1;
    }
  }
