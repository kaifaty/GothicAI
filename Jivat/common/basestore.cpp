#include "basestore.h"
#include "audiodata.h"
#include "definitionjson.h"
#include "stocklanguage.h"
#include "utils/utf8path.h"
#include "runtimebindingroots.h"
#include "videodata.h"
#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <thread>
#ifndef _WIN32
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#else
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace fs = std::filesystem;

class BaseStore::Lock {
  public:
    enum Mode { Exclusive, Shared, TryExclusive };
    explicit Lock(const fs::path& path, Mode mode=Exclusive, const std::atomic_bool* cancelled=nullptr) {
#ifndef _WIN32
      if(cancelled && cancelled->load()) throw std::runtime_error("video preparation cancelled");
      fd=::open(path.c_str(),O_CREAT|O_RDWR|O_CLOEXEC,0600);
      if(fd<0) throw std::system_error(errno,std::generic_category(),"open base lock");
      const int operation=(mode==Shared ? LOCK_SH : LOCK_EX) | ((mode==TryExclusive || cancelled!=nullptr) ? LOCK_NB : 0);
      while(::flock(fd,operation)!=0) {
        const int error=errno;
        if(cancelled && !cancelled->load() && mode!=TryExclusive && (error==EWOULDBLOCK || error==EAGAIN)) {
          std::this_thread::sleep_for(std::chrono::milliseconds(20));
          continue;
          }
        if(error==EINTR && (!cancelled || !cancelled->load())) continue;
        ::close(fd);
        fd=-1;
        if(cancelled && cancelled->load()) throw std::runtime_error("video preparation cancelled");
        if(mode==TryExclusive && (error==EWOULDBLOCK || error==EAGAIN || error==EACCES)) return;
        throw std::system_error(error,std::generic_category(),"lock base");
        }
#else
      // LockFileEx is flock's counterpart: held per handle, shared or exclusive, released with the handle
      // or the process. The lock files are never read or written, so its mandatory ranges block nothing.
      if(cancelled && cancelled->load()) throw std::runtime_error("video preparation cancelled");
      file=::CreateFileW(path.c_str(),GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                         nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
      if(file==INVALID_HANDLE_VALUE)
        throw std::system_error(int(::GetLastError()),std::system_category(),"open base lock");
      DWORD flags=mode==Shared ? 0 : LOCKFILE_EXCLUSIVE_LOCK;
      if(mode==TryExclusive || cancelled!=nullptr)
        flags|=LOCKFILE_FAIL_IMMEDIATELY;
      for(;;) {
        OVERLAPPED whole={};
        if(::LockFileEx(file,flags,0,MAXDWORD,MAXDWORD,&whole)) break;
        const DWORD error=::GetLastError();
        if(cancelled && !cancelled->load() && mode!=TryExclusive && error==ERROR_LOCK_VIOLATION) {
          std::this_thread::sleep_for(std::chrono::milliseconds(20));
          continue;
          }
        ::CloseHandle(file);
        file=INVALID_HANDLE_VALUE;
        if(cancelled && cancelled->load()) throw std::runtime_error("video preparation cancelled");
        if(mode==TryExclusive && error==ERROR_LOCK_VIOLATION) return;
        throw std::system_error(int(error),std::system_category(),"lock base");
        }
#endif
      }
    ~Lock() {
#ifndef _WIN32
      ::close(fd);
#else
      if(file!=INVALID_HANDLE_VALUE) {
        OVERLAPPED whole={};
        ::UnlockFileEx(file,0,MAXDWORD,MAXDWORD,&whole);
        ::CloseHandle(file);
        }
#endif
      }
    Lock(const Lock&)=delete;
    Lock& operator=(const Lock&)=delete;
#ifndef _WIN32
    bool acquired() const { return fd>=0; }
  private:
    int fd=-1;
#else
    bool acquired() const { return file!=INVALID_HANDLE_VALUE; }
  private:
    HANDLE file=INVALID_HANDLE_VALUE;
#endif
  };

std::shared_ptr<BaseStore::Lock> BaseStore::exclusiveLock(const fs::path& path) {
  return std::make_shared<Lock>(path);
  }

std::shared_ptr<BaseStore::Lock> BaseStore::tryExclusiveLock(const fs::path& path) {
  auto lock=std::make_shared<Lock>(path,Lock::TryExclusive);
  return lock->acquired() ? lock : nullptr;
  }

namespace {
using BaseStore::Lock;

std::atomic_bool publicationEnabled{true};
std::string_view nativeProjectionSalt() {
  static const auto salt="native-script-base-v"+std::to_string(BaseStore::nativeProjectionVersion)+"\n"+
                         std::string(RuntimeBindingRootsSha256);
  return salt;
  }

bool fingerprintName(std::string_view name) {
  return name.size()==64 && name.find_first_not_of("0123456789abcdef")==std::string_view::npos;
  }

fs::path storeRoot() {
#ifdef _WIN32
  if(const auto* env=_wgetenv(L"JIVAT_BASE_STORE")) return env;
#else
  if(const auto* env=std::getenv("JIVAT_BASE_STORE")) return env;
#endif
#ifdef __APPLE__
  const fs::path shared="/Volumes/shared/gothic-ai";
#else
  const fs::path shared="/mnt/shared/gothic-ai";
#endif
  std::error_code error;
  return fs::is_directory(shared,error) ? shared : fs::path();
  }

bool hasInstallation(const fs::path& gothic) {
  if(!fs::is_directory(gothic)) return false;
  const auto archives=BaseImport::runtimeArchives(gothic);
  return std::any_of(archives.begin(),archives.end(),[](const auto& archive) {
    return !archive.mod && archive.name.size()>=4 && archive.name.ends_with(".VDF");
    });
  }

// The Python readers (base.py) name and compare pointer paths as str(Path.resolve()) in UTF-8. On Windows
// that is the native format, and a narrow path string would be in the ANSI code page instead.
std::string pointerPath(const fs::path& path) {
  return FileUtil::pathToUtf8(fs::weakly_canonical(path));
  }

// Only pointer I/O holds this lock; imports keep their independent cache locks.
class Current {
  public:
    Current(const fs::path& cache, const fs::path& gothic, const std::atomic_bool* cancelled=nullptr)
      :gothic(pointerPath(gothic)),cancelled(cancelled) {
      file=cache/"current"/(BaseImport::sha256(this->gothic)+".json");
      fs::create_directories(file.parent_path());
      Lock lock(file.parent_path()/".lock",Lock::Exclusive,cancelled);
      read();
      }

    template<class Identity>
    bool part(const char* name, fs::path& path, Identity& identity, const std::string* snapshot) const {
      if(!json.HasMember(name) || !json[name].IsObject()) return false;
      const auto& part=json[name];
      for(const char* key:{"path","fingerprint","identity","snapshot"})
        if(!part.HasMember(key) || !part[key].IsString()) return false;
      if(snapshot && *snapshot!=part["snapshot"].GetString()) return false;
      identity={part["fingerprint"].GetString(),part["identity"].GetString()};
      if(!fingerprintName(identity.fingerprint)) return false;
      path=FileUtil::pathFromUtf8({part["path"].GetString(),part["path"].GetStringLength()});
      return path.is_absolute();
      }

    template<class Identity>
    void save(const char* name, const fs::path& path, const Identity& identity, const std::string& snapshot) {
      Lock lock(file.parent_path()/".lock",Lock::Exclusive,cancelled);
      // The other part may have finished its selection since this object was read.
      read();
      std::string savedSnapshot=snapshot;
      if(snapshot.empty() && json.HasMember(name) && json[name].IsObject()) {
        const auto& previous=json[name];
        if(previous.HasMember("fingerprint") && previous["fingerprint"].IsString() &&
           previous["fingerprint"].GetString()==identity.fingerprint &&
           previous.HasMember("snapshot") && previous["snapshot"].IsString())
          savedSnapshot=previous["snapshot"].GetString();
        }
      rapidjson::Value part(rapidjson::kObjectType);
      auto& allocator=json.GetAllocator();
      part.AddMember("path",string(pointerPath(path)),allocator);
      part.AddMember("fingerprint",string(identity.fingerprint),allocator);
      part.AddMember("identity",string(identity.json),allocator);
      part.AddMember("snapshot",string(savedSnapshot),allocator);
      json.RemoveMember(name);
      json.AddMember(string(name),part,allocator);
      rapidjson::StringBuffer bytes;
      rapidjson::Writer<rapidjson::StringBuffer> writer(bytes);
      json.Accept(writer);
      auto temporary=file;
      temporary += ".tmp-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
      try {
        std::ofstream output(temporary,std::ios::binary|std::ios::trunc);
        output.write(bytes.GetString(),std::streamsize(bytes.GetSize()));
        output.close();
        if(!output) throw std::runtime_error("cannot write current base pointer: "+FileUtil::pathToUtf8(temporary));
        fs::rename(temporary,file);
        }
      catch(...) { std::error_code error; fs::remove(temporary,error); throw; }
      }
  private:
    void read() {
      std::ifstream input(file,std::ios::binary);
      const std::string bytes{std::istreambuf_iterator<char>(input),{}};
      json.Parse(bytes.c_str());
      if(json.HasParseError() || !json.IsObject() || !json.HasMember("version") || json["version"]!=1 ||
         !json.HasMember("gothic") || !json["gothic"].IsString() || json["gothic"].GetString()!=gothic) {
        json.SetObject();
        json.AddMember("version",1,json.GetAllocator());
        json.AddMember("gothic",string(gothic),json.GetAllocator());
        }
      }
    rapidjson::Value string(const std::string& text) {
      return rapidjson::Value(text.data(),rapidjson::SizeType(text.size()),json.GetAllocator());
      }
    std::string gothic;
    fs::path file;
    rapidjson::Document json;
    const std::atomic_bool* cancelled;
  };

std::runtime_error missingBase(const fs::path& gothic, const std::string& reason={}) {
  return std::runtime_error("no ready base for "+FileUtil::pathToUtf8(gothic)+
    "; start through the launcher or run content-convert resolve <game directory>"+(reason.empty() ? "" : ": "+reason));
  }

std::string projectionFingerprint(std::string_view salt, std::string_view fingerprint, std::string_view manifest) {
  return BaseImport::sha256(std::string(salt)+"\n"+std::string(fingerprint)+"\n"+std::string(manifest));
  }

std::string_view projectionSource(const BaseImport::Identity& identity, const rapidjson::Value& binding,
                                  int version, std::string_view salt) {
  if(!binding.IsObject() || !binding.HasMember("version") || binding["version"]!=version)
    throw std::runtime_error("invalid projected base identity version");
  const auto sha = [&](const char* key) -> std::string_view {
    const auto field = binding.FindMember(key);
    if(field==binding.MemberEnd() || !field->value.IsString())
      return {};
    return {field->value.GetString(),field->value.GetStringLength()};
    };
  const auto fingerprint = sha("source_fingerprint");
  const auto manifest = sha("source_manifest_sha256");
  if(!fingerprintName(fingerprint) || !fingerprintName(manifest) ||
     identity.fingerprint!=projectionFingerprint(salt,fingerprint,manifest))
    throw std::runtime_error("invalid projected base fingerprint");
  return fingerprint;
  }

std::string_view nativeProjectionSource(const BaseImport::Identity& identity, const rapidjson::Value& binding) {
  const auto source=projectionSource(identity,binding,BaseStore::nativeProjectionVersion,nativeProjectionSalt());
  const auto recipe=binding.FindMember("runtime_recipe");
  if(recipe==binding.MemberEnd() || !recipe->value.IsString() ||
     std::string_view(recipe->value.GetString(),recipe->value.GetStringLength())!=RuntimeBindingRootsSha256)
    throw std::runtime_error("native projection runtime bindings recipe differs");
  return source;
  }

constexpr int catalogProjectionVersion=3;

std::string nativeCatalogSalt(int catalogVersion) {
  return "native-script-base-v"+std::to_string(catalogProjectionVersion)+"\ncatalog-v"+std::to_string(catalogVersion);
  }

std::string_view nativeCatalogSource(const BaseImport::Identity& identity, const rapidjson::Value& binding,
                                     int catalogVersion=0,int oldestVersion=0) {
  if(!binding.IsObject() || !binding.HasMember("catalog_version") || !binding["catalog_version"].IsInt() ||
     binding["catalog_version"].GetInt()<=0 ||
     (catalogVersion>0 && (binding["catalog_version"].GetInt()>catalogVersion ||
                          binding["catalog_version"].GetInt()<(oldestVersion>0 ? oldestVersion : catalogVersion))))
    throw std::runtime_error("invalid projected base catalog version");
  return projectionSource(identity,binding,catalogProjectionVersion,nativeCatalogSalt(binding["catalog_version"].GetInt()));
  }

int requireRunnableBase(const BaseImport::Identity& identity, BaseStore::Profile profile) {
  rapidjson::Document doc;
  doc.Parse(identity.json.c_str());
  if(doc.IsObject() && doc.HasMember("no_programs_fixture"))
    throw std::runtime_error("this no-programs fixture is for metadata tests; the current game requires program records");
  if(!doc.IsObject() || !doc.HasMember("native_script_base")) {
    if(profile.projectedOnly)
      throw std::runtime_error("expected a production native base without executable programs");
    return false;
    }
  if(profile.catalogVersion>0) {
    nativeCatalogSource(identity,doc["native_script_base"],profile.catalogVersion,profile.oldestCatalogVersion);
    return doc["native_script_base"]["catalog_version"].GetInt();
    }
  if(profile.stockProgram.empty())
    throw std::runtime_error("this prepared base has no executable program records required by this offline operation");
  nativeProjectionSource(identity,doc["native_script_base"]);
  return true;
  }

BaseImport::Identity readRunnableBase(const fs::path& dir, BaseStore::Profile profile) {
  auto identity=BaseImport::readIdentity(dir);
  requireRunnableBase(identity,profile);
  return identity;
  }

rapidjson::Document sourceIdentity(const BaseImport::Identity& identity) {
  rapidjson::Document doc;
  doc.Parse(identity.json.data(),identity.json.size());
  if(doc.IsObject() && doc.HasMember("native_script_base")) {
    const auto& binding=doc["native_script_base"];
    const auto fingerprint = binding.IsObject() && binding.HasMember("version") && binding["version"]==catalogProjectionVersion ?
                             nativeCatalogSource(identity,binding) : nativeProjectionSource(identity,binding);
    doc["fingerprint"].SetString(fingerprint.data(),rapidjson::SizeType(fingerprint.size()),doc.GetAllocator());
    doc.RemoveMember("native_script_base");
    }
  return doc;
  }

void requireNoProgramPayloads(const fs::path& base) {
  if(!fs::is_regular_file(base/"programs/programs.json"))
    throw std::runtime_error("projected base has no program index: "+FileUtil::pathToUtf8(base));
  for(const auto& entry : fs::directory_iterator(base/"programs"))
    if(entry.path().filename()!="programs.json" || !entry.is_regular_file() || entry.is_symlink())
      throw std::runtime_error("projected base contains a program payload: "+FileUtil::pathToUtf8(entry.path()));
  }

void requireNativeCatalogFiles(const fs::path& base, int catalogVersion) {
  // BaseImport::matches has already validated the manifest and verified the JSON bytes.
  std::ifstream input(base/"base-files.json",std::ios::binary);
  const std::string bytes{std::istreambuf_iterator<char>(input),{}};
  rapidjson::Document manifest;
  manifest.Parse(bytes.data(),bytes.size());
  if(manifest.HasParseError() || !manifest.IsObject() || !manifest.HasMember("files") || !manifest["files"].IsArray())
    throw std::runtime_error("invalid native base file manifest");
  for(const char* name:{"definitions/native-catalog.json","storygraph/story.json","outputunits/outputunits.json"}) {
    if(!std::ranges::any_of(manifest["files"].GetArray(),[&](const auto& entry) {
      return entry.IsObject() && entry.HasMember("path") && entry["path"]==name;
      }))
      throw std::runtime_error(std::string("native base manifest omits ")+name);
    }

  std::ifstream catalogInput(base/"definitions/native-catalog.json",std::ios::binary);
  const std::string catalogBytes{std::istreambuf_iterator<char>(catalogInput),{}};
  rapidjson::Document catalog;
  catalog.Parse(catalogBytes.data(),catalogBytes.size());
  if(catalog.HasParseError() || !catalog.IsObject() || !catalog.HasMember("format") ||
     catalog["format"]!="gothic-native-base-catalog" || !catalog.HasMember("version") ||
     catalog["version"]!=catalogVersion)
    throw std::runtime_error("native base catalog version differs from the projection");
  if(catalogVersion>=10) {
    const auto* profile=NativeBaseCatalog::gameProfile(DefinitionJson::string(DefinitionJson::at(catalog,"game_sha256")));
    if(!profile || profile->name!=DefinitionJson::string(DefinitionJson::at(catalog,"profile")))
      throw std::runtime_error("native base catalog language differs from the game program");
    if(profile==&NativeBaseCatalog::polish)
      BaseStore::verifyPolishMedia(base);
    }

  for(const auto& entry:fs::recursive_directory_iterator(base)) {
    const auto path=entry.path().lexically_relative(base);
    if(BaseStore::isLegacyScriptFile(path))
      throw std::runtime_error("native base contains a legacy script artifact: "+path.generic_string());
    if(entry.is_symlink())
      throw std::runtime_error("native base contains a symbolic link: "+path.generic_string());
    }
  }

bool matchesBase(const fs::path& base, const BaseImport::Identity& identity, BaseStore::Profile profile, std::string& reason) {
  if(!BaseImport::matches(base,identity,false,&reason))
    return false;
  if(profile.stockProgram.empty() && profile.catalogVersion==0)
    return true;
  try {
    if(profile.catalogVersion>0) {
      requireNativeCatalogFiles(base,requireRunnableBase(identity,profile));
      return true;
      }
    if(requireRunnableBase(identity,profile)) {
      requireNoProgramPayloads(base);
      for(const auto& entry : fs::recursive_directory_iterator(base/"definitions"))
        if(BaseStore::isFullSymbolFile(entry.path().lexically_relative(base)))
          throw std::runtime_error("native base contains a full symbol table: "+FileUtil::pathToUtf8(entry.path()));
      }
    if(profile.validateProgramMetadata==nullptr)
      throw std::runtime_error("native base profile requires a runtime bindings validator");
    profile.validateProgramMetadata(base,profile.stockProgram);
    return true;
    }
  catch(const std::exception& error) {
    reason=error.what();
    return false;
    }
  }

BaseStore::Selection metadataAuditBase(const fs::path& explicitBase, const BaseImport::Progress& log, BaseStore::Profile profile) {
  if(explicitBase.empty())
    throw std::runtime_error("metadata audit requires an explicit no-programs fixture in JIVAT_BASE");
  const auto base = fs::canonical(explicitBase);
  const auto identity = BaseImport::readIdentity(base);
  rapidjson::Document doc;
  doc.Parse(identity.json.data(),identity.json.size());
  if(!doc.IsObject() || !doc.HasMember("no_programs_fixture") || doc.HasMember("native_script_base"))
    throw std::runtime_error("metadata audit requires a no-programs fixture: "+pointerPath(base));
  projectionSource(identity,doc["no_programs_fixture"],2,"no-programs-fixture-v2");
  std::string reason;
  if(!BaseImport::matches(base,identity,false,&reason))
    throw std::runtime_error("no-programs fixture failed verification: "+reason);
  requireNoProgramPayloads(base);
  if(profile.validateProgramMetadata!=nullptr)
    profile.validateProgramMetadata(base,profile.stockProgram);
  log("base: metadata audit fixture "+pointerPath(base));
  return {base,{},{}};
  }

VideoData::Identity readVideoIdentity(const fs::path& directory) {
  std::ifstream input(directory/"videos.json",std::ios::binary);
  const std::string bytes{std::istreambuf_iterator<char>(input),{}};
  rapidjson::Document json;
  json.Parse(bytes.c_str());
  if(json.HasParseError() || !json.IsObject() || !json.HasMember("fingerprint") ||
     !json["fingerprint"].IsString() || !json.HasMember("identity") || !json["identity"].IsString())
    throw std::runtime_error("invalid video base identity: "+FileUtil::pathToUtf8(directory/"videos.json"));
  return {json["fingerprint"].GetString(),json["identity"].GetString()};
  }

bool videoMatches(const fs::path& directory, const VideoData::Identity& identity,
                  const std::atomic_bool* cancelled, std::string& reason) {
  rapidjson::Document source;
  source.Parse(identity.json.c_str());
  if(source.HasParseError() || !source.IsObject() || !source.HasMember("format_sha256") ||
     !source["format_sha256"].IsString() || source["format_sha256"].GetString()!=VideoData::formatSha256()) {
    reason="video importer format differs";
    return false;
    }
  try {
    // readIndex preserves the existing index checksum/structure error for rejection diagnostics.
    VideoData::readIndex(directory);
    if(VideoData::matches(directory,identity,false,cancelled)) return true;
    reason="video identity or payload presence/size differs: "+FileUtil::pathToUtf8(directory);
    }
  catch(const std::exception& error) { reason=error.what(); }
  return false;
  }

void checkVideoCancelled(const std::atomic_bool* cancelled) {
  if(cancelled && cancelled->load()) throw std::runtime_error("video preparation cancelled");
  }

void removeVideoDirectory(const fs::path& path, const std::atomic_bool* cancelled) {
  checkVideoCancelled(cancelled);
  if(!fs::exists(path)) return;
  for(const auto& entry:fs::directory_iterator(path)) {
    checkVideoCancelled(cancelled);
    if(entry.is_directory() && !entry.is_symlink()) removeVideoDirectory(entry.path(),cancelled);
    else fs::remove(entry.path());
    }
  checkVideoCancelled(cancelled);
  fs::remove(path);
  }

// Called only while holding the cache lock or this store fingerprint's lock.
void removeInterrupted(const fs::path& root, const std::string& fingerprint={}, const std::atomic_bool* cancelled=nullptr) {
  for(const auto& entry:fs::directory_iterator(root)) {
    checkVideoCancelled(cancelled);
    const auto name=FileUtil::pathToUtf8(entry.path().filename());
    if(name.size()>69 && fingerprintName(std::string_view(name).substr(0,64)) &&
       name.compare(64,5,".tmp-")==0 && name.find_first_not_of("0123456789",69)==std::string::npos &&
       (fingerprint.empty() || name.compare(0,64,fingerprint)==0) && entry.is_directory()) {
      if(cancelled) removeVideoDirectory(entry.path(),cancelled);
      else fs::remove_all(entry.path());
      }
    }
  }

struct Temporary {
  fs::path path;
  const std::atomic_bool* cancelled=nullptr;
  explicit Temporary(const fs::path& destination, const std::atomic_bool* cancelled=nullptr):cancelled(cancelled) {
    path=destination;
    path += ".tmp-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    if(!fs::create_directory(path)) throw std::runtime_error("base temporary directory already exists");
    }
  ~Temporary() {
    if(cancelled) {
      // Cancellation leaves the partial directory for the next startup.
      try { removeVideoDirectory(path,cancelled); } catch(...) {}
      return;
      }
    std::error_code error;
    fs::remove_all(path,error);
    }
  };

bool publicationMatches(const fs::path& directory,const BaseImport::Identity& identity) {
  return BaseImport::matches(directory,identity,true);
  }

template<class Identity>
void publish(const fs::path& temporary, const fs::path& destination, const Identity& identity) {
  if(!publicationMatches(temporary,identity)) throw std::runtime_error("base metadata or payload does not match installation");
  // The caller holds the destination lock. Valid published directories are immutable.
  if(fs::exists(destination)) fs::remove_all(destination);
  fs::rename(temporary,destination);
  }

template<class Identity>
void copy(const fs::path& source, const fs::path& destination, const Identity& identity) {
  Temporary temporary(destination);
  fs::copy(source,temporary.path,fs::copy_options::recursive);
  publish(temporary.path,destination,identity);
  }

void publishVideo(const fs::path& temporary, const fs::path& destination,
                  const VideoData::Identity& identity, const std::atomic_bool* cancelled) {
  checkVideoCancelled(cancelled);
  if(!VideoData::matches(temporary,identity,true,cancelled)) {
    checkVideoCancelled(cancelled);
    throw std::runtime_error("video metadata or payload does not match installation");
    }
  checkVideoCancelled(cancelled);
  removeVideoDirectory(destination,cancelled);
  fs::rename(temporary,destination);
  }

void copyVideo(const fs::path& source, const fs::path& destination,
               const VideoData::Identity& identity, const std::atomic_bool* cancelled) {
  Temporary temporary(destination,cancelled);
  std::vector<char> buffer(1<<16);
  for(const auto& entry:fs::recursive_directory_iterator(source)) {
    checkVideoCancelled(cancelled);
    const auto target=temporary.path/fs::relative(entry.path(),source);
    if(entry.is_directory()) { fs::create_directory(target); continue; }
    std::ifstream input(entry.path(),std::ios::binary);
    std::ofstream output(target,std::ios::binary);
    if(!input || !output) throw std::runtime_error("cannot copy video part");
    for(;;) {
      checkVideoCancelled(cancelled);
      input.read(buffer.data(),std::streamsize(buffer.size()));
      const auto count=input.gcount();
      checkVideoCancelled(cancelled);
      output.write(buffer.data(),count);
      if(!output || (!input && !input.eof())) throw std::runtime_error("cannot copy video part");
      if(input.eof()) break;
      }
    }
  publishVideo(temporary.path,destination,identity,cancelled);
  }

void prune(const fs::path& cache, const fs::path& current, const std::atomic_bool* cancelled=nullptr) {
  checkVideoCancelled(cancelled);
  fs::last_write_time(current,fs::file_time_type::clock::now());
  std::vector<fs::directory_entry> older;
  for(const auto& entry:fs::directory_iterator(cache)) {
    checkVideoCancelled(cancelled);
    const auto name=FileUtil::pathToUtf8(entry.path().filename());
    if(entry.path()==current || !entry.is_directory() || !fingerprintName(name)) continue;
    older.push_back(entry);
    }
  std::sort(older.begin(),older.end(),[](const auto& a,const auto& b) { return a.last_write_time()>b.last_write_time(); });
  for(size_t i=2;i<older.size();++i) {
    Lock unused(cache/(older[i].path().filename().string()+".use"),Lock::TryExclusive);
    if(unused.acquired()) {
      if(cancelled) removeVideoDirectory(older[i].path(),cancelled);
      else {
        fs::remove_all(older[i].path());
        // Video caches and external stores have independent lifetimes.
        if(cache==BaseStore::cacheRoot()) {
          std::error_code ignored;
          const auto fingerprint=older[i].path().filename().string();
          fs::remove(BaseStore::packedMeshPath(fingerprint),ignored);
          fs::remove(BaseStore::animationPath(fingerprint),ignored);
          fs::remove(BaseStore::skinPath(fingerprint),ignored);
          fs::remove_all(cache/"worlds"/fingerprint,ignored);
          }
        }
      }
    }
  }
}

fs::path BaseStore::packedMeshPath(std::string_view fingerprint) {
  if(!fingerprintName(fingerprint)) throw std::runtime_error("invalid PackedMesh base fingerprint");
  return cacheRoot()/"packed"/(std::string(fingerprint)+".gpa");
  }

namespace {
void prepareArchive(const fs::path& root, const fs::path& archive, std::string_view fingerprint,
                    const BaseStore::Import& verify, const BaseStore::Import& cook) {
  fs::create_directories(archive.parent_path());
  BaseStore::Lock lock(root/".lock");
  removeInterrupted(root);
  if(fs::is_regular_file(archive)) {
    try {
      verify(archive);
      return;
      }
    catch(const std::exception&) {
      // Keep the old file until the replacement passes the full round trip.
      }
    }
  Temporary staging(root/std::string(fingerprint));
  auto file=staging.path/"next";
  file.replace_extension(archive.extension());
  cook(file);
  verify(file);
  fs::rename(file,archive);
  }

fs::path worldDerivatives(std::string_view fingerprint) {
  if(!fingerprintName(fingerprint)) throw std::runtime_error("invalid world base fingerprint");
  return BaseStore::cacheRoot()/"worlds"/std::string(fingerprint);
  }

void checkWorldName(const fs::path& name) {
  if(name.empty() || name!=name.filename() || name=="." || name=="..")
    throw std::runtime_error("invalid world directory");
  }
}

void BaseStore::preparePackedMeshes(std::string_view fingerprint, const Import& verify, const Import& cook) {
  const auto archive=packedMeshPath(fingerprint);
  prepareArchive(archive.parent_path(),archive,fingerprint,verify,cook);
  }

fs::path BaseStore::animationPath(std::string_view fingerprint) {
  if(!fingerprintName(fingerprint)) throw std::runtime_error("invalid animation base fingerprint");
  return cacheRoot()/"animations"/(std::string(fingerprint)+".jca");
  }

void BaseStore::prepareAnimations(std::string_view fingerprint, const Import& verify, const Import& cook) {
  const auto archive=animationPath(fingerprint);
  prepareArchive(archive.parent_path(),archive,fingerprint,verify,cook);
  }

fs::path BaseStore::skinPath(std::string_view fingerprint) {
  if(!fingerprintName(fingerprint)) throw std::runtime_error("invalid skin base fingerprint");
  return cacheRoot()/"skins"/(std::string(fingerprint)+".jsa2");
  }

void BaseStore::prepareSkins(std::string_view fingerprint, const Import& verify, const Import& cook) {
  const auto archive=skinPath(fingerprint);
  prepareArchive(archive.parent_path(),archive,fingerprint,verify,cook);
  }

fs::path BaseStore::componentArchivePath(std::string_view fingerprint, const fs::path& name) {
  checkWorldName(name);
  auto file=worldDerivatives(fingerprint)/"went-v1"/name;
  file+=".wca";
  return file;
  }

void BaseStore::prepareComponentArchive(std::string_view fingerprint, const fs::path& name, const Import& verify, const Import& cook) {
  const auto archive=componentArchivePath(fingerprint,name);
  prepareArchive(cacheRoot()/"worlds",archive,fingerprint,verify,cook);
  }

fs::path BaseStore::worldCachePath(std::string_view fingerprint) {
  return worldDerivatives(fingerprint)/"d4-v1";
  }

void BaseStore::prepareWorld(std::string_view fingerprint, const fs::path& name, const Import& verify, const Import& cook) {
  checkWorldName(name);
  const auto worlds=worldCachePath(fingerprint);
  const auto root=worlds.parent_path().parent_path();
  const auto destination=worlds/name;
  fs::create_directories(worlds);
  Lock lock(root/".lock");
  removeInterrupted(root);
  if(fs::is_directory(destination)) {
    try {
      verify(destination);
      return;
      }
    catch(const std::exception&) {
      // Rebuild incomplete or incompatible worlds without touching the source base.
      }
    }
  Temporary staging(root/std::string(fingerprint));
  const auto next=staging.path/"next";
  fs::create_directory(next);
  cook(next);
  verify(next);
  const auto previous=staging.path/"previous";
  if(fs::exists(destination))
    fs::rename(destination,previous);
  try {
    fs::rename(next,destination);
    }
  catch(...) {
    if(fs::exists(previous)) fs::rename(previous,destination);
    throw;
    }
  }

void BaseStore::setPublication(bool enabled) { publicationEnabled=enabled; }

bool BaseStore::metadataAuditEnabled() noexcept {
  const auto* mode = std::getenv("JIVAT_NATIVE_SCRIPT_AUDIT");
  return mode!=nullptr && std::string_view(mode)=="metadata";
  }

int BaseStore::projectionVersion(const fs::path& base) {
  const auto identity=BaseImport::readIdentity(base);
  rapidjson::Document doc;
  doc.Parse(identity.json.data(),identity.json.size());
  if(!doc.HasMember("native_script_base"))
    return 0;
  const auto& binding=doc["native_script_base"];
  if(binding.IsObject() && binding.HasMember("version") && binding["version"]==catalogProjectionVersion) {
    nativeCatalogSource(identity,binding);
    return catalogProjectionVersion;
    }
  nativeProjectionSource(identity,binding);
  return nativeProjectionVersion;
  }

BaseStore::Selection BaseStore::openPreparedBase(const fs::path& base, BaseImport::Identity& identity) {
  Selection selected{fs::canonical(base),{},{}};
  identity=BaseImport::readIdentity(selected.path);
  const auto cache=cacheRoot();
  if(selected.path.parent_path()==cache)
    selected.lease=std::make_shared<Lock>(cache/(identity.fingerprint+".use"),Lock::Shared);

  rapidjson::Document doc;
  doc.Parse(identity.json.data(),identity.json.size());
  if(doc.HasMember("no_programs_fixture"))
    throw std::runtime_error("expected a prepared base, found a metadata test fixture");
  if(const auto marker=doc.FindMember("native_script_base"); marker!=doc.MemberEnd()) {
    const auto& binding=marker->value;
    if(!binding.IsObject() || !binding.HasMember("version") || !binding["version"].IsInt())
      throw std::runtime_error("invalid projected base identity version");
    const auto version=binding["version"].GetInt();
    if(version==2) {
      if(!binding.HasMember("runtime_recipe") || !binding["runtime_recipe"].IsString())
        throw std::runtime_error("invalid projected base runtime bindings recipe");
      const std::string_view recipe(binding["runtime_recipe"].GetString(),binding["runtime_recipe"].GetStringLength());
      if(!fingerprintName(recipe))
        throw std::runtime_error("invalid projected base runtime bindings recipe");
      projectionSource(identity,binding,version,"native-script-base-v2\n"+std::string(recipe));
      }
    else if(version==catalogProjectionVersion) {
      nativeCatalogSource(identity,binding);
      }
    else {
      throw std::runtime_error("invalid projected base identity version");
      }
    }
  std::string reason;
  if(!BaseImport::matches(selected.path,identity,false,&reason))
    throw std::runtime_error("invalid prepared base: "+reason);
  return selected;
  }

bool BaseStore::isFullSymbolFile(const fs::path& relative) {
  const auto part=relative.begin();
  if(part==relative.end() || *part!="definitions")
    return false;
  const auto name=relative.filename().generic_string();
  return name=="symbols.json" || name.starts_with("program-symbols.");
  }

bool BaseStore::isLegacyScriptFile(const fs::path& relative) {
  const auto lowercase=[](std::string name) {
    std::ranges::transform(name,name.begin(),[](unsigned char ch) { return ch>='A' && ch<='Z' ? char(ch+'a'-'A') : char(ch); });
    return name;
    };
  const auto first=relative.begin();
  if(first!=relative.end() && lowercase(first->generic_string())=="programs")
    return true;
  const auto name=lowercase(relative.filename().generic_string());
  return name=="game-bindings.json" || name=="symbols.json" || name.starts_with("program-symbols.") || name.ends_with(".dat");
  }

namespace {
BaseImport::Identity projectedIdentity(const BaseImport::Identity& source, std::string_view sourceManifest,
                                      int catalogVersion) {
  requireRunnableBase(source,{});
  if(!fingerprintName(sourceManifest))
    throw std::runtime_error("invalid combined base manifest checksum");
  BaseImport::Identity result;
  const bool catalog=catalogVersion>0;
  const std::string salt=catalog ? nativeCatalogSalt(catalogVersion) : std::string(nativeProjectionSalt());
  result.fingerprint=projectionFingerprint(salt,source.fingerprint,sourceManifest);

  rapidjson::Document doc;
  doc.Parse(source.json.data(),source.json.size());
  auto& alloc=doc.GetAllocator();
  rapidjson::Value binding(rapidjson::kObjectType);
  binding.AddMember("version",catalog ? catalogProjectionVersion : BaseStore::nativeProjectionVersion,alloc);
  if(!catalog) {
    const auto recipe=RuntimeBindingRootsSha256;
    binding.AddMember("runtime_recipe",rapidjson::Value(recipe.data(),rapidjson::SizeType(recipe.size()),alloc),alloc);
    }
  binding.AddMember("source_fingerprint",rapidjson::Value(source.fingerprint.c_str(),alloc),alloc);
  binding.AddMember("source_manifest_sha256",rapidjson::Value(sourceManifest.data(),rapidjson::SizeType(sourceManifest.size()),alloc),alloc);
  if(catalog)
    binding.AddMember("catalog_version",catalogVersion,alloc);
  doc.AddMember("native_script_base",binding,alloc);
  doc["fingerprint"].SetString(result.fingerprint.c_str(),alloc);
  rapidjson::StringBuffer json;
  rapidjson::Writer<rapidjson::StringBuffer> writer(json);
  doc.Accept(writer);
  result.json.assign(json.GetString(),json.GetSize());
  return result;
  }
}

BaseImport::Identity BaseStore::nativeProjectionIdentity(const fs::path& combined) {
  return nativeProjectionIdentity(BaseImport::readIdentity(combined),BaseImport::sha256File(combined/"base-files.json"));
  }

BaseImport::Identity BaseStore::nativeProjectionIdentity(const BaseImport::Identity& source, std::string_view sourceManifest) {
  return projectedIdentity(source,sourceManifest,0);
  }

BaseImport::Identity BaseStore::nativeCatalogIdentity(const fs::path& combined, int catalogVersion) {
  return nativeCatalogIdentity(BaseImport::readIdentity(combined),BaseImport::sha256File(combined/"base-files.json"),catalogVersion);
  }

BaseImport::Identity BaseStore::nativeCatalogIdentity(const BaseImport::Identity& source, std::string_view sourceManifest,
                                                     int catalogVersion) {
  if(catalogVersion<=0)
    throw std::runtime_error("invalid projected base catalog version");
  return projectedIdentity(source,sourceManifest,catalogVersion);
  }

fs::path BaseStore::cacheRoot() {
  fs::path cache;
#ifdef _WIN32
  // Wide environment variables preserve Unicode Windows paths.
  if(const auto* env=_wgetenv(L"JIVAT_BASE_CACHE")) cache=env;
  else if(const auto* local=_wgetenv(L"LOCALAPPDATA"); local && *local) cache=fs::path(local)/"gothic-ai"/"base";
#else
  if(const auto* env=std::getenv("JIVAT_BASE_CACHE")) cache=env;
  else if(const auto* home=std::getenv("HOME")) cache=fs::path(home)/".cache/gothic-ai/base";
#endif
  if(cache.empty()) throw std::runtime_error("base cache path is empty");
  return fs::weakly_canonical(fs::absolute(cache));
  }

fs::path BaseStore::previousBase(const fs::path& gothic) {
  const auto cache=cacheRoot();
  Current current(cache,gothic);
  // Changed source snapshots are precisely when a previous generation helps.
  // A native projection keeps the same entity directories as the combined base.
  for(const char* part:{"base","native_base"}) {
    fs::path path;
    BaseImport::Identity identity;
    std::error_code ec;
    if(current.part(part,path,identity,nullptr) && path==cache/identity.fingerprint &&
       fs::is_directory(fs::symlink_status(path,ec)))
      return path;
    }
  return {};
  }

BaseStore::Selection BaseStore::resolve(const fs::path& gothic, const BaseImport::Files& mounted, const BaseImport::Progress& log,
                                       const Import& import, Profile profile, const BaseImport::Identity* projected,
                                       const fs::path& explicitSelection) {
#ifdef _WIN32
  const auto* explicitName=_wgetenv(L"JIVAT_BASE");
#else
  const auto* explicitName=std::getenv("JIVAT_BASE");
#endif
  const auto explicitBase=!explicitSelection.empty() ? explicitSelection :
                          explicitName!=nullptr ? fs::path(explicitName) : fs::path();
  if(!profile.projectedOnly && metadataAuditEnabled())
    return metadataAuditBase(explicitBase,log,profile);
  if(projected && !requireRunnableBase(*projected,profile))
    throw std::runtime_error("native projection selection requires a production projected base identity");
  const auto start=std::chrono::steady_clock::now();
  const auto cache=cacheRoot();
  fs::create_directories(cache);
  const bool native=!profile.stockProgram.empty() || profile.catalogVersion>0;
  const auto* pointerPart=native ? "native_base" : "base";
  const auto explicitIdentity=!explicitBase.empty()
                             ? std::optional(readRunnableBase(explicitBase,profile)) : std::nullopt;
  if(projected && explicitIdentity && explicitIdentity->fingerprint!=projected->fingerprint)
    throw std::runtime_error("JIVAT_BASE selects a different base than the requested native projection");
  std::unique_ptr<Lock> cacheLock;
  if(explicitBase.empty()) {
    cacheLock=std::make_unique<Lock>(cache/".lock");
    removeInterrupted(cache);
    }
  const auto* fingerprint=std::getenv("JIVAT_BASE_FINGERPRINT");
  if(!projected && explicitBase.empty() && fingerprint && *fingerprint) {
    if(!fingerprintName(fingerprint)) throw std::runtime_error("invalid JIVAT_BASE_FINGERPRINT");
    const auto destination=cache/fingerprint;
    const auto store=storeRoot();
    const auto stored=store.empty() ? fs::path() : store/"base"/fingerprint;
    std::string rejection;
    for(const auto& source:{destination,stored}) {
      if(source.empty() || !fs::exists(source)) continue;
      try {
        const auto identity=readRunnableBase(source,profile);
        if(identity.fingerprint!=fingerprint) throw std::runtime_error("base fingerprint differs");
        if(!matchesBase(source,identity,profile,rejection)) throw std::runtime_error(rejection);
        if(source!=destination) {
          Lock replacement(cache/(identity.fingerprint+".use"),Lock::TryExclusive);
          if(!replacement.acquired()) throw std::runtime_error("cannot replace a base cache part in use");
          copy(source,destination,identity);
          }
        Current(cache,gothic).save(pointerPart,destination,identity,"");
        Selection selected{destination,std::make_shared<Lock>(cache/(identity.fingerprint+".use"),Lock::Shared),{}};
        try { prune(cache,destination); }
        catch(const std::exception& error) { log(std::string("base cache cleanup: ")+error.what()); }
        log(std::string("base: ")+(source==destination ? "cache " : "store ")+FileUtil::pathToUtf8(destination));
        return selected;
        }
      catch(const std::exception& error) { rejection=error.what(); }
      }
    throw std::runtime_error(std::string("no ready base for JIVAT_BASE_FINGERPRINT=")+fingerprint+
                             (rejection.empty() ? "; not found in cache or store" : ": "+rejection));
    }
  const bool directBase=!explicitBase.empty() && fs::weakly_canonical(explicitBase)==fs::weakly_canonical(gothic);
  std::unique_ptr<Current> current;
  if(!directBase) current=std::make_unique<Current>(cache,gothic);
  // Automatic preparation supplies the mounted archives even when it first probes a ready catalog.
  const bool checkSource=profile.catalogVersion==0 || projected || (explicitBase.empty() && !mounted.empty());
  const bool installed=!directBase && checkSource && hasInstallation(gothic);
  const auto* selectedSource=explicitIdentity ? &*explicitIdentity : nullptr;
  const auto snapshot=installed ? BaseImport::importSnapshot(gothic,mounted,selectedSource) : std::string();
  BaseImport::Identity identity;
  fs::path pointed;
  const auto* expectedSnapshot=installed ? &snapshot : nullptr;
  const auto readPointer=[&](const char* part) {
    if(!current || !current->part(part,pointed,identity,expectedSnapshot))
      return false;
    try {
      auto pointerProfile=profile;
      pointerProfile.projectedOnly=false;
      requireRunnableBase(identity,pointerProfile);
      return true;
      }
    catch(const std::exception& error) {
      log(std::string("base: rejected current pointer: ")+error.what());
      return false;
      }
    };
  bool reused=readPointer(pointerPart);
  if(!reused && native && (!profile.projectedOnly || projected))
    reused=readPointer("base");
  const auto identify=[&] {
    log("base: identifying installation");
    return BaseImport::identify(gothic,mounted,selectedSource);
    };
  const auto matchesInstalledSource=[&](const BaseImport::Identity& candidate) {
    const auto requested=sourceIdentity(candidate);
    if(reused && sourceIdentity(identity)==requested)
      return true;

    // The compatibility importer may have refreshed its pointer while the
    // native pointer still names a projection from the previous format.
    fs::path combinedPath;
    BaseImport::Identity combined;
    if(current && current->part("base",combinedPath,combined,expectedSnapshot) && sourceIdentity(combined)==requested)
      return true;
    return sourceIdentity(identify())==requested;
    };
  if(!explicitBase.empty()) {
    const auto displayBase=[&] {
#ifdef _WIN32
      return pointerPath(explicitBase);
#else
      return explicitBase.string();
#endif
      };
    if(!installed) {
      identity=*explicitIdentity;
      }
    else if(native) {
      if(!matchesInstalledSource(*explicitIdentity))
        throw std::runtime_error("JIVAT_BASE was prepared from a different installation: "+displayBase());
      identity=*explicitIdentity;
      }
    else {
      if(reused) {
        rapidjson::Document previous, selected;
        previous.Parse(identity.json.c_str());
        selected.Parse(explicitIdentity->json.c_str());
        reused=!previous.HasParseError() && previous.IsObject() && previous.HasMember("format_sha256") &&
               previous["format_sha256"]==selected["format_sha256"];
        }
      if(!reused) identity=identify();
      }
    Selection selected{explicitBase,{},{}};
    if(fs::weakly_canonical(explicitBase.parent_path())==cache)
      selected.lease=std::make_shared<Lock>(cache/(identity.fingerprint+".use"),Lock::Shared);
    std::string reason;
    if(!matchesBase(explicitBase,identity,profile,reason))
      throw std::runtime_error("JIVAT_BASE does not match this installation or importer: "+displayBase()+": "+reason);
    if(current) current->save(pointerPart,explicitBase,identity,snapshot);
    return selected;
    }
  if(projected) {
    if(installed && !matchesInstalledSource(*projected))
      throw std::runtime_error("native projection source differs from the installation");
    reused=reused && identity.fingerprint==projected->fingerprint;
    }
  std::string rejection;
  if(reused && !matchesBase(pointed,identity,profile,rejection)) reused=false;
  const auto store=storeRoot();
  if(!projected && profile.projectedOnly && !reused) {
    // Alternating converters share one current pointer. The combined base may
    // already be evicted, so compare a ready catalog directly with the install.
    // The game supplies no mounted archives and never scans or imports here.
    std::optional<rapidjson::Document> source;
    const auto findCatalog=[&](const fs::path& root) {
      std::error_code ec;
      for(fs::directory_iterator it(root,ec),end; !ec && it!=end; it.increment(ec)) {
        const auto& path=it->path();
        const auto name=FileUtil::pathToUtf8(path.filename());
        if(!fingerprintName(name) || it->is_symlink(ec) || !it->is_directory(ec)) continue;
        BaseImport::Identity candidate;
        try {
          candidate=readRunnableBase(path,profile);
          }
        catch(const std::exception&) { continue; }
        if(candidate.fingerprint!=name) continue;
        if(!source) source.emplace(sourceIdentity(identify()));
        if(sourceIdentity(candidate)!=*source || !matchesBase(path,candidate,profile,rejection)) continue;
        identity=std::move(candidate);
        pointed=path;
        return true;
        }
      return false;
      };
    if(!installed || profile.catalogVersion<=0 ||
       (!findCatalog(cache) && (store.empty() || !findCatalog(store/"base"))))
      throw std::runtime_error("no ready native base projection"+(rejection.empty() ? std::string{} : ": "+rejection));
    reused=pointed.parent_path()==cache;
    }
  else if(!reused) {
    if(!projected && !installed) throw missingBase(gothic,rejection);
    if(!import) {
      const auto ready=[](const fs::path& root) {
        std::error_code error;
        for(const auto& entry:fs::directory_iterator(root,error))
          if(fingerprintName(FileUtil::pathToUtf8(entry.path().filename())) && fs::is_regular_file(entry.path()/"base.json",error))
            return true;
        return false;
        };
      if(!ready(cache) && (store.empty() || !ready(store/"base"))) throw missingBase(gothic,rejection);
      }
    identity=projected ? *projected : identify();
    }
  const auto destination=reused ? pointed : cache/identity.fingerprint;
  std::unique_ptr<Lock> replacement;
  const auto finish=[&](const char* source, bool upload=true) {
    replacement.reset();
    Selection selected{destination,{},{}};
    current->save(pointerPart,destination,identity,snapshot);
    if(destination.parent_path()==cache) {
      selected.lease=std::make_shared<Lock>(cache/(identity.fingerprint+".use"),Lock::Shared);
      try { prune(cache,destination); }
      catch(const std::exception& e) { log(std::string("base cache cleanup: ")+e.what()); }
      }
    else upload=false;
    const auto ms=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-start).count();
    log(std::string("base: ")+source+" "+FileUtil::pathToUtf8(destination)+" ("+std::to_string(ms)+" ms)");
    if(upload && publicationEnabled && !store.empty()) {
      // The worker owns a lease too: pruning cannot remove its source while copying.
      std::packaged_task<void()> publication([store,destination,identity,lease=selected.lease,
                                            stockProgram=std::string(profile.stockProgram),projectedOnly=profile.projectedOnly,
                                            validateProgramMetadata=profile.validateProgramMetadata,catalogVersion=profile.catalogVersion,
                                            oldestCatalogVersion=profile.oldestCatalogVersion] {
        const auto started=std::chrono::steady_clock::now();
        try {
          const auto root=store/"base";
          fs::create_directories(root);
          Lock lock(root/(identity.fingerprint+".lock"));
          removeInterrupted(root,identity.fingerprint);
          const auto stored=root/identity.fingerprint;
          std::string reason;
          if(matchesBase(stored,identity,{stockProgram,projectedOnly,validateProgramMetadata,catalogVersion,oldestCatalogVersion},reason)) return;
          copy(destination,stored,identity);
          const auto ms=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-started).count();
          // The worker may outlive Resources and Tempest's logging callback.
          std::fprintf(stderr,"base: published to store %s (%lld ms, background)\n",
                       FileUtil::pathToUtf8(stored).c_str(),static_cast<long long>(ms));
          }
        catch(const std::exception& e) { std::fprintf(stderr,"base: store publication failed: %s\n",e.what()); }
        });
      selected.publication=publication.get_future();
      // A packaged-task future does not join on destruction. Process exit can
      // interrupt the copy; the next publisher removes its temporary directory.
      std::thread(std::move(publication)).detach();
      }
    return selected;
    };
  if(reused) return finish(destination.parent_path()==cache ? "cache" : "pointer");
  if(matchesBase(destination,identity,profile,rejection)) return finish("cache");
  if(fs::exists(destination)) {
    log("base: rejected cache directory: "+rejection);
    replacement=std::make_unique<Lock>(cache/(identity.fingerprint+".use"),Lock::TryExclusive);
    if(!replacement->acquired()) throw std::runtime_error("cannot replace a base cache part in use");
    }

  std::unique_ptr<Lock> storeLock;
  fs::path stored;
  if(!store.empty()) {
    stored=store/"base"/identity.fingerprint;
    try {
      fs::create_directories(store/"base");
      log("base: waiting for store lock");
      storeLock=std::make_unique<Lock>(store/"base"/(identity.fingerprint+".lock"));
      removeInterrupted(store/"base",identity.fingerprint);
      }
    catch(const std::exception& e) {
      log(std::string("base: store unavailable: ")+e.what());
      storeLock.reset();
      }
    // Also allow copying from a read-only store when opening its lock failed.
    try {
      if((profile.stockProgram.empty() || fs::exists(stored)) && matchesBase(stored,identity,profile,rejection)) {
        copy(stored,destination,identity);
        return finish("store",false);
        }
      if(fs::exists(stored)) log("base: rejected store directory: "+rejection);
      }
    catch(const std::exception& e) {
      log(std::string("base: store unavailable: ")+e.what());
      storeLock.reset();
      }
    }
  if(!import) throw missingBase(gothic,rejection);
  // The current importer supports the installed Gothic II Data/*.vdf set. Never
  // label a base built from a different set (e.g. selected mods) with this identity.
  log("base: identifying installation");
  const bool matchingInstallation = projected ? !installed || sourceIdentity(BaseImport::identify(gothic))==sourceIdentity(identity)
                                              : BaseImport::identify(gothic).json==identity.json;
  if(!matchingInstallation)
    throw std::runtime_error("mounted archives differ from the supported installation import");
  Temporary temporary(destination);
  log("base: importing installation");
  import(temporary.path);
  if(!profile.stockProgram.empty() && !matchesBase(temporary.path,identity,profile,rejection))
    throw std::runtime_error("imported base is not ready for the native game: "+rejection);
  storeLock.reset();
  publish(temporary.path,destination,identity);
  return finish("import");
  }

BaseStore::Selection BaseStore::resolveVideos(const fs::path& gothic, const fs::path& mainBase,
                                             const BaseImport::Progress& log,
                                             std::shared_ptr<std::atomic_bool> cancelled, const Import& import,
                                             const IdentifyVideos& identify) {
  if(metadataAuditEnabled())
    throw std::runtime_error("video selection disabled for the metadata audit");
  const auto start=std::chrono::steady_clock::now();
  const auto* fingerprint=std::getenv("JIVAT_VIDEOS_FINGERPRINT");
  if(fingerprint && !*fingerprint)
    throw std::runtime_error("video selection disabled: JIVAT_VIDEOS_FINGERPRINT is empty");
  const auto root=cacheRoot();
  fs::create_directories(root);
  const auto cache=root/"videos";
  fs::create_directories(cache);
  Lock cacheLock(cache/".lock",Lock::Exclusive,cancelled.get());
  if(fingerprint) {
    if(!fingerprintName(fingerprint)) throw std::runtime_error("invalid JIVAT_VIDEOS_FINGERPRINT");
    removeInterrupted(cache,{},cancelled.get());
    const auto destination=cache/fingerprint;
    const auto store=storeRoot();
    const auto stored=store.empty() ? fs::path() : store/"base/videos"/fingerprint;
    std::string rejection;
    for(const auto& source:{destination,stored}) {
      checkVideoCancelled(cancelled.get());
      if(source.empty() || !fs::exists(source)) continue;
      try {
        const auto identity=readVideoIdentity(source);
        if(identity.fingerprint!=fingerprint) throw std::runtime_error("video fingerprint differs");
        if(!videoMatches(source,identity,cancelled.get(),rejection)) throw std::runtime_error(rejection);
        if(source!=destination) {
          Lock replacement(cache/(identity.fingerprint+".use"),Lock::TryExclusive);
          if(!replacement.acquired()) throw std::runtime_error("cannot replace a video cache part in use");
          copyVideo(source,destination,identity,cancelled.get());
          }
        Current(root,gothic,cancelled.get()).save("videos",destination,identity,"");
        Selection selected{destination,std::make_shared<Lock>(cache/(identity.fingerprint+".use"),Lock::Shared,cancelled.get()),{}};
        try { prune(cache,destination,cancelled.get()); }
        catch(const std::exception& error) { log(std::string("video base cache cleanup: ")+error.what()); }
        checkVideoCancelled(cancelled.get());
        log(std::string("video base: ")+(source==destination ? "cache " : "store ")+FileUtil::pathToUtf8(destination));
        return selected;
        }
      catch(const std::exception& error) { rejection=error.what(); }
      }
    checkVideoCancelled(cancelled.get());
    throw std::runtime_error(std::string("no ready video base for JIVAT_VIDEOS_FINGERPRINT=")+fingerprint+
                             (rejection.empty() ? "; not found in cache or store" : ": "+rejection));
    }
  Current current(root,gothic,cancelled.get());
  const bool installed=hasInstallation(gothic);
  const auto snapshot=installed ? BaseImport::snapshot(gothic) : std::string();
  VideoData::Identity identity;
  fs::path pointed;
  // A package can change in place without an installation snapshot. Derive its
  // video key from the verified base before looking up the immutable cache entry.
  const bool packageImport=import && !mainBase.empty();
  bool reused=!packageImport && current.part("videos",pointed,identity,installed ? &snapshot : nullptr);
  std::string rejection;
  if(reused && !videoMatches(pointed,identity,cancelled.get(),rejection)) reused=false;
  checkVideoCancelled(cancelled.get());
  if(!installed && !reused && (identify || mainBase.empty()))
    throw std::runtime_error("no ready video base for "+FileUtil::pathToUtf8(gothic)+": "+
                             (rejection.empty() ? "missing from video base" : rejection));
  if(!reused) {
    log("video base: identifying installation");
    if(identify) identity=identify();
    else {
      if(mainBase.empty()) throw std::runtime_error("video selection requires a selected main base");
      identity=VideoData::identifyFromBase(mainBase,cancelled.get());
      }
    log("video base: identified installation ("+std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::steady_clock::now()-start).count())+" ms)");
    }
  checkVideoCancelled(cancelled.get());
  removeInterrupted(cache,{},cancelled.get());
  const auto destination=reused ? pointed : cache/identity.fingerprint;
  auto store=storeRoot();
  if(!store.empty()) store/="base/videos";
  const auto finish=[&](const char* source, bool upload=true) {
    checkVideoCancelled(cancelled.get());
    Selection selected{destination,std::make_shared<Lock>(cache/(identity.fingerprint+".use"),Lock::Shared,cancelled.get()),{}};
    current.save("videos",destination,identity,snapshot);
    try { prune(cache,destination,cancelled.get()); }
    catch(const std::exception& e) { log(std::string("video base cache cleanup: ")+e.what()); }
    const auto ms=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-start).count();
    log(std::string("video base: ")+source+" "+FileUtil::pathToUtf8(destination)+" ("+std::to_string(ms)+" ms)");
    if(upload && !store.empty()) {
      std::packaged_task<void()> publication([store,destination,identity,cancelled,lease=selected.lease] {
        const auto started=std::chrono::steady_clock::now();
        try {
          fs::create_directories(store);
          std::shared_ptr<Lock> storedLease;
          {
          Lock cleanup(store/".lock",Lock::Exclusive,cancelled.get());
          storedLease=std::make_shared<Lock>(store/(identity.fingerprint+".use"),Lock::Shared,cancelled.get());
          }
          Lock lock(store/(identity.fingerprint+".lock"),Lock::Exclusive,cancelled.get());
          removeInterrupted(store,identity.fingerprint,cancelled.get());
          const auto stored=store/identity.fingerprint;
          const bool present=VideoData::matches(stored,identity,false,cancelled.get());
          checkVideoCancelled(cancelled.get());
          if(!present) {
            if(fs::exists(stored)) {
            Lock cleanup(store/".lock",Lock::Exclusive,cancelled.get());
            storedLease.reset();
            storedLease=std::make_shared<Lock>(store/(identity.fingerprint+".use"),Lock::TryExclusive);
            if(!storedLease->acquired()) throw std::runtime_error("cannot replace a video store part in use");
            removeVideoDirectory(stored,cancelled.get());
            storedLease.reset();
            storedLease=std::make_shared<Lock>(store/(identity.fingerprint+".use"),Lock::Shared,cancelled.get());
            }
            copyVideo(destination,stored,identity,cancelled.get());
            }
          {
          Lock cleanup(store/".lock",Lock::Exclusive,cancelled.get());
          prune(store,stored,cancelled.get());
          }
          const auto ms=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-started).count();
          std::fprintf(stderr,"video base: %s %s (%lld ms, background)\n",
                       present ? "verified store" : "published to store",FileUtil::pathToUtf8(stored).c_str(),static_cast<long long>(ms));
          }
        catch(const std::exception& e) { std::fprintf(stderr,"video base: store publication failed: %s\n",e.what()); }
        });
      selected.publication=publication.get_future();
      std::thread(std::move(publication)).detach();
      }
    return selected;
    };
  const bool cached=reused || videoMatches(destination,identity,cancelled.get(),rejection);
  checkVideoCancelled(cancelled.get());
  if(cached) return finish("cache");
  if(fs::exists(destination)) {
    log("video base: rejected cache directory: "+rejection);
    Lock replacement(cache/(identity.fingerprint+".use"),Lock::TryExclusive);
    if(!replacement.acquired()) throw std::runtime_error("cannot replace a video cache part in use");
    removeVideoDirectory(destination,cancelled.get());
    }

  std::unique_ptr<Lock> storeLock;
  std::shared_ptr<Lock> storedLease;
  fs::path stored;
  if(!store.empty()) {
    stored=store/identity.fingerprint;
    try {
      fs::create_directories(store);
      {
      Lock cleanup(store/".lock",Lock::Exclusive,cancelled.get());
      storedLease=std::make_shared<Lock>(store/(identity.fingerprint+".use"),Lock::Shared,cancelled.get());
      }
      log("video base: waiting for store lock");
      storeLock=std::make_unique<Lock>(store/(identity.fingerprint+".lock"),Lock::Exclusive,cancelled.get());
      removeInterrupted(store,identity.fingerprint,cancelled.get());
      }
    catch(const std::exception& e) {
      log(std::string("video base: store unavailable: ")+e.what());
      storeLock.reset();
      }
    try {
      const bool present=videoMatches(stored,identity,cancelled.get(),rejection);
      checkVideoCancelled(cancelled.get());
      if(present) {
        copyVideo(stored,destination,identity,cancelled.get());
        try {
          Lock cleanup(store/".lock",Lock::Exclusive,cancelled.get());
          prune(store,stored,cancelled.get());
          }
        catch(const std::exception& e) { log(std::string("video base store cleanup: ")+e.what()); }
        return finish("store",false);
        }
      if(fs::exists(stored)) log("video base: rejected store directory: "+rejection);
      }
    catch(const std::exception& e) {
      log(std::string("video base: store unavailable: ")+e.what());
      storeLock.reset();
      }
    }
  checkVideoCancelled(cancelled.get());
  if(!import) throw std::runtime_error("no ready video base for "+FileUtil::pathToUtf8(gothic)+"; run content-convert resolve <game directory>");
  Temporary temporary(destination,cancelled.get());
  log("video base: importing installation");
  import(temporary.path);
  storeLock.reset();
  storedLease.reset();
  publishVideo(temporary.path,destination,identity,cancelled.get());
  return finish("import");
  }
