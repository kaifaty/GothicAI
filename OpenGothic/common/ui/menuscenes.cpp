#include "menuscenes.h"

#include <cmath>

using namespace Tempest;

Vec3 MenuScenes::place(const modkit::UiSceneDef& scene) {
  return Vec3(scene.at[0],scene.at[1],scene.at[2]);
  }

MenuScenes::Eye MenuScenes::eye(const Vec3& body, float lookDeg, const modkit::UiSceneCamera& view) {
  const float rad   = float(M_PI)/180.f;
  const float look  = lookDeg*rad;
  const float pitch = view.pitch*rad;
  const Vec3  ahead(std::sin(look),0,std::cos(look));
  const Vec3  right(ahead.z,0,-ahead.x);

  Eye ret;
  ret.pos = body - ahead*view.back - right*view.side + Vec3(0,view.up,0);
  ret.dir = Vec3(ahead.x*std::cos(pitch),std::sin(pitch),ahead.z*std::cos(pitch));
  return ret;
  }

const modkit::UiSceneDef& MenuScenes::choose(std::span<const modkit::UiSceneDef> scenes, std::string_view name, uint32_t dice) {
  for(const auto& i:scenes)
    if(i.id==name)
      return i;
  return scenes[dice%scenes.size()];
  }
