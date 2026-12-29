#include "bullet.h"

#include <Tempest/Log>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <unordered_map>

#include "graphics/visualfx.h"
#include "game/gamerules.h"
#include "game/serialize.h"
#include "world/arrowdepth.h"
#include "physics/dynamicworld.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/objects/interactive.h"
#include "world.h"
#include "world/benchhooks.h"
#include "settings.h"

using namespace Tempest;

namespace {
uint32_t savedProjectileItem(World& world,Serialize& in) {
  std::string symbol;
  in.read(symbol);
  const auto id=world.rules().findSymbolIndex(symbol);
  if(symbol.empty() || id>=uint32_t(-1))
    throw std::runtime_error("Unknown projectile item: "+symbol);
  return uint32_t(id);
  }
}

Bullet::Bullet(World& owner, const Item& itm, const Vec3& pos)
  :wrld(&owner),itemClass(uint32_t(itm.clsId())) {
  visualName = itm.handle().visual;
  obj = wrld->physic()->bulletObj(this);
  if(itm.isSpellOrRune()) {
    obj->setSpellId(itm.spellId());
    }

  if(itm.isSpellOrRune()) {
    material   = ItemMaterial::MAT_COUNT;
    int32_t id = itm.spellId();
    const VisualFx* vfx = owner.rules().spellVfx(id);
    if(vfx!=nullptr) {
      auto e = Effect(*vfx,owner,pos,SpellFxKey::Cast);
      setView(std::move(e));
      }
    } else {
    material = uint8_t(itm.handle().material);
    // the item's view with its effect, as the arrow in the hand: shot, Gothic's SetLevel(2)
    setView(ItemView(owner,itm.handle()));
    view.setLevel(2);
    }

  setPosition(pos);
  }

Bullet::Bullet(World& owner,Serialize& in)
  :Bullet(owner,Item(owner,savedProjectileItem(owner,in),Item::T_Inventory),Vec3()) {
  modkit::EntityId shooter,aim,dodger;
  Vec3 pos,dir;
  float length=0,range=0;
  uint32_t hits=0;
  bool detached=false;
  in.read(shooter.raw,aim.raw,dodger.raw,pos,dir,length,range,hits,dmg.val,hitCh,precise,drawK,landed,spellPhysicsApplied,
          detached,elapsed,flightMs,aimed,aimPosition,aimContact,aimZone,clearSpellPath);
  if(!std::isfinite(pos.quadLength()) || !std::isfinite(dir.quadLength()) || !std::isfinite(length) ||
     !std::isfinite(range) || !std::isfinite(elapsed) || !std::isfinite(flightMs) || hits>3 ||
     !std::isfinite(clearSpellPath) || clearSpellPath<0 || clearSpellPath>10000.f ||
     (!isSpell() && clearSpellPath!=0) || !std::isfinite(aimPosition.quadLength()) || !std::isfinite(aimContact.quadLength()) ||
     aimZone>HitZones::Limb || length<0 || length>10000 || elapsed<0 || elapsed>flightMs)
    throw std::runtime_error("Invalid projectile flight");
  // A removed shooter no longer owns a shot. Never bind to the actor that
  // replaced it in the active array.
  auto* source=owner.activeActor(shooter);
  if(!source) {
    flg=Stopped;
    return;
    }
  setOrigin(source);
  intended.reset();
  passedDodger=owner.activeActor(dodger);
  if(auto* target=owner.activeActor(aim))
    intended=target->handlePtr();
  setPosition(pos);
  setDirection(dir);
  setTargetRange(range);
  obj->addPathLen(length);
  for(uint32_t i=0;i<hits;++i)
    obj->addHit();
  if(detached && owner.npcPhysicsStreaming())
    setRemote(true);
  else if(detached) {
    // A save may be opened with streaming disabled. Resume at the current
    // flight time instead of replaying the launch or parking the shot forever.
    const auto gravity=isSpell() ? 0.f : DynamicWorld::gravity;
    obj->addPathLen(elapsed*obj->speed());
    setPosition(pos+dir*elapsed-Vec3(0,.5f*gravity*elapsed*elapsed,0));
    setDirection(dir-Vec3(0,gravity*elapsed,0));
    elapsed=flightMs=0;
    }
  }

void Bullet::save(Serialize& out) const {
  // A projectile can outlive the shooter or the last actor that dodged it.
  const auto id=[this](const Npc* npc) {
    const auto* active=wrld->npcById(wrld->npcId(npc));
    return active ? active->entityId().raw : uint64_t(0);
    };
  out.write(std::string(wrld->rules().symbolName(itemClass)),id(ow),id(destination()),id(passedDodger),
            position(),direction(),pathLength(),obj->targetRange(),uint32_t(obj->hitCount()),
            dmg.val,hitCh,precise,drawK,landed,spellPhysicsApplied,bool(remote),elapsed,flightMs,aimed,
            aimPosition,aimContact,aimZone,clearSpellPath);
  }

Npc* Bullet::destination() const {
  const auto record=intended.lock();
  return record ? wrld->rules().findNpc(record.get()) : nullptr;
  }

void Bullet::setRemote(bool value) {
  auto* old=obj;
  if(value) {
    remote=std::make_unique<DynamicWorld::BulletBody>(nullptr,nullptr);
    obj=remote.get();
    } else {
    obj=wrld->physic()->bulletObj(this);
    }
  obj->setSpellId(old->spellId());
  obj->setPosition(old->position());
  obj->setDirection(old->direction());
  obj->setTargetRange(old->targetRange());
  obj->addPathLen(old->pathLength());
  for(int i=0;i<old->hitCount();++i)
    obj->addHit();
  if(value)
    wrld->physic()->deleteObj(old);
  else
    remote.reset();
  }

void Bullet::beforeTerrainChange() {
  if(!precise || isSpell() || isFinished() || !wrld->npcPhysicsStreaming() ||
     obj->speed()<=1.e-5f || pathLength()>=10000.f)
    return;
  projectFlight();
  }

void Bullet::projectFlight() {
  const auto start=position();
  const auto v=direction();
  const float horizontal=v.x*v.x+v.z*v.z;
  const float gravity=isSpell() ? 0.f : DynamicWorld::gravity;
  const auto at=[&](float t){ return start+v*t-Vec3(0,.5f*gravity*t*t,0); };
  elapsed=0;
  flightMs=(10000.f-pathLength())/obj->speed();
  aimed=false;
  aimZone=HitZones::None;
  if(auto* target=destination();target && horizontal>1.e-8f) {
    const auto delta=target->collosionCenter()-start;
    const auto t=(delta.x*v.x+delta.z*v.z)/horizontal;
    if(t>0 && t<=flightMs) {
      aimed=true;
      if(precise) {
        // A logical shot owns its hit test. Reconstructing the target's
        // animation on load must not turn a torso hit into a limb hit.
        aimPosition=target->position();
        const float half=std::max(100.f,target->navigationCapsule().x)/obj->speed();
        const auto from=at(std::max(0.f,t-half));
        const auto to=at(std::min(flightMs,t+half));
        float distance=0;
        aimZone=target->rayHitZone(from,to,distance);
        if(aimZone!=HitZones::None)
          aimContact=from+Vec3::normalize(to-from)*distance;
        }
      flightMs=t;
      }
    }
  // Only carry a confirmed contact across eviction. A missing tile is not a clear ray.
  if(aimZone!=HitZones::None) {
    auto& world=*wrld->physic();
    if(!world.terrainReady(start,aimContact) || world.rayStatic(start,aimContact).hasCol)
      aimZone=HitZones::None;
    else {
      verifiedStart=start;
      verifiedVelocity=v;
      }
    }
  }

void Bullet::updateStreaming(std::span<const Vec3> centers,uint64_t dt) {
  // Keep detached shots advancing even after the last participant leaves.
  if(centers.empty() && !remote && !wrld->emptyPhysicsWindow())
    return;
  const auto start=position();
  if(!remote)
    for(const auto& focus:centers)
      if(NpcSimTiers::inPhysicsRange(focus,start))
        return;
  const auto v=direction();
  const float horizontal=v.x*v.x+v.z*v.z;
  const float gravity=isSpell() ? 0.f : DynamicWorld::gravity;
  const auto at=[&](float t){ return start+v*t-Vec3(0,.5f*gravity*t*t,0); };
  if(!remote) {
    if(obj->speed()<=1.e-5f || pathLength()>=10000.f) {
      onStop();
      return;
      }
    const auto* target=destination();
    if(aimZone==HitZones::None || verifiedStart!=start || verifiedVelocity!=v || !target ||
       target->position()!=aimPosition || wrld->physic()->terrainReady(start,aimContact))
      projectFlight();
    setRemote(true);
    }

  // Solve the earliest entry into any interaction disk. Advance the shot once.
  float until=flightMs;
  bool entering=false;
  for(const auto& focus:centers) {
    const Vec3 delta=start-focus;
    const float r=NpcSimTiers::PhysicsRadius;
    const float b=delta.x*v.x+delta.z*v.z;
    const float c=delta.x*delta.x+delta.z*delta.z-r*r;
    const float disc=b*b-horizontal*c;
    if(horizontal>1.e-8f && disc>=0) {
      const float root=std::sqrt(disc);
      const float entry=std::max(elapsed,(-b-root)/horizontal);
      if(entry<=until && entry<=(-b+root)/horizontal) {
        until=entry;
        entering=true;
        }
      }
    else if(horizontal<=1.e-8f && c<=0) {
      until=elapsed;
      entering=true;
      }
    }
  const float before=elapsed;
  if(elapsed<until) {
    elapsed=std::min(flightMs,elapsed+float(dt));
    if(elapsed<until || entering)
      return;
    }
  const auto end=at(until);
  auto& world=*wrld->physic();
  auto* target=aimed && !entering ? destination() : nullptr;
  if(precise && target && !target->isDown()) {
    if((target->position()-aimPosition).quadLength()<1.f) {
      if(aimZone!=HitZones::None && (!world.terrainReady(start,aimContact) || !world.rayStatic(start,aimContact).hasCol)) {
        obj->addPathLen((aimContact-start).length());
        setPosition(aimContact);
        setDirection(v-Vec3(0,gravity*until,0));
        zone=HitZones::Zone(aimZone);
        onCollide(*target);
        }
      onStop();
      return;
      }
    // The navigation capsule excludes the shoulders and head. At the
    // deadline reconstruct the final ballistic segment and test the pose,
    // clipping against the wall before consulting the hit zones.
    const auto from=at(before);
    auto to=at(std::min(before+float(dt),(10000.f-pathLength())/obj->speed()));
    if(world.terrainReady(start,from) && world.terrainReady(from,to) &&
       (before==0 || !world.rayStatic(start,from).hasCol)) {
      if(const auto obstacle=world.rayStatic(from,to);obstacle.hasCol)
        to=obstacle.v;
      obj->addPathLen(before*obj->speed());
      setPosition(from);
      setDirection(v-Vec3(0,gravity*before,0));
      if(from!=to)
        onCollidePrecise(*target,from,to);
      }
    onStop();
    return;
    }
  if(until>0) {
    // When the previous window has been evicted, a straight spell can
    // finish only the part of its path verified while the caster was near.
    const bool clear=world.terrainReady(start,end) ? !world.rayStatic(start,end).hasCol :
                     clearSpellPath>0 && pathLength()+until*obj->speed()<=clearSpellPath+0.1f;
    if(!clear) {
      onStop();
      return;
      }
    }
  obj->addPathLen(until*obj->speed());
  setPosition(end);
  setDirection(v-Vec3(0,gravity*until,0));
  if(entering) {
    setRemote(false);
    aimZone=HitZones::None;
    elapsed=flightMs=0;
    return;
    }
  // Recheck identity and placement at the deadline, including teleports.
  if(target && !target->isDown()) {
    const auto offset=target->collosionCenter()-end;
    // Match NpcBodyList::rayTest's expanded collision box. The narrower
    // navigation capsule represents the feet and misses chest-high spells.
    const auto* bounds=target->bBoxCol();
    const auto size=(bounds ? bounds[1]-bounds[0] : Vec3(70,180,70))+obj->targetRange();
    if(size.x>0 && size.y>0 && size.z>0 &&
       Vec3(offset.x/size.x,offset.y/size.y,offset.z/size.z).quadLength()<=1.f)
      onCollide(*target);
    }
  onStop();
  }

Bullet::~Bullet() {
  vfx.setBullet(nullptr,*wrld);
  if(!remote)
    wrld->physic()->deleteObj(obj);
  }

void Bullet::setPosition(const Tempest::Vec3& p) {
  obj->setPosition(p);
  updateMatrix();
  }

void Bullet::setPosition(float x, float y, float z) {
  obj->setPosition(Vec3(x,y,z));
  updateMatrix();
  }

void Bullet::setDirection(const Tempest::Vec3& dir) {
  obj->setDirection(dir);
  updateMatrix();
  }

void Bullet::setTargetRange(float t) {
  obj->setTargetRange(t);
  }

void Bullet::setView(ItemView&& m) {
  view = std::move(m);
  updateMatrix();
  }

void Bullet::setView(Effect &&p) {
  vfx = std::move(p);
  vfx.setActive(true);
  vfx.setLooped(true);
  vfx.setBullet(this,*wrld);
  vfx.setPhysicsDisable();
  updateMatrix();
  }

bool Bullet::isSpell() const {
  return obj->isSpell();
  }

int32_t Bullet::spellId() const {
  return obj->spellId();
  }

void Bullet::setOrigin(Npc *n) {
  ow = n;
  if(wrld->npcPhysicsStreaming() && n && n->target())
    intended=n->target()->handlePtr();
  vfx.setOrigin(n);
  }

Npc *Bullet::origin() const {
  return ow;
  }

void Bullet::forgetTarget(const Npc& npc) {
  if(destination()==&npc) {
    intended.reset();
    aimZone=HitZones::None;
    aimed=false;
    vfx.setTarget(nullptr);
    }
  }

void Bullet::setTarget(Npc* n) {
  if(wrld->npcPhysicsStreaming() && n) {
    if(destination()!=n)
      aimZone=HitZones::None;
    intended=n->handlePtr();
    clearSpellPath=0;
    if(isSpell() && wrld->physic()->movingTerrain()) {
      // The target may be standing on a different floor. Check the actual
      // launch ray through its horizontal position, not a ray to its feet.
      const auto from=position(), v=direction(), delta=n->collosionCenter()-from;
      const float horizontal=v.x*v.x+v.z*v.z;
      if(horizontal>1.e-8f) {
        const float t=(delta.x*v.x+delta.z*v.z)/horizontal;
        const float distance=t*obj->speed();
        const auto to=from+v*t;
        if(t>0 && distance<=10000.f && wrld->physic()->terrainReady(from,to) &&
           !wrld->physic()->rayStatic(from,to).hasCol)
          clearSpellPath=distance;
        }
      }
    }
  vfx.setTarget(n);
  }

ItemMaterial Bullet::itemMaterial() const {
  if(material>=ItemMaterial::MAT_COUNT)
    return ItemMaterial::MAT_WOOD;
  return ItemMaterial(material);
  }

bool Bullet::isFinished() const {
  if((flags()&Bullet::Stopped)!=Bullet::Stopped)
    return false;
  return true;
  }

float Bullet::pathLength() const {
  return obj->pathLength();
  }

bool Bullet::onEffectCollide(Npc& other) {
  const bool ret = onCollide(other);
  if(ret)
    onStop();
  return ret;
  }

void Bullet::onStop() {
  if(precise && zone==HitZones::None && !landed && !isFinished()) {
    const auto p = obj->position();
    char buf[160];
    const auto by = Bench::who(origin());
    std::snprintf(buf,sizeof(buf),"arrow missed: flew out at %.0f %.0f %.0f, flew %.0f cm, by %.*s",p.x,p.y,p.z,double(pathLength()),
                  int(by.size()),by.data());
    Bench::note(buf);
    }
  flg = Flg(flg|Stopped);
  updateMatrix();
  }

Tempest::Vec3 Bullet::position() const {
  return obj!=nullptr ? obj->position() : Tempest::Vec3();
  }

Tempest::Vec3 Bullet::direction() const {
  return obj!=nullptr ? obj->direction() : Tempest::Vec3();
  }

void Bullet::onMove() {
  updateMatrix();
  if(!isSpell() && Bench::isActive()) {
    const auto p = position();
    Bench::arrowAt(this,p.x,p.y,p.z);
    }
  }

bool Bullet::stopsAtWorldHit() const {
  return !isSpell() && Settings::physicsFlags().arrowSticking;
  }

void Bullet::onSpellWorldHit(const DynamicWorld::BulletWorldHit& hit) {
  impactAt = hit.point;
  impactOwner = hit.bone;
  impactKnown = true;
  onCollide(hit.material);
  }

ItemView&& Bullet::stuckView() {
  view.fadeEffectIn(StuckEffectMs);
  return std::move(view);
  }

void Bullet::hitLevel() {
  if(view.level()<3)
    view.setLevel(3);
  }

void Bullet::onWorldHit(const DynamicWorld::BulletWorldHit& hit) {
  hitLevel();
  Bench::ownMeshArrowHit(hit.movable!=nullptr ? hit.movable->zenId : uint32_t(-1),hit.point,hit.normal);
  impactAt = hit.point;
  impactOwner = hit.bone;
  impactKnown = true;
  auto matrix = obj->matrix();
  // the visible arrow only: its tip past the hit point (world/arrowdepth)
  const float tip = ArrowDepth::tipLength(view.protoMesh());
  if(auto* npc = wrld->npcForRagdoll(hit.ragdoll)) {
    npc->addCorpseArrowImpulse(*this);
    auto inBody = matrix;
    ArrowDepth::sink(inBody,hit.point,ArrowDepth::Body,tip);
    // the bone by the hit, not by the moved mesh's origin
    if(npc->stickArrow(stuckView(),hit.bone,inBody,visualName,&hit.point)) {
      char buf[160];
      const auto who = Bench::who(npc);
      std::snprintf(buf,sizeof(buf),"arrow stuck corpse %.*s bone %zu",int(who.size()),who.data(),hit.bone);
      Bench::note(buf);
      return;
      }
    }
  auto sightNormal = hit.normal;
  if(Tempest::Vec3::dotProduct(sightNormal,hit.incoming)>0.f)
    sightNormal = -sightNormal;
  const auto sightPoint = hit.point+sightNormal*3.f;
  const auto surface = hit.vob!=nullptr && hit.vob->isDoor() ? "door" :
                       (std::abs(hit.normal.y)<.7f ? "wall" : "ground");
  // without a tip's length the arrow stays as before, turned as well
  if(tip>0.f)
    ArrowDepth::faceSurface(matrix,hit.incoming,-sightNormal);
  ArrowDepth::sink(matrix,hit.point,ArrowDepth::world(hit.material),tip);
  if(wrld->stickArrow(stuckView(),matrix,visualName,hit.movable,origin(),&sightPoint,surface)) {
    char buf[256];
    std::snprintf(buf,sizeof(buf),"arrow stuck world: at %.9g %.9g %.9g normal %.9g %.9g %.9g material %u tip %.9g",
                  double(hit.point.x),double(hit.point.y),double(hit.point.z),
                  double(hit.normal.x),double(hit.normal.y),double(hit.normal.z),unsigned(hit.material),double(tip));
    Bench::note(buf);
    }
  }

void Bullet::onCollide(asset::MaterialGroup matId) {
  if(isFinished())
    return;
  updateMatrix(); // the effects play where it came to, not where the step began
  applySpellPhysics(nullptr);
  if(precise && zone==HitZones::None && !landed) {
    // where it came down first: it may glance off stone and fly on
    landed = true;
    const auto p = obj->position();
    char buf[160];
    const auto by = Bench::who(origin());
    std::snprintf(buf,sizeof(buf),"arrow missed: came down at %.0f %.0f %.0f, flew %.0f cm, by %.*s",p.x,p.y,p.z,double(pathLength()),
                  int(by.size()),by.data());
    Bench::note(buf);
    }
  hitLevel();
  if(matId != asset::MaterialGroup::NONE) {
    if(material < ItemMaterial::MAT_COUNT) {
      auto s = wrld->addLandHitEffect(ItemMaterial(material),matId,obj->matrix());
      s.play();
      }
    }
  Effect::onCollide(*wrld,vfx.handle(),obj->position(),nullptr,ow,spellId());
  vfx.setLooped(false);
  vfx.setPhysicsDisable();
  wrld->runEffect(std::move(vfx));
  }

bool Bullet::meetsPrecise(Npc& npc, const Vec3& from, const Vec3& to, float& distance) const {
  if(&npc==origin() || &npc==passedDodger)
    return false;
  const auto z = npc.rayHitZone(from,to,distance);
  if(z==HitZones::None)
    return false;
  if(Bench::isActive()) {
    const auto who = Bench::who(&npc);
    const auto by  = Bench::who(origin());
    char buf[200];
    std::snprintf(buf,sizeof(buf),"arrow meets %.*s: %.*s at %.1f cm, by %.*s",int(who.size()),who.data(),
                  int(HitZones::name(z).size()),HitZones::name(z).data(),double(pathLength()+distance),
                  int(by.size()),by.data());
    Bench::note(buf);
    }
  return true;
  }

bool Bullet::onCollidePrecise(Npc& npc, const Vec3& from, const Vec3& to) {
  if(&npc==origin() || isFinished() || &npc==passedDodger)
    return false;
  // between the arm and the trunk, over the head: past it
  float t = 0;
  size_t bone = size_t(-1);
  const auto z = npc.rayHitZone(from,to,t,&bone);
  if(z==HitZones::None)
    return false;
  zone = z;
  impactOwner = bone;
  impactAt = from+Vec3::normalize(to-from)*t;
  impactKnown = true;
  const int32_t hp = npc.attribute(ATR_HITPOINTS);
  const bool    ret = onCollide(npc);
  if(!ret && &npc==passedDodger) {
    if(Bench::isActive()) {
      const auto who = Bench::who(&npc);
      const auto by  = Bench::who(origin());
      char buf[256];
      std::snprintf(buf,sizeof(buf),"arrow passed %.*s: inside its dodge window, flies on, by %.*s",
                    int(who.size()),who.data(),int(by.size()),by.data());
      Bench::note(buf);
      }
    return false;
    }
  if(Bench::isActive()) {
    const auto p   = from + Vec3::normalize(to-from)*t;
    const auto who = Bench::who(&npc);
    const auto by  = Bench::who(origin());
    char buf[256];
    std::snprintf(buf,sizeof(buf),"arrow hit %.*s: %.*s, hp %d -> %d, draw %.2f, flew %.0f cm, at %.0f %.0f %.0f, by %.*s",
                  int(who.size()),who.data(),int(HitZones::name(z).size()),HitZones::name(z).data(),
                  int(hp),int(npc.attribute(ATR_HITPOINTS)),double(drawK),double(pathLength()+t),p.x,p.y,p.z,
                  int(by.size()),by.data());
    Bench::note(buf);
    }
  return ret;
  }

bool Bullet::onCollide(Npc& npc) {
  if(&npc==origin() || isFinished() || &npc==passedDodger)
    return false;
  updateMatrix();

  // An arrow or a bolt into a dodger inside the dodge's window: takeDamage refuses it (and logs it); it is not
  // pinned into the body and does not stop, it flies on as a miss. A spell still bursts there, harmless.
  const bool passes = !isSpell() && npc.isMeleeDodgeInvulnerable();
  if(ow!=nullptr) {
    // no damage between ally npc's, only emit pfx effect
    const bool friendlyFire = wrld->rules().isFriendlyFire(*ow, npc);
    if(!friendlyFire) {
      if(isSpell())
        npc.takeDamage(*ow,this,vfx.handle(),spellId()); else
        npc.takeDamage(*ow,this);
      }
    }
  if(passes) {
    passedDodger = &npc;
    zone         = HitZones::None;
    impactOwner  = size_t(-1);
    impactKnown  = false;
    return false;
    }
  hitLevel();
  applySpellPhysics(&npc);
  vfx.setKey(*wrld,SpellFxKey::Collide);
  vfx.setLooped(false);
  vfx.setPhysicsDisable();
  wrld->runEffect(std::move(vfx));
  if(npc.logicalPhysics())
    return true;

  // where the tip goes: 12 cm past the entry into the hit zone, at the body's centre when that is unknown
  float depth = ArrowDepth::Body;
  if(stopsAtWorldHit() && !impactKnown) {
    // Damage and the existing physical reaction consumed the legacy impact
    // metadata above. Resolve this additional frame only for the visual pin.
    // The contact with the box may be as far as the middle of the body or behind it: the ray starts before the body.
    const auto dir  = direction();
    const auto way  = dir.length()>1.e-3f ? Vec3::normalize(dir) : Vec3();
    const auto from = position()-way*200.f;
    float distance = 0;
    size_t bone = size_t(-1);
    if(way!=Vec3() && npc.rayHitZone(from,from+way*700.f,distance,&bone)!=HitZones::None) {
      impactOwner = bone;
      impactAt = from+way*distance;
      }
    else {
      impactAt = npc.collosionCenter();
      depth    = 0;
      }
    impactKnown = true;
    }

  if(stopsAtWorldHit()) {
    auto matrix = obj->matrix();
    const auto point = impactPoint();
    matrix.set(3,0,point.x);
    matrix.set(3,1,point.y);
    matrix.set(3,2,point.z);
    ArrowDepth::sink(matrix,point,depth,ArrowDepth::tipLength(view.protoMesh()));
    if(npc.stickArrow(stuckView(),impactOwner,matrix,visualName,&point)) {
      Npc::ArrowPinProbe pin;
      npc.stuckArrowProbe(npc.stuckArrowCount()-1,pin);
      char buf[160];
      const auto who = Bench::who(&npc);
      std::snprintf(buf,sizeof(buf),"arrow stuck npc %.*s bone %zu",int(who.size()),who.data(),pin.bone);
      Bench::note(buf);
      }
    }
  return true;
  }

void Bullet::updateMatrix() {
  if(obj==nullptr)
    return;
  auto mat = obj->matrix();
  view.setObjMatrix(mat);
  // HACK: lighting bolt spell
  mat.rotateOY(90);
  vfx.setObjMatrix(mat);
  // vfx .setTarget(obj->position()+obj->direction());
  }

void Bullet::applySpellPhysics(Npc* target) {
  if(!isSpell() || spellPhysicsApplied || !Settings::physicsFlags().spellPhysics)
    return;
  const auto kind = wrld->rules().physicalSpell(spellId());
  if(kind!=::PhysicalSpell::WindFist && kind!=::PhysicalSpell::Fireball)
    return;
  spellPhysicsApplied = true;
  const auto point = target!=nullptr ? target->collosionCenter() : impactPoint();
  wrld->applySpellImpact(spellId(),point,origin(),target);
  }

// Opt-in flight evidence; observes the queries and callbacks used by the actual
// projectile instead of issuing extra collision tests or consuming random draws.
namespace ArrowTrace {
struct Output {
  Output() {
    const auto* path=std::getenv("JIVAT_ARROW_TRACE");
    if(path!=nullptr && path[0]!='\0')
      file=std::fopen(path,"w");
    if(file!=nullptr)
      std::fputs("id,step,game_ms,phase,dt,x,y,z,dx,dy,dz,path_cm,bounces,range_cm,spell,precise,stopped,origin,target,target_x,target_y,target_z,npc,npc_x,npc_y,npc_z,has_hit,fraction,hit_x,hit_y,hit_z,nx,ny,nz,material,category,reflect_threshold,hit_limit,path_limit,living_bodies,arrow_physics,arrow_sticking\n",file);
    }
  ~Output() { if(file!=nullptr) std::fclose(file); }
  std::FILE* file=nullptr;
  uint64_t next=0;
  std::unordered_map<const void*,uint64_t> ids;
  };

inline Output& output() {
  static Output value;
  return value;
  }

struct Writer final : DynamicWorld::BulletTrace {
void forget(const DynamicWorld::BulletBody& body) override {
  auto& out=output();
  if(out.file!=nullptr) out.ids.erase(&body);
  }

void write(const DynamicWorld::BulletBody& body, DynamicWorld::BulletCallback* callback,
           const char* phase, uint64_t dt, const void* npcPtr,
           bool hasHit, float fraction,
           Tempest::Vec3 hit, Tempest::Vec3 normal, unsigned material, unsigned category) override {
  auto& out=output();
  if(out.file==nullptr) return;
  const auto* npc=static_cast<const Npc*>(npcPtr);
  const auto* bullet=dynamic_cast<const Bullet*>(callback);
  auto* origin=bullet!=nullptr ? bullet->origin() : nullptr;
  const auto* target=origin!=nullptr ? origin->target() : nullptr;
  auto [entry,inserted]=out.ids.try_emplace(&body,0);
  if(inserted) entry->second=++out.next;
  const auto p=body.position(), d=body.direction();
  const auto tp=target!=nullptr ? target->collosionCenter() : Tempest::Vec3{};
  const auto np=npc!=nullptr ? npc->collosionCenter() : Tempest::Vec3{};
  const auto by=Bench::who(origin), at=Bench::who(target), who=Bench::who(npc);
  std::fprintf(out.file,"%llu,%llu,%llu,%s,%llu,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%d,%.9g,%d,%d,%d,%.*s,%.*s,%.9g,%.9g,%.9g,%.*s,%.9g,%.9g,%.9g,%d,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%u,%u,%.9g,%d,%d,%d,%d,%d\n",
    static_cast<unsigned long long>(entry->second),static_cast<unsigned long long>(Bench::stepCount()),
    static_cast<unsigned long long>(origin!=nullptr ? origin->world().tickCount() : 0),phase,
    static_cast<unsigned long long>(dt),double(p.x),double(p.y),double(p.z),
    double(d.x),double(d.y),double(d.z),double(body.pathLength()),body.hitCount(),double(body.targetRange()),
    int(body.isSpell()),int(callback!=nullptr && callback->isPrecise()),int(bullet!=nullptr && bullet->isFinished()),
    int(by.size()),by.data(),int(at.size()),at.data(),double(tp.x),double(tp.y),double(tp.z),
    int(who.size()),who.data(),double(np.x),double(np.y),double(np.z),int(hasHit),double(fraction),
    double(hit.x),double(hit.y),double(hit.z),double(normal.x),double(normal.y),double(normal.z),material,category,
    double(body.speed()*fraction),int(body.hitCount()>3),int(body.pathLength()>10000),
    Settings::getI("GAME","living_bodies"),Settings::getI("GAME","arrow_physics"),
    Settings::getI("GAME","arrow_sticking"));
  std::fflush(out.file);
  }
};

DynamicWorld::BulletTrace* hook() {
  const auto* path=std::getenv("JIVAT_ARROW_TRACE");
  if(path==nullptr || path[0]=='\0') return nullptr;
  static Writer value;
  return &value;
  }
}
