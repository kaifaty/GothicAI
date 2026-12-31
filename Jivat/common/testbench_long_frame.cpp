#include "testbench_internal.h"

#include <algorithm>
#include <cmath>

#include "game/archery.h"
#include "game/damagecalculator.h"
#include "game/gamerules.h"
#include "world/bullet.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/world.h"

using namespace Tempest;

namespace testbench_detail {

namespace {

constexpr uint64_t Even  = 10;   // ms, the frames before the blow and after the ones under test
constexpr size_t   Warm  = 40;   // frames: the target runs evenly by then
constexpr size_t   Tail  = 60;   // frames
constexpr uint64_t First = 1;    // ms: the game starts a blow before the poses of a frame, the bench after them
constexpr uint64_t Span  = 400;  // ms, the frames under test together: a flight of 100 ms, a swing of 400 ms
constexpr float    Chest = 100.f;
constexpr float    Limb  = 60.f; // cm from the axis of a person, along the ground

float turned(const Vec3& a,const Vec3& b) { // degrees
  const float len=a.length()*b.length();
  return len>0 ? std::acos(std::clamp(Vec3::dotProduct(a,b)/len,-1.f,1.f))*180.f/float(M_PI) : 0.f;
  }

const Npc::ArrowPhysicsProbe& blow(const LongFrame& state) {
  return state.sword ? state.target->meleeReactionProbe() : state.target->arrowPhysicsProbe();
  }

void run(LongFrame& state,ItemWake& wake,std::deque<uint64_t>& frames,World& world,bool sword,bool across,
         const std::vector<uint64_t>& order) {
  if(wake.itemWakeCase!="sword" || wake.itemWakeActors.empty() || wake.itemWakeCalibrationEnd!=0) {
    arenaAbort("long-frame expects item-wake setup sword first");return;
    }
  if(state.running) {arenaAbort("long-frame: the last blow is still going");return;}
  // Only the open ground and the swordsman of ItemWake are used here.
  for(auto& i:wake.itemWakeItems)world.removeItem(*i.item);
  wake.itemWakeItems.clear();wake.itemWakePreparing=false;wake.itemWakeRunning=false;
  wake.itemWakeTable.reset();wake.itemWakeTableVisual.reset();

  // Both fight and run on the same ground: the arrow comes along x, the swordsman looks along z.
  const Vec3 root=wake.itemWakeSwordRoot;
  const Vec3 way =sword ? Vec3(0,0,-1) : across ? Vec3(0,0,1) : Vec3(-1,0,0);
  const auto at  =root+Vec3(0,0,150.f)-way*(sword ? 60.f : 160.f);
  const auto floor=world.physic()->landRay(at+Vec3(0,200,0),500.f);
  if(!floor.hasCol) {arenaAbort("long-frame: no floor for the target");return;}
  if(state.target==nullptr) {
    const auto symbol=world.rules().findSymbolIndex("BAU_904_BAUER");
    state.target=symbol==size_t(-1) ? nullptr : world.addNpc(symbol,floor.v);
    if(state.target==nullptr) {arenaAbort("long-frame: no target");return;}
    }
  auto& npc=*state.target;
  npc.clearAiQueue();npc.clearState(true);npc.clearGoTo();npc.stopWalking();npc.setExternalControl(true);
  npc.mutableHandle().attribute[ATR_HITPOINTSMAX]=100000;npc.mutableHandle().attribute[ATR_HITPOINTS]=100000;
  npc.setAnim(Npc::Anim::Idle);
  npc.setPosition(floor.v);npc.setDirection(way);npc.setWalkMode(sword ? WalkBit::WM_Walk : WalkBit::WM_Run);npc.updateTransform();

  auto& by=*wake.itemWakeActors.front();
  by.setAnim(Npc::Anim::Idle);
  by.setPosition(sword ? root : root-Vec3(0,0,400));by.setDirection({0,0,1});by.setTarget(sword ? &npc : nullptr);by.updateTransform();

  state.sword=sword;state.across=across;state.fired=false;state.arrow=nullptr;state.way=way;
  state.now=LongFrame::Blow();
  state.longest=0;
  state.even=std::all_of(order.begin(),order.end(),[](uint64_t ms) {return ms==Even;});
  frames.assign(Warm,Even);
  frames.push_back(First);
  uint64_t sum=0;
  for(size_t i=0;sum<Span;++i) {
    const auto next=order[i%order.size()];
    frames.push_back(next);sum+=next;
    state.longest=std::max(state.longest,next);
    state.now.frames+=(state.now.frames.empty() ? "" : ",")+std::to_string(next);
    }
  state.after=frames.size()-Warm;
  frames.insert(frames.end(),Tail,Even);
  state.running=true;state.last=npc.position();state.tick=world.tickCount();
  itemWakeContext().cam=C_Hold;
  const Vec3 mid=root+Vec3(0,Chest,120);
  lookFrom(mid+(sword ? Vec3(-330,60,0) : Vec3(0,120,-420)),mid);
  }

void fire(LongFrame& state,ItemWake& wake,World& world,Npc& player,float speed) {
  auto& npc=*state.target;
  if(speed<.05f) {arenaAbort("long-frame: the target does not move");return;}
  // The same place whatever the run-up gave.
  const Vec3 root=wake.itemWakeSwordRoot;
  Vec3 at=root+Vec3(0,0,150);
  at.y=npc.position().y;
  npc.setPosition(at);npc.updateTransform();
  state.fired=true;state.start=world.tickCount();state.speed=speed;state.last=at;
  state.step=world.physic()->simulationStep();state.steps=0;
  state.hp=npc.attribute(ATR_HITPOINTS);state.hits=blow(state).hits;
  if(state.sword) {
    if(!wake.itemWakeActors.front()->setAnim(Npc::Anim::AttackL))
      arenaAbort("long-frame: the swing was refused");
    return;
    }
  const auto symbol=world.rules().findSymbolIndex("ITRW_ARROW");
  if(symbol==size_t(-1)) {arenaAbort("long-frame: no arrow");return;}
  // 300 cm are 100 ms of flight; at one who crosses the way the arrow is sent ahead by as much.
  const float shot=DynamicWorld::bulletSpeed;
  const Vec3  to  =at+Vec3(0,Chest,0)+(state.across ? state.way*(speed*300.f/shot) : Vec3());
  state.from=Vec3(at.x-300.f,at.y+Chest,to.z);
  Item arrow(world,symbol,Item::T_Inventory);
  auto& bullet=world.shootArrow(arrow,state.from,Vec3::normalize(Archery::launch(state.from,to,shot)-state.from),shot);
  DamageCalculator::Damage damage;
  damage[PROT_POINT]=50;
  bullet.setOrigin(&player);bullet.setPrecise(1.f);bullet.setDamage(damage);
  state.arrow=&bullet;state.arrowAt=state.from;
  }

void finish(LongFrame& state) {
  state.running=false;
  auto& now=state.now;
  const auto kind=std::string(state.sword ? "sword" : "arrow")+(state.across ? " across" : "");
  auto& even=state.reference[kind];
  if(even.frames.empty())
    even=now;
  const float place =(now.point-even.point).length();
  const float late  =float(now.ms)-float(even.ms);
  const float push  =even.impulse.length()>0 ? now.impulse.length()/even.impulse.length()-1.f : 0.f;
  const float turn  =turned(now.impulse,even.impulse);
  // An arrow: the target makes its way of a frame first, the arrow then flies the whole frame, so the contact moves by
  // no more than that way. A blade goes straight from pose to pose and may meet another limb: it has to be on the body.
  const float allowed=state.sword ? Limb : state.speed*float(state.longest)+5.f;
  bool pass=now.hits<=1 && now.damages<=1;
  if(!state.across)
    pass=pass && now.hits==1 && now.damages==1 && (state.sword ? now.body : place)<=allowed;
  // The physics takes the poses of the last frame: a contact shows up to two frames late.
  if(!state.across && !state.even)
    pass=pass && std::abs(late)<=float(2*state.longest);
  state.failed|=!pass;
  event("long_frame_blow","\"weapon\":"+jsonStr(kind)+",\"frames_ms\":["+now.frames+"],\"target_speed_cm_ms\":"+ragdollNumber(state.speed)+
    ",\"hits\":"+std::to_string(now.hits)+",\"damages\":"+std::to_string(now.damages)+",\"hp_lost\":"+std::to_string(now.hp)+
    ",\"seen_ms\":"+std::to_string(now.ms)+",\"seen_later_ms\":"+ragdollNumber(late)+",\"point_cm\":"+ragdollVector(now.point)+
    ",\"flown_cm\":"+ragdollNumber(state.sword || now.hits==0 ? 0.f : (now.point-state.from).length())+
    ",\"apart_cm\":"+ragdollNumber(place)+",\"from_body_cm\":"+ragdollNumber(now.body)+",\"allowed_cm\":"+ragdollNumber(allowed)+",\"bone\":"+std::to_string(int64_t(now.bone))+
    ",\"impulse_ns\":"+ragdollVector(now.impulse)+",\"impulse_off\":"+ragdollNumber(push)+",\"impulse_turned_deg\":"+ragdollNumber(turn)+
    ",\"physics_steps\":"+std::to_string(state.steps)+",\"pass\":"+(pass?"true":"false"));
  if(state.even)
    even=now; // the first blow is struck at one who has only just been made
  }

} // namespace

void longFrameArrow(LongFrame& state,const void* arrow,const Vec3& at) {
  if(state.running && state.fired && arrow==state.arrow)
    state.arrowAt=at;
  }

// Every frame of the game: `left` are the ordered ones still to come.
void longFrameFields(LongFrame& state,ItemWake& wake,size_t left,World& world,Npc& player) {
  const auto wall=std::chrono::steady_clock::now();
  const float frameMs=std::chrono::duration<float,std::milli>(wall-state.wall).count();
  state.wall=wall;
  if(!state.running)
    return;
  auto&      npc=*state.target;
  const auto dt =world.tickCount()-state.tick;
  const auto at =npc.position();
  state.tick=world.tickCount();
  if(!state.fired) {
    npc.setAnim(Npc::Anim::Move);
    const float speed=dt>0 ? (at-state.last).length()/float(dt) : 0.f;
    state.last=at;
    if(left<=state.after+Tail)
      fire(state,wake,world,player,speed);
    return;
    }
  auto&       now =state.now;
  const auto& got =blow(state);
  const auto  hits=got.hits-state.hits;
  if(hits>now.hits && now.hits==0) {
    now.point=got.point;now.impulse=got.impulseNs;now.bone=got.bone;now.ms=world.tickCount()-state.start;
    now.body=Vec3(got.point.x-at.x,0,got.point.z-at.z).length();
    }
  now.hits=hits;
  if(const auto hp=npc.attribute(ATR_HITPOINTS);hp<state.hp) {
    ++now.damages;now.hp+=state.hp-hp;state.hp=hp;
    }
  if(now.hits==0)
    npc.setAnim(Npc::Anim::Move);
  if(left+1>Tail) {
    // Two steps of 1/60 s a frame are made, the rest of a longer one is dropped.
    const auto steps=world.physic()->simulationStep()-state.step;
    state.step+=steps;state.steps+=steps;
    event("long_frame","\"ms\":"+std::to_string(state.tick-state.start)+",\"frame_ms\":"+std::to_string(dt)+
      ",\"steps\":"+std::to_string(steps)+",\"steps_due\":"+ragdollNumber(float(dt)*.06f)+",\"target_cm\":"+ragdollVector(at)+
      (state.sword ? "" : ",\"arrow_cm\":"+ragdollVector(state.arrowAt))+",\"hits\":"+std::to_string(now.hits)+
      ",\"step_cost_ms\":"+ragdollNumber(world.physic()->physicsStats().stepMilliseconds)+",\"frame_cost_ms\":"+ragdollNumber(frameMs));
    }
  if(left==0)
    finish(state);
  }

// One blow in frames of any length (#2404), after item-wake setup sword:
// long-frame arrow|across|sword <ms> [<ms>...] | verdict; long-frame frames <ms> [<ms>...] for the blow of another scene
bool longFrameCommand(LongFrame& state,std::deque<uint64_t>& frames,const std::vector<std::string>& a,World& w) {
  if(a.size()<2 || a[0]!="long-frame")
    return false;
  if(a[1]=="verdict" && a.size()==2) {
    if(state.failed || state.reference.empty())arenaAbort("long-frame: a blow depends on the frames");
    if(state.target!=nullptr) {w.removeNpc(*state.target);state.target=nullptr;}
    return true;
    }
  std::vector<uint64_t> order;
  for(size_t i=2;i<a.size();++i)
    order.push_back(uint64_t(std::max(0,std::atoi(a[i].c_str()))));
  if((a[1]!="arrow" && a[1]!="across" && a[1]!="sword" && a[1]!="frames") || order.empty() || std::find(order.begin(),order.end(),0u)!=order.end())
    arenaAbort("long-frame expects arrow|across|sword|frames <ms> [<ms>...] or verdict");
  else if(a[1]=="frames") {
    uint64_t sum=0;
    frames.assign(1,First);
    for(size_t i=0;sum<Span;++i) {
      frames.push_back(order[i%order.size()]);sum+=frames.back();
      }
    }
  else
    run(state,itemWakeContext().itemWake,frames,w,a[1]=="sword",a[1]=="across",order);
  return true;
  }

} // namespace testbench_detail
