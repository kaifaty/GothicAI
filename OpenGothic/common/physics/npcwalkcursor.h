#pragma once

#include <Tempest/Vec>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cassert>

// A bounded history of actual world steps, shared by all walkers. Pure reads
// can run in pose workers. Only the main thread advances the slot frontier.
struct NpcWalkCursor {
  static constexpr size_t Capacity = 8;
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

  uint64_t visibleFrame() const {
    return epoch->frame-(epoch->frame!=start && epoch->passed<=slot);
    }

  Pose read() const {
    const auto count = visibleFrame()-start;
    assert(count<=Capacity);
    auto p = anchor;
    for(uint64_t i=1;i<=count;++i)
      p=advance(*this,p,epoch->steps[(start+i)%Capacity]);
    return p;
    }
  };
