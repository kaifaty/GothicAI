#include "world.h"

#include "asset/material.h"
#include "game/bodycontroller.h"
#include "game/gamerules.h"
#include "game/guildtraits.h"
#include "game/inventory.h"
#include "game/physicssave.h"
#include "game/serialize.h"
#include "graphics/itemview.h"
#include "graphics/meshobjects.h"
#include "physics/dynamicworld.h"
#include "settings.h"
#include "world/benchhooks.h"
#include "world/bloodstains.h"
#include "world/bodytraces.h"
#include "world/movablevobs.h"
#include "world/objects/npc.h"
#include "world/records/npcrecord.h"
#include "world/simhooks.h"
#include "world/worldobjects.h"

#include <Tempest/Log>
#include <Tempest/Matrix4x4>
#include <Tempest/Vec>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {


std::string_view traceObjectName(std::string_view what, bool arrow = false) {
  if(arrow) {
    if(what=="door")     return "стрела в двери";
    if(what=="table")    return "стрела в столе";
    if(what=="barrel")   return "стрела в бочке";
    if(what=="crate")    return "стрела в ящике";
    if(what=="cupboard") return "стрела в шкафу";
    if(what=="wall")     return "стрела в стене";
    return "стрела";
    }
  if(what=="table")    return "стол";
  if(what=="barrel")   return "бочка";
  if(what=="crate")    return "ящик";
  if(what=="cupboard") return "шкаф";
  return "предмет";
  }

std::string_view brokenObjectName(std::string_view what) {
  if(what=="crate")  return "обломки ящика";
  if(what=="barrel") return "обломки бочки";
  if(what=="fence")  return "сломанный забор";
  return "обломки предмета";
  }

int64_t traceTime(const World& world) {
  const auto now = world.time();
  return now.day()*24*60+now.hour()*60+now.minute();
  }

Tempest::Vec3 tracePoint(const Tempest::Matrix4x4& matrix, Tempest::Vec3 point) {
  matrix.project(point);
  return point;
  }

}

bool World::stickArrow(ItemView&& arrow, const Tempest::Matrix4x4& worldMatrix,
                      std::string_view visual, std::shared_ptr<const DynamicWorld::MovableVobPose> movable,
                      const Npc* culprit, const Tempest::Vec3* sightPoint, std::string_view surface) {
  if(arrow.isEmpty() || !Settings::physicsFlags().arrowSticking || (movable!=nullptr && movable->broken))
    return false;
  if(stuckArrows.size()>=512)
    stuckArrows.erase(stuckArrows.begin());
  arrow.setObjMatrix(worldMatrix);
  StuckArrow pin;
  pin.mesh = std::move(arrow);
  pin.visual = std::string(visual);
  pin.local = worldMatrix;
  pin.traceId = nextArrowTraceId++;
  pin.appearedAt = traceTime(*this);
  pin.surface = std::string(surface);
  pin.sightPoint = sightPoint!=nullptr ? *sightPoint : Tempest::Vec3(worldMatrix.at(3,0),worldMatrix.at(3,1),worldMatrix.at(3,2));
  if(culprit!=nullptr) {
    if(culprit->isPlayer())
      pin.culprit = "PLAYER";
    else if(auto symbol = rules().symbolName(culprit->instanceSymbol()); !symbol.empty())
      pin.culprit = symbol;
    }
  if(movable!=nullptr) {
    pin.local = movable->transform;
    pin.local.inverse();
    pin.local.project(pin.sightPoint);
    pin.local.mul(worldMatrix);
    pin.movable = movable;
    pin.attached = true;
    if(const auto* rule = MovableVobs::classifyVisual(movable->visual))
      pin.surface = rule->className;
    }
  stuckArrows.push_back(std::move(pin));
  return true;
  }

bool World::stuckArrowTransform(size_t index, Tempest::Matrix4x4& out) const {
  if(index>=stuckArrows.size() || stuckArrows[index].mesh.isEmpty())
    return false;
  out = stuckArrows[index].mesh.view().node(0).position();
  return true;
  }

bool World::stuckArrowAttachment(size_t index, uint32_t& zenId, Tempest::Matrix4x4& local) const {
  if(index>=stuckArrows.size())
    return false;
  const auto& pin = stuckArrows[index];
  auto pose = pin.movable.lock();
  if(!pin.attached || pose==nullptr || pose->broken)
    return false;
  zenId = pose->zenId;
  local = pin.local;
  return true;
  }

std::vector<World::PhysicsTrace> World::physicsTraces(const Tempest::Vec3* viewer, float range) const {
  std::vector<PhysicsTrace> result;
  if(Settings::physicsFlags().arrowSticking) {
    for(const auto& pin:stuckArrows) {
      auto pose = pin.movable.lock();
      if(pin.mesh.isEmpty() || (pin.attached && pose==nullptr) ||
         (!pin.attached && (pin.surface=="ground" || pin.surface=="unknown")))
        continue;
      PhysicsTrace trace;
      trace.id = wname+":arrow:"+std::to_string(pin.traceId);
      trace.kind = "arrow";
      trace.name = traceObjectName(pin.surface,true);
      trace.position = pin.attached ? tracePoint(pose->transform,pin.sightPoint) : pin.sightPoint;
      trace.sightPoints.fill(trace.position);
      trace.appearedAt = pin.appearedAt;
      trace.culprit = pin.culprit;
      result.push_back(std::move(trace));
      }
    }
  for(const auto& item:wdynamic->movableVobSnapshot()) {
    if((!item.broken && (!item.enabled || !item.trace)) || item.zenId==uint32_t(-1))
      continue;
    PhysicsTrace trace;
    trace.id = wname+":vob:"+std::to_string(item.zenId);
    trace.kind = item.broken ? "broken" : item.tilted ? "tilted" : "moved";
    trace.name = item.broken ? brokenObjectName(item.className) : traceObjectName(item.className);
    const auto center = (item.localBounds[0]+item.localBounds[1])*.5f;
    trace.position = tracePoint(item.transform,center);
    // Broken parents retain their last intact pose: the trace describes where
    // the prop stood, independently of where its surviving pieces roll.
    // Surface samples stay just outside the mesh: a ray to the object's origin
    // would often end inside its own collider and hide a perfectly visible table.
    for(size_t axis=0;axis<3;++axis) {
      auto low = center, high = center;
      if(axis==0) { low.x = item.localBounds[0].x-2.f; high.x = item.localBounds[1].x+2.f; }
      if(axis==1) { low.y = item.localBounds[0].y-2.f; high.y = item.localBounds[1].y+2.f; }
      if(axis==2) { low.z = item.localBounds[0].z-2.f; high.z = item.localBounds[1].z+2.f; }
      trace.sightPoints[axis*2] = tracePoint(item.transform,low);
      trace.sightPoints[axis*2+1] = tracePoint(item.transform,high);
      }
    trace.appearedAt = item.traceTime;
    trace.culprit = item.traceCulprit;
    result.push_back(std::move(trace));
    }
  if(Settings::physicsFlags().bodyTraces) {
    for(size_t i=0;i<wobj.npcCount();++i) {
      const auto& npc   = wobj.npc(i);
      const auto& state = npc.bodyTrace();
      if(state.id==0 || !BodyTraces::isTrace(true,npc.isDead(),npc.isPlayer(),npc.isHuman()))
        continue;
      // The viewer's own range test (npc_view: distance to the trace position) before the
      // bones and strings: the same rows, built only for bodies the viewer can get.
      if(viewer!=nullptr && (npc.position()-*viewer).length()>range)
        continue;
      PhysicsTrace trace;
      trace.id          = bodyTraceId(npc);
      trace.kind        = "body";
      trace.name        = "тело";
      trace.position    = npc.position();
      trace.sightPoints = bodySightPoints(npc);
      trace.appearedAt  = state.diedAt; // -1: a body of an older save, its age unknown
      trace.culprit     = state.culprit;
      if(auto symbol = rules().symbolName(npc.instanceSymbol()); !symbol.empty())
        trace.npc = symbol;
      result.push_back(std::move(trace));
      }
    }
  if(!blood.empty()) {
    // Evidence stains within 2 m of one another are one trace, named by its oldest stain and
    // placed at its largest; a group with the pool of a body still in the world is that body.
    // Grouping runs over every stain, so ids do not depend on the viewer. No culprit: the
    // engine does not record who bled whom.
    const auto present = [this](uint32_t id) { return bodyTraceInWorld(id); };
    for(const auto& group:BloodStains::traceGroups(blood,Settings::physicsFlags().blood,present)) {
      const auto& largest = blood[group.largest];
      if(viewer!=nullptr && (largest.pos-*viewer).length()>range)
        continue;
      bool pool = false;
      for(auto i:group.members)
        pool |= blood[i].kind==BloodStains::Kind::Pool;
      PhysicsTrace trace;
      trace.id         = bloodTraceId(blood[group.oldest].id);
      trace.kind       = "blood";
      trace.name       = pool ? "лужа крови" : "кровь";
      trace.position   = largest.pos;
      const auto points = BloodStains::sightPoints(largest);
      for(size_t i=0;i<trace.sightPoints.size();++i)
        trace.sightPoints[i] = points[i%points.size()];
      trace.appearedAt = blood[group.freshest].bornAt/BloodStains::MinuteMs;
      result.push_back(std::move(trace));
      }
    }
  return result;
  }

uint32_t World::addBloodStain(BloodStains::Stain stain) {
  const auto present = [this](uint32_t id) { return bodyInWorld(id); };
  return BloodStains::add(blood,nextBloodStainId,stain,time().toInt(),Settings::physicsFlags().blood,present);
  }

const std::vector<BloodStains::Stain>& World::bloodStains() const {
  static const std::vector<BloodStains::Stain> none;
  return Settings::physicsFlags().blood ? blood : none;
  }

bool World::bodyInWorld(uint32_t bodyTraceId) const {
  if(bodyTraceId==0)
    return false;
  for(size_t i=0;i<wobj.npcCount();++i) {
    const auto& npc = wobj.npc(i);
    if(npc.bodyTrace().id==bodyTraceId && npc.isDead())
      return true;
    }
  return false;
  }

bool World::bodyTraceInWorld(uint32_t bodyTraceId) const {
  // The body is reported as a `body` trace itself (the rule of the body rows above): a beast's
  // corpse, or any corpse with body_traces=0, is not, and its pool stays a find of its own.
  if(bodyTraceId==0 || !Settings::physicsFlags().bodyTraces)
    return false;
  for(size_t i=0;i<wobj.npcCount();++i) {
    const auto& npc = wobj.npc(i);
    if(npc.bodyTrace().id==bodyTraceId)
      return BodyTraces::isTrace(true,npc.isDead(),npc.isPlayer(),npc.isHuman());
    }
  return false;
  }

std::string World::bloodTraceId(uint32_t stainId) const {
  return wname+":blood:"+std::to_string(stainId);
  }

uint32_t World::placeBloodStain(const Tempest::Vec3& near, BloodStains::Kind kind, float radiusCm, uint32_t bodyId) {
  if(!Settings::physicsFlags().blood)
    return 0;
  const auto ground = wdynamic->landRay(near+Tempest::Vec3(0,100,0),1000);
  if(!ground.hasCol)
    return 0;
  BloodStains::Stain stain;
  stain.kind     = kind;
  stain.pos      = ground.v;
  stain.normal   = ground.n.length()>1e-4f ? Tempest::Vec3::normalize(ground.n) : Tempest::Vec3(0,1,0);
  stain.radiusCm = std::max(1.f,radiusCm);
  stain.indoor   = isIndoor(ground.v+Tempest::Vec3(0,50,0));
  stain.bodyId   = bodyId;
  switch(ground.mat) {
    case asset::MaterialGroup::EARTH: stain.surface = BloodStains::Surface::Earth; break;
    case asset::MaterialGroup::SNOW:  stain.surface = BloodStains::Surface::Snow;  break;
    default:                          stain.surface = BloodStains::Surface::Hard;  break;
    }
  return addBloodStain(stain);
  }

int64_t World::gameMinute() const {
  return traceTime(*this);
  }

std::string World::bodyTraceId(const Npc& body) const {
  return wname+":body:"+std::to_string(body.bodyTrace().id);
  }

std::array<Tempest::Vec3,6> World::bodySightPoints(const Npc& body) const {
  // Head, pelvis, hands and feet of the posed (ragdoll) skeleton, lifted off the ground;
  // a missing bone falls back to the body's centre height (Npc::mapBone).
  static const char* bones[] = {"BIP01 HEAD","BIP01 PELVIS","BIP01 L HAND","BIP01 R HAND","BIP01 L FOOT","BIP01 R FOOT"};
  std::array<Tempest::Vec3,6> points;
  for(size_t i=0;i<points.size();++i) {
    points[i]    = body.mapBone(bones[i]);
    points[i].y += BodyTraces::SightLiftCm;
    }
  return points;
  }

bool World::heroSeesBody(const Npc& hero, const Npc& body) const {
  // Any direction: the player turns the camera at will. Rays meet the landscape and
  // objects only, never bodies or people (DynamicWorld::ray).
  const auto eye = hero.mapHeadBone();
  for(const auto& point:bodySightPoints(body))
    if(!wdynamic->ray(eye,point).hasCol)
      return true;
  return false;
  }

bool World::isStoryNpcType(int32_t type) const {
  if(!storyNpcTypesRead) {
    storyNpcTypesRead = true;
    storyNpcTypes = rules().storyNpcTypes();
    }
  return BodyTraces::isStoryType(type,storyNpcTypes);
  }

BodyTraces::Body World::bodyRule(const Npc& body, const Npc* hero) const {
  BodyTraces::Body rule;
  rule.enabled      = Settings::physicsFlags().bodyTraces;
  rule.dead         = body.isDead();
  rule.player       = body.isPlayer();
  rule.clockFrom    = body.bodyTrace().id!=0 ? body.bodyTrace().clockFrom : -1;
  rule.now          = gameMinute();
  rule.heroDistance = hero!=nullptr ? (body.position()-hero->position()).length() : 0.f;
  rule.missionItems = body.inventory().hasMissionItems();
  rule.dragon       = guildTraits().has(body.guild(),GuildTraits::Dragon);
  rule.immortal     = body.isImmortal();
  rule.storyType    = isStoryNpcType(int32_t(body.handlePtr()->type));
  return rule;
  }

void World::sweepBodies() {
  // Once per game minute: bodies, then blood (a pool leaves with its body in the same minute).
  const auto now = gameMinute();
  if(now==bodySweepMinute)
    return;
  bodySweepMinute = now;
  sweepBodiesAt(now);
  sweepBloodStains();
  }

void World::sweepBloodStains() {
  const auto present = [this](uint32_t id) { return bodyInWorld(id); };
  BloodStains::sweep(blood,time().toInt(),Settings::physicsFlags().blood,present);
  }

void World::saveBloodStains(Serialize& fout) const {
  // Written with blood off too while ids were handed out: a later blood=1 must not reuse them.
  if(blood.empty() && nextBloodStainId==1)
    return;
  fout.setEntry("worlds/",wname,"/blood-stains");
  fout.write(uint32_t(0x31444C42),uint16_t(1),wname,uint32_t(blood.size()),nextBloodStainId);
  for(const auto& s:blood) {
    fout.write(s.id,uint8_t(s.kind),uint8_t(s.blood),uint8_t(s.surface),s.indoor,s.variant,
               s.pos,s.normal,s.dir,s.radiusCm,uint64_t(s.bornAt),s.bodyId);
    }
  }

void World::loadBloodStains(Serialize& fin) {
  // Read with blood off too (bloodStains() and the traces stay empty then): the stains and the
  // id counter come back when it is turned on again.
  if(!fin.setEntry("worlds/",wname,"/blood-stains"))
    return; // an older save has no blood: none
  try {
    uint32_t magic=0, count=0, next=0;
    uint16_t schema=0;
    std::string worldName;
    fin.read(magic,schema,worldName,count,next);
    if(magic!=0x31444C42 || schema!=1 || worldName!=wname || count>BloodStains::Limit) {
      Tempest::Log::e("blood stains: invalid saved entry, the world starts without blood");
      return;
      }
    const auto finite = [](const Tempest::Vec3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); };
    std::vector<BloodStains::Stain> stains;
    uint32_t last = 0;
    for(uint32_t i=0;i<count;++i) {
      BloodStains::Stain s;
      uint8_t kind=0, type=0, surface=0;
      uint64_t born=0;
      fin.read(s.id,kind,type,surface,s.indoor,s.variant,s.pos,s.normal,s.dir,s.radiusCm,born,s.bodyId);
      if(s.id==0 || kind>uint8_t(BloodStains::Kind::Smear) || type>uint8_t(BloodStains::Blood::Stone) ||
         surface>uint8_t(BloodStains::Surface::Snow) || born>uint64_t(INT64_MAX) || !finite(s.pos) ||
         !finite(s.normal) || !finite(s.dir) || !std::isfinite(s.radiusCm) || s.radiusCm<0)
        continue;
      s.kind    = BloodStains::Kind(kind);
      s.blood   = BloodStains::Blood(type);
      s.surface = BloodStains::Surface(surface);
      s.bornAt  = int64_t(born);
      last      = std::max(last,s.id);
      stains.push_back(s);
      }
    blood            = std::move(stains);
    nextBloodStainId = std::max(next!=0 ? next : 1u,last+1);
    }
  catch(const std::exception& e) {
    blood.clear();
    Tempest::Log::e("blood stains load: ",e.what());
    }
  }

void World::sweepBodiesAt(int64_t now) {
  // Rays only for bodies past their lifetime and away from the hero.
  const Npc* hero = player();
  // A body that reached ZS_Dead past Npc::onNoHealth (a script's AI_StartState(ZS_Dead)) gets
  // its record here, as a body of an older save does at loading: whatever the flag says.
  for(size_t i=0;i<wobj.npcCount();++i) {
    auto& npc = wobj.npc(i);
    if(&npc==hero || npc.bodyTrace().id!=0 || !npc.isDead())
      continue;
    Npc::BodyTrace trace;
    trace.id        = allocBodyTraceId();
    trace.clockFrom = now;
    npc.setBodyTrace(std::move(trace));
    }
  if(!Settings::physicsFlags().bodyTraces || hero==nullptr)
    return;
  // Stands and training hold their actors by pointer: an arena, navigation demos and any
  // bench but the one that asks for the sweep (body_traces) keep every body.
  if(SimHooks::arenaEnabled() || SimHooks::arenaFrozenWorld() || SimHooks::navDemosRunning() ||
     (Bench::isActive() && !Bench::bodySweepAllowed()))
    return;
  std::vector<Npc*> gone;
  for(size_t i=0;i<wobj.npcCount();++i) {
    auto& npc = wobj.npc(i);
    if(&npc==hero || !npc.isDead())
      continue;
    if(SimHooks::arenaIsActor(npc) || SimHooks::navDemosFullSimulation(npc) || BodyController::owns(npc))
      continue;
    auto rule = bodyRule(npc,hero);
    if(!BodyTraces::removableUnseen(rule))
      continue;
    rule.heroSees = heroSeesBody(*hero,npc);
    if(BodyTraces::removable(rule))
      gone.push_back(&npc);
    }
  for(auto* npc:gone) {
    const auto symbol = rules().symbolName(npc->instanceSymbol());
    Tempest::Log::i("body traces: ",bodyTraceId(*npc)," (",symbol.empty() ? std::string_view("?") : symbol,
                    ") leaves the world with its inventory");
    wobj.removeNpc(*npc);
    }
  }

void World::saveBodyTraces(Serialize& fout) const {
  fout.setEntry("worlds/",wname,"/body-traces");
  fout.write(uint32_t(0x31535442),uint16_t(1),wname,nextBodyTraceId);
  }

void World::loadBodyTraces(Serialize& fin) {
  nextBodyTraceId = 1;
  if(fin.setEntry("worlds/",wname,"/body-traces")) {
    try {
      uint32_t magic=0, next=0;
      uint16_t schema=0;
      std::string worldName;
      fin.read(magic,schema,worldName,next);
      if(magic==0x31535442 && schema==1 && worldName==wname && next!=0 && next!=uint32_t(-1))
        nextBodyTraceId = next; else
        Tempest::Log::e("body traces: invalid saved counter, continuing after the saved bodies");
      }
    catch(const std::exception& e) {
      Tempest::Log::e("body traces load: ",e.what());
      }
    }
  uint32_t last = 0;
  wobj.forEachStoredNpc([&](Npc& npc) {
    if(npc.isDead())
      last = std::max(last,npc.bodyTrace().id);
    });
  nextBodyTraceId = std::max(nextBodyTraceId,last+1);
  // Bodies of a save from before body traces: an identity now, in save order; the age
  // stays unknown (npc_view age: null) and the three-day lifetime starts at this load.
  const auto now = gameMinute();
  size_t legacy = 0;
  wobj.forEachStoredNpc([&](Npc& npc) {
    if(!npc.isDead() || npc.bodyTrace().id!=0)
      return;
    Npc::BodyTrace trace;
    trace.id        = nextBodyTraceId++;
    trace.clockFrom = now;
    npc.setBodyTrace(std::move(trace));
    ++legacy;
    });
  if(legacy>0)
    Tempest::Log::i("body traces: ",legacy," bodies of an older save; age unknown, lifetime from now");
  }

void World::updateStuckArrows(uint64_t dt) {
  for(auto i=stuckArrows.begin();i!=stuckArrows.end();) {
    // the arrow's effect fades, the arrow stays (graphics/itemview)
    i->mesh.tick(dt);
    if(!i->attached) {
      ++i;
      continue;
      }
    auto pose = i->movable.lock();
    if(pose==nullptr || pose->broken) {
      i = stuckArrows.erase(i);
      continue;
      }
    auto matrix = pose->transform;
    matrix.mul(i->local);
    i->mesh.setObjMatrix(matrix);
    ++i;
    }
  }

void World::saveStuckArrows(Serialize& fout) const {
  if(!Settings::physicsFlags().arrowSticking || (stuckArrows.empty() && nextArrowTraceId==1))
    return;
  std::vector<const StuckArrow*> pins;
  for(const auto& pin:stuckArrows) {
    auto pose = pin.movable.lock();
    if(pin.visual.empty() || (pin.attached && (pose==nullptr || pose->broken || pose->placement.empty())))
      continue;
    pins.push_back(&pin);
    }
  fout.setEntry("worlds/",wname,"/stuck-arrows");
  fout.write(uint32_t(0x31524157),uint16_t(2),wname,uint32_t(pins.size()),nextArrowTraceId);
  for(const auto* pin:pins) {
    fout.write(pin->visual,pin->local,pin->attached);
    if(auto pose = pin->movable.lock(); pin->attached && pose!=nullptr)
      fout.write(pose->placement,pose->visual,pose->origin);
    fout.write(pin->traceId,uint64_t(pin->appearedAt+1),pin->culprit,pin->surface,pin->sightPoint);
    }
  }

void World::loadStuckArrows(Serialize& fin) {
  if(!Settings::physicsFlags().arrowSticking || !fin.setEntry("worlds/",wname,"/stuck-arrows"))
    return;
  try {
    uint32_t magic=0,count=0;
    uint16_t schema=0;
    std::string worldName;
    fin.read(magic,schema,worldName,count);
    if(magic!=0x31524157 || schema!=2 || worldName!=wname || count>512)
      return;
    uint64_t nextId=1;
    fin.read(nextId);
    if(nextId==0 || nextId==UINT64_MAX)
      return;
    nextArrowTraceId = nextId;
    std::vector<StuckArrow> pins;
    for(uint32_t i=0;i<count;++i) {
      StuckArrow pin;
      fin.read(pin.visual,pin.local,pin.attached);
      bool matches=true;
      if(pin.attached) {
        std::string id,visual;
        Tempest::Matrix4x4 origin;
        fin.read(id,visual,origin);
        auto pose = wdynamic->movableVobPose(id);
        matches = pose!=nullptr && pose->visual==visual && PhysicsSave::sameTransform(pose->origin,origin);
        pin.movable = pose;
        }
      uint64_t appeared=0;
      fin.read(pin.traceId,appeared,pin.culprit,pin.surface,pin.sightPoint);
      pin.appearedAt = appeared>0 && appeared<=uint64_t(INT64_MAX) ? int64_t(appeared-1) : -1;
      if(!matches || pin.visual.empty() || pin.visual.size()>512 || !PhysicsSave::validTransform(pin.local) ||
         pin.traceId==0 || pin.traceId==UINT64_MAX || pin.culprit.size()>512 || pin.surface.size()>64 ||
         !std::isfinite(pin.sightPoint.x) || !std::isfinite(pin.sightPoint.y) || !std::isfinite(pin.sightPoint.z))
        continue;
      // a loaded arrow has no effect: the save keeps none
      pin.mesh = ItemView(addView(pin.visual));
      if(pin.mesh.isEmpty())
        continue;
      pin.mesh.setObjMatrix(pin.local);
      nextArrowTraceId = std::max(nextArrowTraceId,pin.traceId+1);
      pins.push_back(std::move(pin));
      }
    stuckArrows = std::move(pins);
    updateStuckArrows();
    }
  catch(const std::exception& e) {
    Tempest::Log::e("world arrows load: ",e.what());
    }
  }
