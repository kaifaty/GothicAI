#include "provider.h"
#include "importprocess.h"
#include "basestore.h"
#include "videodata.h"
#include "profile.h"
#include "utils/utf8path.h"

#include <rapidjson/document.h>
#include <chrono>
#include <fstream>
#include <set>

namespace fs = std::filesystem;

namespace {
void require(bool ok, const std::string& reason) {
  if(!ok) throw std::runtime_error(reason);
  }

std::string read(const fs::path& path) {
  std::ifstream file(path,std::ios::binary);
  require(bool(file),"cannot read "+FileUtil::pathToUtf8(path));
  return {std::istreambuf_iterator<char>(file),{}};
  }

rapidjson::Document json(const std::string& bytes) {
  rapidjson::Document doc;
  doc.Parse<rapidjson::kParseValidateEncodingFlag>(bytes.data(),bytes.size());
  require(bytes.find('\0')==std::string::npos && !doc.HasParseError() && doc.IsObject(),"invalid provider JSON");
  return doc;
  }

bool field(const rapidjson::Value& doc, const char* name, std::string_view expected) {
  return doc.HasMember(name) && doc[name].IsString() &&
         std::string_view(doc[name].GetString(),doc[name].GetStringLength())==expected;
  }

void checkReport(const std::string& bytes, std::string_view game, std::string_view kind) {
  const auto report=json(bytes);
  if(field(report,"status","diagnostic"))
    throw std::runtime_error("diagnostic result, not a complete import");
  require(report.MemberCount()==4 && report.HasMember("schema") && report["schema"].IsInt() &&
          report["schema"].GetInt()==1 && field(report,"game",game) && field(report,"kind",kind) &&
          field(report,"status","complete"),"incompatible or incomplete importer report");
  }

struct Package { std::string digest; bool combined; };

Package validate(const fs::path& root, std::string_view game, bool imported) {
  require(fs::is_directory(fs::symlink_status(root)),"expected package directory");
  const auto validator=ImportProcess::sibling("content-convert").parent_path()/"content-validate.py";
#ifdef _WIN32
  const auto python="python.exe";
#else
  const auto python="python3";
#endif
  ImportProcess::run(python,{"-I",validator,"--",fs::absolute(root)});
  const auto bytes=read(root/"manifest.json");
  const auto manifest=json(bytes);
  std::set<std::string> paths;
  for(const auto& resource:manifest["resources"].GetArray())
    paths.emplace(resource["path"].GetString());
  for(const auto& ext:manifest["extensions"].GetArray())
    if(field(ext,"id","gothic2:combined")) {
      require(!imported && (game.empty() || game=="gothic2"),"wrong game for Gothic II package");
      require(ext["version"]==1 && paths.count("base/base.json") && paths.count("base/base-files.json") &&
              paths.count("videos/videos.json") && paths.count("report.json"),"incomplete Gothic II package");
      const auto report=json(read(root/"report.json"));
      require(!report.HasMember("status") && report.HasMember("losses") && report["losses"].IsObject() &&
              report.HasMember("profile") && report["profile"].IsString() &&
              field(ext,"profile",report["profile"].GetString()),"invalid Gothic II package report");
      for(const auto& entry:VideoData::readIndex(root/"videos"))
        require(paths.count("videos/"+entry.file)!=0,"missing video resource");
      BaseImport::Identity identity;
      BaseStore::openPreparedBase(root/"base",identity);
      require(BaseImport::matches(root/"base",identity,true) &&
              VideoData::matches(root/"videos",VideoData::identifyFromBase(root/"base"),true),
              "invalid Gothic II package payloads");
      return {{},true};
      }
  if(imported || !game.empty() || paths.count("report.json")) {
    require(paths.count("report.json")!=0,"missing package report resource");
    const auto report=read(root/"report.json");
    if(game.empty()) {
      const auto doc=json(report);
      require(field(doc,"game","gothic1") || field(doc,"game","gothic3"),"unknown package game");
      game=field(doc,"game","gothic1") ? "gothic1" : "gothic3";
      }
    checkReport(report,game,"package");
    }
  return {BaseImport::sha256(bytes),false};
  }

std::string_view detect(const fs::path& input) {
  bool third=false, zen=false;
  for(const auto& file:fs::directory_iterator(input)) {
    auto name=file.path().filename().u8string();
    for(auto& c:name) if(c>=u8'A' && c<=u8'Z') c=char8_t(c+32);
    if(name==u8"gothic3.exe" && file.is_regular_file()) third=true;
    if(name==u8"system" && file.is_directory())
      for(const auto& item:fs::directory_iterator(file.path())) {
        auto exe=item.path().filename().u8string();
        for(auto& c:exe) if(c>=u8'A' && c<=u8'Z') c=char8_t(c+32);
        if((exe==u8"gothic.exe" || exe==u8"gothic2.exe") && item.is_regular_file()) zen=true;
        }
    }
  require(!third || !zen,"ambiguous installation, select --game");
  if(third) return "gothic3";
  return ZenGin::detect(input)==zenkit::GameVersion::GOTHIC_1 ? "gothic1" : "gothic2";
  }
}

void Provider::gothic2(std::string_view part, const fs::path& input, const fs::path& temporary) {
  const auto report=ImportProcess::run(ImportProcess::sibling("gothic2-import"),{fs::path(part),input,temporary});
  checkReport(report,"gothic2",part);
  }

std::optional<Provider::Selection> Provider::package(const fs::path& input, std::string_view game,
                                          std::string_view command, bool pinned) {
  require(game.empty() || game=="gothic1" || game=="gothic2" || game=="gothic3","unknown game");
  if(pinned) {
    require(game.empty() || game=="gothic2","Gothic II selector conflicts with --game");
    return {};
    }
  if(fs::exists(input/"manifest.json")) {
    const auto ready=validate(input,game,false);
    if(ready.combined) return Selection{fs::canonical(input/"base"),true};
    require(command!="resolve-videos","package has no matching Gothic II videos");
    return Selection{fs::canonical(input)};
    }
  if(game.empty() && fs::is_directory(input)) game=detect(input);
  if(game.empty() || game=="gothic2") return {};
  require(command!="resolve-videos","separate video import requires Gothic II");
  const auto source=fs::canonical(input);
  require(fs::is_directory(source),"expected installation directory");
  const auto parent=BaseStore::cacheRoot()/"packages"/game;
  fs::create_directories(parent);
  const auto stage=parent/(".tmp-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  require(fs::create_directory(stage),"package staging directory already exists");
  struct Cleanup {
    fs::path dir;
    ~Cleanup() { std::error_code ec; fs::remove_all(dir,ec); }
    } cleanup{stage};
  const auto importer=ImportProcess::sibling(std::string(game)+"-import");
  checkReport(ImportProcess::run(importer,{"package",source,stage}),game,"package");
  const auto digest=validate(stage,game,true).digest;
  const auto destination=parent/digest;
  // Immutable, content-addressed directories. A concurrent winner must be a complete copy.
  std::error_code ec;
  fs::rename(stage,destination,ec);
  if(ec)
    require(validate(destination,game,true).digest==digest,"conflicting published package");
  return Selection{destination};
  }
