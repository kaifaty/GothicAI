#include "cameradefinitions.h"
#include "cameradefinitiondata.h"
#include <Tempest/Log>
#include "asset/worldtypes.h"

#include "basestore.h"
#include "contentcensus.h"
#include "resources.h"
#include "worlddata.h"
#include "utils/string_frm.h"

using namespace Tempest;

CameraDefinitions::CameraDefinitions() {
  if(Resources::isStandaloneMode()) {
    Def::Camera def{};
    def.best_range      = 3.2f;
    def.min_range       = 1.5f;
    def.max_range       = 6.5f;
    def.best_elevation  = 18.f;
    def.min_elevation   = -35.f;
    def.max_elevation   = 70.f;
    def.min_azimuth     = -180.f;
    def.max_azimuth     = 180.f;
    def.target_offset_y = 140.f;
    def.velo_trans      = 30.f;
    def.velo_rot        = 18.f;
    def.translate       = 1;
    def.rotate          = 1;
    def.collision       = 1;

    camModNormal    = def;
    camModMelee     = def;
    camModRange     = def;
    camModMage      = def;
    camModSwim      = def;
    camModDive      = def;
    camModFall      = def;
    camModDeath     = def;
    camModDialog    = def;
    camModInventory = def;
    camModBack      = def;
    camModBack.best_azimuth = 180.f;
    camModFp        = def;
    camModFp.best_range = 0.f;
    camModFp.min_range  = 0.f;
    camModFp.max_range  = 0.f;
    return;
    }
  constexpr auto program = CameraDefinitionData::stockProgram;
  const auto base = Resources::baseDir();
  const auto section = CameraDefinitionData::section(base,program);
  try {
    cameras = CameraDefinitionData::read(base,program);
    }
  catch(const std::runtime_error& error) {
    throw BaseStore::Error(section.string()+": "+error.what());
    }
  if(cameras.empty())
    throw BaseStore::Error(section.string()+": empty camera catalog");
  if(auto* census = Resources::contentCensus())
    census->replaced("Camera.dat","base/"+section.lexically_relative(base).generic_string());

  camModDialog    = getCam("CAMMODDIALOG");
  camModInventory = getCam("CAMMODINVENTORY");
  camModNormal    = getCam("CAMMODNORMAL");
  camModBack      = getCam("CAMMODLOOKBACK");
  camModFp        = getCam("CAMMODFIRSTPERSON");
  camModDeath     = getCam("CAMMODDEATH");
  camModMelee     = getCam("CAMMODMELEE");
  camModRange     = getCam("CAMMODRANGED");
  camModMage      = getCam("CAMMODMAGIC");
  camModSwim      = getCam("CAMMODSWIM");
  camModDive      = getCam("CAMMODDIVE");
  camModFall      = getCam("CAMMODFALL");

  // dialog presets: unused yet
  std::vector<asset::VCutsceneCamera> cameras;
  try {
    WorldData::ZenFile base;
    if(Resources::loadBaseZen("DialogCams.ZEN","cameras",base)) {
      for(const auto& camera:base.vobs)
        cameras.push_back(*std::dynamic_pointer_cast<asset::VCutsceneCamera>(camera));
      return;
      }
    Log::e("unable to load base dialog cameras");
    }
  catch(...) {
    Log::e("unable to load Zen-file: \"DialogCams.ZEN\"");
    }
  }

const Def::Camera& CameraDefinitions::mobsiCam(std::string_view tag, std::string_view pos) const {
  if(!pos.empty()) {
    string_frm name("CAMMODMOB",tag,'_',pos);
    if(auto* c = find(name))
      return *c;
    }

  string_frm name("CAMMODMOB",tag);
  if(auto* c = find(name))
    return *c;
  if(auto* c = find("CAMMODMOBDEFAULT"))
    return *c;
  return camModNormal;
  }

Def::Camera CameraDefinitions::getCam(std::string_view name) {
  for(auto& i:cameras)
    if(i.first==name)
      return i.second;

  return {};
  }

const Def::Camera* CameraDefinitions::find(std::string_view name) const {
  for(auto& i:cameras)
    if(i.first==name)
      return &i.second;
  return nullptr;
  }
