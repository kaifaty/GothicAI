#include "sceneglobals.h"
#include "resources.h"
#include "graphics/foliagetree.h"
#include "graphics/foliagefront.h"
#include "graphics/contactao.h"
#include "graphics/grass/grassdiag.h"
#include "graphics/grass/grassgrounddiag.h"
#include "graphics/grasscontact.h"
#include "graphics/hizoccluders.h"
#include "graphics/lampcontact.h"
#include "graphics/specularaa.h"
#include "physics/worldwind.h"
#include "settings.h"

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <string_view>

#include "graphics/shaders.h"
#include "graphics/globalsopt.h"
#include "graphics/sky/sky.h"
#include "worldview.h"

static uint32_t nextPot(uint32_t x) {
  x--;
  x |= x >> 1;
  x |= x >> 2;
  x |= x >> 4;
  x |= x >> 8;
  x |= x >> 16;
  x++;
  return x;
  }

SceneGlobals::SceneGlobals()
  : sceneColor(&Resources::fallbackBlack()),
    sceneDepth(&Resources::fallbackBlack()),
    sceneHaze(&Resources::fallbackBlack()),
    zbuffer(&Resources::fallbackBlack()),
    gbufDiffuse(&Resources::fallbackBlack()),
    gbufNormals(&Resources::fallbackBlack()),
    hiZ(&Resources::fallbackTexture()),
    fogLut(&Resources::fallbackImage3d()),
    fogLutMs(&Resources::fallbackImage3d()),
    fogOcclusion(&Resources::fallbackImage()),
    irradianceLut(&Resources::fallbackIrradiance()) {
  auto& device = Resources::device();

  uboGlobalCpu.sunDir=Tempest::Vec3::normalize({1,1,-1});
  uboGlobalCpu.viewProject.identity();
  uboGlobalCpu.viewProjectInv.identity();
  for(auto& s:uboGlobalCpu.viewShadow)
    s.identity();

  for(auto& i:shadowMap)
    i = &Resources::fallbackBlack();

  vsmPageData = nullptr;
  vsmPageTbl  = nullptr;
  vsmPageHiZ  = nullptr;
  vsmDbg      = device.image2d(Tempest::TextureFormat::R32U, 64, 64);

  const uint32_t noBorder[4] = {};
  grassBorderNone    = device.ssbo(noBorder,sizeof(noBorder));
  landscapeSeamsNone = device.ssbo(noBorder,sizeof(noBorder));
  const int32_t noOptics[4] = {}; // WaterOptics::Header
  waterOptics = device.ssbo(noOptics,sizeof(noOptics));

  for(uint8_t lay=0; lay<V_Count; ++lay) {
    uboGlobal[lay] = device.ssbo(nullptr,sizeof(UboGlobal));
    }

  for(uint8_t fId=0; fId<Resources::MaxFramesInFlight; ++fId)
    for(uint8_t lay=0; lay<V_Count; ++lay) {
      uboGlobalPf[fId][lay] = device.ubo(UboGlobal());
      }
  }

SceneGlobals::~SceneGlobals() {
  }

bool SceneGlobals::isShadowView(VisCamera v) {
  switch (v) {
    case V_Shadow0:
    case V_Shadow1:
    case V_Vsm:
      return true;
    case V_Main:
    case V_HiZ:
    case V_Count:
      return false;
    }
  return false;
  }

void SceneGlobals::setJitter(const Tempest::Matrix4x4* j) {
  jitterEnabled = (j!=nullptr);
  if(j!=nullptr)
    jitter = *j;
  }

Tempest::Matrix4x4 SceneGlobals::jittered(const Tempest::Matrix4x4& p) const {
  if(!jitterEnabled)
    return p;
  auto m = jitter;
  m.mul(p);
  return m;
  }

void SceneGlobals::setViewProject(const Tempest::Matrix4x4& v, const Tempest::Matrix4x4& pSrc,
                                  float zNear, float zFar,
                                  const Tempest::Matrix4x4* sh) {
  // everything that rasterizes or restores a position from the depth sees the jittered projection;
  // the particles' orientation below keeps the unjittered one
  const auto p = jittered(pSrc);
  view = v;
  proj = p;

  auto vp = p;
  vp.mul(v);

  uboGlobalCpu.view           = v;
  uboGlobalCpu.project        = p;
  uboGlobalCpu.projectInv     = p;
  uboGlobalCpu.projectInv.inverse();
  uboGlobalCpu.viewProject    = vp;
  uboGlobalCpu.viewProjectInv = vp;
  uboGlobalCpu.viewProjectInv.inverse();
  for(size_t i=0; i<Resources::ShadowLayers; ++i)
    uboGlobalCpu.viewShadow[i] = sh[i];

  uboGlobalCpu.clipInfo.x = zNear*zFar;
  uboGlobalCpu.clipInfo.y = zNear-zFar;
  uboGlobalCpu.clipInfo.z = zFar;
  znear                   = zNear;

  uboGlobalCpu.camPos = Tempest::Vec3(0);
  auto viewInv = uboGlobalCpu.view;
  viewInv.inverse();
  viewInv.project(uboGlobalCpu.camPos);

  Tempest::Vec3 min = {0,0.75,0}, max = {0, 0.75f, 0.9f};
  auto inv = uboGlobalCpu.viewShadow[0]; inv.inverse();
  inv.project(min);
  inv.project(max);

  uboGlobalCpu.viewShadow[1].project(min);
  uboGlobalCpu.viewShadow[1].project(max);
  uboGlobalCpu.closeupShadowSlice = Tempest::Vec2(min.z,max.z);

  if(shadowMap[0]==nullptr || shadowMap[0]->size()==Tempest::Size(1))
    uboGlobalCpu.closeupShadowSlice = Tempest::Vec2(-65000);

  auto pfx = pSrc;
  pfx.mul(v);
  uboGlobalCpu.pfxLeft  = Tempest::Vec3::normalize({pfx.at(0,0), pfx.at(1,0), pfx.at(2,0)});
  uboGlobalCpu.pfxTop   = Tempest::Vec3::normalize({pfx.at(0,1), pfx.at(1,1), pfx.at(2,1)});
  uboGlobalCpu.pfxDepth = Tempest::Vec3::normalize({pfx.at(0,2), pfx.at(1,2), pfx.at(2,2)});
  }

void SceneGlobals::setViewLwc(const Tempest::Matrix4x4& view, const Tempest::Matrix4x4& proj, const Tempest::Matrix4x4* sh) {
  viewLwc = view;

  auto m = jittered(proj);
  m.mul(viewLwc);
  m.inverse();
  uboGlobalCpu.viewProjectLwcInv = m;
  for(size_t i=0; i<Resources::ShadowLayers; ++i)
    uboGlobalCpu.viewShadowLwc[i] = sh[i];
  }

void SceneGlobals::setViewVsm(const Tempest::Matrix4x4& view, const Tempest::Matrix4x4& viewLwc, Tempest::Point pageOrigin, float depthAnchor) {
  sunDepthAnchor = depthAnchor;
  static_assert(sizeof(Tempest::Point)==8, "std140: ivec2 is 8 bytes");
  static_assert(offsetof(UboGlobal, viewFlags2)==offsetof(UboGlobal, grassGroundParts)+4,
                "std140: viewFlags2 occupies the 4-byte slot between grassGroundParts and vsmPageOrigin");
  static_assert(offsetof(UboGlobal, vsmPageOrigin)==offsetof(UboGlobal, grassGroundParts)+8,
                "std140: vsmPageOrigin shares the trailing 16-byte slot with grassGroundParts");
  uboGlobalCpu.viewVirtualShadow    = view;
  uboGlobalCpu.viewVirtualShadowLwc = viewLwc;
  uboGlobalCpu.vsmPageOrigin        = pageOrigin;

  auto vsmMat = uboGlobalCpu.viewVirtualShadowLwc;
  vsmMat.mul(uboGlobalCpu.viewProjectLwcInv);

  //shPos += scene.viewVirtualShadowLwc * (scene.viewProjectLwcInv * vec4(off,0,0));
  auto s = uboGlobalCpu.screenResInv*Tempest::Vec2(2);
  uboGlobalCpu.vsmDdx = Tempest::Vec4(s.x,    0, 0,0);
  uboGlobalCpu.vsmDdy = Tempest::Vec4(   0, s.y, 0,0);
  vsmMat.project(uboGlobalCpu.vsmDdx);
  vsmMat.project(uboGlobalCpu.vsmDdy);

  uboGlobalCpu.viewProject2VirtualShadow = vsmMat;
  }

void SceneGlobals::setSky(const Sky& s) {
  uboGlobalCpu.sunDir        = s.sunLight().dir();
  uboGlobalCpu.lightCl       = s.sunLight().color();
  uboGlobalCpu.GSunIntensity = s.sunIntensity();
  uboGlobalCpu.lightAmb      = s.ambientLight();
  uboGlobalCpu.cloudsDir[0]  = s.cloudsOffset(0, tickCount);
  uboGlobalCpu.cloudsDir[1]  = s.cloudsOffset(1, tickCount);
  uboGlobalCpu.isNight       = s.isNight();
  uboGlobalCpu.dayHour       = s.dayHour();
  uboGlobalCpu.exposure      = 1;
  }

void SceneGlobals::setWorld(const WorldView &wview) {
  float minY  = wview.bbox().first.y;
  Tempest::Vec3 plPos = Tempest::Vec3(0,0,0);
  uboGlobalCpu.viewProjectInv.project(plPos);
  uboGlobalCpu.plPosY = plPos.y/100.f; //meters
  // NOTE: minZ is garbage in KoM
  uboGlobalCpu.plPosY += (-minY)/100.f;
  uboGlobalCpu.plPosY  = std::clamp(uboGlobalCpu.plPosY, 0.f, 1000.f);
  }

void SceneGlobals::setMipBias(float bias) {
  uboGlobalCpu.mipBias      = bias;
  uboGlobalCpu.mipGradScale = std::exp2(bias);
  }

void SceneGlobals::setTaaFrame(bool taa, bool lampTaa, uint32_t frame) {
  uboGlobalCpu.taaActive = (taa && lampTaa) ? 1 : 0;
  uboGlobalCpu.taaFrame  = taa ? frame : 0;
  // JIVAT_HAIR_DEBUG=1: hair shows the direction of its strands as a colour (the acceptance of the direction)
  static const bool hairDebug = []{ const char* e = std::getenv("JIVAT_HAIR_DEBUG"); return e!=nullptr && e[0]=='1'; }();
  static const bool hizPrecise = [] {
    const char* env = std::getenv("JIVAT_HIZ_PRECISE");
    const bool set = env!=nullptr && *env!='\0';
    const bool on = set ? std::string_view(env)!="0" : ::Settings::getI("INTERNAL","hizPrecise")!=0;
    Tempest::Log::i("render: precise HiZ = ", on ? "1" : "0", set ? " by JIVAT_HIZ_PRECISE" : " by [INTERNAL] hizPrecise");
    return on;
    }();
  uboGlobalCpu.viewFlags = (taa ? VF_TAA : 0) | (hairDebug ? VF_HAIR_DEBUG : 0) | (LampContact::enabled() ? VF_LAMP_CONTACT : 0) |
                           (ContactAo::enabled() ? VF_CONTACT_AO : 0) | (grassDrawn && GrassContact::enabled() ? VF_GRASS_CONTACT : 0) |
                           (CrownLight::mode()==CrownLight::Mask ? VF_CROWN_MASK : 0) |
                           (HiZOccluders::skipCrowns() ? VF_HIZ_NO_CANOPY : 0) | (hizPrecise ? VF_HIZ_PRECISE : 0) |
                           (SpecularAa::enabled() ? VF_SPECULAR_AA : 0);
  }

void SceneGlobals::setMotion(bool enabled, const Tempest::Matrix4x4& reprojectClip,
                             const Tempest::Matrix4x4& viewProjectPrev) {
  static_assert(offsetof(UboGlobal, reprojectClip)%16==0, "std140: a mat4 starts at 16 bytes");
  uboGlobalCpu.motionVectors   = enabled ? 1 : 0;
  uboGlobalCpu.reprojectClip   = reprojectClip;
  uboGlobalCpu.viewProjectPrev = viewProjectPrev;
  }

void SceneGlobals::setTaaReactiveLref(float lref) {
  uboGlobalCpu.reactiveLrefInv = 1.f/lref;
  }

void SceneGlobals::setVsmLampNear(float cm) {
  uboGlobalCpu.vsmLampNear = cm;
  }

void SceneGlobals::setLampNearKnee(float knee) {
  uboGlobalCpu.lampNearKnee = knee;
  }

void SceneGlobals::setHouses(const std::vector<HouseLights::House>& houses) {
  const size_t count = std::min(houses.size(), HouseLights::MaxHouses);
  uboGlobalCpu.houseCount = uint32_t(count);
  for(size_t i=0; i<count; ++i) {
    float v[12] = {};
    HouseLights::pack(houses[i],v);
    for(size_t k=0; k<3; ++k)
      uboGlobalCpu.house[i*3+k] = Tempest::Vec4(v[k*4], v[k*4+1], v[k*4+2], v[k*4+3]);
    }
  }

void SceneGlobals::setWetZones(const std::vector<WetZones::Zone>& zones) {
  const size_t count = std::min(zones.size(), WetZones::MaxZones);
  uboGlobalCpu.wetZoneCount = uint32_t(count);
  for(size_t i=0; i<count; ++i) {
    float v[8] = {};
    WetZones::pack(zones[i], v);
    uboGlobalCpu.wetZone[i*2+0] = Tempest::Vec4(v[0], v[1], v[2], v[3]);
    uboGlobalCpu.wetZone[i*2+1] = Tempest::Vec4(v[4], v[5], v[6], v[7]);
    }
  }

void SceneGlobals::setFoliageActors(const Tempest::Vec4* actors, uint32_t count) {
  const uint32_t n = (actors!=nullptr && FoliageActors::enabled())
                     ? std::min<uint32_t>(count, uint32_t(FoliageActors::MaxActors)) : 0u;
  stagedFoliageActorCount = n;
  for(uint32_t i=0; i<n; ++i)
    stagedFoliageActors[i] = actors[i];
  }

void SceneGlobals::setVsmLampSides(uint32_t sides) {
  uboGlobalCpu.vsmLampSides = sides;
  }

void SceneGlobals::setVsmStudy(uint32_t bits) {
  uboGlobalCpu.vsmStudy = bits;
  }

void SceneGlobals::setReflectionsFlags(bool probeSpecular, bool surfaceRefl) {
  uboGlobalCpu.viewFlags &= ~(VF_PROBE_SPECULAR | VF_SURFACE_REFL);
  if(probeSpecular)
    uboGlobalCpu.viewFlags |= VF_PROBE_SPECULAR;
  if(surfaceRefl)
    uboGlobalCpu.viewFlags |= VF_SURFACE_REFL;
  }

void SceneGlobals::setSkinSss(bool enabled) {
  if(enabled)
    uboGlobalCpu.viewFlags2 |=  VF2_SKIN_SSS;
  else
    uboGlobalCpu.viewFlags2 &= ~VF2_SKIN_SSS;
  }

void SceneGlobals::setParallax(bool enabled, float scaleMul) {
  static_assert(offsetof(UboGlobal, pomParams)%16==0, "std140: vec4 pomParams starts at 16 bytes");
  if(enabled)
    uboGlobalCpu.viewFlags2 |=  VF2_PARALLAX;
  else
    uboGlobalCpu.viewFlags2 &= ~VF2_PARALLAX;
  uboGlobalCpu.pomParams.x = std::clamp(scaleMul, 0.f, 4.f);
  }

void SceneGlobals::setWaterShore(bool enabled) {
  if(enabled)
    uboGlobalCpu.viewFlags2 |=  VF2_WATER_SHORE;
  else
    uboGlobalCpu.viewFlags2 &= ~VF2_WATER_SHORE;
  }

void SceneGlobals::setLandscapeBlend(bool seamEnabled, bool cliffEnabled) {
  if(seamEnabled)
    uboGlobalCpu.viewFlags2 |=  VF2_LANDSCAPE_BLEND;
  else
    uboGlobalCpu.viewFlags2 &= ~VF2_LANDSCAPE_BLEND;
  if(cliffEnabled)
    uboGlobalCpu.viewFlags2 |=  VF2_LANDSCAPE_CLIFF;
  else
    uboGlobalCpu.viewFlags2 &= ~VF2_LANDSCAPE_CLIFF;
  }

void SceneGlobals::setFoliageAuto(bool enabled) {
  if(enabled)
    uboGlobalCpu.viewFlags2 |=  VF2_FOLIAGE_AUTO;
  else
    uboGlobalCpu.viewFlags2 &= ~VF2_FOLIAGE_AUTO;
  }

void SceneGlobals::setWindowAuto(bool enabled) {
  if(enabled)
    uboGlobalCpu.viewFlags2 |=  VF2_WINDOW_AUTO;
  else
    uboGlobalCpu.viewFlags2 &= ~VF2_WINDOW_AUTO;
  }

void SceneGlobals::setHearthFire(bool enabled) {
  if(enabled)
    uboGlobalCpu.viewFlags2 |=  VF2_HEARTH_FIRE;
  else
    uboGlobalCpu.viewFlags2 &= ~VF2_HEARTH_FIRE;
  }

void SceneGlobals::setWaterfalls(bool enabled,
                                 const std::array<Tempest::Vec4, 4>& plunges,
                                 const std::array<Tempest::Vec4, 4>& plungeDirs) {
  static_assert(offsetof(UboGlobal, waterfallPlunge)==offsetof(UboGlobal, grassBenderPrev)+16,
                "std140: vec4 waterfallPlunge[4] follows grassBenderPrev at 16-byte alignment");
  static_assert(offsetof(UboGlobal, waterfallPlungeDir)==offsetof(UboGlobal, waterfallPlunge)+64,
                "std140: vec4 waterfallPlungeDir[4] follows waterfallPlunge at 16-byte alignment");
  if(enabled)
    uboGlobalCpu.viewFlags2 |=  VF2_WATERFALLS;
  else
    uboGlobalCpu.viewFlags2 &= ~VF2_WATERFALLS;
  for(size_t i = 0; i < 4; ++i) {
    uboGlobalCpu.waterfallPlunge[i]    = enabled ? plunges[i]    : Tempest::Vec4{};
    uboGlobalCpu.waterfallPlungeDir[i] = enabled ? plungeDirs[i] : Tempest::Vec4{};
    }
  }

void SceneGlobals::setClouds(const Tempest::Vec4& params, const Tempest::Vec4& wind) {
  static_assert(offsetof(UboGlobal, cloudParams)==offsetof(UboGlobal, pomParams)+16,
                "std140: vec4 cloudParams follows pomParams at 16-byte alignment");
  static_assert(offsetof(UboGlobal, cloudWind)==offsetof(UboGlobal, cloudParams)+16,
                "std140: vec4 cloudWind follows cloudParams at 16-byte alignment");
  uboGlobalCpu.cloudParams = params;
  uboGlobalCpu.cloudWind   = wind;
  }

void SceneGlobals::setGrassBender(const Tempest::Vec3& pos, float radiusCm) {
  static_assert(offsetof(UboGlobal, grassBender)==offsetof(UboGlobal, cloudWind)+16,
                "std140: vec4 grassBender follows cloudWind at 16-byte alignment");
  static_assert(offsetof(UboGlobal, grassBenderPrev)==offsetof(UboGlobal, grassBender)+16,
                "std140: vec4 grassBenderPrev follows grassBender at 16-byte alignment");
  const Tempest::Vec4 next(pos.x, pos.y, pos.z, radiusCm);
  const float dx = pos.x - uboGlobalCpu.grassBender.x;
  const float dy = pos.y - uboGlobalCpu.grassBender.y;
  const float dz = pos.z - uboGlobalCpu.grassBender.z;
  const bool continuous = grassBenderValid && radiusCm>0.f && uboGlobalCpu.grassBender.w>0.f &&
                          (dx*dx + dy*dy + dz*dz) < (400.f*400.f);
  uboGlobalCpu.grassBenderPrev = continuous ? uboGlobalCpu.grassBender : next;
  uboGlobalCpu.grassBender     = next;
  grassBenderValid             = (radiusCm > 0.f);
  }

void SceneGlobals::setEnvField(const Tempest::Vec4& params, const Tempest::Texture2d* tex) {
  static_assert(offsetof(UboGlobal, envField)==offsetof(UboGlobal, waterfallPlungeDir)+64,
                "std140: vec4 envField follows waterfallPlungeDir at 16-byte alignment");
  uboGlobalCpu.envField = params;
  envFieldTex           = tex;
  }

void SceneGlobals::setRiverFlow(bool enabled,
                                const Tempest::Vec4& flowParams, const Tempest::Texture2d* flowTex,
                                const Tempest::Vec4& simParams,  const Tempest::StorageImage* simTex) {
  static_assert(offsetof(UboGlobal, riverFlow)==offsetof(UboGlobal, worldWindPrev)+16,
                "std140: vec4 riverFlow follows worldWindPrev at 16-byte alignment");
  static_assert(offsetof(UboGlobal, riverSim)==offsetof(UboGlobal, riverFlow)+16,
                "std140: vec4 riverSim follows riverFlow at 16-byte alignment");
  if(enabled)
    uboGlobalCpu.viewFlags2 |=  VF2_RIVER_FLOW;
  else
    uboGlobalCpu.viewFlags2 &= ~VF2_RIVER_FLOW;
  uboGlobalCpu.riverFlow = enabled ? flowParams : Tempest::Vec4{};
  uboGlobalCpu.riverSim  = enabled ? simParams  : Tempest::Vec4{};
  riverFlowTex           = enabled ? flowTex    : nullptr;
  riverSimTex            = enabled ? simTex     : nullptr;
  }

void SceneGlobals::setWaterSurface(const Tempest::Vec4& params, const Tempest::StorageImage* surface,
                                   const Tempest::StorageImage* flow) {
  static_assert(offsetof(UboGlobal, waterSurface)==offsetof(UboGlobal, wetZone)+32*WetZones::MaxZones,
                "std140: vec4 waterSurface follows wetZone");
  uboGlobalCpu.waterSurface = surface!=nullptr ? params : Tempest::Vec4{};
  waterSurfaceTex           = surface;
  waterFlowTex              = flow;
  }

void SceneGlobals::setWaterRain(const WaterRain& rain) {
  static_assert(offsetof(UboGlobal, waterRain)==offsetof(UboGlobal, waterSurface)+16 &&
                offsetof(UboGlobal, waterRoof)==offsetof(UboGlobal, waterRain)+16 && sizeof(UboGlobal::waterRoof)==32*16,
                "std140: vec4 waterRain and uvec4 waterRoof[32] follow waterSurface");
  uboGlobalCpu.waterRain = Tempest::Vec4(rain.strength(), 0.f, float(rain.cornerX()), float(rain.cornerZ()));
  uboGlobalCpu.waterRoof = rain.roof();
  }

void SceneGlobals::setGrassBendGrid(const Tempest::Vec4& curGrid,  const Tempest::StorageImage* curTex,
                                    const Tempest::Vec4& prevGrid, const Tempest::StorageImage* prevTex) {
  static_assert(offsetof(UboGlobal, grassBendGrid)==offsetof(UboGlobal, riverSim)+16,
                "std140: vec4 grassBendGrid follows riverSim at 16-byte alignment");
  static_assert(offsetof(UboGlobal, grassBendGridPrev)==offsetof(UboGlobal, grassBendGrid)+16,
                "std140: vec4 grassBendGridPrev follows grassBendGrid at 16-byte alignment");
  uboGlobalCpu.grassBendGrid     = curGrid;
  uboGlobalCpu.grassBendGridPrev = prevGrid;
  grassBendTex                   = curTex;
  grassBendPrevTex               = prevTex;
  }

void SceneGlobals::setAquaticFlora(bool enabled) {
  if(enabled)
    uboGlobalCpu.viewFlags2 |=  VF2_AQUATIC_FLORA;
  else
    uboGlobalCpu.viewFlags2 &= ~VF2_AQUATIC_FLORA;
  }

void SceneGlobals::setUnderWater(bool w) {
  uboGlobalCpu.underWater = w ? 1 : 0;
  }

void SceneGlobals::setTime(uint64_t time) {
  tickCount                = time;
  // Use the same wave and texture animation phase in paired coverage masks.
  const auto materialTick  = landscapeMask ? 0 : time;
  uboGlobalCpu.waveAnim    = 2.f*float(M_PI)*float(materialTick%3000)/3000.f;
  uboGlobalCpu.tickCount32 = uint32_t(materialTick);

  // Living foliage: the wind of this tick, and the one the previous frame was drawn with for the motion vectors.
  // A frame at the same tick (a pause) gets both alike; so does the first frame and one after a jump of the clock
  static_assert(offsetof(UboGlobal, foliageWind)%16==0, "std140: a vec4 starts at 16 bytes");
  const auto wind = FoliageWind::scene(tickCount, windPeriod, zWindEnabled, windScale, legacyWind);
  const bool next = foliageTick!=uint64_t(-1) && time>=foliageTick && time-foliageTick<1000;
  uboGlobalCpu.foliageWindPrev  = next ? uboGlobalCpu.foliageWind  : wind.wind;
  uboGlobalCpu.foliagePhasePrev = next ? uboGlobalCpu.foliagePhase : wind.phase;
  uboGlobalCpu.foliageSwingPrev = next ? uboGlobalCpu.foliageSwing : wind.swing;
  uboGlobalCpu.foliageWind      = wind.wind;
  uboGlobalCpu.foliagePhase     = wind.phase;
  uboGlobalCpu.foliageSwing     = wind.swing;
  // the front of the gust: its two phases at z=0 of this frame and of the previous one
  const auto front = FoliageFront::make(tickCount, windPeriod, zWindEnabled, windScale, legacyWind);
  const bool ran   = next && uboGlobalCpu.foliageFrontK.w>0.f;
  treeFrontKPrev   = next ? uboGlobalCpu.foliageFrontK : front.k;
  uboGlobalCpu.foliageFront  = Tempest::Vec4(front.phase.x, front.phase.y,
                                             ran ? uboGlobalCpu.foliageFront.x : front.phase.x,
                                             ran ? uboGlobalCpu.foliageFront.y : front.phase.y);
  uboGlobalCpu.foliageFrontK = front.k;
  static_assert(offsetof(UboGlobal, worldWind)==offsetof(UboGlobal, envField)+16,
                "std140: vec4 worldWind follows envField at 16-byte alignment");
  static_assert(offsetof(UboGlobal, worldWindPrev)==offsetof(UboGlobal, worldWind)+16,
                "std140: vec4 worldWindPrev follows worldWind at 16-byte alignment");
  const auto ww = WorldWind::frameParams(tickCount, windPeriod, zWindEnabled, windScale, legacyWind);
  const Tempest::Vec4 wwVec(ww.direction.x, ww.direction.y, ww.basePhase, ww.active ? 1.f : 0.f);
  uboGlobalCpu.worldWindPrev = next ? uboGlobalCpu.worldWind : wwVec;
  uboGlobalCpu.worldWind     = wwVec;
  static_assert(offsetof(UboGlobal, foliageActorCount)==offsetof(UboGlobal, grassBendGridPrev)+16,
                "std140: foliageActorCount follows grassBendGridPrev at 16-byte alignment");
  static_assert(offsetof(UboGlobal, foliageActors)==offsetof(UboGlobal, foliageActorCount)+16,
                "std140: vec4 foliageActors starts at 16 bytes after actor header");
  if(next && time!=foliageTick) {
    uboGlobalCpu.foliageActorPrevCount = uboGlobalCpu.foliageActorCount;
    for(uint32_t i=0; i<uboGlobalCpu.foliageActorCount; ++i)
      uboGlobalCpu.foliageActorsPrev[i] = uboGlobalCpu.foliageActors[i];
    } else {
    uboGlobalCpu.foliageActorPrevCount = stagedFoliageActorCount;
    for(uint32_t i=0; i<stagedFoliageActorCount; ++i)
      uboGlobalCpu.foliageActorsPrev[i] = stagedFoliageActors[i];
    }
  uboGlobalCpu.foliageActorCount = stagedFoliageActorCount;
  for(uint32_t i=0; i<stagedFoliageActorCount; ++i)
    uboGlobalCpu.foliageActors[i] = stagedFoliageActors[i];
  foliageTick                   = time;
  }

void SceneGlobals::commitUbo(uint8_t fId) {
  // the tree's wind fades by its size in the main view's pixels, in the shadow views as well (graphics/treewindfade.h)
  // Forest59 probe. Bit 0 selects rig and sector detail, bit 1 cached sun updates.
  static const int windLod = Settings::has("INTERNAL","forestWindLod") ?
      Settings::getI("INTERNAL","forestWindLod") : 0;
  uboGlobalCpu.foliageFade = Tempest::Vec4(TreeWindFade::enabled() ? FoliageTree::fadeScale(proj.at(1,1), uboGlobalCpu.screenRes.y) : 0.f,
                                           float(windLod), treeFrontKPrev.z, treeFrontKPrev.w);
  treeViewPrev = treeView;
  const auto eye = uboGlobalCpu.camPos;
  treeView.eyeFade = {eye.x, eye.y, eye.z, uboGlobalCpu.foliageFade.x};
  // TAA jitter changes the projection offset only. The sun uses orthogonal rows (VsmSunGrid).
  const auto res = uboGlobalCpu.screenRes;
  treeView.focalPx = std::max(FoliageTree::fadeScale(proj.at(0,0), res.x), FoliageTree::fadeScale(proj.at(1,1), res.y));
  const auto& sun = uboGlobalCpu.viewVirtualShadow;
  treeView.sunX = {sun.at(0,0),sun.at(1,0),sun.at(2,0),sun.at(3,0)};
  treeView.sunY = {sun.at(0,1),sun.at(1,1),sun.at(2,1),sun.at(3,1)};
  treeView.sunScale = std::max(std::hypot(sun.at(0,0), sun.at(1,0), sun.at(2,0)),
                               std::hypot(sun.at(0,1), sun.at(1,1), sun.at(2,1)));
  uboGlobalCpu.viewFlags = (uboGlobalCpu.viewFlags & ~Grass::PartViewMask) | (Grass::benchPartsOff() & Grass::PartViewMask);
  uboGlobalCpu.grassGroundParts = Grass::benchGroundPartsOff();
  for(size_t i=0; i<V_Count; ++i) {
    const auto ubo = makeViewUbo(VisCamera(i));
    uboGlobalPf[fId][i].update(&ubo);
    }
  }

SceneGlobals::UboGlobal SceneGlobals::makeViewUbo(VisCamera v) const {
  auto ubo = uboGlobalCpu;
  const bool shadow = isShadowView(v);
  if(V_Shadow0<=v && v<=V_ShadowLast)
    ubo.viewProject = uboGlobalCpu.viewShadow[v-V_Shadow0];
  if(v==V_Vsm)
    ubo.viewProject = uboGlobalCpu.viewVirtualShadow;
  if(shadow) {
    ubo.mipBias      = 0;
    ubo.mipGradScale = 1;
    }
  if(v!=V_Main)
    ubo.motionVectors = 0;
  ubo.viewFlags = (uboGlobalCpu.viewFlags & ~VF_HIZ) | (v==V_HiZ ? VF_HIZ : 0) | (shadow ? VF_SHADOW : 0);
  std::memcpy(ubo.frustrum, frustrum[v].f, sizeof(ubo.frustrum));
  return ubo;
  }

Tempest::StorageBuffer SceneGlobals::treeHistoryReferenceUbo() const {
  auto ubo = makeViewUbo(V_Main);
  ubo.viewFlags |= VF_TREE_OCCLUSION_PROBE | VF_HIZ_HISTORY_REFERENCE;
  return Resources::device().ssbo(Tempest::BufferHeap::Upload, &ubo, sizeof(ubo));
  }

void SceneGlobals::prepareGlobals(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId) {
  static_assert(sizeof(UboGlobal)%sizeof(uint32_t)==0);
  static_assert(sizeof(UboGlobal)%16==0);
  static_assert(V_Count==5);

  cmd.setDebugMarker(GlobalsOpt::isProfileMarkersEnabled() ? "Globals-ubo" : "Update globals");
  cmd.setFramebuffer({});
  auto& shaders = Shaders::inst();
  if(GlobalsOpt::isBatchEnabled() && !shaders.copyGlobals.isEmpty()) {
    const uint32_t vec4Count = GlobalsOpt::uboVec4Count(sizeof(UboGlobal));
    for(uint8_t lay=0; lay<V_Count; ++lay) {
      cmd.setBinding(lay,           uboGlobal[lay]);
      cmd.setBinding(V_Count + lay, uboGlobalPf[fId][lay]);
      }
    cmd.setPushData(vec4Count);
    cmd.setPipeline(shaders.copyGlobals);
    cmd.dispatch(GlobalsOpt::uboCopyGroupsX(sizeof(UboGlobal)), V_Count, 1);
    return;
    }

  auto& pso = shaders.copyBuf;
  for(uint8_t lay=0; lay<V_Count; ++lay) {
    cmd.setBinding(0, uboGlobal[lay]);
    cmd.setBinding(1, uboGlobalPf[fId][lay]);
    cmd.setPipeline(pso);
    cmd.dispatchThreads(sizeof(UboGlobal)/sizeof(uint32_t));
    }
  }

void SceneGlobals::setResolution(uint32_t w, uint32_t h, Tempest::Size output) {
  if(w==0)
    w = 1;
  if(h==0)
    h = 1;
  uboGlobalCpu.screenResInv = Tempest::Vec2(1.f/float(w), 1.f/float(h));
  uboGlobalCpu.screenRes    = Tempest::Point(int(w),int(h));
  if(hiZ!=nullptr && !hiZ->isEmpty()) {
    uint32_t hw = nextPot(w);
    uint32_t hh = nextPot(h);

    uboGlobalCpu.hiZTileSize = Tempest::Point(int(hw)/hiZ->w(),int(hh)/hiZ->h());
    }

  // The GI probes' lod by the distance to the camera (probeGridLod): lod 0 up to 2/probeLodScale, then each lod twice
  // as far. The scale is the one the lod by the depth of the view had before (step 2b of the ray-tracing revisit):
  // 2^bias times the width of two pixels per cm of depth in probe cells, bias 4 + log2 of the pixels over 1080p, the
  // base field of view (aiming zooms it, the probes stay). 1440p: lod 0 up to 9,5 m, 1080p: 12,6 m.
  // Keep the world-space grid identical to native at this output, including during dynamic scaling.
  if(output.w<=0 || output.h<=0)
    output = Tempest::Size(int(w),int(h));
  const float height  = float(output.h);
  const float bias    = 4 + std::max(std::log2(float(output.w)*height/float(1920*1080)), 0.f);
  const float tanHalf = std::tan(Settings::options().cameraFov*0.5f*float(M_PI)/180.f);
  uboGlobalCpu.probeLodScale = std::exp2(bias) * (4.f*tanHalf/height) / 25.f;
  }

void SceneGlobals::setHiZ(const Tempest::Texture2d& t) {
  hiZ = &t;
  }

void SceneGlobals::setFog(const Tempest::StorageImage* lut, const Tempest::StorageImage* lutMs) {
  // lut: in-scattering and transmittance; or lut: single scattering and lutMs: multi-scattering and transmittance
  const bool none = (lut==nullptr || lut->isEmpty());
  const bool sep  = (!none && lutMs!=nullptr && !lutMs->isEmpty());
  fogLut   = none ? &Resources::fallbackImage3d() : lut;
  fogLutMs = sep  ? lutMs : fogLut;
  uboGlobalCpu.fogQuality = none ? 0 : (sep ? 2 : 1);
  }

void SceneGlobals::setFogOcclusion(const Tempest::StorageImage* occlusion) {
  fogOcclusion = (occlusion==nullptr || occlusion->isEmpty()) ? &Resources::fallbackImage() : occlusion;
  }

void SceneGlobals::setIrradianceLut(const Tempest::StorageImage* lut) {
  irradianceLut = (lut==nullptr || lut->isEmpty()) ? &Resources::fallbackIrradiance() : lut;
  }

void SceneGlobals::setShadowMap(const Tempest::Texture2d* tex[]) {
  for(size_t i=0; i<Resources::ShadowLayers; ++i)
    shadowMap[i] = tex[i];
  }

void SceneGlobals::setVirtualShadowMap(bool enabled,
                                       const Tempest::ZBuffer&       pageData,
                                       const Tempest::StorageImage&  pageTbl,
                                       const Tempest::StorageImage&  pageHiZ,
                                       const Tempest::StorageBuffer& pageList) {
  vsmEnabled = enabled;
  if(enabled) {
    vsmPageData   = &Tempest::textureCast<const Tempest::Texture2d&>(pageData);
    vsmPageTbl    = &pageTbl;
    vsmPageHiZ    = &pageHiZ;
    vsmPageList   = &pageList;
    } else {
    vsmPageData   = nullptr;
    vsmPageTbl    = nullptr;
    vsmPageHiZ    = nullptr;
    vsmPageList   = nullptr;
    }
  }

const Tempest::Matrix4x4& SceneGlobals::viewProject() const {
  return uboGlobalCpu.viewProject;
  }

const Tempest::Matrix4x4& SceneGlobals::viewProjectInv() const {
  return uboGlobalCpu.viewProjectInv;
  }

const Tempest::Matrix4x4& SceneGlobals::viewShadow(uint8_t view) const {
  return uboGlobalCpu.viewShadow[view];
  }

const Tempest::Vec3 SceneGlobals::clipInfo() const {
  return uboGlobalCpu.clipInfo;
  }

const Tempest::Matrix4x4 SceneGlobals::viewProjectLwc() const {
  auto m = proj;
  m.mul(viewLwc);
  return m;
  }

const Tempest::Matrix4x4 SceneGlobals::viewProjectLwcInv() const {
  auto m = proj;
  m.mul(viewLwc);
  m.inverse();
  return m;
  }
