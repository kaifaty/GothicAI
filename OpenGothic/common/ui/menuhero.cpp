#include "menuhero.h"

#include "camera.h"
#include "game/gamesession.h"
#include "ui/menuscenes.h"
#include "world/objects/npc.h"
#include "world/world.h"

#include <cmath>
#include <stdexcept>

using namespace Tempest;

namespace {
constexpr float BodyMiddle = 90; // over the ground, cm: the scenes count the camera from it
}

gtime MenuHero::time(const modkit::UiSceneDef& scene) {
  return gtime(0,int32_t(std::lround(scene.hour*60.f)));
  }

void MenuHero::place(World& world, const modkit::UiSceneDef& scene) {
  if(scene.character.empty())
    return;
  auto* hero = world.player();
  if(hero==nullptr)
    throw std::runtime_error("no character "+scene.character+" for the menu");
  const auto at  = MenuScenes::place(scene);
  const auto eye = MenuScenes::eye(at,scene.look,scene.camera);
  hero->setPosition(at);
  hero->setDirection(eye.pos-at);
  hero->closeWeapon(true);
  }

void MenuHero::aim(GameSession& game, const modkit::UiSceneDef& scene) {
  const auto* hero = game.player();
  const auto  at   = hero!=nullptr ? hero->position() : MenuScenes::place(scene);
  const auto  eye  = MenuScenes::eye(at+Vec3(0,BodyMiddle,0),scene.look,scene.camera);
  game.camera().lookFrom(eye.pos,eye.dir);
  }

bool MenuHero::pose(GameSession& game, const modkit::UiSceneDef& scene, const Vec3& was) {
  auto* hero = game.player();
  if(hero==nullptr)
    return true;
  bool posed = !hero->isInAir();
  if(!scene.poseEnter.empty() && posed) {
    const auto playing = hero->animNames();
    posed = playing.find(scene.poseHold)!=std::string::npos || playing.find(scene.poseEnter)!=std::string::npos;
    if(!posed)
      hero->playAnimByName(scene.poseEnter,BS_NONE);
    }
  if((hero->position()-was).quadLength()>0.f)
    aim(game,scene);
  return posed;
  }
