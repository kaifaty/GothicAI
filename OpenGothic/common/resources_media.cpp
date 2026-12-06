#include "resources.h"
#include "resources_internal.h"
#include "audiodata.h"
#include "contentcensus.h"
#include "gameservices.h"
#include "utils/ascii.h"
#include "utils/fileext.h"
#include "utils/utf8path.h"

#include <Tempest/Log>
#include <Tempest/MemReader>
#include <Tempest/Sound>

#include <algorithm>
#include <array>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace {

std::vector<std::filesystem::path>& modDataStorage() {
  static std::vector<std::filesystem::path> dirs;
  return dirs;
  }

std::vector<std::filesystem::path>& packageDirStorage() {
  static std::vector<std::filesystem::path> dirs;
  return dirs;
  }

bool parseSafeRelativeSegments(std::string_view rawPath,
                             bool allowEmpty,
                             std::vector<std::string>& outSegments) {
  outSegments.clear();
  if(rawPath.empty())
    return allowEmpty;
  if(rawPath.find('\0') != std::string_view::npos)
    return false;

  std::string norm(rawPath);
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

  size_t pos = 0;
  while(pos < norm.size()) {
    size_t slash = norm.find('/', pos);
    if(slash == std::string::npos)
      slash = norm.size();
    std::string seg = norm.substr(pos, slash - pos);
    if(seg.empty() || seg == "." || seg == "..")
      return false;
    outSegments.push_back(std::move(seg));
    pos = slash + 1;
    }
  return !outSegments.empty();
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

std::filesystem::path resolveInContentDir(const std::filesystem::path& contentRoot,
                                          const std::vector<std::string>& subSegments,
                                          const std::vector<std::string>& pathSegments) {
  std::error_code ec;
  auto baseRoot = contentRoot;
  for(const auto& seg : subSegments)
    baseRoot /= FileUtil::pathFromUtf8(seg);
  if(!std::filesystem::is_directory(baseRoot, ec) || ec)
    return {};

  auto rootCanon = std::filesystem::weakly_canonical(baseRoot, ec);
  if(ec || rootCanon.empty())
    rootCanon = baseRoot.lexically_normal();

  auto exact = baseRoot;
  for(const auto& seg : pathSegments)
    exact /= FileUtil::pathFromUtf8(seg);
  if(std::filesystem::is_regular_file(exact, ec) && !ec && isContainedInRoot(exact, rootCanon))
    return exact;

  auto cur = baseRoot;
  for(size_t i = 0; i < pathSegments.size(); ++i) {
    const bool last = (i + 1 == pathSegments.size());
    auto next = cur / FileUtil::pathFromUtf8(pathSegments[i]);
    const bool directMatch = last ? std::filesystem::is_regular_file(next, ec)
                                  : std::filesystem::is_directory(next, ec);
    if(directMatch && !ec) {
      cur = std::move(next);
      continue;
      }

    const std::string wantUpper = Resources::toUpperAscii(pathSegments[i]);
    std::vector<std::filesystem::path> matches;
    for(const auto& entry : std::filesystem::directory_iterator(cur, ec)) {
      if(ec)
        break;
      std::error_code typeEc;
      const bool okType = last ? entry.is_regular_file(typeEc) : entry.is_directory(typeEc);
      if(!okType || typeEc)
        continue;
      const std::string entryName = FileUtil::pathToUtf8(entry.path().filename());
      if(Resources::toUpperAscii(entryName) == wantUpper)
        matches.push_back(entry.path());
      }
    if(ec || matches.empty())
      return {};
    std::sort(matches.begin(), matches.end(), [](const auto& a, const auto& b) {
      return FileUtil::pathToUtf8(a.filename()) < FileUtil::pathToUtf8(b.filename());
      });
    cur = std::move(matches.front());
    }

  if(!std::filesystem::is_regular_file(cur, ec) || ec)
    return {};
  if(!isContainedInRoot(cur, rootCanon))
    return {};
  return cur;
  }

std::filesystem::path resolveInContentDir(const std::filesystem::path& contentRoot,
                                          std::string_view subDir,
                                          std::string_view rawPath) {
  std::vector<std::string> subSegments;
  std::vector<std::string> pathSegments;
  if(!parseSafeRelativeSegments(subDir, true, subSegments) ||
     !parseSafeRelativeSegments(rawPath, false, pathSegments))
    return {};
  return resolveInContentDir(contentRoot, subSegments, pathSegments);
  }

bool hasAnyExtensionInBasename(std::string_view path) {
  const auto slash = path.find_last_of("/\\");
  const auto base  = (slash == std::string_view::npos) ? path : path.substr(slash + 1);
  return base.find('.') != std::string_view::npos;
  }

bool readSoundFileBytes(const std::filesystem::path& path, std::vector<uint8_t>& out) {
  std::ifstream file(path, std::ios::binary | std::ios::ate);
  if(!file)
    return false;
  const auto pos = file.tellg();
  if(pos <= 0)
    return false;
  out.resize(static_cast<size_t>(pos));
  file.seekg(0, std::ios::beg);
  return static_cast<bool>(file.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(pos)));
  }

} // namespace

void ResourcesInternal::resetModDataDirs() {
  modDataStorage().clear();
  packageDirStorage().clear();
  }

void Resources::setModDataDirs(std::vector<std::filesystem::path> dirs) {
  auto& storage = modDataStorage();
  storage.clear();
  for(auto& d : dirs) {
    if(!d.empty())
      storage.push_back(std::move(d));
    }
  }

const std::vector<std::filesystem::path>& Resources::modDataDirs() {
  return modDataStorage();
  }

void Resources::setPackageDirs(std::vector<std::filesystem::path> dirs) {
  auto& storage = packageDirStorage();
  storage.clear();
  for(auto& d : dirs) {
    if(!d.empty())
      storage.push_back(std::move(d));
    }
  }

const std::vector<std::filesystem::path>& Resources::packageDirs() {
  return packageDirStorage();
  }

std::string Resources::toUpperAscii(std::string_view text) {
  std::string out(text);
  for(char& c : out)
    c = GothicText::asciiUpper(c);
  return out;
  }

std::filesystem::path Resources::resolveContentFile(std::string_view subDir, std::string_view rawPath) {
  std::vector<std::string> subSegments;
  std::vector<std::string> pathSegments;
  if(!parseSafeRelativeSegments(subDir, true, subSegments) ||
     !parseSafeRelativeSegments(rawPath, false, pathSegments))
    return {};

  const auto dirs = contentDirs();
  for(auto it = dirs.rbegin(); it != dirs.rend(); ++it) {
    auto found = resolveInContentDir(*it, subSegments, pathSegments);
    if(!found.empty())
      return found;
    }
  return {};
  }

std::vector<std::filesystem::path> Resources::resolveContentFiles(std::string_view subDir, std::string_view rawPath) {
  std::vector<std::filesystem::path> out;
  std::vector<std::string> subSegments;
  std::vector<std::string> pathSegments;
  if(!parseSafeRelativeSegments(subDir, true, subSegments) ||
     !parseSafeRelativeSegments(rawPath, false, pathSegments))
    return out;

  const auto dirs = contentDirs();
  for(auto it = dirs.rbegin(); it != dirs.rend(); ++it) {
    auto found = resolveInContentDir(*it, subSegments, pathSegments);
    if(!found.empty())
      out.push_back(std::move(found));
    }
  return out;
  }

std::filesystem::path Resources::resolveMusicAsset(std::string_view fileOrName,
                                                   uint32_t* outLoopStartMs,
                                                   uint32_t* outLoopEndMs) {
  return resolveMusicAsset(fileOrName, static_cast<std::string*>(nullptr), outLoopStartMs, outLoopEndMs);
  }

std::filesystem::path Resources::resolveMusicAsset(std::string_view fileOrName,
                                                   std::string* resolvedSource,
                                                   uint32_t* outLoopStartMs,
                                                   uint32_t* outLoopEndMs) {
  if(resolvedSource != nullptr)
    resolvedSource->clear();
  if(outLoopStartMs != nullptr)
    *outLoopStartMs = 0;
  if(outLoopEndMs != nullptr)
    *outLoopEndMs = 0;
  if(fileOrName.empty())
    return {};

  std::vector<std::string> safeSegments;
  if(!parseSafeRelativeSegments(fileOrName, false, safeSegments))
    return {};

  const bool hasExt = hasAnyExtensionInBasename(fileOrName);
  const bool isSgt  = FileExt::hasExt(fileOrName, "SGT");
  const auto dirs   = contentDirs();
  for(auto it = dirs.rbegin(); it != dirs.rend(); ++it) {
    auto found = resolveInContentDir(*it, "music", fileOrName);
    if(found.empty() && !hasExt) {
      std::string cand(fileOrName);
      cand += ".ogg";
      found = resolveInContentDir(*it, "music", cand);
      if(found.empty()) {
        cand.resize(fileOrName.size());
        cand += ".wav";
        found = resolveInContentDir(*it, "music", cand);
        }
      } else if(found.empty() && isSgt && fileOrName.size() > 4) {
      std::string cand(fileOrName.substr(0, fileOrName.size() - 4));
      cand += ".ogg";
      found = resolveInContentDir(*it, "music", cand);
      if(found.empty()) {
        cand.resize(fileOrName.size() - 4);
        cand += ".wav";
        found = resolveInContentDir(*it, "music", cand);
        }
      }
    if(!found.empty()) {
      const std::string src = FileUtil::pathToUtf8(found.generic_string());
      if(resolvedSource != nullptr)
        *resolvedSource = src;
      if(inst != nullptr && inst->census != nullptr)
        inst->census->replaced(fileOrName, src);
      return found;
      }
    }

  if(inst != nullptr && !isStandaloneMode()) {
    if(const auto* track = inst->baseMusic.find(fileOrName)) {
      if(track->failure) {
        Tempest::Log::e("base: music \"", fileOrName, "\": ", *track->failure);
        if(inst->census != nullptr)
          inst->census->missing(fileOrName, *track->failure);
        return {};
        }
      try {
        auto verified = MusicData::verifyPayloadFile(inst->baseMusic, *track, fileOrName);
        if(inst->census != nullptr)
          inst->census->musicLoaded(fileOrName, *track);
        if(resolvedSource != nullptr)
          *resolvedSource = "base/music/" + track->file;
        auto clampMs = [](uint64_t ms) -> uint32_t {
          return ms > std::numeric_limits<uint32_t>::max()
                   ? std::numeric_limits<uint32_t>::max()
                   : static_cast<uint32_t>(ms);
          };
        if(outLoopStartMs != nullptr)
          *outLoopStartMs = clampMs(track->loopStartMs);
        if(outLoopEndMs != nullptr)
          *outLoopEndMs = clampMs(track->loopEndMs);
        return verified;
        }
      catch(const std::exception& error) {
        Tempest::Log::e("base: ", error.what());
        if(inst->census != nullptr)
          inst->census->missing(fileOrName, error.what());
        return {};
        }
      }
    }

  return {};
  }

Tempest::Sound Resources::implLoadSoundBuffer(std::string_view name) {
  if(name.empty())
    return Tempest::Sound();

  auto& external = GameServices::inst().externalSoundFn;
  if(!(external && external(name,fBuff))) {
    std::filesystem::path contentSound;
    static constexpr std::array<std::string_view, 4> kSoundSubDirs = {"sounds", "sound", "sfx", "speech"};
    const bool hasExt = hasAnyExtensionInBasename(name);
    const bool isWav  = FileExt::hasExt(name, "WAV");
    const bool isOgg  = FileExt::hasExt(name, "OGG");
    const auto dirs   = contentDirs();

    for(auto it = dirs.rbegin(); it != dirs.rend() && contentSound.empty(); ++it) {
      for(std::string_view subDir : kSoundSubDirs) {
        contentSound = resolveInContentDir(*it, subDir, name);
        if(!contentSound.empty())
          break;
        if(!hasExt) {
          std::string cand(name);
          cand += ".ogg";
          contentSound = resolveInContentDir(*it, subDir, cand);
          if(!contentSound.empty())
            break;
          cand.resize(name.size());
          cand += ".wav";
          contentSound = resolveInContentDir(*it, subDir, cand);
          if(!contentSound.empty())
            break;
          } else if(isWav && name.size() > 4) {
          std::string cand(name.substr(0, name.size() - 4));
          cand += ".ogg";
          contentSound = resolveInContentDir(*it, subDir, cand);
          if(!contentSound.empty())
            break;
          } else if(isOgg && name.size() > 4) {
          std::string cand(name.substr(0, name.size() - 4));
          cand += ".wav";
          contentSound = resolveInContentDir(*it, subDir, cand);
          if(!contentSound.empty())
            break;
          }
        }
      }

    if(!contentSound.empty()) {
      if(!readSoundFileBytes(contentSound, fBuff)) {
        Tempest::Log::e("unable to read sound \"", FileUtil::pathToUtf8(contentSound), "\"");
        return Tempest::Sound();
        }
      if(census)
        census->replaced(name, FileUtil::pathToUtf8(contentSound.generic_string()));
      } else {
      const auto* source = baseAudio.find(name);
      if(source==nullptr)
        return Tempest::Sound();
      try {
        AudioData::readPayload(baseAudio,*source,name,fBuff);
        }
      catch(const std::exception& error) {
        Tempest::Log::e("base: ",error.what());
        if(census) census->missing(name,error.what());
        return Tempest::Sound();
        }
      if(census) census->audioLoaded(name,*source);
      }
    }
  try {
    Tempest::MemReader rd(fBuff.data(),fBuff.size());
    return Tempest::Sound(rd);
    }
  catch(...) {
    auto cname = std::string (name);
    Tempest::Log::e("unable to load sound \"",cname,"\"");
    return Tempest::Sound();
    }
  }
