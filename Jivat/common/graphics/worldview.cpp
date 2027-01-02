#include "worldview.h"
#include "worldview_internal.h"

#include "gameservices.h"
#include "graphics/clothgpu.h"
#include "graphics/drawbuckets.h"
#include "graphics/drawclusters.h"
#include "graphics/grass/grassfield.h"
#include "graphics/hair/hairrenderer.h"
#include "graphics/lightgroup.h"
#include "graphics/mesh/landscape.h"
#include "graphics/mesh/protomesh.h"
#include "graphics/mesh/submesh/packedmesh.h"
#include "graphics/meshobjects.h"
#include "graphics/streamedvisual.h"
#include "graphics/watermap.h"
#include "graphics/wateroptics.h"
#include "graphics/wetzones.h"
#include "graphics/worlddecaldata.h"
#include "loadprobe.h"
#include "physics/dynamicworld.h"
#include "resources.h"
#include "shaders.h"
#include "world/chunkresidency.h"
#include "worldchunkcookedsource.h"

#include <Tempest/Log>
#include <Tempest/Matrix4x4>
#include <Tempest/Painter>
#include <Tempest/StorageBuffer>
#include <Tempest/StorageImage>
#include <Tempest/Texture2d>
#include <Tempest/Vec>
#include <Tempest/ZBuffer>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

using namespace Tempest;

WorldView::WorldView(const PackedMesh& wmesh, std::string_view skyPreset)
    : WorldView(wmesh.bbox(),skyPreset) {
  land=std::make_unique<Landscape>(visuals,wmesh,&landscapeSeams);
  waterfallSys.addPackedMesh(wmesh);
  }

WorldView::WorldView(std::pair<Vec3,Vec3> bounds, std::string_view skyPreset)
    : aabb(bounds), gSky(skyPreset), gLights(sGlobal), houses(Resources::worldOverrideDir(skyPreset)),
    decals(WorldDecalData::loadWorldDecals(Resources::worldOverrideDirs(skyPreset))),
    visuals(sGlobal,bounds), objGroup(visuals), pfxGroup(*this,sGlobal,visuals),
    worldContent(Resources::worldOverrideDir(skyPreset)),
    hair(std::make_unique<HairRenderer>(sGlobal,visuals,&gLights)),
    clothGpu(std::make_unique<ClothGpu>(sGlobal)),
    gpuPfx(std::make_unique<GpuParticles>(sGlobal)) {
  pfxGroup.resetTicks();
  // how open a fire's place is to the wind (particles.d "wind"): none under a roof within 30 m, a third behind a
  // wall within 6 m upwind. Static geometry only; without a physics world every place is open
  pfxGroup.setShelter([](const Vec3& at, const Vec3& wind) -> std::optional<float> {
    const auto* physics = GameServices::inst().physicsWorld();
    if(physics==nullptr)
      return 1.f;
    const Vec3 from = at+Vec3(0,30,0);
    // A detached camera can see fires outside the player's physics window.
    const Vec3 above = from+Vec3(0,3000,0);
    if(!physics->terrainReady(from,above))
      return std::nullopt;
    if(physics->rayStatic(from,above).hasCol)
      return 0.f;
    const Vec3  flat = Vec3(wind.x,0,wind.z);
    const float len  = flat.length();
    if(len>0) {
      const auto upwind = from-flat*(600.f/len);
      if(!physics->terrainReady(from,upwind))
        return std::nullopt;
      if(physics->rayStatic(from,upwind).hasCol)
        return 0.35f;
      }
    return 1.f;
    });
  // particles.d "land": a falling drop meets the ground, a wall or a roof, not a man (static geometry only)
  pfxGroup.setGround([](const Vec3& from, const Vec3& to, Vec3& hit) {
    const auto* physics = GameServices::inst().physicsWorld();
    if(physics==nullptr || from==to || !physics->terrainReady(from,to))
      return false;
    const auto r = physics->rayStatic(from, to);
    if(!r.hasCol)
      return false;
    // a hair off the surface, so the landing effect is not born inside it
    hit = r.v + r.n*2.f;
    return true;
    });
  // Overhead roof/eave shelter check for per-NPC hair wetness (Phase H3): 3 static upward rays
  // (straight up + 2 slight offsets for smooth transitions under porch eaves), 0 rays in dry weather.
  hair->setShelter([](const Vec3& headPos) {
    const auto* physics = GameServices::inst().physicsWorld();
    if(physics==nullptr)
      return 1.f;
    const Vec3 from = headPos + Vec3(0.f, 15.f, 0.f);
    int open = 0;
    if(!physics->rayStatic(from, from + Vec3(0.f,  3000.f, 0.f)).hasCol)
      ++open;
    if(!physics->rayStatic(from, from + Vec3(35.f, 3000.f, 0.f)).hasCol)
      ++open;
    if(!physics->rayStatic(from, from + Vec3(0.f,  3000.f, 35.f)).hasCol)
      ++open;
    return float(open) / 3.f;
    });
  sGlobal.setHouses(houses.houses());
  wetZones=WetZones::load(worldContent);
  sGlobal.setWetZones(wetZones);
  if(!decals.empty())
    Log::i("decals: ", decals.size(), " entries");
  // A scene without a single lamp still binds the (empty) light buffer: VSM visibility reads it unconditionally
  sGlobal.lights = &gLights.lightsSsbo();
  }

void WorldView::updateWaterRain(const Vec3& camera, uint64_t tickCount, float strength) {
  const auto* physics = GameServices::inst().physicsWorld();
  rain.update(camera, tickCount, physics!=nullptr ? strength : 0.f, [physics](const Vec3& from, const Vec3& to) -> std::optional<bool> {
    if(!physics->terrainReady(from, to))
      return std::nullopt;
    return physics->rayStatic(from, to).hasCol;
    });
  sGlobal.setWaterRain(rain);
  for(const auto& at : rain.splashes()) {
    auto drops = GpuPfx::preset(GpuPfx::Kind::Water, at + Vec3(0.f, 1.f, 0.f), 4u);
    drops.radius   = 1.f;
    drops.speedMin = 45.f;
    drops.speedMax = 120.f;
    drops.lifeMin  = 0.10f;
    drops.lifeMax  = 0.22f;
    drops.sizeMin  = 0.3f;
    drops.sizeMax  = 0.8f;
    gpuPfx->emit(drops);
    }
  }

void WorldView::splashWater(std::span<const WaterImpact> falls, std::span<const WaterImpact> steps) {
  uint32_t left = WaterSplash::FrameDrops;
  for(const auto& impacts : {falls, steps})
    for(const auto& i : impacts) {
      const auto  ground = water!=nullptr ? water->ground(i.pos.x, i.pos.z, i.pos.y) : std::nullopt;
      const float depth  = ground && ground->bed ? i.pos.y - *ground->bed : 1000.f; // the open sea has no bed
      const auto  splash = WaterSplash::of(i, depth, left);
      for(const auto& drops : splash.all())
        gpuPfx->emit(drops);
      left -= splash.count();
      solver.addFoam(splash.foam);
      }
  }

void WorldView::setStreams(std::shared_ptr<WaterfallStream> s) {
  streamSys = std::move(s);
  const auto falls = streamSys->edges();
  solver.setFalls(falls);
  if(water==nullptr)
    return;
  const auto fed = [&](const WaterCascade::Fall& f) {
    for(float z=f.z0; z<=f.z1; z+=0.5f)
      for(float x=f.x0; x<=f.x1; x+=0.5f)
        if(water->above(x*100.f, z*100.f, f.split*100.f, std::numeric_limits<float>::max(), true))
          return true;
    return false;
    };
  for(size_t i=0; i<falls.size(); ++i)
    if(!fed(falls[i]))
      streamSys->setUnfed(i);
  }

void WorldView::exchangeFalls() {
  const auto arrivals = streamSys->takeArrivals();
  if(!solver.active())
    return;
  solver.land(arrivals);
  streamSys->take(solver.takeFallen());
  }

void WorldView::dripWater(const Vec3& at) {
  auto drop = GpuPfx::preset(GpuPfx::Kind::Water, at, 1u);
  drop.radius   = 1.f;
  drop.dir      = {0.f, -1.f, 0.f};
  drop.speedMin = 0.f;
  drop.speedMax = 20.f;
  drop.lifeMin  = 0.25f;
  drop.lifeMax  = 0.45f;
  drop.sizeMin  = 0.3f;
  drop.sizeMax  = 0.7f;
  gpuPfx->emit(drop);
  }

void WorldView::setWaterOptics() {
  std::vector<std::string> errors;
  const auto entries = WaterOptics::load(worldContent, errors);
  if(water!=nullptr) {
    const auto baked = WaterOptics::bake(*water, entries, errors);
    sGlobal.waterOptics = Resources::device().ssbo(baked.bytes.data(), baked.bytes.size());
    if(!entries.empty())
      Log::i("[water-optics] ", baked.waters, " waters with their own colour, ", baked.bytes.size(), " bytes");
    }
  for(const auto& e:errors)
    Log::e("[water-optics] ", e);
  }

float WorldView::cameraDepth() const {
  const auto at    = sGlobal.camPos();
  const auto level = water!=nullptr ? water->above(at.x,at.z,at.y,at.y+10000.f,true) : std::nullopt;
  return level ? *level-at.y : 0.f;
  }

void WorldView::setWorldDecals(std::vector<WorldDecalData::Decal> list) {
  WorldDecalData::sortDecals(list);
  decals = std::move(list);
  }

WorldView::~WorldView() {
  // cmd buffers must not be in use
  Resources::waitIdle();
  aquatic.clear();
  forest.clear();
  neighbours.clear();
  streaming.reset();
  staticLandChunks.clear();
  staticPages.reset();
  landscapeSeams.clear(&sGlobal);
  hair.reset();
  clothGpu.reset();
  grass.reset();
  visualStreaming.reset();
  }

const LightSource& WorldView::mainLight() const {
  return gSky.sunLight();
  }

const Tempest::Vec3& WorldView::ambientLight() const {
  return gSky.ambientLight();
  }

std::pair<Vec3, Vec3> WorldView::bbox() const {
  return aabb;
  }

bool WorldView::isInPfxRange(const Vec3& pos) const {
  return pfxGroup.isInPfxRange(pos);
  }

void WorldView::setMotionVectors(bool enabled, const Tempest::Matrix4x4& reprojectClip,
                                 const Tempest::Matrix4x4& viewProjectPrev) {
  sGlobal.setMotion(enabled, reprojectClip, viewProjectPrev);
  visuals.setInstanceHistory(enabled);
  }

void WorldView::setTaaReactiveLref(float lref) {
  sGlobal.setTaaReactiveLref(lref);
  }

void WorldView::setGbuffer(const Texture2d& diffuse, const Texture2d& norm, Tempest::Size output) {
  sGlobal.gbufDiffuse = &diffuse;
  sGlobal.gbufNormals = &norm;
  sGlobal.setResolution(uint32_t(diffuse.w()),uint32_t(diffuse.h()),output);
  }

void WorldView::setShadowMaps(const Tempest::Texture2d* sh[]) {
  const Texture2d* shadow[Resources::ShadowLayers] = {};
  for(size_t i=0; i<Resources::ShadowLayers; ++i)
    if(sh[i]==nullptr || sh[i]->isEmpty())
      shadow[i] = &Resources::fallbackBlack(); else
      shadow[i] = sh[i];
  sGlobal.setShadowMap(shadow);
  }

void WorldView::setVirtualShadowMap(bool enabled,
                                    const Tempest::ZBuffer&       pageData,
                                    const Tempest::StorageImage&  pageTbl,
                                    const Tempest::StorageImage&  pageHiZ,
                                    const Tempest::StorageBuffer& pageList)  {
  sGlobal.setVirtualShadowMap(enabled, pageData, pageTbl, pageHiZ, pageList);
  }

void WorldView::setHiZ(const Tempest::Texture2d& hiZ) {
  sGlobal.setHiZ(hiZ);
  }

void WorldView::setSceneImages(const Tempest::Texture2d& clr, const Tempest::Texture2d& depthAux, const Tempest::ZBuffer& depthNative) {
  sGlobal.sceneColor = &clr;
  sGlobal.sceneDepth = &depthAux;
  sGlobal.zbuffer    = &textureCast<const Texture2d&>(depthNative);
  }

void WorldView::setFog(const Tempest::StorageImage& lut, const Tempest::StorageImage& lutMs) {
  sGlobal.setFog(&lut, &lutMs);
  }

void WorldView::setIrradianceLut(const Tempest::StorageImage& lut) {
  sGlobal.setIrradianceLut(&lut);
  }

void WorldView::setWindEnabled(bool enabled, uint64_t period) {
  sGlobal.zWindEnabled = enabled && period>0;
  sGlobal.windPeriod   = period;
  }

void WorldView::setClothWind(bool enabled, float scale) {
  sGlobal.legacyWind = !enabled;
  sGlobal.windScale = scale;
  }

void WorldView::setOriginalClothMesh(const PackedMesh& mesh) {
  originalCloth=std::make_unique<Landscape>(visuals,mesh);
  }

void WorldView::setOriginalClothVisible(bool visible) {
  if(originalCloth)
    originalCloth->setVisible(visible);
  }

void WorldView::dbgLights(DbgPainter& p) const {
  gLights.dbgLights(p);
  }

HairRenderer::Item WorldView::addHair(const HairAsset* asset, const Tempest::Texture2d* rampOverride) {
  return hair ? hair->add(asset, rampOverride) : HairRenderer::Item();
  }

void WorldView::setHazeImage(const Tempest::Texture2d& frame) {
  sGlobal.sceneHaze = &frame;
  }

MeshObjects::Mesh WorldView::addView(std::string_view visual, int32_t headTex, int32_t teethTex, int32_t bodyColor) {
  if(auto mesh=Resources::loadMesh(visual))
    return MeshObjects::Mesh(objGroup,*mesh,headTex,teethTex,bodyColor,false);
  return MeshObjects::Mesh();
  }

MeshObjects::Mesh WorldView::addView(const ProtoMesh* mesh, int32_t material) {
  if(mesh!=nullptr) {
    bool staticDraw = false;
    return MeshObjects::Mesh(objGroup,*mesh,material,0,material,staticDraw);
    }
  return MeshObjects::Mesh();
  }

MeshObjects::Mesh WorldView::addItmView(std::string_view visual, int32_t material) {
  if(auto mesh=Resources::loadMesh(visual)) {
    auto view=MeshObjects::Mesh(objGroup,*mesh,material,0,0,true);
    view.setTextureCategory(Resources::TextureCategory::Dynamic);
    return view;
    }
  return MeshObjects::Mesh();
  }

MeshObjects::Mesh WorldView::addAtachView(const ProtoMesh::Attach& visual, const int32_t version) {
  return MeshObjects::Mesh(objGroup,visual,version,false);
  }

MeshObjects::Mesh WorldView::addStaticView(const ProtoMesh* mesh, bool staticDraw, const Matrix4x4* placement) {
  if(mesh!=nullptr)
    return MeshObjects::Mesh(objGroup,*mesh,0,0,0,staticDraw,placement);
  return MeshObjects::Mesh();
  }

MeshObjects::Mesh WorldView::addStaticView(std::string_view visual) {
  if(auto mesh=Resources::loadMesh(visual))
    return MeshObjects::Mesh(objGroup,*mesh,0,0,0,true);
  return MeshObjects::Mesh();
  }

MeshObjects::Mesh WorldView::addDecalView(const asset::VisualDecal& vob) {
  if(auto mesh=Resources::decalMesh(vob))
    return MeshObjects::Mesh(objGroup,*mesh,0,0,0,true);
  return MeshObjects::Mesh();
  }

LightGroup::Light WorldView::addLight(const asset::LightPreset& preset, const uint64_t timeOffset) {
  auto l = gLights.add(preset);
  l.setTimeOffset(timeOffset);
  return l;
  }

LightGroup::Light WorldView::addLight(std::string_view preset, const uint64_t timeOffset) {
  auto l = gLights.add(preset);
  l.setTimeOffset(timeOffset);
  return l;
  }

void WorldView::dbgClusters(Tempest::Painter& p, Vec2 wsz) {
  visuals.dbgClusters(p, wsz);
  }

const DrawClusters& WorldView::clusters() const {
  return visuals.clusters();
  }

const DrawBuckets& WorldView::drawBuckets() const {
  return visuals.drawBuckets();
  }

void WorldView::probeMemory(std::string_view stage) const {
  if(!LoadProbe::enabled()) return;
  size_t source=0,physics=0;
  const auto countSource=[&](const LandscapeStreaming& stream) {
    source+=stream.source->memoryBytes()+stream.materials.capacity()*sizeof(stream.materials[0])+
            stream.triangles.capacity()*sizeof(stream.triangles[0]);
    for(const auto& list:stream.triangles) source+=list.capacity()*sizeof(list[0]);
    };
  if(streaming)
    countSource(*streaming);
  for(const auto& neighbour:neighbours)
    countSource(neighbour->stream);
  if(visualStreaming)
    for(const auto& [key,chunk]:visualStreaming->chunks)
      for(size_t i=0;i<chunk.size();++i) physics+=visualStreaming->resolve(chunk,i).probePhysicsBytes();
  Tempest::Log::i("[loadprobe-owner] stage=",stage," name=world_source_cpu bytes=",source);
  Tempest::Log::i("[loadprobe-owner] stage=",stage," name=physicmesh_items_cpu bytes=",physics);
  }
