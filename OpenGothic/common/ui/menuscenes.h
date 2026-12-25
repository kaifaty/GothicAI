#pragma once

#include <Tempest/Point>

#include <cstdint>
#include <span>
#include <string_view>

#include "modkit/modui_screens.h"

// The places a package gives to the screen behind which they are shown (`back_scenes`, ui/menubackdrop.h): where the
// camera of a place stands and which place comes up. The places themselves belong to the package.
namespace MenuScenes {

struct Eye {
  Tempest::Vec3 pos;
  Tempest::Vec3 dir;       // unit length
  };

Tempest::Vec3 place(const modkit::UiSceneDef& scene);
// `body` is the middle of the character where he really stands; without one it is the point of the scene
Eye           eye(const Tempest::Vec3& body, float look, const modkit::UiSceneCamera& view);
// The scene by its name; an empty or unknown name takes a random one by `dice`. `scenes` is not empty.
const modkit::UiSceneDef& choose(std::span<const modkit::UiSceneDef> scenes, std::string_view name, uint32_t dice);

}
