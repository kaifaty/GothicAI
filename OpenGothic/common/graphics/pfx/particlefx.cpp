#include "particlefx.h"
#include "firehaze.h"
#include "gameservices.h"

#include "utils/parser.h"
#include "resources.h"
#include "utils/string_frm.h"

#include <cctype>

using namespace Tempest;

ParticleFx::ParticleFx(const Material& mat, const asset::VirtualObject& vob) {
  dbgName          = vob.visual->name;
  visTexName       = vob.visual->name;

  ppsValue         = -1;
  lspPartAvg       = 1000;
  dirMode          = ParticleFx::Dir::Dir;
  visTexColorStart = Vec3(255,255,255);
  visTexColorEnd   = Vec3(255,255,255);
  if(auto decal = dynamic_cast<const asset::VisualDecal*>(vob.visual.get())) {
    visSizeStart     = Vec2(2.f*decal->dimension.x,
                            2.f*decal->dimension.y);
    }
  visOrientation   = Orientation::None;

  visMaterial      = mat;

  shpFOR           = Frame::World;

  dirFOR           = Frame::World;
  dirAngleElev     = 90;
  visSizeEndScale  = 1;
  visAlphaStart    = 1;
  visAlphaEnd      = 1;
  visYawAlign      = vob.sprite_camera_facing_mode==asset::SpriteAlignment::YAW;
  visZBias         = vob.bias!=0;

  useEmittersFOR   = true;
  }

ParticleFx::ParticleFx(const Def::ParticleEffect& src, std::string_view name)
  :dbgName(name), visTexName(src.vis_name_s) {
  ppsValue            = std::max(0.f,src.pps_value);
  ppsScaleKeys        = loadArr(src.pps_scale_keys_s);
  ppsIsLooping        = src.pps_is_looping!=0;
  ppsIsSmooth         = src.pps_is_smooth!=0;
  ppsFPS              = src.pps_fps>0 ? src.pps_fps : 1.f;
  ppsCreateEm         = GameServices::inst().loadParticleFx(src.pps_create_em_s);
  ppsCreateEmDelay    = uint64_t(src.pps_create_em_delay);

  shpType             = loadEmitType(src.shp_type_s);
  shpFOR              = loadFrameType(src.shp_for_s);
  shpOffsetVec        = Parser::loadVec3(src.shp_offset_vec_s);
  shpDistribType      = loadDistribType(src.shp_distrib_type_s);
  shpDistribWalkSpeed = src.shp_distrib_walk_speed;
  shpIsVolume         = src.shp_is_volume!=0;
  shpDim              = Parser::loadVec3(src.shp_dim_s);
  shpMesh_S           = src.shp_mesh_s;
  shpMesh             = Resources::loadEmiterMesh(src.shp_mesh_s);
  shpMeshRender       = src.shp_mesh_render_b!=0;
  shpScaleKeys        = loadArr(src.shp_scale_keys_s);
  shpScaleIsLooping   = src.shp_scale_is_looping!=0;
  shpScaleIsSmooth    = src.shp_scale_is_smooth!=0;
  shpScaleFPS         = src.shp_scale_fps;

  dirMode             = loadDirType(src.dir_mode_s);
  dirFOR              = loadFrameType(src.dir_for_s);
  dirModeTargetFOR    = loadFrameType(src.dir_mode_target_for_s);
  dirModeTargetPos    = Parser::loadVec3(src.dir_mode_target_pos_s);
  dirAngleHead        = src.dir_angle_head;
  dirAngleHeadVar     = src.dir_angle_head_var;
  dirAngleElev        = src.dir_angle_elev;
  dirAngleElevVar     = src.dir_angle_elev_var;

  velAvg              = src.vel_avg;
  velVar              = src.vel_var;
  lspPartAvg          = src.lsp_part_avg;
  lspPartVar          = src.lsp_part_var;

  flyGravity          = Parser::loadVec3(src.fly_gravity_s);
  flyCollDet          = src.fly_colldet_b!=0;

  visMaterial         = Material(src);
  visOrientation      = loadOrientation(src.vis_orientation_s);
  visTexIsQuadPoly    = src.vis_tex_is_quadpoly;
  visTexAniFPS        = src.vis_tex_ani_fps;
  visTexAniIsLooping  = src.vis_tex_ani_is_looping;
  visTexColorStart    = Parser::loadVec3(src.vis_tex_color_start_s);
  visTexColorEnd      = Parser::loadVec3(src.vis_tex_color_end_s);
  visSizeStart        = Parser::loadVec2(src.vis_size_start_s);
  visSizeEndScale     = src.vis_size_end_scale;
  visAlphaStart       = src.vis_alpha_start/255.f;
  visAlphaEnd         = src.vis_alpha_end/255.f;

  trlFadeSpeed       = src.trl_fade_speed;
  trlTexture         = loadTexture(src.trl_texture_s);
  trlWidth           = src.trl_width;

  mrkFadeSpeed       = src.mrk_fades_peed;
  mrkTexture         = loadTexture(src.mrkt_exture_s);
  mrkSize            = src.mrk_size;

  flockMode           = src.flock_mode;
  flockStrength       = src.flock_strength;

  useEmittersFOR      = src.use_emitters_for!=0;

  timeStartEnd_S      = src.time_start_end_s;
  m_bIsAmbientPFX     = src.m_bis_ambient_pfx!=0;

  prefferedTime       = calcPrefferedTimeSingle();
  }

ParticleFx::ParticleFx(const ParticleFx& proto, const VisualFx::Key& key)
  :ParticleFx(proto) {
  shpDim              = key.pfx_shpDim.value_or(shpDim);
  shpIsVolume         = key.pfx_shpIsVolumeChg!=0;

  if(key.pfx_shpScaleFPS>0)
    shpScaleFPS       = key.pfx_shpScaleFPS;

  shpDistribWalkSpeed = key.pfx_shpDistribWalkSpeed;
  shpOffsetVec        = key.pfx_shpOffsetVec.value_or(shpOffsetVec);
  if(!key.pfx_shpDistribType_S.empty())
    shpDistribType    = loadDistribType(key.pfx_shpDistribType_S);

  if(!key.pfx_dirMode_S.empty())
    dirMode           = loadDirType(key.pfx_dirMode_S);

  if(!key.pfx_dirFOR_S.empty())
    dirFOR            = loadFrameType(key.pfx_dirFOR_S);

  if(!key.pfx_dirModeTargetFOR_S.empty())
    dirModeTargetFOR  = loadFrameType(key.pfx_dirModeTargetFOR_S);

  if(!key.pfx_dirModeTargetPos_S.empty())
    dirModeTargetPos  = Parser::loadVec3(key.pfx_dirModeTargetPos_S);

  if(key.pfx_velAvg>0)
    velAvg            = key.pfx_velAvg;

  if(key.pfx_lspPartAvg>0)
    lspPartAvg        = key.pfx_lspPartAvg;

  if(key.pfx_visAlphaStart>0)
    visAlphaStart     = key.pfx_visAlphaStart;
  }

bool ParticleFx::isDecal() const {
  return ppsValue<0;
  }

float ParticleFx::taaReactive() const {
  if(isDecal())
    return visMaterial.taaReactive();
  return isPrecipitation(dbgName) ? 0.f : 1.f;
  }

bool ParticleFx::isPrecipitation(std::string_view name) {
  // G2's are MFX_THUNDERSTORM_RAIN and SNOW; MFX_FIRERAIN_* is falling fire, which stays reactive
  std::string up(name);
  for(auto& c:up)
    c = char(std::toupper(static_cast<unsigned char>(c)));
  if(up.find("SNOW")!=std::string::npos)
    return true;
  return up.find("RAIN")!=std::string::npos && up.find("FIRE")==std::string::npos;
  }

bool ParticleFx::hasTrails() const {
  return trlTexture!=nullptr && trlWidth!=0.f && trlFadeSpeed>0;
  }

uint64_t ParticleFx::maxLifetime() const {
  return uint64_t(lspPartAvg+lspPartVar);
  }

uint64_t ParticleFx::effectPrefferedTime() const {
  auto v0   = prefferedTime;
  auto v1   = ppsCreateEm==nullptr ? 0 : ppsCreateEmDelay+ppsCreateEm->effectPrefferedTime();
  auto time = std::max(v0,v1);
  for(const auto* other:with)
    time = std::max(time,other->effectPrefferedTime());

  time = std::max<uint64_t>(1,time); // sleep spell has pfx burst effect with zero life span
  return time;
  }

float ParticleFx::maxPps() const {
  if(ppsValue<0)
    return 1; // permanent particles

  if(ppsScaleKeys.size()==0)
    return ppsValue;

  float v = 0;
  for(auto i:ppsScaleKeys)
    v = std::max(i,v);
  return v*ppsValue;
  }

float ParticleFx::shpScale(uint64_t time) const {
  return fetchScaleKey(time,shpScaleKeys,shpScaleFPS,
                       shpScaleIsSmooth!=0,shpScaleIsLooping!=0);
  }

float ParticleFx::ppsScale(uint64_t time) const {
  float v = fetchScaleKey(time,ppsScaleKeys,ppsFPS,ppsIsSmooth!=0,ppsIsLooping!=0);
  if(v<0)
    return 0.f;
  return v;
  }

std::pair<uint64_t,uint64_t> ParticleFx::keySpan(bool looped, uint64_t born, uint64_t now, uint64_t dt, uint64_t blockTime) const {
  if(!looped || !ppsIsLooping || prefferedTime==0)
    return {blockTime, blockTime+dt};
  // born within the step: its keys start at 0, the step is shorter
  const uint64_t to   = now>born ? now-born : 0;
  const uint64_t from = to>dt ? to-dt : 0;
  // the keys' period is keys*1000 ticks at ppsFPS; prefferedTime is its ceil in ms, so a fractional
  // period drifts a fraction of a ms each cycle and the pulse loses the beat over an hour (issue #1701).
  // Count the phase in exact key ticks, as fetchScaleKey does, modulo the keys' period.
  const uint64_t period = uint64_t(ppsScaleKeys.size())*1000;
  uint64_t base;
  if(float(prefferedTime)==float(ppsScaleKeys.size())*1000.f/ppsFPS) {
    // whole period in ms: the integer path is exact and keeps such an emitter's beat bit for bit
    base = from/prefferedTime*prefferedTime;
    }
  else {
    const uint64_t ticks     = uint64_t(ppsFPS*float(from));
    const uint64_t baseTicks = ticks/period*period;
    base = std::min(from, uint64_t(double(baseTicks)/ppsFPS));
    }
  return {from-base, to-base};
  }

uint64_t ParticleFx::calcPrefferedTimeSingle() const {
  uint64_t ret = calcPrefferedTimeSingle(ppsScaleKeys,ppsFPS);
  //ret = std::max<uint64_t>(1,ret);
  return ret;
  }

uint64_t ParticleFx::calcPrefferedTimeSingle(const KeyList& k, float fps) {
  if(k.size()==0 || fps<=0.f)
    return 0;

  float raw = float(k.size())*1000.f/fps;
  if(raw>float(std::numeric_limits<uint32_t>::max()))
    return 0;

  auto  sec = std::max<uint64_t>(1,uint64_t(std::ceil(raw)));
  return sec;
  }

const Tempest::Texture2d* ParticleFx::loadTexture(std::string_view src) {
  // a trail and a mark find an own texture of the content as the sprite does (Material)
  auto view = Resources::loadMaterialAlbedo(src);
  if(view==nullptr)
    view = &Resources::fallbackBlack();
  return view;
  }

ParticleFx::KeyList ParticleFx::loadArr(std::string_view vsrc) {
  string_frm src(vsrc);
  std::vector<float> v;

  const char* str  = src.c_str();
  while(true) {
    char* next=nullptr;
    float f = std::strtof(str,&next);
    if(str==next) {
      return v;
      }
    v.push_back(f);
    str = next;
    }
  }

ParticleFx::EmitterType ParticleFx::loadEmitType(std::string_view src) {
  if(src=="POINT")
    return EmitterType::Point;
  if(src=="LINE")
    return EmitterType::Line;
  if(src=="BOX")
    return EmitterType::Box;
  if(src=="CIRCLE")
    return EmitterType::Circle;
  if(src=="SPHERE")
    return EmitterType::Sphere;
  if(src=="MESH")
    return EmitterType::Mesh;
  return EmitterType::Point;
  }

ParticleFx::Frame ParticleFx::loadFrameType(std::string_view src) {
  if(src=="OBJECT")
    return Frame::Object;
  if(src=="object")
    return Frame::Node; // look like "object"(low case) is not valid token - should be interpreted differently
  if(src=="WORLD")
    return Frame::World;
  return Frame::World;
  }

ParticleFx::Distribution ParticleFx::loadDistribType(std::string_view src) {
  if(src=="RAND" || src=="RANDOM")
    return Distribution::Rand;
  if(src=="DIR")
    return Distribution::Dir;
  if(src=="UNIFORM")
    return Distribution::Uniform;
  if(src=="WALK" || src=="WALKW")
    return Distribution::Walk;
  return Distribution::Rand;
  }

ParticleFx::Dir ParticleFx::loadDirType(std::string_view src) {
  if(src=="RAND")
    return Dir::Rand;
  if(src=="DIR")
    return Dir::Dir;
  if(src=="TARGET")
    return Dir::Target;
  return Dir::Rand;
  }

ParticleFx::Orientation ParticleFx::loadOrientation(std::string_view src) {
  if(src=="NONE")
    return Orientation::None;
  if(src=="VELO")
    return Orientation::Velocity;
  if(src=="VELO3D")
    return Orientation::Velocity3d;
  return Orientation::None;
  }

float ParticleFx::fetchScaleKey(uint64_t time, const KeyList& keys, float fps, bool smooth, bool loop) const {
  if(keys.size()==0)
    return 1.f;

  uint64_t timeScaled = uint64_t(fps*float(time));
  size_t   at         = size_t(timeScaled/1000);
  float    alpha      = float(timeScaled%1000)/1000.f;

  size_t frameA = 0, frameB = 0;
  if(loop) {
    frameA = (at  )%keys.size();
    frameB = (at+1)%keys.size();
    } else {
    frameA = std::min(at,  keys.size()-1);
    frameB = std::min(at+1,keys.size()-1);
    }
  float k0 = keys[frameA];
  float k1 = keys[frameB];
  if(smooth)
    return k0+alpha*(k1-k0);
  if(alpha<0.5)
    return k0; else
    return k1;
  }

std::unique_ptr<ParticleFx> ParticleFx::makeAutoHaze(bool large) {
  auto fx = std::unique_ptr<ParticleFx>(new ParticleFx());
  fx->dbgName             = std::string(large ? FireHaze::AutoHazeLargeName : FireHaze::AutoHazeSmallName);
  fx->ppsValue            = large ? 5.5f : 4.5f;
  fx->ppsIsLooping        = true;
  fx->shpType             = EmitterType::Circle;
  fx->shpFOR              = Frame::World;
  fx->shpDim              = large ? Vec3(22.f, 0.f, 22.f) : Vec3(8.f, 0.f, 8.f);
  fx->dirMode             = Dir::Dir;
  fx->dirFOR              = Frame::World;
  fx->dirAngleElev        = 90.f;
  fx->dirAngleElevVar     = 12.f;
  fx->dirAngleHeadVar     = 180.f;
  fx->velAvg              = 0.085f;
  fx->velVar              = 0.02f;
  fx->lspPartAvg          = large ? 1550.f : 1100.f;
  fx->lspPartVar          = large ? 300.f : 200.f;
  fx->visMaterial.tex     = &Resources::fallbackTexture();
  fx->visMaterial.alpha   = Material::Ghost;
  fx->visOrientation      = Orientation::None;
  fx->visTexIsQuadPoly    = true;
  fx->visTexColorStart    = Vec3(255.f, 255.f, 255.f);
  fx->visTexColorEnd      = Vec3(255.f, 255.f, 255.f);
  fx->visSizeStart        = large ? Vec2(64.f, 64.f) : Vec2(32.f, 32.f);
  fx->visSizeEndScale     = 1.5f;
  fx->visAlphaStart       = 235.f;
  fx->visAlphaEnd         = 0.f;
  fx->hazeShift           = large ? 2.9f : 2.1f;
  fx->hazeCell            = large ? 5.0f : 4.2f;
  fx->motion.curlStrength = 0.5f * 1e-4f;
  fx->motion.curlWave     = 2.f * 3.14159265f * 0.8f / 100.f;
  fx->motion.curlDrift    = 0.25f * 0.1f;
  fx->motion.drag         = 0.3f * 1e-3f;
  fx->wind                = 0.30f;
  fx->useEmittersFOR      = false;
  return fx;
  }
