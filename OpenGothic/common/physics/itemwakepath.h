#pragma once

#include <Tempest/Matrix4x4>
#include <Tempest/Point>

#include <algorithm>
#include <limits>
#include <span>
#include <tuple>

// A part of the way of an arrow or a blade in one frame, the earlier parts first.
struct ItemWakeStroke final {
  Tempest::Vec3 from, to;
  float         radiusCm = 0;
  };

// The turn of a resting Item for a body when a weapon passes: who is met earlier gets it first, whatever the order the
// Items lie in the index. Bodies are few in a step, so an Item off the way takes none.
struct ItemWakeTurn final {
  static constexpr float Slack     = 1.f;  // cm, a native hull is a little larger than its mesh
  static constexpr float MinExtent = 15.f; // cm, half the least side of a box body (DynamicWorld::addDynamicObj)

  bool          met    = false; // on the way at all
  bool          beside = false; // only a box body, larger than the mesh, could be on it
  float         when   = 0;     // the number of the stroke and the part of it before the Item
  Tempest::Vec3 at;

  bool operator<(const ItemWakeTurn& o) const {
    return std::tie(beside,when,at.x,at.y,at.z)<std::tie(o.beside,o.when,o.at.x,o.at.y,o.at.z);
    }

  // box: the bounds of the mesh around the origin of the Item
  static ItemWakeTurn of(std::span<const ItemWakeStroke> way, Tempest::Matrix4x4 item, const Tempest::Vec3* box) {
    ItemWakeTurn ret;
    ret.at = {item.at(3,0),item.at(3,1),item.at(3,2)};
    item.inverse();
    const auto mid  = (box[0]+box[1])*.5f;
    const auto half = (box[1]-box[0])*.5f;
    const Tempest::Vec3 body{std::max(half.x,MinExtent),std::max(half.y,MinExtent),std::max(half.z,MinExtent)};
    for(const bool beside:{false,true})
      for(size_t i=0; i<way.size(); ++i) {
        auto from = way[i].from, to = way[i].to;
        item.project(from);
        item.project(to);
        const float entry = enters(from-mid,to-mid,beside ? body : half,way[i].radiusCm+Slack);
        if(entry<=1.f) {
          ret.met    = true;
          ret.beside = beside;
          ret.when   = float(i)+entry;
          return ret;
          }
        }
    return ret;
    }

  private:
    // the part of the way before a box around zero, more than one: past it
    static float enters(const Tempest::Vec3& from, const Tempest::Vec3& to, const Tempest::Vec3& half, float grow) {
      constexpr float Past = std::numeric_limits<float>::infinity();
      const float a[] = {from.x,from.y,from.z}, b[] = {to.x,to.y,to.z}, h[] = {half.x+grow,half.y+grow,half.z+grow};
      float first=0, last=1;
      for(int i=0; i<3; ++i) {
        const float d = b[i]-a[i];
        if(d==0.f) {
          if(a[i]<-h[i] || a[i]>h[i])
            return Past;
          continue;
          }
        const float t0 = (-h[i]-a[i])/d, t1 = (h[i]-a[i])/d;
        first = std::max(first,std::min(t0,t1));
        last  = std::min(last, std::max(t0,t1));
        }
      return first<=last ? first : Past;
      }
  };
