#include "entitysimulation.h"

#include "baseidentity.h"
#include "basestore.h"
#include "modkit/modcontent.h"
#include "resources.h"

#include <algorithm>
#include <Tempest/Log>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace WorldEntities {
namespace {
namespace fs=std::filesystem;

std::shared_ptr<const Catalogue> readCatalogue(const fs::path& directory,const WorldChunkManifest& manifest,
                                              const fs::path& archive,std::string_view fingerprint,
                                              std::span<const fs::path> roots) {
  const bool packed=fs::exists(archive);
  std::string indexHash;
  if(packed && fingerprint.empty()) {
    indexHash=BaseImport::sha256File(directory/"entities"/"index.bin");
    fingerprint=indexHash;
    }
  auto catalogue=std::make_shared<Catalogue>(packed ? Catalogue::openArchive(archive,manifest,fingerprint)
                                                     : Catalogue::open(directory/"entities",manifest));
  for(const auto& root:roots) {
    const auto world=Resources::worldContentDir(root,manifest.source.world);
    if(world==directory) continue;
    const auto layer=world/"components.wclayer";
    if(fs::exists(layer)) catalogue->applyLayer(layer);
    }
  return catalogue;
  }

Tempest::Matrix4x4 matrix(const Pose& pose) {
  const auto& r=pose.rotation;
  return {r[0].x,r[1].x,r[2].x,pose.position.x,
          r[0].y,r[1].y,r[2].y,pose.position.y,
          r[0].z,r[1].z,r[2].z,pose.position.z,0,0,0,1};
  }
}

Simulation::Simulation(std::string world) : active(std::move(world)) {
  worlds[active].entered=true;
  }

std::shared_ptr<const Catalogue> Simulation::loadCatalogue(const fs::path& directory,const WorldChunkManifest& manifest) {
  const auto fingerprint=Resources::selectedBaseFingerprint();
  auto roots=Resources::extraContentDirs();
  if(auto local=Resources::contentDir(); !local.empty()) {
    std::erase(roots,local);
    roots.insert(roots.begin(),std::move(local));
    }
  if(fingerprint.empty() || directory!=Resources::worldBaseDir(manifest.source.world))
    return readCatalogue(directory,manifest,directory/"entities"/"components.wca",{},roots);
  return readCatalogue(directory,manifest,BaseStore::componentArchivePath(fingerprint,directory.filename()),fingerprint,roots);
  }

const Catalogue& Simulation::openCatalogue(const std::filesystem::path& directory) {
  auto& w=current();
  if(w.catalogue) throw std::logic_error("world catalogue already attached");
  const auto manifest=readWorldChunkManifest(directory);
  w.catalogue=loadCatalogue(directory,manifest);
  w.definitions=readMechanisms(*w.catalogue,manifest);
  return *w.catalogue;
  }

void Simulation::attachNeighbour(std::string_view world,std::shared_ptr<const Catalogue> catalogue) {
  auto& w=current();
  if(!w.catalogue || !catalogue || catalogue==w.catalogue || world.empty() || world==active ||
     world.find('/')!=std::string_view::npos)
    throw std::invalid_argument("invalid neighbouring catalogue");
  if(!w.neighbours.emplace(std::string(world),std::move(catalogue)).second)
    throw std::invalid_argument("duplicate neighbouring catalogue");
  }

void Simulation::bindReceiver(std::string_view name,uint32_t handle) {
  current().routes[std::string(name)].receivers.push_back(handle);
  }

void Simulation::bindInteraction(std::string_view name,EntityId id) {
  if(!name.empty()) current().routes[std::string(name)].interactions.push_back(id);
  }

void Simulation::resetInteractions() {
  for(auto& [name,group]:current().routes) group.interactions.clear();
  }

const std::vector<uint32_t>& Simulation::receivers(std::string_view name) const {
  const auto& routes=worlds.at(active).routes;
  const auto it=routes.find(name);
  static const std::vector<uint32_t> empty;
  return it==routes.end() ? empty : it->second.receivers;
  }

std::span<const EntityId> Simulation::interactions(std::string_view name) const {
  const auto& routes=worlds.at(active).routes;
  const auto it=routes.find(name);
  if(it==routes.end()) return {};
  return it->second.interactions;
  }

void Simulation::registerSound(const Key& key,const Pose& pose) {
  auto& w=current();
  const auto& catalogue=w.catalogueFor(key);
  const auto* row=catalogue ? catalogue->find(key) : nullptr;
  if(!row || !row->has(Kind::Sound) || w.sources.contains(key))
    throw std::invalid_argument("invalid sound placement: "+key.path);
  auto& source=w.sources[key];
  source.transform.local=pose;
  source.sound=row->sound->enabled;
  source.soundName=row->sound->name;
  if(catalogue!=w.catalogue && !source.soundName.empty())
    source.soundName=key.path.substr(0,key.path.find('/')+1)+source.soundName;
  }

bool Simulation::activateSound(std::string_view name) {
  auto& routes=current().routes;
  auto it=routes.find(name);
  if(it==routes.end() || it->second.sounds.empty()) return false;
  for(auto id:it->second.sounds) setSound(id,true);
  return true;
  }

Simulation::Simulation(std::string edition, std::span<const Scene> scenes, const std::filesystem::path& packages) : edition(std::move(edition)) {
  if(this->edition.empty() || scenes.empty())
    throw std::invalid_argument("missing game edition or worlds");
  std::vector<fs::path> roots;
  if(!packages.empty()) {
    std::string error;
    roots=modkit::resolveModContentDirs(packages,modkit::disabledModIdsFromEnv(),error);
    if(!error.empty()) throw std::runtime_error(error);
    }
  for(const auto& scene:scenes) {
    const auto manifest=readWorldChunkManifest(scene.directory);
    const auto& name=manifest.source.world;
    auto [it,inserted]=worlds.try_emplace(name);
    if(!inserted) throw std::invalid_argument("duplicate world: "+name);
    auto& w=it->second;
    const auto directory=scene.directory/"entities";
    w.indexHash=BaseImport::sha256File(directory/"index.bin");
    w.catalogue=readCatalogue(scene.directory,manifest,directory/"components.wca",w.indexHash,roots);
    w.definitions=readMechanisms(*w.catalogue,manifest);
    w.onStart=scene.onStart;
    w.triggers=scene.triggers;
    const auto rows=w.catalogue->identities();
    // Standalone simulation owns every transform. Process one page at a time.
    for(const auto& page:w.catalogue->pages()) {
      for(auto& d:w.catalogue->details(page.cell)) {
        const auto& row=rows[d.owner];
        auto& source=w.sources[row.key];
        if(row.parent!=NoParent) source.parent=rows[row.parent].key;
        source.pickup=row.has(Kind::Pickup);
        source.transform.socket=std::move(d.socket);
        source.transform.local=d.local;
        if(row.has(Kind::Light)) source.light=row.lightEnabled;
        if(row.sound) {
          source.sound=row.sound->enabled;
          source.soundName=row.sound->name;
          }
        }
      }
    }
  required=sceneRequirements(scenes,packages);
  if(!packages.empty()) bindComponents(packages);
  for(const auto& [name,w]:worlds) {
    for(const auto& t:w.triggers) {
      const auto i=w.sources.find(t.owner);
      if(i!=w.sources.end() && !t.address.empty()) {
        if(t.handler==Handler::Forward && !t.target.empty() && t.event.empty()) continue;
        if(t.handler==Handler::ToggleLight && t.target.empty() && t.event.empty() && i->second.light.has_value()) continue;
        if(t.handler==Handler::Component && w.bindings.contains(t.owner)) {
          const auto& types=w.bindings.at(t.owner);
          if(types.contains(t.target) && types.at(t.target)->events.contains(t.event)) continue;
          }
        }
      throw std::invalid_argument("invalid trigger binding: "+t.owner.path);
      }
    }
  }

Instance Simulation::State::initial(const Key& key) const {
  const auto& source=sources.at(key);
  Instance value{key,source.transform,source.light,source.sound};
  if(!source.parent.path.empty()) value.transform.parent=sources.at(source.parent).id;
  return value;
  }

void Simulation::State::bind() {
  for(const auto& t:triggers) {
    const auto id=sources.at(t.owner).id;
    if(!objects.at(id).removed)
      routes[t.address].triggers.push_back({id,t.handler,t.target,t.event});
    }
  for(const auto& [id,obj]:objects)
    if(!obj.removed) bindInstance(id,obj);
  // Catalogue keys sort lexically. Sound activation follows registration.
  for(auto& [name,group]:routes)
    if(group.sounds.size()>1)
      std::stable_sort(group.sounds.begin(),group.sounds.end(),[&](EntityId a,EntityId b) {
        const auto& x=objects.at(a);
        const auto& y=objects.at(b);
        if(x.created || y.created) return !x.created && y.created;
        return catalogueFor(x.prototype)->find(x.prototype)->sound->order<catalogueFor(y.prototype)->find(y.prototype)->sound->order;
        });
  }

void Simulation::State::placeMover(Mechanism& m, const Instance& obj) {
  m.movement.place(*m.motion,matrix(obj.transform.local));
  }

void Simulation::State::bindInstance(EntityId id, const Instance& obj) {
  if(const auto d=definitions.find(obj.prototype); d!=definitions.end()) {
    auto [it,inserted]=mechanisms.try_emplace(id,d->second);
    auto& m=it->second;
    if(inserted && m.motion) placeMover(m,obj);
    if(m.signal && !m.signal->name.empty()) {
      auto& group=routes[m.signal->name].triggers;
      const auto pos=std::find_if(group.begin(),group.end(),[&](const Receiver& r) {
        return r.handler==Handler::Signal && mechanisms.at(r.id).signal->order>m.signal->order;
        });
      group.insert(pos,{id,Handler::Signal,{}});
      }
    if(m.interaction && !m.interaction->name.empty())
      routes[m.interaction->name].triggers.push_back({id,Handler::Interact,{}});
    if(m.use.pending || m.receiver.pending || m.movement.state!=MotionState::Idle) busy.insert(id);
    }
  if(obj.created)
    for(const auto& t:triggers)
      if(obj.prototype==t.owner) routes[t.address].triggers.push_back({id,t.handler,t.target,t.event});
  const auto& name=sources.at(obj.prototype).soundName;
  if(!name.empty()) routes[name].sounds.push_back(id);
  }

void Simulation::State::unbind(EntityId id, const Instance& obj) {
  if(auto it=mechanisms.find(id);it!=mechanisms.end()) {
    const auto& m=it->second;
    const auto& name=m.signal ? m.signal->name : m.interaction->name;
    if(!name.empty()) std::erase_if(routes.at(name).triggers,[&](const Receiver& r){ return r.id==id; });
    mechanisms.erase(it);
    busy.erase(id);
    occupied.erase(id);
    }
  for(const auto& t:triggers)
    if(obj.prototype==t.owner)
      std::erase_if(routes.at(t.address).triggers,[&](const Receiver& r){ return r.id==id; });
  const auto& name=sources.at(obj.prototype).soundName;
  if(!name.empty()) std::erase(routes.at(name).sounds,id);
  }

void Simulation::seedPlacements() {
  // WECS reconstructs placement IDs and pickup UIDs in world and source key order.
  for(auto& [name,w]:worlds) {
    for(auto& [key,source]:w.sources)
      source.id=ids.allocEntity();
    for(const auto& [key,source]:w.sources) {
      auto obj=w.initial(key);
      if(source.pickup) obj.item=ids.allocItem();
      w.objects.emplace(source.id,std::move(obj));
      }
    }
  }

Simulation Simulation::newGame(std::string edition, std::span<const Scene> scenes, std::string first,
                                const std::filesystem::path& packages) {
  Simulation game(std::move(edition),scenes,packages);
  game.seedPlacements();
  for(auto& [name,w]:game.worlds) w.bind();
  game.enter(std::move(first));
  return game;
  }

void Simulation::enter(std::string name) {
  if(ticking || !worlds.contains(name)) throw std::invalid_argument("cannot enter world: "+name);
  if(active!=name) {
    if(auto feed=changes.lock()) feed->leave();
    changes.reset();
    }
  active=std::move(name);
  auto& w=current();
  w.savedBlock.clear();
  if(!w.entered && !w.onStart.empty()) post(w.onStart,"",now);
  w.entered=true;
  }

EntityId Simulation::placed(const Key& key) const {
  const auto& sources=worlds.at(active).sources;
  const auto it=sources.find(key);
  if(it==sources.end() || !find(it->second.id)) return {};
  return it->second.id;
  }

const Instance* Simulation::find(EntityId id) const {
  const auto& objects=worlds.at(active).objects;
  const auto i=objects.find(id);
  return i==objects.end() || i->second.removed ? nullptr : &i->second;
  }

Instance& Simulation::State::live(EntityId id) {
  auto& obj=objects.at(id);
  if(obj.removed) throw std::invalid_argument("removed entity");
  return obj;
  }

void Simulation::State::checkTransform(EntityId id, const Attachment& transform) const {
  const auto finite=[](asset::Vec3 p){ return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z); };
  if((!transform.parent && !transform.socket.empty()) || !finite(transform.local.position) ||
     !std::ranges::all_of(transform.local.rotation.columns,finite))
    throw std::invalid_argument("invalid entity transform");
  auto parent=transform.parent;
  for(size_t depth=0;parent;++depth) {
    const auto p=objects.find(parent);
    if(p==objects.end() || p->second.removed) throw std::invalid_argument("missing entity parent");
    if(parent==id || depth>=objects.size()) throw std::invalid_argument("entity parent cycle");
    parent=p->second.transform.parent;
    }
  }

modkit::ItemUid Simulation::takeItem(EntityId id) {
  const auto& obj=current().live(id);
  const auto uid=obj.item;
  if(!uid) throw std::invalid_argument("entity is not a pickup");
  const auto key=obj.prototype;
  remove(id);
  inventory.emplace(uid,key);
  return uid;
  }

// The catalogue owns the payload. Import only the prototype of a carried
// pickup, never its original placement ID, socket or parent.
void Simulation::importPickup(State& into,const Key& key) {
  if(into.sources.contains(key)) return;
  for(const auto& [name,from]:worlds) {
    const auto src=from.sources.find(key);
    if(src==from.sources.end() || !src->second.id || !src->second.pickup) continue;
    if(from.bindings.contains(key) || from.definitions.contains(key) ||
       std::ranges::any_of(from.triggers,[&](const auto& t){ return t.owner==key; }))
      throw std::invalid_argument("cannot transfer a pickup with world-local behavior");
    auto source=src->second;
    source.id={};
    source.parent={};
    source.transform={};
    into.importedPickups.emplace(key,from.catalogueFor(key));
    into.sources.emplace(key,std::move(source));
    return;
    }
  throw std::invalid_argument("unknown pickup prototype");
  }

EntityId Simulation::dropItem(modkit::ItemUid item, Attachment transform) {
  const auto it=inventory.find(item);
  if(it==inventory.end()) throw std::invalid_argument("missing inventory item");
  importPickup(current(),it->second);
  const auto id=instantiate(it->second,std::move(transform),item);
  inventory.erase(it);
  return id;
  }

EntityId Simulation::create(const Key& prototype, Attachment transform) {
  return instantiate(prototype,std::move(transform),{});
  }

EntityId Simulation::instantiate(const Key& prototype, Attachment transform, modkit::ItemUid item) {
  auto& w=current();
  w.checkTransform({},transform);
  auto obj=w.initial(prototype);
  obj.created=true;
  obj.transform=std::move(transform);
  if(ids.peekNextEntity()==UINT64_MAX) throw std::overflow_error("entity ID exhausted");
  if(w.sources.at(prototype).pickup) {
    if(!item && ids.peekNextItem()==UINT64_MAX) throw std::overflow_error("item UID exhausted");
    obj.item=item ? item : ids.allocItem();
    }
  const auto id=ids.allocEntity();
  const auto it=w.objects.emplace(id,std::move(obj)).first;
  w.bindInstance(id,it->second);
  if(auto feed=changes.lock(); feed && feed->listening && it->second.sound)
    feed->movedSounds.insert(id);
  return id;
  }

void Simulation::changed(EntityId id) {
  if(auto feed=changes.lock()) {
    const auto it=feed->watched.find(id);
    if(it!=feed->watched.end()) feed->dirty.insert(it->second.begin(),it->second.end());
    if(auto p=feed->soundParents.find(id);p!=feed->soundParents.end())
      feed->movedSounds.insert(p->second.begin(),p->second.end());
    }
  }

void Simulation::remove(EntityId id) {
  auto& w=current();
  auto& obj=w.live(id);
  for(const auto& [other,child]:w.objects)
    if(!child.removed && child.transform.parent==id)
      throw std::invalid_argument("cannot remove parent with live children");
  if(w.bindings.contains(obj.prototype)) {
    std::erase_if(w.pending,[&](const auto& entry){ return entry.second.recipient==id; });
    for(const auto& [type,schema]:w.bindings.at(obj.prototype)) w.fields.erase({id,type});
    }
  w.unbind(id,obj);
  if(obj.created) w.objects.erase(id);
  else {
    obj.removed=true;
    obj.item={};
    }
  changed(id);
  }

void Simulation::move(EntityId id, Attachment transform) {
  auto& w=current();
  w.checkTransform(id,transform);
  auto& obj=w.live(id);
  obj.transform=std::move(transform);
  if(auto it=w.mechanisms.find(id);it!=w.mechanisms.end() && it->second.motion)
    State::placeMover(it->second,obj);
  changed(id);
  }

void Simulation::setLight(EntityId id, bool enabled) {
  current().live(id).light.value()=enabled;
  }

void Simulation::setSound(EntityId id, bool enabled) {
  current().live(id).sound.value()=enabled;
  }

void Simulation::soundStarted(EntityId id,bool repeat,uint64_t delay) {
  auto& obj=current().live(id);
  obj.sound.value()=repeat;
  obj.soundReadyAt=repeat ? 0 : now+delay;
  }

const Mechanism& Simulation::mechanism(EntityId id) const {
  const auto& w=worlds.at(active);
  if(const auto it=w.mechanisms.find(id);it!=w.mechanisms.end()) return it->second;
  return w.definitions.at(w.objects.at(id).prototype);
  }

void Simulation::unlock(EntityId id) {
  auto& m=current().mechanisms.at(id);
  if(!m.interaction) throw std::invalid_argument("not an interaction");
  m.use.isLockCracked=true;
  }

void Simulation::occupy(EntityId id,bool occupied) {
  auto& w=current();
  if(!w.mechanisms.contains(id)) throw std::invalid_argument("unknown mechanism");
  if(occupied) w.occupied.insert(id); else w.occupied.erase(id);
  }

bool Simulation::interact(EntityId id,bool reverse,uint64_t duration) {
  auto& w=current();
  auto& m=w.mechanisms.at(id);
  auto& u=m.use;
  if(!m.interaction || (u.locked && !u.isLockCracked) || (reverse && w.occupied.contains(id))) return false;
  if((u.pending && reverse==u.untrigger) || (!u.pending && (u.state>0)==!reverse)) return false;
  if(u.pending) {
    // Mirror elapsed time without subtracting from an unsigned game clock.
    const auto remaining=u.waitAnim>now ? u.waitAnim-now : 0;
    duration=u.offset+u.waitAnim-u.started;
    u.transition(now,duration-remaining,reverse);
    u.offset=remaining;
    }
  else u.transition(now,duration,reverse);
  u.state=reverse ? 0 : std::max(1,m.interaction->states);
  u.reverseState=reverse;
  w.busy.insert(id);
  return true;
  }

Pose Simulation::worldPose(EntityId id) const {
  Pose pose;
  while(id) {
    const auto* obj=find(id);
    if(!obj) throw std::invalid_argument("missing pose parent");
    const auto& parent=obj->transform.local;
    auto rotate=[&](asset::Vec3 p) {
      asset::Vec3 result;
      for(unsigned i=0;i<3;++i)
        result[i]=parent.rotation[0][i]*p.x+parent.rotation[1][i]*p.y+parent.rotation[2][i]*p.z;
      return result;
      };
    pose.position=rotate(pose.position);
    for(unsigned i=0;i<3;++i) pose.position[i]+=parent.position[i];
    for(auto& col:pose.rotation.columns) col=rotate(col);
    id=obj->transform.parent;
    }
  return pose;
  }

void Simulation::deliver(EntityId id,const TriggerEvent& event) {
  auto& w=current();
  auto& m=w.mechanisms.at(id);
  const auto& spec=m.signal.value();
  if(m.receiver.schedule(spec,event,now)) fire(id,event);
  if(m.receiver.pending) w.busy.insert(id);
  }

void Simulation::fire(EntityId id,const TriggerEvent& event) {
  auto& w=current();
  auto& m=w.mechanisms.at(id);
  const auto& spec=m.signal.value();
  if(!m.receiver.accept(spec,event.type,now)) return;
  if(m.motion) {
    if(m.movement.command(*m.motion,event)) w.busy.insert(id);
    }
  else if(spec.type==Signal::Level) {
    if(!worlds.contains(spec.destination)) throw std::invalid_argument("missing destination: "+spec.destination);
    destination=spec.destination;
    }
  else if(spec.type==Signal::Controller) {
    auto targets=w.routes.find(spec.target);
    if(targets==w.routes.end()) return;
    TriggerEvent msg(spec.target,spec.name,TriggerEvent::T_Move);
    msg.move={asset::MoverMessageType(spec.message),spec.key};
    for(const auto& r:targets->second.triggers)
      if(r.handler==Handler::Signal && w.mechanisms.at(r.id).motion) deliver(r.id,msg);
    }
  else if(spec.type==Signal::Relay && !spec.target.empty()) post(spec.target,spec.name,now,event.type==TriggerEvent::T_Untrigger);
  }

void Simulation::advanceMechanisms(uint64_t dt) {
  auto& w=current();
  // Commands accepted at this boundary start at zero elapsed time.
  auto busy=std::move(w.busy);
  w.busy.clear();
  for(auto id:busy) {
    auto& m=w.mechanisms.at(id);
    if(m.use.crossed(now) && !m.interaction->target.empty())
      post(m.interaction->target,m.interaction->name,now,m.use.untrigger);
    if(m.motion && m.movement.state!=MotionState::Idle) {
      const auto& path=*m.motion;
      const auto done=m.movement.advance(path,dt,w.occupied.contains(id));
      auto& obj=w.live(id);
      const auto mat=m.movement.localTransform(path);
      auto& pose=obj.transform.local;
      for(unsigned i=0;i<3;++i) {
        pose.position[i]=mat.at(3,int(i));
        for(unsigned j=0;j<3;++j) pose.rotation[j][i]=mat.at(int(j),int(i));
        }
      changed(id);
      if(done && !m.signal->target.empty()) post(m.signal->target,m.signal->name,now);
      }
    auto& receiver=m.receiver;
    if(receiver.pending && receiver.delayedEvent.timeBarrier<=now) {
      receiver.pending=false;
      fire(id,std::exchange(receiver.delayedEvent,{}));
      }
    if(m.use.pending || receiver.pending || m.movement.state!=MotionState::Idle) w.busy.insert(id);
    }
  }

void Simulation::post(std::string address, std::string emitter, uint64_t due,bool reverse) {
  if(address.empty()) throw std::invalid_argument("empty event address");
  if(nextEvent==UINT64_MAX) throw std::overflow_error("event sequence exhausted");
  auto& pending=current().pending;
  const auto seq=nextEvent++;
  pending.emplace(std::pair{due,seq},Event{std::move(address),std::move(emitter),due,seq,reverse});
  }

void Simulation::postTrigger(const TriggerEvent& e) {
  if(nextEvent==UINT64_MAX) throw std::overflow_error("event sequence exhausted");
  const auto seq=nextEvent++;
  Event event{e.target,e.emitter,e.timeBarrier,seq,e.type==TriggerEvent::T_Untrigger};
  event.type=e.type;
  event.message=e.move.msg;
  event.key=e.move.key;
  current().pending.emplace(std::pair{event.due,seq},std::move(event));
  }

static TriggerEvent nativeEvent(const Event& e) {
  TriggerEvent out(e.address,e.emitter,e.due,e.type);
  out.move={e.message,e.key};
  return out;
  }

std::vector<TriggerEvent> Simulation::pendingTriggers() const {
  std::vector<TriggerEvent> result;
  for(const auto& [order,event]:worlds.at(active).pending)
    if(!event.recipient) result.push_back(nativeEvent(event));
  return result;
  }

std::vector<Event> Simulation::takeDue(uint64_t gameTime) {
  if(ticking || gameTime<now) throw std::invalid_argument("invalid simulation tick");
  now=gameTime;
  auto& w=current();
  // Freeze this tick's batch. An immediate forward is eligible on the next tick.
  std::vector<Event> batch;
  auto& pending=w.pending;
  while(!pending.empty() && pending.begin()->first.first<=now) {
    batch.push_back(std::move(pending.begin()->second));
    pending.erase(pending.begin());
    }
  return batch;
  }

void Simulation::tickSession(uint64_t time,const std::function<void(const TriggerEvent&)>& deliver) {
  auto batch=takeDue(time);
  ticking=true;
  struct Guard { bool& flag; ~Guard() { flag=false; } } guard{ticking};
  for(const auto& event:batch) {
    if(!event.recipient) deliver(nativeEvent(event));
    else if(find(event.recipient)) dispatchSession(event); // an earlier delivery may have removed it
    }
  }

void Simulation::dispatchSession(const Event& event) {
  std::string error;
  dispatchComponent(event,error);
  if(!error.empty()) Tempest::Log::e("Component ",event.component,": ",error);
  }

std::vector<Delivery> Simulation::tick(uint64_t gameTime) {
  const auto dt=gameTime-now;
  auto batch=takeDue(gameTime);
  ticking=true;
  struct Guard { bool& flag; ~Guard() { flag=false; } } guard{ticking};
  auto& w=current();
  advanceMechanisms(dt);
  std::vector<Delivery> out;
  for(const auto& event:batch) {
    if(event.recipient) {
      auto& delivery=out.emplace_back(Delivery{event,event.recipient,Handler::Component});
      dispatchComponent(event,delivery.error);
      continue;
      }
    const auto group=w.routes.find(event.address);
    if(group==w.routes.end()) continue;
    const bool routed=std::ranges::any_of(group->second.triggers,[](const Receiver& r) {
      return r.handler!=Handler::Interact;
      });
    for(const auto& receiver:group->second.triggers) {
      if(routed && receiver.handler==Handler::Interact) continue;
      if(receiver.handler==Handler::Component) {
        Event named{receiver.event,event.emitter,event.due,event.sequence,event.reverse,receiver.id,receiver.target};
        auto& delivery=out.emplace_back(Delivery{std::move(named),receiver.id,Handler::Component});
        dispatchComponent(delivery.event,delivery.error);
        continue;
        }
      if(receiver.handler==Handler::ToggleLight) {
        auto& light=w.live(receiver.id).light.value();
        light=!light;
        }
      else if(receiver.handler==Handler::Signal)
        deliver(receiver.id,TriggerEvent(event.address,event.emitter,event.reverse ? TriggerEvent::T_Untrigger : TriggerEvent::T_Trigger));
      else if(receiver.handler==Handler::Interact)
        interact(receiver.id,event.reverse,0);
      else post(receiver.target,event.address,now);
      out.push_back({event,receiver.id,receiver.handler});
      }
    if(group->second.triggers.empty())
      for(auto id:group->second.sounds) {
        setSound(id,true);
        out.push_back({event,id,Handler::ActivateSound});
        }
    }
  ticking=false;
  if(!destination.empty()) enter(std::exchange(destination,{}));
  return out;
  }

}
