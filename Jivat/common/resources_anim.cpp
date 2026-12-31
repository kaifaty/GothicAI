#include "resources.h"
#include "resources_internal.h"
#include "contentcensus.h"
#include "loadprobe.h"
#include "modeldata.h"
#include "graphics/meshlevels.h"
#include "graphics/mesh/animation.h"
#include "graphics/mesh/animretarget.h"
#include "graphics/mesh/motionmatch.h"
#include "graphics/mesh/renderrig.h"
#include "graphics/mesh/skeleton.h"
#include "graphics/mesh/xsoma_sidecar.h"
#include "utils/fileext.h"
#include "utils/utf8path.h"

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
#include <unordered_map>
#include <unordered_set>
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

struct ClipOverrideSpec {
  std::string           skeletonKey;
  std::string           targetClip; // empty => merge all clips from library
  std::string           sourceClip; // optional explicit source clip name
  std::filesystem::path libPath;
  bool                  replace = false;
  uint64_t              order = 0;
  };

struct AnimOverrideRegistry {
  std::mutex sync;
  std::unordered_map<std::string, std::vector<ClipOverrideSpec>> bySkeleton;
  std::unordered_map<std::string, std::vector<ClipOverrideSpec>> byMeshKey;
  };

AnimOverrideRegistry& animOverrideRegistry() {
  static AnimOverrideRegistry reg;
  return reg;
  }

std::string stripLastExtUpper(std::string_view name) {
  const auto sep = name.find_last_of("/\\");
  if(sep != std::string_view::npos)
    name.remove_prefix(sep + 1);
  const auto dot = name.find_last_of('.');
  if(dot != std::string_view::npos && dot > 0)
    name = name.substr(0, dot);
  return Resources::toUpperAscii(name);
  }

bool isSafeRelativeAnimPath(std::string_view raw, std::filesystem::path& outRel) {
  outRel.clear();
  if(raw.empty() || raw.find('\0') != std::string_view::npos)
    return false;
  std::string norm(raw);
  std::replace(norm.begin(), norm.end(), '\\', '/');
  while(norm.size() >= 2 && norm[0] == '.' && norm[1] == '/')
    norm.erase(0, 2);
  if(norm.empty() || norm == "." || norm.front() == '/' || norm.back() == '/')
    return false;
  if(norm.size() >= 2 && std::isalpha(static_cast<unsigned char>(norm[0])) && norm[1] == ':')
    return false;
  const auto rel = FileUtil::pathFromUtf8(norm);
  if(rel.is_absolute() || rel.has_root_name() || rel.has_root_directory())
    return false;
  for(const auto& part : rel) {
    if(part == ".." || part == ".")
      return false;
    }
  const std::string ext = Resources::toUpperAscii(FileUtil::pathToUtf8(rel.extension()));
  if(ext != ".GLB" && ext != ".JSON")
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

std::filesystem::path resolveSafeAnimFile(const std::filesystem::path& layerSubDir,
                                          std::string_view contentSubDir,
                                          std::string_view rawPath) {
  std::filesystem::path rel;
  if(!isSafeRelativeAnimPath(rawPath, rel))
    return {};
  std::error_code ec;
  auto rootCanon = std::filesystem::weakly_canonical(layerSubDir, ec);
  if(ec || rootCanon.empty())
    rootCanon = layerSubDir.lexically_normal();
  const auto candidate = (layerSubDir / rel).lexically_normal();
  if(std::filesystem::is_regular_file(candidate, ec) && !ec && isContainedInRoot(candidate, rootCanon))
    return candidate;
  return Resources::resolveContentFile(contentSubDir, FileUtil::pathToUtf8(rel));
  }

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

    const std::string stem = name.substr(0,name.size()-4);

    std::vector<std::string> candidateSkeletonKeys;
    auto pushSkelKey = [&](std::string k) {
      if(!k.empty() && std::find(candidateSkeletonKeys.begin(), candidateSkeletonKeys.end(), k) == candidateSkeletonKeys.end())
        candidateSkeletonKeys.push_back(std::move(k));
      };
    pushSkelKey(stripLastExtUpper(stem));
    if(!own.skeleton.name.empty())
      pushSkelKey(stripLastExtUpper(own.skeleton.name));
    for(const auto& m : own.meshes)
      pushSkelKey(stripLastExtUpper(m));

    std::vector<ClipOverrideSpec> matchingSpecs;
    {
      auto& reg = animOverrideRegistry();
      std::lock_guard<std::mutex> lock(reg.sync);
      for(const auto& skelKey : candidateSkeletonKeys) {
        if(auto it = reg.bySkeleton.find(skelKey); it != reg.bySkeleton.end()) {
          for(const auto& spec : it->second)
            matchingSpecs.push_back(spec);
          }
        }
    }
    std::stable_sort(matchingSpecs.begin(), matchingSpecs.end(),
                     [](const ClipOverrideSpec& a, const ClipOverrideSpec& b) {
                       return a.order < b.order;
                       });

    if(matchingSpecs.empty() || !AnimRetarget::enabled()) {
      auto anim = std::unique_ptr<Animation>{new Animation(own,stem,false)};
      attachXsomaSidecars(name, *anim);
      return anim;
      }

    // Address resources.cpp:1058-1074 ordering: loadAnimation runs before loadHierarchyData,
    // so resolve the target .MDH/.MDL hierarchy here before retargeting override clips.
    asset::ModelHierarchy dstHierarchy {};
    auto tryLoadHierarchy = [&](std::string_view base) -> bool {
      if(base.empty())
        return false;
      std::string mdhName(base);
      FileExt::assignExt(mdhName, "MDH");
      if(loadHierarchyData(mdhName, dstHierarchy) && !dstHierarchy.nodes.empty())
        return true;
      std::string mdlName(base);
      FileExt::assignExt(mdlName, "MDL");
      asset::Model mdl {};
      if(loadModelData(mdlName, mdl) && !mdl.hierarchy.nodes.empty()) {
        dstHierarchy = std::move(mdl.hierarchy);
        return true;
        }
      return false;
      };

    bool hasHierarchy = false;
    if(!own.skeleton.name.empty())
      hasHierarchy = tryLoadHierarchy(own.skeleton.name);
    if(!hasHierarchy)
      hasHierarchy = tryLoadHierarchy(stem);
    for(const auto& m : own.meshes) {
      if(hasHierarchy)
        break;
      hasHierarchy = tryLoadHierarchy(m);
      }
    if(!hasHierarchy) {
      if(const size_t us = stem.find('_'); us != std::string::npos && us > 0)
        hasHierarchy = tryLoadHierarchy(stem.substr(0, us));
      }
    if(!hasHierarchy && toUpperAscii(stem).rfind("HUMANS", 0) == 0)
      hasHierarchy = tryLoadHierarchy("HUM_BODY_NAKED0");

    if(!hasHierarchy) {
      Log::e("animations: unable to resolve target hierarchy for \"", name, "\"; preserving base clips");
      auto anim = std::unique_ptr<Animation>{new Animation(own,stem,false)};
      attachXsomaSidecars(name, *anim);
      return anim;
      }

    const auto dstProfile = AnimRetarget::detectProfileForHierarchy(dstHierarchy);

    // Snapshot original headers before scaling so higher-priority overrides never double-scale events.
    std::unordered_map<std::string, size_t> baseHeaderIndex;
    for(size_t i = 0; i < own.animations.size(); ++i)
      baseHeaderIndex.try_emplace(toUpperAscii(own.animations[i].name), i);
    const std::vector<asset::MdsAnimation> originalHeaders = own.animations;

    // Process lowest-to-highest priority, trying to load & retarget each candidate cleanly;
    // malformed files log a diagnostic and preserve lower-priority or base clips.
    std::unordered_map<std::string, asset::ModelAnimation> resolvedClips;

    auto applySpecClip = [&](const GltfAnimationLibrary& lib,
                             size_t srcClipIdx,
                             const std::string& targetClip,
                             const std::filesystem::path& libPath,
                             bool replace) {
      const auto baseIt = baseHeaderIndex.find(targetClip);
      const bool existsInBase = (baseIt != baseHeaderIndex.end());
      if(existsInBase && !replace)
        return;

      auto retargeted = AnimRetarget::retargetClip(lib, srcClipIdx, dstHierarchy, dstProfile);
      if(!retargeted.has_value()) {
        Log::e("animations: unable to retarget clip \"", targetClip, "\" from \"",
               FileUtil::pathToUtf8(libPath), "\" onto \"", stem, "\"");
        return;
        }

      if(existsInBase) {
        const size_t hdrIdx = baseIt->second;
        const bool isOriginalMds = hdrIdx < originalHeaders.size();
        asset::MdsAnimation hdr = isOriginalMds ? originalHeaders[hdrIdx] : own.animations[hdrIdx];
        asset::ModelAnimation baseMan {};
        uint32_t oldFrames = hdr.last_frame >= hdr.first_frame
                                 ? uint32_t(hdr.last_frame - hdr.first_frame + 1)
                                 : 1u;
        if(isOriginalMds) {
          std::shared_ptr<ClipCache> cache;
          const auto file=stem + "-" + hdr.name + ".MAN";
          if(const auto* clip=animationClip(file,cache))
            oldFrames=clip->frameCount;
          else if(loadAnimationData(file,baseMan) && baseMan.frame_count > 0)
            oldFrames=baseMan.frame_count;
          }

        const bool hasOverrideEvents =
            (srcClipIdx < lib.headers.size() && !lib.headers[srcClipIdx].events.empty());
        const bool usingOverrideEvents =
            hasOverrideEvents && (!isOriginalMds || hdr.events.empty());
        if(usingOverrideEvents) {
          std::vector<asset::MdsEventTag> overrideEvents = lib.headers[srcClipIdx].events;
          const int32_t newLast = int32_t(retargeted->frame_count > 0 ? retargeted->frame_count - 1 : 0);
          for(auto& tag : overrideEvents) {
            tag.frame = std::clamp<int32_t>(tag.frame, 0, newLast);
            for(int32_t& f : tag.frames)
              f = std::clamp<int32_t>(f, 0, newLast);
            if(!tag.frames.empty())
              tag.frame = tag.frames.front();
            }
          hdr.events.clear();
          AnimRetarget::scaleMdsEventsForClip(hdr, oldFrames, retargeted->frame_count, retargeted->fps);
          hdr.events = std::move(overrideEvents);
          } else {
          AnimRetarget::scaleMdsEventsForClip(hdr, oldFrames, retargeted->frame_count, retargeted->fps);
          }
        retargeted->name  = hdr.name;
        retargeted->layer = hdr.layer;
        own.animations[hdrIdx] = std::move(hdr);
        resolvedClips[retargeted->name] = std::move(*retargeted);
        if(inst->census)
          inst->census->replaced(stem + "-" + own.animations[hdrIdx].name + ".MAN",
                                 FileUtil::pathToUtf8(libPath.generic_string()));
        } else {
        const bool aliasConflict = std::any_of(own.aliases.begin(), own.aliases.end(),
                                               [&](const auto& a) { return toUpperAscii(a.name) == targetClip; });
        if(aliasConflict) {
          Log::e("animations: skip new clip \"", targetClip, "\" that conflicts with an existing alias in \"", stem, "\"");
          return;
          }
        asset::MdsAnimation hdr = srcClipIdx < lib.headers.size() ? lib.headers[srcClipIdx] : asset::MdsAnimation{};
        hdr.name        = targetClip;
        hdr.first_frame = 0;
        hdr.last_frame  = int32_t(retargeted->frame_count > 0 ? retargeted->frame_count - 1 : 0);
        hdr.fps         = retargeted->fps;
        retargeted->name  = targetClip;
        retargeted->layer = hdr.layer;
        baseHeaderIndex[targetClip] = own.animations.size();
        own.animations.push_back(std::move(hdr));
        resolvedClips[targetClip] = std::move(*retargeted);
        }
      };

    for(const auto& spec : matchingSpecs) {
      const auto* lib = implLoadAnimationLibrary(spec.libPath);
      if(lib == nullptr || lib->clips.empty())
        continue;

      if(!spec.targetClip.empty()) {
        size_t foundIdx = size_t(-1);
        const std::string& wantSrc = !spec.sourceClip.empty() ? spec.sourceClip : spec.targetClip;
        for(size_t i = 0; i < lib->clips.size(); ++i) {
          if(toUpperAscii(lib->clips[i].name) == wantSrc) {
            foundIdx = i;
            break;
            }
          }
        if(foundIdx == size_t(-1) && spec.sourceClip.empty() && lib->clips.size() == 1)
          foundIdx = 0;
        if(foundIdx == size_t(-1)) {
          Log::e("animations: clip \"", wantSrc, "\" not found in \"", FileUtil::pathToUtf8(spec.libPath), "\"");
          continue;
          }
        applySpecClip(*lib, foundIdx, spec.targetClip, spec.libPath, true);
        } else {
        for(size_t i = 0; i < lib->clips.size(); ++i) {
          const bool rep = spec.replace || lib->overrideClips ||
                           (i < lib->clipReplace.size() && lib->clipReplace[i]);
          const std::string targetClip = toUpperAscii(
              i < lib->headers.size() ? lib->headers[i].name : lib->clips[i].name);
          if(!targetClip.empty())
            applySpecClip(*lib, i, targetClip, spec.libPath, rep);
          }
        }
      }

    std::vector<asset::ModelAnimation> preloadedOverrides;
    preloadedOverrides.reserve(resolvedClips.size());
    for(auto& [_, clip] : resolvedClips)
      preloadedOverrides.push_back(std::move(clip));

    auto anim = std::unique_ptr<Animation>{new Animation(own, stem, false, preloadedOverrides)};
    attachXsomaSidecars(name, *anim);
    return anim;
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
  auto normalizeDir = [](std::filesystem::path path) {
    path = path.lexically_normal();
    if(path.filename().empty() && path.has_parent_path())
      path = path.parent_path();
    return path;
    };
  const auto baseContent = !isStandaloneMode() ? baseContentRoot() : std::filesystem::path();
  std::error_code baseEc;
  const auto baseCanon   = baseContent.empty() ? std::filesystem::path()
                                               : std::filesystem::weakly_canonical(baseContent, baseEc);
  const auto baseLex     = normalizeDir(baseContent);
  for(const auto& root : contentDirs()) {
    if(!baseContent.empty()) {
      std::error_code ec;
      const auto canon = std::filesystem::weakly_canonical(root, ec);
      if((!baseCanon.empty() && !ec && canon == baseCanon) || normalizeDir(root) == baseLex)
        continue;
      }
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
  auto& reg = animOverrideRegistry();
  {
    std::lock_guard<std::mutex> lock(reg.sync);
    reg.bySkeleton.clear();
    reg.byMeshKey.clear();
  }

  const auto dirs = contentDirs();
  uint64_t nextOrder = 0;
  auto normalizeDir = [](std::filesystem::path path) {
    path = path.lexically_normal();
    if(path.filename().empty() && path.has_parent_path())
      path = path.parent_path();
    return path;
    };
  const auto baseContent = !isStandaloneMode() ? baseContentRoot() : std::filesystem::path();
  std::error_code baseEc;
  const auto baseCanon   = baseContent.empty() ? std::filesystem::path()
                                               : std::filesystem::weakly_canonical(baseContent, baseEc);
  const auto baseLex     = normalizeDir(baseContent);

  // Process each content layer lowest-to-highest so higher-priority mods always win
  // regardless of whether overrides are declared in meshes.json or animations/.
  for(const auto& baseRoot : dirs) {
    if(!baseContent.empty()) {
      std::error_code ec;
      const auto canon = std::filesystem::weakly_canonical(baseRoot, ec);
      if((!baseCanon.empty() && !ec && canon == baseCanon) || normalizeDir(baseRoot) == baseLex)
        continue;
      }
    const auto root = baseRoot / "meshes";
    std::error_code meshEc;
    if(std::ifstream file(root/"meshes.json",std::ios::binary); file) {
      auto meshRootCanon = std::filesystem::weakly_canonical(root, meshEc);
      if(meshEc || meshRootCanon.empty())
        meshRootCanon = root.lexically_normal();

      const std::string text{std::istreambuf_iterator<char>(file),std::istreambuf_iterator<char>()};
      rapidjson::Document table;
      table.Parse<rapidjson::kParseValidateEncodingFlag>(text.data(),text.size());
      if(table.HasParseError() || !table.IsObject()) {
        Log::e("meshes: invalid meshes.json in \"",root.string(),"\"");
        } else if(table.HasMember("format") && table["format"].IsString() &&
                  std::string_view(table["format"].GetString(),table["format"].GetStringLength())=="gothic-meshes") {
        // Converted base-content index (<base>/content/meshes/meshes.json), not a mod override manifest.
        } else {
        size_t count = 0;
        for(const auto& entry:table.GetObject()) {
          std::string key(entry.name.GetString(),entry.name.GetStringLength());
          if(key.empty() || key.find('\0')!=std::string::npos || key.find_first_of("/\\")!=std::string::npos ||
             std::filesystem::path(key).has_extension() || !entry.value.IsObject()) {
            Log::e("meshes: invalid entry \"",key,"\"");
            continue;
            }
          for(auto& c:key)
            c = char(std::toupper(uint8_t(c)));

          const bool hasGlb = entry.value.HasMember("glb");
          const bool hasAnimOnly = !hasGlb && (entry.value.HasMember("animations") || entry.value.HasMember("overrides") || entry.value.HasMember("animationProfile"));
          if(hasGlb && !entry.value["glb"].IsString()) {
            Log::e("meshes: invalid glb entry \"",key,"\"");
            continue;
            }
          if(!hasGlb && !hasAnimOnly) {
            Log::e("meshes: invalid entry \"",key,"\"");
            continue;
            }

          const bool meshOverrideClips =
              (entry.value.HasMember("overrideClips") && entry.value["overrideClips"].IsBool() && entry.value["overrideClips"].GetBool()) ||
              (entry.value.HasMember("replace") && entry.value["replace"].IsBool() && entry.value["replace"].GetBool());

          std::vector<ClipOverrideSpec> meshClipSpecs;
          std::vector<std::filesystem::path> meshAnims;
          bool useDefaultAnims = true;
          bool hasDefaultAnimToggle = false;
          std::optional<bool> preferUe65Anims;

          auto addAnimPath = [&](const rapidjson::Value& item, bool itemReplace) {
            std::string ap;
            bool rep = itemReplace || meshOverrideClips;
            if(item.IsString()) {
              ap.assign(item.GetString(), item.GetStringLength());
              } else if(item.IsObject()) {
              for(const char* f : {"path", "file", "glb", "json"}) {
                if(item.HasMember(f) && item[f].IsString()) {
                  ap.assign(item[f].GetString(), item[f].GetStringLength());
                  break;
                  }
                }
              if((item.HasMember("replace") && item["replace"].IsBool() && item["replace"].GetBool()) ||
                 (item.HasMember("overrideClips") && item["overrideClips"].IsBool() && item["overrideClips"].GetBool()))
                rep = true;
              }
            const auto resolved = (root/ap).lexically_normal();
            if((contentPath(ap,"JSON") || contentPath(ap,"GLB")) && isContainedInRoot(resolved, meshRootCanon)) {
              meshAnims.push_back(resolved);
              meshClipSpecs.push_back({key, "", "", resolved, rep, nextOrder++});
              } else {
              Log::e("meshes: invalid animations path for \"",key,"\"");
              }
            };

          if(entry.value.HasMember("animations")) {
            const auto& animField = entry.value["animations"];
            if(animField.IsBool()) {
              useDefaultAnims = animField.GetBool();
              hasDefaultAnimToggle = true;
              } else if(animField.IsString()) {
              const std::string preset = toUpperAscii(std::string_view(animField.GetString(), animField.GetStringLength()));
              if(preset == "UE65" || preset == "HUMANOID_UE65") {
                useDefaultAnims = true;
                hasDefaultAnimToggle = true;
                preferUe65Anims = true;
                } else if(preset == "BASE" || preset == "HUMANOID_BASE") {
                useDefaultAnims = true;
                hasDefaultAnimToggle = true;
                preferUe65Anims = false;
                } else {
                addAnimPath(animField, false);
                }
              } else if(animField.IsObject()) {
              addAnimPath(animField, false);
              } else if(animField.IsArray()) {
              for(rapidjson::SizeType ai = 0; ai < animField.Size(); ++ai)
                addAnimPath(animField[ai], false);
              } else {
              Log::e("meshes: invalid animations field for \"",key,"\"");
              }
            }
          if(entry.value.HasMember("animationProfile") && entry.value["animationProfile"].IsString()) {
            const auto& profVal = entry.value["animationProfile"];
            const std::string preset = toUpperAscii(std::string_view(profVal.GetString(), profVal.GetStringLength()));
            if(preset == "UE65" || preset == "HUMANOID_UE65")
              preferUe65Anims = true;
            else if(preset == "BASE" || preset == "HUMANOID_BASE")
              preferUe65Anims = false;
            }

          if(entry.value.HasMember("overrides")) {
            const auto& ov = entry.value["overrides"];
            if(!ov.IsObject()) {
              Log::e("meshes: invalid overrides object for \"", key, "\"");
              } else {
              for(auto m = ov.MemberBegin(); m != ov.MemberEnd(); ++m) {
                const std::string clipName = toUpperAscii(std::string_view(m->name.GetString(), m->name.GetStringLength()));
                if(clipName.empty())
                  continue;
                std::string ap;
                std::string srcClip;
                if(m->value.IsString()) {
                  ap.assign(m->value.GetString(), m->value.GetStringLength());
                  } else if(m->value.IsObject()) {
                  for(const char* f : {"file", "path", "glb", "json"}) {
                    if(m->value.HasMember(f) && m->value[f].IsString()) {
                      ap.assign(m->value[f].GetString(), m->value[f].GetStringLength());
                      break;
                      }
                    }
                  for(const char* c : {"sourceClip", "clip"}) {
                    if(m->value.HasMember(c) && m->value[c].IsString()) {
                      srcClip = toUpperAscii(std::string_view(m->value[c].GetString(), m->value[c].GetStringLength()));
                      break;
                      }
                    }
                  }
                const auto resolved = (root / ap).lexically_normal();
                if((contentPath(ap, "JSON") || contentPath(ap, "GLB")) && isContainedInRoot(resolved, meshRootCanon)) {
                  meshAnims.push_back(resolved);
                  meshClipSpecs.push_back({key, clipName, srcClip, resolved, true, nextOrder++});
                  } else {
                  Log::e("meshes: invalid override path for \"", key, "\" clip \"", clipName, "\"");
                  }
                }
              }
            }

          if(!meshClipSpecs.empty()) {
            std::lock_guard<std::mutex> lock(reg.sync);
            auto& dst = reg.bySkeleton[key];
            dst.insert(dst.end(), meshClipSpecs.begin(), meshClipSpecs.end());
            }

          if(!hasGlb) {
            if(auto it = meshOverrides.find(key); it != meshOverrides.end()) {
              for(const auto& ap : meshAnims) {
                if(std::find(it->second.animations.begin(), it->second.animations.end(), ap) == it->second.animations.end())
                  it->second.animations.push_back(ap);
                }
              if(hasDefaultAnimToggle)
                it->second.useDefaultAnimations = useDefaultAnims;
              if(preferUe65Anims.has_value())
                it->second.preferUe65Animations = preferUe65Anims;
              std::lock_guard<std::mutex> lock(reg.sync);
              auto& meshDst = reg.byMeshKey[key];
              meshDst.insert(meshDst.end(), meshClipSpecs.begin(), meshClipSpecs.end());
              }
            ++count;
            continue;
            }

          const auto& value = entry.value["glb"];
          const std::string path(value.GetString(),value.GetStringLength());
          const std::filesystem::path relative(path);
          const auto meshFile=(root/relative).lexically_normal();
          if((!contentGlbPath(path) && !ResourcesInternal::contentPath(path,"JSK")) ||
             !isContainedInRoot(meshFile, meshRootCanon)) {
            Log::e("meshes: invalid glb path for \"",key,"\"");
            continue;
            }
          MeshOverride mesh = {
            meshFile,
            (std::filesystem::path("meshes")/relative).lexically_normal().generic_string(),
            wayHeightFileStamp(meshFile)
            };
          mesh.animations = std::move(meshAnims);
          mesh.useDefaultAnimations = useDefaultAnims;
          mesh.preferUe65Animations = preferUe65Anims;

          if(entry.value.HasMember("hierarchy")) {
            const auto& hVal = entry.value["hierarchy"];
            const auto hPath = hVal.IsString() ? std::string(hVal.GetString(),hVal.GetStringLength()) : std::string();
            const auto hFile = (root/hPath).lexically_normal();
            if(contentPath(hPath,"JSON") && isContainedInRoot(hFile, meshRootCanon))
              mesh.hierarchy = hFile;
            else
              Log::e("meshes: invalid hierarchy path for \"",key,"\"");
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
          {
            std::lock_guard<std::mutex> lock(reg.sync);
            reg.byMeshKey[key] = std::move(meshClipSpecs);
          }
          meshOverrides[std::move(key)] = std::move(mesh);
          ++count;
          }
        Log::i("meshes: ",count," entries from \"",root.string(),"\"");
        }
      }

    // Same-layer content/animations/overrides.json and <SKELETON>__<CLIP>.{glb,json}.
    const auto animDir = baseRoot / "animations";
    std::error_code ec;
    if(!std::filesystem::is_directory(animDir, ec) || ec)
      continue;
    auto animRootCanon = std::filesystem::weakly_canonical(animDir, ec);
    if(ec || animRootCanon.empty())
      animRootCanon = animDir.lexically_normal();

    auto registerClipSpec = [&](const std::string& skelKey,
                                const std::string& clipName,
                                const std::string& srcClip,
                                const std::filesystem::path& resolvedPath,
                                bool replace) {
      if(skelKey.empty() || resolvedPath.empty())
        return;
      const ClipOverrideSpec spec{skelKey, clipName, srcClip, resolvedPath, replace, nextOrder++};
      {
        std::lock_guard<std::mutex> lock(reg.sync);
        reg.bySkeleton[skelKey].push_back(spec);
        if(meshOverrides.find(skelKey) != meshOverrides.end())
          reg.byMeshKey[skelKey].push_back(spec);
      }
      if(auto it = meshOverrides.find(skelKey); it != meshOverrides.end()) {
        if(std::find(it->second.animations.begin(), it->second.animations.end(), resolvedPath) == it->second.animations.end())
          it->second.animations.push_back(resolvedPath);
        }
      };

    const auto overridesJson = animDir / "overrides.json";
    if(std::filesystem::is_regular_file(overridesJson, ec) && !ec && isContainedInRoot(overridesJson, animRootCanon)) {
      std::ifstream in(overridesJson, std::ios::binary);
      if(!in) {
        Log::e("animations: cannot read \"", FileUtil::pathToUtf8(overridesJson), "\"");
        } else {
        const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        rapidjson::Document doc;
        doc.Parse<rapidjson::kParseValidateEncodingFlag>(text.data(), text.size());
        if(doc.HasParseError() || !doc.IsObject()) {
          Log::e("animations: invalid overrides.json in \"", FileUtil::pathToUtf8(overridesJson), "\"");
          } else {
          auto parseClipEntry = [&](const std::string& skelKey,
                                    const std::string& clipName,
                                    const rapidjson::Value& val) {
            std::string relPath;
            std::string srcClip;
            bool replace = true;
            if(val.IsString()) {
              relPath.assign(val.GetString(), val.GetStringLength());
              } else if(val.IsObject()) {
              for(const char* f : {"file", "path", "glb", "json"}) {
                if(val.HasMember(f) && val[f].IsString()) {
                  relPath.assign(val[f].GetString(), val[f].GetStringLength());
                  break;
                  }
                }
              for(const char* c : {"sourceClip", "clip"}) {
                if(val.HasMember(c) && val[c].IsString()) {
                  srcClip = toUpperAscii(std::string_view(val[c].GetString(), val[c].GetStringLength()));
                  break;
                  }
                }
              if(val.HasMember("replace") && val["replace"].IsBool())
                replace = val["replace"].GetBool();
              }
            const auto resolved = resolveSafeAnimFile(animDir, "animations", relPath);
            if(resolved.empty()) {
              Log::e("animations: invalid or missing override path \"", relPath, "\" for \"",
                     skelKey, "::", clipName, "\" in \"", FileUtil::pathToUtf8(overridesJson), "\"");
              return;
              }
            registerClipSpec(skelKey, clipName, srcClip, resolved, replace);
            };

          if(doc.HasMember("overrides") && doc["overrides"].IsArray()) {
            for(const auto& item : doc["overrides"].GetArray()) {
              if(!item.IsObject() || !item.HasMember("skeleton") || !item["skeleton"].IsString() ||
                 !item.HasMember("clip") || !item["clip"].IsString()) {
                Log::e("animations: invalid array override entry in \"", FileUtil::pathToUtf8(overridesJson), "\"");
                continue;
                }
              const std::string skelKey = stripLastExtUpper(
                  std::string_view(item["skeleton"].GetString(), item["skeleton"].GetStringLength()));
              const std::string clipName = toUpperAscii(
                  std::string_view(item["clip"].GetString(), item["clip"].GetStringLength()));
              if(!skelKey.empty() && !clipName.empty())
                parseClipEntry(skelKey, clipName, item);
              }
            } else {
            const rapidjson::Value* mapObj = &doc;
            if(doc.HasMember("skeletons") && doc["skeletons"].IsObject())
              mapObj = &doc["skeletons"];
            else if(doc.HasMember("overrides") && doc["overrides"].IsObject())
              mapObj = &doc["overrides"];

            for(auto sm = mapObj->MemberBegin(); sm != mapObj->MemberEnd(); ++sm) {
              const std::string_view rawKey(sm->name.GetString(), sm->name.GetStringLength());
              if(mapObj == &doc && (rawKey == "format" || rawKey == "version"))
                continue;
              const std::string skelKey = stripLastExtUpper(rawKey);
              if(skelKey.empty() || !sm->value.IsObject())
                continue;
              const auto& skelObj = sm->value;
              const bool skelReplace =
                  (skelObj.HasMember("overrideClips") && skelObj["overrideClips"].IsBool() && skelObj["overrideClips"].GetBool()) ||
                  (skelObj.HasMember("replace") && skelObj["replace"].IsBool() && skelObj["replace"].GetBool());
              if(skelObj.HasMember("animations")) {
                auto regLib = [&](const rapidjson::Value& libVal) {
                  std::string relPath;
                  bool rep = skelReplace;
                  if(libVal.IsString())
                    relPath.assign(libVal.GetString(), libVal.GetStringLength());
                  else if(libVal.IsObject()) {
                    for(const char* f : {"file", "path", "glb", "json"}) {
                      if(libVal.HasMember(f) && libVal[f].IsString()) {
                        relPath.assign(libVal[f].GetString(), libVal[f].GetStringLength());
                        break;
                        }
                      }
                    if(libVal.HasMember("replace") && libVal["replace"].IsBool() && libVal["replace"].GetBool())
                      rep = true;
                    }
                  const auto resolved = resolveSafeAnimFile(animDir, "animations", relPath);
                  if(resolved.empty()) {
                    Log::e("animations: invalid or missing animations path \"", relPath, "\" for \"", skelKey, "\"");
                    return;
                    }
                  registerClipSpec(skelKey, "", "", resolved, rep);
                  };
                if(skelObj["animations"].IsArray()) {
                  for(const auto& item : skelObj["animations"].GetArray())
                    regLib(item);
                  } else {
                  regLib(skelObj["animations"]);
                  }
                }
              const rapidjson::Value& clipMap =
                  (skelObj.HasMember("clips") && skelObj["clips"].IsObject()) ? skelObj["clips"] : skelObj;
              for(auto cm = clipMap.MemberBegin(); cm != clipMap.MemberEnd(); ++cm) {
                const std::string_view rawClip(cm->name.GetString(), cm->name.GetStringLength());
                if(&clipMap == &skelObj && (rawClip == "animations" || rawClip == "overrideClips" || rawClip == "replace"))
                  continue;
                const std::string clipName = toUpperAscii(rawClip);
                if(!clipName.empty())
                  parseClipEntry(skelKey, clipName, cm->value);
                }
              }
            }
          }
        }
      }

    std::vector<std::filesystem::path> files;
    for(const auto& entry : std::filesystem::directory_iterator(animDir, ec)) {
      if(ec)
        break;
      std::error_code fileEc;
      if(entry.is_regular_file(fileEc) && !fileEc && isContainedInRoot(entry.path(), animRootCanon))
        files.push_back(entry.path());
      }
    std::sort(files.begin(), files.end());
    for(const auto& p : files) {
      const std::string ext = toUpperAscii(FileUtil::pathToUtf8(p.extension()));
      if(ext != ".GLB" && ext != ".JSON")
        continue;
      const std::string stemUpper = toUpperAscii(FileUtil::pathToUtf8(p.stem()));
      const size_t sep = stemUpper.find("__");
      if(sep == std::string::npos || sep == 0 || sep + 2 >= stemUpper.size())
        continue;
      const std::string skelKey  = stemUpper.substr(0, sep);
      const std::string clipName = stemUpper.substr(sep + 2);
      registerClipSpec(skelKey, clipName, "", p.lexically_normal(), true);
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

std::shared_ptr<const MotionMatchBank> Resources::implLoadXsomaBank(const std::filesystem::path& path) {
  std::lock_guard<std::recursive_mutex> guard(sync);
  std::error_code ec;
  const auto canon = std::filesystem::weakly_canonical(path, ec);
  const std::string key = (!ec && !canon.empty() ? canon : path.lexically_normal()).generic_string();
  if(auto it = xsomaBankCache.find(key); it != xsomaBankCache.end())
    return it->second;
  auto bank = std::make_shared<MotionMatchBank>();
  if(!bank->load(path)) {
    Log::e("xsoma: unable to load motion bank \"", FileUtil::pathToUtf8(path), "\"");
    xsomaBankCache.emplace(key, nullptr);
    return nullptr;
    }
  xsomaBankCache.emplace(key, bank);
  Log::i("xsoma: loaded motion bank ", bank->clipCount(), " clips from \"", FileUtil::pathToUtf8(path), "\"");
  return bank;
  }

const Skeleton* Resources::implLoadXsomaSkeleton(std::string_view name) {
  std::lock_guard<std::recursive_mutex> guard(sync);
  const std::string key = toUpperAscii(name);
  if(key.empty())
    return nullptr;
  if(auto it = xsomaSkeletonCache.find(key); it != xsomaSkeletonCache.end())
    return it->second.get();

  asset::ModelHierarchy hierarchy{};
  bool loaded = loadHierarchyData(key, hierarchy) && !hierarchy.nodes.empty();
  if(!loaded) {
    std::string mdhName = key;
    FileExt::assignExt(mdhName, "MDH");
    loaded = loadHierarchyData(mdhName, hierarchy) && !hierarchy.nodes.empty();
    }
  if(!loaded) {
    std::string mdlName = key;
    FileExt::assignExt(mdlName, "MDL");
    asset::Model mdl{};
    if(loadModelData(mdlName, mdl) && !mdl.hierarchy.nodes.empty()) {
      hierarchy = std::move(mdl.hierarchy);
      loaded = true;
      }
    }
  if(loaded) {
    auto skel = std::make_shared<Skeleton>(hierarchy, nullptr, key);
    const Skeleton* ptr = skel.get();
    xsomaSkeletonCache.emplace(key, std::move(skel));
    return ptr;
    }
  if(const Skeleton* fallback = loadSkeleton(key))
    return fallback;

  xsomaSkeletonCache.emplace(key, nullptr);
  return nullptr;
  }

void Resources::indexXsomaSidecars() {
  std::lock_guard<std::recursive_mutex> guard(sync);
  if(!xsomaSidecars)
    xsomaSidecars = std::make_shared<XsomaSidecar::ManifestIndex>();
  const auto baseContent = !isStandaloneMode() ? baseContentRoot() : std::filesystem::path();
  XsomaSidecar::scanManifests(contentDirs(), baseContent, *xsomaSidecars);
  }

void Resources::attachXsomaSidecars(std::string_view animName, Animation& anim) {
  std::lock_guard<std::recursive_mutex> guard(sync);
  if(XsomaSidecar::enabled() && (!xsomaSidecars || !xsomaSidecars->indexed))
    indexXsomaSidecars();
  static const XsomaSidecar::ManifestIndex kEmptyIndex{};
  const XsomaSidecar::ManifestIndex& index = xsomaSidecars ? *xsomaSidecars : kEmptyIndex;
  XsomaSidecar::LoadCallbacks callbacks;
  if(XsomaSidecar::enabled()) {
    callbacks.loadAnimLibrary = [this](const std::filesystem::path& p) {
      return implLoadAnimationLibrary(p);
      };
    callbacks.loadMotionBank = [this](const std::filesystem::path& p) {
      return implLoadXsomaBank(p);
      };
    callbacks.loadTargetSkeleton = [this](std::string_view skelName) {
      return implLoadXsomaSkeleton(skelName);
      };
    }
  XsomaSidecar::attachToAnimation(animName, anim, index, callbacks);
  }

void ResourcesInternal::applyGltfMeshAnimations(
    GltfSkinnedModel& loaded,
    std::string_view key,
    const std::vector<std::filesystem::path>& fallbackAnimations,
    bool useDefaultAnimations,
    std::optional<bool> preferUe65Animations,
    const std::function<const GltfAnimationLibrary*(const std::filesystem::path&)>& loadLib,
    const std::function<std::filesystem::path(bool)>& defaultHumanoidLib) {
  const std::string keyUpper = Resources::toUpperAscii(key);
  std::vector<ClipOverrideSpec> specs;
  {
    auto& reg = animOverrideRegistry();
    std::lock_guard<std::mutex> lock(reg.sync);
    if(auto it = reg.byMeshKey.find(keyUpper); it != reg.byMeshKey.end())
      specs = it->second;
  }
  if(specs.empty() && !fallbackAnimations.empty()) {
    uint64_t ord = 0;
    for(const auto& p : fallbackAnimations)
      specs.push_back({keyUpper, "", "", p, false, ord++});
    }
  std::stable_sort(specs.begin(), specs.end(),
                   [](const ClipOverrideSpec& a, const ClipOverrideSpec& b) {
                     return a.order < b.order;
                     });

  for(const auto& spec : specs) {
    const auto* lib = loadLib(spec.libPath);
    if(lib == nullptr || lib->clips.empty())
      continue;
    if(!spec.targetClip.empty()) {
      size_t foundIdx = size_t(-1);
      const std::string& wantSrc = !spec.sourceClip.empty() ? spec.sourceClip : spec.targetClip;
      for(size_t i = 0; i < lib->clips.size(); ++i) {
        if(Resources::toUpperAscii(lib->clips[i].name) == wantSrc) {
          foundIdx = i;
          break;
          }
        }
      if(foundIdx == size_t(-1) && spec.sourceClip.empty() && lib->clips.size() == 1)
        foundIdx = 0;
      if(foundIdx == size_t(-1)) {
        Log::e("animations: clip \"", wantSrc, "\" not found in \"", FileUtil::pathToUtf8(spec.libPath), "\"");
        continue;
        }
      GltfAnimationLibrary singleLib;
      singleLib.hierarchy     = lib->hierarchy;
      singleLib.profile       = lib->profile;
      singleLib.overrideClips = spec.replace;
      singleLib.headers.push_back(foundIdx < lib->headers.size() ? lib->headers[foundIdx] : asset::MdsAnimation{});
      singleLib.clips.push_back(lib->clips[foundIdx]);
      singleLib.headers[0].name = spec.targetClip;
      singleLib.clips[0].name   = spec.targetClip;
      singleLib.clipReplace.push_back(spec.replace);
      AnimRetarget::mergeLibrary(loaded, singleLib, spec.replace);
      } else {
      AnimRetarget::mergeLibrary(loaded, *lib, spec.replace);
      }
    }

  if(useDefaultAnimations) {
    const auto profile = AnimRetarget::detectProfileForHierarchy(loaded.hierarchy);
    if(profile.isHumanoid()) {
      const bool preferUe65 = preferUe65Animations.value_or(profile.isUe65Rig());
      const auto defPath = defaultHumanoidLib(preferUe65);
      if(!defPath.empty()) {
        if(const auto* lib = loadLib(defPath))
          AnimRetarget::mergeLibrary(loaded, *lib, false);
        }
      }
    }
  }

std::filesystem::path Resources::defaultHumanoidAnimLibrary(bool preferUe65) const {
  std::error_code ec;
  const auto dirs = contentDirs();
  if(preferUe65) {
    for(auto it = dirs.rbegin(); it != dirs.rend(); ++it) {
      const auto glbPath = (*it) / "animations" / "humanoid_ue65.glb";
      if(std::filesystem::is_regular_file(glbPath, ec))
        return glbPath;
      const auto jsonPath = (*it) / "animations" / "humanoid_ue65.json";
      if(std::filesystem::is_regular_file(jsonPath, ec))
        return jsonPath;
      }
    }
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
