#include "testbench_internal.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>

#include "graphics/mesh/protomesh.h"
#include "physics/ragdoll.h"
#include "resources.h"
#include "world/objects/npc.h"
#include "world/world.h"

using namespace Tempest;

namespace testbench_detail {

// A stock crate stretched to a box: `at` is the middle of its bottom, `along` its x axis.
bool addBenchBox(std::vector<BenchBox>& boxes,World& world,const Vec3& at,const Vec3& along,const Vec3& size) {
  const char* CrateMesh="NW_HARBOUR_CRATE_01.3DS";
  const auto* mesh=Resources::loadMesh(CrateMesh);
  if(mesh==nullptr) {arenaAbort("no crate to build a wall of");return false;}
  const auto lo=mesh->bbox()[0], extent=mesh->bbox()[1]-lo, mid=(lo+mesh->bbox()[1])*.5f;
  auto pose=Matrix4x4::mkIdentity();
  pose.translate(at.x,at.y,at.z);
  pose.rotateOY(std::atan2(-along.z,along.x)*180.f/float(M_PI));
  pose.scale(size.x/extent.x,size.y/extent.y,size.z/extent.z);
  pose.translate(-mid.x,-lo.y,-mid.z);
  BenchBox box;
  box.at=at;box.along=along;box.size=size;
  box.mesh=std::make_unique<PhysicMesh>(*mesh,*world.physic(),false,pose);
  WorldEntities::SceneEntry data;
  data.visible=true;data.solid=true;data.fixed=true;
  data.visual=std::make_shared<asset::VisualMesh>();data.visual->type=asset::VisualType::MESH;data.visual->name=CrateMesh;
  box.visual=std::make_unique<ObjVisual>();box.visual->setVisual(data,world,false,false);
  box.visual->setObjMatrix(pose);
  boxes.push_back(std::move(box));
  return true;
  }

// How deep a point is in the boxes, cm.
float benchBoxDepth(const std::vector<BenchBox>& boxes,const Vec3& p) {
  float ret=0;
  for(const auto& b:boxes) {
    const Vec3  d=p-b.at, side(-b.along.z,0,b.along.x);
    const float x=b.size.x*.5f-std::abs(Vec3::dotProduct(d,b.along));
    const float z=b.size.z*.5f-std::abs(Vec3::dotProduct(d,side));
    const float y=std::min(d.y,b.size.y-d.y);
    ret=std::max(ret,std::min({x,y,z}));
    }
  return ret;
  }

namespace {

constexpr float StepHeight = 40.f;  // cm
constexpr float LidHeight  = 100.f; // cm over the floor: nobody stands under it
constexpr float Canopy     = 130.f; // cm
constexpr float Walked     = 100.f; // cm in WalkTime
constexpr uint64_t WalkTime = 1000; // ms

struct Depth { float cm=0; const char* part=""; };
Depth bodyDepth(const GetupRoom& room,const Npc& npc) {
  Depth ret;
  const auto add=[&](const Vec3& at,const char* part) { if(const float d=benchBoxDepth(room.boxes,at);d>ret.cm) ret={d,part}; };
  for(const auto* bone:{"BIP01 HEAD","BIP01 SPINE2","BIP01 PELVIS","BIP01 L FOOT","BIP01 R FOOT"})
    add(npc.mapBone(bone),bone);
  if(!npc.hasRagdoll())
    for(const float y:{60.f,110.f,160.f})
      add(npc.position()+Vec3(0,y,0),"axis");
  return ret;
  }

Vec3 pelvisOf(const Npc& npc) {
  const auto m=npc.ragdollBody()->pelvisTransform();
  return Vec3(m.at(3,0),m.at(3,1),m.at(3,2));
  }

float floorUnder(World& world,const Vec3& at) {
  const auto hit=world.physic()->landRay(at+Vec3(0,30,0),400.f);
  return hit.hasCol ? hit.v.y : at.y;
  }

// Before the fall: the person stands on the spot, beside a wall or on a step.
void stand(GetupRoom& room,World& world,Npc& npc,const std::string& place,bool back) {
  room=GetupRoom();
  room.npc=&npc;room.place=place;room.back=back;
  const float yaw=npc.rotationRad();
  const Vec3  ahead(std::cos(yaw),0,std::sin(yaw)), side(-ahead.z,0,ahead.x);
  const Vec3  way=back ? ahead*-1.f : ahead; // where the person falls
  Vec3        at=npc.position();
  if(place=="wall" && !addBenchBox(room.boxes,world,at+side*75.f-Vec3(0,20,0),ahead,{600,270,60}))
    return;
  if(place=="step") {
    // They fall over the edge: 30 cm of the step are left in front of them.
    if(!addBenchBox(room.boxes,world,at-way*120.f-Vec3(0,20,0),ahead,{300,StepHeight+20.f,300}))
      return;
    at.y=floorUnder(world,at+Vec3(0,StepHeight,0));
    npc.setPosition(at);npc.updateTransform();
    }
  room.way=way;
  }

// After the fall: a canopy over the one who lies, or a low box around.
void close(GetupRoom& room,World& world) {
  if(room.npc==nullptr || room.npc->ragdollBody()==nullptr) {arenaAbort("getup-room close expects one who lies");return;}
  const auto pelvis=pelvisOf(*room.npc);
  Vec3 axis;
  if(!room.npc->ragdollBody()->lyingAxisXZ(axis))
    axis=room.way;
  axis=Vec3::normalize(Vec3(axis.x,0,axis.z));
  const Vec3 side(-axis.z,0,axis.x), at(pelvis.x,floorUnder(world,pelvis),pelvis.z);
  if(room.place=="canopy") {
    addBenchBox(room.boxes,world,at+Vec3(0,Canopy,0),axis,{280,10,180});
    return;
    }
  constexpr float Long=300.f, Wide=150.f, Thick=10.f;
  for(const float s:{-1.f,1.f})
    addBenchBox(room.boxes,world,at+axis*(s*(Long+Thick)*.5f)-Vec3(0,20,0),side,{Wide+2*Thick,LidHeight+20.f,Thick});
  addBenchBox(room.boxes,world,at+Vec3(0,LidHeight,0),axis,{Long+2*Thick,Thick,Wide+2*Thick});
  addBenchBox(room.boxes,world,at-side*((Wide+Thick)*.5f)-Vec3(0,20,0),axis,{Long,LidHeight+20.f,Thick});
  // the last one is the door, they leave through it
  room.way=side;
  addBenchBox(room.boxes,world,at+side*((Wide+Thick)*.5f)-Vec3(0,20,0),axis,{Long,LidHeight+20.f,Thick});
  }

void check(GetupRoom& room,World& world,const std::string& name,bool shut) {
  if(room.npc==nullptr) {arenaAbort("getup-room check expects stand first");return;}
  const auto& npc=*room.npc;
  const auto  at =npc.position();
  const bool  lies=npc.hasRagdoll();
  if(room.released==0) {
    room.up=room.pelvis;room.up.y=room.floor;
    }
  bool pass=!npc.isDead() && room.hpLost==0 && room.faints==0;
  if(shut)
    pass=pass && lies;
  else
    // Up on the floor they lay on, clear of the boxes, and able to walk off.
    pass=pass && !lies && !npc.isDown() && room.released!=0 && std::abs(room.up.y-room.floor)<=StepHeight+10.f &&
         room.inside<=2.f && room.walked>=Walked;
  room.failed|=!pass;
  event("getup_room","\"case\":"+jsonStr(name)+",\"place\":"+jsonStr(room.place)+",\"fell_back\":"+(room.back?"true":"false")+
    ",\"lay_on_back\":"+(room.onBack?"true":"false")+",\"lies\":"+(lies?"true":"false")+
    ",\"waited_ms\":"+std::to_string(room.released!=0 ? room.released-room.asked : world.tickCount()-room.asked)+
    ",\"pelvis_cm\":"+ragdollVector(room.pelvis)+",\"up_cm\":"+ragdollVector(room.up)+
    ",\"aside_cm\":"+ragdollNumber(Vec2(room.up.x-room.pelvis.x,room.up.z-room.pelvis.z).length())+
    ",\"over_floor_cm\":"+ragdollNumber(room.up.y-room.floor)+",\"way\":"+jsonStr(room.returned ? "quest return" : "getup place")+
    ",\"inside_cm\":"+ragdollNumber(room.inside)+",\"inside_blend_cm\":"+ragdollNumber(room.insideBlend)+
    ",\"inside_lying_cm\":"+ragdollNumber(room.insideLying)+",\"inside_part\":"+jsonStr(room.insidePart)+
    ",\"inside_at_ms\":"+std::to_string(room.insideAt)+
    ",\"jump_cm\":"+ragdollNumber(room.jump)+",\"jump_at_ms\":"+std::to_string(room.jumpAt)+
    ",\"feet_gap_cm\":["+ragdollNumber(room.feetLow)+","+ragdollNumber(room.feetHigh)+"]"+
    ",\"body_height_cm\":"+ragdollNumber(npc.bBoxCol()!=nullptr ? npc.bBoxCol()[1].y-npc.bBoxCol()[0].y : 0.f)+
    ",\"head_cm\":"+ragdollNumber(room.head)+",\"walked_cm\":"+ragdollNumber(room.walked)+
    ",\"now_cm\":"+ragdollVector(at)+",\"collides\":"+(npc.hasCollision()?"true":"false")+
    ",\"hp_lost\":"+std::to_string(room.hpLost)+",\"faints\":"+std::to_string(room.faints)+",\"pass\":"+(pass?"true":"false"));
  }

} // namespace

// Every frame of the game after `rise`.
void getupRoomFields(GetupRoom& room,World& world) {
  if(room.npc==nullptr || room.asked==0)
    return;
  auto&      npc=*room.npc;
  const auto now=world.tickCount();
  if(const auto hp=npc.attribute(ATR_HITPOINTS);hp!=room.hp) {
    room.hpLost+=std::max(0,room.hp-hp);room.hp=hp;
    }
  if(const bool down=npc.isUnconscious();down!=room.down) {
    room.faints+=down ? 1 : 0;room.down=down;
    }
  // The way the body is shown to take from lying to standing, frame by frame.
  const auto hips=npc.mapBone("BIP01 PELVIS"), before=room.hips;
  if(room.released!=0 && room.walkAt==0)
    if(const float step=(hips-before).length();step>room.jump) {
      room.jump=step;room.jumpAt=now-room.released;
      }
  room.hips=hips;
  if(npc.hasRagdoll()) {
    room.pelvis=pelvisOf(npc);room.onBack=npc.ragdollBody()->onBack();
    room.floor=floorUnder(world,room.pelvis);
    room.insideLying=bodyDepth(room,npc).cm;
    return;
    }
  if(room.released==0) {
    room.released=now;room.up=npc.position();room.jump=(hips-before).length();
    room.returned=npc.ragdollQuestReturnCount()!=room.returns;
    }
  const auto in=bodyDepth(room,npc);
  auto&      worst=npc.isRagdollBlending() ? room.insideBlend : room.inside;
  if(in.cm>std::max(room.insideBlend,room.inside)) {
    room.insidePart=in.part;room.insideAt=now-room.released;
    }
  worst=std::max(worst,in.cm);
  if(!npc.isRagdollBlending())
    room.head=std::max(room.head,npc.mapBone("BIP01 HEAD").y-npc.position().y);
  if(room.walkAt!=0 && now<room.walkAt+WalkTime) {
    npc.setAnim(Npc::Anim::Move);
    room.walked=std::max(room.walked,(npc.position()-room.from).length());
    // the lower foot, over the floor under it
    const auto left=npc.mapBone("BIP01 L FOOT"), right=npc.mapBone("BIP01 R FOOT");
    const float gap=std::min(left.y-floorUnder(world,left),right.y-floorUnder(world,right));
    room.feetLow=std::min(room.feetLow,gap);room.feetHigh=std::max(room.feetHigh,gap);
    }
  else if(room.walkAt!=0 && now<room.walkAt+2*WalkTime)
    npc.setAnim(Npc::Anim::Idle);
  }

// Getting up in a tight place (#2401), with `down`, `waitragdoll` and `standup` of the scene:
// getup-room stand <open|wall|step|canopy|shut> <front|back> <npc> | topple | close | open | rise | walk |
//            lies <case> | check <case> | verdict
bool getupRoomCommand(GetupRoom& room,const std::vector<std::string>& a,World& w,Npc& pl) {
  if(a.size()<2 || a[0]!="getup-room")
    return false;
  const auto& c=a[1];
  if(c=="stand" && a.size()==5 && (a[3]=="front" || a[3]=="back") &&
     (a[2]=="open" || a[2]=="wall" || a[2]=="step" || a[2]=="canopy" || a[2]=="shut")) {
    Npc* npc=findNpc(w,pl,a[4]);
    if(npc==nullptr) {arenaAbort("getup-room: no such npc");return true;}
    const bool failed=room.failed;
    stand(room,w,*npc,a[2],a[3]=="back");
    room.failed=failed;
    }
  else if(c=="verdict" && a.size()==2) {
    if(room.failed)arenaAbort("getup-room: somebody did not get up as they should");
    room=GetupRoom();
    }
  else if(room.npc==nullptr)
    arenaAbort("getup-room expects stand first");
  else if(c=="topple" && a.size()==2 && room.npc->ragdollBody()!=nullptr)
    // as a heavy blow does; the body belongs to an Npc that is not const
    const_cast<Ragdoll*>(room.npc->ragdollBody())->knockOff(room.way,60.f);
  else if(c=="close" && a.size()==2)
    close(room,w);
  else if(c=="open" && a.size()==2 && !room.boxes.empty())
    room.boxes.pop_back();
  else if(c=="rise" && a.size()==2) {
    room.asked=w.tickCount();room.hp=room.npc->attribute(ATR_HITPOINTS);room.down=room.npc->isUnconscious();
    room.returns=room.npc->ragdollQuestReturnCount();
    }
  else if(c=="walk" && a.size()==2) {
    auto& npc=*room.npc;
    npc.clearAiQueue();npc.clearState(true);npc.clearGoTo();npc.setExternalControl(true);
    // Away from the nearest box, through the door, else straight on.
    float closest=0;
    if(room.place=="shut")
      npc.setDirection(room.way); else
    for(const auto& b:room.boxes) {
      const Vec3 d(npc.position().x-b.at.x,0,npc.position().z-b.at.z), side(-b.along.z,0,b.along.x);
      const float x=Vec3::dotProduct(d,b.along), z=Vec3::dotProduct(d,side);
      const float dx=std::abs(x)-b.size.x*.5f, dz=std::abs(z)-b.size.z*.5f, gap=std::max(dx,dz);
      if(closest==0 || gap<closest) {
        closest=gap;npc.setDirection(dx>dz ? b.along*(x<0 ? -1.f : 1.f) : side*(z<0 ? -1.f : 1.f));
        }
      }
    npc.setWalkMode(WalkBit::WM_Run);npc.updateTransform();
    room.walkAt=w.tickCount();room.from=npc.position();
    }
  else if((c=="lies" || c=="check") && a.size()==3) {
    check(room,w,a[2],c=="lies");
    if(c=="check") { // the next case may take this one away
      const bool failed=room.failed;
      room=GetupRoom();
      room.failed=failed;
      }
    }
  else
    arenaAbort("getup-room expects stand, topple, close, open, rise, walk, lies, check or verdict");
  return true;
  }

} // namespace testbench_detail
