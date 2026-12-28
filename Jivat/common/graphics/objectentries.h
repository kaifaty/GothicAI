#pragma once

#include <Tempest/Matrix4x4>
#include <Tempest/Vec>

#include <algorithm>
#include <cmath>
#include <cstdint>

// What the per-frame passes over the trees and the meshes with levels (VisualObjects::preFrameUpdateTrees,
// preFrameUpdateLevels) need of an object that stands still, side by side in memory. Pure CPU, checked by
// gothic-fade-interval-test.
namespace ObjectEntries {

// A tree and the distances where its wind fade holds (foliagefadeinterval.h). A tree that has not been measured,
// or not since it moved, holds nowhere.
struct Tree final {
  Tempest::Vec3 at;
  float         loSq = 1.f, hiSq = 0.f;

  void set(const Tempest::Vec3& pos, float lo, float hi) {
    at   = pos;
    loSq = lo*lo;
    hiSq = hi*hi; // of FLT_MAX: infinity, any distance
    }
  // Rounding next to a border costs an extra evaluation or falls in the margin the interval is shrunk by.
  bool holds(const Tempest::Vec3& camera) const {
    const float sq = (at-camera).quadLength();
    return sq>=loSq && sq<hiSq;
    }
  };

inline float upScale(const Tempest::Matrix4x4& m) {
  return Tempest::Vec3(m.at(1,0), m.at(1,1), m.at(1,2)).length();
  }

// The box of a placed mesh as the level selection sees it: its middle, a radius no turn or scale gets out of, and
// its height, in the world, plus the squared-distance interval where its discrete LOD selection holds (meshlevelinterval.h).
struct Level final {
  Tempest::Vec3 middle;
  float         radius = 0.f;
  float         height = 0.f;
  float         loSq   = 1.f;
  float         hiSq   = 0.f;
  uint32_t      stamp  = 0;     // the transform it is of
  bool          known  = false;

  void invalidateInterval() {
    loSq = 1.f;
    hiSq = 0.f;
    }

  void setInterval(float dLoSq, float dHiSq) {
    loSq = dLoSq;
    hiSq = dHiSq;
    }

  bool holds(const Tempest::Vec3& camera) const {
    if(!known)
      return false;
    const float sq = (middle-camera).quadLength();
    return sq>=loSq && sq<hiSq;
    }

  void refresh(const Tempest::Matrix4x4& pos, const Tempest::Vec3* box, uint32_t posStamp) {
    if(known && stamp==posStamp)
      return;
    middle = (box[0]+box[1])*0.5f;
    pos.project(middle);
    float sum = 0;
    for(int i=0; i<3; ++i) {
      const Tempest::Vec3 axis(pos.at(i,0), pos.at(i,1), pos.at(i,2));
      sum += Tempest::Vec3::dotProduct(axis,axis);
      }
    radius = (box[1]-box[0]).length()*0.5f*std::sqrt(sum);
    height = (box[1].y-box[0].y)*upScale(pos);
    stamp  = posStamp;
    known  = true;
    invalidateInterval();
    }
  };

}
