#include "clipcook.h"

#include "../../common/basestore.h"
#include "../../common/graphics/mesh/cliparchive.h"
#include "engineconstants.h"
#include "gothicglb.h"
#include "modeldata.h"
#include "resourcecook.h"
#include "sha256.h"
#include "worldbinary.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <fstream>
#include <stdexcept>

namespace ClipCook {
namespace fs=std::filesystem;
namespace {
using Writer=wcb::ByteWriter;
using Bytes=std::span<const uint8_t>;

void check(bool valid) {
  if(!valid) throw std::runtime_error("invalid animation library input");
  }

void append(Writer& dst,std::string_view text) {
  dst.out.insert(dst.out.end(),text.begin(),text.end());
  }

void string(Writer& dst,std::string_view text) {
  check(text.size()<=ClipArchive::MaxText);
  dst.u32(uint32_t(text.size()));
  append(dst,text);
  }

fs::path binary(fs::path file) {
  return file.replace_extension(".bin");
  }

std::vector<ResourceCook::Input> inputs(const fs::path& dir) {
  const auto file=dir/"models.json";
  check(fs::file_size(file)<=ClipArchive::MaxIndex);
  const auto bytes=gothicglb::readFile(file);
  rapidjson::Document doc;
  doc.Parse<rapidjson::kParseValidateEncodingFlag>(reinterpret_cast<const char*>(bytes.data()),bytes.size());
  check(!doc.HasParseError() && doc.IsObject() && doc.HasMember("format") && doc["format"].IsString() &&
        std::string_view(doc["format"].GetString(),doc["format"].GetStringLength())=="gothic-models" &&
        doc.HasMember("version") && doc["version"].IsUint() && doc["version"].GetUint()==1 &&
        doc.HasMember("files") && doc["files"].IsObject());
  std::vector<ResourceCook::Input> list;
  for(const auto& item:doc["files"].GetObject()) {
    std::string id(item.name.GetString(),item.name.GetStringLength());
    if(!id.ends_with(".MAN")) continue;
    check(item.value.IsString() && list.size()<ClipArchive::MaxClips);
    std::string name(item.value.GetString(),item.value.GetStringLength());
    check(name.ends_with(".json") && name.find_first_of("/\\:")==std::string::npos &&
          name.find('\0')==std::string::npos && id.find('\0')==std::string::npos);
    const auto json=dir/name;
    const auto bin=binary(json);
    check(fs::file_size(bin)<=ClipArchive::MaxBlock);
    // Both halves of a ModelData record affect the result. The binary sibling
    // is an input digest, not a second copy in the resource cache.
    list.push_back({id,"animation","model-animation-1",std::string(ClipArchive::Magic),
                    BaseImport::sha256File(bin),json,{},{}});
    }
  return list;
  }

ResourceCook::Bytes convert(const ResourceCook::Input& input,Bytes json,const ResourceCook::Snapshot&) {
  const auto clip=ModelData::readAnimation(input.source);
  if(BaseImport::sha256File(binary(input.source))!=input.options ||
     !std::ranges::equal(gothicglb::readFile(input.source),json))
    throw std::runtime_error("animation changed during preparation: "+input.id);
  if(clip.node_count!=clip.node_indices.size() || clip.node_count>MaxSkeletalNodes ||
     uint64_t(clip.frame_count)*clip.node_count!=clip.samples.size() ||
     clip.samples.size()>ClipArchive::MaxBlock/sizeof(asset::AnimationSample) ||
     !std::isfinite(clip.fps) || (clip.node_count && clip.fps<=0) ||
     std::ranges::any_of(clip.node_indices,[](auto node){ return node>=MaxSkeletalNodes; }))
    throw std::runtime_error("invalid animation tracks: "+input.id);

  Writer record;
  record.u32(0);
  string(record,clip.name);
  record.u32(clip.layer);
  record.u32(clip.frame_count);
  record.u32(std::bit_cast<uint32_t>(clip.fps));
  record.u32(clip.node_count);
  for(auto node:clip.node_indices) record.u32(node);
  if(clip.node_count && clip.node_indices.front()==0)
    for(size_t i=0;i<clip.samples.size();i+=clip.node_count) {
      const auto& root=clip.samples[i].position;
      record.u32(std::bit_cast<uint32_t>(root.x));
      record.u32(std::bit_cast<uint32_t>(root.y));
      record.u32(std::bit_cast<uint32_t>(root.z));
      }
  record.put32(0,uint32_t(record.out.size()));
  if(!clip.samples.empty()) {
    auto* begin=reinterpret_cast<const uint8_t*>(clip.samples.data());
    record.out.insert(record.out.end(),begin,begin+clip.samples.size()*sizeof(asset::AnimationSample));
    }
  return std::move(record.out);
  }

void pack(const ResourceCook::Snapshot& snapshot,const fs::path& file,std::string_view fingerprint) {
  check(fingerprint.size()==64);
  std::ofstream out;
  out.exceptions(std::ios::badbit|std::ios::failbit);
  out.open(file,std::ios::binary);
  Writer index;
  append(index,fingerprint);
  index.u32(uint32_t(snapshot.records.size()));
  for(const auto& [id,entry]:snapshot.records) {
    auto data=snapshot.read(id);
    check(data.size()>=4);
    const auto split=wcb::le32(data.data());
    check(split>=4 && split<=data.size() && split<=ClipArchive::MaxIndex);
    auto* poses=reinterpret_cast<const char*>(data.data()+split);
    const auto size=data.size()-split;
    string(index,id);
    index.out.insert(index.out.end(),data.begin()+4,data.begin()+split);
    append(index,Sha256::hash({poses,size}));
    check(index.out.size()<=ClipArchive::MaxIndex);
    if(size) out.write(poses,std::streamsize(size));
    }
  const auto digest=Sha256::hash({reinterpret_cast<const char*>(index.out.data()),index.out.size()});
  index.u32(uint32_t(index.out.size()));
  append(index,digest);
  append(index,ClipArchive::Magic);
  out.write(reinterpret_cast<const char*>(index.out.data()),std::streamsize(index.out.size()));
  out.close();
  }
}

void prepare(const fs::path& base,std::string_view fingerprint,bool verifyPayload) {
  const auto current=BaseStore::animationPath(fingerprint);
  BaseStore::prepareAnimations(fingerprint,
    [&](const auto& file) {
      const auto archive=ClipArchive::open(file,fingerprint);
      // Resolve only needs the index of a published generation. Always verify
      // every block before BaseStore installs a newly staged archive.
      if(verifyPayload || file!=current) archive->verify();
      },
    [&](const auto& file) {
      auto list=inputs(base/"content"/"models");
      ResourceCook::build(BaseStore::cacheRoot()/"resource-cook"/"animations","base",list,convert,
        [&](const auto& snapshot) { pack(snapshot,file,fingerprint); });
      });
  }

void selfTest(const fs::path& dir) {
  const auto base=dir/"clip-base";
  const auto models=base/"content"/"models";
  fs::create_directories(models);
  const std::string table=R"({"format":"gothic-models","version":1,"files":{"TEST-A.MAN":"a.json","TEST-B.MAN":"b.json"}})";
  gothicglb::writeFile(models/"models.json",table.data(),table.size());
  asset::ModelAnimation clip{};
  clip.name="A";
  clip.layer=1;
  clip.fps=25;
  clip.frame_count=2;
  clip.node_count=2;
  clip.node_indices={0,3};
  clip.samples.resize(4);
  clip.samples[0].position={3,4,5};
  clip.samples[2].position={6,7,8};
  clip.samples[3].rotation={0.5f,-0.5f,0.5f,0.5f};
  ModelData::writeAnimation(clip,models/"a.json");
  asset::ModelAnimation empty{};
  empty.name="B";
  empty.frame_count=3;
  ModelData::writeAnimation(empty,models/"b.json");
  const auto key=BaseImport::sha256("clip fixture");
  const auto file=BaseStore::animationPath(key);
  prepare(base,key);
  {
  const auto archive=ClipArchive::open(file,key);
  const auto* a=archive->find("TEST-A.MAN");
  const auto* b=archive->find("TEST-B.MAN");
  check(a && a->name==clip.name && a->fps==clip.fps && a->frameCount==2 && a->layer==1 &&
        a->nodeIndex==clip.node_indices && a->roots.size()==2 && a->roots[1]==clip.samples[2].position &&
        archive->read(*a)==clip.samples && b && b->nodeIndex.empty() && archive->read(*b).empty());
  check(archive->indexBytes()+a->bytes==fs::file_size(file));
  }
  auto corrupted=gothicglb::readFile(file);
  corrupted.front()^=1;
  gothicglb::writeFile(file,corrupted.data(),corrupted.size());
  prepare(base,key,false);
  {
  // A damaged pose must not prevent metadata-only logical simulation.
  auto archive=ClipArchive::open(file,key);
  auto a=archive->find("TEST-A.MAN");
  check(a && a->roots.size()==2 && a->roots[0]==clip.samples[0].position);
  bool rejected=false;
  try { archive->read(*a); } catch(const std::runtime_error&) { rejected=true; }
  check(rejected);
  }
  prepare(base,key);
  ClipArchive::open(file,key)->verify();
  }
}
