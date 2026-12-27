#include "entitysimulation.h"

#include "modkit/modhost.h"
#include "utils/utf8.h"

#include <stdexcept>

namespace WorldEntities {

// A session owns its script sandbox. Never expose a partially loaded package,
// or reuse function references from another session on restore.
struct Simulation::BehaviorRuntime {
  modkit::ContentRegistry registry;
  modkit::ModHost host;
  };

size_t Simulation::componentScriptBytes() const {
  size_t bytes=0;
  if(host)
    for(const auto& mod:host->statuses()) bytes+=mod.liveBytes;
  return bytes;
  }

void Simulation::bindComponents(const std::filesystem::path& packages) {
  auto candidate=std::make_shared<BehaviorRuntime>();
  std::vector<std::string> warnings;
  std::string error;
  if(!std::filesystem::is_directory(packages) ||
     !candidate->host.loadFromDirectory(packages,candidate->registry,warnings,error))
    throw std::invalid_argument("component package rejected: "+error);
  bindTypes(candidate->host,{});
  runtime=std::move(candidate);
  }

void Simulation::bindTypes(modkit::ModHost& scripts,const std::function<EntityId(const Key&)>& resolve) {
  host=&scripts;
  for(const auto& type:host->componentTypes()) {
    for(const auto& [path,config]:type->placements) {
      auto world=worlds.find(path.substr(0,path.find('/')));
      const Key key{path};
      // Joined regions share one simulation state but retain their original placement keys.
      if(world==worlds.end() && resolve) {
        if(!current().isNeighbour(key)) continue;
        world=worlds.find(active);
        }
      if(world==worlds.end()) throw std::invalid_argument("missing component world: "+path);
      auto& w=world->second;
      if(resolve && !w.sources[key].id) {
        const auto id=resolve(key);
        if(!id) throw std::invalid_argument("missing component placement: "+path);
        w.sources[key].id=id;
        if(!w.objects.emplace(id,w.initial(key)).second)
          throw std::invalid_argument("duplicate component entity: "+path);
        }
      if(!w.sources.contains(key)) throw std::invalid_argument("missing component placement: "+path);
      if(type->openDoor) {
        const auto m=w.definitions.find(key);
        if(m==w.definitions.end() || !m->second.interaction || m->second.interaction->type!=Interaction::Door)
          throw std::invalid_argument("open_door requires a door: "+path);
        }
      if(!w.bindings[key].emplace(type->id,type).second)
        throw std::invalid_argument("duplicate component: "+type->id);
      }
    }
  }

bool Simulation::triggerComponent(const TriggerEvent& event,EntityId id) {
  auto& w=current();
  if(w.bindings.empty() || (event.type!=TriggerEvent::T_Trigger && event.type!=TriggerEvent::T_Untrigger))
    return false;
  if(!id) id=placed({event.target});
  const auto* obj=find(id);
  if(!obj) return false;
  const auto it=w.bindings.find(obj->prototype);
  if(it==w.bindings.end()) return false;
  const bool reverse=event.type==TriggerEvent::T_Untrigger;
  const char* name=reverse ? "untrigger" : "trigger";
  bool handled=false;
  for(const auto& [type,schema]:it->second) {
    if(!schema->events.contains(name)) continue;
    if(nextEvent==UINT64_MAX) throw std::overflow_error("event sequence exhausted");
    const auto seq=nextEvent++;
    Event signal{name,event.emitter,now,seq,reverse,id,type};
    // Resolving an already queued signal is part of this delivery. Only new
    // events emitted by the handler must wait for the next batch.
    if(ticking) dispatchSession(signal);
    else w.pending.emplace(std::pair{now,seq},std::move(signal));
    handled=true;
    }
  return handled;
  }

const modkit::ComponentType& Simulation::State::component(EntityId id,std::string_view type) const {
  auto it=objects.find(id);
  if(it==objects.end() || it->second.removed)
    throw std::invalid_argument("missing component entity");
  auto binding=bindings.find(it->second.prototype);
  if(binding!=bindings.end()) {
    auto t=binding->second.find(type);
    if(t!=binding->second.end()) return *t->second;
    }
  throw std::invalid_argument("unknown entity component: "+std::string(type));
  }

modkit::ComponentFields Simulation::componentState(EntityId id,std::string_view type) const {
  const auto& w=worlds.at(active);
  const auto& schema=w.component(id,type);
  auto state=schema.state;
  if(auto it=w.fields.find({id,schema.id});it!=w.fields.end())
    for(const auto& [name,value]:it->second) state.at(name)=value;
  return state;
  }

void Simulation::postComponent(EntityId id,std::string type,std::string event,uint64_t due,std::string value) {
  auto& w=current();
  if(!w.component(id,type).events.contains(event) || value.size()>4096 || !GothicText::valid(value))
    throw std::invalid_argument("invalid component event: "+event);
  if(nextEvent==UINT64_MAX) throw std::overflow_error("event sequence exhausted");
  const auto seq=nextEvent++;
  w.pending.emplace(std::pair{due,seq},Event{std::move(event),{},due,seq,false,id,std::move(type),std::move(value)});
  }

void Simulation::dispatchComponent(const Event& e,std::string& error) {
  auto& w=current();
  const auto& type=w.component(e.recipient,e.component);
  const auto& config=type.placements.at(w.live(e.recipient).prototype.path);
  auto state=componentState(e.recipient,e.component);
  modkit::ComponentCall call{type,e.recipient,config,state,e.address,e.value,e.emitter,e.reverse,now};
  modkit::ComponentUpdate update;
  ++calls;
  if(!host->invokeComponent(call,update,error)) return;
  if(update.timers.size()>UINT64_MAX-nextEvent) {
    error="event sequence exhausted";
    return;
    }
  for(const auto& timer:update.timers)
    if(timer.delay>UINT64_MAX-now) {
      error="component deadline overflow";
      return;
      }

  // Every command is now validated, including the target type at bind time.
  // This is the only publication point. A second open cannot re-fire the door.
  if(update.openDoor && openDoor && !openDoor(e.recipient)) {
    error="component door is unavailable";
    return;
    }
  if(!update.fields.empty()) {
    const auto key=std::pair{e.recipient,e.component};
    auto& delta=w.fields[key];
    for(auto& [name,value]:update.fields) {
      if(value==type.state.at(name)) delta.erase(name);
      else delta[name]=std::move(value);
      }
    if(delta.empty()) w.fields.erase(key);
    }
  if(update.openDoor && !openDoor) {
    unlock(e.recipient);
    interact(e.recipient,false,0);
    }
  for(auto& timer:update.timers)
    postComponent(e.recipient,e.component,std::move(timer.event),now+timer.delay,std::move(timer.value));
  }

}
