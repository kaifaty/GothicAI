// A climb of the player in a live world without Gothic files (#2400): on a support at rest it goes as planned, and what
// changes after the hands have the ledge (the table is pushed or gone, somebody stands on the landing, a lid closes it)
// neither lets the player through nor leaves them in the air.

#include "commandline.h"
#include "game/gamerules.h"
#include "game/gamesession.h"
#include "game/movealgo.h"
#include "gothic.h"
#include "graphics/mesh/submesh/packedmesh.h"
#include "physics/dynamicworld.h"
#include "physics/physicmeshshape.h"
#include "resources.h"
#include "world/objects/npc.h"
#include "world/world.h"
#include "worldchunks.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

using Tempest::Vec3;
namespace fs = std::filesystem;

// White-box access through `friend struct TraversalInterruptContractAccess;`: a player of an empty game has no clips, and
// a climb does not begin without one.
struct TraversalInterruptContractAccess final {
  static TraversalSignal::Plan plan(MoveAlgo& mv, bool running) {
    float speed = 0;
    return mv.planTraversal(running,speed);
    }
  static void begin(MoveAlgo& mv, const TraversalSignal::Plan& plan) {
    auto& tr = mv.ensureTraversal();
    mv.clearSpeed();
    tr.plan   = plan;
    tr.active = true;
    mv.flags  = MoveAlgo::ClimbUp;
    }
  };

namespace {

using Access = TraversalInterruptContractAccess;

int failures = 0;

void check(bool ok, const std::string& where, const char* what) {
  if(ok)
    return;
  std::fprintf(stderr,"FAIL: %s: %s\n",where.c_str(),what);
  ++failures;
  }

asset::WorldMesh floorMesh() {
  constexpr float R = 3200;
  asset::WorldMesh mesh;
  mesh.materials.resize(1);
  mesh.materials[0].name    = "FLOOR";
  mesh.materials[0].group   = asset::MaterialGroup::EARTH;
  mesh.materials[0].texture = "DEFAULT.TGA";
  mesh.vertices = {{-R,0,-R},{R,0,-R},{-R,0,R},{R,0,R}};
  mesh.bbox     = {{-R,0,-R},{R,0,R}};
  mesh.features.resize(4);
  for(auto& f:mesh.features) {
    f.light  = 0xFFFFFFFFu;
    f.normal = {0,1,0};
    }
  mesh.polygons.vertex_indices   = {0,3,2,0,1,3};
  mesh.polygons.feature_indices  = {0,3,2,0,1,3};
  mesh.polygons.material_indices = {0,0};
  mesh.polygons.lightmap_indices = {-1,-1};
  asset::PolygonFlagSet flags{};
  flags.is_outdoor   = 1;
  flags.sector_index = -1;
  mesh.polygons.flags = {flags,flags};
  return mesh;
  }

struct Box {
  Vec3 size, center;
  };

struct Block {
  std::unique_ptr<PhysicMeshShape> shape;
  DynamicWorld::Item               item;

  Block(DynamicWorld& world, const Box& box) {
    asset::StaticMesh mesh;
    const Vec3 h = box.size*0.5f;
    mesh.positions = {{-h.x,-h.y,-h.z},{h.x,-h.y,-h.z},{h.x,h.y,-h.z},{-h.x,h.y,-h.z},
                      {-h.x,-h.y, h.z},{h.x,-h.y, h.z},{h.x,h.y, h.z},{-h.x,h.y, h.z}};
    mesh.bbox = {{-h.x,-h.y,-h.z},{h.x,h.y,h.z}};
    mesh.sub_meshes.resize(1);
    auto& part = mesh.sub_meshes[0];
    part.mat.group = asset::MaterialGroup::WOOD;
    for(size_t i=0; i<mesh.positions.size(); ++i)
      part.wedges.push_back({{0,1,0},{0,0},uint16_t(i)});
    part.triangles = {{{0,1,2}},{{0,2,3}},{{4,6,5}},{{4,7,6}},{{0,7,4}},{{0,3,7}},
                      {{1,6,2}},{{1,5,6}},{{0,5,1}},{{0,4,5}},{{3,6,7}},{{3,2,6}}};
    shape.reset(PhysicMeshShape::load(PackedMesh(mesh,PackedMesh::PK_Visual)));
    item = world.addStaticObj(shape.get(),at(box.center));
    }

  static Tempest::Matrix4x4 at(const Vec3& p) {
    auto m = Tempest::Matrix4x4::mkIdentity();
    m.translate(p.x,p.y,p.z);
    return m;
    }
  };

struct Scene {
  Npc&          hero;
  DynamicWorld& phys;

  // The player before the boxes, facing +x turned by angle degrees.
  void put(MoveAlgo& mv, float x, float angle) {
    mv.takeRagdollControl();
    hero.setPosition(Vec3{x,0,0});
    hero.setDirection(angle);
    }
  };

void ordinary(Scene& s) {
  int      climbs = 0;
  uint32_t kinds  = 0;
  float    most   = 0;
  for(const bool running:{false,true})
    for(const float height:{70.f,80.f,102.f,120.f,150.f,190.f,230.f,300.f})
      for(const float depth:{30.f,60.f,200.f})
        for(const float x:{-37.f,-45.f,-60.f,-90.f,-125.f})
          for(const float angle:{0.f,30.f}) {
            Block  table(s.phys,{{depth,height,400},{depth*0.5f,height*0.5f,0}});
            MoveAlgo mv(s.hero);
            s.put(mv,x,angle);
            const auto plan = Access::plan(mv,running);
            if(!plan.active())
              continue;
            Access::begin(mv,plan);
            float lag = 0, inside = 0;
            int   n = 0;
            while(mv.isTraversalActive() && ++n<200) {
              mv.tick(16,MoveAlgo::NoFlag);
              if(!mv.isTraversalActive())
                break;
              const auto want = TraversalSignal::warpPosition(plan,mv.traversalPhase());
              lag    = std::max(lag,(want-s.hero.position()).length());
              inside += s.hero.hasCollision() ? 1.f : 0.f;
              }
            const auto end = s.hero.position();
            char where[96];
            std::snprintf(where,sizeof(where),"%s at height %.0f depth %.0f from %.0f angle %.0f running %d",
                          TraversalSignal::kindName(plan.kind),double(height),double(depth),double(x),double(angle),int(running));
            check((end-plan.endPos).length()<0.1f && mv.state()==MoveAlgo::Run,where,"an ordinary climb ends where it was planned");
            check(lag<10,where,"an ordinary climb follows its trajectory");
            check(inside<1,where,"an ordinary climb does not enter the obstacle");
            check(std::abs(float(n)*16.f-plan.durationSec*1000.f)<=16.f,where,"an ordinary climb lasts as planned");
            ++climbs;
            kinds |= 1u<<uint32_t(plan.kind);
            most   = std::max(most,lag);
            }
  std::printf("%d ordinary climbs, at most %.1f cm behind the trajectory\n",climbs,double(most));
  check(climbs>150 && kinds==0x1eu,"ordinary climbs","every kind is there");
  }

// What happens to the support or to the landing when the climb is at the phase `when`.
// The top behind the ledge is higher than the ledge, as on rocks: no obstacle for the climb.
void uneven(Scene& s) {
  for(const float height:{80.f,150.f,300.f}) {
    Block    table(s.phys,{{200,height,400},{100,height*0.5f,0}});
    Block    step(s.phys,{{160,30,400},{120,height+15,0}});
    MoveAlgo mv(s.hero);
    s.put(mv,-60,0);
    const auto plan = Access::plan(mv,false);
    check(plan.active(),"uneven top","the climb begins");
    if(!plan.active())
      continue;
    Access::begin(mv,plan);
    for(int i=0; i<200; ++i)
      mv.tick(16,MoveAlgo::NoFlag);
    const auto end = s.hero.position();
    std::printf("uneven top at height %.0f: at (%.0f %.0f)\n",double(height),double(end.x),double(end.y));
    check(std::abs(end.y-height-30)<1 && std::abs(end.x-plan.endPos.x)<1,"uneven top","it ends on the higher top");
    }
  }

enum Ends { OnTop, InFront, Behind, Below };

struct Change {
  const char* what;
  Ends        ends;
  float       height, depth;
  bool        running;
  float       when;
  Vec3        shift = {};     // of the table
  bool        gone  = false;
  bool        guest = false;  // somebody stands on the landing
  Box         added = {};     // a wall or a lid put on the way
  };

void changed(Scene& s, Npc& other) {
  const std::vector<Change> cases = {
    {"table at rest",             OnTop, 80,200,false,.3f},
    {"table pushed 5 cm away",    OnTop, 80,200,false,.3f,{5,0,0}},
    {"table pushed 60 cm away",   InFront, 80,200,false,.3f,{60,0,0}},
    {"table pushed 60 late",      Below, 80,200,false,.7f,{60,0,0}},
    {"table pushed 25 cm closer", OnTop, 80,200,false,.3f,{-25,0,0}},
    {"table pushed aside",        InFront, 80,200,false,.3f,{0,0,400}},
    {"table gone at once",        InFront, 80,200,false,.05f,{},true},
    {"table gone",                InFront, 80,200,false,.5f,{},true},
    {"table gone at the end",     Below, 80,200,false,.95f,{},true},
    {"ledge gone",               InFront, 190,200,false,.5f,{},true},
    {"high ledge gone",          Below, 300,200,false,.6f,{},true},
    {"fence gone in a vault",    InFront, 100,30,true,.3f,{},true},
    {"fence gone after hands",   Behind, 100,30,true,.7f,{},true},
    {"guest on the table",        InFront, 80,200,false,.3f,{},false,true},
    {"guest on the ledge",       InFront, 190,200,false,.3f,{},false,true},
    {"guest on the high ledge",  InFront, 300,200,false,.3f,{},false,true},
    {"guest behind the fence",   InFront, 100,30,true,.3f,{},false,true},
    {"wall on the table",         InFront, 80,200,false,.3f,{},false,false,{{10,300,400},{30,230,0}}},
    {"wall close to the landing", OnTop, 80,200,false,.3f,{},false,false,{{10,300,400},{90,230,0}}},
    {"lid over the hero",        InFront, 190,200,false,.2f,{},false,false,{{200,10,400},{-100,330,0}}},
    {"wall behind the fence",    OnTop, 100,30,true,.2f,{},false,false,{{10,400,400},{60,200,0}}},
    };
  for(const auto& c:cases) {
    const Vec3 at{c.depth*0.5f,c.height*0.5f,0};
    auto     table = std::make_unique<Block>(s.phys,Box{{c.depth,c.height,400},at});
    std::unique_ptr<Block> added;
    MoveAlgo mv(s.hero);
    other.setPosition(Vec3{2000,0,2000});
    s.put(mv,-60,0);
    const auto plan = Access::plan(mv,c.running);
    check(plan.active(),c.what,"the climb begins");
    if(!plan.active())
      continue;
    Access::begin(mv,plan);
    float last = s.hero.position().y, jump = 0, inside = 0, top = 0;
    bool  done = false, pressed = true;
    auto  released = MoveAlgo::ClimbUp;
    int   n = 0, still = 0, ended = 0;
    Vec3  before = s.hero.position(), end;
    for(; n<400 && still<20; ++n) {
      if(!done && mv.traversalPhase()>=c.when) {
        done = true;
        if(c.gone)
          table.reset();
        else if(c.shift!=Vec3())
          table->item.setObjMatrix(Block::at(at+c.shift));
        if(c.guest)
          other.setPosition(plan.endPos);
        if(c.added.size!=Vec3())
          added = std::make_unique<Block>(s.phys,c.added);
        }
      const bool active = mv.isTraversalActive();
      if(active)
        mv.bufferTraversalJump();
      mv.tick(16,MoveAlgo::NoFlag);
      if(active && !mv.isTraversalActive()) {
        ended    = n;
        end      = s.hero.position();
        released = mv.state();
        pressed  = mv.hasBufferedTraversalJump();
        }
      const auto now = s.hero.position();
      jump   = std::max(jump,(now-before).length());
      top    = std::max(top,now.y);
      inside += s.hero.hasCollision() ? 1.f : 0.f;
      still  = !mv.isTraversalActive() && std::abs(now.y-last)<0.01f ? still+1 : 0;
      last   = now.y;
      before = now;
      }
    const auto now    = s.hero.position();
    const bool onTop  = std::abs(now.y-c.height)<1.f;
    const bool onLand = std::abs(now.y)<1.f;
    check(done,c.what,"the change came in time");
    check(inside<1,c.what,"nothing is entered on the way");
    check(jump<20,c.what,"no jump from place to place");
    check(n<200 && mv.state()==MoveAlgo::Run,c.what,"it ends on the feet and under control");
    switch(c.ends) {
      case OnTop:   check(onTop  && now.x>0,c.what,"it ends on top"); break;
      case InFront: check(onLand && now.x<0,c.what,"it ends on the ground in front"); break;
      case Behind:  check(onLand && now.x>c.depth,c.what,"it ends on the ground behind"); break;
      case Below:   check(onLand && now.x>0,c.what,"it ends on the ground where the top was"); break;
      }
    check(!pressed,c.what,"the jump is spent with the climb");
    if(c.ends==InFront || c.ends==Below)
      check(released==(c.when<0.1f ? MoveAlgo::Run : MoveAlgo::InAir),c.what,"without a support it falls at once");
    if(c.ends==Behind)
      check(released==MoveAlgo::Run && (end-plan.endPos).length()<1,c.what,"a fence the hands have left does not stop the vault");
    if(c.ends==OnTop)
      check(released==MoveAlgo::Run,c.what,"on a support it stands at once");
    if(c.gone && c.ends!=Behind)
      check(std::abs(now.x-end.x)<1,c.what,"with nothing to push off from it falls straight down");

    // The same climb again once the way is free.
    added.reset();
    table = std::make_unique<Block>(s.phys,Box{{c.depth,c.height,400},at});
    other.setPosition(Vec3{2000,0,2000});
    s.put(mv,-60,0);
    const auto again = Access::plan(mv,c.running);
    check(again.active() && again.kind==plan.kind,c.what,"the next climb begins from the ground");
    if(again.active()) {
      Access::begin(mv,again);
      for(int i=0; i<200 && mv.isTraversalActive(); ++i)
        mv.tick(16,MoveAlgo::NoFlag);
      check((s.hero.position()-again.endPos).length()<0.1f,c.what,"the next climb ends where it was planned");
      }
    std::printf("%-28s %-9s: end tick %d at (%.0f %.0f) step %.0f inside %.0f top %.0f, rests tick %d at (%.0f %.0f %.0f) state %d\n",
                c.what,TraversalSignal::kindName(plan.kind),ended,double(end.x),double(end.y),double(jump),double(inside),
                double(top),n,double(now.x),double(now.y),double(now.z),int(mv.state()));
    }
  other.setPosition(Vec3{2000,0,2000});
  }

} // namespace

int main() {
  const fs::path repo(MODKIT_REPO_ROOT);
  const fs::path dir = fs::temp_directory_path()/("gothic_traversal_interrupt_"+
                       std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  try {
    fs::copy(repo/"mods"/"examples"/"empty_game",dir,fs::copy_options::recursive);
    if(writeWorldChunks(floorMesh(),WorldChunkSource{"MEADOW.ZEN",0,0},dir/"content"/"worlds"/"meadow",6400).chunks.empty())
      throw std::runtime_error("no world chunks");
    const std::string game = dir.string(), core = (repo/"assets"/"engine-core").string();
    const char* argv[] = {"gothic-traversal-interrupt-contract","--game",game.c_str(),"--engine-core",core.c_str(),
                          "-nomenu","-nointro"};
    CommandLine cmd(int(sizeof(argv)/sizeof(argv[0])),argv);
    Resources   resources;
    Gothic      gothic;
    gothic.setupGlobalScripts();
    auto  session = std::make_unique<GameSession>("meadow.zen",gothic.createStandaloneRules());
    auto* world   = session->world();
    auto* hero    = session->player();
    if(world==nullptr || hero==nullptr || world->physic()==nullptr)
      throw std::runtime_error("no player in the empty game");
    session->tick(16);
    Scene scene{*hero,*world->physic()};
    auto* other = world->addNpc(hero->instanceSymbol(),Vec3{2000,0,2000});
    if(other==nullptr)
      throw std::runtime_error("no second person");
    ordinary(scene);
    uneven(scene);
    changed(scene,*other);
    }
  catch(const std::exception& e) {
    std::fprintf(stderr,"FAIL: %s\n",e.what());
    ++failures;
    }
  std::error_code ec;
  fs::remove_all(dir,ec);
  std::printf("%s gothic-traversal-interrupt-contract\n",failures==0 ? "PASS" : "FAILED");
  return failures==0 ? EXIT_SUCCESS : EXIT_FAILURE;
  }
