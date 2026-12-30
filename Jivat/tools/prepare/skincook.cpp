#include "skincook.h"

#include "../../common/basestore.h"
#include "engineconstants.h"
#include "graphics/mesh/skinarchive.h"
#include "modeldata.h"
#include "modelinputs.h"
#include "resourcecook.h"
#include "sha256.h"
#include "worldbinary.h"

#include <algorithm>
#include <stdexcept>

namespace SkinCook {
namespace fs=std::filesystem;
namespace {
fs::path binary(fs::path file) {
  return file.replace_extension(".bin");
  }

std::string options(const std::string& id,const fs::path& file) {
  const auto hash=BaseImport::sha256File(binary(file));
  // JMP1 binds the resource ID. ResourceCook otherwise shares identical inputs across aliases.
  return id.ends_with(".MMB") ? hash+id : hash;
  }

std::vector<ResourceCook::Input> inputs(const fs::path& dir) {
  const auto files=ModelInputs::catalog(dir);
  std::vector<ResourceCook::Input> list;
  for(const auto& [id,file]:files) {
    if(!id.ends_with(".MDH") && !id.ends_with(".MDM") && !id.ends_with(".MDL") && !id.ends_with(".MMB")) continue;
    if(fs::file_size(binary(file))>SkinArchive::MaxBlock)
      throw std::runtime_error("oversized skin source: "+id);
    const auto hash=options(id,file);
    if(id.ends_with(".MMB")) {
      list.push_back({id,"morph","packed-morph-meshopt-1","JMP1",hash,file,{},{}});
      continue;
      }
    if(!id.ends_with(".MDM"))
      list.push_back({id.ends_with(".MDL") ? id+".rig" : id,"rig","hierarchy-1","JSR1",hash,file,{},{}});
    if(!id.ends_with(".MDH")) {
      ResourceCook::Input skin{id,"skin","packed-skin-1","SKB1",hash,file,{},{}};
      const auto binding=SkinArchive::binding(id);
      if(id.ends_with(".MDL") || files.contains(binding)) skin.dependencies.push_back(binding);
      list.push_back(std::move(skin));
      }
    }
  return list;
  }

ResourceCook::Bytes convert(const ResourceCook::Input& input,std::span<const uint8_t> json,
                            const ResourceCook::Snapshot& snapshot) try {
  ResourceCook::Bytes result;
  if(input.type=="morph") {
    result=MorphBlock::encode(ModelData::readMorph(input.source),input.id);
    }
  else if(input.type=="rig") {
    result=SkinRig::encode(input.id.ends_with(".MDH") ? ModelData::readHierarchy(input.source) :
                                                       ModelData::readModel(input.source).hierarchy);
    }
  else {
    auto mesh=input.id.ends_with(".MDM") ? ModelData::readMesh(input.source) : ModelData::readModel(input.source).mesh;
    if(input.dependencies.empty()) result=SkinBlock::encode(mesh,{},MaxSkeletalNodes);
    else {
      auto rig=SkinRig::decode(snapshot.read(input.dependencies.front()));
      result=SkinBlock::encode(mesh,rig.fingerprint,rig.bind.size());
      }
    }
  if(options(input.id,input.source)!=input.options ||
     !std::ranges::equal(gothicglb::readFile(input.source),json))
    throw std::runtime_error("source changed during preparation");
  return result;
  }
catch(const std::exception& e) {
  throw std::runtime_error(input.id+": "+e.what());
  }

void pack(const ResourceCook::Snapshot& snapshot,const fs::path& path,std::string_view fingerprint) {
  std::ofstream out(path,std::ios::binary);
  out.exceptions(std::ios::badbit|std::ios::failbit);
  wcb::ByteWriter index;
  auto append=[&](std::string_view s) { index.out.insert(index.out.end(),s.begin(),s.end()); };
  append(fingerprint);
  for(const auto& [id,r]:snapshot.records) {
    if(r.size>SkinArchive::MaxBlock || id.size()>SkinArchive::MaxIndex)
      throw std::runtime_error("oversized skin: "+id);
    index.u32(uint32_t(id.size()));
    index.u32(uint32_t(r.size));
    append(r.digest);
    append(id);
    if(index.out.size()>SkinArchive::MaxIndex) throw std::runtime_error("oversized skin index");
    auto data=snapshot.read(id);
    out.write(reinterpret_cast<const char*>(data.data()),std::streamsize(data.size()));
    }
  const auto size=uint32_t(index.out.size());
  append(Sha256::hash({reinterpret_cast<const char*>(index.out.data()),size}));
  index.u32(size);
  append(SkinArchive::Magic);
  out.write(reinterpret_cast<const char*>(index.out.data()),std::streamsize(index.out.size()));
  out.close();
  }
}

void prepare(const fs::path& base,std::string_view fingerprint,bool verifyPayload) {
  const auto current=BaseStore::skinPath(fingerprint);
  BaseStore::prepareSkins(fingerprint,
    [&](const auto& file) {
      SkinArchive archive(file,fingerprint);
      if(verifyPayload || file!=current) archive.verify();
      },
    [&](const auto& file) {
      ResourceCook::build(BaseStore::cacheRoot()/"resource-cook"/"skins","base",
                          inputs(base/"content"/"models"),convert,
                          [&](const auto& snapshot) { pack(snapshot,file,fingerprint); });
      });
  }

void selfTest(const fs::path& dir) {
  const auto base=dir/"skin-base";
  const auto models=base/"content"/"models";
  fs::create_directories(models);
  const std::string files=R"({"format":"gothic-models","version":1,"files":{
    "H.MDH":"h.json","H.MDM":"m.json","A.MMB":"a.json","B.MMB":"a.json"}})";
  gothicglb::writeFile(models/"models.json",files.data(),files.size());
  asset::ModelHierarchy hierarchy{};
  auto& node=hierarchy.nodes.emplace_back();
  node.name="ROOT";
  node.parent_index=-1;
  for(unsigned i=0;i<4;++i) node.transform[i][i]=1.f;
  ModelData::writeHierarchy(hierarchy,models/"h.json");
  ModelData::writeMesh({},models/"m.json");
  asset::MorphMesh source{};
  source.name="OBJECT";
  source.mesh.positions={{0,0,0},{1,0,0},{0,1,0}};
  source.mesh.bbox.max={1,1,0};
  source.morph_positions=source.mesh.positions;
  auto& sub=source.mesh.sub_meshes.emplace_back();
  sub.wedges={{{0,0,1},{0,0},0},{{0,0,1},{1,0},1},{{0,0,1},{0,1},2}};
  sub.triangles.push_back({{0,1,2}});
  auto& channel=source.animations.emplace_back();
  channel.name="MOVE";
  channel.frame_count=2;
  channel.speed=0.01f;
  channel.duration=200;
  channel.vertices={1};
  channel.samples={{0,0,0},{0,0,1}};
  ModelData::writeMorph(source,models/"a.json");
  const auto key=BaseImport::sha256("skin fixture");
  const auto file=BaseStore::skinPath(key);
  prepare(base,key);
  const auto original=gothicglb::readFile(file);
  {
    SkinArchive archive(file,key);
    std::weak_ptr<const SkinRig::Rig> rig=archive.rig("H.MDH");
    if(rig.expired() || rig.lock()!=archive.rig("H.MDH") ||
       archive.mesh("H.MDM",nullptr).rig!=rig.lock()->fingerprint)
      throw std::runtime_error("skin archive rig binding failed");
    for(auto id:{"A.MMB","B.MMB"}) {
      const auto data=archive.morph(id);
      if(data.channels.size()!=1 || data.channels[0].name!="MOVE" ||
         data.samples.size()!=2 || data.samples[1].z!=1.f || std::ranges::count(data.indices,0)!=1)
        throw std::runtime_error("morph archive channel binding failed");
      }
    archive.reset();
    if(!rig.expired()) throw std::runtime_error("retained skin rig");
  }
  auto damaged=original;
  damaged.at(0)^=1;
  gothicglb::writeFile(file,damaged.data(),damaged.size());
  prepare(base,key);
  if(gothicglb::readFile(file)!=original) throw std::runtime_error("skin archive repair failed");
  }
}
