#include "basegothic_menuscenes.h"

#include <array>

namespace {

using Json = rapidjson::Value;

struct Pose {
  const char* enter;
  const char* hold;
  };
constexpr Pose Arms = {"T_STAND_2_LGUARD","S_LGUARD"}; // on the chest
constexpr Pose Hips = {"T_STAND_2_HGUARD","S_HGUARD"};

struct Scene {
  const char* id;
  double      at[3]; // the hero, cm; he drops to the ground under it
  double      look;  // the side behind him, degrees, from +Z to +X
  double      hour;
  Pose        pose;
  };

// The sun of this engine goes down at 21:33 (graphics/sky/sky.cpp). In the original game, where the places were
// chosen, it does so near 18:30, and their hour was 18:25. Here it rises at 4:45: before 5:00 dawn looks like a
// sunset, after 5:30 like a day.
constexpr std::array<Scene,10> scenes = {{
  {"lighthouse-sunset", {-503,2347,15288},          205, 21.5, Hips},
  {"falls-sunset",      {44372,2955,-25236},        240, 21.5, Hips},
  {"lake-dawn",         {50482,1873,-6666},         235, 5.3,  Arms},
  {"harbour-night",     {-1664,-110,-3960},         295, 23.0, Hips},
  {"harbour-dawn",      {-1664,-110,-3960},         284, 5.1,  Arms},
  {"pier-sunset",       {-7297,-159,-21132},        205, 21.5, Hips},
  {"stones-sunset",     {60988.5,2356.9,-6737.9},   215, 21.5, Arms},
  {"monastery-dawn",    {42514.9,4373.3,15674.5},   10,  5.1,  Arms},
  {"shore-night",       {-10005,-588,-5863},        290, 23.0, Arms},
  {"lighthouse-night",  {-503,2347,15288},          357, 23.0, Hips},
  }};

void set(Json& obj, const char* key, std::string_view v, rapidjson::Document::AllocatorType& a) {
  Json val(v.data(),rapidjson::SizeType(v.size()),a);
  if(auto it = obj.FindMember(key); it!=obj.MemberEnd())
    it->value = std::move(val); else
    obj.AddMember(rapidjson::StringRef(key),std::move(val),a);
  }

}

void BaseGothicUi::addMenuScenes(Json& screen, std::string_view id, bool russian,
                                 rapidjson::Document::AllocatorType& a) {
  if(id=="gothic:journal" || id=="gothic:status")
    return; // only in a game
  const bool main = id=="gothic:main_menu";
  set(screen,"layout_outgame",main ? "column" : "window",a);
  if(!main)
    return;
  set(screen,"title",russian ? "Готика" : "Gothic",a);
  set(screen,"back_world","newworld.zen",a);

  Json list(rapidjson::kArrayType);
  for(const auto& i:scenes) {
    Json s(rapidjson::kObjectType), at(rapidjson::kArrayType), pose(rapidjson::kObjectType);
    set(s,"id",i.id,a);
    for(double v:i.at)
      at.PushBack(v,a);
    s.AddMember("at",std::move(at),a);
    s.AddMember("look",i.look,a);
    s.AddMember("hour",i.hour,a);
    set(s,"character","PC_HERO",a);
    set(pose,"enter",i.pose.enter,a);
    set(pose,"hold", i.pose.hold, a);
    s.AddMember("pose",std::move(pose),a);
    list.PushBack(std::move(s),a);
    }
  screen.AddMember("back_scenes",std::move(list),a);
  }
