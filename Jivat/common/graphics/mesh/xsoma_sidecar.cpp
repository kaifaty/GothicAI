#include "xsoma_sidecar.h"

#include "animretarget.h"
#include "animsample.h"
#include "commandline.h"
#include "motionmatch.h"
#include "resources.h"
#include "skeleton.h"
#include "skeletonprofile.h"
#include "stopfoot.h"
#include "utils/ascii.h"
#include "utils/fileext.h"
#include "utils/utf8path.h"

#include <Tempest/Log>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <limits>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <utility>
#include <vector>

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif
#include <rapidjson/document.h>
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace {

std::atomic<int> gXsomaSidecarOverride{-1}; // -1 = env, 0 = disabled, 1 = enabled
std::atomic<int> gXsomaSidecarEnv{-1};      // -1 = not read yet, 0 = disabled, 1 = enabled

// Asked for every pose on every worker, and getenv takes a process-wide lock on Windows.
bool enabledByEnv() {
  int v = gXsomaSidecarEnv.load(std::memory_order_relaxed);
  if(v < 0) {
    const char* env = std::getenv("JIVAT_XSOMA_SIDECAR");
    v = (env != nullptr && std::string_view(env) == "0") ? 0 : 1;
    gXsomaSidecarEnv.store(v, std::memory_order_relaxed);
    }
  return v != 0;
  }

std::string toUpperAscii(std::string_view s) {
  std::string out(s);
  for(char& c : out)
    c = GothicText::asciiUpper(c);
  return out;
  }

bool startsWithBip01(std::string_view name) {
  if(name.size() < 5)
    return false;
  static constexpr char Prefix[] = "BIP01";
  for(size_t i = 0; i < 5; ++i) {
    if(GothicText::asciiUpper(name[i]) != Prefix[i])
      return false;
    }
  return true;
  }

std::filesystem::path normalizeDir(std::filesystem::path path) {
  path = path.lexically_normal();
  if(path.filename().empty() && path.has_parent_path())
    path = path.parent_path();
  return path;
  }

bool isSafeRelativeXsomaPath(std::string_view raw, std::filesystem::path& outRel) {
  outRel.clear();
  if(raw.empty() || raw.find('\0') != std::string_view::npos)
    return false;
  std::string norm(raw);
  std::replace(norm.begin(), norm.end(), '\\', '/');
  if(norm.front() == '/' || norm.back() == '/')
    return false;
  if(norm.size() >= 2 && std::isalpha(static_cast<unsigned char>(norm[0])) && norm[1] == ':')
    return false;
  while(norm.size() >= 2 && norm[0] == '.' && norm[1] == '/')
    norm.erase(0, 2);
  if(norm.empty() || norm == "." || norm.front() == '/' || norm.back() == '/')
    return false;

  const auto rel = FileUtil::pathFromUtf8(norm);
  if(rel.is_absolute() || rel.has_root_name() || rel.has_root_directory())
    return false;
  for(const auto& part : rel) {
    if(part == ".." || part == ".")
      return false;
    }

  const std::string ext = toUpperAscii(FileUtil::pathToUtf8(rel.extension()));
  if(ext != ".GLB" && ext != ".JSON" && ext != ".PARKOURCLIPS")
    return false;

  outRel = rel;
  return true;
  }

bool isContainedInRoot(const std::filesystem::path& candidate,
                       const std::filesystem::path& rootCanon) {
  std::error_code ec;
  const auto candCanon = std::filesystem::weakly_canonical(candidate, ec);
  if(ec || candCanon.empty())
    return false;
  const auto rel = candCanon.lexically_relative(rootCanon);
  if(rel.empty() || rel.is_absolute())
    return false;
  for(const auto& part : rel) {
    if(part == "..")
      return false;
    }
  return true;
  }

bool parseCanonicalKey(std::string_view raw, std::string& outUpperKey) {
  outUpperKey.clear();
  if(raw.empty() || raw.find('\0') != std::string_view::npos ||
     raw.find('/') != std::string_view::npos || raw.find('\\') != std::string_view::npos)
    return false;
  outUpperKey = toUpperAscii(raw);
  const size_t colon = outUpperKey.find(':');
  if(colon == std::string::npos || colon == 0 || colon + 1 >= outUpperKey.size())
    return false;
  return true;
  }

bool parseIntFrameList(const rapidjson::Value& arr, std::vector<int32_t>& out) {
  if(!arr.IsArray())
    return false;
  out.clear();
  out.reserve(arr.Size());
  for(rapidjson::SizeType i = 0; i < arr.Size(); ++i) {
    if(!arr[i].IsInt())
      return false;
    out.push_back(arr[i].GetInt());
    }
  return true;
  }

bool parseStringField(const rapidjson::Value& obj, const char* primary, const char* fallback,
                      std::string& out, bool allowEmpty = false) {
  const char* key = nullptr;
  if(obj.HasMember(primary))
    key = primary;
  else if(fallback != nullptr && obj.HasMember(fallback))
    key = fallback;
  else
    return false;

  const auto& v = obj[key];
  if(!v.IsString())
    return false;
  const std::string_view sv(v.GetString(), v.GetStringLength());
  if(sv.find('\0') != std::string_view::npos)
    return false;
  if(!allowEmpty && sv.empty())
    return false;
  out.assign(sv.data(), sv.size());
  return true;
  }

bool parseEventsObject(const rapidjson::Value& ev, XsomaSidecar::EventOverrides& out, std::string& err) {
  if(!ev.IsObject()) {
    err = "events must be an object";
    return false;
    }

  if(ev.HasMember("opt_frame")) {
    out.hasOptFrame = true;
    if(!parseIntFrameList(ev["opt_frame"], out.optFrame)) {
      err = "events.opt_frame must be an integer array";
      return false;
      }
    }
  if(ev.HasMember("hit_end")) {
    out.hasHitEnd = true;
    if(!parseIntFrameList(ev["hit_end"], out.hitEnd)) {
      err = "events.hit_end must be an integer array";
      return false;
      }
    }
  if(ev.HasMember("parry_frame")) {
    out.hasParryFrame = true;
    if(!parseIntFrameList(ev["parry_frame"], out.parryFrame)) {
      err = "events.parry_frame must be an integer array";
      return false;
      }
    }
  if(ev.HasMember("combo_window")) {
    out.hasComboWindow = true;
    if(!parseIntFrameList(ev["combo_window"], out.comboWindow)) {
      err = "events.combo_window must be an integer array";
      return false;
      }
    }

  auto parseSfxArray = [&](const char* field, bool& hasFlag, auto& vec) -> bool {
    if(!ev.HasMember(field))
      return true;
    hasFlag = true;
    const auto& arr = ev[field];
    if(!arr.IsArray()) {
      err = std::string("events.") + field + " must be an array";
      return false;
      }
    vec.clear();
    vec.reserve(arr.Size());
    for(rapidjson::SizeType i = 0; i < arr.Size(); ++i) {
      const auto& item = arr[i];
      if(!item.IsObject() || !item.HasMember("frame") || !item["frame"].IsInt()) {
        err = std::string("events.") + field + " item missing integer frame";
        return false;
        }
      using Elem = typename std::remove_reference_t<decltype(vec)>::value_type;
      Elem s{};
      s.frame = item["frame"].GetInt();
      if(item.HasMember("empty_slot")) {
        if(!item["empty_slot"].IsBool()) {
          err = std::string("events.") + field + " item empty_slot must be boolean";
          return false;
          }
        s.empty_slot = item["empty_slot"].GetBool();
        }
      if(!parseStringField(item, "id", "name", s.name, s.empty_slot)) {
        err = std::string("events.") + field + " item missing string id";
        return false;
        }
      if(item.HasMember("range")) {
        if(!item["range"].IsNumber()) {
          err = std::string("events.") + field + " item range must be numeric";
          return false;
          }
        const double r = item["range"].GetDouble();
        if(!std::isfinite(r) || r < 0.0) {
          err = std::string("events.") + field + " item range must be non-negative finite";
          return false;
          }
        s.range = float(r);
        }
      vec.push_back(std::move(s));
      }
    return true;
    };

  if(!parseSfxArray("sfx", out.hasSfx, out.sfx))
    return false;
  if(!parseSfxArray("sfx_ground", out.hasSfxGround, out.sfxGround))
    return false;

  if(ev.HasMember("pfx")) {
    out.hasPfx = true;
    const auto& arr = ev["pfx"];
    if(!arr.IsArray()) {
      err = "events.pfx must be an array";
      return false;
      }
    out.pfx.clear();
    out.pfx.reserve(arr.Size());
    for(rapidjson::SizeType i = 0; i < arr.Size(); ++i) {
      const auto& item = arr[i];
      if(!item.IsObject() || !item.HasMember("frame") || !item["frame"].IsInt()) {
        err = "events.pfx item missing integer frame";
        return false;
        }
      asset::MdsParticleEffect p{};
      p.frame = item["frame"].GetInt();
      if(!parseStringField(item, "id", "name", p.name)) {
        err = "events.pfx item missing string id";
        return false;
        }
      if(item.HasMember("index")) {
        if(!item["index"].IsInt()) {
          err = "events.pfx item index must be integer";
          return false;
          }
        p.index = item["index"].GetInt();
        }
      if(item.HasMember("position")) {
        if(!item["position"].IsString()) {
          err = "events.pfx item position must be string";
          return false;
          }
        p.position.assign(item["position"].GetString(), item["position"].GetStringLength());
        }
      if(item.HasMember("attached")) {
        if(!item["attached"].IsBool()) {
          err = "events.pfx item attached must be boolean";
          return false;
          }
        p.attached = item["attached"].GetBool();
        }
      out.pfx.push_back(std::move(p));
      }
    }

  if(ev.HasMember("pfx_stop")) {
    out.hasPfxStop = true;
    const auto& arr = ev["pfx_stop"];
    if(!arr.IsArray()) {
      err = "events.pfx_stop must be an array";
      return false;
      }
    out.pfxStop.clear();
    out.pfxStop.reserve(arr.Size());
    for(rapidjson::SizeType i = 0; i < arr.Size(); ++i) {
      const auto& item = arr[i];
      if(!item.IsObject() || !item.HasMember("frame") || !item["frame"].IsInt()) {
        err = "events.pfx_stop item missing integer frame";
        return false;
        }
      asset::MdsParticleEffectStop s{};
      s.frame = item["frame"].GetInt();
      if(item.HasMember("index")) {
        if(!item["index"].IsInt()) {
          err = "events.pfx_stop item index must be integer";
          return false;
          }
        s.index = item["index"].GetInt();
        }
      out.pfxStop.push_back(s);
      }
    }

  if(ev.HasMember("morph")) {
    out.hasMorph = true;
    const auto& arr = ev["morph"];
    if(!arr.IsArray()) {
      err = "events.morph must be an array";
      return false;
      }
    out.morph.clear();
    out.morph.reserve(arr.Size());
    for(rapidjson::SizeType i = 0; i < arr.Size(); ++i) {
      const auto& item = arr[i];
      if(!item.IsObject() || !item.HasMember("frame") || !item["frame"].IsInt()) {
        err = "events.morph item missing integer frame";
        return false;
        }
      asset::MdsMorphAnimation m{};
      m.frame = item["frame"].GetInt();
      if(!parseStringField(item, "animation", "id", m.animation)) {
        err = "events.morph item missing string animation";
        return false;
        }
      if(item.HasMember("node")) {
        if(!item["node"].IsString()) {
          err = "events.morph item node must be string";
          return false;
          }
        m.node.assign(item["node"].GetString(), item["node"].GetStringLength());
        }
      out.morph.push_back(std::move(m));
      }
    }

  if(ev.HasMember("tremors")) {
    out.hasTremors = true;
    const auto& arr = ev["tremors"];
    if(!arr.IsArray()) {
      err = "events.tremors must be an array";
      return false;
      }
    out.tremors.clear();
    out.tremors.reserve(arr.Size());
    for(rapidjson::SizeType i = 0; i < arr.Size(); ++i) {
      const auto& item = arr[i];
      if(!item.IsObject() || !item.HasMember("frame") || !item["frame"].IsInt()) {
        err = "events.tremors item missing integer frame";
        return false;
        }
      asset::MdsCameraTremor t{};
      t.frame = item["frame"].GetInt();
      auto readIntField = [&](const char* fname, int32_t& dst) -> bool {
        if(!item.HasMember(fname))
          return true;
        if(!item[fname].IsInt())
          return false;
        dst = item[fname].GetInt();
        return true;
        };
      if(!readIntField("field1", t.field1) || !readIntField("field2", t.field2) ||
         !readIntField("field3", t.field3) || !readIntField("field4", t.field4)) {
        err = "events.tremors item field must be integer";
        return false;
        }
      out.tremors.push_back(t);
      }
    }

  return true;
  }

void parseManifestFile(const std::filesystem::path& manifestPath,
                       const std::filesystem::path& xsomaDir,
                       const std::filesystem::path& xsomaRootCanon,
                       bool isMainManifest,
                       XsomaSidecar::ManifestIndex& outIndex) {
  std::ifstream in(manifestPath, std::ios::binary);
  if(!in) {
    if(isMainManifest)
      Tempest::Log::e("xsoma: cannot read \"", FileUtil::pathToUtf8(manifestPath), "\"");
    return;
    }

  const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  rapidjson::Document doc;
  doc.Parse<rapidjson::kParseValidateEncodingFlag>(text.data(), text.size());
  if(doc.HasParseError() || !doc.IsObject()) {
    if(isMainManifest)
      Tempest::Log::e("xsoma: invalid JSON in \"", FileUtil::pathToUtf8(manifestPath), "\"");
    return;
    }

  if(!doc.HasMember("format") || !doc["format"].IsString() ||
     std::string_view(doc["format"].GetString(), doc["format"].GetStringLength()) != "gothic-xsoma-animations") {
    if(isMainManifest)
      Tempest::Log::e("xsoma: expected format \"gothic-xsoma-animations\" in \"",
                      FileUtil::pathToUtf8(manifestPath), "\"");
    return;
    }

  if(!doc.HasMember("version") || !doc["version"].IsUint() || doc["version"].GetUint() != 1u) {
    Tempest::Log::e("xsoma: unsupported manifest version in \"", FileUtil::pathToUtf8(manifestPath), "\"");
    return;
    }

  std::string skeletonName = "HUM_RIG_SOMA.MDH";
  if(doc.HasMember("skeleton")) {
    std::string rawSkel;
    if(!parseStringField(doc, "skeleton", nullptr, rawSkel) ||
       rawSkel.find('/') != std::string::npos || rawSkel.find('\\') != std::string::npos) {
      Tempest::Log::e("xsoma: invalid skeleton in \"", FileUtil::pathToUtf8(manifestPath), "\"");
      return;
      }
    skeletonName = toUpperAscii(rawSkel);
    }

  if(!doc.HasMember("clips") || !doc["clips"].IsObject()) {
    Tempest::Log::e("xsoma: missing clips object in \"", FileUtil::pathToUtf8(manifestPath), "\"");
    return;
    }

  const auto pathStr = FileUtil::pathToUtf8(manifestPath);

  for(auto m = doc["clips"].MemberBegin(); m != doc["clips"].MemberEnd(); ++m) {
    const std::string_view rawKey(m->name.GetString(), m->name.GetStringLength());
    std::string canonicalKey;
    if(!parseCanonicalKey(rawKey, canonicalKey)) {
      Tempest::Log::e("xsoma: invalid clip key \"", std::string(rawKey), "\" in \"", pathStr, "\"");
      continue;
      }
    if(!m->value.IsObject()) {
      Tempest::Log::e("xsoma: clip entry \"", canonicalKey, "\" must be an object in \"", pathStr, "\"");
      continue;
      }

    const auto& obj = m->value;
    std::string rawFile;
    if(!parseStringField(obj, "file", nullptr, rawFile)) {
      Tempest::Log::e("xsoma: clip \"", canonicalKey, "\" missing valid string file in \"", pathStr, "\"");
      continue;
      }

    std::filesystem::path relFile;
    if(!isSafeRelativeXsomaPath(rawFile, relFile)) {
      Tempest::Log::e("xsoma: unsafe or unsupported file path \"", rawFile, "\" for \"",
                      canonicalKey, "\" in \"", pathStr, "\"");
      continue;
      }
    const auto resolvedFile = (xsomaDir / relFile).lexically_normal();
    if(!isContainedInRoot(resolvedFile, xsomaRootCanon)) {
      Tempest::Log::e("xsoma: file path escapes xsoma root \"", rawFile, "\" for \"",
                      canonicalKey, "\" in \"", pathStr, "\"");
      continue;
      }

    XsomaSidecar::ManifestClipEntry entry;
    entry.key          = canonicalKey;
    entry.skeletonName = skeletonName;
    entry.file         = resolvedFile;
    entry.xsomaRootDir = xsomaRootCanon;

    if(obj.HasMember("clip")) {
      if(!parseStringField(obj, "clip", nullptr, entry.clip)) {
        Tempest::Log::e("xsoma: invalid clip field for \"", canonicalKey, "\" in \"", pathStr, "\"");
        continue;
        }
      }

    if(obj.HasMember("layer_mask")) {
      std::string maskStr;
      if(!parseStringField(obj, "layer_mask", nullptr, maskStr)) {
        Tempest::Log::e("xsoma: invalid layer_mask for \"", canonicalKey, "\" in \"", pathStr, "\"");
        continue;
        }
      const std::string maskUpper = toUpperAscii(maskStr);
      if(maskUpper == "FULL_BODY")
        entry.layerMask = Animation::XsomaClipData::LayerMask::FullBody;
      else if(maskUpper == "UPPER_BODY")
        entry.layerMask = Animation::XsomaClipData::LayerMask::UpperBody;
      else {
        Tempest::Log::e("xsoma: unknown layer_mask \"", maskStr, "\" for \"", canonicalKey, "\" in \"", pathStr, "\"");
        continue;
        }
      }

    if(obj.HasMember("mask_root")) {
      if(!parseStringField(obj, "mask_root", nullptr, entry.maskRootBone)) {
        Tempest::Log::e("xsoma: invalid mask_root for \"", canonicalKey, "\" in \"", pathStr, "\"");
        continue;
        }
      }

    if(obj.HasMember("fps")) {
      if(!obj["fps"].IsNumber()) {
        Tempest::Log::e("xsoma: non-numeric fps for \"", canonicalKey, "\" in \"", pathStr, "\"");
        continue;
        }
      const double fpsD = obj["fps"].GetDouble();
      if(!std::isfinite(fpsD) || fpsD <= 0.0) {
        Tempest::Log::e("xsoma: invalid fps (", fpsD, ") for \"", canonicalKey, "\" in \"", pathStr, "\"");
        continue;
        }
      entry.fps = float(fpsD);
      }

    if(obj.HasMember("loop")) {
      if(!obj["loop"].IsBool()) {
        Tempest::Log::e("xsoma: non-boolean loop for \"", canonicalKey, "\" in \"", pathStr, "\"");
        continue;
        }
      entry.loop = obj["loop"].GetBool();
      }

    auto readBlendMs = [&](const char* field, std::optional<uint64_t>& dst) -> bool {
      if(!obj.HasMember(field))
        return true;
      const auto& v = obj[field];
      if(v.IsUint64()) {
        dst = v.GetUint64();
        return true;
        }
      if(!v.IsNumber())
        return false;
      const double d = v.GetDouble();
      if(!std::isfinite(d) || d < 0.0 || d > static_cast<double>(std::numeric_limits<int64_t>::max() / 2))
        return false;
      dst = static_cast<uint64_t>(std::llround(d));
      return true;
      };

    if(!readBlendMs("blend_in_ms", entry.blendInMs) || !readBlendMs("blend_out_ms", entry.blendOutMs)) {
      Tempest::Log::e("xsoma: invalid blend_in_ms/blend_out_ms for \"", canonicalKey, "\" in \"", pathStr, "\"");
      continue;
      }

    if(obj.HasMember("root_motion")) {
      const auto& rm = obj["root_motion"];
      if(!rm.IsObject()) {
        Tempest::Log::e("xsoma: root_motion must be an object for \"", canonicalKey, "\" in \"", pathStr, "\"");
        continue;
        }
      if(rm.HasMember("enabled")) {
        if(!rm["enabled"].IsBool()) {
          Tempest::Log::e("xsoma: root_motion.enabled must be boolean for \"", canonicalKey, "\" in \"", pathStr, "\"");
          continue;
          }
        entry.rootMotionEnabled = rm["enabled"].GetBool();
        }
      if(rm.HasMember("scale")) {
        if(!rm["scale"].IsNumber()) {
          Tempest::Log::e("xsoma: root_motion.scale must be numeric for \"", canonicalKey, "\" in \"", pathStr, "\"");
          continue;
          }
        const double sc = rm["scale"].GetDouble();
        if(!std::isfinite(sc)) {
          Tempest::Log::e("xsoma: root_motion.scale must be finite for \"", canonicalKey, "\" in \"", pathStr, "\"");
          continue;
          }
        entry.rootMotionScale = float(sc);
        }
      }

    if(obj.HasMember("events")) {
      std::string err;
      if(!parseEventsObject(obj["events"], entry.events, err)) {
        Tempest::Log::e("xsoma: ", err, " for \"", canonicalKey, "\" in \"", pathStr, "\"");
        continue;
        }
      }

    outIndex.clips.insert_or_assign(entry.key, std::move(entry));
    }
  }

std::string stripLastExtUpper(std::string_view name) {
  const auto sep = name.find_last_of("/\\");
  if(sep != std::string_view::npos)
    name.remove_prefix(sep + 1);
  const auto dot = name.find_last_of('.');
  if(dot != std::string_view::npos && dot > 0)
    name = name.substr(0, dot);
  return toUpperAscii(name);
  }

bool hasPelvisOrRootRole(const SkeletonProfile& profile) {
  return profile.find(BoneRole::Pelvis) != SkeletonProfile::Invalid ||
         profile.find(BoneRole::Root) != SkeletonProfile::Invalid;
  }

bool hasSpineOrLimbRole(const SkeletonProfile& profile) {
  return profile.find(BoneRole::Spine) != SkeletonProfile::Invalid ||
         profile.find(BoneRole::Spine1) != SkeletonProfile::Invalid ||
         profile.find(BoneRole::Chest) != SkeletonProfile::Invalid ||
         profile.find(BoneRole::LeftThigh) != SkeletonProfile::Invalid ||
         profile.find(BoneRole::RightThigh) != SkeletonProfile::Invalid ||
         profile.find(BoneRole::LeftUpperArm) != SkeletonProfile::Invalid ||
         profile.find(BoneRole::RightUpperArm) != SkeletonProfile::Invalid;
  }

} // namespace

namespace XsomaSidecar {

bool enabled() {
  if(CommandLine::hasInstance() && !CommandLine::inst().doRenderRig())
    return false;
  const int ov = gXsomaSidecarOverride.load(std::memory_order_relaxed);
  if(ov == 0)
    return false;
  return ov > 0 || enabledByEnv();
  }

void setEnabled(bool e) {
  gXsomaSidecarOverride.store(e ? 1 : 0, std::memory_order_relaxed);
  }

void resetEnabled() {
  gXsomaSidecarEnv.store(-1, std::memory_order_relaxed);
  gXsomaSidecarOverride.store(-1, std::memory_order_relaxed);
  }

const ManifestClipEntry* ManifestIndex::find(std::string_view key) const {
  if(key.empty())
    return nullptr;
  auto it = clips.find(std::string(key));
  if(it != clips.end())
    return &it->second;
  return nullptr;
  }

void scanManifests(const std::vector<std::filesystem::path>& contentRoots,
                   const std::filesystem::path& baseContentRoot,
                   ManifestIndex& outIndex) {
  outIndex.clear();

  std::error_code baseEc;
  const auto baseCanon = baseContentRoot.empty()
                             ? std::filesystem::path()
                             : std::filesystem::weakly_canonical(baseContentRoot, baseEc);
  const auto baseLex   = normalizeDir(baseContentRoot);

  // Process content layers lowest-to-highest (matching Resources::contentDirs() and indexMeshOverrides())
  // so higher-priority mods and JIVAT_CONTENT overwrite lower-priority layers deterministically.
  for(const auto& root : contentRoots) {
    if(root.empty())
      continue;
    if(!baseContentRoot.empty()) {
      std::error_code ec;
      const auto canon = std::filesystem::weakly_canonical(root, ec);
      if((!baseCanon.empty() && !ec && canon == baseCanon) || normalizeDir(root) == baseLex)
        continue;
      }

    const auto xsomaDir = root / "animations" / "xsoma";
    std::error_code ec;
    if(!std::filesystem::is_directory(xsomaDir, ec) || ec)
      continue;

    auto xsomaRootCanon = std::filesystem::weakly_canonical(xsomaDir, ec);
    if(ec || xsomaRootCanon.empty())
      xsomaRootCanon = xsomaDir.lexically_normal();

    std::vector<std::filesystem::path> subManifests;
    std::filesystem::path              mainManifest;

    for(const auto& dirEntry : std::filesystem::directory_iterator(xsomaDir, ec)) {
      if(ec)
        break;
      std::error_code fileEc;
      if(!dirEntry.is_regular_file(fileEc) || fileEc)
        continue;
      const auto& p = dirEntry.path();
      if(!isContainedInRoot(p, xsomaRootCanon))
        continue;
      const std::string ext = toUpperAscii(FileUtil::pathToUtf8(p.extension()));
      if(ext != ".JSON")
        continue;
      const std::string fnameUpper = toUpperAscii(FileUtil::pathToUtf8(p.filename()));
      if(fnameUpper == "MANIFEST.JSON")
        mainManifest = p;
      else
        subManifests.push_back(p);
      }

    std::sort(subManifests.begin(), subManifests.end(),
              [](const std::filesystem::path& a, const std::filesystem::path& b) {
                return FileUtil::pathToUtf8(a.filename()) < FileUtil::pathToUtf8(b.filename());
              });

    for(const auto& p : subManifests)
      parseManifestFile(p, xsomaDir, xsomaRootCanon, false, outIndex);
    if(!mainManifest.empty())
      parseManifestFile(mainManifest, xsomaDir, xsomaRootCanon, true, outIndex);
    }

  outIndex.indexed = true;
  }

std::shared_ptr<const Animation::XsomaClipData> buildClipData(
    const ManifestClipEntry& entry,
    std::string_view stemKey,
    std::string_view aniName,
    const Animation::Sequence& seq,
    const LoadCallbacks& callbacks) {
  if(!seq.data) {
    Tempest::Log::e("xsoma: missing base sequence data for \"", std::string(stemKey), "\"");
    return nullptr;
    }

  std::error_code ec;
  if(!std::filesystem::is_regular_file(entry.file, ec) || ec || !isContainedInRoot(entry.file, entry.xsomaRootDir)) {
    Tempest::Log::e("xsoma: clip file missing or invalid \"", FileUtil::pathToUtf8(entry.file),
                    "\" for \"", std::string(stemKey), "\"");
    return nullptr;
    }

  if(!callbacks.loadTargetSkeleton) {
    Tempest::Log::e("xsoma: skeleton loader callback unavailable for \"", std::string(stemKey), "\"");
    return nullptr;
    }
  const Skeleton* dstSkel = callbacks.loadTargetSkeleton(entry.skeletonName);
  if(dstSkel == nullptr || dstSkel->nodes.empty()) {
    Tempest::Log::e("xsoma: target skeleton \"", entry.skeletonName, "\" unavailable for \"",
                    std::string(stemKey), "\"");
    return nullptr;
    }

  const auto layerMask = entry.layerMask.value_or(
      seq.layer > 1u ? Animation::XsomaClipData::LayerMask::UpperBody
                     : Animation::XsomaClipData::LayerMask::FullBody);

  const std::string wantClip = !entry.clip.empty() ? entry.clip : std::string(aniName);
  const std::string ext      = toUpperAscii(FileUtil::pathToUtf8(entry.file.extension()));

  std::vector<uint32_t>               xsomaNodeIndex;
  std::vector<asset::AnimationSample> xsomaSamples;
  uint32_t                            newNumFrames = 0;
  float                               sourceFps    = 0.f;
  std::vector<Tempest::Vec3>          bankRootTrack;

  if(ext == ".PARKOURCLIPS") {
    if(!callbacks.loadMotionBank) {
      Tempest::Log::e("xsoma: motion bank loader unavailable for \"", std::string(stemKey), "\"");
      return nullptr;
      }
    const auto bank = callbacks.loadMotionBank(entry.file);
    if(!bank || !bank->isLoaded() || bank->clipCount() == 0) {
      Tempest::Log::e("xsoma: unable to load parkourclips \"", FileUtil::pathToUtf8(entry.file),
                      "\" for \"", std::string(stemKey), "\"");
      return nullptr;
      }
    for(const auto& jname : bank->jointNames()) {
      if(startsWithBip01(jname)) {
        Tempest::Log::e("xsoma: rejecting BIP01 track \"", jname, "\" in \"",
                        FileUtil::pathToUtf8(entry.file), "\" for \"", std::string(stemKey), "\"");
        return nullptr;
        }
      }

    int32_t clipIdx = bank->findClipByName(wantClip);
    if(clipIdx < 0) {
      const std::string wantUpper = toUpperAscii(wantClip);
      for(size_t i = 0; i < bank->clipCount(); ++i) {
        if(toUpperAscii(bank->clip(i).name) == wantUpper) {
          clipIdx = int32_t(i);
          break;
          }
        }
      }
    if(clipIdx < 0 && entry.clip.empty() && bank->clipCount() == 1)
      clipIdx = 0;
    if(clipIdx < 0) {
      Tempest::Log::e("xsoma: clip \"", wantClip, "\" not found in \"",
                      FileUtil::pathToUtf8(entry.file), "\" for \"", std::string(stemKey), "\"");
      return nullptr;
      }

    const auto skelMap = bank->bindSkeletonShared(*dstSkel);
    if(!skelMap || !skelMap->valid) {
      Tempest::Log::e("xsoma: unable to bind parkourclips \"", FileUtil::pathToUtf8(entry.file),
                      "\" onto \"", entry.skeletonName, "\" for \"", std::string(stemKey), "\"");
      return nullptr;
      }

    const size_t dstNumBones = dstSkel->nodes.size();
    std::vector<uint8_t> used(dstNumBones, 0);
    for(int32_t sb : skelMap->jointToSkelBone) {
      if(sb >= 0 && size_t(sb) < dstNumBones)
        used[size_t(sb)] = 1;
      }
    if(skelMap->hipsBone < dstNumBones)
      used[skelMap->hipsBone] = 1;

    for(size_t b = 0; b < dstNumBones; ++b) {
      if(used[b])
        xsomaNodeIndex.push_back(uint32_t(b));
      }
    if(xsomaNodeIndex.empty()) {
      Tempest::Log::e("xsoma: zero matched bones in \"", FileUtil::pathToUtf8(entry.file),
                      "\" for \"", std::string(stemKey), "\"");
      return nullptr;
      }

    const auto& bankClip = bank->clip(size_t(clipIdx));
    newNumFrames = bankClip.frameCount;
    sourceFps    = bank->fps();
    if(newNumFrames == 0 || !std::isfinite(sourceFps) || sourceFps <= 0.f) {
      Tempest::Log::e("xsoma: invalid frameCount/fps in \"", FileUtil::pathToUtf8(entry.file),
                      "\" for \"", std::string(stemKey), "\"");
      return nullptr;
      }

    std::vector<asset::AnimationSample> frameBuf(dstNumBones);
    xsomaSamples.resize(size_t(newNumFrames) * xsomaNodeIndex.size());
    bankRootTrack.resize(newNumFrames);
    float accX = 0.f, accY = 0.f, accZ = 0.f, accYaw = 0.f;
    for(uint32_t f = 0; f < newNumFrames; ++f) {
      bank->sampleFramePair(*skelMap, size_t(clipIdx), f, f, 0.f, frameBuf.data(), dstNumBones);
      const size_t rowBase = size_t(f) * xsomaNodeIndex.size();
      for(size_t col = 0; col < xsomaNodeIndex.size(); ++col)
        xsomaSamples[rowBase + col] = frameBuf[xsomaNodeIndex[col]];
      if(f > 0) {
        const auto rd = bank->rootDelta(size_t(bankClip.startFrame) + size_t(f - 1));
        const float c = std::cos(accYaw);
        const float s = std::sin(accYaw);
        accX   += c * rd.dxCm + s * rd.dzCm;
        accY   += rd.dyCm;
        accZ   += -s * rd.dxCm + c * rd.dzCm;
        accYaw += rd.dyawRad;
        }
      bankRootTrack[f] = Tempest::Vec3(accX, accY, accZ);
      }
    } else {
    if(!callbacks.loadAnimLibrary) {
      Tempest::Log::e("xsoma: animation library loader unavailable for \"", std::string(stemKey), "\"");
      return nullptr;
      }
    const GltfAnimationLibrary* lib = callbacks.loadAnimLibrary(entry.file);
    if(lib == nullptr || lib->clips.empty()) {
      Tempest::Log::e("xsoma: unable to load library \"", FileUtil::pathToUtf8(entry.file),
                      "\" for \"", std::string(stemKey), "\"");
      return nullptr;
      }

    const std::string wantUpper = toUpperAscii(wantClip);
    size_t clipIdx = size_t(-1);
    for(size_t i = 0; i < lib->clips.size(); ++i) {
      if(toUpperAscii(lib->clips[i].name) == wantUpper) {
        clipIdx = i;
        break;
        }
      }
    if(clipIdx == size_t(-1) && entry.clip.empty() && lib->clips.size() == 1)
      clipIdx = 0;
    if(clipIdx == size_t(-1)) {
      Tempest::Log::e("xsoma: clip \"", wantClip, "\" not found in \"",
                      FileUtil::pathToUtf8(entry.file), "\" for \"", std::string(stemKey), "\"");
      return nullptr;
      }

    const auto& srcClip = lib->clips[clipIdx];
    const size_t srcNodeCount = srcClip.node_indices.size();
    if(srcClip.frame_count == 0 || srcNodeCount == 0 || !std::isfinite(srcClip.fps) || srcClip.fps <= 0.f ||
       srcClip.samples.size() < size_t(srcClip.frame_count) * srcNodeCount) {
      Tempest::Log::e("xsoma: invalid clip data in \"", FileUtil::pathToUtf8(entry.file),
                      "\" for \"", std::string(stemKey), "\"");
      return nullptr;
      }

    const size_t dstNumBones = dstSkel->nodes.size();
    std::unordered_map<std::string, size_t> dstUpperMap;
    dstUpperMap.reserve(dstNumBones);
    for(size_t d = 0; d < dstNumBones; ++d)
      dstUpperMap.try_emplace(toUpperAscii(dstSkel->nodes[d].name), d);

    std::vector<bool> dstUsed(dstNumBones, false);
    std::vector<std::pair<uint32_t, size_t>> mapping;
    mapping.reserve(srcNodeCount);

    for(size_t k = 0; k < srcNodeCount; ++k) {
      const uint32_t si = srcClip.node_indices[k];
      if(si >= lib->hierarchy.nodes.size()) {
        Tempest::Log::e("xsoma: out-of-range node index in \"", FileUtil::pathToUtf8(entry.file),
                        "\" for \"", std::string(stemKey), "\"");
        return nullptr;
        }
      const std::string& srcBone = lib->hierarchy.nodes[si].name;
      if(startsWithBip01(srcBone)) {
        Tempest::Log::e("xsoma: rejecting BIP01 track \"", srcBone, "\" in \"",
                        FileUtil::pathToUtf8(entry.file), "\" for \"", std::string(stemKey), "\"");
        return nullptr;
        }

      size_t di = dstSkel->findNode(srcBone);
      if(di >= dstNumBones) {
        auto it = dstUpperMap.find(toUpperAscii(srcBone));
        if(it != dstUpperMap.end())
          di = it->second;
        }
      if(di >= dstNumBones)
        continue;
      if(startsWithBip01(dstSkel->nodes[di].name)) {
        Tempest::Log::e("xsoma: rejecting BIP01 target bone \"", dstSkel->nodes[di].name, "\" for \"",
                        std::string(stemKey), "\"");
        return nullptr;
        }
      if(!dstUsed[di]) {
        dstUsed[di] = true;
        mapping.emplace_back(uint32_t(di), k);
        }
      }

    if(mapping.empty()) {
      Tempest::Log::e("xsoma: zero bones matched target \"", entry.skeletonName, "\" in \"",
                      FileUtil::pathToUtf8(entry.file), "\" for \"", std::string(stemKey), "\"");
      return nullptr;
      }

    if(layerMask == Animation::XsomaClipData::LayerMask::FullBody) {
      size_t hipsIdx = dstSkel->findRole(BoneRole::Pelvis);
      if(hipsIdx >= dstNumBones)
        hipsIdx = dstSkel->findNode("Hips");
      size_t rootIdx = dstSkel->findRole(BoneRole::Root);
      if(rootIdx >= dstNumBones)
        rootIdx = dstSkel->findNode("Root");

      const bool hasMatchedHipsOrRoot =
          (hipsIdx < dstNumBones && dstUsed[hipsIdx]) ||
          (rootIdx < dstNumBones && dstUsed[rootIdx]);
      const bool dstHumanoid = dstSkel->skeletonProfile().isHumanoid();
      const bool srcHumanoid = lib->profile.isHumanoid() ||
                               (hasPelvisOrRootRole(lib->profile) && hasSpineOrLimbRole(lib->profile));
      if(!hasMatchedHipsOrRoot || !dstHumanoid || !srcHumanoid) {
        Tempest::Log::e("xsoma: full_body clip \"", std::string(stemKey), "\" from \"",
                        FileUtil::pathToUtf8(entry.file), "\" failed Hips/Root or humanoid profile check");
        return nullptr;
        }
      }

    std::sort(mapping.begin(), mapping.end(),
              [](const std::pair<uint32_t, size_t>& a, const std::pair<uint32_t, size_t>& b) {
                return a.first < b.first;
              });

    newNumFrames = srcClip.frame_count;
    sourceFps    = srcClip.fps;
    xsomaNodeIndex.resize(mapping.size());
    for(size_t c = 0; c < mapping.size(); ++c)
      xsomaNodeIndex[c] = mapping[c].first;

    xsomaSamples.resize(size_t(newNumFrames) * mapping.size());
    for(uint32_t f = 0; f < newNumFrames; ++f) {
      const size_t srcBase = size_t(f) * srcNodeCount;
      const size_t dstBase = size_t(f) * mapping.size();
      for(size_t c = 0; c < mapping.size(); ++c)
        xsomaSamples[dstBase + c] = srcClip.samples[srcBase + mapping[c].second];
      }
    }

  const float newFps = entry.fps.value_or(sourceFps);
  if(newNumFrames == 0 || !std::isfinite(newFps) || newFps <= 0.f) {
    Tempest::Log::e("xsoma: invalid newNumFrames/newFps for \"", std::string(stemKey), "\"");
    return nullptr;
    }

  auto out = std::make_shared<Animation::XsomaClipData>();
  out->key            = std::string(stemKey);
  out->skeletonName   = entry.skeletonName;
  out->layerMask      = layerMask;
  out->maskRootBone   = entry.maskRootBone;
  out->loop           = entry.loop.value_or(seq.animCls == Animation::Loop);
  out->blendInMs      = entry.blendInMs.value_or(seq.blendIn);
  out->blendOutMs     = entry.blendOutMs.value_or(seq.blendOut);
  out->xsomaNodeIndex = std::move(xsomaNodeIndex);
  out->xsomaSamples   = std::move(xsomaSamples);

  // Build temporary MdsAnimation from base AnimData (without mutating seq.data), scale, then apply manifest overrides.
  const auto& base = *seq.data;
  const uint32_t oldNumFrames = base.numFrames > 0
                                    ? base.numFrames
                                    : (base.lastFrame >= base.firstFrame
                                           ? uint32_t(base.lastFrame - base.firstFrame + 1)
                                           : 1u);

  asset::MdsAnimation hdr{};
  hdr.name        = seq.name;
  hdr.layer       = seq.layer;
  hdr.next        = seq.next;
  hdr.blend_in    = float(seq.blendIn) / 1000.f;
  hdr.blend_out   = float(seq.blendOut) / 1000.f;
  hdr.flags       = seq.flags;
  hdr.direction   = seq.reverse ? asset::AnimationDirection::BACKWARD : asset::AnimationDirection::FORWARD;
  hdr.first_frame = int32_t(base.firstFrame);
  hdr.last_frame  = int32_t(base.lastFrame);
  hdr.fps         = base.fpsRate > 0.f ? base.fpsRate : 25.f;
  hdr.events      = base.events;
  hdr.sfx         = base.sfx;
  hdr.sfx_ground  = base.gfx;
  hdr.morph       = base.mmStartAni;
  for(const auto& p : base.pfx) {
    if(p.pfxStop) {
      asset::MdsParticleEffectStop st{};
      st.frame = p.frame;
      st.index = p.index;
      hdr.pfx_stop.push_back(st);
      } else {
      hdr.pfx.push_back(static_cast<const asset::MdsParticleEffect&>(p));
      }
    }

  AnimRetarget::scaleMdsEventsForClip(hdr, oldNumFrames, newNumFrames, newFps);

  const int32_t newLast = int32_t(newNumFrames - 1);
  auto clampFrame = [newLast](int32_t f) -> int32_t {
    return std::clamp<int32_t>(f, 0, newLast);
    };

  auto applyTagOverride = [&](asset::MdsEventType type, bool hasOverride, const std::vector<int32_t>& frames) {
    if(!hasOverride)
      return;
    hdr.events.erase(std::remove_if(hdr.events.begin(), hdr.events.end(),
                                    [type](const asset::MdsEventTag& tag) { return tag.type == type; }),
                     hdr.events.end());
    if(frames.empty())
      return;
    asset::MdsEventTag tag{};
    tag.type = type;
    tag.frames.reserve(frames.size());
    for(int32_t f : frames)
      tag.frames.push_back(clampFrame(f));
    tag.frame = tag.frames.front();
    hdr.events.push_back(std::move(tag));
    };

  applyTagOverride(asset::MdsEventType::OPTIMAL_FRAME, entry.events.hasOptFrame, entry.events.optFrame);
  applyTagOverride(asset::MdsEventType::HIT_END, entry.events.hasHitEnd, entry.events.hitEnd);
  applyTagOverride(asset::MdsEventType::PARRY_FRAME, entry.events.hasParryFrame, entry.events.parryFrame);
  applyTagOverride(asset::MdsEventType::COMBO_WINDOW, entry.events.hasComboWindow, entry.events.comboWindow);

  if(entry.events.hasSfx) {
    hdr.sfx = entry.events.sfx;
    for(auto& s : hdr.sfx)
      s.frame = clampFrame(s.frame);
    }
  if(entry.events.hasSfxGround) {
    hdr.sfx_ground = entry.events.sfxGround;
    for(auto& g : hdr.sfx_ground)
      g.frame = clampFrame(g.frame);
    }
  if(entry.events.hasPfx) {
    hdr.pfx = entry.events.pfx;
    for(auto& p : hdr.pfx)
      p.frame = clampFrame(p.frame);
    }
  if(entry.events.hasPfxStop) {
    hdr.pfx_stop = entry.events.pfxStop;
    for(auto& p : hdr.pfx_stop)
      p.frame = clampFrame(p.frame);
    }
  if(entry.events.hasMorph) {
    hdr.morph = entry.events.morph;
    for(auto& m : hdr.morph)
      m.frame = clampFrame(m.frame);
    }
  if(entry.events.hasTremors) {
    hdr.tremors = entry.events.tremors;
    for(auto& t : hdr.tremors)
      t.frame = clampFrame(t.frame);
    }

  out->timing.firstFrame = 0;
  out->timing.lastFrame  = newNumFrames - 1;
  out->timing.numFrames  = newNumFrames;
  out->timing.fpsRate    = newFps;
  out->timing.sparse     = AnimSample::sparse(newFps, newNumFrames);
  out->timing.events     = std::move(hdr.events);
  out->timing.sfx        = std::move(hdr.sfx);
  out->timing.gfx        = std::move(hdr.sfx_ground);
  out->timing.mmStartAni = std::move(hdr.morph);
  out->timing.tag        = base.tag;

  out->timing.pfx.resize(hdr.pfx.size() + hdr.pfx_stop.size());
  for(size_t i = 0; i < hdr.pfx.size(); ++i)
    static_cast<asset::MdsParticleEffect&>(out->timing.pfx[i]) = std::move(hdr.pfx[i]);
  for(size_t i = 0; i < hdr.pfx_stop.size(); ++i) {
    auto& pf   = out->timing.pfx[i + hdr.pfx.size()];
    pf.index   = hdr.pfx_stop[i].index;
    pf.frame   = hdr.pfx_stop[i].frame;
    pf.pfxStop = true;
    }
  std::stable_sort(out->timing.pfx.begin(), out->timing.pfx.end(),
                   [](const Animation::MdsParticleEffect& l, const Animation::MdsParticleEffect& r) {
                     return l.frame < r.frame;
                   });

  out->timing.setupEvents(out->timing.fpsRate);

  if(layerMask == Animation::XsomaClipData::LayerMask::UpperBody || !entry.rootMotionEnabled) {
    out->timing.hasMoveTr = false;
    out->timing.tr.clear();
    out->timing.moveTr    = {};
    out->timing.restFrame = 0;
    } else {
    size_t rootCol = size_t(-1);
    size_t hipsCol = size_t(-1);
    size_t rootNodeIdx = dstSkel->findRole(BoneRole::Root);
    if(rootNodeIdx >= dstSkel->nodes.size())
      rootNodeIdx = dstSkel->findNode("Root");
    size_t hipsNodeIdx = dstSkel->findRole(BoneRole::Pelvis);
    if(hipsNodeIdx >= dstSkel->nodes.size())
      hipsNodeIdx = dstSkel->findNode("Hips");

    for(size_t col = 0; col < out->xsomaNodeIndex.size(); ++col) {
      const size_t nodeIdx = out->xsomaNodeIndex[col];
      if(nodeIdx == rootNodeIdx)
        rootCol = col;
      if(nodeIdx == hipsNodeIdx)
        hipsCol = col;
      }

    size_t motionCol = size_t(-1);
    const size_t stride = out->xsomaNodeIndex.size();
    if(rootCol != size_t(-1)) {
      bool rootMoves = false;
      const auto& p0 = out->xsomaSamples[rootCol].position;
      for(uint32_t f = 1; f < newNumFrames; ++f) {
        const auto& pf = out->xsomaSamples[size_t(f) * stride + rootCol].position;
        if(std::fabs(pf.x - p0.x) > 1e-4f || std::fabs(pf.y - p0.y) > 1e-4f || std::fabs(pf.z - p0.z) > 1e-4f) {
          rootMoves = true;
          break;
          }
        }
      if(rootMoves || hipsCol == size_t(-1))
        motionCol = rootCol;
      }
    if(motionCol == size_t(-1))
      motionCol = hipsCol;

    if(!bankRootTrack.empty()) {
      const float scale = entry.rootMotionScale;
      const auto& a = bankRootTrack.front();
      const auto& b = bankRootTrack.back();
      out->timing.translate = a;
      out->timing.moveTr    = Tempest::Vec3((b.x - a.x) * scale, (b.y - a.y) * scale, (b.z - a.z) * scale);

      if(newNumFrames > 1) {
        out->timing.tr.resize(size_t(newNumFrames - 1));
        for(size_t r = 0; r < out->timing.tr.size(); ++r) {
          const auto& bi    = bankRootTrack[r];
          out->timing.tr[r] = Tempest::Vec3((bi.x - a.x) * scale, (bi.y - a.y) * scale, (bi.z - a.z) * scale);
          }
        std::vector<std::array<float, 2>> way(out->timing.tr.size());
        for(size_t i = 0; i < out->timing.tr.size(); ++i)
          way[i] = {out->timing.tr[i].x, out->timing.tr[i].z};
        out->timing.restFrame = StopFoot::restFrame(way, out->timing.moveTr.x, out->timing.moveTr.z, out->timing.fpsRate);

        static constexpr float eps = 0.4f;
        for(const auto& p : out->timing.tr) {
          if(std::fabs(p.x) < eps && std::fabs(p.y) < eps && std::fabs(p.z) < eps)
            continue;
          out->timing.hasMoveTr = true;
          break;
          }
        }
      } else if(motionCol != size_t(-1) && stride > 0) {
      const auto& a     = out->xsomaSamples[motionCol].position;
      const auto& b     = out->xsomaSamples[size_t(newNumFrames - 1) * stride + motionCol].position;
      const float scale = entry.rootMotionScale;

      out->timing.translate = Tempest::Vec3(a.x, a.y, a.z);
      out->timing.moveTr    = Tempest::Vec3((b.x - a.x) * scale, (b.y - a.y) * scale, (b.z - a.z) * scale);

      if(newNumFrames > 1) {
        out->timing.tr.resize(size_t(newNumFrames - 1));
        for(size_t r = 0; r < out->timing.tr.size(); ++r) {
          const auto& bi     = out->xsomaSamples[r * stride + motionCol].position;
          out->timing.tr[r]  = Tempest::Vec3((bi.x - a.x) * scale, (bi.y - a.y) * scale, (bi.z - a.z) * scale);
          }
        std::vector<std::array<float, 2>> way(out->timing.tr.size());
        for(size_t i = 0; i < out->timing.tr.size(); ++i)
          way[i] = {out->timing.tr[i].x, out->timing.tr[i].z};
        out->timing.restFrame = StopFoot::restFrame(way, out->timing.moveTr.x, out->timing.moveTr.z, out->timing.fpsRate);

        static constexpr float eps = 0.4f;
        for(const auto& p : out->timing.tr) {
          if(std::fabs(p.x) < eps && std::fabs(p.y) < eps && std::fabs(p.z) < eps)
            continue;
          out->timing.hasMoveTr = true;
          break;
          }
        }
      }
    }

  return out;
  }

void attachToAnimation(std::string_view animName,
                       Animation& anim,
                       const ManifestIndex& index,
                       const LoadCallbacks& callbacks) {
  const std::string stem = stripLastExtUpper(animName);
  const bool attachEnabled = enabled();

  for(auto& sq : anim.mutableSequences()) {
    sq.stemKey.clear();
    if(!stem.empty() && !sq.name.empty()) {
      sq.stemKey.reserve(stem.size() + 1 + sq.name.size());
      sq.stemKey.append(stem);
      sq.stemKey.push_back(':');
      sq.stemKey.append(sq.name);
      } else {
      sq.stemKey = sq.name;
      }

    if(!attachEnabled || sq.stemKey.empty()) {
      sq.xsoma.reset();
      continue;
      }

    const ManifestClipEntry* entry = index.find(sq.stemKey);
    std::string_view resolvedClipName = sq.name;
    if(entry == nullptr) {
      const std::string_view target = anim.aliasTarget(sq.name);
      if(!target.empty() && !stem.empty()) {
        std::string targetKey;
        targetKey.reserve(stem.size() + 1 + target.size());
        targetKey.append(stem);
        targetKey.push_back(':');
        targetKey.append(target);
        entry = index.find(targetKey);
        if(entry != nullptr)
          resolvedClipName = target;
        }
      }

    if(entry == nullptr) {
      sq.xsoma.reset();
      continue;
      }

    sq.xsoma = buildClipData(*entry, sq.stemKey, resolvedClipName, sq, callbacks);
    }
  }

} // namespace XsomaSidecar
