#include "dynamicworld_internal.h"

#include <algorithm>
#include <cmath>

// Where a person who lies with the pelvis at `pelvis` can stand up: right there if a standing body has room, else at the
// nearest place around that a wall does not part from the body. First with room for the head too, and where there is none,
// as in a low passage, with room for the body that moves.
DynamicWorld::NpcItem::GetupPlace DynamicWorld::NpcItem::getupPlace(const Tempest::Vec3& pelvis, float stepHeight, float tall) const {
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
  const auto  fits = [&](const Tempest::Vec3& feet, float height) {
    return world.hasRoom(feet+Tempest::Vec3(0,lift,0),obj->radius,height-lift);
    };
  const Tempest::Vec3 around(Reach,0,Reach);
  const float full = std::max(obj->h,tall);
  if(!owner->terrainReady(pelvis-around,pelvis+around,obj->radius) || fits(ret.at,full))
    return ret;

  const float eyes = std::min(std::max(pelvis.y,floor.point.y+10.f),top);
  const auto  search = [&](float height) {
    for(float r=Ring; r<=Reach; r+=Ring)
      for(int i=0; i<Sides; ++i) {
        const float a    = float(2.0*M_PI)*float(i)/float(Sides);
        const float x    = pelvis.x+std::cos(a)*r, z = pelvis.z+std::sin(a)*r;
        const auto  next = floorAt(x,z);
        if(!next.hasHit || next.normal.y<=0.25f || std::abs(next.point.y-floor.point.y)>stepHeight || !fits(next.point,height))
          continue;
        if(world.rayCast({pelvis.x,eyes,pelvis.z},{x,next.point.y+eyes-floor.point.y,z},landscapeMask,true).hasHit)
          continue;
        ret.at = next.point;
        return true;
        }
    return false;
    };
  ret.room = search(full) || (full>obj->h && (fits(ret.at,obj->h) || search(obj->h)));
  return ret;
  }

// Where a person gets up instead of `at`, so that no wall is in the way of the `limbs`: the places the head and the feet
// pass on the rise, from the feet of the one who stands. The same place if there is none free near.
Tempest::Vec3 DynamicWorld::NpcItem::getupAside(const Tempest::Vec3& at, const std::vector<Tempest::Vec3>& limbs,
                                                float stepHeight, float tall) const {
  constexpr float Low = 20.f, Flesh = 8.f; // over the unevenness of a floor; around the joint, cm
  constexpr float Most = 45.f;
  constexpr int   Passes = 3; // a corner takes one for each wall
  const Tempest::Vec3 around(150,0,150); // as far as the place itself is sought
  if(obj==nullptr || limbs.empty() || !owner->terrainReady(at-around,at+around,obj->radius))
    return at;
  auto& world = *owner->world;
  auto  ret   = at;
  float deep  = 0;
  for(int pass=0; pass<=Passes; ++pass) {
    Tempest::Vec3 push;
    deep = 0;
    for(const auto& limb:limbs) {
      const float reach = std::hypot(limb.x,limb.z);
      if(reach<1.f)
        continue;
      const Tempest::Vec3 way(limb.x/reach,0,limb.z/reach), axis = ret+Tempest::Vec3(0,std::max(limb.y,Low),0);
      const auto          end  = axis+way*(reach+Flesh);
      const auto          wall = world.rayCast(axis,end,landscapeMask,true);
      const float         flat = std::hypot(wall.normal.x,wall.normal.z);
      if(!wall.hasHit || flat<0.7f)
        continue;
      Tempest::Vec3 out(wall.normal.x/flat,0,wall.normal.z/flat);
      if(Tempest::Vec3::dotProduct(out,way)>0)
        out = out*-1.f; // seen from the back
      const float in = Tempest::Vec3::dotProduct(wall.point-end,out);
      if(in>deep) {
        deep = in;
        push = out*in;
        }
      }
    if(deep<0.5f)
      break;
    ret += push;
    if((ret-at).length()>Most)
      return at;
    }
  if(deep>=0.5f || ret==at)
    return at;

  const auto floor = world.rayCast(ret+Tempest::Vec3(0,stepHeight,0),ret-Tempest::Vec3(0,stepHeight,0),landscapeMask,false);
  if(!floor.hasHit || floor.normal.y<=0.25f)
    return at;
  ret.y = floor.point.y;
  const float lift = std::clamp(obj->h-2.f*obj->radius,0.f,stepHeight);
  const auto  fits = [&](const Tempest::Vec3& feet, float height) {
    return world.hasRoom(feet+Tempest::Vec3(0,lift,0),obj->radius,height-lift);
    };
  const float full = std::max(obj->h,tall);
  return fits(ret,fits(at,full) ? full : obj->h) ? ret : at;
  }
