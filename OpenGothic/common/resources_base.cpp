#include "resources.h"
#include "physics/worldcollisionbundle.h"
#include "physics/worldcollisionmesh.h"
#include "resources_internal.h"
#include "commandline.h"
#include "contentcensus.h"
#include "gamebasecontent.h"
#include "worlddata.h"
#include "graphics/meshlevels.h"
#include "graphics/mesh/animretarget.h"
#include "graphics/mesh/protomesh.h"
#include "graphics/mesh/renderrig.h"
#include "utils/fileext.h"
#include "utils/gthfont.h"
#include "utils/utf8path.h"
#include "utils/userhome.h"
#include "enginefontdata.h"

#include <Tempest/Log>
#include <Tempest/MemReader>
#include <Tempest/TextCodec>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <system_error>

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif
#include <rapidjson/document.h>
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

using namespace Tempest;
using ResourcesInternal::modelKey;

namespace ResourcesInternal {
std::string modelKey(std::string_view name) {
  const auto separator = name.find_last_of("/\\");
  std::string key(separator==std::string_view::npos ? name : name.substr(separator+1));
  for(auto& c:key)
    c = char(std::toupper(static_cast<unsigned char>(c)));
  return key;
  }
}

namespace {
bool contentPath(const std::string& path, const char* ext) {
  const std::filesystem::path relative(path);
  if(path.empty() || path.find('\0')!=std::string::npos || relative.is_absolute() ||
     relative.has_root_name() || !FileExt::hasExt(path,ext))
    return false;
  for(const auto& part:relative)
    if(part=="..")
      return false;
  return true;
  }

bool contentGlbPath(const std::string& path) {
  return contentPath(path,"GLB");
  }

std::string wayHeightFileStamp(const std::filesystem::path& file) {
  try {
    namespace fs = std::filesystem;
    if(!fs::exists(file)) return "missing";
    if(!fs::is_regular_file(file)) return "other";
    return std::to_string(fs::file_size(file))+":"+
           std::to_string(std::chrono::duration_cast<std::chrono::nanoseconds>(
                            fs::last_write_time(file).time_since_epoch()).count());
    }
  catch(const std::filesystem::filesystem_error&) {
    return {};
    }
  }

}

std::filesystem::path Resources::worldContentDir(const std::filesystem::path& root, std::string_view world) {
  const auto separator = world.find_last_of("/\\");
  const std::string stem = std::filesystem::path(
      separator==std::string_view::npos ? world : world.substr(separator+1)).stem().string();
  std::string upper = stem;
  for(auto& c:upper)
    c = char(std::toupper(static_cast<unsigned char>(c)));
  const auto canonical = root/"worlds"/upper;
  if(root.empty())
    return canonical;
  std::error_code ec;
  if(std::filesystem::is_directory(canonical, ec))
    return canonical;
  if(!stem.empty() && stem != upper) {
    const auto exact = root/"worlds"/stem;
    if(std::filesystem::is_directory(exact, ec))
      return exact;
    std::string lower = stem;
    for(auto& c:lower)
      c = char(std::tolower(static_cast<unsigned char>(c)));
    if(lower != stem) {
      const auto low = root/"worlds"/lower;
      if(std::filesystem::is_directory(low, ec))
        return low;
      }
    }
  return canonical;
  }

void Resources::loadBase(BaseStore::Profile profile) {
  if(!inst->automaticBase.path.empty()) return;
  try {
    const auto gothic=std::filesystem::path(CommandLine::inst().rootPath());
    BaseImport::Files archives;
    const auto* explicitBase=std::getenv("OPENGOTHIC_BASE");
    const auto* fingerprint=std::getenv("OPENGOTHIC_BASE_FINGERPRINT");
    if(profile.catalogVersion==0 && ((explicitBase && *explicitBase) || !fingerprint || !*fingerprint))
      for(const auto& archive:BaseImport::runtimeArchives(gothic))
        if(!archive.mod) archives.emplace_back(archive.name,archive.size);
    inst->automaticBase=BaseStore::resolve(gothic,archives,
                                         [](std::string_view message) {
      Log::i(message);
      },{},profile);
    inst->indexBaseContent();
    BaseImport::Files identityLoose;
    const auto identity=BaseImport::readIdentity(inst->automaticBase.path);
    inst->baseFingerprint=identity.fingerprint;
    rapidjson::Document metadata;
    metadata.Parse(identity.json.data(),identity.json.size());
    inst->baseArchives.clear();
    for(const auto& archive:metadata["archives"].GetArray())
      inst->baseArchives.emplace_back(archive["name"].GetString(),archive["size"].GetUint64());
    std::sort(inst->baseArchives.begin(),inst->baseArchives.end());
    for(const auto& file:metadata["loose_files"].GetArray())
      identityLoose.emplace_back(file["path"].GetString(),file["size"].GetUint64());
    std::sort(identityLoose.begin(),identityLoose.end());
    const auto& validationArchives=inst->baseArchives;
    const auto validateLoose=[&](const BaseImport::Files& files, std::string_view family) {
      for(const auto& file:files) {
        if(!std::binary_search(identityLoose.begin(),identityLoose.end(),file))
          throw std::runtime_error("loose file differs from "+std::string(family)+" base index: "+file.first);
        }
      };
    inst->baseTextures.validate(validationArchives);
    inst->baseMeshes.validate(validationArchives);
    inst->baseZen.validate(validationArchives);
    validateLoose(inst->baseZen.looseFiles,"zen");
    inst->baseModels.validate(validationArchives);
    validateLoose(inst->baseModels.looseFiles,"models");
    inst->baseFonts.validate(validationArchives);
    validateLoose(inst->baseFonts.looseFiles,"fonts");
    if(const auto* game=GameBaseContent::inst())
      game->validate(validationArchives,validateLoose);
    if(inst->baseAudio.archives!=validationArchives)
      throw std::runtime_error("selected base archives differ from audio base index: "+inst->baseAudio.dir.string());
    validateLoose(inst->baseAudio.looseFiles,"audio");
    Log::i("base: ",inst->baseAudio.sounds.size()," sounds from \"",inst->baseAudio.dir.string(),"\"");
    if(inst->baseMusic.archives!=validationArchives)
      throw std::runtime_error("selected base archives differ from music base index: "+inst->baseMusic.dir.string());
    validateLoose(inst->baseMusic.looseFiles,"music");
    Log::i("base: ",inst->baseMusic.records.size()," music records from \"",inst->baseMusic.dir.string(),"\"");
    }
  catch(const std::exception& e) { throw BaseStore::Error(e.what()); }
  }

void Resources::initCensus() {
  const char* path = std::getenv("OPENGOTHIC_CENSUS");
  if(path==nullptr || path[0]=='\0')
    return;
  census = std::make_unique<ContentCensus>(path);
  }

void Resources::censusFile(std::u16string_view path) {
  if(inst==nullptr || inst->census==nullptr)
    return;
  const auto source = TextCodec::toUtf8(path);
  inst->census->opened(source,source);
  }

ContentCensus* Resources::contentCensus() {
  return inst->census.get();
  }

void Resources::censusProfile(std::string_view game, std::string_view outputUnits, int language) {
  if(inst!=nullptr && inst->census!=nullptr)
    inst->census->profile(game,outputUnits,language);
  }

const std::vector<std::pair<std::string,uintmax_t>>& Resources::baseArchiveFiles() {
  return inst->baseArchives;
  }

std::map<std::string,std::filesystem::path> Resources::meshReplacementFiles() {
  std::map<std::string,std::filesystem::path> ownMeshes;
  for(const auto& [key,mesh]:inst->meshOverrides)
    ownMeshes.emplace(key,mesh.file);
  return ownMeshes;
  }

bool Resources::loadBaseZen(std::string_view name, std::string_view kind, WorldData::ZenFile& out) {
  const auto& index = inst->baseZen;
  const auto separator = name.find_last_of("/\\");
  std::string key(separator==std::string_view::npos ? name : name.substr(separator+1));
  for(auto& c:key)
    c = char(std::toupper(static_cast<unsigned char>(c)));
  const auto found = index.files.find(key);
  try {
    if(found==index.files.end()) throw std::runtime_error("missing from base index");
    auto data = WorldData::readZen(index.dir/found->second);
    if(data.kind!=kind || data.source.world!=key)
      throw std::runtime_error("ZEN kind or source name differs from index");
    if(kind=="cameras")
      for(const auto& camera:data.vobs)
        if(!std::dynamic_pointer_cast<asset::VCutsceneCamera>(camera))
          throw std::runtime_error("invalid dialog camera class");
    out = std::move(data);
    if(inst->census)
      inst->census->replaced(key,"base/zen/"+found->second);
    return true;
    }
  catch(const std::exception& error) {
    Log::e("base: ",key,": ",error.what());
    if(inst->census) inst->census->missing(key,error.what());
    return false;
    }
  }

bool Resources::writeCensus() {
  return inst==nullptr || inst->census==nullptr || inst->census->write();
  }

bool Resources::hasWorld(std::string_view name) {
  const auto dir=worldContentDir({},name);
  if(inst->baseWorlds.contains(dir.filename().string()))
    return true;
  std::error_code ec;
  const auto extra = extraContentDirs();
  for(auto it = extra.rbegin(); it != extra.rend(); ++it) {
    const auto candidate = worldContentDir(*it, name) / "world.json";
    if(std::filesystem::is_regular_file(candidate, ec))
      return true;
    }
  return false;
  }

std::filesystem::path Resources::baseDir() {
  return inst->automaticBase.path;
  }

std::filesystem::path Resources::worldBaseDir(std::string_view world) {
  const auto root = baseDir();
  return root.empty() ? root : worldContentDir(root,world);
  }

void Resources::indexBaseContent() {
  const auto root = baseDir();
  baseTextures.load(root,"textures");
  baseMeshes.load(root,"meshes");
  baseZen.load(root,"zen");
  baseModels.load(root,"models");
  indexContentModels();
  baseFonts.load(root,"fonts");
  if(auto* game=GameBaseContent::inst())
    game->index(root);
  baseAudio = AudioData::readIndex(root/"audio");
  baseMusic = MusicData::readIndex(root/"music");
  baseWorlds.clear();
  std::ifstream manifestFile(root/"base-files.json",std::ios::binary);
  const std::string text{std::istreambuf_iterator<char>(manifestFile),std::istreambuf_iterator<char>()};
  rapidjson::Document manifest;
  manifest.Parse(text.data(),text.size());
  if(manifest.HasParseError() || !manifest.IsObject() || !manifest.HasMember("files") || !manifest["files"].IsArray())
    throw std::runtime_error("invalid base file manifest");
  for(const auto& entry:manifest["files"].GetArray()) {
    const std::filesystem::path file(entry["path"].GetString());
    if(file.parent_path().parent_path()=="worlds" && file.filename()=="world.json")
      baseWorlds.emplace(file.parent_path().filename().string());
    }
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

// After the content models: a rig's skeleton record may be one of them. Each rig is built at once. A body bound to a
// rig is of the rig's skeleton (its bone indices): with the rigs off (--no-render-rig: only the names of the table's
// meshes are taken, no rig is built) or its rig broken, its content mesh is left out and the base original is drawn.
void Resources::indexRenderRigs(const std::filesystem::path& file) {
  const bool on = CommandLine::inst().doRenderRig();
  auto rigs = std::make_unique<RenderRigIndex>(
      [](std::string_view record, asset::ModelHierarchy& out) { return loadHierarchyData(record,out); },
      [on](const std::string& message) { if(on) Log::e(message); });
  rigs->read(file);
  std::set<std::string> left;
  for(const auto& name:rigs->rigNames()) {
    const RenderRig* rig = on ? rigs->rig(name) : nullptr;
    size_t meshes = 0;
    for(const auto& [mesh,of]:rigs->meshTable())
      meshes += of==name ? 1 : 0;
    if(rig!=nullptr)
      Log::i("render rig ",name,": ",rig->bones()," bones, ",meshes," meshes"); else
      left.insert(name);
    }
  for(const auto& [mesh,of]:rigs->meshTable())
    if(left.count(of)!=0)
      for(const char* ext:{".MDM",".MDL"})
        contentModels.erase(mesh+ext);
  if(!on)
    Log::i("render rig: off");
  else if(rigs->size()>0)
    renderRigs = std::move(rigs);
  }

void Resources::BaseIndex::load(const std::filesystem::path& root, const char* kind) {
  *this = {};
  const auto folder = root/kind;
  const auto resourceKind = std::string_view(kind);
  const char* entries = resourceKind=="zen" || resourceKind=="models" ? "files" : kind;
  std::ifstream file(folder/(std::string(kind)+".json"),std::ios::binary);
  if(!file)
    throw std::runtime_error("base index missing: "+(folder/(std::string(kind)+".json")).string());
  try {
    const std::string text{std::istreambuf_iterator<char>(file),std::istreambuf_iterator<char>()};
    rapidjson::Document table;
    table.Parse<rapidjson::kParseValidateEncodingFlag>(text.data(),text.size());
    if(table.HasParseError() || !table.IsObject() ||
       !table.HasMember("archives") || !table["archives"].IsArray() ||
       !table.HasMember(entries) || !table[entries].IsObject())
      throw std::runtime_error("invalid index");
    if(resourceKind=="models" &&
       (!table.HasMember("format") || !table["format"].IsString() ||
        std::string_view(table["format"].GetString(),table["format"].GetStringLength())!="gothic-models" ||
        !table.HasMember("version") || !table["version"].IsUint() || table["version"].GetUint()!=1))
      throw std::runtime_error("unsupported model index format or version");
    if(resourceKind=="fonts" &&
       (!table.HasMember("format") || !table["format"].IsString() ||
        std::string_view(table["format"].GetString(),table["format"].GetStringLength())!="gothic-fonts" ||
        !table.HasMember("version") || !table["version"].IsUint() || table["version"].GetUint()!=1))
      throw std::runtime_error("unsupported font index format or version");
    for(const auto& archive:table["archives"].GetArray()) {
      if(!archive.IsObject() || !archive.HasMember("name") || !archive["name"].IsString() ||
         !archive.HasMember("size") || !archive["size"].IsUint64())
        throw std::runtime_error("invalid archive identity");
      archives.emplace_back(archive["name"].GetString(),archive["size"].GetUint64());
      }
    std::sort(archives.begin(),archives.end());
    if((resourceKind=="zen" || resourceKind=="models" || resourceKind=="fonts") && table.HasMember("loose_files")) {
      if(!table["loose_files"].IsArray())
        throw std::runtime_error("invalid loose file list");
      for(const auto& entry:table["loose_files"].GetArray()) {
        if(!entry.IsObject() || !entry.HasMember("path") || !entry["path"].IsString() ||
           !entry.HasMember("size") || !entry["size"].IsUint64())
          throw std::runtime_error("invalid loose file identity");
        const std::string name(entry["path"].GetString(),entry["path"].GetStringLength());
        const std::filesystem::path path(name);
        if(name.empty() || path.is_absolute() || name.find('\0')!=std::string::npos ||
           std::any_of(path.begin(),path.end(),[](const auto& part) { return part==".."; }))
          throw std::runtime_error("invalid loose file path");
        looseFiles.emplace_back(name,entry["size"].GetUint64());
        }
      }
    for(const auto& entry:table[entries].GetObject()) {
      if(!entry.value.IsString())
        throw std::runtime_error("invalid file entry");
      const std::string key(entry.name.GetString(),entry.name.GetStringLength());
      const std::string name(entry.value.GetString(),entry.value.GetStringLength());
      if(key.empty() || name.empty() || key.find_first_of("/\\")!=std::string::npos ||
         name.find_first_of("/\\")!=std::string::npos || key.find('\0')!=std::string::npos ||
         name.find('\0')!=std::string::npos || name=="." || name=="..")
        throw std::runtime_error("invalid file name");
      files.emplace(key,name);
      }
    dir = folder;
    }
  catch(const std::exception& error) {
    files.clear();
    archives.clear();
    looseFiles.clear();
    throw std::runtime_error("base index "+folder.string()+": "+error.what());
    }
  }

void Resources::BaseIndex::validate(const std::vector<std::pair<std::string,uintmax_t>>& mounted) {
  if(dir.empty())
    return;
  enabled = archives==mounted;
  if(enabled)
    Log::i("base: ",files.size()," entries from \"",dir.string(),"\"");
  else
    throw std::runtime_error("selected base archives differ from base index: "+dir.string());
  }

namespace {
std::vector<std::filesystem::path>& extraContentStorage() {
  static std::vector<std::filesystem::path> dirs;
  return dirs;
  }
}

namespace {
std::atomic<bool> gStandaloneResourcesMode{false};
}

void Resources::setStandaloneMode(bool enabled) {
  gStandaloneResourcesMode.store(enabled, std::memory_order_relaxed);
  }

bool Resources::isStandaloneMode() {
  return gStandaloneResourcesMode.load(std::memory_order_relaxed);
  }

std::filesystem::path Resources::contentDir() {
  if(isStandaloneMode())
    return {};
  if(const char* dir = std::getenv("OPENGOTHIC_CONTENT")) {
    if(dir[0]=='\0')
      return {};
    return dir;
    }
  if(const auto home=userHome(); !home.empty())
    return home/".local/share/gothic-ai/content";
  return {};
  }

namespace {
Tempest::Color unicodeFontColor(Resources::FontType type) {
  using Type = Resources::FontType;
  switch(type) {
    case Type::Normal:   return Tempest::Color(0.92f, 0.90f, 0.84f, 1.f);
    case Type::Hi:       return Tempest::Color(0.98f, 0.84f, 0.44f, 1.f);
    case Type::Disabled: return Tempest::Color(0.62f, 0.62f, 0.62f, 0.65f);
    case Type::Yellow:   return Tempest::Color(1.00f, 0.92f, 0.25f, 1.f);
    case Type::Red:      return Tempest::Color(0.95f, 0.28f, 0.24f, 1.f);
    }
  return Tempest::Color(1.f);
  }
}

void Resources::attachBuiltinFont(GthFont& font, FontType type, const std::filesystem::path& atlas,
                                  const std::filesystem::path& metadata) {
  if(!builtinFont) {
    const std::string_view json(reinterpret_cast<const char*>(engineFontJson),sizeof(engineFontJson));
    uint32_t height = 0;
    std::string textureName, error;
    std::vector<GthFont::UnicodeGlyph> glyphs;
    if(!GthFont::parseUtf8FontJson(json,"embedded engine_font.json",height,textureName,glyphs,error))
      throw std::runtime_error(error);
    Tempest::MemReader reader(engineFontPng,sizeof(engineFontPng));
    const Tempest::Pixmap bitmap(reader);
    builtinFontTexture = dev->texture(bitmap,false);
    builtinFont = std::make_unique<GthFont>(height,std::move(glyphs),&builtinFontTexture,Tempest::Color(1.f));
    builtinFontInk = builtinFont->measureInk(bitmap);
    }
  auto [it,firstLoad] = fontInk.try_emplace(metadata);
  if(firstLoad && !atlas.empty()) {
    try {
      it->second = font.measureInk(Tempest::Pixmap(atlas.u16string()));
      }
    catch(const std::exception& e) {
      Log::e("font: cannot measure reference glyph in ",FileUtil::pathToUtf8(atlas),": ",e.what());
      }
    }
  font.setFallback(*builtinFont,unicodeFontColor(type),it->second,builtinFontInk);
  }

std::unique_ptr<GthFont> Resources::implLoadUtf8Font(FontType type, float scale) {
  std::error_code ec;
  const auto extra = extraContentDirs();
  for(auto it = extra.rbegin(); it != extra.rend(); ++it) {
    const auto jsonPath = (*it) / "fonts" / "engine_font.json";
    if(!std::filesystem::is_regular_file(jsonPath, ec))
      continue;
    uint32_t height = 0;
    std::string texName;
    std::vector<GthFont::UnicodeGlyph> glyphs;
    std::string err;
    if(!GthFont::readUtf8FontJson(jsonPath, height, texName, glyphs, err)) {
      Log::e("utf8 font: ", err);
      continue;
      }
    const auto texPath = jsonPath.parent_path() / FileUtil::pathFromUtf8(texName);
    if(!std::filesystem::is_regular_file(texPath, ec)) {
      Log::e("utf8 font: missing atlas texture ", FileUtil::pathToUtf8(texPath));
      continue;
      }
    const std::string cacheKey = "@utf8:" + FileUtil::pathToUtf8(texPath);
    const Tempest::Texture2d* texture = nullptr;
    {
      std::lock_guard<std::recursive_mutex> guard(sync);
      if(auto found = texCache.find(cacheKey); found != texCache.end()) {
        texture = found->second.get();
        } else if(dev != nullptr) {
        try {
          Tempest::Pixmap pm(texPath.u16string());
          if(!pm.isEmpty()) {
            auto uploaded = std::make_unique<Tempest::Texture2d>(dev->texture(pm, false));
            texture = uploaded.get();
            texCache[cacheKey] = std::move(uploaded);
            }
          }
        catch(const std::exception& e) {
          Log::e("utf8 font: failed to load texture ", FileUtil::pathToUtf8(texPath), ": ", e.what());
          }
        }
    }
    if(texture == nullptr)
      continue;
    auto ptr = std::make_unique<GthFont>(height, std::move(glyphs), texture, unicodeFontColor(type));
    attachBuiltinFont(*ptr,type,texPath,jsonPath);
    ptr->setScale(scale);
    return ptr;
    }
  return nullptr;
  }

void Resources::setExtraContentDirs(std::vector<std::filesystem::path> dirs) {
  auto& storage = extraContentStorage();
  storage.clear();
  for(auto& d : dirs) {
    if(!d.empty())
      storage.push_back(std::move(d));
    }
  if(inst!=nullptr) {
    inst->meshOverrides.clear();
    inst->characterHeads.clear();
    inst->animLibCache.clear();
    inst->indexMeshOverrides();
    inst->indexCharacterHeads();
    if(inst->dev!=nullptr) {
      inst->hdTextures.clear();
      inst->materialMaps.clear();
      inst->materialMapsPresent = false;
      inst->indexHdTextures();
      inst->indexMaterialMaps();
      }
    if(!inst->baseFingerprint.empty() || isStandaloneMode())
      inst->indexContentModels();
    }
  }

std::vector<std::filesystem::path> Resources::extraContentDirs() {
  return extraContentStorage();
  }

std::vector<std::filesystem::path> Resources::contentDirs() {
  std::vector<std::filesystem::path> out;
  if(auto base = contentDir(); !base.empty())
    out.push_back(std::move(base));
  for(const auto& extra : extraContentStorage()) {
    if(!extra.empty())
      out.push_back(extra);
    }
  return out;
  }

std::filesystem::path Resources::worldOverrideDir(std::string_view world) {
  const auto root=contentDir();
  return root.empty() ? std::filesystem::path{} : worldContentDir(root,world);
  }

std::vector<std::filesystem::path> Resources::worldOverrideDirs(std::string_view world) {
  std::vector<std::filesystem::path> out;
  for(const auto& root : contentDirs())
    out.push_back(worldContentDir(root,world));
  return out;
  }

std::string Resources::selectedBaseFingerprint() {
  return inst!=nullptr ? inst->baseFingerprint : std::string();
  }

Resources::WayHeightInputs Resources::wayHeightInputs(std::string_view world) {
  if(inst==nullptr || inst->baseFingerprint.empty())
    return {};
  try {
    namespace fs = std::filesystem;
    std::string inputs;
    const auto field=[&](std::string_view value) {
      inputs+=std::to_string(value.size())+":";
      inputs.append(value);
      };
    const auto metadata=[&](const fs::path& file) {
      field(fs::absolute(file).lexically_normal().generic_string());
      const auto stamp=wayHeightFileStamp(file);
      if(stamp.empty()) throw std::runtime_error("cannot read way height input metadata");
      field(stamp);
      };
    const auto contentWorld=worldOverrideDir(world);
    field(contentWorld.empty() ? "" : fs::absolute(contentWorld).lexically_normal().generic_string());
    const auto* layers=std::getenv("OPENGOTHIC_VOB_LAYERS");
    field(layers!=nullptr && std::string_view(layers)=="0" ? "layers=0" : "layers=1");
    field(isHeadless() ? "headless=1" : "headless=0");
    std::vector<fs::path> files;
    auto collectContentWorld = [&](const fs::path& cw) -> bool {
      if(cw.empty())
        return true;
      if(fs::is_directory(cw))
        for(const auto& entry:fs::recursive_directory_iterator(cw)) {
          // The world loader follows directory links. Avoid an incomplete key
          // rather than reusing heights when such a directory changes.
          if(entry.is_symlink() && entry.is_directory()) return false;
          if(entry.is_regular_file()) files.push_back(entry.path());
          }
      files.push_back(cw.parent_path().parent_path()/"meshes/meshes.json");
      // A layer file containing a collidable mesh is also rejected when one of its emitters
      // loses its custom PFX. Include definitions even though emitters have no collision.
      const auto particles=cw.parent_path().parent_path()/"particles.d";
      if(fs::is_directory(particles)) {
        if(fs::is_symlink(particles)) return false;
        for(const auto& entry:fs::directory_iterator(particles))
          if(entry.is_regular_file() && entry.path().extension()==".json") files.push_back(entry.path());
        }
      return true;
      };
    if(!collectContentWorld(contentWorld))
      return {};
    if(collisionMeshEnabled()) {
      const auto baseWorld = worldBaseDir(world);
      if(!baseWorld.empty()) {
        const auto wcolPath = baseWorld/wcol::FileName;
        std::error_code ec;
        if(fs::is_regular_file(wcolPath,ec))
          files.push_back(wcolPath);
        }
      }
    for(const auto& extraRoot : extraContentStorage()) {
      const auto extraWorld = worldContentDir(extraRoot, world);
      field(fs::absolute(extraWorld).lexically_normal().generic_string());
      if(!collectContentWorld(extraWorld))
        return {};
      }
    // Indexed replacements may be shared by several worlds. The key must not
    // depend on which of them this process has already loaded.
    std::vector<std::string> meshKeys;
    for(const auto& [key,mesh]:inst->meshOverrides) {
      (void)mesh;
      meshKeys.push_back(key);
      }
    std::sort(meshKeys.begin(),meshKeys.end());
    for(const auto& key:meshKeys) {
      const auto& mesh=inst->meshOverrides.at(key);
      const auto stamp=wayHeightFileStamp(mesh.file);
      // Cached successful or failed loads may predate an edit on disk. Use
      // rays until a new Resources owner can load the current replacements.
      if(stamp.empty() || stamp!=mesh.initialStamp) return {};
      field(key);
      field(fs::absolute(mesh.file).lexically_normal().generic_string());
      field(stamp);
      }
    std::sort(files.begin(),files.end());
    files.erase(std::unique(files.begin(),files.end()),files.end());
    for(const auto& file:files) metadata(file);
    return {inst->baseFingerprint,BaseImport::sha256(inputs)};
    }
  catch(const std::exception& error) {
    Log::e("way heights: input fingerprint unavailable: ",error.what());
    return {};
    }
  }

// "levels" of a record of meshes.json (graphics/meshlevels.h): up to MaxLevels {"glb": <path>, "px": <pixels>}, px
// falling, each GLB a file. A fault in those records discards the GLB levels. The optional last stage is read separately.
static std::vector<std::pair<std::filesystem::path,float>> meshLevelFiles(const rapidjson::Value& value,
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

static float parseImpostorMaps(const rapidjson::Value& maps, const rapidjson::Value& pxOwner,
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

static float meshImpostorFiles(const rapidjson::Value& levels, const std::filesystem::path& root, float previous,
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
      const auto& value = entry.value["hierarchy"];
      const auto path = value.IsString() ? std::string(value.GetString(),value.GetStringLength()) : std::string();
      if(contentPath(path,"JSON"))
        mesh.hierarchy = (root/path).lexically_normal();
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

void Resources::indexCharacterHeads() {
  for(const auto& content : contentDirs()) {
    const auto root=content/"characters";
    std::ifstream file(root/"characters.json",std::ios::binary);
    if(!file)
      continue;
    const std::string text{std::istreambuf_iterator<char>(file),std::istreambuf_iterator<char>()};
    rapidjson::Document table;
    table.Parse<rapidjson::kParseValidateEncodingFlag>(text.data(),text.size());
    if(table.HasParseError() || !table.IsObject()) {
      Log::e("characters: invalid characters.json in \"",root.string(),"\"");
      continue;
      }
    for(const auto& entry:table.GetObject()) {
      std::string key(entry.name.GetString(),entry.name.GetStringLength());
      if(key.empty() || key.find('\0')!=std::string::npos || key.find_first_of("/\\")!=std::string::npos ||
         !entry.value.IsObject() || !entry.value.HasMember("head") || !entry.value["head"].IsString()) {
        Log::e("characters: invalid head entry for \"",key,"\": expected an instance name and a head string");
        continue;
        }
      const auto& value=entry.value["head"];
      const std::string path(value.GetString(),value.GetStringLength());
      if(!contentGlbPath(path)) {
        Log::e("characters: invalid head path for \"",key,"\": expected a relative .glb path without '..'");
        continue;
        }
      // the face profile: without a valid one the head shows no face anims
      std::filesystem::path face;
      if(entry.value.HasMember("face")) {
        const auto& f=entry.value["face"];
        const std::string facePath=f.IsString() ? std::string(f.GetString(),f.GetStringLength()) : std::string();
        if(!f.IsString() || !contentPath(facePath,"JSON"))
          Log::e("characters: invalid face path for \"",key,"\": expected a relative .json path without '..'"); else
          face=(root/facePath).lexically_normal();
        }
      // the strands of the head (scripts/content/npc/hair/groom_export.py): hair and beard drawn as ribbons
      std::filesystem::path groom;
      if(entry.value.HasMember("groom")) {
        const auto& g=entry.value["groom"];
        const std::string groomPath=g.IsString() ? std::string(g.GetString(),g.GetStringLength()) : std::string();
        if(!g.IsString() || !contentPath(groomPath,"GROOM"))
          Log::e("characters: invalid groom path for \"",key,"\": expected a relative .groom path without '..'"); else
          groom=(root/groomPath).lexically_normal();
        }
      for(auto& c:key)
        c=char(std::toupper(uint8_t(c)));
      auto& head=characterHeads[std::move(key)];
      head.file=(root/path).lexically_normal();
      head.face=std::move(face);
      head.groom=std::move(groom);
      }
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
