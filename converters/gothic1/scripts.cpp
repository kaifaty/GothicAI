#include "catalog.h"
#include "daedalus/script.h"
#include "programdata.h"
#include "storygraph/bytecode.h"
#include "storygraph/lifter.h"

#include <bit>
#include <set>

namespace Gothic1 {
namespace {
using namespace storygraph;
using Symbol = daedalus::DaedalusSymbol;
using Type = daedalus::DaedalusDataType;
using Script = daedalus::DaedalusScript;

void text(Writer& out, const std::string& value) {
  out.String(value.data(),rapidjson::SizeType(value.size()));
  }

std::string baseClass(const Script& script, const Symbol& symbol) {
  if(symbol.type()!=Type::INSTANCE && symbol.type()!=Type::PROTOTYPE)
    return {};
  const auto* base=script.find_symbol_by_index(symbol.parent());
  while(base && base->type()==Type::PROTOTYPE) {
    require(base->parent()<base->index(),"invalid Gothic I prototype ancestry");
    base=script.find_symbol_by_index(base->parent());
    }
  return base && base->type()==Type::CLASS ? base->name() : "";
  }

std::string category(const Symbol& symbol, const std::string& cls) {
  if(symbol.is_member() || symbol.is_external() || symbol.is_generated() ||
     symbol.name().find('.')!=std::string::npos)
    return "script";
  if(symbol.type()==Type::INSTANCE && symbol.is_const()) {
    if(cls=="C_NPC") return "npc";
    if(cls=="C_ITEM") return "item";
    if(cls=="C_INFO") return "dialogue";
    if(cls=="C_MISSION") return "mission";
    if(cls=="C_SPELL") return "spell";
    if(cls=="C_MENU" || cls=="C_MENU_ITEM") return "interface";
    if(cls=="C_PARTICLEFX" || cls=="CFX_BASE" || cls=="C_PARTICLEFXEMITKEY") return "effect";
    if(cls=="C_FIGHTAI" || cls=="C_GILVALUES") return "rule";
    }
  const auto& name=symbol.name();
  if(name=="KAPITEL" || name.starts_with("B_KAPITELWECHSEL")) return "chapter";
  if(symbol.type()==Type::FUNCTION && symbol.is_const())
    return name.starts_with("RTN_") ? "routine" : "rule";
  if(symbol.type()==Type::INT || symbol.type()==Type::STRING || symbol.type()==Type::FLOAT) {
    if(name.starts_with("GIL_")) return "guild";
    return symbol.is_const() ? "constant" : "variable";
    }
  return "script";
  }

struct Row {
  std::string key, kind, data;
  std::set<std::string> links;
  };

// Use the SDK's symbolic execution rather than interpreting integer literals as symbol IDs.
// Values with a specific meaning only in Gothic I are bound at their consuming field or call.
class ScriptIndex {
  public:
    ScriptIndex(Catalog& catalog, const Script& script, std::string program,
                std::set<std::string>& particleKeys)
      : catalog(catalog), script(script), particles(particleKeys), code(script), lifter(script,code), rows(script.symbols().size()) {
      const auto prefix=program=="GOTHIC.DAT" ? "script:" : "script:"+program+"/";
      std::set<std::string> keys;
      for(const auto& symbol:script.symbols()) {
        auto& row=rows[symbol.index()];
        row.key=prefix+upper(ident(symbol.name()));
        if(symbol.name().empty() || !keys.insert(row.key).second)
          row.key+="#"+std::to_string(symbol.index());
        const auto cls=baseClass(script,symbol);
        row.kind=category(symbol,cls);
        if(program=="PARTICLEFX.DAT" && row.kind=="effect" && cls=="C_PARTICLEFX")
          particleKeys.insert(row.key);
        }
      }

    void publish(const std::string& source, const fs::path& path) {
      for(const auto& symbol:script.symbols())
        inspect(symbol);
      // A task is searchable by its status variable, including each handler that changes it.
      for(const auto& [state,handlers]:changes)
        for(auto index:handlers) {
          auto& task=rows[state];
          task.kind="quest";
          task.links.insert(rows[index].key);
          for(auto owner:owners[index]) {
            task.links.insert(rows[owner].key);
            for(auto info:owners[owner])
              task.links.insert(rows[info].key);
            }
          }
      for(auto& row:rows)
        catalog.add(row.kind,row.key,source,path,{row.links.begin(),row.links.end()},std::move(row.data));
      }

  private:
    Catalog& catalog;
    const Script& script;
    const std::set<std::string>& particles;
    Bytecode code;
    Lifter lifter;
    std::vector<Row> rows;
    std::map<uint32_t,std::set<uint32_t>> owners,changes;

    std::string resource(Row& row, std::string name) {
      name=upper(name.substr(name.find_last_of("/\\")+1));
      const auto dot=name.rfind('.');
      if(dot==std::string::npos) return {};
      const auto stem=name.substr(0,dot);
      if(name.ends_with(".3DS")) name=stem+(catalog.files.find(stem+".MSH") && !catalog.files.find(stem+".MRM") ? ".MSH" : ".MRM");
      if(name.ends_with(".MDS") && catalog.files.find(stem+".MSB")) name=stem+".MSB";
      if(name.ends_with(".MMS")) name=stem+".MMB";
      if(name.ends_with(".ASC"))
        for(auto suffix:{".MMB",".MDL",".MDM"})
          if(catalog.files.find(stem+suffix)) {
            name=stem+suffix;
            break;
            }
      if(name.ends_with(".TGA") && catalog.files.find(stem+"-C.TEX")) name=stem+"-C.TEX";
      if(!catalog.files.find(name)) {
        catalog.loss("script_binding",row.key,"missing resource: "+name);
        return {};
        }
      std::string key;
      if(name.ends_with(".WAV") || name.ends_with(".OGG")) key="sound:"+name;
      else if(name.ends_with(".SGT")) key="music:"+name;
      else if(name.ends_with(".MRM") || name.ends_with(".MSH")) key="mesh:"+name;
      else if(name.ends_with(".TGA") || name.ends_with(".TEX")) key="texture:"+name;
      else if(name.ends_with(".FNT")) key="font:"+name;
      else if(name.ends_with(".ZEN")) key="zen:"+name;
      else key="model:"+name;
      row.links.insert(key);
      return key;
      }

    bool plainItem(const Expr& arg, bool equip) const {
      const Symbol* item=nullptr;
      if(arg.kind==Expr::Int && arg.name.empty() && arg.value>0)
        item=script.find_symbol_by_index(uint32_t(arg.value));
      else if(arg.kind==Expr::Sym || arg.kind==Expr::Inst)
        item=script.find_symbol_by_name(arg.name);
      if(!item || rows[item->index()].kind!="item") return false;
      const auto* parent=script.find_symbol_by_index(item->parent());
      if(!parent || parent->type()!=Type::CLASS) return false;
      const auto init=lifter.lift(item->index());
      if(!init.error.empty() || init.events.empty()) return false;
      for(const auto& step:init.events) {
        if(step.kind!=Event::Store || !step.guard.isAlways() || step.target->kind!=Expr::Field ||
           step.target->args.front()->kind!=Expr::Unknown || step.target->args.front()->text!="no instance" ||
           (equip && step.target->name.starts_with("ON_")))
          return false;
        bool calls=false;
        ex::walk(step.value,[&](const Expr& e) { calls |= e.kind==Expr::Call || e.kind==Expr::Fn; });
        if(calls) return false;
        }
      return true;
      }

    // A routine assignment may precede inventory setup. Only cross direct
    // calls on this NPC with plain item constructors and no equip callbacks.
    bool inventorySetup(const Event& event, const Expr& actor) const {
      if(event.kind!=Event::Call || !event.guard.isAlways() || !event.callee->is_external())
        return false;
      const auto& args=event.args;
      const auto& name=event.callee->name();
      const bool equip=name=="EQUIPITEM";
      if((!equip && name!="CREATEINVITEMS") || args.size()!=(equip ? 2u : 3u) ||
         (args[0]->kind!=Expr::Inst && args[0]->kind!=Expr::Sym) || args[0]->name!=actor.name ||
         (!equip && args[2]->kind!=Expr::Int))
        return false;
      return plainItem(*args[1],equip);
      }

    // NPC insertion uses the active routine first, even when its spawn argument
    // names no point. Accept only a direct level startup and a single destination
    // for every time of day. Preserve the original argument in the call record.
    std::string routinePoint(const Row& row, const Expr& actor) const {
      if(!row.key.starts_with("script:STARTUP_") || (actor.kind!=Expr::Sym && actor.kind!=Expr::Inst))
        return {};
      const auto* npc=script.find_symbol_by_name(actor.name);
      if(!npc || rows[npc->index()].kind!="npc") return {};
      const auto init=lifter.lift(npc->index());
      if(!init.error.empty() || init.events.empty()) return {};
      auto assignment=init.events.rbegin();
      bool equips=false;
      while(assignment!=init.events.rend() && inventorySetup(*assignment,actor)) {
        if(assignment->callee->name()=="EQUIPITEM") {
          if(equips) return {};
          equips=true;
          }
        ++assignment;
        }
      // Replacing existing gear could invoke the old item's unequip callback.
      if(equips) {
        const auto* parent=script.find_symbol_by_index(npc->parent());
        if(!parent) return {};
        if(parent->type()==Type::PROTOTYPE) {
          // Classic prototypes can lack the constant flag required by the lifter.
          // Only accept straight-line setup with optional talent initialization.
          using Op=daedalus::DaedalusOpcode;
          auto pc=parent->address();
          const auto end=code.codeEnd(pc);
          while(pc<end) {
            const auto ins=script.instruction_at(pc);
            if(ins.op==Op::RSR) break;
            if(ins.op==Op::BE) {
              const auto* fn=script.find_symbol_by_index(ins.symbol);
              if(!fn || !fn->is_external() || fn->name()!="NPC_SETTALENTVALUE") return {};
              }
            if(ins.op==Op::BL || ins.op==Op::B || ins.op==Op::BZ ||
               ins.size==0 || ins.size>end-pc) return {};
            pc+=ins.size;
            }
          if(pc>=end) return {};
          }
        for(auto it=assignment;it!=init.events.rend();++it) {
          if(it->kind!=Event::Call) continue;
          const auto& name=it->callee->name();
          if(!it->callee->is_external()) return {};
          if(name=="MDL_SETVISUALBODY") {
            // The final argument can equip armor before the routine is set.
            if(it->args.size()!=8) return {};
            const auto& armor=*it->args.back();
            if(!(armor.kind==Expr::Int && armor.value<=0) && !plainItem(armor,true)) return {};
            }
          else if(name!="MDL_SETVISUAL" && name!="MDL_APPLYOVERLAYMDS" && name!="NPC_SETTALENTSKILL")
            return {};
          }
        }
      if(assignment==init.events.rend()) return {};
      const auto& last=*assignment;
      if(last.kind!=Event::Store || !last.guard.isAlways() || last.target->kind!=Expr::Field ||
         last.target->name!="DAILY_ROUTINE" || last.target->args.front()->kind!=Expr::Unknown ||
         last.target->args.front()->text!="no instance" || last.value->kind!=Expr::Int ||
         !last.value->name.empty() || last.value->value<=0)
        return {};
      const auto* fn=script.find_symbol_by_index(uint32_t(last.value->value));
      if(!fn || rows[fn->index()].kind!="routine") return {};
      const auto routine=lifter.lift(fn->index());
      if(!routine.error.empty() || routine.events.empty()) return {};
      const auto world=row.key.substr(std::string_view("script:STARTUP_").size())+".ZEN/";
      std::string key;
      for(const auto& step:routine.events) {
        if(step.kind!=Event::Call || !step.guard.isAlways() || !step.callee->name().starts_with("TA_") ||
           step.callee->is_external() || step.args.size()!=5 || step.args.back()->kind!=Expr::Str)
          return {};
        // Check the wrapper really sends the last argument to TA_MIN on SELF.
        const auto wrapper=lifter.lift(step.callee->index());
        if(!wrapper.error.empty() || wrapper.events.empty()) return {};
        const auto& call=wrapper.events.back();
        if(call.kind!=Event::Call || !call.guard.isAlways() || !call.callee->is_external() ||
           call.callee->name()!="TA_MIN" || call.args.size()!=7 || call.args.front()->kind!=Expr::Inst ||
           call.args.front()->name!="SELF" || call.args.back()->kind!=Expr::Param || call.args.back()->index!=4)
          return {};
        for(size_t i=0;i+1<wrapper.events.size();++i) {
          const auto& e=wrapper.events[i];
          if(e.kind!=Event::Store || e.target->kind!=Expr::Local) return {};
          }
        const auto it=catalog.waypointKeys.find(upper(step.args.back()->text));
        if(it==catalog.waypointKeys.end() || it->second.size()!=1) return {};
        const auto& candidate=it->second.front();
        if(!candidate.starts_with("waypoint:"+world) || (!key.empty() && key!=candidate)) return {};
        key=candidate;
        }
      return key;
      }

    void call(Row& row, uint32_t index, const Event& event, Writer& out) {
      const auto& fn=event.callee->name();
      const auto& args=event.args;
      if(!event.callee->is_external())
        row.links.insert(rows[event.callee->index()].key);
      if(fn=="EQUIPITEM" || fn=="AI_EQUIPARMOR" || fn=="B_GIVEINVITEMS") {
        const auto slot=fn=="B_GIVEINVITEMS" ? 2u : 1u;
        if(args.size()>slot && args[slot]->kind==Expr::Int && args[slot]->value>0) {
          auto* item=script.find_symbol_by_index(uint32_t(args[slot]->value));
          if(item && baseClass(script,*item)=="C_ITEM")
            row.links.insert(rows[item->index()].key);
          }
        }
      if(fn=="AI_OUTPUT" && args.size()==3 && args[2]->kind==Expr::Str)
        row.links.insert("ou:"+upper(args[2]->text));
      if(fn=="INFO_ADDCHOICE" && args.size()==3 && args[2]->kind==Expr::Sym)
        if(auto* choice=script.find_symbol_by_name(args[2]->name)) {
          owners[choice->index()].insert(index);
          out.Key("choice"); text(out,rows[choice->index()].key);
          }
      if((fn=="MDL_SETVISUAL" || fn=="MDL_APPLYOVERLAYMDS") && args.size()>1 && args[1]->kind==Expr::Str)
        resource(row,args[1]->text);
      if((fn=="WLD_INSERTNPC" || fn=="WLD_INSERTITEM" || fn.starts_with("TA_")) &&
         !args.empty() && args.back()->kind==Expr::Str) {
        const auto point=upper(args.back()->text);
        auto it=catalog.waypointKeys.find(point);
        if(it!=catalog.waypointKeys.end() && it->second.size()==1)
          row.links.insert(it->second.front());
        else if(!point.empty()) {
          if(fn=="WLD_INSERTNPC" && it==catalog.waypointKeys.end() && args.size()==2) {
            const auto destination=routinePoint(row,*args[0]);
            if(!destination.empty()) {
              out.Key("routinePoint"); text(out,destination);
              row.links.insert(destination);
              return;
              }
            }
          catalog.loss("script_binding",row.key,(it==catalog.waypointKeys.end() ?
                       "unresolved waypoint: " : "ambiguous waypoint: ")+point);
          }
        }
      }

    void store(Row& row, uint32_t index, const std::string& cls, const Event& event, Writer& out) {
      const auto& to=*event.target;
      const auto& value=*event.value;
      if(to.kind==Expr::Var && value.kind==Expr::Int &&
         (value.name=="LOG_RUNNING" || value.name=="LOG_SUCCESS" || value.name=="LOG_FAILED" ||
          value.name=="LOG_OBSOLETE")) {
        if(auto* state=script.find_symbol_by_name(to.name))
          changes[state->index()].insert(index);
        }
      if(to.kind!=Expr::Field) return;
      if(cls=="C_ITEM" && (to.name=="VISUAL" || to.name=="VISUAL_CHANGE")) {
        out.Key("visualField"); text(out,to.name);
        out.Key("resource");
        if(value.kind==Expr::Str) text(out,resource(row,value.text));
        else {
          catalog.loss("script_binding",row.key,"dynamic item visual: "+to.name);
          out.Null();
          }
        }
      if(value.kind==Expr::Str && !value.text.empty() && to.name=="VISNAME_S" &&
         (cls=="CFX_BASE" || cls=="C_PARTICLEFXEMITKEY")) {
        // GlobalEffects::create consumes these instructions directly. Other
        // names use ParticleContent::canonicalName, including non-PFX suffixes.
        if(cls=="CFX_BASE" && (value.text=="screenblend.scx" || value.text=="earthquake.eqk" ||
                              value.text=="time.slw" || value.text=="morph.fov")) {
          out.Key("globalEffect"); text(out,value.text);
          }
        else {
          auto name=upper(value.text);
          if(name.ends_with(".PFX")) name.resize(name.size()-4);
          const auto key="script:PARTICLEFX.DAT/"+name;
          if(particles.contains(key))
            row.links.insert(key);
          else
            catalog.loss("script_binding",row.key,"missing particle effect: "+name);
          }
        }
      if(value.kind==Expr::Str && !value.text.empty() &&
         (((cls=="C_MUSICTHEME" || cls=="C_SFX") && to.name=="FILE") ||
          (cls=="C_PARTICLEFX" && (to.name=="VISNAME_S" || to.name=="SHPMESH_S" ||
                                   to.name=="TRLTEXTURE_S" || to.name=="MRKTEXTURE_S")) ||
          ((cls=="C_MENU" || cls=="C_MENU_ITEM") && (to.name=="BACKPIC" || to.name=="FONTNAME")))) {
        const auto key=resource(row,value.text);
        // Keep the failed request. Classic names its default on loader failure,
        // but the log cannot identify which assignment used the replacement.
        if(key.empty() && cls=="C_PARTICLEFX" && to.name!="SHPMESH_S" &&
           upper(value.text).ends_with(".TGA") && !catalog.defaultTexture.empty()) {
          row.links.insert(catalog.defaultTexture);
          out.Key("fallbackTextureCandidate"); text(out,catalog.defaultTexture);
          }
        if(key.empty() && cls=="C_MUSICTHEME" && to.index<0 &&
           to.args[0]->kind==Expr::Unknown && to.args[0]->text=="no instance" &&
           upper(value.text).ends_with(".SGT") && !catalog.defaultSegment.empty()) {
          row.links.insert(catalog.defaultSegment);
          out.Key("fallbackSegmentCandidate"); text(out,catalog.defaultSegment);
          }
        }
      if(cls=="C_MENU" && to.name=="ITEMS" && value.kind==Expr::Str && !value.text.empty()) {
        if(auto* item=script.find_symbol_by_name(value.text))
          row.links.insert(rows[item->index()].key);
        else
          catalog.loss("script_binding",row.key,"missing menu item: "+value.text);
        }
      if(value.kind!=Expr::Int || !value.name.empty() || value.value<=0) return;
      auto* field=script.find_symbol_by_name(cls+"."+to.name);
      auto* target=script.find_symbol_by_index(uint32_t(value.value));
      if(field && (field->type()==Type::FUNCTION || (cls=="C_INFO" && to.name=="NPC"))) {
        if(!target) {
          catalog.loss("script_binding",row.key,"missing symbol for "+to.name);
          return;
          }
        row.links.insert(rows[target->index()].key);
        if(cls=="C_INFO" && to.name=="INFORMATION")
          owners[target->index()].insert(index);
        }
      }

    void inspect(const Symbol& symbol) {
      const auto i=symbol.index();
      auto& row=rows[i];
      const auto cls=baseClass(script,symbol);
      rapidjson::StringBuffer buffer;
      Writer out(buffer);
      out.StartObject();
      out.Key("index"); out.Uint(i);
      out.Key("type"); out.Uint(uint32_t(symbol.type()));
      if(!cls.empty()) {
        out.Key("class"); text(out,ident(cls));
        const auto* parent=script.find_symbol_by_index(symbol.parent());
        if(parent && parent->type()==Type::PROTOTYPE) {
          row.links.insert(rows[parent->index()].key);
          out.Key("prototype"); text(out,rows[parent->index()].key);
          }
        }
      if(!symbol.is_member() && (symbol.type()==Type::INT || symbol.type()==Type::STRING || symbol.type()==Type::FLOAT)) {
        out.Key("values"); out.StartArray();
        for(uint32_t j=0;j<symbol.count();++j) {
          if(symbol.type()==Type::INT) out.Int(symbol.get_int(uint16_t(j)));
          if(symbol.type()==Type::STRING) text(out,symbol.get_string(uint16_t(j)));
          if(symbol.type()==Type::FLOAT) out.Uint(std::bit_cast<uint32_t>(symbol.get_float(uint16_t(j))));
          }
        out.EndArray();
        }
      if(Bytecode::hasCode(symbol)) {
        out.Key("address"); out.Uint(symbol.address());
        out.Key("end"); out.Uint(code.codeEnd(symbol.address()));
        const auto lifted=lifter.lift(i);
        if(!lifted.error.empty())
          catalog.loss("script_binding",row.key,lifted.error);
        auto expression=[&](const ExprP& value) {
          ex::walk(value,[&](const Expr& e) {
            if(e.kind==Expr::Sym || e.kind==Expr::Inst || e.kind==Expr::Var || e.kind==Expr::Int || e.kind==Expr::Str)
              if(!e.name.empty())
                if(auto* s=script.find_symbol_by_name(e.name); s && !s->is_generated() && s->name().find('.')==std::string::npos)
                  row.links.insert(rows[s->index()].key);
            });
          text(out,value->str());
          };
        out.Key("events"); out.StartArray();
        for(const auto& event:lifted.events) {
          out.StartObject();
          out.Key("pc"); out.Uint(event.pc);
          out.Key("when"); expression(event.guard.expr());
          if(event.kind==Event::Store) {
            out.Key("target");
            if(!cls.empty() && event.target->kind==Expr::Field && event.target->args[0]->kind==Expr::Unknown)
              text(out,ident(cls+"."+event.target->name)+(event.target->index<0 ? "" :
                       "["+std::to_string(event.target->index)+"]"));
            else
              expression(event.target);
            out.Key("value"); expression(event.value);
            store(row,i,cls,event,out);
            }
          else {
            out.Key("call"); text(out,ident(event.callee->name()));
            out.Key("args"); out.StartArray();
            for(const auto& arg:event.args) expression(arg);
            out.EndArray();
            call(row,i,event,out);
            }
          out.EndObject();
          }
        out.EndArray();
        out.Key("returns"); out.StartArray();
        for(const auto& [guard,value]:lifted.returns)
          if(value) {
            out.StartObject();
            out.Key("when"); expression(guard.expr());
            out.Key("value"); expression(value);
            out.EndObject();
            }
        out.EndArray();
        }
      out.EndObject();
      row.data.assign(buffer.GetString(),buffer.GetSize());
      row.links.erase(row.key);
      }
  };
}

void scripts(Catalog& catalog) {
  const auto index=ProgramData::readIndex(catalog.root/"programs");
  std::set<std::string> particles;
  // Resolve typed particles before inspecting consumers in VisualFX.
  for(bool particlePass:{true,false}) {
    for(const auto& source:index.sources) {
      const auto name=upper(fs::path(source.path).filename().string());
      if(source.program.empty() || (name=="PARTICLEFX.DAT")!=particlePass) continue;
      const auto path=index.path(source);
      std::string hash;
      auto record=ProgramData::readProgram(path,&hash);
      require(hash==source.recordSha256,"program payload differs from index");
      decodeScriptText(record,GothicText::Codepage::Windows1251);
      const auto script=Script::from_program(std::move(record));
      ScriptIndex(catalog,script,name,particles).publish(source.path,path.lexically_relative(catalog.root));
      }
    }
  }
}
