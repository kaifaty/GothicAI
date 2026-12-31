#include "catalog.h"
#include "daedalus/classes.h"
#include "daedalus/vm.h"
#include "programdata.h"
#include "worldentities.h"

#include <set>
#include "storygraph/bytecode.h"

#include <iostream>

namespace Gothic1 {
namespace {
using namespace daedalus;

// Only run the two verified Classic programs. Never execute arbitrary input
// during scan, import or offline inventory verification.
DaedalusScript load(const ProgramData::Index& index, const ProgramData::Source* source,
                    const char* expected) {
  require(source && source->recordSha256==expected,"unsupported sound probe program");
  std::string hash;
  auto program=ProgramData::readProgram(index.path(*source),&hash);
  require(hash==expected,"sound probe program differs from index");
  storygraph::decodeScriptText(program,GothicText::Codepage::Windows1251);
  return DaedalusScript::from_program(std::move(program));
  }
}

void soundUsage(const fs::path& base) {
  using namespace daedalus;
  const auto index=ProgramData::readIndex(base/"programs");
  auto game=load(index,index.server(),"761e5cab01e42f26750d592318ed52834fc3f433a8a948806c695e1124f6c10f");
  auto sounds=load(index,ProgramData::sfxProgram(index),"faae9cc76fb242570e07ade6a64f0d5b30168b7249fc8194248596725dcb6d8c");
  registerNpcInstance(game);
  registerItemInstance(game);
  ISoundEffect::register_(sounds);
  DaedalusVm vm(std::move(game)),sfx(std::move(sounds));
  auto hero=vm.allocate_instance<INpc>("PC_HERO");
  hero->exp_next=10000;
  vm.global_self()->set_instance(hero);
  vm.global_hero()->set_instance(hero);

  rapidjson::StringBuffer buffer;
  Writer out(buffer);
  out.StartObject();
  auto request=[&](std::string_view sound) {
    auto key=upper(std::string(sound));
    auto* symbol=sfx.find_symbol_by_name(key);
    require(symbol!=nullptr,"unknown sound definition: "+key);
    auto def=sfx.init_instance<ISoundEffect>(symbol);
    out.StartObject();
    out.Key("symbol"); out.String(key.c_str());
    out.Key("file"); out.String(upper(def->file).c_str());
    out.EndObject();
    };
  vm.register_external("SND_PLAY",request);
  vm.register_external("SND_PLAY3D",[&](std::shared_ptr<INpc> actor,std::string_view name) {
    require(actor==hero,"unexpected 3D sound emitter");
    request(name);
    });
  vm.register_external("INTTOSTRING",[](int32_t i) { return std::to_string(i); });
  vm.register_external("CONCATSTRINGS",[](std::string_view a,std::string_view b) { return std::string(a).append(b); });
  int32_t documents=0;
  vm.register_external("DOC_CREATE",[&]() { return ++documents; });
  // UI, journal and spawn effects are sinks. Do not invent world query results.
  vm.register_default_external([](const DaedalusSymbol& fn) {
    const auto& name=fn.name();
    require((!fn.has_return() || name=="PRINTSCREEN") &&
            (name.starts_with("DOC_") || name=="PRINTSCREEN" || name=="PRINTDEBUGINSTCH" ||
             name=="LOG_ADDENTRY" || name=="LOG_SETTOPICSTATUS" || name=="WLD_INSERTNPC"),
            "unsupported sound probe external: "+name);
    });

  for(int32_t success:{0,1})
    for(int32_t open:{0,1}) {
      out.Key(success ? (open ? "unlock" : "progress") : (open ? "broken" : "failure"));
      out.StartArray();
      vm.call_function("G_PICKLOCK",success,open);
      out.EndArray();
      }

  // Follow the item's own callback. Reuse its script state on the second read.
  const auto item=vm.init_instance<IItem>("THERIDDLE6");
  auto* use=vm.find_symbol_by_index(uint32_t(item->on_state[0]));
  require(use && use->type()==DaedalusDataType::FUNCTION,"missing document callback");
  for(auto label:{"firstRead","repeatRead"}) {
    out.Key(label); out.StartArray();
    vm.call_function(use);
    out.EndArray();
    }
  // Placements show possible consumers, not execution of their callbacks.
  out.Key("placements"); out.StartArray();
  std::set<fs::path> worlds;
  for(const auto& dir:fs::directory_iterator(base/"worlds"))
    if(dir.is_directory()) worlds.insert(dir.path());
  for(const auto& dir:worlds) {
    using namespace WorldEntities;
    const auto entities=Catalogue::open(dir/"entities",readWorldChunkManifest(dir));
    for(const auto& block:entities.blocks()) {
      if(block.kind!=Kind::Sound && block.kind!=Kind::Music && block.kind!=Kind::Pickup && block.kind!=Kind::Particle)
        continue;
      for(const auto& entry:entities.read(block.kind,block.cell)) {
        auto record=[&](const char* type,const std::string& value) {
          if(value.empty()) return;
          out.StartObject();
          out.Key("placement"); out.String(entities.identities()[entry.entity].key.path.c_str());
          out.Key(type); out.String(upper(value).c_str());
          out.EndObject();
          };
        if(auto* clip=std::get_if<Sound>(&entry.value)) {
          record("sound",clip->clip);
          record("sound",clip->alternate);
          }
        if(auto* zone=std::get_if<Music>(&entry.value)) record("zone",zone->name);
        if(auto* item=std::get_if<Pickup>(&entry.value)) record("item",item->instance);
        if(auto* fx=std::get_if<Particle>(&entry.value)) record("particle",fx->effect);
        }
      }
    }
  out.EndArray();
  out.EndObject();
  std::cout << buffer.GetString() << '\n';
  }
}
