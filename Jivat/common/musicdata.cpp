#include "musicdata.h"
#include "gothicglb.h"
#include "sha256.h"
#include "utils/ascii.h"
#include "utils/utf8path.h"

#include <rapidjson/error/en.h>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <initializer_list>
#include <limits>
#include <stdexcept>

namespace MusicData {

void require(bool ok, const std::string& reason) {
  if(!ok)
    throw std::runtime_error(reason);
  }

namespace {
namespace fs = std::filesystem;
using Json = rapidjson::Value;

std::string upperAscii(std::string_view s) {
  std::string out(s);
  for(auto& c:out)
    c = GothicText::asciiUpper(c);
  return out;
  }

std::string_view trimTrailing(std::string_view s) {
  while(!s.empty() && std::isspace(static_cast<unsigned char>(s.back())))
    s.remove_suffix(1);
  return s;
  }

const Json& member(const Json& obj, const char* name) {
  require(obj.HasMember(name),std::string("missing field ")+name);
  return obj[name];
  }

uint64_t unsignedValue(const Json& value, const char* name) {
  require(value.IsUint64(),std::string(name)+" must be an unsigned integer");
  return value.GetUint64();
  }

void exactMembers(const Json& obj, const char* what, std::initializer_list<const char*> names) {
  require(obj.IsObject(),std::string(what)+" must be an object");
  for(const char* name:names)
    member(obj,name);
  require(obj.MemberCount()==names.size(),std::string(what)+" has unknown members");
  }

std::string optionalString(const Json& v, const char* name) {
  return v.IsNull() ? std::string() : gothicglb::jsonToString(v,name);
  }

bool isHex64(std::string_view s) {
  return s.size()==64 && s.find_first_not_of("0123456789abcdef")==std::string_view::npos;
  }

std::string relativePath(const Json& v, const char* name) {
  auto path = gothicglb::jsonToString(v,name);
  const fs::path p = FileUtil::pathFromUtf8(path);
  require(!path.empty() && !p.is_absolute() && !p.has_root_name() && !p.has_root_directory() &&
          path.find('\0')==std::string::npos &&
          std::none_of(p.begin(),p.end(),[](const fs::path& part) { return part==".."; }),
          std::string("invalid relative ")+name);
  return path;
  }

std::string normalizeLookupPath(std::string_view raw) {
  std::string out(trimTrailing(raw));
  std::replace(out.begin(),out.end(),'\\','/');
  while(out.size()>=2 && out[0]=='.' && out[1]=='/')
    out.erase(0,2);
  return upperAscii(out);
  }

} // namespace

const Track* Index::find(std::string_view fileOrName) const {
  const std::string norm = normalizeLookupPath(fileOrName);
  if(norm.empty())
    return nullptr;

  if(const auto it = byHostPath.find(norm); it != byHostPath.end()) {
    if(const auto tit = tracks.find(it->second); tit != tracks.end())
      return &tit->second;
    }

  if(norm.find('/') != std::string::npos && norm.compare(0, 6, "_WORK/") != 0) {
    const std::string prefixed = "_WORK/DATA/MUSIC/" + norm;
    if(const auto it = byHostPath.find(prefixed); it != byHostPath.end()) {
      if(const auto tit = tracks.find(it->second); tit != tracks.end())
        return &tit->second;
      }
    }

  const auto slash = norm.find_last_of('/');
  const std::string base = (slash == std::string::npos) ? norm : norm.substr(slash + 1);
  if(base.empty())
    return nullptr;

  if(const auto tit = tracks.find(base); tit != tracks.end())
    return &tit->second;

  if(base.find('.') == std::string::npos) {
    if(const auto tit = tracks.find(base + ".SGT"); tit != tracks.end())
      return &tit->second;
    }

  return nullptr;
  }

Index readIndex(const fs::path& dir) {
  const auto file = dir / "music.json";
  try {
    const auto bytes = gothicglb::readFile(file);
    rapidjson::Document doc;
    doc.Parse<rapidjson::kParseValidateEncodingFlag>(reinterpret_cast<const char*>(bytes.data()),bytes.size());
    require(!doc.HasParseError(),rapidjson::GetParseError_En(doc.GetParseError()));
    exactMembers(doc,"index",{"format","version","archives","loose_files","tracks"});
    require(gothicglb::jsonToString(doc["format"],"format")=="gothic-music","unsupported format");
    require(doc["version"].IsInt() && doc["version"].GetInt()==2,"unsupported version");

    Index index;
    index.dir = dir;

    require(doc["archives"].IsArray(),"archives must be an array");
    for(const auto& a : doc["archives"].GetArray()) {
      exactMembers(a,"archive",{"name","size"});
      index.archives.emplace_back(gothicglb::jsonToString(a["name"],"name"),unsignedValue(a["size"],"size"));
      }

    require(doc["loose_files"].IsArray(),"loose_files must be an array");
    for(const auto& l : doc["loose_files"].GetArray()) {
      exactMembers(l,"loose file",{"path","size"});
      index.looseFiles.emplace_back(relativePath(l["path"],"path"),unsignedValue(l["size"],"size"));
      }

    require(doc["tracks"].IsObject(),"tracks must be an object");
    for(const auto& e : doc["tracks"].GetObject()) {
      const auto key = gothicglb::jsonToString(e.name,"track key");
      require(!key.empty() && key==upperAscii(key) && key.find_first_of("/\\")==std::string::npos &&
              key.find('\0')==std::string::npos && key!="." && key!="..",
              "invalid track key: "+key);

      const auto& v = e.value;
      exactMembers(v,"track",{"file","sha256","size","sampleRate","channels","durationMs","loopStartMs","loopEndMs",
                              "origin","path","archive","sourceSize","sourceSha256","failure"});

      Track t;
      t.file         = gothicglb::jsonToString(v["file"],"file");
      t.sha256       = gothicglb::jsonToString(v["sha256"],"sha256");
      t.size         = unsignedValue(v["size"],"size");
      const uint64_t sr = unsignedValue(v["sampleRate"],"sampleRate");
      const uint64_t ch = unsignedValue(v["channels"],"channels");
      require(sr <= std::numeric_limits<uint32_t>::max(), "sampleRate out of range");
      require(ch <= std::numeric_limits<uint16_t>::max(), "channels out of range");
      t.sampleRate   = uint32_t(sr);
      t.channels     = uint16_t(ch);
      t.durationMs   = unsignedValue(v["durationMs"],"durationMs");
      t.loopStartMs  = unsignedValue(v["loopStartMs"],"loopStartMs");
      t.loopEndMs    = unsignedValue(v["loopEndMs"],"loopEndMs");
      t.origin       = gothicglb::jsonToString(v["origin"],"origin");
      t.archive      = optionalString(v["archive"],"archive");
      t.sourceSize   = unsignedValue(v["sourceSize"],"sourceSize");
      t.sourceSha256 = gothicglb::jsonToString(v["sourceSha256"],"sourceSha256");

      require(t.origin=="host" || t.origin=="archive","invalid origin of "+key);
      require((t.origin=="archive")==!t.archive.empty(),"archive name must match origin of "+key);
      t.path = t.origin=="host" ? relativePath(v["path"],"path") : gothicglb::jsonToString(v["path"],"path");
      require(isHex64(t.sourceSha256),"invalid sourceSha256 of "+key);

      if(!v["failure"].IsNull()) {
        t.failure = gothicglb::jsonToString(v["failure"],"failure");
        require(t.file.empty() && t.sha256.empty() && t.size==0 &&
                t.sampleRate==0 && t.channels==0 && t.durationMs==0 &&
                t.loopStartMs==0 && t.loopEndMs==0,
                "failed track must not carry payload metadata: "+key);
        } else {
        require(isHex64(t.sha256),"invalid sha256 of "+key);
        require(t.file==t.sha256.substr(0,2)+"/"+t.sha256+".wav" ||
                t.file==t.sha256.substr(0,2)+"/"+t.sha256+".ogg",
                "invalid track file "+t.file);
        require(t.size>0,"track size must be positive: "+key);
        require(t.sampleRate>0 && (t.channels==1 || t.channels==2),
                "invalid audio parameters for "+key);
        require(t.loopEndMs==0 || (t.loopEndMs<=t.durationMs && t.loopStartMs<=t.loopEndMs),
                "invalid loop bounds for "+key);
        }

      if(t.origin=="host")
        index.byHostPath.emplace(normalizeLookupPath(t.path),key);
      require(index.tracks.emplace(key,std::move(t)).second,"duplicate track "+key);
      }

    return index;
    }
  catch(const std::exception& e) {
    throw std::runtime_error("music data: "+file.string()+": "+e.what());
    }
  }

void readPayload(const Index& index, const Track& track, std::string_view request, std::vector<uint8_t>& out) {
  out.clear();
  if(track.failure)
    throw std::runtime_error("music data: "+std::string(request)+": failed at import ("+*track.failure+")");
  if(track.file.empty())
    throw std::runtime_error("music data: "+std::string(request)+": empty track file");

  const auto file = index.dir / FileUtil::pathFromUtf8(track.file);
  const auto fail = [&](const std::string& reason) {
    out.clear();
    out.shrink_to_fit();
    throw std::runtime_error("music data: "+std::string(request)+" ("+file.string()+"): "+reason);
    };

  std::ifstream f(file,std::ios::binary|std::ios::ate);
  if(!f)
    fail("missing");
  const auto end = f.tellg();
  if(end<0)
    fail("read error");
  if(uint64_t(end)!=track.size)
    fail("size "+std::to_string(uint64_t(end))+", expected "+std::to_string(track.size));
  out.resize(size_t(end));
  f.seekg(0,std::ios::beg);
  f.read(reinterpret_cast<char*>(out.data()),std::streamsize(out.size()));
  out.resize(size_t(f.gcount()));
  if(out.size()!=track.size)
    fail("size "+std::to_string(out.size())+", expected "+std::to_string(track.size));
  if(Sha256::hash(std::string_view(reinterpret_cast<const char*>(out.data()),out.size()))!=track.sha256)
    fail("sha256 differs");
  }

fs::path verifyPayloadFile(const Index& index, const Track& track, std::string_view request) {
  if(track.failure)
    throw std::runtime_error("music data: "+std::string(request)+": failed at import ("+*track.failure+")");
  if(track.file.empty())
    throw std::runtime_error("music data: "+std::string(request)+": empty track file");

  const auto file = index.dir / FileUtil::pathFromUtf8(track.file);
  const auto fail = [&](const std::string& reason) {
    throw std::runtime_error("music data: "+std::string(request)+" ("+file.string()+"): "+reason);
    };

  std::ifstream f(file,std::ios::binary);
  if(!f)
    fail("missing");

  Sha256 sha;
  uint64_t total = 0;
  char buf[64 * 1024];
  while(f) {
    f.read(buf, sizeof(buf));
    const auto got = f.gcount();
    if(got > 0) {
      sha.update(buf, size_t(got));
      total += uint64_t(got);
      }
    }
  if(!f.eof())
    fail("read error");
  if(total != track.size)
    fail("size "+std::to_string(total)+", expected "+std::to_string(track.size));
  if(sha.finish() != track.sha256)
    fail("sha256 differs");
  return file;
  }

}
