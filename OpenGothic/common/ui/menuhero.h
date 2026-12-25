#pragma once

#include <Tempest/Point>

#include "game/gametime.h"

class GameSession;
class World;
namespace modkit { struct UiSceneDef; }

// The character in the world behind the main menu (ui/menubackdrop.h): he stands in the pose of the scene with empty
// hands and faces the camera. Nobody controls him. A scene without a character has only the camera.
namespace MenuHero {

gtime time (const modkit::UiSceneDef& scene);
void  place(World& world, const modkit::UiSceneDef& scene);
// Puts the camera before him, from where he really stands.
void  aim  (GameSession& game, const modkit::UiSceneDef& scene);
// After a step of the world, which has stepped him too: his pose, and the camera if he moved from `was`. True: he stands in the pose.
bool  pose (GameSession& game, const modkit::UiSceneDef& scene, const Tempest::Vec3& was);

}
