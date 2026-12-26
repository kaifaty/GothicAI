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
  // All in centimetres of the Item itself: its body is scaled with the mesh.
  static constexpr float Slack     = 1.f;  // the native hull of an Item that is not thin is larger than the mesh by this
  // A thin one is inflated to an inner radius of 3 cm (DynamicWorld::itemHullShape). Padding by p adds at least 1.6p to
  // the width in any direction, and the centre of mass is at least a quarter of the width inside: 7.5 cm are enough.
  static constexpr float ThinSlack = 8.f;
  static constexpr float MinExtent = 15.f; // half the least side of a box body (DynamicWorld::addDynamicObj)

  bool          met    = false; // on the way at all
  bool          beside = false; // not the mesh, only a body larger than it could be on the way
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
    // How far a world centimetre reaches along each axis of the Item: a small Item meets a weapon that looks thicker.
    const auto reach = [&](int axis) {
      return Tempest::Vec3(item.at(0,axis),item.at(1,axis),item.at(2,axis)).length();
      };
    const Tempest::Vec3 unit{reach(0),reach(1),reach(2)};
    const auto mid  = (box[0]+box[1])*.5f;
    const auto half = (box[1]-box[0])*.5f;
    const auto grown = [&](float slack, float least) {
      return Tempest::Vec3{std::max(half.x+slack,least),std::max(half.y+slack,least),std::max(half.z+slack,least)};
      };
    const auto mesh = grown(Slack,0), body = grown(ThinSlack,MinExtent+Slack);
    for(const bool beside:{false,true})
      for(size_t i=0; i<way.size(); ++i) {
        auto from = way[i].from, to = way[i].to;
        item.project(from);
        item.project(to);
        const float entry = enters(from-mid,to-mid,(beside ? body : mesh)+unit*way[i].radiusCm);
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
    static float enters(const Tempest::Vec3& from, const Tempest::Vec3& to, const Tempest::Vec3& half) {
      constexpr float Past = std::numeric_limits<float>::infinity();
      const float a[] = {from.x,from.y,from.z}, b[] = {to.x,to.y,to.z}, h[] = {half.x,half.y,half.z};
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
