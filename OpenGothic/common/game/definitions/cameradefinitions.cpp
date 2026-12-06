#include "cameradefinitions.h"
#include "cameradefinitiondata.h"
#include <Tempest/Log>
#include "asset/worldtypes.h"

#include "basestore.h"
#include "contentcensus.h"
#include "resources.h"
#include "worlddata.h"
#include "utils/ascii.h"
#include "utils/string_frm.h"
#include "utils/utf8path.h"

#include <rapidjson/document.h>
#include <rapidjson/error/en.h>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <system_error>
#include <type_traits>
#include <vector>

using namespace Tempest;

namespace {

namespace fs = std::filesystem;

std::string normalizeKey(std::string_view raw) {
  std::string out;
  out.reserve(raw.size());
  for(char c : raw) {
    if(c != '_')
      out.push_back(GothicText::asciiUpper(c));
    }
  return out;
  }

bool readFileBytes(const fs::path& path, std::string& out) {
  std::ifstream input(path, std::ios::binary | std::ios::ate);
  if(!input)
    return false;
  const auto sz = input.tellg();
  if(sz < 0)
    return false;
  out.resize(size_t(sz));
  input.seekg(0, std::ios::beg);
  if(sz > 0 && !input.read(out.data(), sz))
    return false;
  return true;
  }

bool applyCameraField(Def::Camera& cam, std::string_view fieldName, const rapidjson::Value& val) {
  const std::string norm = normalizeKey(fieldName);

  auto setFloat = [&](float& dst) -> bool {
    if(!val.IsNumber())
      return false;
    const double d = val.GetDouble();
    if(!std::isfinite(d) || std::abs(d) > double(std::numeric_limits<float>::max()))
      return false;
    dst = float(d);
    return true;
    };

  auto setInt = [&](int32_t& dst) -> bool {
    if(val.IsBool()) {
      dst = val.GetBool() ? 1 : 0;
      return true;
      }
    if(val.IsInt()) {
      dst = val.GetInt();
      return true;
      }
    return false;
    };

  auto setField = [&](auto& dst) -> bool {
    using T = std::decay_t<decltype(dst)>;
    if constexpr (std::is_same_v<T, float>)
      return setFloat(dst);
    else
      return setInt(dst);
    };

#define CAM_APPLY(type, field, extent, symbol) \
  if(norm == symbol) \
    return setField(cam.field);
  DEF_CAMERA_FIELDS(CAM_APPLY)
#undef CAM_APPLY

  return false;
  }

void applyCameraEntry(std::string_view rawName,
                      const rapidjson::Value& obj,
                      std::vector<std::pair<std::string, Def::Camera>>& cameras,
                      const fs::path& sourcePath) {
  if(!obj.IsObject()) {
    Log::e("cameras: expected object entry in ", FileUtil::pathToUtf8(sourcePath));
    return;
    }

  const std::string key = Resources::toUpperAscii(rawName);
  if(key.empty()) {
    Log::e("cameras: empty camera name in ", FileUtil::pathToUtf8(sourcePath));
    return;
    }

  Def::Camera* target = nullptr;
  for(auto& row : cameras) {
    if(row.first == key) {
      target = &row.second;
      break;
      }
    }

  Def::Camera cam = target != nullptr ? *target : Def::Camera{};
  for(auto it = obj.MemberBegin(); it != obj.MemberEnd(); ++it) {
    const std::string_view fname(it->name.GetString(), it->name.GetStringLength());
    if(normalizeKey(fname) == "NAME")
      continue;
    if(!applyCameraField(cam, fname, it->value))
      Log::e("cameras: ignored/invalid field '", std::string(fname), "' on ", key, " in ", FileUtil::pathToUtf8(sourcePath));
    }

  if(target != nullptr)
    *target = cam;
  else
    cameras.emplace_back(key, cam);
  }

void loadCamerasJsonFile(const fs::path& file, std::vector<std::pair<std::string, Def::Camera>>& cameras) {
  std::error_code ec;
  if(!fs::is_regular_file(file, ec) || ec)
    return;

  std::string bytes;
  if(!readFileBytes(file, bytes)) {
    Log::e("cameras: cannot read ", FileUtil::pathToUtf8(file));
    return;
    }

  rapidjson::Document doc;
  doc.Parse<rapidjson::kParseFullPrecisionFlag | rapidjson::kParseValidateEncodingFlag>(bytes.data(), bytes.size());
  if(doc.HasParseError()) {
    Log::e("cameras: JSON parse error in ", FileUtil::pathToUtf8(file), ": ",
           rapidjson::GetParseError_En(doc.GetParseError()));
    return;
    }

  auto processArray = [&](const rapidjson::Value& arr) {
    for(const auto& entry : arr.GetArray()) {
      if(!entry.IsObject())
        continue;
      const auto* nameMem = entry.HasMember("name") ? &entry["name"]
                          : (entry.HasMember("NAME") ? &entry["NAME"] : nullptr);
      if(nameMem == nullptr || !nameMem->IsString()) {
        Log::e("cameras: entry missing string 'name' in ", FileUtil::pathToUtf8(file));
        continue;
        }
      applyCameraEntry(std::string_view(nameMem->GetString(), nameMem->GetStringLength()), entry, cameras, file);
      }
    };

  if(doc.IsArray()) {
    processArray(doc);
    return;
    }

  if(!doc.IsObject()) {
    Log::e("cameras: expected JSON object or array in ", FileUtil::pathToUtf8(file));
    return;
    }

  const rapidjson::Value* list = nullptr;
  for(const char* key : {"presets", "cameras"}) {
    if(doc.HasMember(key)) {
      list = &doc[key];
      break;
      }
    }

  if(list != nullptr) {
    if(list->IsArray()) {
      processArray(*list);
      } else if(list->IsObject()) {
      for(auto it = list->MemberBegin(); it != list->MemberEnd(); ++it)
        applyCameraEntry(std::string_view(it->name.GetString(), it->name.GetStringLength()), it->value, cameras, file);
      } else {
      Log::e("cameras: expected array or object collection in ", FileUtil::pathToUtf8(file));
      }
    return;
    }

  for(auto it = doc.MemberBegin(); it != doc.MemberEnd(); ++it) {
    const std::string_view key(it->name.GetString(), it->name.GetStringLength());
    if((key == "format" || key == "version") && !it->value.IsObject())
      continue;
    applyCameraEntry(key, it->value, cameras, file);
    }
  }

bool sameNormalizedPath(const fs::path& a, const fs::path& b) {
  if(a.empty() || b.empty())
    return false;
  return a.lexically_normal() == b.lexically_normal();
  }

void loadCameraOverlays(std::vector<std::pair<std::string, Def::Camera>>& cameras) {
  const auto baseContentDir = Resources::contentDir();
  const auto contentDirs    = Resources::contentDirs();
  const auto& dataDirs      = Resources::modDataDirs();
  const auto& packageDirs   = Resources::packageDirs();

  if(!packageDirs.empty()) {
    std::vector<bool> usedContent(contentDirs.size(), false);
    std::vector<bool> usedData(dataDirs.size(), false);

    auto markContent = [&](const fs::path& dir) {
      for(size_t i = 0; i < contentDirs.size(); ++i) {
        if(sameNormalizedPath(contentDirs[i], dir))
          usedContent[i] = true;
        }
      };
    auto markData = [&](const fs::path& dir) {
      for(size_t i = 0; i < dataDirs.size(); ++i) {
        if(sameNormalizedPath(dataDirs[i], dir))
          usedData[i] = true;
        }
      };

    if(!baseContentDir.empty()) {
      bool covered = false;
      for(const auto& pkg : packageDirs) {
        if(sameNormalizedPath(pkg, baseContentDir) || sameNormalizedPath(pkg / "content", baseContentDir)) {
          covered = true;
          break;
          }
        }
      if(!covered) {
        loadCamerasJsonFile(baseContentDir / "cameras.json", cameras);
        markContent(baseContentDir);
        }
      }

    std::error_code ec;
    for(const auto& pkgRoot : packageDirs) {
      if(pkgRoot.empty())
        continue;
      const fs::path pkgData = pkgRoot / "data";
      bool hasData = fs::is_directory(pkgData, ec) && !ec;
      for(size_t i = 0; !hasData && i < dataDirs.size(); ++i) {
        if(sameNormalizedPath(dataDirs[i], pkgData))
          hasData = true;
        }
      if(hasData) {
        loadCamerasJsonFile(pkgData / "cameras.json", cameras);
        markData(pkgData);
        }

      bool directContent = false;
      for(size_t i = 0; i < contentDirs.size(); ++i) {
        if(sameNormalizedPath(contentDirs[i], pkgRoot)) {
          directContent = true;
          break;
          }
        }
      if(directContent) {
        loadCamerasJsonFile(pkgRoot / "cameras.json", cameras);
        markContent(pkgRoot);
        }

      const fs::path pkgContent = pkgRoot / "content";
      bool hasContent = fs::is_directory(pkgContent, ec) && !ec;
      for(size_t i = 0; !hasContent && i < contentDirs.size(); ++i) {
        if(sameNormalizedPath(contentDirs[i], pkgContent))
          hasContent = true;
        }
      if(hasContent) {
        loadCamerasJsonFile(pkgContent / "cameras.json", cameras);
        markContent(pkgContent);
        }
      }

    for(size_t i = 0; i < contentDirs.size(); ++i) {
      if(!usedContent[i] && !contentDirs[i].empty())
        loadCamerasJsonFile(contentDirs[i] / "cameras.json", cameras);
      }
    for(size_t i = 0; i < dataDirs.size(); ++i) {
      if(!usedData[i] && !dataDirs[i].empty())
        loadCamerasJsonFile(dataDirs[i] / "cameras.json", cameras);
      }
    return;
    }

  std::vector<bool> usedData(dataDirs.size(), false);

  for(const auto& contentRoot : contentDirs) {
    if(contentRoot.empty())
      continue;
    const fs::path pkgRoot = (contentRoot.filename() == "content") ? contentRoot.parent_path() : contentRoot;
    for(size_t i = 0; i < dataDirs.size(); ++i) {
      if(!usedData[i] && dataDirs[i].filename() == "data" && dataDirs[i].parent_path() == pkgRoot) {
        loadCamerasJsonFile(dataDirs[i] / "cameras.json", cameras);
        usedData[i] = true;
        }
      }
    loadCamerasJsonFile(contentRoot / "cameras.json", cameras);
    }

  for(size_t i = 0; i < dataDirs.size(); ++i) {
    if(!usedData[i] && !dataDirs[i].empty())
      loadCamerasJsonFile(dataDirs[i] / "cameras.json", cameras);
    }
  }

void seedStandaloneDefaults(std::vector<std::pair<std::string, Def::Camera>>& cameras) {
  Def::Camera def{};
  def.best_range      = 3.2f;
  def.min_range       = 1.5f;
  def.max_range       = 6.5f;
  def.best_elevation  = 18.f;
  def.min_elevation   = -35.f;
  def.max_elevation   = 70.f;
  def.min_azimuth     = -180.f;
  def.max_azimuth     = 180.f;
  def.target_offset_y = 140.f;
  def.velo_trans      = 30.f;
  def.velo_rot        = 18.f;
  def.translate       = 1;
  def.rotate          = 1;
  def.collision       = 1;

  Def::Camera back = def;
  back.best_azimuth = 180.f;

  Def::Camera fp = def;
  fp.best_range = 0.f;
  fp.min_range  = 0.f;
  fp.max_range  = 0.f;

  cameras.emplace_back("CAMMODNORMAL",      def);
  cameras.emplace_back("CAMMODDIALOG",      def);
  cameras.emplace_back("CAMMODINVENTORY",   def);
  cameras.emplace_back("CAMMODMELEE",       def);
  cameras.emplace_back("CAMMODMAGIC",       def);
  cameras.emplace_back("CAMMODRANGED",      def);
  cameras.emplace_back("CAMMODDEATH",       def);
  cameras.emplace_back("CAMMODSWIM",        def);
  cameras.emplace_back("CAMMODDIVE",        def);
  cameras.emplace_back("CAMMODFALL",        def);
  cameras.emplace_back("CAMMODLOOKBACK",    back);
  cameras.emplace_back("CAMMODFIRSTPERSON", fp);
  }

} // namespace

CameraDefinitions::CameraDefinitions() {
  if(Resources::isStandaloneMode()) {
    seedStandaloneDefaults(cameras);
    } else {
    constexpr auto program = CameraDefinitionData::stockProgram;
    const auto base = Resources::baseDir();
    const auto section = CameraDefinitionData::section(base,program);
    try {
      cameras = CameraDefinitionData::read(base,program);
      }
    catch(const std::runtime_error& error) {
      throw BaseStore::Error(section.string()+": "+error.what());
      }
    if(cameras.empty())
      throw BaseStore::Error(section.string()+": empty camera catalog");
    if(auto* census = Resources::contentCensus())
      census->replaced("Camera.dat","base/"+section.lexically_relative(base).generic_string());
    }

  loadCameraOverlays(cameras);

  camModDialog    = getCam("CAMMODDIALOG");
  camModInventory = getCam("CAMMODINVENTORY");
  camModNormal    = getCam("CAMMODNORMAL");
  camModBack      = getCam("CAMMODLOOKBACK");
  camModFp        = getCam("CAMMODFIRSTPERSON");
  camModDeath     = getCam("CAMMODDEATH");
  camModMelee     = getCam("CAMMODMELEE");
  camModRange     = getCam("CAMMODRANGED");
  camModMage      = getCam("CAMMODMAGIC");
  camModSwim      = getCam("CAMMODSWIM");
  camModDive      = getCam("CAMMODDIVE");
  camModFall      = getCam("CAMMODFALL");

  if(Resources::isStandaloneMode())
    return;

  // dialog presets: unused yet
  std::vector<asset::VCutsceneCamera> dialogCameras;
  try {
    WorldData::ZenFile base;
    if(Resources::loadBaseZen("DialogCams.ZEN","cameras",base)) {
      for(const auto& camera:base.vobs)
        dialogCameras.push_back(*std::dynamic_pointer_cast<asset::VCutsceneCamera>(camera));
      return;
      }
    Log::e("unable to load base dialog cameras");
    }
  catch(...) {
    Log::e("unable to load Zen-file: \"DialogCams.ZEN\"");
    }
  }

const Def::Camera& CameraDefinitions::mobsiCam(std::string_view tag, std::string_view pos) const {
  if(!pos.empty()) {
    string_frm name("CAMMODMOB",tag,'_',pos);
    if(auto* c = find(name))
      return *c;
    }

  string_frm name("CAMMODMOB",tag);
  if(auto* c = find(name))
    return *c;
  if(auto* c = find("CAMMODMOBDEFAULT"))
    return *c;
  return camModNormal;
  }

Def::Camera CameraDefinitions::getCam(std::string_view name) {
  for(auto& i:cameras)
    if(i.first==name)
      return i.second;

  return {};
  }

const Def::Camera* CameraDefinitions::find(std::string_view name) const {
  for(auto& i:cameras)
    if(i.first==name)
      return &i.second;
  return nullptr;
  }
