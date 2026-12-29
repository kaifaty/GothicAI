#include "testbench_internal.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>

#include "game/gamerules.h"
#include "graphics/mesh/skeleton.h"
#include "graphics/worldview.h"
#include "physics/elementalfield.h"
#include "world/objects/npc.h"
#include "world/world.h"

using namespace Tempest;

namespace testbench_detail {

namespace {

constexpr float Cell = ElementalCfg::CellSizeCm;

Vec3 iceCell(const Ice& state,int x,int z) {
  return {(float(state.ix+x)+.5f)*Cell,state.waterY,(float(state.iz+z)+.5f)*Cell};
  }

// Open water of one depth range under every cell of the bridge, nothing solid over it.
bool iceSite(Ice& state,World& world,float minDepth,float maxDepth,Vec3& dry) {
  std::vector<const WayPoint*> points;
  world.forEachWayPoint([&](const WayPoint& point) {
    for(const char* name:{"HABOUR","HARB","WATER","LAKE","BEACH","COAST"})
      if(point.name.find(name)!=std::string::npos) {points.push_back(&point);return;}
    });
  std::sort(points.begin(),points.end(),[](const auto* a,const auto* b) {return a->name<b->name;});
  for(const auto* point:points) {
    const auto floor=world.physic()->landRay(point->pos+Vec3(0,180,0),700.f);
    if(!floor.hasCol || floor.n.y<.75f || world.physic()->waterRay(floor.v,1.f).hasCol)continue;
    for(int radius=2;radius<=18;++radius)
      for(int x=-radius;x<=radius;++x)
        for(int z=-radius;z<=radius;++z) {
          if(std::max(std::abs(x),std::abs(z))!=radius)continue;
          state.ix=ElementalField::worldToCell(floor.v.x)+x;
          state.iz=ElementalField::worldToCell(floor.v.z)+z;
          bool fits=true,first=true;
          for(int cx=0;cx<Ice::Width && fits;++cx)
            for(int cz=0;cz<Ice::Length && fits;++cz)
              for(const Vec3 corner:{Vec3(0,0,0),Vec3(-45,0,-45),Vec3(45,0,-45),Vec3(-45,0,45),Vec3(45,0,45)}) {
                auto at=iceCell(state,cx,cz)+corner;
                at.y=floor.v.y;
                Vec3 surface;
                if(!waterProbe(world,at,minDepth,maxDepth,surface) || (!first && std::abs(surface.y-state.waterY)>1.f)) {fits=false;break;}
                if(first)state.waterY=surface.y;
                first=false;
                }
          if(!fits)continue;
          dry=floor.v;state.waypoint=point->name;
          return true;
          }
    }
  return false;
  }

void iceFreeze(const Ice& state,World& world) {
  for(int x=0;x<Ice::Width;++x)
    for(int z=0;z<Ice::Length;++z)
      world.view()->elementalField().addFrost(iceCell(state,x,z),50.f,1.f);
  }

std::string iceLoads(const Ice& state,World& world) {
  std::string ret;
  const auto bodies=world.physic()->waterBodySnapshot();
  for(const auto& [name,id]:{std::pair("load",state.load),std::pair("control",state.control)}) {
    const auto body=std::find_if(bodies.begin(),bodies.end(),[id=id](const auto& b) {return b.id==id || b.parentId==id;});
    if(body==bodies.end()) {ret+=",\""+std::string(name)+"\":null";continue;}
    ret+=",\""+std::string(name)+"\":{\"bottom_cm\":"+ragdollNumber(body->worldBounds[0].y-state.waterY)+
      ",\"top_cm\":"+ragdollNumber(body->worldBounds[1].y-state.waterY)+
      ",\"at_cm\":"+ragdollVector((body->worldBounds[0]+body->worldBounds[1])*.5f)+
      ",\"speed_y\":"+ragdollNumber(body->velocity.y)+",\"submerged\":"+ragdollNumber(body->submergedFraction)+
      ",\"in_water\":"+(body->inWater?"true":"false")+",\"sleeping\":"+(body->sleeping?"true":"false")+"}";
    }
  const auto& npc=*state.npc;
  const auto feet=[&](const char* name) {
    const auto* skeleton=npc.visualSkeleton();
    const auto  bone=skeleton!=nullptr?skeleton->findNode(name):size_t(-1);
    return bone==size_t(-1)?std::string("null"):ragdollNumber(movablePosition(npc.renderedBone(bone)).y-state.waterY);
    };
  const auto at=npc.position();
  return ret+",\"npc\":{\"at_cm\":"+ragdollVector(at)+",\"feet_cm\":"+ragdollNumber(at.y-state.waterY)+
    ",\"left_foot_cm\":"+feet("BIP01 L FOOT")+",\"right_foot_cm\":"+feet("BIP01 R FOOT")+
    ",\"on_ice\":"+(world.physic()->isOnFrozenWater(at)?"true":"false")+
    ",\"falling\":"+(npc.isFalling()?"true":"false")+",\"in_water\":"+(npc.isInWater()?"true":"false")+
    ",\"swims\":"+(npc.isSwim()?"true":"false")+",\"body_state\":"+std::to_string(unsigned(npc.bodyStateMasked()))+
    ",\"hp\":"+std::to_string(npc.attribute(ATR_HITPOINTS))+"}";
  }

void iceSupports(const Ice& state,World& world,std::string_view label) {
  std::string rows;
  for(int z=0;z<Ice::Length;++z)
    for(int x=0;x<Ice::Width;++x) {
      const auto at=iceCell(state,x,z);
      // The five rays go past a load that stands or floats there: the lowest one is what the cell itself holds.
      float solid=std::numeric_limits<float>::infinity();
      for(const Vec3 corner:{Vec3(0,0,0),Vec3(-40,0,-40),Vec3(40,0,-40),Vec3(-40,0,40),Vec3(40,0,40)}) {
        const auto hit=world.physic()->landRay(at+corner+Vec3(0,150,0),6000.f);
        if(hit.hasCol)solid=std::min(solid,hit.v.y-state.waterY);
        }
      rows+=std::string(rows.empty()?"":",")+"{\"cell\":["+std::to_string(x)+","+std::to_string(z)+"],\"slab\":"+
        (world.physic()->isOnFrozenWater(at)?"true":"false")+",\"solid_cm\":"+(std::isfinite(solid)?ragdollNumber(solid):"null")+"}";
      }
  event("ice_supports","\"label\":"+jsonStr(label)+",\"slabs\":"+std::to_string(world.physic()->elementalStats().iceSlabs)+
    ",\"bodies\":"+std::to_string(world.physic()->physicsStats().bodies)+iceLoads(state,world)+",\"cells\":["+rows+"]");
  }

void iceSetup(Ice& state,World& world,Npc& player,float minDepth,float maxDepth) {
  Vec3 dry;
  if(state.npc!=nullptr || !iceSite(state,world,minDepth,maxDepth,dry)) {
    arenaAbort("ice setup finds no open water of this depth, or it is not the first one");return;
    }
  state.npc=world.addNpc(world.rules().findSymbolIndex("BAU_904_BAUER"),dry);
  if(state.npc==nullptr) {arenaAbort("ice setup cannot add a person");return;}
  for(uint32_t id=0;id<world.npcCount();++id)
    if(auto* npc=world.npcById(id);npc && npc!=&player && (npc->position()-iceCell(state,0,0)).length()<2500.f) {
      npc->clearAiQueue();npc->clearState(false);npc->stopWalking();
      if(npc!=state.npc)npc->setExternalControl(true);
      }
  player.closeWeapon(true);player.clearAiQueue();player.stopWalking();
  player.setPosition(dry);player.setDirection(iceCell(state,3,1)-dry);player.updateTransform();
  event("ice_setup","\"waypoint\":"+jsonStr(state.waypoint)+",\"dry_cm\":"+ragdollVector(dry)+",\"first_cell_cm\":"+
    ragdollVector(iceCell(state,0,0)));
  }

// The smallest wooden thing of a class that lies in the world.
std::string iceVisual(World& world,std::string_view className) {
  float best=std::numeric_limits<float>::infinity();
  Vec3  size;
  std::string ret;
  for(const auto& body:world.physic()->movableVobSnapshot()) {
    const auto extent=body.localBounds[1]-body.localBounds[0];
    if(body.className==className && !body.broken && extent.x*extent.z<best) {best=extent.x*extent.z;size=extent;ret=body.visual;}
    }
  event("ice_load","\"class\":"+jsonStr(className)+",\"visual\":"+jsonStr(ret)+",\"size_cm\":"+ragdollVector(size));
  return ret;
  }

// The load, the person and the control load stand on cells 1, 3 and 5 of row 1, `offset` cm from the middle towards row 2.
void icePlace(Ice& state,World& world,std::string_view className,float offset) {
  state.offset=offset;
  const auto visual=iceVisual(world,className);
  const auto at=[&](int cell) {return iceCell(state,cell,1)+Vec3(0,2,offset);};
  state.load   =visual.empty()?0:destructionAdd(world,visual,at(1));
  state.control=visual.empty()?0:destructionAdd(world,visual,at(5));
  // A new person each time: the one before may still swim.
  world.removeNpc(*state.npc);
  state.npc=world.addNpc(world.rules().findSymbolIndex("BAU_904_BAUER"),at(3));
  if(state.load==0 || state.control==0 || state.npc==nullptr) {state.npc=nullptr;arenaAbort("ice place cannot add the loads");return;}
  auto& npc=*state.npc;
  npc.clearAiQueue();npc.clearState(false);npc.setProcessPolicy(NpcProcessPolicy::AiNormal);
  npc.setPosition(at(3));npc.setDirection(Vec3(0,0,-1));npc.updateTransform();
  npc.aiPush(AiQueue::aiWait(600000));
  noiseBegin(world,"ice",at(1));
  }

} // namespace

void iceFields(Ice& state,World& world) {
  if(state.npc==nullptr || state.load==0 || state.sample==world.tickCount() || world.tickCount()>state.traceUntil)return;
  state.sample=world.tickCount();
  event("ice_trace","\"elapsed_ms\":"+std::to_string(state.sample-state.traceStart)+",\"slabs\":"+
    std::to_string(world.physic()->elementalStats().iceSlabs)+iceLoads(state,world));
  }

// Ice under a load (#2405): ice setup <min depth> <max depth> | freeze | place <class> <offset> | melt <cell> <row> |
// supports <label> | look <dist> <height>
bool iceCommand(Ice& state,Destruction& destruction,CamMode& cam,const std::vector<std::string>& a,World& w,Npc& pl) {
  if(a.size()<2 || a[0]!="ice")
    return false;
  const auto number=[&](size_t i) {return std::strtof(a[i].c_str(),nullptr);};
  if(a[1]=="setup" && a.size()==4) {iceSetup(state,w,pl,number(2),number(3));return true;}
  if(state.npc==nullptr) {arenaAbort("ice setup <min depth> <max depth> first");return true;}
  if(a[1]=="freeze")iceFreeze(state,w);
  else if(a[1]=="place" && a.size()==4) {
    destruction.destructionFixtures.clear();destruction.destructionIds.clear();
    icePlace(state,w,a[2],number(3));
    }
  else if(a[1]=="melt" && a.size()==4) {
    // A small fire on one cell. It has nothing to burn, so the next cells stay as they are.
    w.view()->elementalField().addFire(iceCell(state,int(number(2)),int(number(3))),50.f,1.f,0.f);
    state.traceStart=w.tickCount();state.traceUntil=state.traceStart+6000;
    event("ice_melt","\"cell\":["+a[2]+","+a[3]+"]"+",\"offset_cm\":"+ragdollNumber(state.offset));
    }
  else if(a[1]=="supports" && a.size()==3)iceSupports(state,w,a[2]);
  else if(a[1]=="look" && a.size()==4) {
    const auto target=iceCell(state,3,1);
    cam=C_Hold;
    lookFrom(target+Vec3(0,number(3),-number(2)),target);
    }
  else arenaAbort("ice expects setup|freeze|place|melt|supports|look");
  return true;
  }

} // namespace testbench_detail
