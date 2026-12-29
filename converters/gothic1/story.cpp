#include "import.h"
#include "sha256.h"
#include "utils/codepage.h"

#include <zenkit/CutsceneLibrary.hh>
#include <zenkit/DaedalusScript.hh>
#include <zenkit/Stream.hh>

#include <algorithm>
#include <fstream>
#include <iterator>
#include <stdexcept>

namespace Gothic1 {
namespace {
using Op = zenkit::DaedalusOpcode;
using Symbol = zenkit::DaedalusSymbol;
using Script = zenkit::DaedalusScript;
using Instruction = zenkit::DaedalusInstruction;
using Code = std::vector<Instruction>;

// The class bindings, quest slice and Windows-1251 decoding below describe this pair only.
std::unique_ptr<zenkit::Read> source(const std::filesystem::path& path, const char* hash) {
  std::ifstream input(path,std::ios::binary);
  std::string bytes(std::istreambuf_iterator<char>{input},{});
  require(Sha256::hash(bytes)==hash,"unsupported Gothic I Russian source: "+path.filename().string());
  auto first=reinterpret_cast<const std::byte*>(bytes.data());
  return zenkit::Read::from(std::vector<std::byte>(first,first+bytes.size()));
  }

std::string localized(const std::string& bytes) {
  rapidjson::StringBuffer text;
  for(unsigned char c:bytes)
    rapidjson::UTF8<>::Encode(text,GothicText::windows1251Codepoint(c));
  return text.GetString();
  }

using Blocks = std::vector<std::shared_ptr<zenkit::CutsceneBlock>>;
Blocks readBlocks(zenkit::Read* stream) {
  // CutsceneLibrary::load sorts its blocks. Keep the original occurrence indices instead.
  auto archive=zenkit::ReadArchive::from(stream);
  zenkit::ArchiveObject header;
  require(archive->read_object_begin(header) && header.class_name=="zCCSLib","invalid OU library");
  Blocks blocks;
  const auto count=archive->read_int();
  for(int i=0;i<count;++i) {
    auto block=archive->read_object<zenkit::CutsceneBlock>(zenkit::GameVersion::GOTHIC_1);
    require(block!=nullptr,"missing OU block");
    blocks.push_back(block);
    }
  return blocks;
  }

const Symbol& symbol(const Script& script, std::string_view name) {
  auto s=script.find_symbol_by_name(name);
  require(s!=nullptr,"missing Gothic I symbol: "+std::string(name));
  return *s;
  }

void checkInstance(const Script& script, const Symbol& instance, std::string_view type) {
  using Type = zenkit::DaedalusDataType;
  auto parent=script.find_symbol_by_index(instance.parent());
  if(parent && parent->type()==Type::PROTOTYPE)
    parent=script.find_symbol_by_index(parent->parent());
  require(instance.type()==Type::INSTANCE && parent && parent->type()==Type::CLASS &&
          parent->name()==type,"unexpected Gothic I class for "+instance.name());
  }

const Symbol& operand(const Script& script, const Instruction& ins) {
  const auto* s=ins.op==Op::BL ? script.find_symbol_by_address(ins.address) :
                script.find_symbol_by_index(ins.op==Op::PUSHI ? ins.immediate : ins.symbol);
  require(s!=nullptr,"unresolved Gothic I script operand");
  return *s;
  }

// These constructors and handlers end at their first return, including the conditional
// handlers whose two arms converge before it. This is not a general Daedalus decoder.
Code body(const Script& script, const Symbol& function) {
  Code code;
  for(auto pc=function.address();pc<script.size();) {
    const auto i=script.instruction_at(pc);
    if(i.op==Op::RSR) return code;
    code.push_back(i);
    pc+=i.size;
    }
  throw std::runtime_error("missing return in "+function.name());
  }

size_t find(const Script& script, const Code& code, Op op, std::string_view name) {
  for(size_t i=0;i<code.size();++i)
    if(code[i].op==op && operand(script,code[i]).name()==name) return i;
  throw std::runtime_error("missing Gothic I binding: "+std::string(name));
  }

const Symbol& assigned(const Script& script, const Code& code, std::string_view field) {
  const auto i=find(script,code,Op::PUSHV,field);
  return operand(script,code.at(i-1));
  }

struct Dialogue {
  Code condition, handler;
  };

Dialogue dialogue(const Script& script, const Symbol& npc, const Symbol& info) {
  checkInstance(script,info,"C_INFO");
  const auto init=body(script,info);
  require(assigned(script,init,"C_INFO.NPC").index()==npc.index(),"wrong Old Camp speaker");
  return {body(script,assigned(script,init,"C_INFO.CONDITION")),
          body(script,assigned(script,init,"C_INFO.INFORMATION"))};
  }

void lines(Writer& out, const Script& script, const Blocks& blocks, const Code& handler) {
  out.Key("lines"); out.StartArray();
  bool guildBranch=false;
  for(size_t i=0;i<handler.size();++i) {
    if(handler[i].op==Op::BZ) {
      require(i>=4 && handler[i-1].op==Op::EQ && operand(script,handler[i-2]).name()=="NPC_GETTRUEGUILD" &&
              operand(script,handler[i-3]).name()=="HERO" && operand(script,handler[i-4]).name()=="GIL_NONE",
              "unexpected guild branch");
      guildBranch=true;
      }
    if(handler[i].op==Op::B) guildBranch=false;
    if(handler[i].op!=Op::BE || operand(script,handler[i]).name()!="AI_OUTPUT") continue;
    const auto key=upper(operand(script,handler.at(i-1)).get_string());
    size_t index=blocks.size();
    for(size_t j=0;j<blocks.size();++j)
      if(upper(blocks[j]->name)==key) {
        require(index==blocks.size(),"ambiguous Old Camp output");
        index=j;
        }
    require(index<blocks.size(),"unresolved Old Camp output");
    const auto msg=blocks[index]->get_message();
    require(msg && !msg->text.empty() && !msg->name.empty(),"incomplete Old Camp output");
    out.StartObject();
    out.Key("block"); out.Uint64(index);
    out.Key("name"); out.String(key.c_str());
    out.Key("speaker"); out.String(operand(script,handler.at(i-3)).name().c_str());
    out.Key("text"); out.String(localized(msg->text).c_str());
    out.Key("audio"); out.String(msg->name.c_str());
    out.Key("onlyUnguilded"); out.Bool(guildBranch);
    out.EndObject();
    }
  out.EndArray();
  }

// Evaluate the two return-if-true predicates with the acceptance day as day zero.
// Binary Daedalus operators pop the left operand first.
bool available(const Script& script, const Code& code, int state, int day, int swords) {
  std::vector<int> stack;
  auto pop=[&] {
    require(!stack.empty(),"empty dialogue condition stack");
    int n=stack.back();
    stack.pop_back();
    return n;
    };
  for(size_t i=0;i<code.size();++i) {
    const auto& ins=code[i];
    switch(ins.op) {
      case Op::PUSHI: stack.push_back(ins.immediate); break;
      case Op::PUSHVI: stack.push_back(int(ins.symbol)); break;
      case Op::PUSHV: {
        const auto& s=operand(script,ins);
        if(s.name()=="WHISTLER_BUYMYSWORD") stack.push_back(state);
        else if(s.name()=="WHISTLER_BUYMYSWORD_DAY") stack.push_back(0);
        else stack.push_back(s.get_int());
        break;
        }
      case Op::BE: {
        const auto& name=operand(script,ins).name();
        if(name=="WLD_GETDAY") stack.push_back(day);
        else {
          require(name=="NPC_HASITEMS" && pop()==int(symbol(script,"WHISTLERS_SCHWERT").index()) &&
                  pop()==int(symbol(script,"OTHER").index()),"unexpected inventory predicate");
          stack.push_back(swords);
          }
        break;
        }
      case Op::BZ:
        require(stack.size()==1 && i+2==code.size() && code.back().op==Op::PUSHI &&
                code.back().immediate==1,"unsupported dialogue branch");
        return pop()!=0;
      default: {
        const int a=pop(), b=pop();
        switch(ins.op) {
          case Op::GTE: stack.push_back(a>=b); break;
          case Op::GT:  stack.push_back(a>b); break;
          case Op::LTE: stack.push_back(a<=b); break;
          case Op::SUB: stack.push_back(a-b); break;
          case Op::EQ:  stack.push_back(a==b); break;
          case Op::AND: stack.push_back(a && b); break;
          default: throw std::runtime_error("unsupported dialogue predicate");
          }
        }
      }
    }
  throw std::runtime_error("incomplete dialogue predicate");
  }
}

Resident story(const std::filesystem::path& game, Writer& out) {
  const auto root=pick(game,"_work/Data/Scripts");
  constexpr auto programHash="94022f887af9a26c9203bee5bff7e3a9f94280b5893fc553ecc274e39693a0d2";
  constexpr auto libraryHash="a8309c8d50d90889356952c63e87aa894fd8b936b1559a2299e0242b771d29bc";
  Script script;
  script.load(source(pick(root,"_compiled/GOTHIC.DAT"),programHash).get());
  const auto blocks=readBlocks(source(pick(root,"CONTENT/CUTSCENE/OU.BIN"),libraryHash).get());

  Resident resident;
  const auto& npc=symbol(script,"STT_309_WHISTLER");
  const auto& item=symbol(script,"WHISTLERS_SCHWERT");
  checkInstance(script,npc,"C_NPC");
  checkInstance(script,item,"C_ITEM");
  const auto init=body(script,npc);
  const auto visual=find(script,init,Op::BE,"MDL_SETVISUAL");
  resident.visual=upper(operand(script,init.at(visual-1)).get_string());
  resident.itemVisual=upper(assigned(script,body(script,item),"C_ITEM.VISUAL").get_string());
  const auto startup=body(script,symbol(script,"STARTUP_SUB_OLDCAMP"));
  auto& spawn=resident.spawn;
  for(size_t i=2;i<startup.size();++i)
    if(startup[i].op==Op::BE && operand(script,startup[i]).name()=="WLD_INSERTNPC" &&
       startup[i-2].op==Op::PUSHI && startup[i-2].immediate==int(npc.index()))
      spawn=upper(operand(script,startup[i-1]).get_string());
  require(!spawn.empty(),"unresolved Old Camp spawn");

  out.StartObject();
  out.Key("programSha256"); out.String(programHash);
  out.Key("librarySha256"); out.String(libraryHash);
  out.Key("npc"); out.StartObject();
  out.Key("symbol"); out.String(npc.name().c_str());
  out.Key("visual"); out.String(resident.visual.c_str());
  out.Key("spawn"); out.String(spawn.c_str());
  const auto& schedule=assigned(script,init,"C_NPC.DAILY_ROUTINE");
  out.Key("schedule"); out.String(schedule.name().c_str());
  out.Key("routine"); out.StartArray();
  const auto routine=body(script,schedule);
  // Four literal time arguments and the waypoint precede each activity call.
  for(size_t i=0;i<routine.size();i+=6) {
    require(i+5<routine.size() && routine[i+4].op==Op::PUSHV && routine[i+5].op==Op::BL,
            "unexpected Gothic I activity call");
    const auto& activity=operand(script,routine[i+5]);
    require(activity.name().starts_with("TA_"),"unexpected Gothic I routine function");
    const auto point=upper(operand(script,routine[i+4]).get_string());
    out.StartObject();
    out.Key("activity"); out.String(activity.name().c_str());
    out.Key("waypoint"); out.String(point.c_str());
    out.Key("hours"); out.StartArray();
    for(size_t j=i;j<i+4;++j) {
      require(routine[j].op==Op::PUSHI,"expected literal schedule time");
      out.Int(routine[j].immediate);
      }
    out.EndArray();
    out.EndObject();
    if(std::find(resident.waypoints.begin(),resident.waypoints.end(),point)==resident.waypoints.end())
      resident.waypoints.push_back(point);
    }
  require(resident.waypoints.size()==2,"unexpected Old Camp routine");
  out.EndArray();
  out.EndObject();
  out.Key("item"); out.StartObject();
  out.Key("symbol"); out.String(item.name().c_str());
  out.Key("visual"); out.String(resident.itemVisual.c_str());
  out.EndObject();

  const auto& state=symbol(script,"WHISTLER_BUYMYSWORD");
  const auto& offer=symbol(script,"DIA_WHISTLER_FAVOUR");
  const auto opening=dialogue(script,npc,offer);
  const auto success=dialogue(script,npc,symbol(script,"DIA_WHISTLER_MYSWORD_SUCCESS"));
  const auto failure=dialogue(script,npc,symbol(script,"DIA_WHISTLER_MYSWORD_TOOLATE"));
  const int running=symbol(script,"LOG_RUNNING").get_int();
  out.Key("quest"); out.StartObject();
  out.Key("state"); out.String(state.name().c_str());
  out.Key("running"); out.Int(running);
  out.Key("opening"); out.StartObject();
  const auto knows=find(script,opening.condition,Op::BE,"NPC_KNOWSINFO");
  const auto& prior=operand(script,opening.condition.at(knows-1));
  require(knows==2 && opening.condition.at(knows+1).op==Op::BZ &&
          opening.condition.at(knows+2).immediate==1 && prior.name()=="DIA_WHISTLER_IAMNEW" &&
          operand(script,opening.condition.at(knows-2)).name()=="HERO","unexpected prerequisite");
  out.Key("requires"); out.String(prior.name().c_str());
  lines(out,script,blocks,opening.handler);
  out.EndObject();

  out.Key("choices"); out.StartArray();
  const auto& calls=opening.handler;
  for(size_t i=3;i<calls.size();++i) {
    if(calls[i].op!=Op::BE || operand(script,calls[i]).name()!="INFO_ADDCHOICE") continue;
    require(operand(script,calls[i-3]).index()==offer.index(),"choice belongs to another dialogue");
    const auto& fn=operand(script,calls[i-1]);
    const auto handler=body(script,fn);
    out.StartObject();
    out.Key("function"); out.String(fn.name().c_str());
    out.Key("text"); out.String(localized(operand(script,calls[i-2]).get_string()).c_str());
    lines(out,script,blocks,handler);
    int ore=0;
    out.Key("status");
    if(fn.name()=="DIA_WHISTLER_FAVOUR_OK") {
      const int status=assigned(script,handler,state.name()).get_int();
      const auto transfer=find(script,handler,Op::BL,"B_GIVEINVITEMS");
      require(status==running && operand(script,handler.at(transfer-4)).name()=="SELF" &&
              operand(script,handler.at(transfer-3)).name()=="HERO" &&
              operand(script,handler.at(transfer-2)).name()=="ITMINUGGET" &&
              assigned(script,handler,"WHISTLER_BUYMYSWORD_DAY").name()=="WLD_GETDAY",
              "unexpected acceptance effects");
      ore=handler.at(transfer-1).immediate;
      out.Int(status);
      }
    else out.Null();
    out.Key("ore"); out.Int(ore);
    out.EndObject();
    }
  out.EndArray();

  out.Key("conditions"); out.StartArray();
  for(bool active:{false,true})
    for(int day=0;day<=2;++day)
      for(bool hasItem:{false,true}) {
        const int status=active ? running : state.get_int();
        out.StartObject();
        out.Key("running"); out.Bool(active);
        out.Key("dayOffset"); out.Int(day);
        out.Key("hasItem"); out.Bool(hasItem);
        out.Key("success"); out.Bool(available(script,success.condition,status,day,hasItem));
        out.Key("failure"); out.Bool(available(script,failure.condition,status,day,hasItem));
        out.EndObject();
        }
  out.EndArray();
  out.Key("success"); out.StartObject();
  const auto give=find(script,success.handler,Op::BL,"B_GIVEINVITEMS");
  require(operand(script,success.handler.at(give-4)).name()=="OTHER" &&
          operand(script,success.handler.at(give-3)).name()=="SELF" &&
          operand(script,success.handler.at(give-2)).index()==item.index(),"wrong quest transfer");
  const auto xp=find(script,success.handler,Op::BL,"B_GIVEXP");
  out.Key("item"); out.String(item.name().c_str());
  out.Key("transfer"); out.Int(success.handler.at(give-1).immediate);
  out.Key("xp"); out.Int(operand(script,success.handler.at(xp-1)).get_int());
  out.Key("status"); out.Int(assigned(script,success.handler,state.name()).get_int());
  lines(out,script,blocks,success.handler);
  out.EndObject();
  out.Key("failure"); out.StartObject();
  out.Key("status"); out.Int(assigned(script,failure.handler,state.name()).get_int());
  lines(out,script,blocks,failure.handler);
  out.EndObject();
  out.EndObject();
  out.EndObject();
  return resident;
  }
}
