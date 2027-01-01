#include "resources.h"
#include "graphics/mesh/clipcache.h"
#include "graphics/mesh/skinarchive.h"
#include "graphics/mesh/submesh/packedmesh.h"
#include "loadprobe.h"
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
#include "graphics/mesh/xsoma_sidecar.h"
#include "graphics/mesh/anim_coverage.h"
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

bool contentPath(const std::string& path, const char* ext) {
  if(path.empty() || path.find('\0')!=std::string::npos)
    return false;

  std::string norm(path);
  std::replace(norm.begin(), norm.end(), '\\', '/');
  if(norm.front()=='/' || norm.back()=='/')
    return false;
  if(norm.size()>=2 && std::isalpha(static_cast<unsigned char>(norm[0])) && norm[1]==':')
    return false;

  size_t pos = 0;
  while(pos<norm.size()) {
    size_t slash = norm.find('/', pos);
    if(slash==std::string::npos)
      slash = norm.size();
    const std::string_view seg(norm.data()+pos, slash-pos);
    if(seg.empty() || seg=="." || seg=="..")
      return false;
    pos = slash+1;
    }

  const std::filesystem::path relative = FileUtil::pathFromUtf8(norm);
  if(relative.is_absolute() || relative.has_root_name() || relative.has_root_directory())
    return false;
  for(const auto& part:relative)
    if(part==".." || part==".")
      return false;

  return FileExt::hasExt(norm,ext);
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

using ResourcesInternal::contentGlbPath;
using ResourcesInternal::contentPath;
using ResourcesInternal::wayHeightFileStamp;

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
    const auto* explicitBase=std::getenv("JIVAT_BASE");
    const auto* fingerprint=std::getenv("JIVAT_BASE_FINGERPRINT");
    if(profile.catalogVersion==0 && ((explicitBase && *explicitBase) || !fingerprint || !*fingerprint))
      for(const auto& archive:BaseImport::runtimeArchives(gothic))
        if(!archive.mod) archives.emplace_back(archive.name,archive.size);
    inst->automaticBase=BaseStore::resolve(gothic,archives,
                                         [](std::string_view message) {
      Log::i(message);
      },{},profile);
    BaseImport::Files identityLoose;
    const auto identity=BaseImport::readIdentity(inst->automaticBase.path);
    inst->baseFingerprint=identity.fingerprint;
    inst->indexBaseContent();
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
    Log::i("base: ",inst->baseMusic.tracks.size()," music tracks from \"",inst->baseMusic.dir.string(),"\"");
    }
  catch(const std::exception& e) { throw BaseStore::Error(e.what()); }
  }

void Resources::initCensus() {
  const char* path = std::getenv("JIVAT_CENSUS");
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

std::vector<asset::LightPreset> Resources::loadLightPresets() {
  WorldData::ZenFile base;
  loadBaseZen("LIGHTPRESETS.ZEN","light_presets",base);
  return std::move(base.light_presets);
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
  writeAnimCoverage();
  return inst==nullptr || inst->census==nullptr || inst->census->write();
  }

bool Resources::writeAnimCoverage() {
  const char* path = std::getenv("JIVAT_ANIM_COVERAGE");
  if(path==nullptr || path[0]=='\0')
    return true;
  return AnimCoverage::writeToFile(FileUtil::pathFromUtf8(path));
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

std::filesystem::path Resources::baseContentRoot() {
  const auto root = baseDir();
  return root.empty() ? root : (root / "content");
  }

std::filesystem::path Resources::worldBaseDir(std::string_view world) {
  const auto root = baseContentRoot();
  return root.empty() ? root : worldContentDir(root,world);
  }

void Resources::indexBaseContent() {
  const auto root = baseDir();
  const auto content = baseContentRoot();
  baseTextures.load(content,"textures");
  baseMeshes.load(content,"meshes");
  baseZen.load(content,"zen");
  // Keep the original tracks for importer verification only. A bundle name
  // supplied by an item or a mod must not materialize the camera archive.
  baseZen.files.erase("DIALOGCAMS.ZEN");
  baseModels.load(content,"models");
  indexContentModels();
  skinArchive.reset();
  try {
    const auto file=BaseStore::skinPath(baseFingerprint);
    if(std::filesystem::is_regular_file(file))
      skinArchive=std::make_shared<SkinArchive>(file,baseFingerprint);
    }
  catch(const std::exception& e) {
    Log::e("Skin archive: ",e.what());
    }
  clipCache.reset();
  try {
    const auto file=BaseStore::animationPath(baseFingerprint);
    if(std::filesystem::is_regular_file(file)) {
      const auto start=std::chrono::steady_clock::now();
      const auto archive=ClipArchive::open(file,baseFingerprint);
      clipCache=std::make_shared<ClipCache>(archive);
      if(LoadProbe::enabled()) {
        Log::i("[animation-cache] open_ns=",std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-start).count(),
               " index_bytes=",archive->indexBytes()," reads=",clipCache->stats().reads);
        clipCache->probeLibraryBytes(animationLibraryBytes);
        }
      }
    }
  catch(const std::exception& e) {
    Log::e("Animation archive: ",e.what(),", using source");
    }
  baseFonts.load(content,"fonts");
  if(auto* game=GameBaseContent::inst())
    game->index(root);
  baseAudio = AudioData::readIndex(content/"audio");
  baseMusic = MusicData::readIndex(content/"music");
  baseWorlds.clear();
  packedMeshCache.reset();
  packedAssetDigests.clear();
  try {
    const auto* path=std::getenv("JIVAT_PACKED_MESHES");
    const auto archive=path ? FileUtil::pathFromUtf8(path) : BaseStore::packedMeshPath(baseFingerprint);
    if(path ? (*path && std::string_view(path)!="0") : std::filesystem::is_regular_file(archive)) {
      const auto start=std::chrono::steady_clock::now();
      packedMeshCache=PackedMesh::openCache(archive);
      if(LoadProbe::enabled())
        Log::i("[static-cache] init_ns=",std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-start).count());
      }
    }
  catch(const std::exception& e) {
    Log::e("PackedMesh: ",e.what(),", using source");
    }
  std::ifstream manifestFile(root/"base-files.json",std::ios::binary);
  const std::string text{std::istreambuf_iterator<char>(manifestFile),std::istreambuf_iterator<char>()};
  rapidjson::Document manifest;
  manifest.Parse(text.data(),text.size());
  if(manifest.HasParseError() || !manifest.IsObject() || !manifest.HasMember("files") || !manifest["files"].IsArray())
    throw std::runtime_error("invalid base file manifest");
  for(const auto& entry:manifest["files"].GetArray()) {
    const std::filesystem::path file(entry["path"].GetString());
    if(packedMeshCache && entry.HasMember("sha256") && entry["sha256"].IsString() &&
       ((file.parent_path()=="content/meshes" && file.extension()==".glb") ||
        (file.parent_path()=="content/textures" && file.extension()==".dds")))
      packedAssetDigests.emplace(file.filename().string(),entry["sha256"].GetString());
    const auto parentParent = file.parent_path().parent_path();
    if((parentParent=="content/worlds" || parentParent=="worlds") && file.filename()=="world.json")
      baseWorlds.emplace(file.parent_path().filename().string());
    }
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
  if(const char* dir = std::getenv("JIVAT_CONTENT")) {
    if(dir[0]=='\0')
      return {};
    return dir;
    }
  if(const auto home=userHome(); !home.empty())
    return home/".local/share/gothic-ai/content";
  return {};
  }

Tempest::Color Resources::unicodeFontColor(FontType type) {
  switch(type) {
    case FontType::Normal:   return Tempest::Color(0.92f, 0.90f, 0.84f, 1.f);
    case FontType::Hi:       return Tempest::Color(0.98f, 0.84f, 0.44f, 1.f);
    case FontType::Disabled: return Tempest::Color(0.62f, 0.62f, 0.62f, 0.65f);
    case FontType::Yellow:   return Tempest::Color(1.00f, 0.92f, 0.25f, 1.f);
    case FontType::Red:      return Tempest::Color(0.95f, 0.28f, 0.24f, 1.f);
    }
  return Tempest::Color(1.f);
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

void Resources::setExtraContentDirs(std::vector<std::filesystem::path> dirs) {
  auto& storage = extraContentStorage();
  storage.clear();
  for(auto& d : dirs) {
    if(!d.empty())
      storage.push_back(std::move(d));
    }
  if(inst!=nullptr) {
    std::lock_guard guard(inst->sync);
    // Full layer reload runs after the old session has released its visuals.
    // The same MMB name can now resolve to a different head or package.
    std::erase_if(inst->aniMeshCache,[](const auto& entry) { return entry.first.ends_with(".MMB"); });
    inst->speech.clear();
    inst->meshOverrides.clear();
    inst->characterHeads.clear();
    inst->animLibCache.clear();
    inst->xsomaBankCache.clear();
    inst->xsomaSkeletonCache.clear();
    resetAnimationReads();
    inst->animCache.clear();
    if(LoadProbe::enabled()) {
      inst->animationLibraryBytes=0;
      if(inst->clipCache)
        inst->clipCache->probeLibraryBytes(0);
      }
    inst->xsomaSidecars.reset();
    inst->indexMeshOverrides();
    inst->indexCharacterHeads();
    if(XsomaSidecar::enabled())
      inst->indexXsomaSidecars();
    if(inst->dev!=nullptr) {
      inst->hdTextures.clear();
      inst->materialMaps.clear();
      // A layer can now supply a previously missing DDS at the same path.
      // Live texture identities are owned by the streaming records.
      std::erase_if(inst->materialTextureCache,[](const auto& entry) { return !entry.second; });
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
  for(const auto& extra : extraContentStorage()) {
    if(!extra.empty())
      out.push_back(extra);
    }
  if(auto base = contentDir(); !base.empty())
    out.push_back(std::move(base));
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

Resources::WayHeightInputs Resources::wayHeightInputs(std::string_view world, bool paired) {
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
    const auto* layers=std::getenv("JIVAT_VOB_LAYERS");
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
    // Cache the layout actually loaded, including single-region saves.
    std::string_view other;
    if(paired && !isStandaloneMode()) {
      const auto stem=worldContentDir({},world).filename();
      if(stem=="NEWWORLD" || stem=="OLDWORLD") {
        field("regional-vobs=1");
        other=stem=="NEWWORLD" ? "OLDWORLD.ZEN" : "NEWWORLD.ZEN";
        if(!collectContentWorld(worldOverrideDir(other)))
          return {};
        }
      }
    // Both initial terrain collision and waypoint heights use this key. The
    // paired cook is a sibling of the normal world, outside its file census.
    if(!contentWorld.empty()) {
      const auto pair=contentWorld.parent_path()/"oretrail";
      const auto terrain=pair/worldContentDir({},world).filename();
      if(fs::is_directory(terrain)) {
        if(paired) {
          field("oretrail=1");
          metadata(pair/"pair.sha256");
          metadata(terrain/"chunks.wci");
          metadata(terrain/wcol::FileName);
          } else {
          field("oretrail=0");
          }
        }
      }
    if(collisionMeshEnabled()) {
      const auto baseWorld = worldBaseDir(world);
      if(!baseWorld.empty()) {
        std::error_code ec;
        auto wcolPath = baseWorld/wcol::FileName;
        if(!fs::exists(baseWorld/"chunks.wci",ec))
          wcolPath = BaseStore::worldCachePath(inst->baseFingerprint)/baseWorld.filename()/wcol::FileName;
        if(fs::is_regular_file(wcolPath,ec))
          files.push_back(wcolPath);
        }
      }
    const auto baseContent = !isStandaloneMode() ? baseContentRoot() : std::filesystem::path();
    std::error_code baseEc;
    const auto baseNorm = baseContent.empty() ? std::filesystem::path()
                                              : std::filesystem::weakly_canonical(baseContent, baseEc);
    for(const auto& extraRoot : extraContentStorage()) {
      if(!baseNorm.empty()) {
        std::error_code exEc;
        const auto exNorm = std::filesystem::weakly_canonical(extraRoot, exEc);
        if(exNorm == baseNorm || extraRoot.lexically_normal() == baseContent.lexically_normal())
          continue;
        }
      const auto extraWorld = worldContentDir(extraRoot, world);
      field(fs::absolute(extraWorld).lexically_normal().generic_string());
      if(!collectContentWorld(extraWorld))
        return {};
      if(!other.empty() && !collectContentWorld(worldContentDir(extraRoot,other)))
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

static bool isContainedInRoot(const std::filesystem::path& candidate,
                              const std::filesystem::path& root) {
  std::error_code ec;
  if(!std::filesystem::exists(root, ec))
    return true;
  const auto rootCanon = std::filesystem::weakly_canonical(root, ec);
  if(ec || rootCanon.empty())
    return false;
  const auto candCanon = std::filesystem::weakly_canonical(candidate, ec);
  if(ec || candCanon.empty())
    return false;
  const auto rel = candCanon.lexically_relative(rootCanon);
  if(rel.empty() || rel.is_absolute())
    return false;
  for(const auto& part : rel)
    if(part=="..")
      return false;
  return true;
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
      const auto headFile=(root/path).lexically_normal();
      if(!contentGlbPath(path) || !isContainedInRoot(headFile,root)) {
        Log::e("characters: invalid head path for \"",key,"\": expected a relative .glb path without '..'");
        continue;
        }
      // the face profile: without a valid one the head shows no face anims
      std::filesystem::path face;
      if(entry.value.HasMember("face")) {
        const auto& f=entry.value["face"];
        const std::string facePath=f.IsString() ? std::string(f.GetString(),f.GetStringLength()) : std::string();
        const auto faceCandidate=(root/facePath).lexically_normal();
        if(!f.IsString() || !contentPath(facePath,"JSON") || !isContainedInRoot(faceCandidate,root))
          Log::e("characters: invalid face path for \"",key,"\": expected a relative .json path without '..'"); else
          face=faceCandidate;
        }
      // the strands of the head (scripts/content/npc/hair/groom_export.py): hair and beard drawn as ribbons
      std::filesystem::path groom;
      if(entry.value.HasMember("groom")) {
        const auto& g=entry.value["groom"];
        const std::string groomPath=g.IsString() ? std::string(g.GetString(),g.GetStringLength()) : std::string();
        const auto groomCandidate=(root/groomPath).lexically_normal();
        if(!g.IsString() || !contentPath(groomPath,"GROOM") || !isContainedInRoot(groomCandidate,root))
          Log::e("characters: invalid groom path for \"",key,"\": expected a relative .groom path without '..'"); else
          groom=groomCandidate;
        }
      for(auto& c:key)
        c=char(std::toupper(uint8_t(c)));
      auto& head=characterHeads[std::move(key)];
      head.file=headFile;
      head.face=std::move(face);
      head.groom=std::move(groom);
      }
    }
  }
