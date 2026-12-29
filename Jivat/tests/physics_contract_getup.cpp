#include "physics_contract_common.h"

#include "asset/fromzenkit.h"
#include "graphics/mesh/skeleton.h"
#include "graphics/mesh/submesh/packedmesh.h"
#include "physics/physicmeshshape.h"

#include <zenkit/ModelHierarchy.hh>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string_view>
#include <vector>

namespace PhysicsContract {
// Where a person gets up who has fallen in a tight place (#2401).
void testGetupRoom() {
  using Tempest::Vec3;
  constexpr float Step = 50.f;
  struct Box { Vec3 size, center; };
  struct Case {
    const char*      what;
    std::vector<Box> boxes;
    Vec3             pelvis;
    float            shift; // the farthest the person may be moved aside
    float            y = 0;
    float            plane = 0; // the height of a roof 200 by 200 cm that has an upper side alone
    };
  const auto shape = [](const Vec3& size) {
    return std::unique_ptr<PhysicMeshShape>(PhysicMeshShape::load(PackedMesh(movableCollisionBox(size),PackedMesh::PK_Visual)));
    };
  const std::vector<Case> cases = {
    {"open floor",               {}, {0,15,0}, 0},
    {"sunk 5 cm into the floor", {}, {0,-5,0}, 0},
    {"in the air over the floor",{}, {0,120,0}, 0},
    {"10 cm from a wall",        {{{20,300,600},{20,150,0}}}, {0,15,0}, 30},
    {"10 cm from a thin wall",   {{{2,300,600},{11,150,0}}}, {0,15,0}, 30},
    {"in a corner",              {{{20,300,600},{25,150,0}},{{600,300,20},{0,150,25}}}, {0,15,0}, 45},
    {"between walls 80 cm apart",{{{20,300,600},{50,150,0}},{{20,300,600},{-50,150,0}}}, {15,15,0}, 15},
    {"under a slab at 60 cm",    {{{160,10,160},{0,65,0}}}, {0,15,0}, 120},
    {"under a table at 75 cm",   {{{160,8,80},{0,79,0}}}, {0,15,0}, 75},
    {"under a canopy at 130 cm", {{{200,10,200},{0,135,0}}}, {0,15,0}, 135},
    {"under a roof at 200 cm",   {{{400,10,400},{0,205,0}}}, {0,15,0}, 0},
    {"under a sheet at 60 cm",   {}, {0,15,0}, 135, 0, 60},
    {"under a sheet at 130 cm",  {}, {0,15,0}, 135, 0, 130},
    {"at the edge of a step",    {{{200,40,600},{110,20,0}}}, {0,15,0}, 0},
    {"on a platform",            {{{300,60,300},{0,30,0}}}, {0,75,0}, 0, 60},
    {"under a canopy by a wall", {{{200,10,200},{0,135,0}},{{4,300,600},{60,150,0}}}, {40,15,0}, 150},
    };
  for(const auto& c:cases) {
    auto ground = movableFloor();
    if(c.plane>0) {
      for(const Vec3 v:{Vec3(-100,c.plane,-100),Vec3(-100,c.plane,100),Vec3(100,c.plane,100),Vec3(100,c.plane,-100)})
        ground.vertices.push_back({v.x,v.y,v.z});
      ground.polygons.vertex_indices.insert(ground.polygons.vertex_indices.end(),{4,6,5,4,7,6});
      ground.polygons.material_indices.insert(ground.polygons.material_indices.end(),{0,0});
      }
    DynamicWorld world(nullptr,ground);
    std::vector<std::unique_ptr<PhysicMeshShape>> shapes;
    std::vector<DynamicWorld::Item>               boxes;
    for(const auto& b:c.boxes) {
      shapes.push_back(shape(b.size));
      boxes.push_back(world.addStaticObj(shapes.back().get(),at(b.center.x,b.center.y,b.center.z)));
      }
    world.tick(17);
    auto npc = world.addGhostObj(nullptr);
    npc.setEnable(true);
    const auto place = npc.getupPlace(c.pelvis,Step);
    const auto aside = place.at-Vec3(c.pelvis.x,place.at.y,c.pelvis.z);
    std::printf("Getting up %-26s %3.0f cm aside at y %.1f\n",c.what,double(aside.length()),double(place.at.y));
    require(place.floor && place.room,"there is a place to get up");
    require(std::abs(place.at.y-c.y)<.1f,"a person gets up on the floor under the body, never on the roof over it");
    require(aside.length()<=c.shift+.1f,"the nearest place is taken, and the own one if there is room");
    if(std::string_view(c.what)=="under a canopy by a wall")
      require(place.at.x<58.f,"a wall is not passed");

    // It holds: standing there the movement pushes the person nowhere, and they can walk off.
    npc.setPosition(place.at);
    Vec3 p = place.at;
    for(int i=0; i<60; ++i) {
      p = npc.moveVirtual({0,-2,0},17,Step,float(M_PI_4),80.f).position;
      npc.setPosition(p);
      }
    if(std::string_view(c.what)!="at the edge of a step")
      require((p-place.at).length()<2.f,"a person stands where they got up");
    float farthest = 0;
    for(const Vec3 way:{Vec3(3,0,0),Vec3(-3,0,0),Vec3(0,0,3),Vec3(0,0,-3)}) {
      auto walker = world.addGhostObj(nullptr);
      walker.setPosition(p);
      Vec3 q = p;
      npc.setEnable(false);
      for(int i=0; i<60; ++i) {
        q = walker.moveVirtual(way+Vec3(0,-2,0),17,Step,float(M_PI_4),80.f).position;
        walker.setPosition(q);
        }
      farthest = std::max(farthest,(q-p).length());
      }
    require(farthest>150.f,"and walks off at once");
    }

  // A slope: the lower part of a standing body reaches into it, that is not a wall.
  for(const float rise:{.3f,.6f,-.6f}) {
    auto mesh = movableFloor();
    for(auto& v:mesh.vertices)
      v.y = v.x*rise;
    DynamicWorld world(nullptr,mesh);
    auto npc = world.addGhostObj(nullptr);
    const auto place = npc.getupPlace({100,100*rise+15,0},Step);
    require(place.room && (place.at-Vec3(100,100*rise,0)).length()<.2f,"a slope is a place to get up");
    }

  // A man of the game moves as a body of 125 cm and is seen 180 cm tall: he does not get up with the head in a canopy, but
  // where it is low all around he gets up as he walks there.
  {
    zenkit::ModelHierarchy hierarchy{};
    hierarchy.collision_bbox = {{-35,0,-35},{35,125,35}};
    Skeleton man(asset::fromZenKit(hierarchy),nullptr,"GETUP_ROOM_CONTRACT");
    for(const float side:{200.f,2000.f}) {
      DynamicWorld world(nullptr,movableFloor());
      const auto canopy = shape({side,10,side});
      auto a = world.addStaticObj(canopy.get(),at(0,135,0));
      world.tick(17);
      auto npc = world.addGhostObj(&man);
      auto place = npc.getupPlace({0,15,0},Step);
      require(place.room && place.at==Vec3(0,0,0),"the body that moves has room under a canopy at 130 cm");
      place = npc.getupPlace({0,15,0},Step,180);
      if(side<1000)
        require(place.room && place.at.length()>100.f,"with a head at 180 cm he gets up beside the canopy"); else
        require(place.room && place.at==Vec3(0,0,0),"in a low passage he gets up where he lies");
      }
    // On the rise the foot pushes off behind and the head leans out: as much aside as they would go into something.
    struct Limb { const char* what; std::vector<Box> boxes; std::vector<Vec3> limbs; Vec3 aside; };
    const std::vector<Limb> rises = {
      {"on the open floor",        {}, {{80,10,0},{0,165,0}}, {0,0,0}},
      {"with a foot at a wall",    {{{20,300,600},{80,150,0}}}, {{80,10,0},{-30,10,0}}, {-18,0,0}},
      {"with a foot at a step",    {{{100,40,600},{120,20,0}}}, {{80,10,0}}, {-18,0,0}},
      {"with the head at a canopy",{{{200,10,200},{150,135,0}}}, {{47,135,0},{60,10,0}}, {-5,0,0}},
      {"in a corner",              {{{20,300,600},{80,150,0}},{{600,300,20},{0,150,80}}}, {{80,10,0},{0,10,72}}, {-18,0,-10}},
      {"between two walls",        {{{20,300,600},{80,150,0}},{{20,300,600},{-80,150,0}}}, {{80,10,0},{-80,10,0}}, {0,0,0}},
      };
    for(const auto& c:rises) {
      DynamicWorld world(nullptr,movableFloor());
      std::vector<std::unique_ptr<PhysicMeshShape>> shapes;
      std::vector<DynamicWorld::Item>               boxes;
      for(const auto& b:c.boxes) {
        shapes.push_back(shape(b.size));
        boxes.push_back(world.addStaticObj(shapes.back().get(),at(b.center.x,b.center.y,b.center.z)));
        }
      world.tick(17);
      const auto place = world.addGhostObj(&man).getupAside({0,0,0},c.limbs,Step,180);
      std::printf("Getting up %-26s %5.1f %5.1f cm aside\n",c.what,double(place.x),double(place.z));
      require((place-c.aside).length()<1.f,"a person gets up as much aside as the limbs need");
      }
  }

  // Nothing under the body, and a face too steep to stand on.
  {
    DynamicWorld world(nullptr,movableFloor());
    auto npc = world.addGhostObj(nullptr);
    const auto place = npc.getupPlace({0,900,0},Step);
    require(!place.floor && place.room && place.at==Vec3(0,900,0),"far over the ground the place stays that of the body");
  }

  // At the edge of a pillar under a canopy: the free floor in sight is 100 cm lower, nobody is put down there.
  {
    DynamicWorld world(nullptr,movableFloor());
    const auto pillar = shape({160,100,160}), canopy = shape({200,10,200});
    auto a = world.addStaticObj(pillar.get(),at(0,50,0));
    auto b = world.addStaticObj(canopy.get(),at(0,235,0));
    world.tick(17);
    auto npc = world.addGhostObj(nullptr);
    const auto place = npc.getupPlace({75,115,0},Step);
    require(place.floor && !place.room && std::abs(place.at.y-100.f)<.1f,"a floor on another level is no place to get up");
  }

  // Shut in on all sides: no room until a wall goes.
  {
    DynamicWorld world(nullptr,movableFloor());
    const auto side = shape({10,100,120}), front = shape({120,100,10}), lid = shape({120,10,120});
    auto left  = world.addStaticObj(side.get(), at(-60,50,0));
    auto right = world.addStaticObj(side.get(), at( 60,50,0));
    auto back  = world.addStaticObj(front.get(),at(0,50,-60));
    auto door  = world.addStaticObj(front.get(),at(0,50, 60));
    auto cover = world.addStaticObj(lid.get(),  at(0,105,0));
    world.tick(17);
    auto npc = world.addGhostObj(nullptr);
    auto place = npc.getupPlace({0,15,0},Step);
    require(place.floor && !place.room && place.at==Vec3(0,0,0),"a person shut in has no room, and is not put through a wall or on the lid");
    door.setObjMatrix(at(0,50,3000));
    world.tick(17);
    place = npc.getupPlace({0,15,0},Step);
    require(place.room && place.at.z>60.f && std::abs(place.at.x)<60.f,"with the door gone they get up in front of it");
  }
  }
}
