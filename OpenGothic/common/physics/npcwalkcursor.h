#pragma once

#include <Tempest/Vec>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cassert>

// A bounded history of actual world steps, shared by all walkers. Pure reads
// can run in pose workers. Only the main thread advances the slot frontier or cache.
struct NpcWalkCursor {
  static constexpr size_t Capacity = 32;
  struct Step { uint64_t dt = 0, tick = 0; };
  struct Epoch {
    uint64_t frame = 0;
    size_t passed = 0;
    std::array<Step,Capacity> steps{};
    };
  struct Pose {
    Tempest::Vec3 position;
    float degrees = 0;
    uint64_t dt = 0, tick = 0;
    };
  const Epoch* epoch = nullptr;
  uint64_t start = 0, until = 0;
  size_t slot = 0;
  Pose anchor;
  Tempest::Vec3 from, target, lo, hi;
  float speed = 0;
  const void* support = nullptr;
  Pose (*advance)(const NpcWalkCursor&,const Pose&,Step) = nullptr;
  // Main-thread incremental cache for O(1) before/after-slot reads on active cursors.
  uint64_t cachedFrame = 0;
  Pose     prevPose{}, currPose{};

  uint64_t visibleFrame() const {
    return epoch->frame-(epoch->frame!=start && epoch->passed<=slot);
    }

  void advanceCache(uint64_t targetFrame) {
    if(targetFrame<=start)
      return;
    assert(targetFrame-start<=Capacity);
    if(cachedFrame<start || cachedFrame>targetFrame) {
      cachedFrame = start;
      prevPose = currPose = anchor;
      }
    while(cachedFrame<targetFrame) {
      prevPose = currPose;
      ++cachedFrame;
      currPose = advance(*this,currPose,epoch->steps[cachedFrame%Capacity]);
      }
    }

  Pose read() const {
    const uint64_t vf = visibleFrame();
    assert(vf>=start && vf-start<=Capacity);
    if(cachedFrame>start) {
      if(vf==cachedFrame)
        return currPose;
      if(vf+1==cachedFrame)
        return prevPose;
      if(vf>cachedFrame) {
        auto p = currPose;
        for(uint64_t f=cachedFrame+1; f<=vf; ++f)
          p = advance(*this,p,epoch->steps[f%Capacity]);
        return p;
        }
      }
    const auto count = vf-start;
    auto p = anchor;
    for(uint64_t i=1;i<=count;++i)
      p=advance(*this,p,epoch->steps[(start+i)%Capacity]);
    return p;
    }
  };
