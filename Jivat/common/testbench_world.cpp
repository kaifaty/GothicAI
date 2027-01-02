#include "testbench_internal.h"
#include "graphics/clusterpagepool.h"
#include "physics/ragdoll.h"
#include "testbench.h"
#include "texturedump.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>

#include <Tempest/Log>

#include "appcadence.h"
#include "frameprofile.h"
#include "game/gamerules.h"
#include "game/gamesession.h"
#include "modkit/modgamerules.h"
#include "modkit/rpg_story_programs.h"
#include "worldbase.h"
#include "settings.h"
#include "graphics/mesh/footik.h"
#include "graphics/mesh/skeleton.h"
#include "graphics/renderer.h"
#include "graphics/worldview.h"
#include "physics/terrainqueries.h"
#include "loadprobe.h"
#include "resources.h"
#include "physics/dynamicworld.h"
#include "world/entitysimulation.h"
#include "world/npcsimtier.h"
#include "world/aiqueue.h"
#include "world/objects/interactive.h"
#include "world/objects/npc.h"
#include "world/objects/item.h"
#include "world/world.h"
#include "world/chunkresidency.h"

// resources.cpp: texture residency of a deterministic bench (`deterministic on`)
extern bool benchTexturesSettle;
extern bool benchTexturesFrozen;

using namespace Tempest;
using namespace testbench_detail;

namespace {

bool checkOreTrail(World& world,const WorldRegions::Region& region,Vec3 at) {
  const bool fromNorth=region.world=="NEWWORLD.ZEN";
  const auto pos=region.toGlobal(at);
  if(!world.hasJoinedPass() || std::abs(pos.x-30650)>300 || pos.y<4700 || pos.y>5150 ||
     (fromNorth ? pos.z>-46500 || pos.z<-47800 : pos.z<-44700 || pos.z>-43500))
    return false;
  auto& physics=*world.physic();
  auto& collision=physics.collision();
  auto* terrain=collision.terrainQueries();
  std::vector<CollisionWorld::QueryResult> hits;
  // Cast on the shared row too. Two coincident edge hits are one floor.
  for(int x=30500;x<=30800;x+=50) {
    float previous=0;
    for(int z=-46600;z<=-44400;z+=50) {
      const auto p=region.toLocal({float(x),4900,float(z)});
      if(!physics.terrainReady(p,p))
        return false;
      const auto hit=collision.rayCast(p+Vec3(0,4000,0),p-Vec3(0,500,0),1u<<DynamicWorld::C_Landscape,false,&hits);
      const float y=region.toGlobal(hit.point).y;
      const bool adjacent=fromNorth ? z<-45500 : z>-45500;
      if(!hit.hasHit || hit.sourceTriangle==UINT32_MAX || hit.normal.y<0.9f || y<4800 || y>5050 ||
         (previous!=0 && std::abs(y-previous)>12) || (z!=-45500 && terrain->fromNeighbour(hit.sourceTriangle)!=adjacent) ||
         std::any_of(hits.begin(),hits.end(),[&](const auto& h) { return std::abs(hit.point.y-h.point.y)>0.5f; })) {
        Log::e("Ore trail support failed at ",x,", ",z,", hits=",hits.size(),", y=",y,", normal=",hit.normal.y);
        return false;
        }
      previous=y;
      }
    }
  return true;
  }

bool checkRegionalTerrain(World& world,Vec3 at,bool both) {
  auto* view=world.view();
  auto& physics=*world.physic();
  auto& collision=physics.collision();
  auto* terrain=collision.terrainQueries();
  if(!view || !terrain || !terrain->window() || terrain->starting())
    return false;
  const size_t local=view->residentLandscapeCells(false);
  const size_t other=view->residentLandscapeCells(true);
  size_t localHits=0,otherHits=0;
  std::vector<CollisionWorld::QueryResult> hits;
  // Distinguish the two actual source ranges even where both slopes are
  // under the same vertical ray. Restrict probes to the committed window.
  for(int x=-4;x<=4;++x)
    for(int z=-4;z<=4;++z) {
      const Vec3 p=at+Vec3(float(x)*1000,0,float(z)*1000);
      if(!physics.terrainReady(p,p))
        continue;
      collision.rayCast({p.x,30000,p.z},{p.x,-30000,p.z},1u<<DynamicWorld::C_Landscape,true,&hits);
      for(const auto& hit:hits)
        if(hit.sourceTriangle!=UINT32_MAX)
          (terrain->fromNeighbour(hit.sourceTriangle) ? otherHits : localHits)++;
      }
  const bool pass=local && localHits && (other!=0)==both && (otherHits!=0)==both;
  const auto stats=terrain->window()->stats();
  event("regional_terrain","\"world\":"+jsonStr(world.name())+",\"near\":"+std::to_string(local)+
        ",\"other_near\":"+std::to_string(other)+",\"hits\":"+std::to_string(localHits)+
        ",\"other_hits\":"+std::to_string(otherHits)+",\"blocks\":"+std::to_string(stats.active)+
        ",\"evictions\":"+std::to_string(stats.evictions)+",\"pass\":"+(pass ? "true" : "false"));
  return pass;
  }

bool checkMineExit(World& world,const WorldRegions::Region& region,Vec3 at) {
  const bool fromNorth=region.world=="NEWWORLD.ZEN";
  const auto pos=region.toGlobal(at);
  const auto target=fromNorth ? Vec3(29100,4350,-61000) : Vec3(28800,5400,-35600);
  auto& physics=*world.physic();
  auto& collision=physics.collision();
  auto* terrain=collision.terrainQueries();
  if(!world.hasJoinedMine() || (pos-target).length()>300 || !terrain ||
     !world.view() || !world.view()->residentLandscapeCells(true) || !physics.terrainReady(at,at))
    return false;
  const auto floor=collision.rayCast(at+Vec3(0,100,0),at-Vec3(0,50,0),1u<<DynamicWorld::C_Landscape);
  return floor.hasHit && floor.sourceTriangle!=UINT32_MAX && terrain->fromNeighbour(floor.sourceTriangle) &&
         std::abs(floor.point.y-at.y)<15 && floor.normal.y>0.9f;
  }

bool checkRegionalNpcs(World& w,std::string_view phase) {
  if(!w.hasJoinedPass())
    return false;
  const auto route=[&](const char* from,const char* to,std::string_view via) {
    auto* a=w.findWayPoint(from);
    auto* b=w.findWayPoint(to);
    if(!a || !b)
      return false;
    auto path=w.wayTo(*a,*b);
    if(path.first()!=a || path.last()!=b)
      return false;
    bool crossed=false;
    while(auto* wp=path.pop()) {
      if(wp->name.starts_with("REGION_")) {
        if(!wp->name.starts_with(via) || wp->connections().size()!=2 ||
           wp->position().y-wp->groundPos.y>180.f || wp->position().y<=wp->groundPos.y) {
          say("regional route failed at "+wp->name+" height_cm="+std::to_string(wp->position().y-wp->groundPos.y));
          return false;
          }
        crossed=true;
        }
      }
    return crossed;
    };
  const bool trail=route("NW_CITY_MERCHANT_TRADE_04","OC1","REGION_ORE_") &&
                   route("OC1","NW_CITY_MERCHANT_TRADE_04","REGION_ORE_");
  const bool mine=w.hasJoinedMine() ?
    route("NW_PASS_SECRET_17","OW_VM_ENTRANCE","REGION_MINE_") &&
    route("OW_VM_ENTRANCE","NW_PASS_SECRET_17","REGION_MINE_") : !w.findPoint("REGION_MINE_1",false);
  const auto one=[&](const char* name) -> Npc* {
    auto id=w.rules().findSymbolIndex(name);
    return w.findNpcByInstance(id,1) ? nullptr : w.findNpcByInstance(id);
    };
  auto* bosper=one("VLK_413_BOSPER");
  auto* oric=one("PAL_251_ORIC");
  auto* diego=one("PC_THIEFOW");
  const auto hour=w.time().hour();
  const auto scheduled=[&](Npc* npc,const char* name) {
    auto* point=w.findPoint(name,false);
    return point && npc && npc->currentTaPoint()==point;
    };
  const bool clock=(hour==12 || hour==2) &&
    scheduled(bosper,hour==12 ? "NW_CITY_MERCHANT_SHOP01_IN_02" : "NW_CITY_BED_GRITTA") &&
    scheduled(oric,hour==12 ? "OC_EBR_HALL_CENTER" : "OC_EBR_ROOM_02_SLEEP");
  const auto count=w.npcCount();
  bool identity=diego && diego==one("PC_THIEF_NW") && one("PC_MAGE_OW") &&
                one("PC_MAGE_OW")==one("PC_MAGE_NW") && one("PC_FIGHTER_OW") &&
                one("PC_FIGHTER_OW")==one("PC_FIGHTER_DJG");
  if(identity && phase=="transfer") {
    const auto at=diego->position();
    const auto hp=diego->attribute(ATR_HITPOINTS);
    identity=w.addNpc("PC_THIEF_NW","NW_CITY_MERCHANT_TRADE_02")==diego &&
             w.npcCount()==count && diego->attribute(ATR_HITPOINTS)==hp && (diego->position()-at).length()<1.f;
    }
  if(identity && phase!="check") {
    const auto* rules=dynamic_cast<const modkit::ModGameRules*>(&w.rules());
    identity=rules && rules->dialogOwner(uint32_t(diego->instanceSymbol()))==w.rules().findSymbolIndex("PC_THIEF_NW");
    }
  identity=identity && scheduled(diego,phase=="check" ? "LOCATION_02_05" : "NW_CITY_MERCHANT_TRADE_02");
  const bool pass=trail && mine && identity && clock && count==(w.hasJoinedAddon() ? 2267u : 1766u);
  event("regional_npcs","\"phase\":"+jsonStr(phase)+",\"count\":"+std::to_string(count)+
        ",\"hour\":"+std::to_string(hour)+",\"trail\":"+std::to_string(trail)+",\"mine\":"+std::to_string(mine)+
        ",\"identity\":"+std::to_string(identity)+",\"clock\":"+std::to_string(clock)+
        ",\"pass\":"+(pass ? "true" : "false"));
  return pass;
  }

// Stock fixtures in the castle and at the Khorinis market. Deliberately use
// source IDs and positions, independent of the order of the runtime arrays.
bool checkNeighbourObjects(World& world,std::string_view phase) {
  const auto* active=WorldRegions::find(world.name());
  if(!active || !world.physic()->movingTerrain())
    return false;
  const bool valley=active->world=="NEWWORLD.ZEN";
  const auto& other=WorldRegions::neighbour(*active);
  const auto expected=active->toLocal(other.toGlobal(valley ? Vec3(-2011,690,-2871) : Vec3(7319,270,-5884)));
  const auto key=[](std::string_view name,uint32_t id) {
    return WorldEntities::Key::placed(name,"base_gothic",std::to_string(id));
    };
  if(phase=="pass") {
    const auto at=[&](const WorldEntities::Key& placement,Vec3 global) {
      const auto tree=world.vobAttachmentSnapshot(placement);
      return !tree.empty() && tree.front().hasRenderedPosition &&
             (active->toGlobal(tree.front().renderedPosition)-global).length()<1.f;
      };
    const bool north=at(key("NEWWORLD.ZEN",7425),{31166,4752,-43491});
    const bool south=at(key("OLDWORLD.ZEN",7130),{31084,5021,-46998});
    event("regional_trees","\"north\":"+std::to_string(north)+",\"south\":"+std::to_string(south)+
          ",\"pass\":"+(north && south ? "true" : "false"));
    return north && south;
    }
  Interactive* door=nullptr;
  Interactive* chest=nullptr;
  Item* item=nullptr;
  for(uint32_t i=0;auto* mob=world.mobsiById(i);++i) {
    if(mob->placementKey()==key(other.world,valley ? 977 : 22868)) door=mob;
    if(mob->placementKey()==key(other.world,valley ? 232 : 20935)) chest=mob;
    }
  for(uint32_t i=0;auto* it=world.itmById(i);++i)
    if(it->placementKey()==key(other.world,valley ? 63 : 20034)) item=it;
  if(!door || !door->isDoor() || !chest || !chest->isContainer() || !item ||
     (door->position()-expected).length()>1.f)
    return false;
  const bool near=phase!="away";
  const auto expectedView=[near](const StreamedVisual& v) {
    return v.isViewPublished()==near && (v.viewNodesCount()>0)==near;
    };
  const auto mesh=[&](uint32_t id) {
    const auto objects=world.vobAttachmentSnapshot(key(other.world,id));
    return !objects.empty() && objects.front().hasRenderedPosition==near;
    };
  const bool prop=mesh(valley ? 720 : 20933);
  const bool tree=mesh(valley ? 143 : 19802);
  const auto* itemView=item->objVisual();
  const bool views=expectedView(door->objVisual()) && expectedView(chest->objVisual()) &&
                   (itemView ? expectedView(*itemView) : !near);
  bool hit=false;
  if(near) {
    const auto center=door->position()+Vec3(0,100,0);
    const Vec3 dz(0,0,50);
    if(!world.physic()->terrainReady(center-dz,center+dz))
      return false;
    std::vector<CollisionWorld::QueryResult> hits;
    world.physic()->collision().rayCast(center-dz,center+dz,1u<<DynamicWorld::C_Object,true,&hits);
    for(const auto& h:hits)
      hit|=h.body && h.body->payload()==door;
    }
  if(phase=="prepare") {
    door->setAsCracked(true);
    door->resetPositionToTA(1);
    }
  const bool state=door->stateId()==1 && door->isCracked() && !door->isLocked();
  const bool pass=views && prop && tree && state && hit==(phase=="prepare");
  event("regional_objects","\"phase\":"+jsonStr(phase)+",\"source\":"+jsonStr(other.world)+
        ",\"door_cm\":"+ragdollVector(door->position())+",\"views_ok\":"+std::to_string(views)+
        ",\"prop_ok\":"+std::to_string(prop)+",\"tree_ok\":"+std::to_string(tree)+
        ",\"open\":"+std::to_string(state)+",\"door_hit\":"+std::to_string(hit)+
        ",\"pass\":"+(pass ? "true" : "false"));
  return pass;
  }

// The migration oracle deliberately uses the public game API. A generated input file is replayed
// verbatim by the other backend: even waypoint ground adjustment must not change the queries.
void physicsDump(World& w, const Npc& pl, size_t count, uint32_t seed, const std::string& input) {
  struct Query { Vec3 from, to; float radius=0; };
  std::vector<Query> queries;
  if(!input.empty()) {
    std::ifstream file(input);
    Query q;
    while(file >> q.from.x >> q.from.y >> q.from.z >> q.to.x >> q.to.y >> q.to.z >> q.radius)
      queries.push_back(q);
    if(queries.empty() || !file.eof()) {
      say("physics dump failed: malformed or empty query file " + input);
      return;
      }
    } else {
    std::vector<Spot> points;
    w.findWayPoint(pl.position(),[&](const WayPoint& wp) {
      Spot point;
      point.name=wp.name;
      point.pos=wp.pos;
      points.push_back(point);
      return false;
      });
    std::sort(points.begin(),points.end(),[](const Spot& a, const Spot& b) { return a.name<b.name; });
    if(points.empty()) {
      say("physics dump failed: no waypoints");
      return;
      }
    auto next = [&]() {
      seed ^= seed<<13;
      seed ^= seed>>17;
      seed ^= seed<<5;
      return seed;
      };
    if(seed==0) seed=1;
    auto random = [&](float lo, float hi) { return lo+(hi-lo)*(float(next()>>8)/16777216.f); };
    queries.reserve(count);
    for(size_t i=0;i<count;++i) {
      const auto& point=points[next()%points.size()];
      Query q;
      q.from=point.pos+Vec3(random(-500,500),random(50,1500),random(-500,500));
      if(i%4<2) {
        // Vertical ground probes cover the directions used by Foot IK and locomotion.
        q.to=q.from-Vec3(0,random(500,4000),0);
        }
      else if(i%4==2) {
        q.to=q.from+Vec3(random(-5000,5000),random(-1000,1000),random(-5000,5000));
        }
      else {
        q.to=points[next()%points.size()].pos+Vec3(random(-500,500),random(50,1500),random(-500,500));
        }
      static constexpr float radii[]={0.1f,1.f,5.f,25.f,50.f,100.f};
      q.radius=radii[next()%6];
      queries.push_back(q);
      }
    say("physics dump waypoints " + std::to_string(points.size()));
    }
  std::FILE* queryFile=std::fopen((outDir+"/physics-queries.tsv").c_str(),"w");
  std::FILE* resultFile=std::fopen((outDir+"/physics-results.jsonl").c_str(),"w");
  if(queryFile==nullptr || resultFile==nullptr) {
    if(queryFile!=nullptr) std::fclose(queryFile);
    if(resultFile!=nullptr) std::fclose(resultFile);
    say("physics dump failed: cannot create output files");
    return;
    }
  for(const auto& q:queries)
    std::fprintf(queryFile,"%.9g %.9g %.9g %.9g %.9g %.9g %.9g\n",double(q.from.x),double(q.from.y),double(q.from.z),
                 double(q.to.x),double(q.to.y),double(q.to.z),double(q.radius));
  std::fclose(queryFile);
  for(int kind=0;kind<2;++kind) {
    const char* name=kind==0 ? "ray" : "sphere";
    auto cast = [&](const Query& q) { return kind==0 ? w.physic()->ray(q.from,q.to) : w.physic()->sweep(q.from,q.to,q.radius); };
    for(size_t i=0;i<std::min<size_t>(4096,queries.size());++i)
      (void)cast(queries[i]);
    std::vector<double> batchTimes;
    // Timing batches avoids the clock overhead dominating cheap individual queries. JSON/file IO
    // happens outside the timed block, and every batch has the same mixture in both backends.
    constexpr size_t batchSize=256;
    for(size_t begin=0;begin<queries.size();begin+=batchSize) {
      const size_t end=std::min(begin+batchSize,queries.size());
      std::vector<DynamicWorld::RayLandResult> results(end-begin);
      const auto start=std::chrono::steady_clock::now();
      for(size_t i=begin;i<end;++i)
        results[i-begin]=cast(queries[i]);
      const auto elapsed=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-start).count();
      batchTimes.push_back(double(elapsed)/double(end-begin));
      for(size_t i=begin;i<end;++i) {
        const auto& r=results[i-begin];
        const std::string sector=jsonStr(r.sector!=nullptr ? r.sector : "");
        std::fprintf(resultFile,"{\"kind\":\"%s\",\"id\":%zu,\"hit\":%s,\"point\":[%.9g,%.9g,%.9g],\"normal\":[%.9g,%.9g,%.9g],\"material\":%u,\"sector\":%s,\"fraction\":%.9g}\n",
                     name,i,r.hasCol ? "true" : "false",r.hasCol ? double(r.v.x) : 0.0,r.hasCol ? double(r.v.y) : 0.0,r.hasCol ? double(r.v.z) : 0.0,
                     double(r.n.x),double(r.n.y),double(r.n.z),unsigned(r.mat),sector.c_str(),double(r.hitFraction));
        }
      }
    std::sort(batchTimes.begin(),batchTimes.end());
    if(!batchTimes.empty()) {
      const auto percentile=[&](double p) { return batchTimes[size_t(p*double(batchTimes.size()-1))]; };
      say(std::string("physics timing ")+name+" count "+std::to_string(queries.size())+
          " batch 256 ns/query p50 "+std::to_string(percentile(0.5))+" p95 "+std::to_string(percentile(0.95)));
      }
    }
  std::fclose(resultFile);
  say("physics dump complete " + std::to_string(queries.size()) + " rays and spheres");
  }

}

namespace testbench_detail {

bool worldCommand(const WorldContext& context,const std::string& line,const std::vector<std::string>& a,
                  World& w,Npc& pl,PlayerControl& ctrl) {
  auto& state=context.world;
  const auto& c=a[0];
  if(c=="teleport") {
    if(a.size()==3 && a[1]=="gate" && (a[2]=="open" || a[2]=="physics" || a[2]=="view" || a[2]=="failure"))
      state.teleportGate=a[2];
    else if(a.size()==3 && a[1]=="ai") {
      const auto* wp=w.findPoint(a[2],false);
      if(!wp) {arenaAbort("missing teleport waypoint");return true;}
      pl.aiPush(AiQueue::aiTeleport(*wp));
      }
    else if(a.size()==3 && a[1]=="portal")
      w.triggerChangeWorld(w.name(),a[2]);
    else if(a.size()==3 && a[1]=="equip") {
      const auto id=w.rules().findItemInstance(a[2]);
      auto* item=id ? pl.addItem(*id,1) : nullptr;
      if(!item) {arenaAbort("missing teleport rune or scroll");return true;}
      pl.changeAttribute(ATR_MANAMAX,400-pl.attribute(ATR_MANAMAX),false);
      pl.changeAttribute(ATR_MANA,400-pl.attribute(ATR_MANA),false);
      pl.setTalentSkill(TALENT_MAGE,6);
      const auto spell=item->spellId();
      pl.useItem(*id,Item::NSLOT,true);
      if(!pl.drawSpell(spell)) {
        auto& pending=movablesContext().movables;
        pending.spellEquipPending=spell;
        pending.spellEquipUntil=w.tickCount()+3000;
        }
      }
    else if(a.size()==2 && a[1]=="cast") {
      const auto result=pl.beginCastSpell();
      if(result!=Npc::BC_Cast && result!=Npc::BC_Invest) {arenaAbort("cannot cast teleport spell");return true;}
      }
    else if(a.size()==3 && a[1]=="mana") {
      if(pl.attribute(ATR_MANA)!=int32_t(num(a,2,-1))) arenaAbort("wrong mana balance after teleport");
      }
    else if((a.size()==3 || a.size()==4) && a[1]=="check") {
      bool found=false;
      w.detectNpc(pl.position(),200,[&](Npc& actor) {found|=&actor==&pl;});
      const bool away=a[2]=="away";
      const auto hp=pl.attribute(ATR_HITPOINTS);
      if(away && w.teleporting())
        pl.changeAttribute(ATR_HITPOINTS,-1,false);
      const auto* to=a.size()>3 ? w.findPoint(a[3],true) : nullptr;
      const bool bound=pl.entityId() && w.activeActor(pl.entityId())==&pl && pl.inTransit()==away;
      const bool covered=away || w.physic()->terrainReady(pl.position(),pl.position(),NpcSimTiers::PhysicsRadius);
      const bool pass=bound && covered && (away || a[2]=="here") && w.teleporting()==away && pl.bodySuspended()==away &&
                      found!=away && hp==pl.attribute(ATR_HITPOINTS) &&
                      (a.size()==3 || (to && (to->position()-pl.position()).length()<150.f));
      event("teleport_check","\"actor\":"+std::to_string(pl.entityId().raw)+",\"covered\":"+(covered?"true":"false")+
            ",\"tick\":"+std::to_string(w.tickCount())+",\"away\":"+(w.teleporting()?"true":"false")+
            ",\"body\":"+(pl.bodySuspended()?"false":"true")+",\"found\":"+(found?"true":"false")+
            ",\"hp\":"+std::to_string(hp)+",\"mana\":"+std::to_string(pl.attribute(ATR_MANA))+
            ",\"at\":"+ragdollVector(pl.position())+",\"pass\":"+(pass?"true":"false"));
      if(!pass) arenaAbort("teleport invariant failed");
      }
    else arenaAbort("invalid teleport command");
    }
  else if(c=="physics" && a.size()>1 && a[1]=="dump") {
    physicsDump(w,pl,size_t(std::clamp(num(a,2,100000),1.f,1000000.f)),uint32_t(num(a,3,73013)),a.size()>4 ? a[4] : "");
    }
  else if(c=="physics" && a.size()==2 && a[1]=="flags-check") {
    struct Flag {const char* key;bool Settings::PhysicsFlags::*member;};
    const Flag flags[]{
      {"ragdoll",&Settings::PhysicsFlags::ragdoll},
      {"ragdoll_quest_guard",&Settings::PhysicsFlags::questGuard},
      {"living_bodies",&Settings::PhysicsFlags::livingBodies},
      {"arrow_physics",&Settings::PhysicsFlags::arrowPhysics},
      {"arrow_sticking",&Settings::PhysicsFlags::arrowSticking},
      {"spell_physics",&Settings::PhysicsFlags::spellPhysics},
      {"body_impact_damage",&Settings::PhysicsFlags::bodyImpactDamage},
      {"body_traces",&Settings::PhysicsFlags::bodyTraces},
      {"blood",&Settings::PhysicsFlags::blood},
      {"movable_vobs",&Settings::PhysicsFlags::movableVobs},
      {"item_hulls",&Settings::PhysicsFlags::itemHulls},
      {"item_deepest_contact",&Settings::PhysicsFlags::itemDeepestContact},
      {"ragdoll_birth_guard",&Settings::PhysicsFlags::ragdollBirthGuard},
      {"ragdoll_brace",&Settings::PhysicsFlags::ragdollBrace},
      {"bump_reactions",&Settings::PhysicsFlags::bumpReactions},
      {"wall_reach",&Settings::PhysicsFlags::wallReach},
      {"wall_stop",&Settings::PhysicsFlags::wallStop},
      {"high_fall_ragdoll",&Settings::PhysicsFlags::highFallRagdoll},
      {"traversal",&Settings::PhysicsFlags::traversal},
      {"furniture_parts",&Settings::PhysicsFlags::furnitureParts},
      {"placed_items",&Settings::PhysicsFlags::placedItems},
      {"cloth",&Settings::PhysicsFlags::cloth}
      };
    auto& npc=context.subjectOf(pl);
    const auto tick=w.tickCount();
    bool pass=true;
    for(const auto& flag:flags) {
      const int original=Settings::getI("GAME",flag.key);
      pass&=(Settings::physicsFlags().*flag.member)==(original!=0);
      for(const std::string_view phase:{"off","on","restore"}) {
        const int value=phase=="restore" ? original : int(phase=="on");
        Settings::setI("GAME",flag.key,value);
        const bool immediate=Settings::physicsFlags().*flag.member;
        npc.prepareRagdoll();npc.prepareLivingBody();
        const int configured=Settings::getI("GAME",flag.key);
        const bool cached=Settings::physicsFlags().*flag.member;
        const bool same=w.tickCount()==tick;
        const bool ok=immediate==(value!=0) && cached==(configured!=0) && configured==value && same;
        pass&=ok;
        event("physics_flags_check","\"flag\":"+jsonStr(flag.key)+",\"phase\":"+jsonStr(phase)+
          ",\"original\":"+std::to_string(original)+",\"configured\":"+std::to_string(configured)+
          ",\"cached\":"+(cached?"true":"false")+",\"prepared\":true,\"same_dispatch\":"+(same?"true":"false")+
          ",\"pass\":"+(ok?"true":"false"));
        }
      }
    if(!pass) arenaAbort("physics flag snapshot differs in same dispatch");
    }
  else if(c=="physics" && a.size()==2 && a[1]=="stats") {
    const auto stats=w.physic()->physicsStats();
    char text[200];
    std::snprintf(text,sizeof(text),"physics stats step_ms=%.6f bodies=%zu rays=%llu",
                  double(stats.stepMilliseconds),stats.bodies,(unsigned long long)stats.rays);
    say(text);
    }
  else if(c=="world-data" && (a.size()==3 || a.size()==4) && a[1]=="story" && WorldRegions::find(a[2])) {
    auto* mr=dynamic_cast<modkit::ModGameRules*>(&w.rules());
    auto* sp=mr ? mr->storyPrograms() : nullptr;
    if(!sp || !sp->isLoaded()) {
      arenaAbort("world-data story requires native story programs");
      return true;
      }
    auto& store=w.gameSession().modHost().stateStore();
    auto& log=mr->story().questLog();
    const auto* quest=w.gameSession().contentRegistry().findQuest("base_gothic:topicbrutuskasse");
    const std::string_view phase=a.size()==4 ? std::string_view(a[3]) : "visit";
    if(!quest || (phase!="visit" && phase!="prepare" && phase!="check" && phase!="ready" &&
                  phase!="chapter" && phase!="trigger")) {
      arenaAbort("world-data story requires a stock quest and a supported phase");
      return true;
      }
    if(phase=="prepare") {
      log.add(quest->title,QuestLog::Mission);
      log.addEntry(quest->title,"Regional journal entry");
      auto& note=store.startQuest("bench:regional","Regional note",modkit::QuestSection::Note,"bench",w.tickCount());
      store.addQuestEntry(note.id,"First visit",w.tickCount());
      mr->story().syncQuest(note);
      }
    const bool valley=a[2]=="OLDWORLD.ZEN";
    if(phase=="ready")
      mr->story().setStoryFlag(valley ? "MIS_READYFORCHAPTER3" : "MIS_READYFORCHAPTER4",1);
    auto value=[&](const char* key) { return sp->globalInt(key).value_or(-1); };
    const auto* topic=log.findQuest(quest->title);
    const auto* note=log.findQuest("Regional note");
    const auto level=value("CURRENTLEVEL");
    const auto expected=value(valley ? "OLDWORLD_ZEN" : "NEWWORLD_ZEN");
    const auto stored=mr->story().storyFlag("CURRENTLEVEL");
    const auto latch=mr->story().storyFlag(valley ? "B_CHAPTER4_ONETIME" : "B_CHAPTER3_ONETIME");
    const auto trigger=value(valley ? "ENTER_OLDWORLD_FIRSTTIME_TRIGGER_ONETIME" : "EVT_CAVALORNSGOBBOS_FUNC_ONETIME");
    event("regional_story","\"world\":"+jsonStr(w.storyWorld())+",\"phase\":"+jsonStr(phase)+
          ",\"level\":"+std::to_string(level)+",\"expected\":"+std::to_string(expected)+
          ",\"stored\":"+std::to_string(stored)+
          ",\"chapter\":"+std::to_string(mr->storyChapterValue())+",\"latch\":"+std::to_string(latch)+
          ",\"trigger\":"+std::to_string(trigger)+",\"npcs\":"+std::to_string(w.npcCount())+
          ",\"journal\":"+std::to_string(topic ? topic->entry.size() : 0)+
          ",\"notes\":"+std::to_string(note ? note->entry.size() : 0));
    if(w.storyWorld()!=a[2] || level!=expected || expected<0 || (w.hasJoinedPass() && stored!=level) ||
       (phase=="chapter" && (mr->storyChapterValue()!=(valley ? 4 : 3) || latch!=1)) ||
       (phase=="trigger" && trigger!=1) ||
       (phase!="visit" && (!topic || topic->entry.size()!=1 || topic->entry.front()!="Regional journal entry" ||
                           !note || note->entry.size()!=1 || note->entry.front()!="First visit")))
      arenaAbort("world-data story failed region, chapter, trigger or journal");
    }
  else if(c=="world-data" && a.size()==3 && a[1]=="population" &&
          (a[2]=="check" || a[2]=="transfer" || a[2]=="restore")) {
    if(!checkRegionalNpcs(w,a[2]))
      arenaAbort("world-data population failed regional routes, NPC identity or schedule");
    }
  else if(c=="world-data" && a.size()==3 && a[1]=="neighbour" &&
          (a[2]=="prepare" || a[2]=="away" || a[2]=="check" || a[2]=="pass")) {
    if(!checkNeighbourObjects(w,a[2]))
      arenaAbort("world-data neighbour failed object residency, collision or door state");
    }
  else if(c=="world-data" && a.size()==3 && (a[1]=="prepare" || a[1]=="check" ||
          (a[1]=="regional-door" && (a[2]=="prepare" || a[2]=="check")))) {
    const bool regional=a[1]=="regional-door";
    const auto& operation=regional ? a[2] : a[1];
    Interactive* door=nullptr;
    for(uint32_t id=0;auto* mob=w.mobsiById(id);++id) {
      if(!mob->isDoor() || mob->stateCount()<=0) continue;
      if(regional) {
        // Select by placement, independent of load order and saved door state.
        if(mob->fromNeighbour() || mob->placementKey().path.empty()) continue;
        if(door && door->placementKey().path<=mob->placementKey().path) continue;
        }
      else if(mob->placementKey().path!=a[2]) continue;
      door=mob;
      }
    if(!door) {arenaAbort("world-data needs an authored door with an open state");return true;}
    const auto before=door->stateId();
    if(operation=="prepare") {
      if(regional && before>0) {
        arenaAbort("regional door was already open");
        return true;
        }
      door->setAsCracked(true);
      door->resetPositionToTA(1);
      }
    const bool pass=door->stateId()==1 && door->isCracked() && !door->isLocked() &&
                    w.findInteractiveByEntityId(door->entityId())==door;
    event("world_data_door","\"operation\":"+jsonStr(operation)+",\"pass\":"+(pass?"true":"false")+
      ",\"key\":"+jsonStr(door->placementKey().path)+",\"mob_id\":"+std::to_string(w.mobsiId(door))+
      ",\"entity_id\":"+std::to_string(door->entityId().raw)+",\"before\":"+std::to_string(before)+
      ",\"state\":"+std::to_string(door->stateId())+",\"cracked\":"+(door->isCracked()?"true":"false")+
      ",\"locked\":"+(door->isLocked()?"true":"false")+
      ",\"world_load_ms\":"+ragdollNumber(float(w.loadMilliseconds())));
    if(!pass)arenaAbort("world-data door lost its open or cracked state");
    }
#ifdef JIVAT_ENABLE_APP_CADENCE
  else if(c=="cadence" && a.size()==2 && a[1]=="normal") {
    AppCadence::enable(outDir+"/appcadence.csv");FootIk::setProbing(false);
    }
  else if(c=="cadence" && a.size()==2 && a[1]=="check") {
    uint32_t models=0,dead=0,parts=0;
    const auto* skeleton=context.crew.empty() ? nullptr : context.crew.front()->visualSkeleton();
    for(const auto* npc:context.crew) {
      if(skeleton!=nullptr && npc->visualSkeleton()==skeleton && TestBench::ragdollBodyDrawable(*npc)) ++models;
      if(npc->isDead()) ++dead;
      if(const auto* body=npc->ragdollBody()) parts+=uint32_t(body->partCount());
      }
    if(context.crew.size()!=20 || models!=20 || dead!=0 || parts!=0) { arenaAbort("cadence requires twenty loaded live humans");return true; }
    state.cadenceVerified=true;AppCadence::counts(true,models,dead,parts,0,0);
    FrameProfile::setActors(context.crew);
    }
  else if(c=="cadence" && a.size()==3 && a[1]=="die") {
    if(!state.cadenceVerified || !AppCadence::normalClock() || (a[2]!="on" && a[2]!="off") || !AppCadence::arm(a[2]=="on")) { arenaAbort("cadence death start failed");return true; }
    for(auto* npc:context.crew) { npc->setLastHitBy(&pl);if(npc->setRagdollDown(true)) ++state.cadenceDown;npc->prepareRagdoll(); }
    }
  else if(c=="cadence" && a.size()==2 && a[1]=="wait") state.cadenceWait=true;
  else if(c=="cadence" && a.size()==2 && a[1]=="report") {
    uint32_t models=0,dead=0,parts=0,asleep=0;
    for(const auto* npc:context.crew) {
      if(TestBench::ragdollBodyDrawable(*npc)) ++models;
      if(npc->isDead()) ++dead;
      if(const auto* body=npc->ragdollBody()) { parts+=uint32_t(body->partCount());if(body->isSleeping())++asleep; }
      }
    AppCadence::counts(false,models,dead,parts,asleep,state.cadenceDown);
    }
#else
  else if(c=="cadence") {
    arenaAbort("cadence requires a build with JIVAT_ENABLE_APP_CADENCE=ON");
    }
#endif
  else if(c=="waitragdoll") {
    Npc* npc=a.size()>1 ? findNpc(w,pl,a[1]) : nullptr;
    const std::string state=a.size()>2 ? a[2] : "";
    const float timeout=num(a,3,30000);
    if(npc==nullptr || a.size()<3 || a.size()>4 || !std::isfinite(timeout) || timeout<=0 ||
       (state!="sleep" && state!="recovery" && state!="getup" && state!="knockdown")) {
      say("waitragdoll failed: expected <npc> sleep|recovery|getup|knockdown [timeout ms]");
      event("ragdoll_error","\"command\":"+jsonStr(line));
      return true;
      }
    context.ragdoll.waitRagdollNpc=npc; context.ragdoll.waitRagdollState=state;
    context.ragdoll.waitRagdollEnd=context.time+uint64_t(std::min(timeout,300000.f));
    }
  else if(c=="standup" && a.size()==2) {
    Npc* npc=findNpc(w,pl,a[1]);
    if(npc==nullptr || npc->isDead() || !npc->isUnconscious()) {
      say("standup failed: expected an unconscious NPC");
      event("ragdoll_error","\"command\":"+jsonStr(line));
      return true;
      }
    npc->clearAiQueue();
    npc->setExternalControl(false);
    npc->clearState(false); // The normal ZS_Unconscious End hook may enqueue AI_StandUp.
    if(npc->isAiQueueEmpty())
      npc->aiPush(AiQueue::aiStandup());
    event("ragdoll_standup","\"actor\":"+jsonStr(TestBench::who(npc))+
          ",\"t_game_ms\":"+std::to_string(w.tickCount())+
          ",\"control\":\"normal unconscious End hook and native AI_StandUp after sleep\"");
    say("standup "+symName(w,npc));
    }
  else if(c=="crowd" && a.size()==3) {
    const size_t instance=w.rules().findSymbolIndex(a[1]);
    const float count=num(a,2,0);
    if(instance==size_t(-1) || count!=20 || !context.crew.empty()) {
      say("crowd failed: expected one fresh twenty-NPC fixture");
      event("ragdoll_error","\"command\":"+jsonStr(line));
      return true;
      }
    const Vec3 center=pl.position()+facing(pl)*1000.f;
    for(int i=0;i<20;++i) {
      Vec3 at=context.ragdoll.ragdollArenaPlaces.size()==20 ? context.ragdoll.ragdollArenaPlaces[size_t(i)] :
              center+Vec3(float(i%5)*250.f-500.f,0,float(i/5)*250.f-375.f);
      const float ground=groundY(w,at.x,at.z,at.y+200);
      if(!std::isfinite(ground)) {
        event("ragdoll_error","\"reason\":\"twenty-NPC fixture has no ground\"");
        continue;
        }
      at.y=ground;
      Npc* npc=w.addNpc(instance,at);
      if(npc==nullptr) { event("ragdoll_error","\"reason\":\"twenty-NPC fixture insertion failed\""); continue; }
      npc->setExternalControl(true); npc->clearAiQueue(); npc->clearState(false);
      npc->setDirection(pl.position()-at); npc->updateTransform();
      context.crew.push_back(npc);
      }
    if(context.ragdoll.ragdollArenaPlaces.size()==20 && context.crew.size()!=20) { arenaAbort("arena insertion must retain all twenty actors"); return true; }
    if(context.crew.size()==20) {
      context.subject=context.crew[7];
      exec("watch watched",w,pl,ctrl);
      }
    say("crowd "+std::to_string(context.crew.size()));
    event("ragdoll_crowd","\"actors\":"+std::to_string(context.crew.size()));
    }
  else if(c=="down" && a.size()==3 && a[1]=="all" && (a[2]=="dead" || a[2]=="ko")) {
    size_t down=0;
    std::string bodies="[";
    for(auto* npc:context.crew) {
      npc->setLastHitBy(&pl);
      if(npc->setRagdollDown(a[2]=="dead")) ++down;
      npc->prepareRagdoll();
      if(bodies.size()>1) bodies+=",";
      const auto* body=npc->ragdollBody();
      const auto* skeleton=npc->visualSkeleton();
      bodies+="{\"actor_id\":"+std::to_string(w.npcId(npc))+",\"symbol\":"+jsonStr(symName(w,npc))+
              ",\"skeleton\":"+jsonStr(skeleton!=nullptr ? skeleton->name() : std::string_view())+
              ",\"part_count\":"+std::to_string(body!=nullptr ? body->partCount() : 0)+",\"bone_indices\":[";
      if(body!=nullptr)
        for(size_t i=0;i<body->boneIndices().size();++i)
          bodies+=(i>0 ? "," : "")+std::to_string(body->boneIndices()[i]);
      bodies+="]}";
      }
    event("ragdoll_down_bulk","\"actors\":"+std::to_string(context.crew.size())+",\"down\":"+std::to_string(down)+",\"bodies\":"+bodies+"]");
    say("down all "+std::to_string(down));
    }
  else if(c=="down") {
    Npc* npc=a.size()>1 ? findNpc(w,pl,a[1]) : nullptr;
    if(a.size()!=3 || npc==nullptr || (a[2]!="dead" && a[2]!="ko")) {
      say("down failed: expected down <npc> dead|ko: "+line);
      event("ragdoll_error","\"command\":"+jsonStr(line));
      return true;
      }
    const bool inAirBefore=npc->isInAir();
    if(npc!=&pl)
      npc->setLastHitBy(&pl);
    npc->setRagdollDown(a[2]=="dead");
    npc->prepareRagdoll();
    say("down "+symName(w,npc)+" "+a[2]+(npc->isDown() ? "" : " failed"));
    event("ragdoll_down","\"actor\":"+jsonStr(TestBench::who(npc))+",\"death\":"+
          (a[2]=="dead" ? "true" : "false")+",\"down\":"+(npc->isDown() ? "true" : "false")+
          ",\"in_air_before\":"+(inAirBefore ? "true" : "false")+
          ",\"parts\":"+std::to_string(npc->ragdollBody()!=nullptr ? npc->ragdollBody()->partCount() : 0));
    }
  else if(c=="push") {
    Npc* npc=a.size()>1 ? findNpc(w,pl,a[1]) : nullptr;
    const Vec3 direction(num(a,2,0),num(a,3,0),num(a,4,0));
    const float magnitude=num(a,5,0), length=direction.length();
    const bool numbers=a.size()==6 && isNumber(a[2]) && isNumber(a[3]) && isNumber(a[4]) && isNumber(a[5]);
    if(!numbers || npc==nullptr || !std::isfinite(length) || length<1e-6f ||
       !std::isfinite(magnitude) || magnitude<0) {
      say("push failed: expected a physical body and finite direction/impulse: "+line);
      event("ragdoll_error","\"command\":"+jsonStr(line));
      return true;
      }
    const Vec3 impulse=direction*(magnitude/length);
    if(npc->ragdollBody()!=nullptr) {
      npc->addRagdollImpulse(impulse);
      } else if(!npc->isPlayer() || !npc->addSpellImpulse(impulse,false,nullptr)) {
      say("push failed: expected a physical body and finite direction/impulse: "+line);
      event("ragdoll_error","\"command\":"+jsonStr(line));
      return true;
      }
    say("push "+symName(w,npc)+" impulse="+ragdollVector(impulse));
    event("ragdoll_push","\"actor\":"+jsonStr(TestBench::who(npc))+",\"impulse_ns\":"+ragdollVector(impulse));
    }
  else if(c=="world") {
    if(a.size()<2 || a.size()>3 || !Resources::hasWorld(a[1])) {
      arenaAbort("world expects an indexed ZEN and an optional waypoint");
      return true;
      }
    say("world change requested: "+a[1]);
    w.triggerChangeWorld(a[1],a.size()==3 ? std::string_view(a[2]) : std::string_view{});
    // Yield until the next native tick schedules loading; tick() then waits for its completion.
    context.waitUntil = context.time+1;
    }
  else if(c=="world-check") {
    if(a.size()==4 && a[1]=="swim" && isNumber(a[2]) && isNumber(a[3])) {
      state.swimGoal={num(a,2,0),0,num(a,3,0)};
      state.swimDeadline=context.time+480000;
      return true;
      }
    if((a.size()==3 || (a.size()==4 && (a[3]=="opened" || a[3]=="visited"))) && a[2]=="joined") {
      if(!w.hasJoinedAddon()) {
        arenaAbort("expected a joined addon");
        return true;
        }
      const auto global=pl.position()+w.regionOrigin();
      const auto* owner=WorldRegions::isAddon(a[1]) ? &w.regionLayout()->addonFrame() : WorldRegions::find(a[1]);
      if(!owner || w.storyWorld()!=owner->world || !w.regionLayout()->sourceAt(*owner,global) ||
         (owner->toGlobal(owner->toLocal(global))-global).length()>0.03f) {
        arenaAbort("expected a joined region with a reversible terrain address");
        return true;
        }
      if(a.size()==4) {
        auto* rules=dynamic_cast<modkit::ModGameRules*>(&w.rules());
        const auto nw=w.rules().findSymbolIndex("KDW_1400_ADDON_SATURAS_NW");
        const auto adw=w.rules().findSymbolIndex("KDW_14000_ADDON_SATURAS_ADW");
        const auto* mage=w.findNpcByInstance(nw);
        const auto entered=rules ? rules->story().storyFlag("ENTERED_ADDONWORLD") : -1;
        const auto dialog=rules && mage ? rules->dialogOwner(uint32_t(mage->instanceSymbol())) : size_t(-1);
        const bool identity=mage && mage==w.findNpcByInstance(adw) && !w.findNpcByInstance(nw,1) &&
                            !w.findNpcByInstance(adw,1) && dialog==(entered ? adw : nw);
        uint32_t activations=0;
        for(const auto& [key,mechanism]:w.components().mechanisms())
          if(mechanism.signal && mechanism.signal->name=="EVT_ADDON_TROLLPORTAL_TRIGGERSCRIPT_01")
            activations+=mechanism.receiver.emitCount;
        const auto arrows=w.rules().findItemInstance("ItRw_Arrow");
        const auto inventory=arrows ? pl.itemCount(*arrows) : 0;
        const bool pass=identity && entered==int(a[3]=="visited") && activations==1 && inventory==37;
        event("portal_story","\"npcs\":"+std::to_string(w.npcCount())+",\"entered\":"+std::to_string(entered)+
              ",\"identity\":"+std::to_string(identity)+",\"activations\":"+std::to_string(activations)+
              ",\"arrows\":"+std::to_string(inventory)+",\"pass\":"+(pass ? "true" : "false"));
        if(!pass) {
          arenaAbort("expected a single temple activation, Saturas identity, portal visit and inventory");
          return true;
          }
        }
      event("world_check","\"world\":"+jsonStr(w.storyWorld())+",\"world_frame\":"+jsonStr(w.name())+
            ",\"local_cm\":"+ragdollVector(owner->toLocal(global))+",\"pass\":true");
      return true;
      }
    const bool streaming = a.size()==3 && a[2]=="streaming";
    if(streaming && !w.physic()->movingTerrain()) {
      arenaAbort("world-check requires a moving physics window");
      return true;
      }
    const bool trail = a.size()==3 && a[2]=="trail";
    const bool mine = a.size()==3 && a[2]=="mine";
    const bool terrain = trail || (a.size()==3 && (a[2]=="both" || a[2]=="local"));
    const bool checkRegions = terrain || mine || (a.size()==3 && a[2]=="regions");
    if((a.size()!=2 && !checkRegions && !streaming) || !std::equal(w.name().begin(),w.name().end(),a[1].begin(),a[1].end(),[](char x,char y) {
        return std::toupper(static_cast<unsigned char>(x))==std::toupper(static_cast<unsigned char>(y));
        })) {
      arenaAbort("world-check did not reach the requested world");
      return true;
      }
    if(checkRegions) {
      if(terrain && !checkRegionalTerrain(w,pl.position(),a[2]!="local")) {
        arenaAbort("world-check unexpected regional GPU residency or terrain ray hits");
        return true;
        }
      const auto* layout = w.gameSession().worldRegions();
      const auto* region = WorldRegions::find(w.name());
      if(layout==nullptr || region==nullptr) {
        arenaAbort("world-check regions requires the Khorinis and Valley bases");
        return true;
        }
      if(mine && !checkMineExit(w,*region,pl.position())) {
        arenaAbort("world-check did not reach the opposite mine exit on the neighbouring floor");
        return true;
        }
      // The exit can be beyond the last cell of the starting region.
      const auto* owner=mine ? WorldRegions::find(region->world=="NEWWORLD.ZEN" ? "OLDWORLD.ZEN" : "NEWWORLD.ZEN") : region;
      const auto global = region->toGlobal(pl.position());
      if(trail && !checkOreTrail(w,*region,pl.position())) {
        arenaAbort("world-check did not cross the joined ore trail on walkable terrain");
        return true;
        }
      const auto& entries = w.chunkTable().entries;
      const auto inOwner = mine ? owner->toLocal(global) : pl.position();
      const auto local = ChunkId::fromPosition(inOwner.x,inOwner.z);
      const auto* found = layout->sourceAt(*owner,global);
      if(!found || found->local!=local || (!mine && (found->index>=entries.size() || entries[found->index].id!=local)) ||
         (region->toLocal(global)-pl.position()).length()>0.02f) {
        arenaAbort("world-check regions could not resolve the player's terrain cell");
        return true;
        }
      event("world_region","\"world\":"+jsonStr(region->world)+",\"local_cm\":"+ragdollVector(pl.position())+
            ",\"global_cm\":"+ragdollVector(global)+",\"origin_cm\":"+ragdollVector(region->origin)+
            ",\"source_index\":"+std::to_string(found->index)+",\"pass\":true");
      }
    say("world check passed: "+a[1]);
    event("world_check","\"world\":"+jsonStr(w.name())+",\"pass\":true");
    }
  else if(c=="solver" && a.size()>1) {
    // solver off|on|view level|view speed: the world's own water sheets, or the shallow water solver in any world. The
    // views show its surface alone by the height over the map's level or by the speed
    // solver report <label>: its state against the water map, as a line of events.jsonl
    if(a[1]=="report") {
      const auto r = w.view()->waterSolver().report();
      const auto number = [](double v) { char s[48]; std::snprintf(s,sizeof(s),"%.6g",v); return std::string(s); };
      event("water_solver","\"label\":"+jsonStr(a.size()>2 ? a[2] : "")+
        ",\"active\":"+(w.view()->waterSolver().active() ? "true" : "false")+
        ",\"wet\":"+std::to_string(r.wet)+",\"not_finite\":"+std::to_string(r.notFinite)+
        ",\"volume_m3\":"+number(r.volume)+",\"lowest_m\":"+number(r.lowest)+",\"fastest_ms\":"+number(r.fastest)+
        ",\"edge_step_m\":"+number(r.edgeStep)+
        ",\"spilled\":"+std::to_string(r.spilled)+",\"dried\":"+std::to_string(r.dried)+
        ",\"lake_cells\":"+std::to_string(r.lakeCells)+
        ",\"lake_over_m\":["+number(r.lake[0])+","+number(r.lake[1])+","+number(r.lake[2])+"]"+
        ",\"lake_speed_p95\":"+number(r.lakeSpeed)+
        ",\"river_cells\":"+std::to_string(r.riverCells)+
        ",\"river_over_m\":["+number(r.river[0])+","+number(r.river[1])+","+number(r.river[2])+"]"+
        ",\"river_speed\":["+number(r.riverSpeed[0])+","+number(r.riverSpeed[1])+"]"+
        ",\"map_speed\":["+number(r.mapSpeed[0])+","+number(r.mapSpeed[1])+"]"+
        ",\"falls_m3\":["+[&] {
          std::string out;
          const auto& streams = w.view()->streams();
          for(size_t i=0;i<streams.edges().size();++i) {
            const auto b = streams.balance(i);
            out += (i==0 ? "" : ",")+("{\"taken\":"+number(b.taken))+",\"landed\":"+number(b.landed)+",\"lost\":"+number(b.lost)+
                   ",\"waiting\":"+number(b.waiting)+",\"flying\":"+number(b.flying)+"}";
            }
          return out;
          }()+"]");
      }
    else if(a[1]=="view" && a.size()>2)
      Renderer::benchWaterSolver = a[2]=="speed" ? 3 : 2;
    else
      Renderer::benchWaterSolver = a[1]=="on" ? 1 : 0;
    }
  else if(c=="perf") {
#if defined(JIVAT_ENABLE_FRAME_PROFILE) && JIVAT_ENABLE_FRAME_PROFILE && defined(JIVAT_ENABLE_APP_CADENCE)
    if(a.size()==3 && a[1]=="sample" && a[2].size()<64 && AppCadence::normalClock()) {
      if(!state.perfArmed) {
        if(!AppCadence::arm(false)) {arenaAbort("perf sample could not arm app cadence");return true;}
        state.perfArmed=true;
        }
      state.perfSegment=a[2];state.perfFrame=0;
      state.streamingTexturesBefore=Resources::textureStats();
      state.streamingFlowBefore=Resources::textureFlowDistributions();
      if(w.chunkResidency()) {
        const auto stats=streamingStats(w);
        state.streamingNearBefore=stats.transitionsNear;
        state.streamingFarBefore=stats.transitionsFar;
        state.streamingPublishedBefore=stats.published;
        state.streamingReleasedBefore=stats.released;
        state.streamingVobCreatedBefore=stats.vobCreated;
        state.streamingVobReleasedBefore=stats.vobReleased;
        state.streamingVobMissingBefore=stats.vobNearMissingSeconds;
        state.streamingNpcTransitionsBefore=w.npcSimTierStats().toFull+w.npcSimTierStats().toSimplified;
        }
      if(state.perfSegment.starts_with("streaming-flythrough/"))
        state.streamingPoolBefore=ClusterPagePool::inst().stats();
      FrameProfile::setActors(context.crew);
      event("perf_segment","\"segment\":"+jsonStr(state.perfSegment)+
        ",\"camera_cm\":"+ragdollVector(context.camPos)+",\"actors\":"+std::to_string(context.crew.size())+
        ",\"residency_manager\":"+(w.chunkResidency()!=nullptr ? "true" : "false"));
      }
    else if(a.size()==2 && a[1]=="stop") {
      if(!state.perfSegment.empty())
        TextureDump::write(state.perfSegment,w.view());
      if(state.perfSegment.starts_with("streaming-flythrough/")) {
        const auto textures=Resources::textureStats();
        const auto pool=ClusterPagePool::inst().stats();
        const auto& before=state.streamingPoolBefore;
        char textureSeconds[48], shortfallSeconds[48];
        std::snprintf(textureSeconds,sizeof(textureSeconds),"%.9g",textures.nearTailSeconds-state.streamingTexturesBefore.nearTailSeconds);
        std::snprintf(shortfallSeconds,sizeof(shortfallSeconds),"%.9g",
                      textures.shortfallSeconds-state.streamingTexturesBefore.shortfallSeconds);
        event("streaming_end","\"segment\":"+jsonStr(state.perfSegment)+
          ",\"gpu_mb\":"+std::to_string(double(tempestProbeGpuBytes())/1048576.0)+
          ",\"tex_promoted\":"+std::to_string(textures.promoted-state.streamingTexturesBefore.promoted)+
          ",\"tex_demoted\":"+std::to_string(textures.demoted-state.streamingTexturesBefore.demoted)+
          ",\"tex_near_tail_seconds\":"+textureSeconds+",\"tex_shortfall_seconds\":"+shortfallSeconds+
          TextureDump::flowFields(textures,state.streamingTexturesBefore,Resources::textureFlowDistributions(),
                                  state.streamingFlowBefore)+
          ",\"cluster_pool_uploads\":"+std::to_string(pool.totalUploads-before.totalUploads)+
          ",\"cluster_pool_reloads\":"+std::to_string(pool.totalReloads-before.totalReloads)+
          ",\"cluster_pool_evictions\":"+std::to_string(pool.totalEvictions-before.totalEvictions));
        // Which path ChunkMeshSource::read took since world load: the cell's .wcb or its GLB.
        if(const auto& source=w.chunkTable().source) {
          const auto reads=source->reads();
          Tempest::Log::i("[world-chunks] segment=",state.perfSegment," cooked_reads=",reads.cooked," glb_reads=",
                          reads.glb," cooked_ms=",reads.cookedMs," glb_ms=",reads.glbMs);
          }
        }
      state.perfSegment.clear();
      }
    else arenaAbort("perf expects sample <segment under 64 bytes> or stop, after cadence normal");
#else
    arenaAbort("perf requires JIVAT_ENABLE_FRAME_PROFILE=ON and JIVAT_ENABLE_APP_CADENCE=ON");
#endif
    }
  else if(c=="streaming") {
    if(a.size()<2 || a.size()>3 || a[1]!="wait" || (a.size()==3 && !isNumber(a[2]))) {
      arenaAbort("streaming expects wait [timeout_ms]");
      return true;
      }
    const float timeout=num(a,2,60000);
    if(!std::isfinite(timeout) || timeout<=0 || timeout>300000) {
      arenaAbort("streaming wait timeout must be in (0, 300000] ms");
      return true;
      }
    state.waitStreaming=true;
    state.streamingDeadline=std::chrono::steady_clock::now()+
      std::chrono::milliseconds(uint64_t(timeout));
    // Camera and desired residency are updated after this bench tick.
    context.waitUntil=context.time+1;
    }
  else if(c=="deterministic") {
    if(a.size()!=2 || (a[1]!="on" && a[1]!="off")) {
      arenaAbort("deterministic expects on or off");
      return true;
      }
    state.deterministic=a[1]=="on";
    benchTexturesSettle=state.deterministic;
    benchTexturesFrozen=false;
    say("deterministic "+a[1]);
    }
  else return false;
  return true;
  }

}
