#pragma once

#include "graphics/mesh/animsample.h"

#include <string>
#include <vector>

using Sample = asset::AnimationSample;
using Packed = asset::QuantizedAnimationSample;

struct Clip {
  std::string name;
  bool loop = false;
  float fps = 0, scale = 0, minimum = 0;
  size_t frames = 0, period = 0;
  std::vector<std::string> bones;
  std::vector<int> parent;
  std::vector<Sample> samples;
  std::vector<Packed> packed;
  size_t count() const { return bones.size(); }
  };
