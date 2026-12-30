#include "testbench_internal.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <random>

#include "game/gamerules.h"
#include "graphics/mesh/protomesh.h"
#include "resources.h"
#include "world/bullet.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/world.h"

using namespace Tempest;

namespace testbench_detail {

namespace {

constexpr float Before = 40.f; // cm from the target to the wall in front of it, on the way of the arrow
constexpr float Moved  = 5.f;  // cm

constexpr size_t Places = 16;

float tabletop(const ItemWake& wake,World& world,const Vec3& at) {
  const auto hit=world.physic()->landRay(at+Vec3(0,30,0),60.f);
  return hit.hasCol && hit.uptr==wake.itemWakeTable.get() ? hit.v.y : -std::numeric_limits<float>::infinity();
  }

// The swing comes from under the tabletop and is level only later: the target stands where the blade is the lowest there.
struct BladeWay {
  size_t sample=0;
  Vec3   target,along,across; // the top of the table under the blade; along the blade; where the blade goes
  float  reach=0;             // from the target to the farthest point of the tip, along the blade
  };

BladeWay bladeWay(const ItemWake& wake) {
  const auto& stroke=wake.itemWakeBladeStroke;
  BladeWay    ret;
  float       low=std::numeric_limits<float>::infinity();
  for(size_t i=wake.itemWakeBladePathEnd;i+1<stroke.size();i+=2)
    // The half at the tip goes over the table, the hand stays before it.
    if(const float y=std::min((stroke[i].y+stroke[i+1].y)*.5f,stroke[i+1].y);y<low) {
      low=y;ret.sample=i;
      }
  if(!std::isfinite(low) || ret.sample<2)
    return BladeWay();
  const auto grip=stroke[ret.sample],tip=stroke[ret.sample+1];
  ret.target=grip+(tip-grip)*.75f;
  ret.target.y=low-6.f;
  ret.along=Vec3::normalize(Vec3(tip.x-grip.x,0,tip.z-grip.z));
  ret.across=Vec3(-ret.along.z,0,ret.along.x);
  if(Vec3::dotProduct(ret.across,tip-stroke[ret.sample-1])<0)
    ret.across=ret.across*-1.f;
  for(size_t i=1;i<stroke.size();i+=2)
    ret.reach=std::max(ret.reach,Vec3::dotProduct(stroke[i]-ret.target,ret.along));
  return ret;
  }

// The target first, then places on the table beside the way of the weapon, the nearest first.
std::vector<Vec3> tablePlaces(const ItemWake& wake,World& world,const Vec3& target,bool blade) {
  std::vector<Vec3> ret;
  const auto add=[&](Vec3 at) {
    const float y=tabletop(wake,world,at);
    for(const Vec3 edge:{Vec3(),Vec3(6,0,0),Vec3(-6,0,0),Vec3(0,0,6),Vec3(0,0,-6)})
      if(!(std::abs(tabletop(wake,world,at+edge)-target.y)<=3.f))
        return;
    at.y=y;
    ret.push_back(at);
    };
  add(target);
  if(ret.empty())
    return ret;
  if(!blade) {
    // An arrow flies along x. In one frame it passes the target, and its query reaches 50 cm to all sides.
    for(float x:{0.f,14.f,-14.f,28.f,-28.f,42.f,56.f,70.f})
      for(float z:{22.f,-22.f})
        add(target+Vec3(x,0,z));
    return ret;
    }
  // Past the tip of the blade, still in the bounds of its query.
  const auto way=bladeWay(wake);
  for(float far:{28.f,40.f,52.f})
    for(float side:{0.f,-12.f,-24.f,12.f,24.f})
      add(target+way.along*(way.reach+far)+way.across*side);
  return ret;
  }

// Whether the swing reaches the target over the table. A frame of the game turns the blade between two poses 33 ms
// apart, four samples of the swing, and cuts the arc between them.
bool bladeFree(const ItemWake& wake,World& world,size_t last) {
  const auto& stroke=wake.itemWakeBladeStroke;
  constexpr size_t frame=2*4;
  for(size_t i=0;i+frame<stroke.size() && i<=last;i+=2)
    for(int t=0;t<=8;++t) {
      const auto from=stroke[i]  +(stroke[i+frame]  -stroke[i]  )*(float(t)/8.f);
      const auto to  =stroke[i+1]+(stroke[i+frame+1]-stroke[i+1])*(float(t)/8.f);
      const auto hit =world.physic()->sweep(from,to,4.f);
      if(hit.hasCol && hit.uptr==wake.itemWakeTable.get())
        return false;
      }
  return true;
  }

// The tabletop of ItemWake is made for three Items at most: puts a stock table there that has a place for everyone and
// leaves the way of the blade free.
bool tableFit(ItemWake& wake,World& world,const Vec3& target,bool blade) {
  std::vector<std::pair<float,std::string>> tables;
  for(const auto& row:world.physic()->movableVobSnapshot()) {
    const auto* mesh=row.className=="table" ? Resources::loadMesh(row.visual) : nullptr;
    if(mesh==nullptr || std::any_of(tables.begin(),tables.end(),[&](const auto& i) {return i.second==row.visual;}))
      continue;
    const auto size=mesh->bbox()[1]-mesh->bbox()[0];
    tables.emplace_back(size.x*size.z,row.visual);
    }
  std::sort(tables.rbegin(),tables.rend());
  const auto way=blade ? bladeWay(wake) : BladeWay();
  // From the target to the edge the weapon comes over, and to the one before the person; an arrow comes along x.
  const Vec3 across=blade ? way.across : Vec3(1,0,0), along=blade ? way.along : Vec3(0,0,1);
  const std::vector<float> before=blade ? std::vector<float>{42,39,36,33,31} : std::vector<float>{60,80,100,120};
  const std::vector<float> beside=blade ? std::vector<float>{10,14,18,24,32} : std::vector<float>{40,60,80,100};
  for(const auto& [area,visual]:tables) {
    const auto* mesh=Resources::loadMesh(visual);
    const auto  size=mesh->bbox()[1]-mesh->bbox()[0], mid=(mesh->bbox()[0]+mesh->bbox()[1])*.5f;
    size_t      most=0,crossed=0;
    wake.itemWakeTable=std::make_unique<PhysicMesh>(*mesh,*world.physic(),false);
    wake.itemWakeTable->setPayloadPtr(wake.itemWakeTable.get());
    for(bool turned:{false,true})
      for(float x:before)
        for(float z:beside) {
          const auto axis=turned ? along : across;
          const auto at  =target+across*((turned ? size.z : size.x)*.5f-x)+along*((turned ? size.x : size.z)*.5f-z);
          auto pose=Matrix4x4::mkIdentity();
          pose.translate(at.x,target.y,at.z);
          pose.rotateOY(std::atan2(-axis.z,axis.x)*180.f/float(M_PI));
          pose.translate(-mid.x,-mesh->bbox()[1].y,-mid.z);
          wake.itemWakeTable->setObjMatrix(pose);
          const float top=tabletop(wake,world,target);
          if(!std::isfinite(top))
            continue;
          pose.set(3,1,pose.at(3,1)+target.y-top);
          wake.itemWakeTable->setObjMatrix(pose);
          const auto places=tablePlaces(wake,world,target,blade);
          most=std::max(most,places.size());
          if(places.size()<Places)
            continue;
          if(blade && !bladeFree(wake,world,way.sample)) {
            ++crossed;
            continue;
            }
          WorldEntities::SceneEntry data;
          data.visible=true;data.solid=true;data.fixed=true;
          data.visual=std::make_shared<asset::VisualMesh>();data.visual->type=asset::VisualType::MESH;data.visual->name=visual;
          wake.itemWakeTableVisual=std::make_unique<ObjVisual>();wake.itemWakeTableVisual->setVisual(data,world,false,false);
          wake.itemWakeTableVisual->setObjMatrix(pose);
          event("item_table_fit","\"visual\":"+jsonStr(visual)+",\"size_cm\":"+ragdollVector(size)+",\"places\":"+std::to_string(places.size())+
            ",\"edges_cm\":["+ragdollNumber(x)+","+ragdollNumber(z)+"]");
          return true;
          }
    event("item_table_unfit","\"visual\":"+jsonStr(visual)+",\"size_cm\":"+ragdollVector(size)+",\"most_places\":"+std::to_string(most)+
      ",\"in_the_way\":"+std::to_string(crossed));
    }
  std::string swing;
  for(const auto& i:wake.itemWakeBladeStroke)
    swing+=(swing.empty()?"":",")+ragdollVector(i);
  event("item_table_swing","\"target_cm\":"+ragdollVector(target)+",\"grip_tip_cm\":["+swing+"]");
  return false;
  }

// A thin wall between the weapon and the target, higher than the way.
bool tableWall(ItemTable& table,const ItemWake& wake,World& world,const Vec3& target) {
  const auto* mesh=Resources::loadMesh("NW_HARBOUR_CRATE_01.3DS");
  if(mesh==nullptr)
    return false;
  // The blade comes up before the edge of the table: the wall stands there and hangs lower.
  const Vec3  way   =table.blade ? bladeWay(wake).across : Vec3(1,0,0);
  const float before=table.blade ? 46.f : Before;
  const auto size=mesh->bbox()[1]-mesh->bbox()[0], mid=(mesh->bbox()[0]+mesh->bbox()[1])*.5f;
  auto pose=Matrix4x4::mkIdentity();
  const auto at=target-way*before;
  pose.translate(at.x,target.y-(table.blade ? 50.f : 20.f),at.z);
  pose.rotateOY(std::atan2(-way.z,way.x)*180.f/float(M_PI));
  pose.scale(6.f/size.x,1,1);
  pose.translate(-mid.x,-mesh->bbox()[0].y,-mid.z);
  table.wall=std::make_unique<PhysicMesh>(*mesh,*world.physic(),false,pose);
  WorldEntities::SceneEntry data;
  data.visible=true;data.solid=true;data.fixed=true;
  data.visual=std::make_shared<asset::VisualMesh>();data.visual->type=asset::VisualType::MESH;data.visual->name="NW_HARBOUR_CRATE_01.3DS";
  table.wallVisual=std::make_unique<ObjVisual>();table.wallVisual->setVisual(data,world,false,false);
  table.wallVisual->setObjMatrix(pose);
  const auto from=at-way*20.f+Vec3(0,12,0);
  const auto hit=world.physic()->ray(from,from+way*40.f);
  event("item_table_wall","\"at_cm\":"+ragdollVector(at)+",\"way\":"+ragdollVector(way)+",\"solid\":"+(hit.hasCol?"true":"false"));
  return hit.hasCol;
  }

void tablePlace(ItemTable& table,ItemWake& wake,World& world,size_t count,uint32_t order,bool wall) {
  if(wake.itemWakeTable==nullptr || wake.itemWakeCalibrationEnd!=0 || (wake.itemWakeCase!="arrow" && wake.itemWakeCase!="sword")) {
    arenaAbort("item-table expects item-wake setup arrow|sword and its table first");return;
    }
  for(auto& i:wake.itemWakeItems)world.removeItem(*i.item);
  wake.itemWakeItems.clear();wake.itemWakePreparing=false;wake.itemWakeRunning=false;
  for(auto& i:table.items)world.removeItem(*i.item);
  const bool failed=table.failed;
  const auto fitted=table.fitted;
  table=ItemTable();
  table.failed=failed;table.fitted=fitted;
  table.blade=wake.itemWakeCase=="sword";table.order=order;

  auto target=table.blade ? bladeWay(wake).target : wake.itemWakeCenter+Vec3(0,80,0);
  if(table.fitted!=wake.itemWakeCase) {
    if(!tableFit(wake,world,target,table.blade)) {arenaAbort("item-table: no table has room for all");return;}
    table.fitted=wake.itemWakeCase;
    }
  target.y=tabletop(wake,world,target);
  const auto places=tablePlaces(wake,world,target,table.blade);
  if(count==0 || places.size()<count) {arenaAbort("item-table: no place for so many");return;}
  // Order 0: the target is made first, 1: last, any other: shuffled by this number.
  std::vector<size_t> turns(count);
  std::iota(turns.begin(),turns.end(),size_t(0));
  if(order==1)
    std::reverse(turns.begin(),turns.end());
  if(order>1)
    std::shuffle(turns.begin(),turns.end(),std::mt19937(order));
  table.items.resize(count);
  std::string made;
  for(size_t i:turns) {
    auto&      it    =table.items[i];
    const auto symbol=world.rules().findSymbolIndex(i==0 && table.blade ? "ITFO_BEER" : "ITFO_APPLE");
    it.item=symbol==size_t(-1) ? nullptr : world.addItem(symbol,places[i]);
    const auto* mesh=it.item==nullptr ? nullptr : Resources::loadMesh(it.item->handle().visual);
    if(mesh==nullptr) {arenaAbort("item-table: no item to place");return;}
    const auto mid=(mesh->bbox()[0]+mesh->bbox()[1])*.5f;
    it.initial=places[i]+Vec3(-mid.x,.05f-mesh->bbox()[0].y,-mid.z);
    it.item->setPosition(it.initial.x,it.initial.y,it.initial.z);
    if(i==0)table.target=places[i]+Vec3(0,mid.y-mesh->bbox()[0].y,0);
    made+=(made.empty()?"":",")+std::to_string(i);
    }
  if(wall && !tableWall(table,wake,world,places[0])) {arenaAbort("item-table: no wall in front of the table");return;}
  table.hasWall=wall;
  itemWakeContext().cam=C_Hold;
  lookFrom(table.target+(table.blade ? Vec3(-150,130,190) : Vec3(-60,120,-200)),table.target);
  event("item_table_place","\"weapon\":"+jsonStr(wake.itemWakeCase)+",\"items\":"+std::to_string(count)+",\"order\":"+
    std::to_string(order)+",\"wall\":"+(wall?"true":"false")+",\"made\":["+made+"],\"target_cm\":"+ragdollVector(table.target));
  }

void tableStrike(ItemTable& table,ItemWake& wake,World& world,Npc& player) {
  if(table.items.empty() || table.running) {arenaAbort("item-table place first");return;}
  for(const auto& i:table.items)
    table.bodyless+=!i.item->isDynamic();
  if(table.blade) {
    auto& npc=*wake.itemWakeActors.front();
    npc.setPosition(wake.itemWakeSwordRoot);npc.setDirection({0,0,1});npc.updateTransform();
    if(!npc.setAnim(Npc::Anim::AttackL)) {arenaAbort("item-table: the sword swing was refused");return;}
    }
  else {
    const auto symbol=world.rules().findSymbolIndex("ITRW_ARROW");
    if(symbol==size_t(-1)) {arenaAbort("item-table: no arrow");return;}
    Item arrow(world,symbol,Item::T_Inventory);
    auto& bullet=world.shootArrow(arrow,table.target-Vec3(70,0,0),Vec3(1,0,0),DynamicWorld::bulletSpeed);
    bullet.setOrigin(&player);bullet.setPrecise(1.f);
    }
  table.running=true;table.start=world.tickCount();table.sample=table.start;table.step=world.physic()->simulationStep();
  }

void tableCheck(ItemTable& table) {
  if(!table.running) {arenaAbort("item-table strike first");return;}
  table.running=false;
  size_t bodies=0,others=0;
  float  farthest=0;
  for(size_t i=0;i<table.items.size();++i) {
    bodies+=table.items[i].body;
    if(i==0)continue;
    others+=table.items[i].travel>Moved;
    farthest=std::max(farthest,table.items[i].travel);
    }
  auto times=table.steps;
  std::sort(times.begin(),times.end());
  const auto at=[&](double part) {return times.empty() ? 0.f : times[size_t(part*double(times.size()-1))];};
  const bool hit =table.items[0].travel>Moved;
  const bool stopped=!hit && table.blows==0 && bodies==0;
  const bool pass=table.bodyless==table.items.size() && others==0 && (table.hasWall ? stopped : hit && table.blows==1);
  table.failed|=!pass;
  event("item_table_check",std::string("\"weapon\":")+(table.blade?"\"sword\"":"\"arrow\"")+",\"items\":"+std::to_string(table.items.size())+
    ",\"order\":"+std::to_string(table.order)+",\"wall\":"+(table.hasWall?"true":"false")+
    ",\"bodyless_before\":"+std::to_string(table.bodyless)+",\"queries\":"+std::to_string(table.queries)+
    ",\"most_queries_a_step\":"+std::to_string(table.mostQueries)+",\"bodies\":"+std::to_string(bodies)+
    ",\"most_bodies_a_step\":"+std::to_string(table.mostBodies)+",\"target_moved\":"+(hit?"true":"false")+
    ",\"target_travel_cm\":"+ragdollNumber(table.items[0].travel)+",\"blows\":"+std::to_string(table.blows)+
    ",\"velocity_cm_s\":"+ragdollVector(table.velocity)+",\"others_moved\":"+std::to_string(others)+
    ",\"others_travel_cm\":"+ragdollNumber(farthest)+",\"step_ms_median\":"+ragdollNumber(at(.5))+
    ",\"step_ms_p95\":"+ragdollNumber(at(.95))+",\"step_ms_max\":"+ragdollNumber(at(1.))+",\"pass\":"+(pass?"true":"false"));
  }

} // namespace

// The bodies a query has given out, in its own order.
void itemTableWoken(ItemTable& table,World& world,size_t budget,bool weapon,std::span<const Item* const> given) {
  if(!table.running)
    return;
  const auto step=world.physic()->simulationStep();
  if(step!=table.queryStep) {table.queryStep=step;table.stepQueries=0;table.stepBodies=0;}
  ++table.queries;
  table.mostQueries=std::max(table.mostQueries,++table.stepQueries);
  table.mostBodies =std::max(table.mostBodies,table.stepBodies+=given.size());
  if(given.empty())
    return;
  std::string ids;
  for(const auto* i:given) {
    const auto it=std::find_if(table.items.begin(),table.items.end(),[&](const auto& entry) {return entry.item==i;});
    ids+=(ids.empty()?"":",")+(it==table.items.end() ? "-1" : std::to_string(it-table.items.begin()));
    }
  event("item_table_query","\"step\":"+std::to_string(step-table.step)+",\"query\":"+std::to_string(table.queries)+
    ",\"weapon\":"+(weapon?"true":"false")+",\"budget\":"+std::to_string(budget)+",\"given\":["+ids+"]");
  }

void itemTableFields(ItemTable& table,World& world) {
  if(!table.running || table.sample==world.tickCount())
    return;
  table.sample=world.tickCount();
  table.steps.push_back(world.physic()->physicsStats().stepMilliseconds);
  for(auto& i:table.items) {
    i.body|=i.item->isDynamic();
    i.travel=std::max(i.travel,(i.item->position()-i.initial).length());
    }
  // Between two blows the target only slows down along the ground.
  const auto  v    =table.items[0].item->isDynamic() ? table.items[0].item->physicsVelocity() : Vec3();
  const float speed=Vec2(v.x,v.z).length();
  if(speed>table.speed+40.f) {
    if(++table.blows==1)
      table.velocity=v;
    event("item_table_blow","\"ms\":"+std::to_string(world.tickCount()-table.start)+",\"step\":"+
      std::to_string(world.physic()->simulationStep()-table.step)+",\"speed_before_cm_s\":"+ragdollNumber(table.speed)+
      ",\"velocity_cm_s\":"+ragdollVector(v)+",\"at_cm\":"+ragdollVector(table.items[0].item->position()));
    }
  table.speed=speed;
  }

// Items around one on the way of a weapon (#2403), after item-wake setup arrow|sword:
// item-table place <count> <order> [wall] | strike | check | verdict
bool itemTableCommand(ItemTable& table,const std::vector<std::string>& a,World& w,Npc& pl) {
  if(a.size()<2 || a[0]!="item-table")
    return false;
  auto& wake=itemWakeContext().itemWake;
  if(a[1]=="place" && (a.size()==4 || (a.size()==5 && a[4]=="wall")))
    tablePlace(table,wake,w,size_t(std::atoi(a[2].c_str())),uint32_t(std::atoi(a[3].c_str())),a.size()==5);
  else if(a[1]=="strike" && a.size()==2)tableStrike(table,wake,w,pl);
  else if(a[1]=="check" && a.size()==2)tableCheck(table);
  else if(a[1]=="verdict" && a.size()==2) {
    if(table.failed)arenaAbort("item-table: a blow missed its item or moved another");
    for(auto& i:table.items)w.removeItem(*i.item);
    table=ItemTable();
    }
  else arenaAbort("item-table expects place <count> <order> [wall], strike, check or verdict");
  return true;
  }

} // namespace testbench_detail
