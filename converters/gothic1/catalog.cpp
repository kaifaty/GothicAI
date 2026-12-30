#include "catalog.h"
#include "asset/fromzenkit.h"
#include "baseimport.h"
#include "profile.h"
#include "programdata.h"
#include "worldchunksruntime.h"

#include <zenkit/Mesh.hh>
#include <zenkit/Stream.hh>
#include <rapidjson/document.h>
#include <iostream>
#include <numeric>
#include <set>

namespace Gothic1 {
namespace {
void row(std::ofstream& stream, const std::string& kind, const std::string& source,
         const std::string& key, const std::string& path, const std::vector<std::string>& links,
         const std::string& data, const std::string& error) {
  rapidjson::StringBuffer buf;
  Writer out(buf);
  out.StartObject();
  out.Key("kind"); out.String(kind.c_str());
  out.Key("source"); out.String(source.c_str());
  if(!error.empty()) {
    out.Key("reason"); out.String(error.c_str());
    }
  else {
    out.Key("key"); out.String(key.c_str());
    out.Key("path"); out.String(path.c_str());
    out.Key("links"); out.StartArray();
    for(const auto& link:links) out.String(link.c_str());
    out.EndArray();
    out.Key("data"); out.RawValue(data.data(),data.size(),rapidjson::kObjectType);
    }
  out.EndObject();
  rapidjson::Document check;
  check.Parse<rapidjson::kParseValidateEncodingFlag>(buf.GetString(),buf.GetSize());
  require(!check.HasParseError(),"invalid catalog encoding in "+kind+": "+source);
  stream << buf.GetString() << '\n';
  }

// Loose meshes have no BSP tree. Triangulate every polygon with the shared
// reader, then use the same chunk format and readback as the levels.
void looseMesh(Catalog& catalog, const std::string& name) {
  const auto* node=catalog.files.find(name);
  auto bytes=node->open_read();
  bytes->seek(0,zenkit::Whence::END);
  std::vector<std::byte> content(bytes->tell());
  bytes->seek(0,zenkit::Whence::BEG);
  require(bytes->read(content.data(),content.size())==content.size(),"truncated mesh");
  bytes->seek(0,zenkit::Whence::BEG);
  zenkit::Mesh raw;
  raw.load(bytes.get(),false);
  std::vector<uint32_t> indices(raw.geometry.size());
  std::iota(indices.begin(),indices.end(),0);
  zenkit::Mesh mesh;
  mesh.load(node->open_read().get(),indices,false);
  const auto source=asset::fromZenKit(mesh);
  const auto path=fs::path("static")/name;
  const auto dir=catalog.root/path;
  const auto chunks=writeWorldChunks(source,{name,content.size(),worldChunkCrc32(content.data(),content.size())},dir);
  const auto diff=compareWorldMeshes(canonicalWorldMesh(source),readWorldChunkMesh(dir));
  require(diff.empty(),diff);
  std::set<std::string> links;
  for(size_t i=0;i<chunks.materials.size();++i) {
    auto link=catalog.textureLink(name+"/"+std::to_string(i),chunks.materials[i].texture);
    if(!link.empty()) links.insert(std::move(link));
    }
  catalog.add("staticMesh","mesh:"+name,name,path/"world.json",{links.begin(),links.end()});
  }

// Inspect selected request names independently of the SDK family indexes.
// Program and output-unit readers select their inputs by path. DirectMusic
// resolves its style, band and sound bank dependencies inside each track.
void collect(const zenkit::VfsNode& dir, std::set<std::string>& names) {
  for(const auto& child:dir.children())
    if(child.type()==zenkit::VfsNodeType::DIRECTORY)
      collect(child,names);
    else
      names.insert(upper(child.name()));
  }
}

void Catalog::add(std::string kind, std::string key, std::string source, fs::path path,
                  std::vector<std::string> links, std::string data) {
  if(kind=="waypoint")
    waypointKeys[key.substr(key.rfind('/')+1)].push_back(key);
  row(stream,kind,source,key,path.generic_string(),links,data,{});
  }

void Catalog::loss(std::string kind, std::string source, std::string reason) {
  row(stream,kind,source,{},{},{},{},reason.empty() ? "conversion failed" : reason);
  }

std::string Catalog::textureLink(const std::string& source, std::string texture) {
  if(texture.empty()) return {};
  texture=upper(texture.substr(texture.find_last_of("/\\")+1));
  const auto stem=texture.ends_with("-C.TEX") ? texture.substr(0,texture.size()-6)
                                            : texture.substr(0,texture.rfind('.'));
  for(const auto* suffix:{"-C.TEX",".TGA"})
    if(files.find(stem+suffix)) return "texture:"+stem+suffix;
  loss("materialTexture",source,"missing texture: "+texture);
  return {};
  }

void scan(const fs::path& game, const fs::path& root) {
  require(fs::is_directory(fs::symlink_status(root)) && fs::is_empty(root),"expected empty scan directory");
  require(ZenGin::detect(game)==zenkit::GameVersion::GOTHIC_1,"expected Gothic I installation");
  zenkit::Vfs files;
  fs::path work;
  const auto archives=BaseImport::mountRuntime(files,game,work);
  Catalog catalog{game,root,files,{},{}};
  catalog.stream.exceptions(std::ios::badbit|std::ios::failbit);
  catalog.stream.open(root/"catalog.jsonl",std::ios::binary);
  for(const auto& archive:archives)
    catalog.add("archive","archive:"+archive.name,archive.name,{},{},
                "{\"sha256\":\""+BaseImport::sha256File(archive.path)+"\"}");
  const auto run=[&](const char* kind, auto action) {
    std::cerr << "Gothic I: " << kind << '\n';
    try {
      action(catalog);
      }
    catch(const std::exception& e) {
      catalog.loss("category",kind,e.what());
      }
    catalog.stream.flush();
    };
  run("program",[](Catalog& c) {
    const auto dir=c.root/"programs";
    require(!BaseImport::convertPrograms(c.game,dir,false) && !BaseImport::convertPrograms(c.game,dir,true),
            "program verification failed");
    const auto index=ProgramData::readIndex(dir);
    for(const auto& src:index.sources) {
      if(src.program.empty()) c.loss("program",src.path,src.skipped);
      else c.add("program","program:"+upper(src.path),src.path,fs::path("programs")/(src.program+".json"));
      }
    });
  run("library",[](Catalog& c) {
    const auto dir=c.root/"outputunits";
    require(!BaseImport::convertOutputUnits(c.game,dir,false) && !BaseImport::convertOutputUnits(c.game,dir,true),
            "output library verification failed");
    c.add("library","library:OU.BIN","OU.BIN","outputunits/outputunits.json");
    });
  run("world",worlds);
  run("models",models);
  static const std::set<std::string> supported={
    ".ZEN",".MAN",".MDM",".MDL",".MDH",".MDS",".MSB",".MMB",".MRM",".FNT",".BIK",
    ".WAV",".OGG",".SGT",".DLS",".STY",".BND",".DAT",".BIN",".CSL",".TGA"
    };
  std::set<std::string> names;
  collect(files.root(),names);
  for(const auto& name:names) {
    if(name.ends_with(".MSH")) {
      try { looseMesh(catalog,name); }
      catch(const std::exception& e) { catalog.loss("staticMesh",name,e.what()); }
      }
    else if(!name.ends_with("-C.TEX") && !supported.contains(fs::path(name).extension().string()))
      catalog.loss("unclassified",name,"no reader for selected file");
    }
  run("scripts",scripts);
  run("media",media);
  catalog.stream.close();
  }
}
