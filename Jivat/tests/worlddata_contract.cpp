#include "import/worldentities.h"
#include "asset/fromzenkit.h"
#include "baseimport.h"
#include "camera.h"
#include <zenkit/World.hh>
#include <zenkit/Vfs.hh>
#include "commandline.h"
#include "gothic.h"
#include "game/gamerules.h"
#include "game/savegameheader.h"
#include "game/physicssave.h"
#include "world/staticobjects.h"
#include "settings.h"
#include "game/definitions/basescripts.h"
#include "outputunits.h"
#include "utils/utf8.h"
#include "resources.h"
#include "sha256.h"
#include "worldbase.h"
#include "worldchunksruntime.h"
#include "world/scenecomponents.h"
#include "world/triggers/pfxcontroller.h"
#include "world/triggers/touchdamage.h"
#include "world/triggers/earthquake.h"
#include "physics/dynamicworld.h"
#include "world/world.h"
#include "world/worldobjects.h"
#include "world/waymatrix.h"
#include "world/entitysimulation.h"
#include "world/triggers/movetrigger.h"
#include "world/triggers/cscamera.h"
#include "world/componentstream.h"
#include "world/worldsoundcomponents.h"
#include "sound/soundfx.h"
#include "worldchunk_fixtures.h"
#include "world/objects/interactive.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "game/definitions/nativebasecatalog.h"
#include "game/gamesession.h"
#include "game/worldstatestorage.h"
#include "game/slotpublication.h"
#include "gothicglb.h"
#include "game/serialize.h"
#include "gamemusic.h"
#include "graphics/mesh/protomesh.h"
#include "utils/workers.h"

#include <Tempest/MemReader>
#include <Tempest/MemWriter>
#include <Tempest/Pixmap>
#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <map>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <typeinfo>
#ifdef __APPLE__
#include <malloc/malloc.h>
#endif

namespace fs = std::filesystem;

struct WorldDataContract {
  static zenkit::Vfs& sourceVfs() {
    static zenkit::Vfs vfs;
    static const bool mounted=[] {
      fs::path work;
      BaseImport::mountRuntime(vfs,fs::path(CommandLine::inst().rootPath()),work);
      return true;
      }();
    (void)mounted;
    return vfs;
    }

  using Rows = std::vector<std::pair<std::string,std::string>>;
  static void require(bool ok, const std::string& message) {
    if(!ok) throw std::runtime_error(message);
    }
  template<class T> static void field(Rows& rows, const std::string& key, const T& value) {
    std::ostringstream text;
    text << std::setprecision(9) << value;
    rows.emplace_back(key,text.str());
    }
  static void vector(Rows& rows, const std::string& key, const Tempest::Vec3& v) {
    field(rows,key+".x",v.x); field(rows,key+".y",v.y); field(rows,key+".z",v.z);
    }
  static void compare(const Rows& a, const Rows& b, const std::string& world) {
    require(a.size()==b.size(),world+": runtime field count "+std::to_string(a.size())+" vs "+std::to_string(b.size()));
    for(size_t i=0;i<a.size();++i)
      require(a[i]==b[i],world+": "+a[i].first+" ZEN="+a[i].second+" base="+b[i].second+" ("+b[i].first+")");
    }
  static void writeRows(const fs::path& path, const Rows& rows) {
    std::ofstream out(path);
    for(const auto& [key,value]:rows)
      if(!key.ends_with(".className")) // RTTI names are compiler-specific.
        out<<std::quoted(key)<<' '<<std::quoted(value)<<'\n';
    out.close();
    require(bool(out),"cannot write "+path.string());
    }

  using Type = asset::VirtualObjectType;
  struct Counts {
    size_t read=0,created=0,components=0,metadata=0;
    };
  // The importer test alone relates archive numbers to opaque placement keys.
  struct Census {
    std::map<uint32_t,const SceneComponents::Effect*> effects;
    std::map<uint32_t,const PlacedObject*> runtime;
    std::map<uint32_t,uint32_t> ids;
    std::map<const PlacedObject*,size_t> children;
    size_t matched=0;
    uint32_t source(uint32_t handle) const { return handle==UINT32_MAX ? handle : ids.at(handle); }
    };
  static void tree(Rows& rows, const std::vector<std::shared_ptr<asset::VirtualObject>>& source,
                   Census& census,const std::string& path, std::map<Type,Counts>& counts) {
    size_t index=0;
    for(const auto& src:source) {
      const auto key=path+"/"+std::to_string(index++);
      auto& count=counts[src->type];
      ++count.read;
      const auto part=WorldData::sceneComponent(*src);
      const auto type=src->type;
      const bool metadata=type==Type::zCVobLevelCompo || type==Type::zCCamTrj_KeyFrame ||
          type==Type::zCZoneZFog || type==Type::zCZoneZFogDefault || type==Type::zCZoneVobFarPlane ||
          type==Type::zCZoneVobFarPlaneDefault || type==Type::zCVobLensFlare || type==Type::zCVobScreenFX ||
          type==Type::oCNpc || type==Type::oCCSTrigger || type==Type::zCTriggerUntouch;
      if(part || metadata || type==Type::oCItem || type==Type::zCEarthquake) {
        if(metadata) ++count.metadata;
        else ++count.components;
        if(type==Type::zCVobLight || type==Type::zCCSCamera || type==Type::zCPFXController ||
           type==Type::zCEarthquake || type==Type::oCTouchDamage || (part && std::holds_alternative<WorldEntities::Particle>(*part))) {
          auto it=census.effects.find(src->id);
          require(it!=census.effects.end(),key+": missing scene effect");
          const auto& e=*it->second;
          const auto& m=e.transform;
          // Reapplying a movable parent's pose rounds the inverse and product in world centimetres.
          const float eps=e.parent==UINT32_MAX ? 0.f : 0.02f;
          require(std::abs(m[3][0]-src->position.x)<=eps && std::abs(m[3][1]-src->position.y)<=eps &&
                  std::abs(m[3][2]-src->position.z)<=eps,key+": scene transform changed");
          field(rows,key+".id",census.source(e.id));
          field(rows,key+".parent",census.source(e.parent));
          for(size_t k=0;k<16;++k) field(rows,key+".transform["+std::to_string(k)+"]",m.data()[k]);
          if(type==Type::zCVobLight)
            require(std::holds_alternative<LightGroup::Light>(e.handle),key+": missing light");
          else if(const auto* receiver=std::get_if<SignalReceiver*>(&e.handle)) {
            require((*receiver)->name()==src->vob_name,key+": wrong event target");
            if(type==Type::zCCSCamera) {
              auto* camera=dynamic_cast<CsCamera*>(*receiver);
              require(camera,key+": missing scene camera");
              const auto& cam=dynamic_cast<const asset::VCutsceneCamera&>(*src);
              require(camera->posSpline.size()==cam.trajectory_frames.size() &&
                      camera->targetSpline.size()==cam.target_frames.size(),key+": lost camera keys");
              auto track=[&](const auto& spline,const auto& frames) {
                for(size_t j=0;j<frames.size();++j) {
                  const auto& k=frames[j]->key;
                  const auto& p=k.original_pose[3];
                  require(spline.keyframe[j].time==k.time && spline.keyframe[j].motionType==k.motion_type &&
                          spline.keyframe[j].c[3]==Tempest::Vec3(p[0],p[1],p[2]),key+": camera trajectory changed");
                  }
                };
              track(camera->posSpline,cam.trajectory_frames);
              track(camera->targetSpline,cam.target_frames);
              }
            else if(type==Type::zCPFXController) require(dynamic_cast<PfxController*>(*receiver),key+": controller");
            else if(type==Type::oCTouchDamage) require(dynamic_cast<TouchDamage*>(*receiver),key+": damage");
            else require(type==Type::zCEarthquake && dynamic_cast<Earthquake*>(*receiver),key+": earthquake");
            }
          else require(std::holds_alternative<std::unique_ptr<PfxEmitter>>(e.handle) && e.visual==src->visual->name,
                       key+": particle visual changed");
          }
        tree(rows,src->children,census,key,counts);
        continue;
        }
      require(census.runtime.contains(src->id),key+": missing runtime object");
      const auto& v=*census.runtime.at(src->id);
      ++census.matched;
      ++count.created;
      vob(rows,v,key,census,*src);
      field(rows,key+".sourceName",src->vob_name);
      if(const auto* t=dynamic_cast<const asset::VTrigger*>(src.get()))
        field(rows,key+".target",t->target);
      if(const auto* list=dynamic_cast<const asset::VTriggerList*>(src.get()))
        for(size_t j=0;j<list->targets.size();++j)
          field(rows,key+".target["+std::to_string(j)+"]",list->targets[j].name);
      if(const auto* mob=dynamic_cast<const asset::VInteractiveObject*>(src.get()))
        field(rows,key+".target",mob->target);
      if(const auto* filter=dynamic_cast<const asset::VMessageFilter*>(src.get()))
        field(rows,key+".target",filter->target);
      if(const auto* code=dynamic_cast<const asset::VCodeMaster*>(src.get())) {
        field(rows,key+".target",code->target);
        field(rows,key+".failureTarget",code->failure_target);
        }
      if(const auto* controller=dynamic_cast<const asset::VMoverController*>(src.get()))
        field(rows,key+".target",controller->target);
      if(const auto* start=dynamic_cast<const asset::VTriggerWorldStart*>(src.get()))
        field(rows,key+".target",start->target);
      if(const auto* untouch=dynamic_cast<const asset::VTriggerUntouch*>(src.get()))
        field(rows,key+".target",untouch->target);
      tree(rows,src->children,census,key,counts);
      }
    }
  static void vob(Rows& rows,const PlacedObject& v,const std::string& key,Census& census,const asset::VirtualObject& src) {
    field(rows,key+".className",typeid(v).name()); field(rows,key+".type",int(src.type));
    field(rows,key+".id",census.source(v.handle()));
    PlacedObject::AttachmentSnapshot attachment;
    v.fillAttachmentSnapshot(attachment);
    field(rows,key+".visual",attachment.visual);
    field(rows,key+".parent",census.source(attachment.parentZenId));
    for(size_t i=0;i<16;++i) {
      field(rows,key+".transform["+std::to_string(i)+"]",v.transform().data()[i]);
      field(rows,key+".local["+std::to_string(i)+"]",v.localTransform().data()[i]);
      }
    if(const auto* mob=dynamic_cast<const Interactive*>(&v)) {
      field(rows,key+".name",mob->vobNameStr()); field(rows,key+".state",mob->stateId());
      const auto* mesh=mob->objVisual().protoMesh();
      field(rows,key+".mesh",mesh ? mesh->fname : "");
      }
    if(const auto* trigger=dynamic_cast<const AbstractTrigger*>(&v))
      field(rows,key+".name",trigger->name());
    field(rows,key+".children",census.children[&v]);
    }
  static Rows snapshot(World& world, const WorldData::Source& original) {
    Rows rows;
    auto& obj=world.wobj();
    Census census;
    size_t roots=0;
    for(const auto& entry:original.scene) {
      auto& key=entry->placement.path;
      const auto id=uint32_t(std::stoul(key.substr(key.rfind('/')+1)));
      census.ids.emplace(entry->handle,id);
      }
    for(const auto& p:obj.placedObjects) {
      const auto id=census.source(p->handle());
      require(p->placementKey()==original.scene.at(p->handle())->placement,"wrong runtime placement key");
      require(census.runtime.emplace(id,p.get()).second,"duplicate runtime placement");
      if(p->parent) ++census.children[p->parent]; else ++roots;
      }
    field(rows,"roots",roots);
    field(rows,"statics",obj.objStatic.size());
    field(rows,"interactives",obj.mobsiCount());
    field(rows,"items",obj.itmCount()); field(rows,"npcs",obj.npcCount());
    field(rows,"triggers",obj.triggers.size()); field(rows,"collisionZones",obj.collisionZn.size());
    std::map<Type,Counts> counts;
    std::map<const SignalReceiver*,uint32_t> ids;
    for(const auto& e:obj.scene->effects) {
      auto id=census.source(e.id);
      require(census.effects.emplace(id,&e).second,"duplicate scene effect");
      if(const auto* receiver=std::get_if<SignalReceiver*>(&e.handle)) ids.emplace(*receiver,id);
      }
    tree(rows,original.vobs,census,"vob",counts);
    require(census.matched==obj.placedObjects.size(),"unexpected runtime object");
    field(rows,"sourceObjects",original.scene.size());
    for(auto [type,count]:counts) {
      const auto key="type["+std::to_string(int(type))+"]";
      field(rows,key+".read",count.read);
      field(rows,key+".created",count.created);
      field(rows,key+".components",count.components);
      field(rows,key+".metadata",count.metadata);
      }
    for(size_t i=0;i<obj.triggers.size();++i) {
      const auto key="trigger["+std::to_string(i)+"]";
      const auto* v=dynamic_cast<const PlacedObject*>(obj.triggers[i]);
      field(rows,key+".id",v ? census.source(v->handle()) : ids.at(obj.triggers[i]));
      field(rows,key+".name",obj.triggers[i]->name());
      }
    const auto sources=world.wsound.sourceSnapshot();
    for(size_t i=0;i<sources.size();++i) {
      const auto key="sound["+std::to_string(i)+"]";
      field(rows,key+".name",sources[i].first);
      field(rows,key+".active",sources[i].second);
      }
    for(size_t i=0;i<obj.itmCount();++i) {
      const auto& item=obj.itm(i);
      field(rows,"item["+std::to_string(i)+"].class",item.clsId());
      vector(rows,"item["+std::to_string(i)+"].position",item.position());
      }
    auto& matrix=*world.wmatrix;
    std::map<const WayPoint*,std::string> indices;
    const auto points=[&](const auto& list,const std::string& kind) {
      field(rows,kind+".size",list.size());
      for(size_t i=0;i<list.size();++i) {
        const auto& p=list[i]; const auto key=kind+"["+std::to_string(i)+"]";
        indices.emplace(&p,key);
        field(rows,key+".name",p.name); field(rows,key+".underwater",p.underWater);
        field(rows,key+".free",p.freePoint);
        vector(rows,key+".pos",p.pos); vector(rows,key+".ground",p.groundPos); vector(rows,key+".dir",p.dir);
        }
      };
    points(matrix.wayPoints,"waypoint"); points(matrix.freePoints,"freepoint"); points(matrix.startPoints,"startpoint");
    for(size_t i=0;i<matrix.edges.size();++i) {
      field(rows,"edge["+std::to_string(i)+"].a",matrix.edges[i].a);
      field(rows,"edge["+std::to_string(i)+"].b",matrix.edges[i].b);
      }
    for(size_t i=0;i<matrix.indexPoints.size();++i)
      field(rows,"index["+std::to_string(i)+"]",indices.at(matrix.indexPoints[i]));
    for(const auto& p:matrix.wayPoints)
      for(size_t i=0;i<p.connections().size();++i) {
        const auto key=indices.at(&p)+".connection["+std::to_string(i)+"]";
        field(rows,key+".to",indices.at(p.connections()[i].point));
        field(rows,key+".length",p.connections()[i].len);
        }
    auto bsp=original;
    bsp.bsp.nodes=world.bsp.nodes; bsp.bsp.sectors=world.bsp.sectors;
    bsp.bsp.leaf_node_indices=world.bsp.leaf_node_indices;
    const auto diff=WorldData::compare(original,bsp);
    require(diff.empty(),std::string(world.name())+": runtime BSP: "+diff);
    const auto bounds=original.bsp.nodes.empty() ? original.bbox : original.bsp.nodes.front().bbox;
    const auto nx=size_t(std::ceil(double(bounds.max.x-bounds.min.x)/400.));
    const auto nz=size_t(std::ceil(double(bounds.max.z-bounds.min.z)/400.));
    size_t samples=0,indoor=0;
    for(size_t x=0;x<=nx;++x) for(size_t z=0;z<=nz;++z) for(unsigned h=0;h<3;++h) {
      const asset::Vec3 p{bounds.min.x+(bounds.max.x-bounds.min.x)*float(double(x)/double(std::max(size_t(1),nx))),
                           bounds.min.y+(bounds.max.y-bounds.min.y)*float(h+1)/4.f,
                           bounds.min.z+(bounds.max.z-bounds.min.z)*float(double(z)/double(std::max(size_t(1),nz)))};
      const bool expected=WorldData::isIndoor(original.bsp.mode,original.rooms,p);
      const bool actual=world.isIndoor({p.x,p.y,p.z});
      require(expected==actual,std::string(world.name())+": isIndoor at "+std::to_string(p.x)+","+
              std::to_string(p.y)+","+std::to_string(p.z)+" ZEN="+std::to_string(expected)+" base="+std::to_string(actual));
      ++samples; indoor+=actual;
      }
    const auto key=NavMesh::cacheKey(world.physic()->navigationGeometry(),NavMesh::Params{},std::string(world.name()));
    field(rows,"navmesh.key",key);
    std::printf("%s: runtime %zu roots, %zu static, %zu interactive, %zu items, %zu NPCs, %zu types; %zu points, %zu edges; %zu indoor samples (%zu inside); nav key %llu\n",
                std::string(world.name()).c_str(),roots,obj.objStatic.size(),obj.mobsiCount(),obj.itmCount(),obj.npcCount(),counts.size(),
                matrix.wayPoints.size(),matrix.edges.size(),samples,indoor,static_cast<unsigned long long>(key));
    return rows;
    }
  static rapidjson::Document json(const fs::path& path) {
    std::ifstream in(path); require(bool(in),"cannot read "+path.string());
    const std::string text{std::istreambuf_iterator<char>(in),std::istreambuf_iterator<char>()};
    rapidjson::Document doc; doc.Parse(text.c_str()); require(!doc.HasParseError(),"invalid "+path.string()); return doc;
    }
  static uint64_t zenOpens(const fs::path& census) {
    require(Resources::writeCensus(),"cannot write census");
    const auto doc=json(census);
    uint64_t count=0;
    for(const auto* key:{"replacements","base_misses"})
      for(const auto& row:doc[key].GetArray())
        require(std::string_view(row["name"].GetString())!="DIALOGCAMS.ZEN",
                "world startup requested the auxiliary dialog camera tree");
    for(const auto& file:doc["files"].GetArray())
      if(std::string_view(file["name"].GetString()).ends_with(".ZEN"))
        count+=file["opens"].GetUint64();
    return count;
    }
  static void runtimeSources(const fs::path& census, const fs::path& gothicDir, Gothic& gothic) {
    require(Resources::writeCensus(),"cannot write runtime source census");
    const auto doc=json(census);
    const auto& profile=doc["active_profile"];
    const auto language=Settings::getI("GAME","language");
    require(std::string_view(profile["game"].GetString())==gothic.defaultGameDatFile() &&
            std::string_view(profile["output_units"].GetString())==gothic.defaultOutputUnits() &&
            profile["language"].GetInt()==language,"runtime census active profile differs from Gothic");
    const auto& sources=doc["runtime_sources"];
    require(std::string_view(sources["coverage"].GetString())=="observed_successful_parses" &&
            !sources["complete_corpus"].GetBool(),"runtime census must distinguish observed parses from the declared corpus");
    const auto& programs=doc["runtime_programs"];
    require(std::string_view(programs["coverage"].GetString())=="loaded_base_records" &&
            !programs["complete_corpus"].GetBool(),"runtime native programs must not claim original parses or full corpus coverage");
    require(programs["selections"].Empty() && sources["selections"].Empty(),
            "game launch must use prepared catalogs without opening executable records or original scripts");
    const auto basename=[](const char* path) {
      auto name=fs::path(path).filename().string();
      for(auto& c:name) if(c>='a' && c<='z') c=char(c-'a'+'A');
      return name;
      };
    const auto binName=std::string(gothic.defaultOutputUnits())+".BIN";
    const auto datName=std::string(gothic.defaultOutputUnits())+".DAT";
    for(const auto& row:doc["files"].GetArray()) {
      const std::string_view kind=row["kind"].GetString(),name=row["name"].GetString();
      require(kind!="script","native runtime must add zero original DAT opens");
      require(kind!="cutscene" && name!=basename(binName.c_str()) && name!=basename(datName.c_str()),
              "native runtime must add zero original OU opens");
      }
    const auto& outputUnits=doc["runtime_outputunits"];
    require(std::string_view(outputUnits["coverage"].GetString())=="loaded_base_records" &&
            !outputUnits["complete_corpus"].GetBool(),"runtime native OU must distinguish base reads from full corpus coverage");
    require(!outputUnits["selections"].Empty(),"existing GameSession construction must load native OU");
    const auto relative=[](const fs::path& path) {
      if(path.empty() || path.is_absolute()) return false;
      for(const auto& part:path) if(part=="..") return false;
      return true;
      };
    const auto checkBytes=[](zenkit::Read& reader, const OutputUnits::Source& selected) {
      reader.seek(0,zenkit::Whence::END);
      std::string bytes(reader.tell(),'\0');
      reader.seek(0,zenkit::Whence::BEG);
      require(reader.read(bytes.data(),bytes.size())==bytes.size(),"incomplete imported OU oracle read");
      require(selected.size==bytes.size() && selected.sha256==Sha256::hash(bytes),
              selected.path+": imported OU provenance differs from independent source bytes");
      };
    std::vector<BaseImport::RuntimeArchive> archives;
    std::vector<std::shared_ptr<asset::CutsceneBlock>> blocks;
    for(const auto& row:outputUnits["selections"].GetArray()) {
      const std::string request=row["request"].GetString(),branch=row["branch"].GetString();
      require(std::string_view(row["consumer"].GetString())=="GameScript::loadDialogOU" &&
              (request==binName || request==datName) && row["language"].GetInt()==language,
              request+": native OU consumer/request/language differs");
      const auto& imported=row["imported_source"];
      const fs::path path=imported["path"].GetString();
      require(relative(path),request+": imported OU path must remain installation-relative");
      const OutputUnits::Source* selected=nullptr;
      if(branch=="vfs_find_request" || branch=="vfs_find_basename") {
        std::string_view selectedBranch;
        selected=baseOutputUnitsIndex().findVfs(request,&selectedBranch);
        require(selectedBranch==branch,request+": native OU VFS branch differs from the index");
        const auto& vfs=sourceVfs();
        const auto* node=vfs.resolve(path.generic_string());
        const auto lookup=branch=="vfs_find_basename" ? fs::path(request).filename().string() : request;
        require(node!=nullptr && node==vfs.find(lookup),request+": native OU provenance must retain the selected VFS path");
        }
      else {
        require(branch=="host_ordinary" || branch=="host_localized",request+": unexpected native OU host branch");
        selected=baseOutputUnitsIndex().findHost(path.generic_string());
        }
      require(selected!=nullptr && selected->skipped.empty() &&
              selected->origin==imported["origin"].GetString() && selected->path==path.generic_string() &&
              selected->size==imported["size"].GetUint64() && selected->sha256==imported["sha256"].GetString(),
              request+": imported OU identity differs from the index");
      require(selected->archive.empty() ? imported["archive"].IsNull() :
              imported["archive"].IsString() && selected->archive==imported["archive"].GetString(),
              request+": imported OU archive differs from the index");
      const auto file=baseOutputUnitsIndex().path(*selected);
      std::ifstream native(file,std::ios::binary);
      require(bool(native),request+": cannot read native OU oracle");
      const std::string nativeBytes{std::istreambuf_iterator<char>(native),std::istreambuf_iterator<char>()};
      const auto digest=Sha256::hash(nativeBytes);
      require(std::string(row["record"]["json"].GetString())=="base/outputunits/"+file.filename().string() &&
              digest==row["record"]["sha256"].GetString() && digest==selected->recordSha256 &&
              baseOutputUnitsIndex().records.at(selected->record)==digest,
              request+": native OU identity differs from actual JSON bytes");
      blocks=OutputUnits::sortedBlocks(OutputUnits::readLibrary(file));
      // Original reads below are independent test oracles, after zero runtime opens were checked.
      if(selected->origin=="host") {
        auto reader=zenkit::Read::from(gothicDir/path);
        require(reader!=nullptr,request+": imported OU host source is missing");
        checkBytes(*reader,*selected);
        }
      else {
        if(archives.empty()) archives=BaseImport::runtimeArchives(gothicDir);
        const auto found=std::find_if(archives.begin(),archives.end(),[&](const auto& archive) {
          return archive.name==selected->archive;
          });
        require(found!=archives.end(),request+": imported OU archive is not an installation source");
        zenkit::Vfs archive;
        archive.mount_disk(found->path);
        const auto* node=archive.resolve(path.generic_string());
        require(node!=nullptr,request+": imported OU path is absent from its archive");
        auto reader=node->open_read();
        checkBytes(*reader,*selected);
        }
      }
    messageBehavior(gothic,blocks);
    std::puts("Runtime census: active profile and prepared OU identities verified; zero executable records or original DAT/OU opens");
    }
  // Fixed mono PCM16 at 1000 Hz; zero frames selects the existing text-duration fallback.
  static std::vector<uint8_t> pcm(uint32_t frames) {
    static constexpr std::array<uint8_t,44> header{
      'R','I','F','F',0,0,0,0,'W','A','V','E','f','m','t',' ',16,0,0,0,1,0,1,0,
      0xE8,0x03,0,0,0xD0,0x07,0,0,2,0,16,0,'d','a','t','a',0,0,0,0};
    std::vector<uint8_t> bytes(header.size()+2*size_t(frames));
    std::copy(header.begin(),header.end(),bytes.begin());
    for(size_t i=0;i<4;++i) {
      bytes[4+i]=uint8_t((36+2*frames)>>(8*i));
      bytes[40+i]=uint8_t((2*frames)>>(8*i));
      }
    return bytes;
    }
  static void messageBehavior(Gothic& gothic, const std::vector<std::shared_ptr<asset::CutsceneBlock>>& blocks) {
    const auto named=std::find_if(blocks.begin(),blocks.end(),[&](const auto& block) {
      const auto selected=OutputUnits::blockByName(blocks,block->name);
      const auto message=OutputUnits::message(*selected);
      return !block->name.empty() && message!=nullptr && !message->text.empty();
      });
    require(named!=blocks.end(),"message behavior needs a named native text line");
    const auto message=OutputUnits::message(*OutputUnits::blockByName(blocks,(*named)->name));
    auto* session=gothic.gameSession();
    require(session!=nullptr && session->rules()!=nullptr,"message behavior needs the existing GameSession");
    auto& script=*session->rules();
    auto oldMessage=std::move(gothic.externalMessageFn);
    auto oldSound=std::move(gothic.externalSoundFn);
    require(script.messageByName((*named)->name)==message->text,"messageByName must retain the native UTF-8 subtitle");
    require(script.messageByName("").empty(),"messageByName must return empty for an empty key");
    size_t soundCalls=0;
    std::string soundRequest;
    gothic.externalSoundFn=[&](std::string_view request,std::vector<uint8_t>& bytes) {
      ++soundCalls; soundRequest=request; bytes=pcm(1000); return true;
      };
    require(script.messageTime("WORLD_CONTRACT_PROBE_WAV")==1000 && soundCalls==1 &&
            soundRequest=="WORLD_CONTRACT_PROBE_WAV.WAV",
            "messageTime must load requested ID.WAV, independently of the OU audio name");
    const std::string externalText="External OU text";
    gothic.externalMessageFn=[&](std::string_view,std::string_view& text,uint32_t& duration) {
      text=externalText; duration=4321; return true;
      };
    require(script.messageByName("WORLD_CONTRACT_PROBE_WAV")==externalText &&
            script.messageTime("WORLD_CONTRACT_PROBE_WAV")==4321 && soundCalls==1,
            "external message text and duration must precede native OU, cached duration and audio loading");
    gothic.externalMessageFn={};
    gothic.externalSoundFn=[&](std::string_view request,std::vector<uint8_t>& bytes) {
      ++soundCalls; soundRequest=request; bytes=pcm(0); return true;
      };
    const auto* constant=baseNativeCatalog()!=nullptr
                             ? NativeBaseCatalog::findConstant(*baseNativeCatalog(),"VIEW_TIME_PER_CHAR")
                             : nullptr;
    const auto* floats=constant ? std::get_if<std::vector<float>>(&constant->values) : nullptr;
    float perChar=(floats!=nullptr && !floats->empty()) ? floats->front() : 550.f;
    if(perChar<=0.f) perChar=550.f;
    const auto expected=std::min(uint32_t(float(GothicText::count(message->text))*perChar),16000u);
    require(script.messageTime((*named)->name)==expected && soundCalls==2 &&
            soundRequest==(*named)->name+".WAV","messageTime must retain capped character-based subtitle duration");
    gothic.externalMessageFn=std::move(oldMessage);
    gothic.externalSoundFn=std::move(oldSound);
    std::puts("OU messages: native byte text, external text/duration priority, requested WAV id and text fallback verified");
    }
  static void write(const fs::path& path, const rapidjson::Document& doc) {
    rapidjson::StringBuffer text; rapidjson::Writer<rapidjson::StringBuffer> writer(text); doc.Accept(writer);
    std::ofstream out(path); out << text.GetString(); require(bool(out),"cannot write "+path.string());
    }
  static void checkRouting(World& world, Rows& rows) {
    // Both triggers must fire in registration order. A source with the same
    // name is a fallback, even if a trigger queues its result for a later tick.
    WorldSound zones(world.gameSession(),world);
    zones.addZone({"default",true},{{-1,-1,-1},{1,1,1}});
    zones.addZone({"first",false},{{0,0,0},{10,10,10}});
    zones.addZone({"second",false},{{5,0,0},{12,10,10}});
    auto* a=zones.zoneAt({0,0,0});
    auto* b=zones.zoneAt({5,0,0});
    require(a && b && a!=b && a!=zones.def.get() && b!=zones.def.get() &&
            zones.zoneAt({12,0,0})==zones.def.get(),"music bounds or default zone");
    zones.currentZone=a;
    require(zones.zoneAt({5,0,0})==a && zones.zoneAt({10,0,0})==b,"overlapping zones or upper bound");
    require(!zones.daytime(gtime(3,59)) && zones.daytime(gtime(4,0)) && zones.daytime(gtime(21,0)) &&
            !zones.daytime(gtime(21,1)),"music day/night boundary");
    const std::string shared="CONTRACT_SHARED", soundOnly="CONTRACT_SOUND";
    for(const auto& name:{shared,soundOnly}) {
      WorldEntities::Sound sound;
      sound.name=name;
      world.sound()->addSound(sound,{});
      }
    const auto sources=world.wsound.sourceSnapshot();
    require(sources.size()>=2,"missing sound fixtures");
    const auto offset=sources.size()-2;
    require(sources[offset].first==shared && sources[offset+1].first==soundOnly,"sound registration order changed");
    for(const auto& name:{"CONTRACT_FIRST","CONTRACT_SECOND"}) {
      auto trigger=std::make_shared<WorldEntities::SceneEntry>();
      trigger->role=WorldEntities::Role::Relay;
      trigger->name=shared;
      trigger->action=std::make_shared<WorldEntities::Action>();
      trigger->action->target=name;
      world.addPlacement(trigger,false);
      }
    const auto pending=world.components().pendingTriggers();
    // The restored mover has a future deadline. Relays post at barrier zero,
    // after existing immediate signals but before any future delivery.
    const size_t first=size_t(std::count_if(pending.begin(),pending.end(),[](const TriggerEvent& event) {
      return event.timeBarrier==0;
      }));
    field(rows,"dispatch.tick",world.tickCount());
    world.execTriggerEvent({shared,"contract",TriggerEvent::T_Trigger});
    const auto events=world.components().pendingTriggers();
    require(events.size()==pending.size()+2 && events[first].target=="CONTRACT_FIRST" &&
            events[first+1].target=="CONTRACT_SECOND","trigger delivery order changed");
    for(size_t i=0;i<pending.size();++i) {
      const auto& after=events[i<first ? i : i+2];
      require(after.target==pending[i].target && after.timeBarrier==pending[i].timeBarrier,
              "relay reordered or replaced an existing event");
      }
    for(size_t i=0;i<2;++i)
      field(rows,"dispatch["+std::to_string(i)+"]",events[first+i].target);
    require(world.wsound.sourceSnapshot()==sources,"matching trigger also activated sound");
    world.execTriggerEvent({soundOnly,"contract",TriggerEvent::T_Trigger});
    const auto active=world.wsound.sourceSnapshot();
    require(!sources[offset].second && !sources[offset+1].second && active.size()==sources.size() &&
            !active[offset].second && active[offset+1].second && world.components().pendingTriggers().size()==events.size(),
            "sound fallback failed");
    field(rows,"dispatch.sharedSound",active[offset].second);
    field(rows,"dispatch.onlySound",active[offset+1].second);
    }

  static void behaviorScenario(const fs::path& profile,int resume) {
    using namespace WorldEntities;
    using WorldChunkFixtures::writeText;
    const auto packages=profile/"packages";
    const auto package=packages/"ruins";
    const auto main=package/"scripts"/"main.luau";
    const std::string type="ruins:rune_lock";
    const WorldEntities::Scene scenes[]={
      {profile/"KEEP",{},{{Key::placed("KEEP","fixture","leaf"),"LAST_RUNE",Handler::Component,type,"defer"}}},
      {profile/"CELLAR",{},{}}
      };
    if(resume<0) {
      fs::create_directories(main.parent_path());
      writeText(package/"mod.json",R"({"id":"ruins","version":"1.0.0","sdk_api":"^4.0","scripts":["scripts/main.luau"]})");
      const std::string script=R"LUA(
components.define("ruins:rune_lock", {
  version = 1,
  config = { code = "231" },
  state = { progress = 0 },
  commands = { open_door = true, after = true },
  placements = {
    ["KEEP/fixture/leaf"] = { code = "312" },
    ["KEEP/fixture/south"] = {},
  },
  events = {
    rune = function(ctx)
      local n = ctx.state.progress + 1
      if string.sub(ctx.config.code, n, n) ~= ctx.value then return end
      world.transaction(function(tx)
        tx:set_field("progress", n)
        if n == #ctx.config.code then tx:open_door() end
      end)
    end,
    defer = function(ctx)
      local value = if ctx.emitter == "switch" then "2" else ctx.value
      world.transaction(function(tx) tx:after("rune", 20, value) end)
    end,
    fault = function(ctx)
      world.transaction(function(tx)
        tx:set_field("progress", 3)
        tx:open_door()
        tx:after("rune", 1, "2")
        if ctx.value == "invalid" then tx:set_field("progress", true) end
        if ctx.value == "nested" then pcall(world.transaction, function() end) end
        if ctx.value == "target" then pcall(function() tx:open_door("other") end) end
      end)
      if ctx.value == "timeout" then while true do end end
      if ctx.value == "error" then error("abort after transaction") end
    end,
  },
})
)LUA";
      auto reject=[&](std::string_view from,std::string_view to) {
        auto invalid=script;
        invalid.replace(invalid.find(from),from.size(),to);
        writeText(main,invalid);
        try { Simulation::newGame("locks",scenes,"KEEP",packages); }
        catch(const std::invalid_argument&) { return; }
        throw std::runtime_error("invalid component accepted: "+std::string(to));
        };
      reject("ruins:rune_lock","foreign:rune_lock");
      reject("version = 1","version = 0");
      reject("KEEP/fixture/south","KEEP/fixture/missing");
      reject("KEEP/fixture/south","KEEP/fixture/lever");
      reject("code = \"312\"","code = true");
      reject("open_door = true","open_other = true");
      auto restricted=script;
      restricted.replace(restricted.find("open_door = true"),16,"open_door = false");
      writeText(main,restricted);
      auto denied=Simulation::newGame("locks",scenes,"KEEP",packages);
      const auto door=denied.placed(Key::placed("KEEP","fixture","leaf"));
      denied.postComponent(door,type,"fault",0,"denied");
      const auto blocked=denied.tick(0);
      require(blocked.size()==1 && blocked.front().error.find("undeclared")!=std::string::npos &&
              std::get<int64_t>(denied.componentState(door,type).at("progress"))==0 &&
              !denied.mechanism(door).use.isLockCracked && denied.tick(1).empty(),"command permission bypass");
      writeText(main,script);
      }
    auto game=resume<0 ? Simulation::newGame("locks",scenes,"KEEP",packages) :
                         Simulation::load(profile,uint32_t(6+resume),"locks",scenes,packages);
    if(resume==0) game.enter("KEEP");
    const auto north=game.placed(Key::placed("KEEP","fixture","leaf"));
    const auto south=game.placed(Key::placed("KEEP","fixture","south"));
    auto progress=[&](EntityId id){ return std::get<int64_t>(game.componentState(id,type).at("progress")); };
    auto send=[&](EntityId id,std::string event,std::string value) {
      game.postComponent(id,type,std::move(event),game.time(),std::move(value));
      auto delivered=game.tick(game.time());
      require(delivered.size()==1 && delivered.front().recipient==id,"wrong component recipient");
      return delivered.front().error;
      };
    if(resume<0) {
      require(send(north,"rune","3").empty() && send(north,"rune","1").empty(),"initial runes failed");
      const auto closed=game.mechanism(north).use;
      for(const auto* fault:{"error","timeout","invalid","nested","target"}) {
        const auto error=send(north,"fault",fault);
        require(!error.empty() && (std::string_view(fault)!="timeout" || error.find("budget")!=std::string::npos),
                "fault accepted: "+std::string(fault)+" "+error);
        const auto& door=game.mechanism(north).use;
        require(progress(north)==2 && door.isLockCracked==closed.isLockCracked &&
                door.state==closed.state && door.pending==closed.pending,
                "partial component commit: "+std::string(fault));
        }
      const auto removed=game.create(Key::placed("KEEP","fixture","leaf"),{});
      require(send(removed,"defer","3").empty(),"timer on clone");
      game.remove(removed);
      game.post("LAST_RUNE","switch",0);
      auto remote=game.tick(0);
      require(remote.size()==1 && remote[0].recipient==north && remote[0].error.empty(),"remote timer rejected");
      game.enter("CELLAR");
      game.save(profile,6);
      try {
        Simulation::load(profile,6,"locks",scenes);
        throw std::logic_error("missing package accepted");
        } catch(const std::runtime_error& e) {
        require(std::string_view(e.what()).find("package/ruins")!=std::string_view::npos,e.what());
        }
      writeText(package/"mod.json",R"({"id":"ruins","version":"1.1.0","sdk_api":"^4.0","scripts":["scripts/main.luau"]})");
      const auto overlay=packages/"paint";
      fs::create_directories(overlay/"content/textures");
      writeText(overlay/"mod.json",R"({"id":"paint","version":"1.0.0","sdk_api":"^4.0"})");
      const auto texture=overlay/"content/textures/wall.dds";
      writeText(texture,"first");
      Simulation::load(profile,6,"locks",scenes,packages);
      writeText(texture,"second");
      Simulation::load(profile,6,"locks",scenes,packages);
      fs::create_directories(overlay/"content/meshes");
      writeText(overlay/"content/meshes/crate.glb","different hull");
      try {
        Simulation::load(profile,6,"locks",scenes,packages);
        throw std::logic_error("collision override accepted");
        } catch(const std::runtime_error& e) {
        require(std::string_view(e.what()).find("gameplay dependency")!=std::string_view::npos,e.what());
        }
      fs::rename(overlay,profile/"disabled-paint");
      Simulation::load(profile,6,"locks",scenes,packages);
      const auto source=WorldChunkFixtures::readText(main);
      auto changed=source;
      changed.replace(changed.find("version = 1"),11,"version = 2");
      writeText(main,changed);
      try {
        Simulation::load(profile,6,"locks",scenes,packages);
        throw std::logic_error("changed inactive schema accepted");
        } catch(const std::runtime_error& e) {
        require(std::string_view(e.what()).find("component schema mismatch")!=std::string_view::npos,e.what());
        }
      writeText(main,source);
      game.enter("KEEP");
      }
    if(resume!=1) {
      require(progress(north)==2 && progress(south)==0 && game.tick(19).empty(),"early delivery or dirty south lock");
      const auto due=game.tick(20);
      require(due.size()==1 && due.front().recipient==north && due.front().error.empty(),"restored rune deadline");
      if(resume<0) game.save(profile,7);
      }
    require(progress(north)==3 && progress(south)==0 && game.mechanism(north).use.state==1 &&
            game.mechanism(north).use.isLockCracked && !game.mechanism(south).use.isLockCracked,"lock state leaked");
    require(game.tick(21).empty() && game.tick(22).size()==1 && game.tick(23).empty(),"duplicate opening");
    require(send(south,"rune","2").empty() && progress(south)==1,"south default combination lost");
    if(resume<0) {
      const auto before=game.componentScriptBytes();
      const auto calls=game.componentCalls();
#ifdef __APPLE__
      malloc_statistics_t start{},end{};
      malloc_zone_statistics(nullptr,&start);
#endif
      for(int i=0;i<10000;++i) game.create(Key::placed("KEEP","fixture","leaf"),{});
      for(unsigned i=0;i<120;++i) require(game.tick(24+i).empty(),"idle delivery");
#ifdef __APPLE__
      malloc_zone_statistics(nullptr,&end);
      std::printf("Idle locks: process heap delta %.1f bytes per clone including door and routes\n",
                  (double(end.size_in_use)-double(start.size_in_use))/10000.);
#endif
      const auto after=game.componentScriptBytes();
      require(calls==game.componentCalls() && before==after && before>0,"idle scripts grew");
      std::printf("Idle locks: 10000 clones, 120 ticks, 0 calls, Luau heap %zu -> %zu bytes\n",before,after);
      }
    std::printf("Behaviors: resume=%d, independent combinations, named timer and one opening passed\n",resume);
    }

  static void mechanismScenario(const fs::path& profile,int resume) {
    using namespace WorldEntities;
    using Stream=ComponentStream;
    const auto key=[](std::string_view id){ return Key::placed("KEEP","fixture",id); };
    const WorldEntities::Scene scenes[]={{profile/"KEEP",{},{}},{profile/"CELLAR",{},{}}};
    if(resume<0) {
      auto manifest=writeWorldChunks(WorldChunkFixtures::selectionMesh(),{"KEEP",1,7},scenes[0].directory);
      std::vector<Placement> rows;
      auto add=[&](std::string_view id,Component value) -> Placement& {
        auto& row=rows.emplace_back();
        row.key=key(id);
        row.components.push_back(std::move(value));
        return row;
        };
      Interaction door;
      door.name="DOOR"; door.target="CLICK"; door.type=Interaction::Door; door.locked=true; door.states=1;
      add("cargo",Pickup{"ITMI_CARGO"}).components.emplace_back(Model{"cargo.mesh"});
      auto& leaf=add("leaf",door);
      leaf.components.emplace_back(Model{"leaf.mesh"});
      leaf.components.emplace_back(Collision{"leaf.shape"});
      door.name="SOUTH";
      add("south",door);
      Interaction lever;
      lever.name="LEVER"; lever.target="ROUTE"; lever.type=Interaction::Switch; lever.states=1;
      add("lever",lever);
      WorldEntities::Signal relay;
      relay.name="ROUTE"; relay.order=2; relay.target="DOOR";
      add("a",relay);
      relay.order=1; relay.target="PLATFORM"; relay.delay=.01f;
      add("z",relay);
      WorldEntities::Signal mover;
      mover.name="PLATFORM"; mover.target="ARRIVED"; mover.type=WorldEntities::Signal::Mover;
      Motion motion;
      motion.speed=1;
      motion.frames={{{0,0,0},{1,0,0,0}},{{100,0,0},{1,0,0,0}},{{300,0,0},{0,0,1,0}}};
      add("platform",mover).components.emplace_back(motion);
      auto& child=add("child",Start{"socket"});
      child.parent=key("platform"); child.world.position={0,0,10};
      WorldEntities::Signal level;
      level.name="STAIRS"; level.type=WorldEntities::Signal::Level; level.destination="CELLAR";
      add("exit",level);
      WorldEntities::Signal lamp;
      lamp.name="CLICK"; add("click",lamp);
      lamp.name="ARRIVED"; add("bell",lamp);
      Catalogue::write(scenes[0].directory/"entities",manifest,std::move(rows));
      manifest=writeWorldChunks(WorldChunkFixtures::selectionMesh(),{"CELLAR",1,7},scenes[1].directory);
      Placement start;
      start.key=Key::placed("CELLAR","fixture","start"); start.components.emplace_back(Start{"entry"});
      Catalogue::write(scenes[1].directory/"entities",manifest,{start});
      }
    auto game=resume<0 ? Simulation::newGame("mechanisms",scenes,"KEEP") :
                         Simulation::load(profile,uint32_t(4+resume),"mechanisms",scenes);
    if(resume==1) {
      require(game.activeWorld()=="CELLAR" && game.tick(201).empty(),"lost level change");
      game.enter("KEEP");
      }
    auto id=[&](std::string_view name){ return game.placed(key(name)); };
    const auto door=id("leaf"), platform=id("platform");
    if(resume<0) {
      const auto placed=id("cargo");
      const auto uid=game.find(placed)->item;
      {
      std::atomic_bool reading=false, stopped=false;
      bool published=false;
      const auto deadline=Stream::Clock::now()+std::chrono::seconds(10);
      Stream reader(game,{4,1024*1024,0},{
        [&](const auto&,const auto&){ published=true; },[](const auto&,Simulation*){}},
        [&](const Catalogue& cat,const Block& block,const std::atomic_bool& stop) {
          reading=true;
          while(!stop && Stream::Clock::now()<deadline) std::this_thread::yield();
          stopped=stop.load();
          return cat.read(block.kind,block.cell); // Deliberately finish the stale read.
          });
      const auto ticket=reader.request(placed,Kind::Model,{Stream::Reason::View});
      reader.pump({UINT64_MAX,0,deadline});
      while(!reading && Stream::Clock::now()<deadline) std::this_thread::yield();
      require(reading && uid && game.takeItem(placed)==uid && !id("cargo"),"pickup during a page read");
      do {
        reader.pump({UINT64_MAX,UINT64_MAX,deadline});
        std::this_thread::yield();
        } while(reader.stats().reading && Stream::Clock::now()<deadline);
      require(stopped && !published && reader.status(ticket)==Stream::Status::Missing,"stale item was published");
      }
      {
      WorldEntities::Scene bound[]={scenes[0],scenes[1]};
      bound[0].triggers.push_back({key("cargo"),"CARGO",Handler::Forward,"CLICK"});
      auto locked=Simulation::newGame("mechanisms",bound,"KEEP");
      const auto carried=locked.takeItem(locked.placed(key("cargo")));
      locked.enter("CELLAR");
      bool refused=false;
      try { locked.dropItem(carried,{}); } catch(const std::invalid_argument&) { refused=true; }
      require(refused,"pickup left its world-local trigger behind");
      locked.enter("KEEP");
      const auto returned=locked.dropItem(carried,{});
      require(locked.find(returned)->item==carried,"failed transfer lost inventory ownership");
      }
      game.save(profile,8);
      game=Simulation::load(profile,8,"mechanisms",scenes);
      Attachment drop;
      drop.local.position.x=13000;
      game.enter("CELLAR");
      const auto moved=game.dropItem(uid,drop);
      game.save(profile,8);
      game=Simulation::load(profile,8,"mechanisms",scenes);
      require(game.find(moved) && game.find(moved)->item==uid && !game.placed(key("cargo")) &&
              game.catalogueFor(key("cargo"))->find(key("cargo")) && game.takeItem(moved)==uid,
              "lost transferred pickup or its catalogue");
      game.enter("KEEP");
      require(!game.placed(key("cargo")),"transfer restored original pickup");
      const auto cargo=game.dropItem(uid,drop);
      require(cargo!=placed && !game.find(placed) && game.find(cargo)->item==uid &&
              game.worldPose(cargo).position.x==13000,"dropped item reused its placement or position");
      game.move(cargo,{platform,"deck",game.find(id("child"))->transform.local});
      require(!game.interact(door,false,30),"locked door opened");
      game.unlock(door);
      bool model=false, body=false;
      Stream stream(game,{4,1024*1024,0},{
        [&](const Stream::Resource& r,const Instance&) {
          require(r.entity==door && game.mechanism(door).use.state==1,"late load reset door");
          (r.kind==Kind::Model ? model : body)=true;
          },
        [&](const Stream::Resource& r,Simulation*){ (r.kind==Kind::Model ? model : body)=false; }});
      const auto view=stream.request(door,Kind::Model,{Stream::Reason::View});
      const auto until=Stream::Clock::now()+std::chrono::seconds(15);
      stream.pump({UINT64_MAX,0,until});
      require(game.interact(id("lever"),false,20) && game.tick(20).empty(),"switch boundary");
      const auto group=game.tick(21);
      require(group.size()==2 && group[0].recipient==id("z") && group[1].recipient==id("a"),"route order");
      require(game.tick(22).size()==1 && !model && !body,"offscreen dispatch");
      game.tick(23);
      const auto click=game.tick(24);
      require(click.size()==1 && click[0].recipient==id("click") && game.tick(25).empty(),"replayed door event");
      auto publish=[&](auto ticket) {
        while(stream.status(ticket)==Stream::Status::Pending && Stream::Clock::now()<until) {
          stream.pump({UINT64_MAX,UINT64_MAX,until});
          std::this_thread::yield();
          }
        require(stream.status(ticket)==Stream::Status::Resident,"door publication");
        };
      publish(view);
      require(model && !body,"camera required collision");
      stream.cancel(view);
      const auto physics=stream.request(door,Kind::Collision,{Stream::Reason::Collision});
      publish(physics);
      require(!model && body,"player required model");
      stream.cancel(physics);
      game.tick(31);
      require(game.tick(32).size()==1,"missing delayed signal");
      game.occupy(door,true);
      require(!game.interact(door,true,100),"closing through occupant");
      game.occupy(door,false);
      game.tick(132);
      require(game.interact(door,true,100),"door would not close");
      game.post("PLATFORM","reverse",182);
      require(game.tick(182).size()==1,"missing reversal");
      game.save(profile,4);
      auto restored=Simulation::load(profile,4,"mechanisms",scenes);
      require(!restored.placed(key("cargo")) && restored.find(cargo) && restored.find(cargo)->item==uid &&
              restored.worldPose(cargo)==game.worldPose(id("child")),"restored cargo lost its moving parent");
      bool rejected=false;
      try { restored.dropItem(uid,drop); } catch(const std::invalid_argument&) { rejected=true; }
      require(rejected,"duplicate item after reload");
      }
    if(resume!=1) {
      require(game.mechanism(door).use.phase(game.time())==.5f && game.mechanism(door).use.isLockCracked,
              "door phase or lock changed");
      const auto& movement=game.mechanism(platform).movement;
      require(movement.frame==2 && movement.frameTime==150 && movement.state==MotionState::Close,
              "reversal changed segment");
      game.post("STAIRS","player",183);
      game.tick(183);
      require(game.activeWorld()=="CELLAR","level transfer not committed");
      if(resume<0) game.save(profile,5);
      game.tick(201);
      game.enter("KEEP");
      }
    const auto pose=game.worldPose(id("child"));
    require(std::abs(game.worldPose(platform).position.x-149.f)<.01f &&
            std::abs(pose.rotation[0].x-.718f)<.01f && std::abs(pose.position.x-149.f)>6.f &&
            game.find(id("child"))->transform.local.position.z==10,"child transform before first frame");
    game.occupy(platform,true);
    game.tick(211);
    require(game.worldPose(id("child"))==pose,"occupied passage moved");
    game.occupy(platform,false);
    game.tick(232);
    require(game.mechanism(door).use.phase(232)==0.f && game.tick(233).size()==1,"door closure event");
    game.tick(360);
    const auto bell=game.tick(361);
    require(bell.size()==1 && bell[0].recipient==id("bell") && game.tick(362).empty() &&
            game.worldPose(id("child")).position==asset::Vec3{0,0,10},"arrival not exactly once");
    std::printf("Mechanisms: resume=%d, door, slots, reversal, child, occupancy and change level passed\n",resume);
    }

  // The write and two resume paths can run in separate processes. The resume
  // paths require only the two staged catalogues and a component slot.
  static void componentScenario(const fs::path& profile, std::span<const uint8_t> current, int resume=-1) {
    using namespace WorldEntities;
    using WorldChunkFixtures::readText;
    using WorldChunkFixtures::writeText;
    const auto key=[](std::string_view world,std::string_view id){ return Key::placed(world,"fixture",id); };
    const auto home=[&](std::string_view id){ return key("HOME",id); };
    const auto slot=[&](int n){ return profile/"world-components"/("slot_"+std::to_string(n)+".wcs"); };
    auto reject=[](auto operation,std::string_view reason) {
      try { operation(); }
      catch(const std::exception& e) {
        require(std::string_view(e.what()).find(reason)!=std::string_view::npos,e.what());
        return;
        }
      throw std::runtime_error("expected rejection: "+std::string(reason));
      };
    mechanismScenario(profile,resume);
    behaviorScenario(profile,resume);
    const bool fresh=resume<0;
    std::array<WorldEntities::Scene,2> scenes;
    const std::array<std::string,2> names={"HOME","AWAY"};
    const std::array<std::string,8> objects={"start","old","a","z","shared","only","first","second"};
    for(size_t i=0;i<names.size();++i) {
      const auto& name=names[i];
      auto& scene=scenes[i];
      scene.directory=profile/name;
      scene.onStart="BOOT";
      scene.triggers={
        {key(name,"start"),"BOOT",Handler::ToggleLight,{}},
        {key(name,"z"),"CONTRACT_SHARED",Handler::Forward,"CONTRACT_FIRST"},
        {key(name,"a"),"CONTRACT_SHARED",Handler::Forward,"CONTRACT_SECOND"},
        {key(name,"start"),"CONTRACT_PENDING",Handler::ToggleLight,{}},
        };
      if(!fresh) continue;
      const auto manifest=writeWorldChunks(WorldChunkFixtures::selectionMesh(),{name,1,7},scene.directory);
      std::vector<Placement> rows;
      for(const auto& id:objects) {
        auto& row=rows.emplace_back();
        row.key=key(name,id);
        if(id=="start" || id=="old" || id=="a" || id=="z") {
          WorldEntities::Light light;
          light.enabled=false;
          row.components.emplace_back(std::move(light));
          }
        else {
          WorldEntities::Sound sound;
          sound.clip=name+".wav";
          sound.name=id=="shared" ? "CONTRACT_SHARED" : id=="only" ? "CONTRACT_SOUND" :
                     id=="first" ? "CONTRACT_FIRST" : "CONTRACT_SECOND";
          row.components.emplace_back(std::move(sound));
          }
        }
      Catalogue::write(scene.directory/"entities",manifest,std::move(rows));
      }
    const auto quick=profile/"save_slot_0.sav", regular=profile/"save_slot_1.sav";
    std::string originalSlot;
    if(fresh) {
      // Both scenes have the same cell, source name and row order.
      using Stream=ComponentStream;
      const auto local=home("shared"), remote=key("AWAY","shared");
      modkit::IdGenerator ids;
      auto attach=[&](Serialize* saved) {
        Simulation joined("HOME");
        joined.openCatalogue(scenes[0].directory);
        const auto& dir=scenes[1].directory;
        joined.attachNeighbour("AWAY",std::make_shared<Catalogue>(Catalogue::open(dir/"entities",readWorldChunkManifest(dir))));
        joined.registerSound(local,{});
        joined.registerSound(remote,{{1000,0,0}});
        joined.bindSession(nullptr,saved,[&](const Key&,EntityId old){ return old ? old : ids.allocEntity(); },{});
        return joined;
        };
      auto joined=attach(nullptr);
      const auto a=joined.placed(local), b=joined.placed(remote);
      require(a!=b && joined.activateSound("AWAY/CONTRACT_SHARED"),"missing regional sound");
      std::vector<uint8_t> bytes;
      constexpr std::string_view marker="region checksum fixture";
      {
      Tempest::MemWriter writer(bytes);
      Serialize out(writer);
      joined.saveSession(out);
      out.setEntry("checksum");
      out.writeBytes(marker.data(),marker.size());
      }
      {
      Tempest::MemReader reader(bytes);
      Serialize in(reader);
      joined=attach(&in);
      }
      const auto payload=std::search(bytes.begin(),bytes.end(),marker.begin(),marker.end());
      require(payload!=bytes.end(),"missing uncompressed checksum fixture");
      *payload^=1;
      reject([&]{
        Tempest::MemReader reader(bytes);
        Serialize in(reader);
        in.setEntry("checksum");
        },"corrupt game archive entry: checksum");
      require(joined.placed(local)==a && joined.placed(remote)==b && !joined.find(a)->sound.value() &&
              joined.find(b)->sound.value(),"regional sound identity or activation lost");
      std::map<Key,std::string> clips;
      Stream stream(joined,{4,1024*1024,0},{
        [&](const Stream::Resource& r,const Instance& i){ clips[i.prototype]=std::get<WorldEntities::Sound>(*r.data).clip; },
        [](const auto&,Simulation*){}});
      stream.request(a,Kind::Sound,{Stream::Reason::Listener});
      stream.request(b,Kind::Sound,{Stream::Reason::Listener});
      const auto deadline=Stream::Clock::now()+std::chrono::seconds(10);
      while(clips.size()<2 && Stream::Clock::now()<deadline) {
        stream.pump({UINT64_MAX,UINT64_MAX,deadline});
        std::this_thread::yield();
        }
      require(clips[local]=="HOME.wav" && clips[remote]=="AWAY.wav","regional sound block collision");
      }
    if(fresh) {
      require(!current.empty(),"missing game save");
      std::vector<uint8_t> old;
      {
      Tempest::MemWriter writer(old);
      Serialize out(writer);
      SaveGameHeader header;
      header.version=60;
      out.setEntry("header");
      out.write(header);
      }
      originalSlot.assign(reinterpret_cast<const char*>(old.data()),old.size());
      writeText(quick,originalSlot);
      writeText(regular,originalSlot);
      for(const auto& oldSlot:{quick,regular})
        reject([&]{ SaveGameHeader::requireWritable(oldSlot.string(),nullptr); },"Unsupported save version 60");
      const std::string bytes(reinterpret_cast<const char*>(current.data()),current.size());
      for(auto n:{0u,1u}) {
        const auto path=profile/SaveArchive::slotPath(n);
        SaveGameHeader::requireWritable(path.string(),&baseStockProfile());
        writeText(path,bytes);
        SaveGameHeader::requireWritable(path.string(),&baseStockProfile());
        reject([&]{ SaveGameHeader::requireWritable(path.string(),nullptr); },"different Gothic II edition");
        }
      reject([&]{ Simulation::load(profile,0,"edition",scenes); },"cannot open");
      }
    auto game=fresh ? Simulation::newGame("edition",scenes,"HOME") :
                      Simulation::load(profile,uint32_t(resume),"edition",scenes);
    const auto original=game.placed(home("start"));
    const EntityId made{objects.size()*scenes.size()+1};
    const Attachment location{original,"socket",{{0,35,0},asset::Mat3::identity()}};
    const auto child=game.placed(home("only"));
    const Attachment attached{made,"top",{{3,4,5},asset::Mat3::identity()}};
    if(fresh) {
      const auto boot=game.tick(1);
      require(boot.size()==1 && boot[0].event.address=="BOOT" && game.find(original)->light.value(),"missing startup");
      const auto old=game.placed(home("old"));
      game.remove(old);
      require(!game.find(old) && game.create(home("old"),location)==made,"creation must allocate a fresh ID");
      game.setLight(made,true);
      game.move(child,attached);
      reject([&]{ game.move(original,{made,"loop",{}}); },"parent cycle");
      reject([&]{ game.remove(made); },"live children");
      game.remove(game.create(home("old"),{})); // highest ID absent from the slot
      game.post("CONTRACT_SHARED","contract",1001);
      game.post("CONTRACT_SOUND","contract",1001);
      game.post("CONTRACT_PENDING","contract",1001);
      game.enter("AWAY");
      require(game.tick(2).size()==1 && !game.find(made),"world isolation failed");
      game.post("CONTRACT_PENDING","away",1000);
      game.enter("HOME");
      require(game.tick(1000).empty(),"early delivery or repeated startup");
      game.save(profile,0);
      auto restored=Simulation::load(profile,0,"edition",scenes);
      require(restored.placed(home("start"))==original && restored.placed(home("only"))==child &&
              !restored.find(old),"reload reassigned a surviving or removed placement");
      }
    require(game.activeWorld()=="HOME" && !game.placed(home("old")) && game.find(made) &&
            game.find(made)->created && game.find(made)->transform==location && game.find(made)->light.value() &&
            game.find(child) && game.find(child)->transform==attached &&
            game.worldPose(child)==WorldEntities::Pose{{3,39,5},asset::Mat3::identity()},"lost placement changes");
    if(resume!=1) {
      require(game.time()==1000 && game.find(original)->light.value(),"wrong pre-delivery state");
      const auto got=game.tick(1001);
      require(got.size()==4 && got[0].recipient==game.placed(home("z")) && got[1].recipient==game.placed(home("a")) &&
              got[0].event==got[1].event && got[0].event.sequence==2 &&
              got[2].recipient==game.placed(home("only")) && got[2].event.sequence==3 &&
              got[3].recipient==original && got[3].event==WorldEntities::Event{"CONTRACT_PENDING","contract",1001,4},
              "same-deadline order, emitter or trigger group changed");
      if(fresh) {
        game.save(profile,1);
        // Preserve the two continuation slots while exercising replacement.
        game.save(profile,10);
        auto directory=slot(10);
        directory+=".regions";
        std::map<fs::path,fs::file_time_type> times;
        for(const auto& entry:fs::directory_iterator(directory)) {
          fs::last_write_time(entry.path(),entry.last_write_time()-std::chrono::hours(1));
          times.emplace(entry.path(),fs::last_write_time(entry.path()));
          }
        require(times.size()==2,"expected two world blocks");
        game.save(profile,10);
        for(const auto& [path,time]:times)
          require(fs::last_write_time(path)==time,"unchanged block rewritten");
        auto alt=Simulation::load(profile,10,"edition",scenes);
        alt.setLight(original,true);
        alt.save(profile,10);
        size_t reused=0;
        for(const auto& entry:fs::directory_iterator(directory))
          if(times.contains(entry.path()) && times.at(entry.path())==entry.last_write_time()) ++reused;
        require(reused==1 && Simulation::load(profile,10,"edition",scenes).find(original)->light.value(),
                "changed world did not reuse just the inactive block");
        const auto block=fs::directory_iterator(directory)->path();
        auto broken=readText(block);
        broken.back()^=1;
        writeText(block,broken);
        reject([&]{ Simulation::load(profile,10,"edition",scenes); },"block checksum");
        broken.back()^=1;
        writeText(block,broken);
        const auto previous=readText(slot(0));
        {
        SlotPublication writer(slot(0));
        reject([&]{ game.save(profile,0); },"staging path in use");
        }
        require(readText(slot(0))==previous,"failed write changed previous slot");
        reject([&]{ Simulation::load(profile,1,"other edition",scenes); },"different game edition");
        auto changed=scenes;
        std::swap(changed[0].triggers[1],changed[0].triggers[2]);
        reject([&]{ Simulation::load(profile,1,"edition",changed); },"binding mismatch");
        auto outdated=previous;
        outdated[4]=6;
        writeText(slot(9),outdated);
        reject([&]{ Simulation::load(profile,9,"edition",scenes); },"incompatible format");
        auto damaged=previous;
        damaged.back()^=1;
        writeText(slot(9),damaged);
        reject([&]{ Simulation::load(profile,9,"edition",scenes); },"checksum");
        }
      else {
        game.save(profile,3);
        require(readText(slot(3))==readText(slot(1)),"post-delivery snapshot diverged");
        }
      }
    require(game.time()==1001 && !game.find(original)->light.value() &&
            !game.find(game.placed(home("shared")))->sound.value() && game.find(game.placed(home("only")))->sound.value(),
            "sound fallback or post-delivery state changed");
    const auto forwarded=game.tick(1002);
    require(forwarded.size()==2 && forwarded[0].event==WorldEntities::Event{"CONTRACT_FIRST","CONTRACT_SHARED",1001,7} &&
            forwarded[1].event==WorldEntities::Event{"CONTRACT_SECOND","CONTRACT_SHARED",1001,8} &&
            game.tick(1003).empty(),"forwarding order or delivery boundary changed");
    game.enter("AWAY");
    const auto away=game.tick(1004);
    require(away.size()==1 && away[0].event==WorldEntities::Event{"CONTRACT_PENDING","away",1000,6} &&
            !game.find(game.placed(key("AWAY","start")))->light.value() && game.tick(1005).empty(),
            "inactive world event lost or replayed");
    game.enter("HOME");
    require(game.tick(1006).empty() && game.find(made) && game.create(home("old"),{}).raw==made.raw+2,
            "replayed startup or reused deleted dynamic ID");
    if(fresh) {
      game.save(profile,2);
      require(readText(quick)==originalSlot && readText(regular)==originalSlot,"v60 slot overwritten");
      for(auto n:{0u,1u}) {
        const auto bytes=readText(profile/SaveArchive::slotPath(n));
        require(bytes.size()==current.size() && std::memcmp(bytes.data(),current.data(),bytes.size())==0,
                "component snapshot changed a game save");
        }
      }
    else {
      game.save(profile,3);
      require(readText(slot(2))==readText(slot(3)),"continuation differs from uninterrupted session");
      }
    std::printf("Component state: %s, two worlds, exact deliveries and identity passed\n",
                fresh ? "continuous" : resume==0 ? "resume before" : "resume after");
    }

  static void checkMoverItem(Gothic& gothic, Rows& rows, const fs::path& profile) {
    auto handle=[](const World& world,std::string_view key) {
      for(const auto& obj:world.wobj().placedObjects)
        if(obj->placementKey().path==key) return obj->handle();
      for(const auto& source:world.wobj().placedItems)
        if(source.placement==key) return source.zenId;
      throw std::runtime_error("Missing placement "+std::string(key));
      };
    auto item=[&](World& world) -> Item& {
      const auto mover=handle(world,"NEWWORLD.ZEN/base_gothic/2838");
      const auto pickup=handle(world,"NEWWORLD.ZEN/base_gothic/2839");
      const auto tree=world.wobj().vobAttachmentSnapshot(mover);
      require(std::count_if(tree.begin(),tree.end(),[&](const auto& v) {
        return v.zenId==pickup && v.parentZenId==mover;
        })==1,"missing item below the troll grave mover");
      Item* found=nullptr;
      for(const auto& source:world.wobj().placedItems)
        if(source.zenId==pickup) {
          require(!found && source.item,"missing or duplicate placed mover item");
          found=source.item;
          }
      require(found!=nullptr,"mover item not in placement catalogue");
      return *found;
      };
    auto platform=[&]() -> MoveTrigger& {
      for(auto* t:gothic.world()->wobj().triggers)
        if(t->name()=="EVT_TROLL_GRAVE_MOVER_01") return dynamic_cast<MoveTrigger&>(*t);
      throw std::runtime_error("missing grave mover");
      };
    auto childPose=[&] {
      for(const auto& child:gothic.world()->wobj().vobAttachmentSnapshot(handle(*gothic.world(),"NEWWORLD.ZEN/base_gothic/2838")))
        if(child.zenId==handle(*gothic.world(),"NEWWORLD.ZEN/base_gothic/2839")) return child.transform;
      throw std::runtime_error("missing rotating child");
      };
    auto same=[](const auto& a,const auto& b) {
      for(size_t i=0;i<16;++i)
        if(std::abs(a.data()[i]-b.data()[i])>0.001f) return false;
      return true;
      };
    if(!profile.empty()) {
      require(gothic.world()->staticObjects()!=nullptr,"component profile disabled");
      const auto* pickup=gothic.world()->staticObjects()->pickup({"NEWWORLD.ZEN/base_gothic/2839"});
      require(pickup && !pickup->instance.empty(),"mover item key differs from the imported catalogue");
      auto& mover=platform();
      mover.onTrigger({"EVT_TROLL_GRAVE_MOVER_01","contract",TriggerEvent::T_Trigger});
      mover.tick(1300);
      }
    const auto atSave=childPose();
    auto& before=item(*gothic.world());
    const auto uid=before.uid();
    auto pose=before.transform();
    pose.set(3,1,pose.at(3,1)+35.f);
    before.setObjMatrix(pose);
    vector(rows,"mover.item.saved",before.position());
    modkit::EntityId retired,dropped;
    WorldEntities::Key picked;
    modkit::ItemUid stack;
    Tempest::Vec3 release,velocity;
    if(!profile.empty()) {
      auto& world=*gothic.world();
      for(auto& source:world.wobj().placedItems) {
        if(!source.item || source.item==&before || !source.validation.enabled) continue;
        picked={source.placement};
        retired=source.item->entityId();
        require(world.components().placed(picked)==retired,"pickup behavior is not bound to the native item");
        world.components().postComponent(retired,"pickup:test","later",world.tickCount()+500);
        stack=source.item->uid();
        auto taken=world.takeItem(*source.item);
        require(!world.components().placed(picked) && !world.components().find(retired),"picked up behavior still registered");
        require(taken && !source.item && stack && !taken->entityId() && taken->uid()==stack &&
                !world.findItemByEntityId(retired),"picked up item still registered");
        auto transform=source.origin;
        transform.set(3,0,transform.at(3,0)+13000.f);
        auto* cargo=world.addItemDyn(taken->clsId(),transform,size_t(-1));
        require(cargo && cargo->addSpellImpulse({.2f,.3f,0},nullptr),"dropped item rejected its impulse");
        cargo->setUid(stack);
        dropped=cargo->entityId();
        velocity=cargo->physicsVelocity();
        release=cargo->position();
        require(dropped && dropped!=retired && !cargo->isPlacedItem() && velocity.length()>0 &&
                std::abs(release.x-transform.at(3,0))<.001f,"item failed to change cells");
        break;
        }
      require(dropped.valid(),"missing dynamic pickup fixture");
      }
    const auto deadline=gothic.world()->tickCount()+1000;
    gothic.world()->execTriggerEvent({"CONTRACT_PENDING","contract",deadline,TriggerEvent::T_Trigger});
    if(!profile.empty()) {
      // The visited member survives closing the original device and saving
      // again. Compare the inner archive, independent of outer ZIP timestamps.
      auto writeParked=[](const WorldStateStorage& state,SlotPublication* publication=nullptr) {
        std::vector<uint8_t> slot;
        {
        Tempest::MemWriter writer(slot);
        Serialize out(writer,publication);
        out.setEntry("visited");
        out.write(uint16_t(1),state.name);
        state.save(out);
        out.setEntry("next");
        out.write(uint32_t(42));
        }
        return slot;
        };
      WorldStateStorage reloaded;
      std::vector<uint8_t> expected;
      {
      WorldStateStorage parked(*gothic.world());
      reloaded.name=parked.name;
      const auto slot=writeParked(parked);
      Tempest::MemReader reader(slot);
      Serialize in(reader);
      reloaded.load(in);
      const auto blob=in.readBlob("worlds/"+parked.name+".zip");
      expected.assign(blob.begin(),blob.end());
      }
      const auto slot=writeParked(reloaded);
      Tempest::MemReader reader(slot);
      Serialize in(reader);
      const auto blob=in.readBlob("worlds/"+reloaded.name+".zip");
      require(std::ranges::equal(blob,expected),"parked world changed on resave");

      const auto installed=profile/"installed.sav";
      auto publish=[&] {
        SlotPublication transaction(installed);
        transaction.commit(writeParked(reloaded,&transaction));
        };
      publish();
      const auto blocks=SlotPublication::regions(installed);
      const auto block=fs::directory_iterator(blocks)->path();
      fs::last_write_time(block,fs::last_write_time(block)-std::chrono::hours(1));
      const auto stamp=fs::last_write_time(block);
      publish();
      require(fs::last_write_time(block)==stamp,"unchanged RPG block rewritten");
      const auto manifest=gothicglb::readFile(installed);
      {
      SlotPublication interrupted(installed);
      interrupted.put(std::vector<uint8_t>{1,2,3});
      }
      require(gothicglb::readFile(installed)==manifest,"interrupted save replaced RPG manifest");
      Tempest::MemReader source(manifest);
      Serialize local(source,installed.string());
      local.setEntry("visited");
      RegionalSave::checkBlocks(local,true);
      require(!local.entrySize(("worlds/"+reloaded.name+".zip").c_str()),"installed slot embeds parked data");
      WorldStateStorage restored;
      restored.name=reloaded.name;
      restored.load(local);
      const auto portable=writeParked(restored);
      Tempest::MemReader standalone(portable);
      Serialize exported(standalone);
      require(std::ranges::equal(exported.readBlob("worlds/"+reloaded.name+".zip"),expected),
              "regional restore lost the original world");
      auto stale=installed;
      stale+=".tmp";
      fs::create_directory(stale);
      std::ofstream(stale/"slot")<<"interrupted";
      publish();
      require(std::distance(fs::directory_iterator(blocks),fs::directory_iterator{})==1,
              "uncommitted block survived cleanup");
      {
      std::ofstream corrupt(block,std::ios::binary|std::ios::app);
      corrupt.put('!');
      }
      bool refused=false;
      local.setEntry("visited");
      try { RegionalSave::checkBlocks(local,true); } catch(const std::runtime_error&) { refused=true; }
      require(refused,"corrupt RPG block passed preflight");

      // A stored member over the compression threshold detects accidental
      // recompression. Force ZIP64 separately without a 65k-entry fixture.
      const auto path="worlds/"+reloaded.name+".zip";
      const auto length=uint32_t(expected.size());
      expected.insert(expected.begin(),sizeof(length),0);
      std::memcpy(expected.data(),&length,sizeof(length));
      for(const bool large:{false,true}) {
        mz_zip_archive zip{};
        void* raw=nullptr;
        size_t size=0;
        require(mz_zip_writer_init_heap_v2(&zip,0,0,large ? MZ_ZIP_FLAG_WRITE_ZIP64 : 0) &&
                mz_zip_writer_add_mem(&zip,path.c_str(),expected.data(),expected.size(),MZ_NO_COMPRESSION) &&
                mz_zip_writer_finalize_heap_archive(&zip,&raw,&size),"cannot make parked ZIP fixture");
        mz_zip_writer_end(&zip);
        std::unique_ptr<void,decltype(&mz_free)> owner(raw,mz_free);
        Tempest::MemReader src(static_cast<const uint8_t*>(raw),size);
        Serialize input(src);
        reloaded.load(input);
        const auto copied=writeParked(reloaded);
        Tempest::MemReader dst(copied);
        Serialize output(dst);
        require(std::ranges::equal(output.readBlob(path),blob) && output.setEntry("next"),"parked slot lost its payload");
        if(!large) require(copied.size()>=expected.size(),"stored world was recompressed");
        }
      std::vector<uint8_t> invalid;
      {
      Tempest::MemWriter writer(invalid);
      Serialize out(writer);
      out.setEntry("worlds/ADDONWORLD.ZEN.zip");
      out.write(std::vector<uint8_t>{1,2,3});
      }
      Tempest::MemReader bad(invalid);
      Serialize damaged(bad);
      WorldStateStorage other;
      other.name="ADDONWORLD.ZEN";
      bool rejected=false;
      try { other.load(damaged); } catch(const std::runtime_error&) { rejected=true; }
      require(rejected && other.isEmpty(),"invalid inner archive accepted");
      }
    std::vector<uint8_t> bytes;
    {
    Tempest::MemWriter writer(bytes);
    Serialize save(writer);
    gothic.gameSession()->save(save,"mover child",Tempest::Pixmap());
    }
    auto continued=atSave;
    if(!profile.empty()) {
      platform().tick(700);
      continued=childPose();
      require(!same(atSave,continued),"stationary grave mover");
      componentScenario(profile,bytes);
      }
    gothic.clearGame().reset();
    Tempest::MemReader reader(bytes);
    Serialize load(reader);
    gothic.setGame(std::make_unique<GameSession>(load));
    if(!profile.empty()) {
      require(gothic.world()->staticObjects() && same(atSave,childPose()),"wrong first frame of rotating child");
      platform().tick(700);
      require(same(continued,childPose()),"resumed platform diverged");
      const auto* cargo=gothic.world()->findItemByEntityId(dropped);
      require(!gothic.world()->components().placed(picked) && !gothic.world()->components().find(retired),
              "restoring a pickup resurrected its behavior");
      require(!gothic.world()->findItemByEntityId(retired) && cargo && cargo->uid()==stack &&
              !cargo->isPlacedItem() && cargo->isDynamic() && !cargo->physicsSleeping() &&
              (cargo->position()-release).length()<.001f && (cargo->physicsVelocity()-velocity).length()<.01f,
              "restoring a moving pickup lost identity or motion before the first step");
      std::puts("NEWWORLD mover: pickup, drop, velocity, child pose and continued rotation matched across game sessions");
      }
    const auto& after=item(*gothic.world());
    require(uid.valid() && uid==after.uid(),"mover item identity changed on restore");
    require(std::equal(pose.data(),pose.data()+16,after.transform().data()),"mover item pose changed on restore");
    vector(rows,"mover.item.restored",after.position());
    const auto events=gothic.world()->components().pendingTriggers();
    require(std::count_if(events.begin(),events.end(),[&](const TriggerEvent& event) {
      return event.target=="CONTRACT_PENDING" && event.emitter=="contract" &&
             event.type==TriggerEvent::T_Trigger && event.timeBarrier==deadline;
      })==1,"lost or duplicated pending event on restore");
    field(rows,"dispatch.pendingDeadline",deadline);
    }

  // Render the same isolated source on the normal SoundFx path and through
  // component residency. The OpenAL loopback device advances only on render.
  static void soundRoute(const fs::path& root,bool streamed,const fs::path& output) {
    using namespace WorldEntities;
    using Stream=ComponentStream;
    using Owner=WorldSound::Components;
    using Clock=Stream::Clock;
    require(Tempest::SoundDevice::loopbackRate()==48000,"set TEMPEST_AUDIO_LOOPBACK=48000");
    require(fs::create_directories(output),"expected a new audio output directory");
    Resources resources;
    Gothic gothic;
    gothic.setupGlobalScripts();
    Tempest::SoundDevice device;
    device.setListenerDirection({0,0,-1},{0,1,0});
    const auto world=Resources::worldBaseDir("NEWWORLD.ZEN");
    const auto manifest=readWorldChunkManifest(world);
    const auto key=Key::placed(manifest.source.world,"base_gothic","50");
    auto reader=sourceVfs().find(manifest.source.world)->open_read();
    zenkit::World source;
    source.load(reader.get(),zenkit::GameVersion::GOTHIC_2);
    const auto original=WorldData::fromWorld(source,manifest.source,zenkit::GameVersion::GOTHIC_2);
    const asset::VSoundDaytime* day=nullptr;
    auto visit=[&](auto& self,const asset::VirtualObject& v) -> void {
      if(v.id==50 && v.type==asset::VirtualObjectType::zCVobSoundDaytime)
        day=&static_cast<const asset::VSoundDaytime&>(v);
      for(const auto& child:v.children) self(self,*child);
      };
    for(const auto& v:original.vobs) visit(visit,*v);
    require(day && day->initially_playing && day->mode==asset::SoundMode::LOOP,"missing daytime source 50");
    const Tempest::Vec3 origin{day->position.x,day->position.y,day->position.z};
    const auto near=origin+Tempest::Vec3{0,0,1700};
    const auto far=origin+Tempest::Vec3{400000,0,0};
    require(ChunkId::fromPosition(origin.x,origin.z)!=ChunkId::fromPosition(near.x,near.z),"expected a cell seam");
    std::ofstream mix(output/"stereo.s16le",std::ios::binary);
    auto render=[&](unsigned ms,bool record=true) {
      std::vector<int16_t> pcm(size_t(ms)*48*2);
      require(Tempest::SoundDevice::renderLoopback(pcm.data(),pcm.size()/2),"loopback disabled");
      if(record) mix.write(reinterpret_cast<const char*>(pcm.data()),std::streamsize(pcm.size()*2));
      require(bool(mix),"unable to write stereo capture");
      };
    const Stream::Frame frame{1024*1024,1024*1024,Clock::time_point::max()};
    const Stream::Limits limits{512,8*1024*1024,1024*1024};
    auto wait=[&](auto step) {
      const auto end=Clock::now()+std::chrono::seconds(15);
      while(!step()) {
        require(Clock::now()<end,"audio stream timed out");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
      };
    const std::array hours{12,23,12};
    std::srand(73030);
    render(400);
    if(!streamed) {
      for(int hour:hours) {
        device.setListenerPosition(near);
        const auto& name=day->start_time<=float(hour) && float(hour)<day->end_time ? day->sound_name : day->sound_name2;
        auto fx=gothic.loadSoundFx(name);
        require(fx!=nullptr,"no reference effect");
        bool loop=false;
        auto voice=fx->load(device,loop);
        require(!voice.isEmpty(),"no reference sample");
        voice.setPosition(origin);
        voice.setMaxDistance(day->radius);
        voice.play();
        if(day->random_delay_var>0) (void)std::rand();
        render(1300);
        device.setListenerPosition(far);
        voice=Tempest::SoundEffect{};
        render(400);
        }
      std::puts("Audio reference: three native SoundFx starts, 48 kHz stereo");
      return;
      }
    {
    modkit::IdGenerator ids;
    auto attach=[&](Serialize* saved) {
      Simulation game(manifest.source.world);
      game.openCatalogue(world);
      game.registerSound(key,{day->position,day->rotation});
      game.bindSession(nullptr,saved,[&](const Key&,EntityId old) { return old ? old : ids.allocEntity(); },{});
      return game;
      };
    auto game=attach(nullptr);
    const auto id=game.placed(key);
    require(id.valid(),"missing imported source");
    game.soundStarted(id,false,500);
    std::vector<uint8_t> bytes;
    {
    Tempest::MemWriter writer(bytes);
    Serialize out(writer);
    game.saveSession(out);
    }
    {
    Tempest::MemReader reader(bytes);
    Serialize in(reader);
    game=attach(&in);
    }
    require(game.placed(key)==id && !game.find(id)->sound.value() && game.find(id)->soundReadyAt==500,
            "session lost the source identity or restart time");
    game.setSound(id,true);
    game.tickSession(500,[](const TriggerEvent&){ throw std::runtime_error("unexpected signal"); });
    Owner audio(game,device);
    Stream stream(game,limits,audio.owner());
    for(int hour:hours) {
      wait([&]{
        audio.tick(stream,near,gtime(hour,0),frame);
        require(audio.error(id).empty(),audio.error(id));
        return audio.stats().voices==1;
        });
      const auto playing=audio.stats();
      require(playing.pcm>0 && playing.pcm<=16*1024*1024 && playing.prepared==1,"missing PCM or voice");
      render(1300);
      audio.tick(stream,far,gtime(hour,0),frame);
      wait([&]{
        audio.tick(stream,far,gtime(hour,0),frame);
        return !stream.stats().reading && !audio.stats().reading;
        });
      const auto gone=audio.stats();
      require(!gone.pcm && !gone.prepared && !gone.voices && !stream.stats().bytes,"teleport retained audio");
      std::printf("Audio source 50: hour=%d sources=%zu requested=%zu pcm=%zu after=%zu voices=%zu\n",
                  hour,playing.sources,playing.requested,playing.pcm,gone.pcm,gone.voices);
      render(400);
      }
    require(audio.stats().starts==3 && audio.stats().failures==0,"unexpected imported source starts");
    }
    mix.close();
    // An authored world uses the same component fields, with two receivers
    // whose registration order is the reverse of their lexical order.
    using namespace WorldChunkFixtures;
    const auto dir=root/"bells";
    writeWorldChunks(selectionMesh(),{"BELLS",1,7},dir);
    auto json=readText(dir/"world.json");
    json.insert(json.find('{')+1,R"(
      "start_point":[0,0,0],
      "lights":[{"key":"switch","pos":[0,0,0],"range":100}],
      "sounds":[
        {"key":"z","name":"BELL","clip":"test.wav","radius":500,"pos":[6390,0,0],"mode":"loop",
         "alternate":"CARVE","startHour":6,"endHour":21,"enabled":false},
        {"key":"a","name":"BELL","clip":"test.wav","radius":500,"pos":[6390,0,0],"mode":"once","delay":5},
        {"key":"shared","name":"SHARED","clip":"unused.wav","radius":500,"pos":[6390,0,0]}],
    )");
    writeText(dir/"world.json",json);
    writeStandalone(dir,"author",dir/"entities");
    auto placed=[](std::string_view name){ return Key::placed("BELLS","author",name); };
    const WorldEntities::Scene scenes[]={{dir,{},{{placed("switch"),"SHARED",Handler::ToggleLight,{}}}}};
    auto game=Simulation::newGame("sound",scenes,"BELLS");
    const auto z=game.placed(placed("z")),a=game.placed(placed("a")),shared=game.placed(placed("shared"));
    const Tempest::Vec3 close{6410,0,0}, warm{8100,0,0};
    std::vector<std::string> reads;
    const auto ownerThread=std::this_thread::get_id();
    gothic.externalSoundFn=[&](std::string_view name,std::vector<uint8_t>& bytes) {
      require(std::this_thread::get_id()==ownerThread,"provider called off the owner thread");
      reads.emplace_back(name);
      bytes=pcm(name=="carve02.wav" ? 250 : 125);
      return true;
      };
    Owner audio(game,device);
    Stream stream(game,limits,audio.owner());
    auto step=[&](const Tempest::Vec3& listener,int hour=12) {
      audio.tick(stream,listener,gtime(hour,0),frame);
      require(!audio.stats().failures,"sound error: "+audio.error(z)+audio.error(a));
      return audio.stats();
      };
    game.post("SHARED","source",0);
    game.post("BELL","source",0);
    const auto events=game.tick(0);
    require(events.size()==3 && events[0].handler==Handler::ToggleLight && events[1].recipient==z &&
            events[2].recipient==a && !game.find(shared)->sound.value() && !step(far).requested && reads.empty(),
            "sound fallback, order or activation before residency");
    game.save(root,0);
    game=Simulation::load(root,0,"sound",scenes);
    wait([&]{ return step(close).reading; });
    wait([&]{ return !step(far).reading; });
    require(!audio.stats().voices && audio.stats().discarded==1 && !audio.stats().pcm &&
            game.find(z)->sound.value() && game.find(a)->sound.value(),"stale PCM task created a voice");
    wait([&]{ return step(warm).prepared==2; });
    require(!audio.stats().voices && reads.size()==2 && audio.stats().pcm==250,"shared warm-up decoded more than once");
    require(step(close).voices==2 && !game.find(a)->sound.value(),"one-shot activation was not consumed");
    render(250,false);
    require(step(close).voices==1 && audio.stats().starts==3,"loop did not resume or one-shot repeated");
    std::srand(73030);
    const auto selected=std::rand()%2;
    const auto following=std::rand();
    std::srand(73030);
    wait([&]{ return step(close,22).voices==1 && audio.stats().starts==4; });
    require(reads==std::vector<std::string>{"test.wav","test.wav","carve01.wav","carve02.wav"} &&
            std::rand()==following,"variant order or RNG consumption changed");
    render(185,false);
    require(step(close,22).starts==(selected==0 ? 5u : 4u),"wrong script variant duration");
    step(far);
    require(!audio.stats().pcm && !audio.stats().voices,"authored resources retained out of range");
    game.setSound(a,true);
    game.save(root,1);
    game=Simulation::load(root,1,"sound",scenes);
    game.tick(4999);
    wait([&]{ return step(close).prepared==2; });
    require(audio.stats().voices==1,"restored delay fired early");
    game.tick(5000);
    require(step(close).voices==2,"restored delay did not expire");
    auto moved=game.find(z)->transform;
    moved.local.position={100000,0,0};
    game.move(z,moved);
    require(step(close).voices==1 && audio.stats().pcm==250,"moving one source evicted a shared sample");
    game.remove(a);
    step(close);
    require(!audio.stats().voices && !audio.stats().pcm,"removing final source retained PCM");
    gothic.externalSoundFn={};
    std::puts("Authored audio: activation order, delayed read, sharing, loop, day/night, save, return and removal passed");
    }

  static Rows dialogCamera(const Npc& hero) {
    using Tempest::Vec3;
    Camera camera;
    camera.reset(&hero);
    const auto target=hero.position()+Vec3(60,150,0);
    Rows rows;
    auto sample=[&](const std::string& key) {
      const auto pose=camera.saveState();
      vector(rows,key+".origin",pose.origin);
      vector(rows,key+".target",pose.interTarget);
      vector(rows,key+".angles",pose.angles);
      field(rows,key+".focus",camera.dialogFocusDist());
      field(rows,key+".cuts",camera.cuts());
      };
    camera.setMode(Camera::Dialog);
    auto cuts=camera.cuts();
    for(int side:{-1,1}) {
      const auto speaker=target+Vec3(60.f*float(side),2,0);
      camera.setTarget(target);
      camera.setDialogDistance(120);
      camera.setDialogFocus(speaker);
      camera.setSpin(Tempest::PointF(0,45.f*float(side)));
      camera.markCut();
      ++cuts;
      for(int frame=0;frame<3;++frame) {
        camera.tick(16);
        const auto pose=camera.saveState();
        require(camera.cuts()==cuts && std::abs(pose.angles.y-45.f*float(side))<.01f,
                "dialog camera did not cut to the requested side");
        require(camera.isDialog() && pose.interTarget==target &&
                std::abs(camera.dialogFocusDist()-(speaker-pose.origin).length())<.01f,
                "dialog camera lost its target or speaker");
        sample(std::to_string(side)+"."+std::to_string(frame));
        }
      }
    camera.setMode(Camera::Normal);
    camera.tick(16);
    const auto exit=camera.saveState();
    require(!camera.isDialog() && camera.cuts()==cuts+1 &&
            std::abs(camera.dialogFocusDist()-(exit.interTarget-exit.origin).length())<.01f,
            "camera did not resume normal focus on dialog exit");
    sample("exit");
    return rows;
    }

  static void run(const fs::path& root, const fs::path& gothicDir, const fs::path& output) {
    const auto base=root/"base";
    const std::array<std::string,4> worlds={"NEWWORLD","OLDWORLD","ADDONWORLD","DRAGONISLAND"};
    const auto* supplied=std::getenv("JIVAT_BASE");
    require(supplied && *supplied,"JIVAT_BASE must point to a prepared stock runtime base");
    fs::copy(supplied,base,fs::copy_options::recursive);
    const auto reference=root/"archive-reference";
    fs::create_directories(reference/"content");
    for(const auto& entry : fs::directory_iterator(base)) {
      const auto fn = entry.path().filename();
      if(fn == "content")
        continue;
      // The package loader requires scripts to resolve inside the reference mod.
      if(fn == "scripts")
        fs::copy(entry.path(),reference/fn,fs::copy_options::recursive);
      else
        fs::create_symlink(entry.path(),reference/fn);
      }
    for(const auto& entry : fs::directory_iterator(base/"content")) {
      const auto fn = entry.path().filename();
      if(fn == "worlds")
        continue;
      fs::create_symlink(entry.path(), reference/"content"/fn);
      }
    setenv("JIVAT_CONTENT","",1); setenv("JIVAT_TEXTURES","",1);
    setenv("JIVAT_FRACTURE","",1); setenv("JIVAT_PHYSICS_THREADS","0",1);
    Workers::setSerialExecution(true);
    for(const auto& name:worlds) {
      const auto file=name+".ZEN";
      WorldData::Source original;
      Rows expected,expectedCamera;
      for(const bool useBase:{false,true}) {
        // Compare resident and streamed sessions against the same immutable catalogue.
        if(useBase) unsetenv("JIVAT_STREAMING");
        else setenv("JIVAT_STREAMING","0",1);
        setenv("JIVAT_BASE",base.c_str(),1);
        const auto census=root/(name+(useBase ? "-base.json" : "-zen.json"));
        setenv("JIVAT_CENSUS",census.c_str(),1);
        Resources resources;
        Gothic gothic;
        gothic.isNpcInDialogFn=[](const Npc*) { return false; };
        gothic.setupGlobalScripts();
        GameMusic music;
        WorldData::Data loaded;
        asset::WorldMesh loadedMesh;
        const auto manifest=readWorldChunkManifest(base/"content/worlds"/name);
        if(!useBase) {
          auto reader=sourceVfs().find(file)->open_read();
          zenkit::World archive; archive.load(reader.get(),zenkit::GameVersion::GOTHIC_2);
          original=WorldData::fromWorld(archive,manifest.source,zenkit::GameVersion::GOTHIC_2);
          loadedMesh=asset::fromZenKit(archive.world_mesh);
          // Feed the same runtime consumers from an independently decoded archive
          // fixture. There is no archive selection mode in the engine any more.
          const auto dir=reference/"content/worlds"/name;
          writeWorldChunks(loadedMesh,manifest.source,dir);
          WorldData::write(original,dir);
          WorldEntities::Catalogue::write(dir/"entities",readWorldChunkManifest(dir),
              BaseImport::importEntities(original,BaseImport::EntityScope::Supported));
          auto index=json(dir/"world.json");
          const auto sourceIndex=json(base/"content/worlds"/name/"world.json");
          rapidjson::Value archives;
          archives.CopyFrom(sourceIndex["archives"],index.GetAllocator());
          index.AddMember("archives",archives,index.GetAllocator());
          write(dir/"world.json",index);
          resources.automaticBase.path=reference;
          } else {
          loadWorld(loaded,loadedMesh,file);
          require(zenOpens(census)==0,file+": base loader opened ZEN");
          auto restored=WorldData::read(base/"content/worlds"/name);
          const auto diff=WorldData::compare(original,restored);
          require(diff.empty(),file+": "+diff);
          auto reader=sourceVfs().find(file)->open_read(); zenkit::World zen;
          zen.load(reader.get(),zenkit::GameVersion::GOTHIC_2);
          const auto meshDiff=compareWorldMeshes(canonicalWorldMesh(asset::fromZenKit(zen.world_mesh)),canonicalWorldMesh(loadedMesh));
          require(meshDiff.empty(),file+": mesh "+meshDiff);
          }
        const auto before=zenOpens(census);
        gothic.setGame(std::make_unique<GameSession>(file));
        if(useBase)
          require(zenOpens(census)==before,file+": base GameSession opened ZEN");
        if(name==worlds.front() && useBase)
          runtimeSources(census,gothicDir,gothic);
        auto actual=snapshot(*gothic.world(),original);
        if(name==worlds.front()) {
          auto camera=dialogCamera(*gothic.world()->player());
          if(useBase) {
            compare(expectedCamera,camera,"dialog camera");
            if(!output.empty()) writeRows(output/"dialog-camera.txt",camera);
            } else expectedCamera=std::move(camera);
          const auto profile=(output.empty() ? root : output)/"component-profile";
          checkMoverItem(gothic,actual,useBase ? profile : fs::path{});
          if(!useBase) {
            // Bind a stock pickup in the next session without changing the
            // imported package or its file manifest.
            for(const auto& item:gothic.world()->wobj().placedItems) {
              if(!item.item || !item.validation.enabled || item.placement=="NEWWORLD.ZEN/base_gothic/2839") continue;
              const auto mod=root/"mods"/"pickup";
              fs::create_directories(mod/"scripts");
              WorldChunkFixtures::writeText(mod/"mod.json",
                  R"({"id":"pickup","version":"1.0.0","sdk_api":"^4.0","scripts":["scripts/main.luau"]})");
              WorldChunkFixtures::writeText(mod/"scripts/main.luau",
                  "components.define(\"pickup:test\", {version=1, placements={[\""+item.placement+
                  "\"]={}}, state={hits=0}, events={later=function(ctx) end}})");
              break;
              }
            }
          if(useBase && output.empty()) {
            componentScenario(profile,{},0);
            componentScenario(profile,{},1);
            }
          checkRouting(*gothic.world(),actual);
          }
        if(useBase) {
          compare(expected,actual,file);
          if(!output.empty())
            writeRows(output/(name+".txt"),actual);
          } else expected=std::move(actual);
        gothic.clearGame().reset();
        }
      std::printf("%s: complete headless World / SceneComponents / WorldObjects / WayMatrix equal (%zu fields); 0 engine ZEN opens with base\n",file.c_str(),expected.size());
      }
    // The actual selection function must reject a mismatched archive size,
    // and accept complete vob/waynet files from content ahead of the base.
    setenv("JIVAT_BASE",base.c_str(),1);
    setenv("JIVAT_CENSUS","",1);
    {
    Resources resources; Gothic gothic;
    const auto dir=base/"content/worlds/NEWWORLD";
    auto index=json(dir/"world.json");
    {
    using namespace WorldEntities;
    const auto manifest=readWorldChunkManifest(dir);
    require(manifest.physicsStreaming,"stock streaming eligibility missing");
    const auto ground=std::find_if(manifest.materials.begin(),manifest.materials.end(),[](const auto& m) {
      return m.landscapeClass==LandscapeBlend::Class::Ground;
      });
    require(ground!=manifest.materials.end(),"no prepared ground materials");
    auto replacement=*ground;
    replacement.texture="replacement.tga";
    replacement.landscapeClass=LandscapeBlend::Class::None;
    replacement.landscapeTileCm=0;
    replacement=manifest.withLandscapeHints(replacement);
    require(replacement.texture=="replacement.tga" && replacement.landscapeClass==ground->landscapeClass &&
            replacement.landscapeTileCm==ground->landscapeTileCm,"texture rename changed landscape projection");
    const auto original=readMechanisms(Catalogue::open(dir/"entities",manifest),manifest);
    std::vector<Placement> renamed;
    for(const auto id:{20435,20437,20439,20441,25774}) {
      auto& row=renamed.emplace_back();
      row.key=Key::placed(manifest.source.world,"base_gothic",std::to_string(id));
      const auto& boat=original.at(row.key);
      auto signal=boat.signal.value();
      signal.name="COPY_"+std::to_string(id);
      row.components={signal,static_cast<const Motion&>(boat.motion.value())};
      }
    auto control=renamed.front();
    control.key=Key::placed(manifest.source.world,"fixture","control");
    std::get<WorldEntities::Signal>(control.components.front()).name="NW_HARBOUR_BOAT_CONTROL";
    renamed.push_back(control);
    Catalogue::write(root/"copies",manifest,std::move(renamed));
    const auto copies=readMechanisms(Catalogue::open(root/"copies",manifest),manifest);
    for(const auto& [key,copy]:copies) {
      auto expected=copy.motion.value();
      const bool boat=key!=control.key;
      expected.prepare(expected.speed*(boat ? 7.f : expected.speed<.006f ? 300.f : 1.f));
      const auto& actual=copy.motion.value();
      require(!expected.durations.empty() && actual.durations==expected.durations,"wrong prepared period");
      if(!boat) continue;
      const auto& source=original.at(key).motion.value();
      require(source.durations==actual.durations,"rename changed boat period");
      MotionState sample;
      sample.state=MotionState::Loop;
      for(sample.frame=0;sample.frame<actual.frames.size();++sample.frame) {
        sample.frameTime=actual.durations[sample.frame]/2;
        const auto a=sample.localTransform(source), b=sample.localTransform(actual);
        require(std::equal(a.data(),a.data()+16,b.data()),"rename changed boat trajectory");
        }
      }
    WorldEntities::Track mixed;
    mixed.speed=.01f;
    mixed.frames={{{0,0,0},{1,0,0,0}},{{.01f,0,0},{0,1,0,0}},{{1,0,0},{1,0,0,0}}};
    mixed.prepare(mixed.speed);
    const auto normal=mixed.durations;
    mixed.prepare(mixed.speed*7.f);
    require(mixed.durations[0]<normal[0] && mixed.durations[1]==normal[1] &&
            mixed.durations[2]==normal[2],"rotation rate affected translation");
    }
    const auto size=index["archives"][0]["size"].GetUint64();
    index["archives"][0]["size"].SetUint64(size+1); write(dir/"world.json",index);
    WorldData::Data fallback;
    asset::WorldMesh fallbackMesh;
    bool rejected=false;
    try { loadWorld(fallback,fallbackMesh,"NEWWORLD.ZEN"); }
    catch(const BaseStore::Error&) { rejected=true; }
    require(rejected,"archive size +1 must reject the world");
    index["archives"][0]["size"].SetUint64(size); write(dir/"world.json",index);
    loadWorld(fallback,fallbackMesh,"NEWWORLD.ZEN");
    const auto content=root/"content"; const auto overrides=content/"worlds/NEWWORLD";
    fs::create_directories(overrides);
    auto scene=json(dir/"scene.json");
    scene["placements"][0].AddMember("children",rapidjson::Value(rapidjson::kArrayType),scene.GetAllocator());
    write(overrides/"scene.json",scene);
    rejected=false;
    try { WorldData::read(dir,overrides); }
    catch(const std::runtime_error& e) {
      rejected=std::string_view(e.what()).find("invalid scene placement")!=std::string_view::npos;
      }
    require(rejected,"source tree was accepted in a compiled placement");
    scene["placements"].Clear(); write(overrides/"scene.json",scene);
    auto waynet=json(dir/"waynet.json");
    waynet["waynet"]["edges"].Clear(); write(overrides/"waynet.json",waynet);
    setenv("JIVAT_CONTENT",content.c_str(),1);
    WorldData::Data changed;
    asset::WorldMesh changedMesh;
    loadWorld(changed,changedMesh,"NEWWORLD.ZEN");
    require(changed.scene.empty() && !fallback.scene.empty(),"content scene.json must replace all scene placements");
    require(changed.waynet->edges.empty() && !fallback.waynet->edges.empty(),"content waynet.json must replace the whole base graph");
    const auto zenIndex=json(base/"content/zen/zen.json");
    size_t zenCount=0;
    for(const auto& entry:zenIndex["files"].GetObject()) {
      const auto name=std::string(entry.name.GetString());
      auto source=sourceVfs().find(name)->open_read();
      source->seek(0,zenkit::Whence::END);
      std::vector<std::byte> bytes(source->tell()); source->seek(0,zenkit::Whence::BEG);
      require(source->read(bytes.data(),bytes.size())==bytes.size(),"incomplete archive ZEN");
      WorldData::ZenFile zen,converted;
      require(WorldData::loadZen(bytes,{name,bytes.size(),worldChunkCrc32(bytes.data(),bytes.size())},zen,zenkit::GameVersion::GOTHIC_2),"meshless ZEN expected");
      if(zen.kind=="cameras") {
        require(!Resources::inst->baseZen.files.contains(name),"dialog cameras leaked into the runtime bundle index");
        converted=WorldData::readZen(base/"content/zen"/entry.value.GetString());
        require(converted.group.nodes.empty() && !converted.cameras.empty(),
                name+": expected flat camera records");
        std::printf("Dialog camera tracks: %zu cameras, %zu keys\n",converted.cameras.size(),converted.cameraKeys.size());
        } else if(zen.kind=="light_presets") {
        converted=WorldData::readZen(base/"content/zen"/entry.value.GetString());
        converted.light_presets=Resources::loadLightPresets();
        } else {
        require(zen.kind=="attachments","unexpected auxiliary resource: "+name);
        converted=WorldData::readZen(base/"content/zen"/entry.value.GetString());
        converted.group=*loadAttachments(name);
        }
      const auto diff=WorldData::compareZen(zen,converted); require(diff.empty(),name+": "+diff); ++zenCount;
      std::printf("Auxiliary %s: kind=%s attachments=%zu\n",name.c_str(),zen.kind.c_str(),zen.group.nodes.size());
      }
    std::printf("Selection: archive size %llu -> %llu rejected; content scene/waynet win; %zu base ZEN files equal\n",
                static_cast<unsigned long long>(size),static_cast<unsigned long long>(size+1),zenCount);
    }
    // A stale loose-file identity disables the ZEN index just like stale archives.
    auto zenIndex=json(base/"content/zen/zen.json");
    require(zenIndex["loose_files"].Size()>0,"installation must include loose ZEN presets");
    auto& loose=zenIndex["loose_files"][0];
    const auto size=loose["size"].GetUint64();
    loose["size"].SetUint64(size+1); write(base/"content/zen/zen.json",zenIndex);
    const auto census=root/"loose-mismatch.json";
    setenv("JIVAT_CENSUS",census.c_str(),1);
    bool rejected=false;
    try { Resources resources; Gothic gothic; }
    catch(const BaseStore::Error&) { rejected=true; }
    require(rejected,"loose size +1 must reject the base");
    std::printf("Selection: loose file %s size %llu -> %llu rejected\n",loose["path"].GetString(),
                static_cast<unsigned long long>(size),static_cast<unsigned long long>(size+1));
    }
  };

int main(int argc, char** argv) {
  const auto root=fs::current_path()/("worlddata-contract-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  int result=0;
  try {
    if(argc==4 && std::string_view(argv[1])=="--component-resume") {
      const std::string_view slot=argv[3];
      WorldDataContract::require(slot=="0" || slot=="1","expected component slot 0 or 1");
      WorldDataContract::componentScenario(argv[2],{},slot=="0" ? 0 : 1);
      return 0;
      }
    const auto* gothic=std::getenv("GOTHIC_DIR");
    WorldDataContract::require(gothic && *gothic,"GOTHIC_DIR must point to a Gothic II installation");
    const auto mods=(root/"mods").string();
    fs::create_directories(mods);
    const char* args[]={"gothic-worlddata-contract","-g",gothic,"--mods",mods.c_str()};
    CommandLine commandLine(5,args);
    if(argc==4 && std::string_view(argv[1])=="--component-audio") {
      const std::string_view mode=argv[2];
      WorldDataContract::require(mode=="control" || mode=="stream","expected control or stream");
      WorldDataContract::soundRoute(root,mode=="stream",argv[3]);
      }
    else {
      WorldDataContract::require(argc<=2,"usage: gothic-worlddata-contract [new-snapshot-directory] | --component-resume profile 0|1 | --component-audio control|stream directory");
      const fs::path output=argc==2 ? argv[1] : "";
      if(argc==2)
        WorldDataContract::require(fs::create_directories(output),"snapshot directory must be new");
      WorldDataContract::run(root,gothic,output);
      std::puts("World data contract passed");
      }
    }
  catch(const std::exception& error) {
    std::fprintf(stderr,"World data contract: %s\n",error.what()); result=1;
    }
  std::error_code error; fs::remove_all(root,error);
  return result;
  }
