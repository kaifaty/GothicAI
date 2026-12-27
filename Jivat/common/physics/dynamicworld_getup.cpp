#include "dynamicworld_internal.h"

#include <algorithm>
#include <cmath>

// Where a person who lies with the pelvis at `pelvis` can stand up: right there if a standing body has room, else at the
// nearest place around that a wall does not part from the body.
DynamicWorld::NpcItem::GetupPlace DynamicWorld::NpcItem::getupPlace(const Tempest::Vec3& pelvis, float stepHeight) const {
  constexpr float Above = 80.f, Below = 300.f; // the pelvis may have sunk into the floor, or hang over a ditch
  constexpr float Lying = 40.f; // the pelvis of a body that lies on a floor is no higher over it
  constexpr float Reach = 150.f, Ring = 15.f;
  constexpr int   Sides = 16;
  GetupPlace ret;
  ret.at = pelvis;
  if(obj==nullptr)
    return ret;
  auto& world = *owner->world;
  world.updateAabbs();

  // Not from above a roof the body lies under. Some roofs have an upper side alone and are seen from the back here; but so
  // is a floor the pelvis has sunk into, and there is none under the body then.
  const auto  under = world.rayCast(pelvis,pelvis-Tempest::Vec3(0,Lying,0),landscapeMask,false);
  const bool  rests = under.hasHit && under.normal.y>0.25f;
  const auto  roof  = world.rayCast(pelvis,pelvis+Tempest::Vec3(0,Above,0),landscapeMask,rests);
  const float top   = roof.hasHit ? std::max(roof.point.y-1.f,pelvis.y) : pelvis.y+Above;
  // The own normal of the hit: landRay leaves it out for objects, and bridges and platforms are floors too.
  const auto floorAt = [&](float x, float z) {
    return world.rayCast({x,top,z},{x,pelvis.y-Below,z},landscapeMask,false);
    };
  const auto floor = floorAt(pelvis.x,pelvis.z);
  ret.floor = floor.hasHit;
  if(!floor.hasHit || floor.normal.y<=0.25f)
    return ret;
  ret.at.y = floor.point.y;

  // What is lower than a step does not hinder: the movement lifts the feet over it.
  const float lift = std::clamp(obj->h-2.f*obj->radius,0.f,stepHeight);
  const auto  fits = [&](const Tempest::Vec3& feet) { return world.hasRoom(feet+Tempest::Vec3(0,lift,0),obj->radius,obj->h-lift); };
  const Tempest::Vec3 around(Reach,0,Reach);
  if(!owner->terrainReady(pelvis-around,pelvis+around,obj->radius) || fits(ret.at))
    return ret;

  const float eyes = std::min(std::max(pelvis.y,floor.point.y+10.f),top);
  for(float r=Ring; r<=Reach; r+=Ring)
    for(int i=0; i<Sides; ++i) {
      const float a    = float(2.0*M_PI)*float(i)/float(Sides);
      const float x    = pelvis.x+std::cos(a)*r, z = pelvis.z+std::sin(a)*r;
      const auto  next = floorAt(x,z);
      if(!next.hasHit || next.normal.y<=0.25f || std::abs(next.point.y-floor.point.y)>stepHeight || !fits(next.point))
        continue;
      if(world.rayCast({pelvis.x,eyes,pelvis.z},{x,next.point.y+eyes-floor.point.y,z},landscapeMask,true).hasHit)
        continue;
      ret.at = next.point;
      return ret;
      }
  ret.room = false;
  return ret;
  }
