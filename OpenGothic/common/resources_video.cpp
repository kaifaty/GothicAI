#include "resources.h"
#include "basestore.h"
#include "commandline.h"
#include "contentcensus.h"
#include "utils/utf8path.h"
#include "videodata.h"

#include <Tempest/Log>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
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

namespace {

bool isSafeRelativeVideoPath(std::string_view raw, std::filesystem::path& outRel) {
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
  const auto p = FileUtil::pathFromUtf8(norm);
  if(p.is_absolute() || p.has_root_name() || p.has_root_directory())
    return false;
  for(const auto& part : p) {
    if(part == ".." || part == ".")
      return false;
    }
  outRel = p;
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

std::filesystem::path findVideoInDir(const std::filesystem::path& dir,
                                     const std::filesystem::path& rel) {
  std::error_code ec;
  if(!std::filesystem::is_directory(dir, ec) || ec)
    return {};
  auto rootCanon = std::filesystem::weakly_canonical(dir, ec);
  if(ec || rootCanon.empty())
    rootCanon = dir.lexically_normal();

  const auto exact = dir / rel;
  if(std::filesystem::is_regular_file(exact, ec) && !ec && isContainedInRoot(exact, rootCanon))
    return exact;

  auto cur = dir;
  std::vector<std::filesystem::path> segments;
  for(const auto& seg : rel)
    segments.push_back(seg);
  for(size_t i = 0; i < segments.size(); ++i) {
    const bool last = (i + 1 == segments.size());
    auto next = cur / segments[i];
    const bool direct = last ? std::filesystem::is_regular_file(next, ec)
                             : std::filesystem::is_directory(next, ec);
    if(direct && !ec && isContainedInRoot(next, rootCanon)) {
      cur = std::move(next);
      continue;
      }
    const std::string want = Resources::toUpperAscii(FileUtil::pathToUtf8(segments[i]));
    std::vector<std::filesystem::path> matches;
    for(const auto& entry : std::filesystem::directory_iterator(cur, ec)) {
      if(ec)
        break;
      std::error_code typeEc;
      const bool okType = last ? entry.is_regular_file(typeEc) : entry.is_directory(typeEc);
      if(!okType || typeEc)
        continue;
      if(Resources::toUpperAscii(FileUtil::pathToUtf8(entry.path().filename())) == want)
        matches.push_back(entry.path());
      }
    if(ec || matches.empty())
      return {};
    std::sort(matches.begin(), matches.end(), [](const auto& a, const auto& b) {
      return FileUtil::pathToUtf8(a.filename()) < FileUtil::pathToUtf8(b.filename());
      });
    cur = std::move(matches.front());
    if(!isContainedInRoot(cur, rootCanon))
      return {};
    }
  return std::filesystem::is_regular_file(cur, ec) && !ec && isContainedInRoot(cur, rootCanon)
             ? cur
             : std::filesystem::path{};
  }

std::filesystem::path resolveModVideoPath(std::string_view name, std::string& outCanonicalKey) {
  outCanonicalKey = Resources::toUpperAscii(name);
  if(name.empty())
    return {};

  std::string_view stemView = name;
  if(const size_t dot = name.find_last_of('.'); dot != std::string_view::npos && dot > 0) {
    const size_t slash = name.find_last_of("/\\");
    if(slash == std::string_view::npos || dot > slash + 1)
      stemView = name.substr(0, dot);
    }
  const std::string stemUpper = Resources::toUpperAscii(stemView);
  const std::vector<std::string> keyCandidates = {
    outCanonicalKey,
    stemUpper,
    stemUpper + ".BIK",
    stemUpper + ".GVIDEO",
    };

  auto resolveRelativeVideo = [](const std::filesystem::path& videoDir, std::string_view relStr) -> std::filesystem::path {
    std::filesystem::path rel;
    if(!isSafeRelativeVideoPath(relStr, rel))
      return {};
    if(auto found = findVideoInDir(videoDir, rel); !found.empty())
      return found;
    return Resources::resolveContentFile("video", relStr);
    };

  std::error_code ec;
  const auto dirs = Resources::contentDirs();
  for(auto it = dirs.rbegin(); it != dirs.rend(); ++it) {
    const auto videoDir = (*it) / "video";
    if(!std::filesystem::is_directory(videoDir, ec) || ec)
      continue;

    const auto manifestPath = videoDir / "videos.json";
    if(std::filesystem::is_regular_file(manifestPath, ec) && !ec) {
      std::ifstream in(manifestPath, std::ios::binary);
      if(in) {
        const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        rapidjson::Document doc;
        doc.Parse<rapidjson::kParseValidateEncodingFlag>(text.data(), text.size());
        if(doc.HasParseError() || !doc.IsObject()) {
          Log::e("video: invalid videos.json in \"", FileUtil::pathToUtf8(manifestPath), "\"");
          } else {
          auto checkValue = [&](const rapidjson::Value& val) -> std::filesystem::path {
            std::string relStr;
            if(val.IsString()) {
              relStr.assign(val.GetString(), val.GetStringLength());
              } else if(val.IsObject()) {
              for(const char* field : {"file", "path", "gvideo"}) {
                if(val.HasMember(field) && val[field].IsString()) {
                  relStr.assign(val[field].GetString(), val[field].GetStringLength());
                  break;
                  }
                }
              }
            if(relStr.empty())
              return {};
            auto resolved = resolveRelativeVideo(videoDir, relStr);
            if(resolved.empty())
              Log::e("video: invalid or missing mod video path \"", relStr, "\" in \"", FileUtil::pathToUtf8(manifestPath), "\"");
            return resolved;
            };

          if(doc.HasMember("videos") && doc["videos"].IsArray()) {
            for(const auto& candKey : keyCandidates) {
              for(const auto& item : doc["videos"].GetArray()) {
                if(!item.IsObject())
                  continue;
                std::string entryName;
                if(item.HasMember("name") && item["name"].IsString())
                  entryName.assign(item["name"].GetString(), item["name"].GetStringLength());
                else if(item.HasMember("source") && item["source"].IsObject() &&
                        item["source"].HasMember("name") && item["source"]["name"].IsString())
                  entryName.assign(item["source"]["name"].GetString(), item["source"]["name"].GetStringLength());
                if(Resources::toUpperAscii(entryName) != candKey)
                  continue;
                if(auto resolved = checkValue(item); !resolved.empty()) {
                  outCanonicalKey = candKey;
                  return resolved;
                  }
                }
              }
            } else {
            const rapidjson::Value& mapObj =
                (doc.HasMember("videos") && doc["videos"].IsObject()) ? doc["videos"] : doc;
            for(const auto& candKey : keyCandidates) {
              for(auto m = mapObj.MemberBegin(); m != mapObj.MemberEnd(); ++m) {
                const std::string_view mKey(m->name.GetString(), m->name.GetStringLength());
                if(&mapObj == &doc && (mKey == "format" || mKey == "version" || mKey == "fingerprint" ||
                                       mKey == "identity" || mKey == "index_sha256"))
                  continue;
                if(Resources::toUpperAscii(mKey) != candKey)
                  continue;
                if(auto resolved = checkValue(m->value); !resolved.empty()) {
                  outCanonicalKey = candKey;
                  return resolved;
                  }
                }
              }
            }
          }
        }
      }

    // Direct sanitized relative path / <stem>.gvideo lookup inside videoDir.
    std::vector<std::string> directCandidates;
    directCandidates.emplace_back(name);
    directCandidates.emplace_back(std::string(name) + ".gvideo");
    if(stemView != name)
      directCandidates.emplace_back(std::string(stemView) + ".gvideo");
    else
      directCandidates.emplace_back(std::string(stemView) + ".bik.gvideo");

    for(const auto& cand : directCandidates) {
      std::filesystem::path rel;
      if(!isSafeRelativeVideoPath(cand, rel))
        continue;
      if(auto found = findVideoInDir(videoDir, rel); !found.empty())
        return found;
      }
    }

  return {};
  }

} // namespace

struct Resources::VideoBase {
  std::shared_ptr<std::atomic_bool> cancelled=std::make_shared<std::atomic_bool>(false);
  std::mutex sync;
  BaseStore::Selection selection;
  std::map<std::string,std::filesystem::path> files;
  bool ready=false;
  };

void Resources::stopVideoBase() {
  if(videoBase) videoBase->cancelled->store(true);
  if(videoWorker.joinable()) videoWorker.join();
  if(videoBase && videoBase->selection.publication.valid()) videoBase->selection.publication.wait();
  }

void Resources::startVideoBase() {
  if(inst == nullptr || inst->dev == nullptr || isStandaloneMode())
    return;
  std::lock_guard<std::mutex> guard(inst->videoStartSync);
  if(inst->videoBase) return;
  inst->videoBase=std::make_shared<VideoBase>();
  const auto state=inst->videoBase;
  const auto gothic=std::filesystem::path(CommandLine::inst().rootPath());
  const auto mainBase=inst->automaticBase.path;
  inst->videoWorker=std::thread([state,gothic,mainBase] {
    try {
      auto selection=BaseStore::resolveVideos(gothic,mainBase,[](std::string_view message) {
        // Background selection diagnostics do not use the application's log callback.
        std::fprintf(stderr,"%.*s\n",int(message.size()),message.data());
        },state->cancelled);
      std::map<std::string,std::filesystem::path> files;
      for(const auto& entry:VideoData::readIndex(selection.path)) files.emplace(entry.source.name,selection.path/entry.file);
      std::lock_guard<std::mutex> guard(state->sync);
      state->selection=std::move(selection);
      state->files=std::move(files);
      state->ready=true;
      }
    catch(const std::exception& error) {
      if(!state->cancelled->load()) std::fprintf(stderr,"video base: preparation failed: %s\n",error.what());
      std::lock_guard<std::mutex> guard(state->sync);
      state->ready=true;
      }
    });
  }

std::unique_ptr<VideoData::Reader> Resources::loadVideo(std::string_view name) {
  std::string modKey;
  if(const auto modPath = resolveModVideoPath(name, modKey); !modPath.empty()) {
    try {
      return std::make_unique<VideoData::Reader>(modPath);
      }
    catch(const std::exception& error) {
      Log::e("video: failed to open mod video \"", FileUtil::pathToUtf8(modPath), "\": ", error.what());
      if(isStandaloneMode()) {
        if(inst != nullptr && inst->census)
          inst->census->missing(modKey, error.what());
        return {};
        }
      }
    }

  if(isStandaloneMode()) {
    std::string key = toUpperAscii(name);
    Log::i("video skipped: \"", name, "\": missing from content/video");
    if(inst != nullptr && inst->census)
      inst->census->missing(key, "missing from content/video");
    return {};
    }

  startVideoBase();
  std::string key = toUpperAscii(name);
  std::filesystem::path path;
  bool ready=false;
  if(inst->videoBase) {
    std::lock_guard<std::mutex> guard(inst->videoBase->sync);
    ready=inst->videoBase->ready;
    auto found=inst->videoBase->files.find(key);
    if(found==inst->videoBase->files.end()) found=inst->videoBase->files.find(key+".BIK");
    if(found!=inst->videoBase->files.end()) path=found->second;
    }
  if(path.empty()) {
    if(std::filesystem::path(key).extension().empty()) key+=".BIK";
    // Requested by GOTHIC.DAT, with no source in the supported installation.
    static constexpr std::string_view absentFromInstallation[]={"ADDON_TITLE.BIK"};
    const bool absent=std::find(std::begin(absentFromInstallation),std::end(absentFromInstallation),key)!=std::end(absentFromInstallation);
    const char* reason=absent ? "absent from installation" :
                       ready ? "missing from video base" : "video base is still preparing";
    Log::i("video skipped: \"",name,"\": ",reason);
    if(inst->census) inst->census->missing(key,reason);
    return {};
    }
  return std::make_unique<VideoData::Reader>(path);
  }

void Resources::videoFrameRead(std::string_view name) {
  if(inst == nullptr || !inst->census)
    return;
  std::string modKey;
  if(const auto modPath = resolveModVideoPath(name, modKey); !modPath.empty()) {
    inst->census->replaced(modKey, FileUtil::pathToUtf8(modPath.generic_string()));
    return;
    }
  if(!inst->videoBase)
    return;
  std::string key = toUpperAscii(name);
  std::lock_guard<std::mutex> guard(inst->videoBase->sync);
  auto found=inst->videoBase->files.find(key);
  if(found==inst->videoBase->files.end()) found=inst->videoBase->files.find(key+".BIK");
  if(found!=inst->videoBase->files.end())
    inst->census->replaced(found->first,"base/videos/"+found->second.filename().string());
  }
