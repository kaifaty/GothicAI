#include "resources.h"
#include "resources_internal.h"
#include "audiodata.h"
#include "contentcensus.h"
#include "gameservices.h"
#include "graphics/mesh/lipsynctrack.h"
#include "utils/ascii.h"
#include "utils/fileext.h"
#include "utils/utf8path.h"

#include <Tempest/Log>
#include <Tempest/MemReader>
#include <Tempest/Sound>

#include <algorithm>
#include <array>
#include <chrono>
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

std::filesystem::path findSoundOverride(std::string_view name, const std::vector<std::filesystem::path>& dirs) {
  std::filesystem::path contentSound;
  static constexpr std::array<std::string_view, 4> kSoundSubDirs = {"sounds", "sound", "sfx", "speech"};
  const bool hasExt = hasAnyExtensionInBasename(name);
  const bool isWav  = FileExt::hasExt(name, "WAV");
  const bool isOgg  = FileExt::hasExt(name, "OGG");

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

  return contentSound;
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

bool Resources::prepareSoundBuffers(const std::vector<std::string_view>& names) {
  if(names.empty())
    return true;
  std::unique_lock guard(inst->audioBatchSync,std::try_to_lock);
  if(!guard.owns_lock())
    return false;
  const auto* first=inst->baseAudio.find(names.front());
  if(first==nullptr)
    return true;

  // One effect at a time. Never wait here or let a discarded request block
  // the game thread when replacing its future.
  auto& pending=inst->pendingAudio;
  if(pending.valid()) {
    if(pending.wait_for(std::chrono::seconds(0))!=std::future_status::ready)
      return false;
    if(inst->pendingAudioPayload==first->payload) {
      inst->preparedAudio=pending.get();
      return true;
      }
    }

  uint64_t remaining=2*1024*1024;
  std::vector<std::pair<std::string,AudioData::Sound>> files;
  for(auto name:names) {
    auto* source=inst->baseAudio.find(name);
    if(source==nullptr || source->size>remaining)
      break;
    remaining-=source->size;
    files.emplace_back(name,*source);
    }
  if(files.empty())
    return true;

  // Only copied base metadata crosses threads. Overrides, decoding and the
  // choice of variant still run through the normal loading path.
  inst->preparedAudio.clear();
  pending={};
  try {
    pending=std::async(std::launch::async,[dir=inst->baseAudio.dir, files=std::move(files)] {
      AudioData::Index index;
      index.dir=dir;
      AudioBatch batch;
      for(auto& [name,source]:files) {
        try {
          std::vector<uint8_t> bytes;
          AudioData::readPayload(index,source,name,bytes);
          batch.emplace(source.payload,std::move(bytes));
          }
        catch(const std::runtime_error&) {
          // A failed hint is retried and reported only if the base file wins.
          }
        }
      return batch;
      });
    inst->pendingAudioPayload=first->payload;
    }
  catch(const std::system_error&) {
    return true; // No worker available. Use the normal synchronous read.
    }
  return false;
  }

std::function<Tempest::Sound()> Resources::soundReader(std::string name) {
  // A mod callback may call back into the game. Only copied bytes, search
  // roots and the selected base record are safe to hand to an audio worker.
  std::lock_guard<std::recursive_mutex> guard(inst->sync);
  std::vector<uint8_t> data;
  auto& fn=GameServices::inst().externalSoundFn;
  const bool supplied=fn && fn(name,data);
  auto* base=inst->baseAudio.find(name);
  return [name=std::move(name),data=std::move(data),supplied,dirs=contentDirs(),
          dir=inst->baseAudio.dir,source=base ? *base : AudioData::Sound{}]() mutable {
    if(!supplied) {
      const auto overridePath=findSoundOverride(name,dirs);
      if(!overridePath.empty()) {
        if(!readSoundFileBytes(overridePath,data))
          throw std::runtime_error("unable to read sound override: "+name);
        }
      else {
        if(source.payload.empty()) return Tempest::Sound{};
        AudioData::Index index;
        index.dir=dir;
        AudioData::readPayload(index,source,name,data);
        }
      }
    Tempest::MemReader rd(data.data(),data.size());
    return Tempest::Sound(rd);
    };
  }

Tempest::Sound Resources::implLoadSoundBuffer(std::string_view name) {
  if(name.empty())
    return Tempest::Sound();

  // As in soundReader, snapshot the callback result and search roots before
  // doing file IO. The base index stays immutable for the resource lifetime.
  std::vector<uint8_t> buffer;
  std::unique_lock guard(sync);
  auto& external = GameServices::inst().externalSoundFn;
  if(external && external(name,buffer)) {
    guard.unlock();
    return decodeSound(name,buffer);
    }
  const auto dirs=contentDirs();
  guard.unlock();
  const auto source = locateSound(name,dirs);
  if(source.file.empty() && source.base!=nullptr) {
    // Only the pending batch is shared. Waiting for its read must never
    // hold the global resource lock or block a new preparation hint.
    std::unique_lock batch(audioBatchSync);
    try {
      if(pendingAudio.valid() && pendingAudioPayload==source.base->payload)
        preparedAudio=pendingAudio.get();
      }
    catch(const std::exception&) {
      // Read it again below, which reports the error.
      }
    if(auto bytes=preparedAudio.extract(source.base->payload); !bytes.empty()) {
      batch.unlock();
      if(census) {
        std::lock_guard<std::recursive_mutex> g(sync);
        census->audioLoaded(name,*source.base);
        }
      return decodeSound(name,bytes.mapped());
      }
    }
  return readSound(name,source,buffer);
  }

Resources::SoundSource Resources::locateSound(std::string_view name, const std::vector<std::filesystem::path>& dirs) const {
  SoundSource source;
  source.file = findSoundOverride(name,dirs);
  if(source.file.empty())
    source.base = baseAudio.find(name);
  return source;
  }

Tempest::Sound Resources::readSound(std::string_view name, const SoundSource& source, std::vector<uint8_t>& buffer) {
  if(!source.file.empty()) {
    if(!readSoundFileBytes(source.file, buffer)) {
      Tempest::Log::e("unable to read sound \"", FileUtil::pathToUtf8(source.file), "\"");
      return Tempest::Sound();
      }
    if(census) {
      std::lock_guard<std::recursive_mutex> g(sync);
      census->replaced(name, FileUtil::pathToUtf8(source.file.generic_string()));
      }
    } else {
    if(source.base==nullptr)
      return Tempest::Sound();
    try {
      AudioData::readPayload(baseAudio,*source.base,name,buffer);
      }
    catch(const std::exception& error) {
      Tempest::Log::e("base: ",error.what());
      if(census) {
        std::lock_guard<std::recursive_mutex> g(sync);
        census->missing(name,error.what());
        }
      return Tempest::Sound();
      }
    if(census) {
      std::lock_guard<std::recursive_mutex> g(sync);
      census->audioLoaded(name,*source.base);
      }
    }
  return decodeSound(name,buffer);
  }

Tempest::Sound Resources::decodeSound(std::string_view name, const std::vector<uint8_t>& bytes) {
  try {
    Tempest::MemReader rd(bytes.data(),bytes.size());
    return Tempest::Sound(rd);
    }
  catch(...) {
    auto cname = std::string (name);
    Tempest::Log::e("unable to load sound \"",cname,"\"");
    return Tempest::Sound();
    }
  }

// The voice of the bridge is asked for as its line begins and never kept: until then the line can be hushed, and
// another one can come under the same name
static bool externalSpeech(std::string_view name, std::vector<uint8_t>& bytes) {
  auto& external = GameServices::inst().externalSoundFn;
  return external && external(name,bytes);
  }

bool Resources::requestSpeech(std::string_view name) {
  std::vector<uint8_t> bytes;
  if(name.empty() || externalSpeech(name,bytes))
    return true;
  return inst->speech.request(name,[&]() -> SpeechLoader::Job {
    // The file is looked for here: the content folders belong to the main thread
    std::lock_guard<std::recursive_mutex> g(inst->sync);
    auto source = inst->locateSound(name,contentDirs());
    if(source.file.empty() && source.base==nullptr)
      return nullptr;
    return [r=inst,cue=std::string(name),source=std::move(source)] {
      std::vector<uint8_t> buffer;
      return r->readSound(cue,source,buffer);
      };
    });
  }

std::shared_ptr<const SpeechLoader::Line> Resources::loadSpeech(std::string_view name, bool lips) {
  std::vector<uint8_t> bytes;
  const bool external = externalSpeech(name,bytes);
  if(auto line = external ? nullptr : inst->speech.find(name))
    return line;
  auto sound = external ? decodeSound(name,bytes) : loadSoundBuffer(name);
  auto track = lips && !sound.isEmpty() ? LipSync::Track::fromSound(sound,name) : nullptr;
  return std::make_shared<const SpeechLoader::Line>(std::move(sound),std::move(track));
  }
