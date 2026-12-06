#include "resources.h"
#include "resources_internal.h"
#include "contentcensus.h"
#include "loadprobe.h"
#include "modeldata.h"
#include "graphics/meshlevels.h"
#include "graphics/mesh/animation.h"
#include "graphics/mesh/animretarget.h"
#include "graphics/mesh/renderrig.h"
#include "utils/fileext.h"

#include <Tempest/Log>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif
#include <rapidjson/document.h>
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

using namespace Tempest;
using ResourcesInternal::contentGlbPath;
using ResourcesInternal::contentPath;
using ResourcesInternal::modelKey;
using ResourcesInternal::wayHeightFileStamp;

namespace ModelData { asset::ModelScript readScriptOverlay(const std::filesystem::path& file); }

namespace {

// "levels" of a record of meshes.json (graphics/meshlevels.h): up to MaxLevels {"glb": <path>, "px": <pixels>}, px
// falling, each GLB a file. A fault in those records discards the GLB levels. The optional last stage is read separately.
std::vector<std::pair<std::filesystem::path,float>> meshLevelFiles(const rapidjson::Value& value,
                                                                 const std::filesystem::path& root,
                                                                 std::string& error) {
  std::vector<std::pair<std::filesystem::path,float>> levels;
  if(!value.IsArray()) {
    error = "expected a list of {\"glb\": <path>, \"px\": <pixels>}";
    return {};
    }
  const auto impostorOnly = [](const rapidjson::Value& level) {
    return level.IsObject() && level.HasMember("impostor") && !level.HasMember("glb");
    };
  const auto count = std::count_if(value.Begin(),value.End(),[&](const auto& level) { return !impostorOnly(level); });
  if(count>ptrdiff_t(MeshLevels::MaxLevels)) {
    error = std::to_string(count)+" levels, at most "+std::to_string(MeshLevels::MaxLevels);
    return {};
    }
  for(rapidjson::SizeType i=0; i<value.Size(); ++i) {
    const auto& v    = value[i];
    if(impostorOnly(v))
      continue;
    const auto  name = "level "+std::to_string(i+1)+": ";
    if(!v.IsObject() || !v.HasMember("glb") || !v["glb"].IsString() || !v.HasMember("px")) {
      error = name+"expected {\"glb\": <path>, \"px\": <pixels>}";
      return {};
      }
    const std::string path(v["glb"].GetString(),v["glb"].GetStringLength());
    if(!contentGlbPath(path)) {
      error = name+"invalid glb path \""+path+"\"";
      return {};
      }
    const double px = v["px"].IsNumber() ? v["px"].GetDouble() : -1.0;
    if(!(px>0) || !std::isfinite(px) || px>1e6) {
      error = name+"px must be a positive number of pixels";
      return {};
      }
    if(!levels.empty() && !(float(px)<levels.back().second)) {
      error = name+"px "+std::to_string(float(px))+" is not less than the previous level's "+
              std::to_string(levels.back().second)+": the levels go from the finest";
      return {};
      }
    const auto file = (root/std::filesystem::path(path)).lexically_normal();
    std::error_code ec;
    if(!std::filesystem::is_regular_file(file,ec)) {
      error = name+"no file \""+file.string()+"\"";
      return {};
      }
    levels.emplace_back(file,float(px));
    }
  return levels;
  }

float parseImpostorMaps(const rapidjson::Value& maps, const rapidjson::Value& pxOwner,
                        const std::filesystem::path& root, float maxPx,
                        std::array<std::filesystem::path,3>& files, std::string& error) {
  const double px = pxOwner.IsObject() && pxOwner.HasMember("px") && pxOwner["px"].IsNumber()
                    ? pxOwner["px"].GetDouble() : -1.0;
  if(!(px>0.0) || !std::isfinite(px) || px>1e6 || (maxPx>0.f && !(float(px)<maxPx))) {
    error = maxPx>0.f ? "px must be positive and less than the last GLB level's px"
                      : "px must be a positive number of pixels";
    return 0.f;
    }
  constexpr const char* names[] = {"albedo","surface","orm"};
  for(size_t i=0; i<files.size(); ++i) {
    if(!maps.IsObject() || !maps.HasMember(names[i]) || !maps[names[i]].IsString()) {
      error = std::string("expected a DDS path for ")+names[i];
      return 0.f;
      }
    const auto& field = maps[names[i]];
    const std::string path(field.GetString(),field.GetStringLength());
    if(!contentPath(path,"DDS")) {
      error = "invalid DDS path \""+path+"\"";
      return 0.f;
      }
    files[i] = (root/path).lexically_normal();
    }
  return float(px);
  }

float meshImpostorFiles(const rapidjson::Value& levels, const std::filesystem::path& root, float previous,
                        std::array<std::filesystem::path,3>& files, std::string& error) {
  for(auto it=levels.Begin(); it!=levels.End(); ++it) {
    if(!it->IsObject() || !it->HasMember("impostor"))
      continue;
    if(it+1!=levels.End() || it->HasMember("glb") || previous<=0.f) {
      error = "expected one impostor after the last GLB level";
      return 0.f;
      }
    return parseImpostorMaps((*it)["impostor"],*it,root,previous,files,error);
    }
  return 0.f;
  }

} // namespace

std::unique_ptr<Animation> Resources::implLoadAnimation(std::string name) {
  if(name.size()<4)
    return nullptr;

  FileExt::exchangeExt(name,"MDS","MSB");

  if(FileExt::hasExt(name,"MSB") || FileExt::hasExt(name,"MDS")) {
    asset::ModelScript own {};
    if(!loadModelScriptData(name,own))
      return nullptr;
    return std::unique_ptr<Animation>{new Animation(own,name.substr(0,name.size()-4),false)};
    }

  return nullptr;
  }

bool Resources::loadModelScriptData(std::string_view name, asset::ModelScript& out) {
  LoadProbe::Vobs::Scope probe("mesh_read");
  const auto file = baseModelFile(name);
  if(file.empty()) {
    const auto content = inst->contentModels.find(modelKey(name));
    if(isStandaloneMode() && content!=inst->contentModels.end()) {
      out = ModelData::readScript(content->second);
      return true;
      }
    return false;
    }
  try {
    out = ModelData::readScript(file);
    }
  catch(const std::exception& error) {
    if(inst->census) inst->census->missing(name,error.what());
    throw;
    }
  if(inst->census) inst->census->replaced(name,"base/models/"+file.filename().string());
  const auto content = inst->contentModels.find(modelKey(name));
  if(content!=inst->contentModels.end()) {
    try {
      auto overlay = ModelData::readScriptOverlay(content->second);
      for(const auto& animation:overlay.animations)
        if(std::any_of(out.aliases.begin(),out.aliases.end(),[&](const auto& alias) { return alias.name==animation.name; }))
          throw std::runtime_error("overlay animation changes kind: "+animation.name);
      for(const auto& alias:overlay.aliases)
        if(std::any_of(out.animations.begin(),out.animations.end(),[&](const auto& animation) { return animation.name==alias.name; }))
          throw std::runtime_error("overlay alias changes kind: "+alias.name);
      const auto merge = [](auto& base, auto& additions) {
        for(auto& entry:additions) {
          const auto found = std::find_if(base.begin(),base.end(),[&](const auto& old) {
            return old.name==entry.name;
            });
          if(found==base.end()) base.push_back(std::move(entry));
          else *found = std::move(entry);
          }
        };
      merge(out.animations,overlay.animations);
      merge(out.aliases,overlay.aliases);
      if(inst->census) inst->census->replaced(name,content->second.generic_string());
      }
    catch(const std::exception& error) {
      Log::e("content models: skipping \"",std::filesystem::absolute(content->second).string(),"\": ",error.what());
      }
    }
  return true;
  }

void Resources::indexContentModels() {
  contentModels.clear();
  renderRigs.reset();
  std::filesystem::path rigFile;
  for(const auto& root : contentDirs()) {
    const auto folder = root/"models";
    const auto index = folder/"models.json";
    std::ifstream file(index,std::ios::binary);
    if(!file) {
      std::error_code ec;
      if(std::filesystem::exists(index,ec) || ec)
        Log::e("content models: cannot read \"",index.string(),"\"");
      }
    else try {
      const std::string text{std::istreambuf_iterator<char>(file),std::istreambuf_iterator<char>()};
      rapidjson::Document table;
      table.Parse<rapidjson::kParseValidateEncodingFlag>(text.data(),text.size());
      if(table.HasParseError() || !table.IsObject() ||
         !table.HasMember("format") || !table["format"].IsString() ||
         std::string_view(table["format"].GetString(),table["format"].GetStringLength())!="gothic-models" ||
         !table.HasMember("version") || !table["version"].IsUint() || table["version"].GetUint()!=1 ||
         !table.HasMember("files") || !table["files"].IsObject())
        throw std::runtime_error("expected gothic-models index version 1 with files object");
      for(const auto& entry:table["files"].GetObject()) {
        const std::string key(entry.name.GetString(),entry.name.GetStringLength());
        if(key.empty() || key.find_first_of("/\\")!=std::string::npos || key.find('\0')!=std::string::npos ||
           key!=modelKey(key) || !entry.value.IsString()) {
          Log::e("content models: invalid entry \"",key,"\" in \"",index.string(),"\"");
          continue;
          }
        const std::string path(entry.value.GetString(),entry.value.GetStringLength());
        const std::filesystem::path relative(path);
        if(path.empty() || path.find('\0')!=std::string::npos || path.find('\\')!=std::string::npos ||
           relative.is_absolute() || relative.has_root_name() ||
           std::any_of(relative.begin(),relative.end(),[](const auto& part) { return part==".."; })) {
          Log::e("content models: invalid path for \"",key,"\" in \"",index.string(),"\"");
          continue;
          }
        if(!isStandaloneMode() && (FileExt::hasExt(key,"MSB") || FileExt::hasExt(key,"MDS")) && baseModels.files.count(key)==0) {
          Log::e("content models: warning: no base script for overlay \"",(folder/relative).string(),"\" (",key,")");
          continue;
          }
        contentModels.insert_or_assign(key,folder/relative);
        }
      }
    catch(const std::exception& error) {
      Log::e("content models: \"",index.string(),"\": ",error.what());
      }
    std::error_code ec;
    if(std::filesystem::is_regular_file(folder/"render-rigs.json", ec))
      rigFile = folder/"render-rigs.json";
    }
  if(!rigFile.empty())
    indexRenderRigs(rigFile);
  }

void Resources::indexMeshOverrides() {
  for(const auto& baseRoot : contentDirs()) {
    const auto root = baseRoot / "meshes";
    std::ifstream file(root/"meshes.json",std::ios::binary);
    if(!file)
      continue;
    const std::string text{std::istreambuf_iterator<char>(file),std::istreambuf_iterator<char>()};
    rapidjson::Document table;
    table.Parse<rapidjson::kParseValidateEncodingFlag>(text.data(),text.size());
    if(table.HasParseError() || !table.IsObject()) {
      Log::e("meshes: invalid meshes.json in \"",root.string(),"\"");
      continue;
      }
    size_t count = 0;
    for(const auto& entry:table.GetObject()) {
    std::string key(entry.name.GetString(),entry.name.GetStringLength());
    if(key.empty() || key.find('\0')!=std::string::npos || key.find_first_of("/\\")!=std::string::npos ||
       std::filesystem::path(key).has_extension() || !entry.value.IsObject() ||
       !entry.value.HasMember("glb") || !entry.value["glb"].IsString()) {
      Log::e("meshes: invalid entry \"",key,"\"");
      continue;
      }
    const auto& value = entry.value["glb"];
    const std::string path(value.GetString(),value.GetStringLength());
    const std::filesystem::path relative(path);
    if(!contentGlbPath(path)) {
      Log::e("meshes: invalid glb path for \"",key,"\"");
      continue;
      }
    for(auto& c:key)
      c = char(std::toupper(uint8_t(c)));
    const auto meshFile=(root/relative).lexically_normal();
    MeshOverride mesh = {
      meshFile,
      (std::filesystem::path("meshes")/relative).lexically_normal().generic_string(),
      wayHeightFileStamp(meshFile)
      };
    if(entry.value.HasMember("hierarchy")) {
      const auto& hVal = entry.value["hierarchy"];
      const auto hPath = hVal.IsString() ? std::string(hVal.GetString(),hVal.GetStringLength()) : std::string();
      if(contentPath(hPath,"JSON"))
        mesh.hierarchy = (root/hPath).lexically_normal();
      else
        Log::e("meshes: invalid hierarchy path for \"",key,"\"");
      }
    if(entry.value.HasMember("animations")) {
      const auto& animField = entry.value["animations"];
      auto addAnimPath = [&](const rapidjson::Value& item) {
        const auto ap = item.IsString() ? std::string(item.GetString(), item.GetStringLength()) : std::string();
        if(contentPath(ap,"JSON") || contentPath(ap,"GLB"))
          mesh.animations.push_back((root/ap).lexically_normal());
        else
          Log::e("meshes: invalid animations path for \"",key,"\"");
        };
      if(animField.IsBool()) {
        mesh.useDefaultAnimations = animField.GetBool();
        } else if(animField.IsString()) {
        addAnimPath(animField);
        } else if(animField.IsArray()) {
        for(rapidjson::SizeType ai = 0; ai < animField.Size(); ++ai)
          addAnimPath(animField[ai]);
        } else {
        Log::e("meshes: invalid animations field for \"",key,"\"");
        }
      }
    if(entry.value.HasMember("levels")) {
      mesh.hasLevels = true;
      std::string error;
      const auto& levels = entry.value["levels"];
      mesh.levels = meshLevelFiles(levels,root,error);
      if(!error.empty())
        Log::e("meshes: the levels of \"",key,"\" are not used: ",error);
      else {
        mesh.impostor.px = meshImpostorFiles(levels,root,mesh.levels.empty() ? 0.f : mesh.levels.back().second,
                                            mesh.impostor.files,error);
        if(!error.empty())
          Log::e("meshes: the impostor of \"",key,"\" is not used: ",error);
        }
      }
    if(entry.value.HasMember("impostor")) {
      if(mesh.hasLevels) {
        Log::e("meshes: the impostor of \"",key,"\" is not used: top-level impostor cannot be combined with levels");
        } else {
        std::string error;
        const auto& imp = entry.value["impostor"];
        mesh.impostor.px = parseImpostorMaps(imp,imp,root,0.f,mesh.impostor.files,error);
        if(!error.empty())
          Log::e("meshes: the impostor of \"",key,"\" is not used: ",error);
        }
      }
      meshOverrides[std::move(key)] = std::move(mesh);
      ++count;
      }
    Log::i("meshes: ",count," entries from \"",root.string(),"\"");
    }
  }

const GltfAnimationLibrary* Resources::implLoadAnimationLibrary(const std::filesystem::path& path) {
  std::lock_guard<std::recursive_mutex> guard(sync);
  const std::string key = path.lexically_normal().generic_string();
  if(auto it = animLibCache.find(key); it != animLibCache.end())
    return it->second.get();
  try {
    auto lib = std::make_unique<GltfAnimationLibrary>(AnimRetarget::loadLibrary(path));
    const auto* ptr = lib.get();
    animLibCache.emplace(key, std::move(lib));
    Log::i("animations: loaded ", ptr->clips.size(), " clips from \"", path.string(), "\"");
    return ptr;
    }
  catch(const std::exception& error) {
    Log::e("animations: unable to load library \"", path.string(), "\": ", error.what());
    animLibCache.emplace(key, nullptr);
    return nullptr;
    }
  }

std::filesystem::path Resources::defaultHumanoidAnimLibrary() const {
  std::error_code ec;
  const auto dirs = contentDirs();
  for(auto it = dirs.rbegin(); it != dirs.rend(); ++it) {
    const auto glbPath = (*it) / "animations" / "humanoid_base.glb";
    if(std::filesystem::is_regular_file(glbPath, ec))
      return glbPath;
    const auto jsonPath = (*it) / "animations" / "humanoid_base.json";
    if(std::filesystem::is_regular_file(jsonPath, ec))
      return jsonPath;
    }
  return {};
  }
