#include "catalog.h"

#include "baseimport.h"
#include "basemesh.h"
#include "gothicglb.h"
#include "modeldata.h"

#include <algorithm>
#include <set>
#include <zenkit/Stream.hh>

namespace Gothic1 {
namespace {
using Files = std::map<std::string,const zenkit::VfsNode*>;
using Names = std::set<std::string>;
using Links = std::vector<std::string>;
using gothicglb::jsonString;
using std::to_string;

// Match the SDK's folded basename selection. A compiled texture shadows the raw TGA.
void collect(const zenkit::VfsNode& dir, Files& files) {
  for(const auto& child:dir.children())
    if(child.type()==zenkit::VfsNodeType::DIRECTORY)
      collect(child,files);
    else
      files[upper(child.name())]=&child;
  }

bool sameContent(const zenkit::VfsNode* runtime, const zenkit::VfsNode* sdk) {
  if(!runtime || !sdk) return false;
  auto left=runtime->open_read();
  auto right=sdk->open_read();
  if(!left || !right) return false;
  std::byte a[16384], b[16384];
  for(;;) {
    const auto n=left->read(a,sizeof(a));
    if(n!=right->read(b,sizeof(b)) || !std::equal(a,a+n,b)) return false;
    if(n==0) return true;
    }
  }

std::string stem(std::string name) {
  name.erase(0,name.find_last_of("/\\")+1);
  if(auto dot=name.rfind('.');dot!=std::string::npos)
    name.resize(dot);
  return upper(name);
  }

std::string kind(const std::string& name) {
  if(name.ends_with(".MDH")) return "skeleton";
  if(name.ends_with(".MDM")) return "skin";
  if(name.ends_with(".MDL")) return "model";
  if(name.ends_with(".MAN")) return "animation";
  if(name.ends_with(".MSB") || name.ends_with(".MDS")) return "animationScript";
  if(name.ends_with(".MMB")) return "morph";
  return {};
  }

struct Rig {
  uint32_t checksum;
  size_t nodes;
  };

struct Assets {
  Catalog& catalog;
  std::map<std::string,std::string> textures;
  std::map<std::string,Rig> rigs;
  std::map<std::string,std::string> scriptRigs;
  std::map<std::string,Links> scriptEvents;

  void verifySources(Names& meshes, Names& models) {
    // The path-only SDK converters mount VDFs alphabetically. Equal timestamps
    // preserve the first copy, so their own round trip cannot prove runtime parity.
    std::map<std::string,fs::path> archives;
    for(const auto& entry:fs::directory_iterator(catalog.game/"Data"))
      if(entry.is_regular_file() && upper(entry.path().extension().string())==".VDF")
        archives[upper(entry.path().filename().string())]=entry.path();
    zenkit::Vfs sdk;
    for(const auto& archive:archives)
      sdk.mount_disk(archive.second,zenkit::VfsOverwriteBehavior::OLDER);
    const auto mismatch=[&](const std::string& type, const std::string& name, const zenkit::VfsNode* node) {
      if(sameContent(catalog.files.find(name),node)) return false;
      catalog.loss(type,name,"SDK source missing or different from runtime");
      return true;
      };

    // Textures and meshes use the last basename in archive tree traversal.
    Files files;
    collect(sdk.root(),files);
    std::erase_if(textures,[&](const auto& t) { return mismatch("texture",t.second,files[t.second]); });
    std::erase_if(meshes,[&](const auto& n) { return mismatch("mesh",n,files[n]); });

    // Models also include loose files and resolve each basename with Vfs::find.
    for(const auto& entry:fs::directory_iterator(catalog.game))
      if(entry.is_directory() && upper(entry.path().filename().string())=="_WORK") {
        sdk.mkdir("/_work");
        sdk.mount_host(fs::absolute(entry.path()),"/_work",zenkit::VfsOverwriteBehavior::NONE);
        break;
        }
    std::erase_if(models,[&](const auto& n) { return mismatch(kind(n),n,sdk.find(n)); });
    }

  void materials(const std::string& name, const fs::path& path, const asset::StaticMesh& mesh, Links& refs) {
    for(const auto& part:mesh.sub_meshes) {
      auto id=name+"/"+to_string(refs.size());
      Links links;
      std::string fallback;
      if(!part.mat.texture.empty()) {
        auto key=stem(part.mat.texture);
        if(upper(part.mat.texture).ends_with("-C.TEX"))
          key.resize(key.size()-2);
        if(auto it=textures.find(key);it!=textures.end())
          links.push_back("texture:"+it->second);
        else if(catalog.files.find(key+"-C.TEX") || catalog.files.find(key+".TGA"))
          catalog.loss("materialTexture",id,"unverified selected texture: "+part.mat.texture);
        else {
          // Material loads DEFAULT.TGA for a missing nonempty request. Keep
          // that dependency distinct from the original name and its loss.
          if(auto def=textures.find("DEFAULT");def!=textures.end()) {
            links.push_back("texture:"+def->second);
            fallback=",\"fallbackTexture\":"+jsonString(links.back());
            }
          catalog.loss("materialTexture",id,"missing texture: "+part.mat.texture+
                       (links.empty() ? "" : " (runtime fallback "+links.back()+")"));
          }
        }
      catalog.add("material","material:"+id,name,path,links,
                  "{\"name\":"+jsonString(part.mat.name)+",\"texture\":"+jsonString(part.mat.texture)+fallback+"}");
      refs.push_back("material:"+id);
      }
    }

  void materials(const std::string& name, const fs::path& path, const asset::ModelMesh& mesh, Links& refs) {
    for(const auto& skin:mesh.meshes)
      materials(name,path,skin.mesh,refs);
    for(const auto& attachment:mesh.attachments)
      materials(name,path,attachment.second,refs);
    }

  void rig(const std::string& name, const asset::ModelHierarchy& bones) {
    for(size_t i=0;i<bones.nodes.size();++i) {
      auto parent=bones.nodes[i].parent_index;
      for(size_t depth=1;parent!=-1;++depth) {
        require(size_t(parent)<bones.nodes.size() && depth<bones.nodes.size(),"invalid hierarchy parent");
        parent=bones.nodes[size_t(parent)].parent_index;
        }
      }
    require(!bones.nodes.empty(),"empty hierarchy");
    rigs.emplace(name,Rig{bones.checksum,bones.nodes.size()});
    }

  std::string binding(const std::string& name, const asset::ModelAnimation& clip) const {
    // Overlays often share a hierarchy. Prefer the script binding over checksum-only lookup.
    const auto base=name.substr(0,name.find('-'));
    const auto it=scriptRigs.find(base);
    const auto matches=[&](const Rig& r) {
      return r.checksum==clip.checksum &&
             std::all_of(clip.node_indices.begin(),clip.node_indices.end(),[&](auto n) {return n<r.nodes;});
      };
    for(const auto& prefix:{it==scriptRigs.end() ? base : it->second,base})
      for(const auto* ext:{".MDH",".MDL"}) {
        const auto candidate=rigs.find(prefix+ext);
        if(candidate!=rigs.end() && matches(candidate->second))
          return candidate->first;
        }
    std::string found;
    for(const auto& [key,r]:rigs)
      if(matches(r)) {
        if(!found.empty()) return {};
        found=key;
        }
    return found;
    }

  void script(const std::string& name, const fs::path& path, const asset::ModelScript& script, Links& refs,
              const Names& models) {
    const auto prefix=stem(name);
    auto skeleton=stem(script.skeleton.name);
    if(skeleton.empty()) skeleton=prefix;
    scriptRigs[prefix]=skeleton;
    for(auto ext:{".MDH",".MDL"})
      if(rigs.contains(skeleton+ext)) {
        refs.push_back("model:"+skeleton+ext);
        break;
        }
    for(const auto& mesh:script.meshes) {
      const auto target=stem(mesh)+".MDM";
      if(models.contains(target))
        refs.push_back("model:"+target);
      }
    for(size_t i=0;i<script.animations.size();++i) {
      const auto& a=script.animations[i];
      const auto source=name+"/"+to_string(i);
      const auto target=prefix+"-"+upper(a.name)+".MAN";
      Links clip;
      if(models.contains(target)) {
        clip.push_back("model:"+target);
        refs.push_back(clip.front());
        }
      else
        catalog.loss("animationBinding",source,"missing clip: "+target);
      // The payload retains typed arguments and order. The index points to the exact event.
      auto events=[&](const auto& rows,const std::string& field) {
        for(size_t j=0;j<rows.size();++j) {
          const auto key="event:"+source+"/"+field+"/"+to_string(j);
          catalog.add("animationEvent",key,name,path,clip,"{\"frame\":"+to_string(rows[j].frame)+"}");
          refs.push_back(key);
          if(!clip.empty())
            scriptEvents[target].push_back(key);
          }
        };
      events(a.events,"TAG"); events(a.pfx,"PFX"); events(a.pfx_stop,"STOP");
      events(a.sfx,"SFX"); events(a.sfx_ground,"GROUND"); events(a.morph,"MORPH"); events(a.tremors,"TREMOR");
      }
    // A next state may be an alias or resolved by a runtime overlay, not a MAN filename.
    auto transitions=[&](const auto& rows,const std::string& field) {
      for(size_t i=0;i<rows.size();++i) {
        const auto& row=rows[i];
        if(row.next.empty() && field=="ANIMATION") continue;
        const auto key="transition:"+name+"/"+field+"/"+to_string(i);
        catalog.add("transition",key,name,path,{},
                    "{\"from\":"+jsonString(row.name)+",\"next\":"+jsonString(row.next)+"}");
        refs.push_back(key);
        }
      };
    transitions(script.animations,"ANIMATION"); transitions(script.aliases,"ALIAS");
    transitions(script.blends,"BLEND"); transitions(script.combinations,"COMBINE");
    }
  };
}

void models(Catalog& catalog) {
  Files files;
  collect(catalog.files.root(),files);
  Assets index{catalog,{}, {}, {}, {}};
  Names meshes, models;
  for(const auto& [name,node]:files) {
    if(name.ends_with("-C.TEX")) index.textures[name.substr(0,name.size()-6)]=name;
    if(name.ends_with(".TGA")) index.textures.emplace(stem(name),name);
    if(name.ends_with(".MRM")) meshes.insert(name);
    if(!kind(name).empty()) models.insert(name);
    }

  index.verifySources(meshes,models);
  const auto convert=[&](auto converter,const char* dir) {
    const auto path=catalog.root/dir;
    try {
      const auto written=converter(catalog.game,path,false);
      const auto read=converter(catalog.game,path,true);
      if(written!=0 || read!=0)
        throw std::runtime_error("SDK conversion or verification failed");
      }
    catch(const std::exception& e) {
      catalog.loss("category",dir,e.what());
      return false;
      }
    return true;
    };
  const bool verified=convert(BaseImport::convertTextures,"textures");
  convert(BaseImport::convertMeshes,"meshes");
  convert(BaseImport::convertModels,"models");

  for(auto it=index.textures.begin();it!=index.textures.end();) {
    const auto& [key,name]=*it;
    fs::path file;
    for(auto ext:{".dds",".png",".tga"}) {
      auto candidate=fs::path("textures")/(key+ext);
      if(fs::is_regular_file(catalog.root/candidate))
        file=candidate;
      }
    if(!verified || file.empty()) {
      catalog.loss("texture",name,verified ? "missing selected texture" : "unverified texture set");
      it=index.textures.erase(it);
      continue;
      }
    catalog.add("texture","texture:"+name,name,file);
    if(key=="DEFAULT")
      catalog.defaultTexture="texture:"+name;
    ++it;
    }
  for(const auto& name:meshes) {
    const auto file=fs::path("meshes")/(stem(name)+".glb");
    try {
      Links refs;
      index.materials(name,file,readBaseMesh(catalog.root/file),refs);
      catalog.add("mesh","mesh:"+name,name,file,refs);
      }
    catch(const std::exception& e) {
      catalog.loss("mesh",name,e.what());
      }
    }

  // Read skeletons before scripts, then bind clips against their declared/shared rigs.
  for(int phase=0;phase<3;++phase)
    for(const auto& name:models) {
      const auto type=kind(name);
      if(phase!=(type=="animation" ? 2 : type=="animationScript" ? 1 : 0)) continue;
      const auto file=fs::path("models")/(name+".json");
      const auto path=catalog.root/file;
      try {
        Links refs;
        if(type=="skeleton")
          index.rig(name,ModelData::readHierarchy(path));
        else if(type=="skin")
          index.materials(name,file,ModelData::readMesh(path),refs);
        else if(type=="model") {
          const auto model=ModelData::readModel(path);
          index.rig(name,model.hierarchy);
          index.materials(name,file,model.mesh,refs);
          }
        else if(type=="morph") {
          const auto morph=ModelData::readMorph(path);
          index.materials(name,file,morph.mesh,refs);
          for(size_t i=0;i<morph.animations.size();++i) {
            const auto key="morphClip:"+name+"/"+to_string(i);
            catalog.add("morphAnimation",key,name,file,{},"{\"name\":"+jsonString(morph.animations[i].name)+"}");
            refs.push_back(key);
            }
          }
        else if(type=="animationScript")
          index.script(name,file,ModelData::readScript(path),refs,models);
        else {
          const auto clip=ModelData::readAnimation(path);
          const auto rig=index.binding(name,clip);
          if(rig.empty())
            catalog.loss("animationBinding",name,"no unique checksum and track-compatible hierarchy");
          else
            refs.push_back("model:"+rig);
          if(auto it=index.scriptEvents.find(name);it!=index.scriptEvents.end())
            refs.insert(refs.end(),it->second.begin(),it->second.end());
          for(size_t i=0;i<clip.events.size();++i) {
            const auto key="event:"+name+"/"+to_string(i);
            catalog.add("animationEvent",key,name,file,{},"{\"frame\":"+to_string(clip.events[i].frame)+"}");
            refs.push_back(key);
            }
          }
        catalog.add(type,"model:"+name,name,file,refs,
                    "{\"binary\":"+jsonString("models/"+name+".bin")+"}");
        }
      catch(const std::exception& e) {
        catalog.loss(type,name,e.what());
        }
      }
  }
}
