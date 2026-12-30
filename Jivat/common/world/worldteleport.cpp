#include "world.h"
#include "worldobjects.h"

#include "benchhooks.h"
#include "world/bullet.h"
#include "camera.h"
#include "gameservices.h"
#include "game/gamerules.h"
#include "game/gamehost.h"
#include "game/serialize.h"
#include "loadprobe.h"
#include "graphics/worldview.h"
#include "objects/npc.h"
#include "physics/dynamicworld.h"
#include "physics/terrainwindow.h"
#include "resources.h"

#include <Tempest/Log>
#include <algorithm>
#include <cmath>
#include <stdexcept>

using namespace Tempest;

namespace {
bool validPosition(const Vec3& p) {
  return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z) &&
         std::abs(p.x)<1.e9f && std::abs(p.y)<1.e9f && std::abs(p.z)<1.e9f;
  }
}

Vec3 World::physicsFocus() const {
  if(!teleporting())
    return npcPlayer->position();
  const auto goal=transfer.goal();
  // A requested destination owns no physical actors until its surface is live.
  if(!wdynamic->terrainReady(goal,goal,NpcSimTiers::PhysicsRadius))
    return transfer.phase==Transfer::Returning ? transfer.destination : transfer.source;
  return goal;
  }

void World::prepareTeleport(const WayPoint& to,int32_t mana) {
  if(transfer.phase!=Transfer::Idle || !npcPlayer || !npcPlayer->entityId() || !validPosition(to.position()))
    return;
  transfer.begin(npcPlayer->entityId(),nextTransfer);
  transfer.phase=Transfer::Preparing;
  transfer.spell=true;
  transfer.destination=to.position();
  transfer.mana=std::max(0,mana);
  if(LoadProbe::enabled()) Log::i("[teleport] prepare id=",transfer.id," tick=",tickCount());
  if(wdynamic->movingTerrain())
    wdynamic->terrainWindow().prepare(playerAreas(PlayerId::Local,transfer.destination));
  }

void World::cancelTeleport() {
  if(transfer.phase!=Transfer::Preparing)
    return;
  if(wdynamic->movingTerrain())
    wdynamic->terrainWindow().cancelPreparation();
  transfer={};
  }

bool World::teleportPlayer(const WayPoint& to,bool spell) {
  auto* hero=npcPlayer;
  if(!hero || !hero->entityId() || teleporting() || hero->isDown() || !validPosition(to.position()))
    return false;
  if(transfer.phase==Transfer::Preparing) {
    if(!spell || !transfer.owns(hero->entityId()) || transfer.destination!=to.position())
      return false;
    }
  else
    transfer.begin(hero->entityId(),nextTransfer);
  transfer.source=hero->position();
  transfer.sourceYaw=hero->rotation();
  transfer.destination=to.position();
  transfer.spell=spell;
  const auto dir=to.direction();
  transfer.yaw=spell ? hero->rotation() : Npc::angleDir(dir.x,dir.z);
  transfer.phase=Transfer::Travelling;
  if(!spell && joinedAddon && inAddon(transfer.destination)!=inAddon(transfer.source) && wdynamic->movingTerrain())
    wdynamic->terrainWindow().prepare(playerAreas(PlayerId::Local,transfer.destination));
  if(spell)
    hero->clearAiQueue();
  detachTraveller();
  Log::i("[teleport] depart id=",transfer.id," tick=",tickCount()," mana=",transfer.mana);
  return true;
  }

void World::spentTeleportScroll(std::string_view symbol) {
  if(transfer.phase==Transfer::Travelling && transfer.spell && transfer.scroll.empty())
    transfer.scroll=symbol;
  }

void World::detachTraveller() {
  if(!npcPlayer || !transfer.owns(npcPlayer->entityId()))
    throw std::runtime_error("teleport has no matching player");
  auto& hero=*npcPlayer;
  hero.setTarget(nullptr);
  hero.clearNearestEnemy();
  hero.setLogicalPhysics(true);
  hero.suspendRagdoll();
  // No pose is published again until landing. Keep the rig nonsingular.
  if(wview) {
    auto hidden=hero.visual.transform();
    hidden.set(3,1,-1.e6f);
    hero.visual.setObjMatrix(hidden,true);
    }
  for(auto& actor:wobj().npcArr) {
    if(actor->target()==&hero)
      actor->setTarget(nullptr);
    if(actor->nearestEnemy==&hero)
      actor->clearNearestEnemy();
    }
  for(auto& shot:wobj().bullets)
    shot.forgetTarget(hero);
  }

bool World::landingPosition(Vec3& at) {
  if(!validPosition(at) || !wdynamic->terrainReady(at,at,NpcSimTiers::PhysicsRadius))
    return false;
  // Movement's landRay deliberately discards object normals for sliding.
  // A fixed VOB or a kinematic platform can also support the traveller.
  const auto floor=wdynamic->rayStatic(at+Vec3(0,65,0),at-Vec3(0,120,0));
  if(!floor.hasCol || floor.n.y<0.6f)
    return false;
  at.y=floor.v.y;
  const float radius=std::max(15.f,npcPlayer->physic.capsuleRadius());
  const float height=std::max(2.f*radius+2.f,npcPlayer->physic.capsuleHeight());
  // Test at the destination without creating or moving the traveller's capsule.
  if(wdynamic->sweep(at+Vec3(0,radius+4,0),at+Vec3(0,height-radius+4,0),radius).hasCol)
    return false;
  bool blocked=false;
  wobj().detectNpc(at.x,at.y,at.z,height+200.f,[&](Npc& npc) {
    if(&npc==npcPlayer || !npc.physic.collisionRequested())
      return;
    const auto d=npc.position()-at;
    const float r=radius+npc.physic.capsuleRadius();
    if(d.y<height && d.y+npc.physic.capsuleHeight()>0 && d.x*d.x+d.z*d.z<r*r)
      blocked=true;
    });
  return !blocked;
  }

bool World::canTeleportImmediately(const Vec3& at) {
  if(!npcPlayer || transfer.phase!=Transfer::Idle || !validPosition(at) ||
     !wdynamic->terrainReady(at,at,NpcSimTiers::PhysicsRadius))
    return false;
  if(wview && !Resources::isHeadless() && wview->arrivalView(at)!=WorldView::Arrival::Ready)
    return false;
  auto p=at;
  return landingPosition(p);
  }

void World::tickTeleport() {
  if(transfer.phase==Transfer::Idle)
    return;
  if(!npcPlayer || !transfer.owns(npcPlayer->entityId()))
    throw std::runtime_error("teleport actor changed");
  if(transfer.phase==Transfer::Preparing) {
    if(!npcPlayer->isCasting())
      cancelTeleport();
    else if(wdynamic->movingTerrain())
      wdynamic->terrainWindow().prepare(playerAreas(PlayerId::Local,transfer.destination));
    return;
    }

  // Publish only here, after the solver and all read scopes for this step.
  const bool returning=transfer.phase==Transfer::Returning;
  auto dest=transfer.goal();
  const auto* bench=BenchHooks::get();
  using Gate=BenchHooks::ArrivalGate;
  const auto gate=bench && !returning ? bench->arrivalGate() : Gate::Open;
  if(gate==Gate::Physics)
    return;
  const char* failure=gate==Gate::Failure ? "read failed" : nullptr;
  if(!failure && wdynamic->movingTerrain()) {
    const auto before=physicsFocus();
    const auto state=wdynamic->terrainWindow().update(playerAreas(PlayerId::Local,dest));
    if(state==TerrainWindow::State::Ready && before!=physicsFocus() && npcPhysicsStreaming())
      wobj().updateSimTiers();
    if(state==TerrainWindow::State::Loading)
      return;
    if(state==TerrainWindow::State::Failed)
      failure="terrain unavailable";
    }
  if(!failure && !wdynamic->terrainReady(dest,dest,NpcSimTiers::PhysicsRadius))
    failure="incomplete physics coverage";
  if(!failure) {
    if(gate==Gate::View)
      return;
    if(wview && !Resources::isHeadless()) {
      const auto view=wview->arrivalView(dest);
      if(view==WorldView::Arrival::Pending)
        return;
      if(view==WorldView::Arrival::Failed)
        failure="view unavailable";
      }
    }
  if(!failure && !landingPosition(dest)) {
    failure="unsafe landing";
    if(returning) {
      // An NPC can occupy the departure point while the world keeps running.
      for(const Vec3 d:{Vec3(100,0,0),Vec3(-100,0,0),Vec3(0,0,100),Vec3(0,0,-100)}) {
        dest=transfer.source+d;
        if(landingPosition(dest)) {
          failure=nullptr;
          break;
          }
        }
      // The departure platform may have moved away permanently. Try the
      // floor below it, then the nearest safe waypoint in the prepared area.
      if(failure) {
        const auto below=wdynamic->landRay(transfer.source+Vec3(0,65,0));
        if(below.hasCol) {
          dest=below.v;
          if(landingPosition(dest))
            failure=nullptr;
          }
        }
      if(failure) {
        const auto* safe=findWayPoint(transfer.source,[&](const WayPoint& wp) {
          auto at=wp.groundPos;
          return !wp.underWater && !wp.isLocked() &&
                 (at-transfer.source).quadLength()<=float(ChunkId::Size)*ChunkId::Size && landingPosition(at);
          });
        if(safe) {
          dest=safe->groundPos;
          if(landingPosition(dest))
            failure=nullptr;
          }
        }
      if(failure)
        return;
      }
    }
  if(failure) {
    if(returning)
      throw std::runtime_error(std::string("teleport return failed: ")+failure);
    Log::e("[teleport] returning id=",transfer.id," reason=",failure);
    GameHost::inst().emitPrint("Teleport failed. Returning to the departure point.");
    transfer.phase=Transfer::Returning;
    if(wdynamic->movingTerrain())
      wdynamic->terrainWindow().cancelPreparation();
    return;
    }

  auto& hero=*npcPlayer;
  if(hero.position()!=dest && !hero.setPosition(dest))
    throw std::runtime_error("cannot place teleport traveller");
  hero.setDirection(returning ? transfer.sourceYaw : transfer.yaw);
  lastCoveredPosition[npcPlayer]=dest;
  auto finished=std::move(transfer);
  transfer={};
  hero.durtyTranform=Npc::TR_Pos | Npc::TR_Rot | Npc::TR_Scale;
  hero.setLogicalPhysics(false);
  hero.updateTransform();
  if(npcPhysicsStreaming())
    wobj().updateSimTiers();
  if(auto* services=GameServices::tryInst())
    if(auto* camera=services->camera())
      camera->reset(&hero);
  if(returning) {
    if(finished.mana>0)
      hero.changeAttribute(ATR_MANA,finished.mana,false);
    if(!finished.scroll.empty()) {
      const auto id=rules().findItemInstance(finished.scroll);
      if(!id || !hero.addItem(*id,1))
        throw std::runtime_error("cannot refund teleport scroll");
      }
    }
  else if(finished.spell && !hero.bodyVisual().empty())
    hero.aiPush(AiQueue::aiPlayAnim("T_HEASHOOT_2_STAND"));
  Log::i("[teleport] ",returning ? "return" : "arrive"," id=",finished.id," tick=",tickCount());
  }

void World::saveTeleport(Serialize& out) {
  out.setEntry("worlds/",wname,"/teleport");
  out.write(uint8_t(2),nextTransfer,uint8_t(transfer.phase));
  if(transfer.phase==Transfer::Idle)
    return;
  if(!npcPlayer || !transfer.owns(npcPlayer->entityId()))
    throw std::runtime_error("cannot save teleport for another actor");
  out.write(transfer.actor.raw,transfer.id,transfer.source,transfer.destination,
            transfer.yaw,transfer.sourceYaw,transfer.mana,transfer.scroll,transfer.spell);
  }

void World::loadTeleport(Serialize& in) {
  if(!in.setEntry("worlds/",wname,"/teleport"))
    throw std::runtime_error("missing teleport component");
  uint8_t version=0,phase=0;
  uint64_t next=0;
  in.read(version,next,phase);
  if(version!=2 || !next || phase>Transfer::Returning)
    throw std::runtime_error("invalid teleport header");
  Transfer saved;
  if(phase!=Transfer::Idle) {
    in.read(saved.actor.raw,saved.id,saved.source,saved.destination,saved.yaw,saved.sourceYaw,
            saved.mana,saved.scroll,saved.spell);
    if(!saved.actor || !saved.id || saved.id!=next-1 || saved.mana<0 ||
       (!saved.spell && (saved.mana || !saved.scroll.empty() || phase==Transfer::Preparing)) ||
       !validPosition(saved.source) || !validPosition(saved.destination) ||
       !std::isfinite(saved.yaw) || !std::isfinite(saved.sourceYaw))
      throw std::runtime_error("invalid teleport component");
    saved.phase=Transfer::Phase(phase);
    }
  transfer=std::move(saved);
  nextTransfer=next;
  }
