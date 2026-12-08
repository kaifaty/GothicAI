#include "world.h"
#include "utils/ascii.h"
#include <functional>
#include <future>
#include <algorithm>
#include <cmath>
#include <chrono>
#include <Tempest/Log>
#include <cstdio>
#include <cstdlib>
#include <string_view>
#include <Tempest/Painter>
#include "game/rpgvocabulary.h"
#include "graphics/mesh/submesh/packedmesh.h"
#include "graphics/landscapestart.h"
#include "graphics/shaders.h"
#include "commandline.h"
#include "camera.h"
#include "graphics/visualfx.h"
#include "graphics/pfx/pfxobjects.h"
#include "graphics/clothvisual.h"
#include "graphics/grass/grassauto.h"
#include "graphics/grass/grassfield.h"
#include "world/objects/globalfx.h"
#include "world/objects/npc.h"
#include "world/objects/item.h"
#include "world/objects/interactive.h"
#include "world/triggers/abstracttrigger.h"
#include "world/triggers/cscamera.h"
#include "world/simhooks.h"
#include "game/bodycontroller.h"
#include "game/globaleffects.h"
#include "game/serialize.h"
#include "game/physicssave.h"
#include "utils/string_frm.h"
#include "settings.h"
#include "gameservices.h"
#include "graphics/pfx/particlefx.h"
#include "game/gamehost.h"
#include "focus.h"
#include "resources.h"
#include "worldbase.h"
#include "frameprofile.h"
#include "world/benchhooks.h"
#include "loadprobe.h"
#include "physics/physicsnoise.h"
#include "physics/cloth.h"
#include "physics/worldcloth.h"
#include "physics/worldcollisionmesh.h"
#include "world/movablevobs.h"
#include "modkit/worldadapter.h"
#include "world/bullet.h"
#include "world/animationlod.h"
#include "world/societyprojection.h"
#include "world/residentdistrict.h"

namespace {


std::string_view traceObjectName(std::string_view what, bool arrow = false) {
  if(arrow) {
    if(what=="door")     return "стрела в двери";
    if(what=="table")    return "стрела в столе";
    if(what=="barrel")   return "стрела в бочке";
    if(what=="crate")    return "стрела в ящике";
    if(what=="cupboard") return "стрела в шкафу";
    if(what=="wall")     return "стрела в стене";
    return "стрела";
    }
  if(what=="table")    return "стол";
  if(what=="barrel")   return "бочка";
  if(what=="crate")    return "ящик";
  if(what=="cupboard") return "шкаф";
  return "предмет";
  }

std::string_view brokenObjectName(std::string_view what) {
  if(what=="crate")  return "обломки ящика";
  if(what=="barrel") return "обломки бочки";
  if(what=="fence")  return "сломанный забор";
  return "обломки предмета";
  }

int64_t traceTime(const World& world) {
  const auto now = world.time();
  return now.day()*24*60+now.hour()*60+now.minute();
  }

Tempest::Vec3 tracePoint(const Tempest::Matrix4x4& matrix, Tempest::Vec3 point) {
  matrix.project(point);
  return point;
  }

}

const char* materialTag(ItemMaterial src) {
  switch(src) {
    case ItemMaterial::MAT_WOOD:
      return "WO";
    case ItemMaterial::MAT_STONE:
      return "ST";
    case ItemMaterial::MAT_METAL:
      return "ME";
    case ItemMaterial::MAT_LEATHER:
      return "LE";
    case ItemMaterial::MAT_CLAY:
      return "CL";
    case ItemMaterial::MAT_GLAS:
      return "GL";
    case ItemMaterial::MAT_COUNT:
      return "UD";
    }
  return "UD";
  }

const char* materialTag(asset::MaterialGroup src) {
  switch(src) {
    case asset::MaterialGroup::UNDEFINED:
    case asset::MaterialGroup::NONE:
      return "UD";
    case asset::MaterialGroup::METAL:
      return "ME";
    case asset::MaterialGroup::STONE:
      return "ST";
    case asset::MaterialGroup::WOOD:
      return "WO";
    case asset::MaterialGroup::EARTH:
      return "EA";
    case asset::MaterialGroup::WATER:
      return "WA";
    case asset::MaterialGroup::SNOW:
      return "SA"; // sand?
    case asset::MaterialGroup::CLAY:
      return "CL";
    }
  return "UD";
  }

World::World(GameSession& game, GameRules& rules, std::string_view file, bool startup, std::function<void(int)> loadProgress)
  :wname(std::move(file)), game(game), tickCountPtr(GameHost::inst().sessionTickCountPtr(game)), gameRules(&rules), guildKinds(rules.guildTraits()), wsound(game,*this), wobj(*this) {
  const auto loadStarted = std::chrono::steady_clock::now();
  Resources::configureTextures(Settings::getS("GAME","texture_budget_mb"),Settings::getS("GAME","texture_far_skip_mips"),
                               Settings::getS("GAME","texture_target_mb"),Settings::getS("GAME","texture_screen_mips"),
                               Settings::getS("GAME","texture_lookahead"));
  // Until the first frame's completion: textures that can have a tail are read at their coarsest level.
  textureStartup.begin();
  if(LoadProbe::enabled())
    LoadProbe::mark("world_begin",-1,"world="+std::string(wname));
  try {
    WorldData::Data world;
    asset::WorldMesh worldMesh;
    loadWorld(world,worldMesh,wname,&chunks);
    if(LoadProbe::enabled())
      LoadProbe::mark("world_read_total",LoadProbe::msSince(loadStarted));
    residency = ChunkResidency::create(chunks);
    loadProgress(20);
    windRooms.reset(world.bsp.mode,std::move(world.rooms));
    auto worldCloth=WorldCloth::extract(worldMesh,&chunks);
    const bool clothBundle=WorldCloth::lastPath()==WorldCloth::Path::Bundle;
    // With the ray scene a chunk brings its BLAS when it is published (Landscape) and takes them when it goes
    const bool streamLandscape=residency && !Resources::isHeadless() && !GameHost::inst().isBenchmarkMode();
    if(residency && !Resources::isHeadless() && !streamLandscape)
      Tempest::Log::i("Landscape streaming disabled: built-in benchmark requires the complete landscape");

    const bool probeSerial = LoadProbe::serial();
    const auto probeLaunch = probeSerial ? std::launch::deferred : std::launch::async;
    double probePhysicsMs = 0, probeViewMs = 0;
    std::string probeInput;
    auto wdynamicFut = std::async(probeLaunch, [&]() {
      Workers::setThreadName("Loading: BVH thread");
      const auto t = LoadProbe::now();
      WorldCollisionSource collision(chunks,clothBundle,worldMesh); // read and built only if the collision cache misses
      auto ret = std::unique_ptr<DynamicWorld>(new DynamicWorld(this,std::ref(collision),&worldCloth.original,nullptr));
      probeInput = collision.probe();
      ret->setBulletTrace(ArrowTrace::hook());
      probePhysicsMs = LoadProbe::msSince(t);
      return ret;
      });
    std::future<std::unique_ptr<WorldView>> wviewFut;
    if(!Resources::isHeadless()) {
      wviewFut = std::async(probeLaunch, [&]() {
        Workers::setThreadName("Loading: PackedMesh thread");
        const auto t = LoadProbe::now();
        std::unique_ptr<WorldView> view;
        if(streamLandscape) {
          // Initially used materials are decoded before publishing landscape chunks.
          view=streamingWorldView(worldMesh,chunks,wname);
          }
        else if(chunks.source && chunks.source->catalogue()) {
          // Non-streaming complete landscape (-benchmark, OPENGOTHIC_STREAMING=0) from .wcb without a whole WorldMesh (Д3 task 9).
          view=streamingWorldView(worldMesh,chunks,wname);
          view->loadCompleteLandscape(worldMesh,chunks);
          }
        else {
          PackedMesh vmesh(worldMesh,PackedMesh::PK_VisualLnd);
          if(LoadProbe::enabled())
            LoadProbe::mark("landscape_pack",LoadProbe::msSince(t),
                            "vertices="+std::to_string(vmesh.vertices.size())+" indices="+std::to_string(vmesh.indices.size())+
                            " meshlet_bytes="+std::to_string(vmesh.vertices.size()*sizeof(vmesh.vertices[0])+vmesh.indices.size()*sizeof(vmesh.indices[0])));
          view=std::make_unique<WorldView>(vmesh,wname);
          }
        if(!worldCloth.original.polygons.material_indices.empty()) {
          PackedMesh originalCloth(worldCloth.original,PackedMesh::PK_VisualLnd);
          view->setOriginalClothMesh(originalCloth);
          view->setOriginalClothVisible(!Settings::physicsFlags().cloth);
          }
        probeViewMs = LoadProbe::msSince(t);
        return view;
        });
      }

    loadProgress(30);

    {
      bsp.nodes             = std::move(world.bsp.nodes);
      bsp.sectors           = std::move(world.bsp.sectors);
      bsp.leaf_node_indices = std::move(world.bsp.leaf_node_indices);
      bsp.sectorsData.resize(bsp.sectors.size());
      world.bsp  = asset::BspTree();
    }
    loadProgress(50);

    auto probeT = LoadProbe::now();
    if(wviewFut.valid())
      wview = wviewFut.get();
    if(wview) {
      const auto vb=wview->bbox(), bb=bspBounds();
      char line[320];
      std::snprintf(line,sizeof(line),"World bounds (streaming=%d): view min=(%.1f %.1f %.1f) max=(%.1f %.1f %.1f)"
                    " bsp min=(%.1f %.1f %.1f) max=(%.1f %.1f %.1f)",int(streamLandscape),
                    vb.first.x,vb.first.y,vb.first.z,vb.second.x,vb.second.y,vb.second.z,
                    bb.first.x,bb.first.y,bb.first.z,bb.second.x,bb.second.y,bb.second.z);
      Tempest::Log::i(line);
      wview->setTextureResidency(residency.get());
      if(residency && !GameHost::inst().isBenchmarkMode())
        wview->startVobStreaming(*residency);
      }
    if(LoadProbe::enabled() && !streamLandscape)
      LoadProbe::mark("landscape_view",probeViewMs,"wait_ms="+std::to_string(LoadProbe::msSince(probeT)));
    loadProgress(60);

    probeT = LoadProbe::now();
    wdynamic = wdynamicFut.get();
    wdynamic->setFurniturePartsEnabled(Settings::physicsFlags().furnitureParts);
    if(LoadProbe::enabled()) {
      const auto& collision=wdynamic->staticCollisionLoadStats();
      LoadProbe::mark("physics_static",probePhysicsMs,"wait_ms="+std::to_string(LoadProbe::msSince(probeT))+probeInput+
                      " collision="+(collision.cacheHit ? "cache" : "build")+
                      " key_ms="+std::to_string(collision.keyMs)+" read_ms="+std::to_string(collision.readMs)+
                      " build_ms="+std::to_string(collision.buildMs)+" write_ms="+std::to_string(collision.writeMs));
      }
    probeT = LoadProbe::now();
    wdynamic->cloth().setExposureTest([this](const Tempest::Vec3& point) { return !isIndoor(point); });
    wdynamic->setPhysicsNoiseEnabled(Settings::physicsFlags().physicsNoise);
    wdynamic->setDestructionEnabled(Settings::physicsFlags().destruction);
    wdynamic->setBuoyancyEnabled(Settings::physicsFlags().buoyancy);
    wdynamic->setClothEnabled(Settings::physicsFlags().cloth);
    wdynamic->setItemWakeEnabled(Settings::physicsFlags().itemWake);
    wdynamic->setItemDeepestContactEnabled(Settings::physicsFlags().itemDeepestContact);
    wdynamic->setRagdollBirthGuardEnabled(Settings::physicsFlags().ragdollBirthGuard);
    wdynamic->setPhysicsNoiseCallback([this](const PhysicsNoise& noise) { emitPhysicsNoise(noise); });
    for(auto& surface:worldCloth.surfaces)
      if(auto visual=ClothVisual::createSurface(*this,surface.mesh,surface.pins,surface.visual,surface.id,surface.stiffness,surface.linearDamping))
        clothSurfaces.push_back(std::move(visual));
    if(LoadProbe::enabled())
      LoadProbe::mark("cloth_surfaces",LoadProbe::msSince(probeT),"surfaces="+std::to_string(clothSurfaces.size()));
    probeT = LoadProbe::now();
    if(streamLandscape) {
      wview->startLandscapeStreaming(std::move(worldMesh),*residency,probeViewMs);
      if(auto* grass=wview->grassField())
        grass->setItems([this](float x0, float z0, float x1, float z1, std::vector<Grass::Disc>& out) {
          for(size_t i=0; i<wobj.itmCount(); ++i)
            if(const auto p=wobj.itm(i).position(); p.x>=x0 && p.x<=x1 && p.z>=z0 && p.z<=z1)
              out.push_back(Grass::Disc{int32_t(std::lround(p.x*float(Grass::Unit))),int32_t(std::lround(p.z*float(Grass::Unit)))});
          });
      // The visual consumer owns its selected file IDs; the stitched mesh is gone.
      std::vector<uint32_t>().swap(chunks.triangleChunks);
      std::vector<uint32_t>().swap(chunks.triangleSources);
      }
    else {
      worldMesh = {};
      chunks.source.reset();
      std::vector<uint32_t>().swap(chunks.triangleSources);
      }
    loadProgress(70);

    globFx.reset(new GlobalEffects(*this));
    wmatrix.reset(new WayMatrix(*this, *world.waynet));
    if(LoadProbe::enabled())
      LoadProbe::mark("waynet",LoadProbe::msSince(probeT));
    double probeVobsMs=0;
    {
    LoadProbe::Vobs::Stage probe;
    {
    Resources::TextureLoadScope textureLoadScope{bool(residency)};
    for(auto& vob:world.vobs)
      wobj.addRoot(vob,startup);
    if(Resources::isStandaloneMode())
      modkit::spawnStandaloneWorldMobs(*this,startup);
    }
    probeVobsMs=probe.stop();
    }
    if(LoadProbe::enabled())
      LoadProbe::mark("vobs",probeVobsMs,
                      "items="+std::to_string(wobj.itmCount())+" mobsi="+std::to_string(wobj.mobsiCount()));
    probeT = LoadProbe::now();
    wdynamic->finalizeMovableVobs();
    if(LoadProbe::enabled())
      LoadProbe::mark("movable_vobs",LoadProbe::msSince(probeT));

    probeT = LoadProbe::now();
    wobj.finalizePlacedItems();
    if(LoadProbe::enabled()) {
      // Tempest limits a log line to 255 bytes: census timings get their own record.
      const auto& census=wobj.placedCensusLoad();
      LoadProbe::mark("placed_items",LoadProbe::msSince(probeT),"census="+census.status);
      char line[240];
      std::snprintf(line,sizeof(line),"[loadprobe-placed-census] status=%s items=%zu key_ms=%.3f read_ms=%.3f "
                    "build_ms=%.3f write_ms=%.3f check_ms=%.3f",census.status.c_str(),census.items,census.keyMs,
                    census.readMs,census.censusMs,census.writeMs,census.checkMs);
      Tempest::Log::i(line);
      }

    probeT = LoadProbe::now();
    wmatrix->buildIndex();
    if(LoadProbe::enabled())
      LoadProbe::mark("waynet_index",LoadProbe::msSince(probeT));
    loadProgress(100);
    }
  catch(...) {
    Tempest::Log::e("unable to load landscape mesh");
    throw;
    }
  worldLoadMs = std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-loadStarted).count();
  if(LoadProbe::enabled())
    LoadProbe::mark("world_end",worldLoadMs);
  }

World::~World() {
  wobj.releaseSocietyWalks();
  if(societyProjection)
    societyProjection->wakeAll(*this);
  wobj.wakeAllFarIdle();
  }

void World::updateLandscape(const Camera& camera) {
  Resources::setTextureView(float(camera.viewportHeight()),camera.fovY());
  if(wview) {
    if(npcPlayer!=nullptr && Grass::bendEnabled())
      wview->setGrassBender(npcPlayer->position(), Grass::BendRadiusCm);
    else
      wview->setGrassBender(Tempest::Vec3(), 0.f);

    // Feed hero + up to 15 nearby NPCs into RiverSystem for live 2.5D water wakes (platform-agnostic).
    std::array<RiverFlow::ActorInput, RiverFlow::MaxActors> riverActors;
    size_t riverActorCount = 0;
    const auto camOrigin = camera.originLwc();
    const float maxDistSq = RiverFlow::ActorQueryRadiusCm * RiverFlow::ActorQueryRadiusCm;
    auto pushRiverActor = [&](const Npc& npc) {
      if(riverActorCount >= riverActors.size())
        return;
      const auto p = npc.position();
      const float dx = p.x - camOrigin.x;
      const float dz = p.z - camOrigin.z;
      if(dx*dx + dz*dz > maxDistSq)
        return;
      auto& dst = riverActors[riverActorCount++];
      dst.id       = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(&npc));
      dst.pos      = p;
      dst.radiusCm = 38.f;
      };
    if(npcPlayer!=nullptr)
      pushRiverActor(*npcPlayer);
    wobj.detectNpcNear([&](Npc& npc) {
      if(&npc == npcPlayer)
        return;
      pushRiverActor(npc);
      });
    wview->setRiverActors(riverActors.data(), riverActorCount);
    }
  if(!residency || !npcPlayer) {
    if(textureLoadingPending && npcPlayer) {
      Resources::finishTextureLoading();
      textureLoadingPending=false;
      textureStartup.end();
      }
    Resources::updateTextures(nullptr);
    return;
    }
  if(wview)
    wview->prepareLandscapeWork();
  residency->setLookAhead(Resources::textureLookAhead());
  residency->update(npcPlayer->position(),camera.originLwc(),camera.zFar());
  if(wview)
    wview->finishLandscapeUpdate();
  if(textureLoadingPending) {
    if(wview)
      wview->flushTextureDemand();
    textureStartup.end();
    Resources::finishTextureLoading();
    textureLoadingPending=false;
    }
  else if(residency->viewJumped() && Resources::textureScreenMips()) {
    // A teleport: every owner due is evaluated now and the textures left far short complete before the frame.
    if(wview)
      wview->flushTextureDemand();
    Resources::completeTextureJump();
    }
  Resources::updateTextures(residency.get());
  }

void World::createPlayer(std::string_view cls) {
  size_t id = rules().findSymbolIndex(cls);
  if(id==size_t(-1))
    return;
  std::string_view waypoint = wmatrix->startPoint().name;
  auto             npc      = std::make_unique<Npc>(*this, id, waypoint, NpcProcessPolicy::Player);
  npcPlayer = wobj.insertPlayer(std::move(npc), waypoint);
  rules().setInstanceNPC("HERO",*npcPlayer);
  }

void World::insertPlayer(std::unique_ptr<Npc> &&npc, std::string_view waypoint) {
  if(npc==nullptr)
    return;
  npcPlayer = wobj.insertPlayer(std::move(npc),waypoint);
  rules().setInstanceNPC("HERO",*npcPlayer);
  }

void World::setPlayer(Npc* npc) {
  if(npc==nullptr)
    return;
  npcPlayer->setProcessPolicy(NpcProcessPolicy::AiNormal);
  if(!npcPlayer->isDead()) {
    npcPlayer->resumeAiRoutine();
    }
  
  npc->setProcessPolicy(NpcProcessPolicy::Player);
  npc->clearState(true);
  npc->clearAiQueue();

  for(size_t i=0;i<PERC_Count;++i)
    npc->setPerceptionDisable(PercType(i));
  
  npcPlayer = npc;
  }

void World::postInit() {
  // NOTE: level inspector override player stats globaly
  // lvlInspector.reset(new Npc(*this,rules().getSymbolIndex("PC_Levelinspektor"),""));

  // game.rules()->inserNpc("Snapper",wmatrix->startPoint().name);
  }

void World::startSocietyProjection(double clockRate) {
  if(societyProjection)
    societyProjection->wakeAll(*this);
  wobj.wakeAllFarIdle();
  societyProjection = SocietyProjection::start(*this,clockRate);
  }

void World::restoreSocietyProjection(double clockRate, Serialize& archive) {
  if(societyProjection)
    societyProjection->wakeAll(*this);
  wobj.wakeAllFarIdle();
  societyProjection = SocietyProjection::restore(*this,clockRate,archive);
  }

void World::saveSocietyProjection(Serialize& archive) {
  if(societyProjection)
    societyProjection->save(*this,archive);
  }

bool World::societyHoldsRoutine(const Npc& npc, std::string_view blocker) {
  if(!societyProjection || !societyProjection->isPilot(npc))
    return false;
  const auto start = societyProjection->beginEligibility();
  if(blocker.empty())
    blocker = npc.societyRoutineBlocker(societyProjection->routineState(npc),societyProjection->isGroupPilot(),
                                      societyProjection->wideGroupEnabled());
  if(blocker.empty())
    blocker = societyVisibilityBlocker(npc);
  const bool hold = societyProjection->holdRoutine(npc,blocker);
  societyProjection->endEligibility(start);
  return hold;
  }

void World::retainDeferredSocietyRoutine(const Npc& npc) {
  if(societyHoldsRoutineAfterTick(npc) && societyHoldsRoutine(npc,{}))
    societyProjection->recordDeferred();
  }

bool World::societyHoldsRoutineAfterTick(const Npc& npc) const {
  return societyProjection && societyProjection->holdsRoutineAfterTick(npc);
  }

bool World::societyEarlyTickEnabled() const {
  return societyProjection && societyProjection->earlyTickEnabled();
  }

bool World::persistentSocietyEnabled() const {
  return societyProjection && societyProjection->persistentEnabled();
  }

bool World::persistentIdleEnabled() const {
  return persistentSocietyEnabled() || wobj.farIdleEnabled();
  }

void World::sleepSocietyNpc(Npc& npc) {
  if(npc.societyWalkOwned())
    npc.releaseSocietyWalk();
  if(npc.restingBodySuspended())
    npc.resumeBody();
  societyProjection->sleep(*this,npc);
  }

void World::wakeSocietyNpc(Npc& npc) {
  if(societyProjection)
    societyProjection->wake(*this,npc);
  wobj.wakeFarIdle(npc);
  }

void World::prepareSocietyTick(uint64_t dt) {
  if(dt==0)
    return;
  if(persistentSocietyEnabled()) {
    wobj.noteNpcCadence(dt);
    societyProjection->updateInterest(*this);
    societyProjection->runDeadlines(*this,dt);
    return;
    }
  wobj.prepareFarIdle(dt);
  }

void World::updateSocietyInterest() {
  if(persistentSocietyEnabled())
    societyProjection->updateInterest(*this);
  else
    wobj.updateFarIdleInterest();
  }

bool World::societyAnimationEnabled() const {
  return societyProjection && societyProjection->animationEnabled();
  }

bool World::societyHoldsAnimation(const Npc& npc, uint64_t leadMs) const {
  if(npc.societyWalkOwned()) {
    const auto* hero = player();
    return npc.societyPoseSuspended && npc.canPauseDistantPose(leadMs) && hero!=nullptr &&
           (hero->position()-npc.position()).quadLength()>=SocietyProjection::FarDistance*SocietyProjection::FarDistance;
    }
  if(npc.societySleeping || !societyAnimationEnabled() || !societyProjection->holdsRoutineAfterTick(npc))
    return false;
  if(societyProjection->wideGroupEnabled() && npc.societyGestureNeedsPose(leadMs))
    return false;
  // Bench and player movement can move the hero after the world tick admitted the routine.
  const auto* hero = player();
  return hero!=nullptr &&
         (hero->position()-npc.position()).quadLength()>=SocietyProjection::FarDistance*SocietyProjection::FarDistance;
  }

std::string_view World::societyVisibilityBlocker(const Npc& npc) const {
  const auto* hero = player();
  AnimationLod::View camera;
  if(hero==nullptr)
    return "no_hero";
  if(!((hero->position()-npc.position()).quadLength()>=SocietyProjection::FarDistance*SocietyProjection::FarDistance))
    return "hero_near";
  if(persistentSocietyEnabled()) {
    const auto* view = societyProjection->interestView();
    return view!=nullptr ? societyVisibilityBlocker(npc,*view) : "no_camera";
    }
  if(const auto* view = wobj.farIdleInterestView())
    return societyVisibilityBlocker(npc,*view);
  if(!wobj.makeAnimationLodView(camera))
    return "no_camera";
  return societyVisibilityBlocker(npc,camera);
  }

std::string_view World::societyVisibilityBlocker(const Npc& npc, const AnimationLod::View& view) const {
  const auto* hero = player();
  if(hero==nullptr)
    return "no_hero";
  if((hero->position()-npc.position()).quadLength()<SocietyProjection::FarDistance*SocietyProjection::FarDistance)
    return "hero_near";
  if(view.visible(npc))
    return "camera_visible";
  const bool furniture = persistentIdleEnabled() && (npc.societyFurnitureHold() || npc.isSettledSleep());
  if(wobj.mustUpdateAnimation(npc,view,furniture))
    return "native_pose_needed";
  return {};
  }

std::optional<bool> World::stepSocietyRoute(Npc& npc, const WayPoint* destination, uint64_t dt, float destDist) {
  if(!societyProjection || !societyProjection->isRoutePilot(npc))
    return {};
  if(destination==nullptr && !societyProjection->holdingRoute())
    return {};
  return societyProjection->stepRoute(npc,destination,dt,destDist,societyVisibilityBlocker(npc));
  }

void World::recordSocietyRoutineExecution(bool skipped) {
  societyProjection->recordExecution(skipped);
  }

void World::recordSocietyEarlyTick(const Npc& npc) {
  societyProjection->recordEarlyTick(npc);
  }

void World::load(Serialize &fin) {
  wobj.releaseSocietyWalks();
  if(societyProjection)
    societyProjection->wakeAll(*this);
  wobj.wakeAllFarIdle();
  societyProjection.reset();
  spellFields.clear();
  stuckArrows.clear();
  nextArrowTraceId = 1;
  blood.clear();
  nextBloodStainId = 1;
  fin.setContext(this);
  fin.setEntry("worlds/",wname,"/world");

  uint32_t sz=0;
  fin.read(sz);
  std::string tag;
  for(size_t i=0;i<sz;++i) {
    int32_t guild=GuildNone;
    fin.read(tag,guild);
    if(auto p = portalAt(tag))
      p->guild = guild;
    }

  wobj.load(fin);
  npcPlayer = wobj.findHero();
  bodySweepMinute = -1;
  loadBodyTraces(fin);
  wdynamic->setTraceTime(traceTime(*this));
  wdynamic->loadMovableVobs(fin);
  loadElementalField(fin);
  clearClothGpu();
  loadStuckArrows(fin);
  loadBloodStains(fin);
  residents=ResidentDistrict::load(fin,*this);
  if(const char* env=std::getenv("OPENGOTHIC_PLACED_CENSUS_DIGEST"); env!=nullptr && std::string_view(env)=="1") {
    // Same moment for every run: the save is restored, no tick has run.
    // Two lines: Tempest truncates a log line at 255 bytes.
    const auto digest=physicsDigest();
    Tempest::Log::i("physics digest: phase=restore bodies=",digest.native.bodies," active=",digest.native.active,
                    " bodies_sha256=",digest.native.digest);
    Tempest::Log::i("physics digest: phase=restore movables=",digest.native.movables," owners_sha256=",digest.native.owners,
                    " item_bodies=",digest.itemBodies," items_sha256=",digest.items);
    }
  }

void World::save(Serialize &fout) {
  if(!wobj.walkEnds.empty())
    Tempest::Log::i("Society walk: materializing ",wobj.walkEnds.size()," intervals for save");
  wobj.releaseSocietyWalks();
  // The pose is saved with its solved bones: no NPC may still owe frames to the animation LOD.
  if(persistentSocietyEnabled())
    societyProjection->wakeAll(*this);
  wobj.wakeAllFarIdle();
  wobj.syncDeferredAnimation();
  fout.setContext(this);
  fout.setEntry("worlds/",wname,"/world");

  fout.write(uint32_t(bsp.sectorsData.size()));
  for(size_t i=0;i<bsp.sectorsData.size();++i) {
    fout.write(bsp.sectors[i].name,bsp.sectorsData[i].guild);
    }

  wobj.save(fout);
  wdynamic->saveMovableVobs(fout);
  saveElementalField(fout);
  saveStuckArrows(fout);
  wobj.savePlacedItems(fout);
  saveBodyTraces(fout);
  saveBloodStains(fout);
  if(residents)
    residents->save(fout,*this);
  }

uint32_t World::npcId(const Npc *ptr) const {
  return wobj.npcId(ptr);
  }

Npc *World::npcById(uint32_t id) {
  if(id<wobj.npcCount())
    return &wobj.npc(id);
  return nullptr;
  }

uint32_t World::npcCount() const {
  return uint32_t(wobj.npcCount());
  }

void World::logStartupFloorDigest() {
  const uint32_t n = npcCount();
  for(uint32_t i=0; i<n; ++i) {
    auto* npc = npcById(i);
    if(npc==nullptr)
      continue;
    const auto sym = rules().symbolName(npc->instanceSymbol());
    Tempest::Log::i("[loadprobe-floor-digest] i=",i," npc=",sym.empty() ? std::to_string(npc->instanceSymbol()) : std::string(sym),
                    " ",npc->startupFloorDigest());
    }
  }

Npc* World::npcForRagdoll(const Ragdoll* body) {
  if(body==nullptr)
    return nullptr;
  for(size_t i=0;i<wobj.npcCount();++i)
    if(wobj.npc(i).ragdollBody()==body)
      return &wobj.npc(i);
  return nullptr;
  }

bool World::stickArrow(ItemView&& arrow, const Tempest::Matrix4x4& worldMatrix,
                      std::string_view visual, std::shared_ptr<const DynamicWorld::MovableVobPose> movable,
                      const Npc* culprit, const Tempest::Vec3* sightPoint, std::string_view surface) {
  if(arrow.isEmpty() || !Settings::physicsFlags().arrowSticking || (movable!=nullptr && movable->broken))
    return false;
  if(stuckArrows.size()>=512)
    stuckArrows.erase(stuckArrows.begin());
  arrow.setObjMatrix(worldMatrix);
  StuckArrow pin;
  pin.mesh = std::move(arrow);
  pin.visual = std::string(visual);
  pin.local = worldMatrix;
  pin.traceId = nextArrowTraceId++;
  pin.appearedAt = traceTime(*this);
  pin.surface = std::string(surface);
  pin.sightPoint = sightPoint!=nullptr ? *sightPoint : Tempest::Vec3(worldMatrix.at(3,0),worldMatrix.at(3,1),worldMatrix.at(3,2));
  if(culprit!=nullptr) {
    if(culprit->isPlayer())
      pin.culprit = "PLAYER";
    else if(auto symbol = rules().symbolName(culprit->instanceSymbol()); !symbol.empty())
      pin.culprit = symbol;
    }
  if(movable!=nullptr) {
    pin.local = movable->transform;
    pin.local.inverse();
    pin.local.project(pin.sightPoint);
    pin.local.mul(worldMatrix);
    pin.movable = movable;
    pin.attached = true;
    if(const auto* rule = MovableVobs::classifyVisual(movable->visual))
      pin.surface = rule->className;
    }
  stuckArrows.push_back(std::move(pin));
  return true;
  }

bool World::stuckArrowTransform(size_t index, Tempest::Matrix4x4& out) const {
  if(index>=stuckArrows.size() || stuckArrows[index].mesh.isEmpty())
    return false;
  out = stuckArrows[index].mesh.view().node(0).position();
  return true;
  }

bool World::stuckArrowAttachment(size_t index, uint32_t& zenId, Tempest::Matrix4x4& local) const {
  if(index>=stuckArrows.size())
    return false;
  const auto& pin = stuckArrows[index];
  auto pose = pin.movable.lock();
  if(!pin.attached || pose==nullptr || pose->broken)
    return false;
  zenId = pose->zenId;
  local = pin.local;
  return true;
  }

std::vector<World::PhysicsTrace> World::physicsTraces(const Tempest::Vec3* viewer, float range) const {
  std::vector<PhysicsTrace> result;
  if(Settings::physicsFlags().arrowSticking) {
    for(const auto& pin:stuckArrows) {
      auto pose = pin.movable.lock();
      if(pin.mesh.isEmpty() || (pin.attached && pose==nullptr) ||
         (!pin.attached && (pin.surface=="ground" || pin.surface=="unknown")))
        continue;
      PhysicsTrace trace;
      trace.id = wname+":arrow:"+std::to_string(pin.traceId);
      trace.kind = "arrow";
      trace.name = traceObjectName(pin.surface,true);
      trace.position = pin.attached ? tracePoint(pose->transform,pin.sightPoint) : pin.sightPoint;
      trace.sightPoints.fill(trace.position);
      trace.appearedAt = pin.appearedAt;
      trace.culprit = pin.culprit;
      result.push_back(std::move(trace));
      }
    }
  for(const auto& item:wdynamic->movableVobSnapshot()) {
    if((!item.broken && (!item.enabled || !item.trace)) || item.zenId==uint32_t(-1))
      continue;
    PhysicsTrace trace;
    trace.id = wname+":vob:"+std::to_string(item.zenId);
    trace.kind = item.broken ? "broken" : item.tilted ? "tilted" : "moved";
    trace.name = item.broken ? brokenObjectName(item.className) : traceObjectName(item.className);
    const auto center = (item.localBounds[0]+item.localBounds[1])*.5f;
    trace.position = tracePoint(item.transform,center);
    // Broken parents retain their last intact pose: the trace describes where
    // the prop stood, independently of where its surviving pieces roll.
    // Surface samples stay just outside the mesh: a ray to the object's origin
    // would often end inside its own collider and hide a perfectly visible table.
    for(size_t axis=0;axis<3;++axis) {
      auto low = center, high = center;
      if(axis==0) { low.x = item.localBounds[0].x-2.f; high.x = item.localBounds[1].x+2.f; }
      if(axis==1) { low.y = item.localBounds[0].y-2.f; high.y = item.localBounds[1].y+2.f; }
      if(axis==2) { low.z = item.localBounds[0].z-2.f; high.z = item.localBounds[1].z+2.f; }
      trace.sightPoints[axis*2] = tracePoint(item.transform,low);
      trace.sightPoints[axis*2+1] = tracePoint(item.transform,high);
      }
    trace.appearedAt = item.traceTime;
    trace.culprit = item.traceCulprit;
    result.push_back(std::move(trace));
    }
  if(Settings::physicsFlags().bodyTraces) {
    for(size_t i=0;i<wobj.npcCount();++i) {
      const auto& npc   = wobj.npc(i);
      const auto& state = npc.bodyTrace();
      if(state.id==0 || !BodyTraces::isTrace(true,npc.isDead(),npc.isPlayer(),npc.isHuman()))
        continue;
      // The viewer's own range test (npc_view: distance to the trace position) before the
      // bones and strings: the same rows, built only for bodies the viewer can get.
      if(viewer!=nullptr && (npc.position()-*viewer).length()>range)
        continue;
      PhysicsTrace trace;
      trace.id          = bodyTraceId(npc);
      trace.kind        = "body";
      trace.name        = "тело";
      trace.position    = npc.position();
      trace.sightPoints = bodySightPoints(npc);
      trace.appearedAt  = state.diedAt; // -1: a body of an older save, its age unknown
      trace.culprit     = state.culprit;
      if(auto symbol = rules().symbolName(npc.instanceSymbol()); !symbol.empty())
        trace.npc = symbol;
      result.push_back(std::move(trace));
      }
    }
  if(!blood.empty()) {
    // Evidence stains within 2 m of one another are one trace, named by its oldest stain and
    // placed at its largest; a group with the pool of a body still in the world is that body.
    // Grouping runs over every stain, so ids do not depend on the viewer. No culprit: the
    // engine does not record who bled whom.
    const auto present = [this](uint32_t id) { return bodyTraceInWorld(id); };
    for(const auto& group:BloodStains::traceGroups(blood,Settings::physicsFlags().blood,present)) {
      const auto& largest = blood[group.largest];
      if(viewer!=nullptr && (largest.pos-*viewer).length()>range)
        continue;
      bool pool = false;
      for(auto i:group.members)
        pool |= blood[i].kind==BloodStains::Kind::Pool;
      PhysicsTrace trace;
      trace.id         = bloodTraceId(blood[group.oldest].id);
      trace.kind       = "blood";
      trace.name       = pool ? "лужа крови" : "кровь";
      trace.position   = largest.pos;
      const auto points = BloodStains::sightPoints(largest);
      for(size_t i=0;i<trace.sightPoints.size();++i)
        trace.sightPoints[i] = points[i%points.size()];
      trace.appearedAt = blood[group.freshest].bornAt/BloodStains::MinuteMs;
      result.push_back(std::move(trace));
      }
    }
  return result;
  }

uint32_t World::addBloodStain(BloodStains::Stain stain) {
  const auto present = [this](uint32_t id) { return bodyInWorld(id); };
  return BloodStains::add(blood,nextBloodStainId,stain,time().toInt(),Settings::physicsFlags().blood,present);
  }

const std::vector<BloodStains::Stain>& World::bloodStains() const {
  static const std::vector<BloodStains::Stain> none;
  return Settings::physicsFlags().blood ? blood : none;
  }

bool World::bodyInWorld(uint32_t bodyTraceId) const {
  if(bodyTraceId==0)
    return false;
  for(size_t i=0;i<wobj.npcCount();++i) {
    const auto& npc = wobj.npc(i);
    if(npc.bodyTrace().id==bodyTraceId && npc.isDead())
      return true;
    }
  return false;
  }

bool World::bodyTraceInWorld(uint32_t bodyTraceId) const {
  // The body is reported as a `body` trace itself (the rule of the body rows above): a beast's
  // corpse, or any corpse with body_traces=0, is not, and its pool stays a find of its own.
  if(bodyTraceId==0 || !Settings::physicsFlags().bodyTraces)
    return false;
  for(size_t i=0;i<wobj.npcCount();++i) {
    const auto& npc = wobj.npc(i);
    if(npc.bodyTrace().id==bodyTraceId)
      return BodyTraces::isTrace(true,npc.isDead(),npc.isPlayer(),npc.isHuman());
    }
  return false;
  }

std::string World::bloodTraceId(uint32_t stainId) const {
  return wname+":blood:"+std::to_string(stainId);
  }

uint32_t World::placeBloodStain(const Tempest::Vec3& near, BloodStains::Kind kind, float radiusCm, uint32_t bodyId) {
  if(!Settings::physicsFlags().blood)
    return 0;
  const auto ground = wdynamic->landRay(near+Tempest::Vec3(0,100,0),1000);
  if(!ground.hasCol)
    return 0;
  BloodStains::Stain stain;
  stain.kind     = kind;
  stain.pos      = ground.v;
  stain.normal   = ground.n.length()>1e-4f ? Tempest::Vec3::normalize(ground.n) : Tempest::Vec3(0,1,0);
  stain.radiusCm = std::max(1.f,radiusCm);
  stain.indoor   = isIndoor(ground.v+Tempest::Vec3(0,50,0));
  stain.bodyId   = bodyId;
  switch(ground.mat) {
    case asset::MaterialGroup::EARTH: stain.surface = BloodStains::Surface::Earth; break;
    case asset::MaterialGroup::SNOW:  stain.surface = BloodStains::Surface::Snow;  break;
    default:                          stain.surface = BloodStains::Surface::Hard;  break;
    }
  return addBloodStain(stain);
  }

int64_t World::gameMinute() const {
  return traceTime(*this);
  }

std::string World::bodyTraceId(const Npc& body) const {
  return wname+":body:"+std::to_string(body.bodyTrace().id);
  }

std::array<Tempest::Vec3,6> World::bodySightPoints(const Npc& body) const {
  // Head, pelvis, hands and feet of the posed (ragdoll) skeleton, lifted off the ground;
  // a missing bone falls back to the body's centre height (Npc::mapBone).
  static const char* bones[] = {"BIP01 HEAD","BIP01 PELVIS","BIP01 L HAND","BIP01 R HAND","BIP01 L FOOT","BIP01 R FOOT"};
  std::array<Tempest::Vec3,6> points;
  for(size_t i=0;i<points.size();++i) {
    points[i]    = body.mapBone(bones[i]);
    points[i].y += BodyTraces::SightLiftCm;
    }
  return points;
  }

bool World::heroSeesBody(const Npc& hero, const Npc& body) const {
  // Any direction: the player turns the camera at will. Rays meet the landscape and
  // objects only, never bodies or people (DynamicWorld::ray).
  const auto eye = hero.mapHeadBone();
  for(const auto& point:bodySightPoints(body))
    if(!wdynamic->ray(eye,point).hasCol)
      return true;
  return false;
  }

bool World::isStoryNpcType(int32_t type) const {
  if(!storyNpcTypesRead) {
    storyNpcTypesRead = true;
    storyNpcTypes = rules().storyNpcTypes();
    }
  return BodyTraces::isStoryType(type,storyNpcTypes);
  }

BodyTraces::Body World::bodyRule(const Npc& body, const Npc* hero) const {
  BodyTraces::Body rule;
  rule.enabled      = Settings::physicsFlags().bodyTraces;
  rule.dead         = body.isDead();
  rule.player       = body.isPlayer();
  rule.clockFrom    = body.bodyTrace().id!=0 ? body.bodyTrace().clockFrom : -1;
  rule.now          = gameMinute();
  rule.heroDistance = hero!=nullptr ? (body.position()-hero->position()).length() : 0.f;
  rule.missionItems = body.inventory().hasMissionItems();
  rule.dragon       = guildTraits().has(body.guild(),GuildTraits::Dragon);
  rule.immortal     = body.isImmortal();
  rule.storyType    = isStoryNpcType(int32_t(body.handlePtr()->type));
  return rule;
  }

void World::sweepBodies() {
  // Once per game minute: bodies, then blood (a pool leaves with its body in the same minute).
  const auto now = gameMinute();
  if(now==bodySweepMinute)
    return;
  bodySweepMinute = now;
  sweepBodiesAt(now);
  sweepBloodStains();
  }

void World::sweepBloodStains() {
  const auto present = [this](uint32_t id) { return bodyInWorld(id); };
  BloodStains::sweep(blood,time().toInt(),Settings::physicsFlags().blood,present);
  }

void World::saveBloodStains(Serialize& fout) const {
  // Written with blood off too while ids were handed out: a later blood=1 must not reuse them.
  if(blood.empty() && nextBloodStainId==1)
    return;
  fout.setEntry("worlds/",wname,"/blood-stains");
  fout.write(uint32_t(0x31444C42),uint16_t(1),wname,uint32_t(blood.size()),nextBloodStainId);
  for(const auto& s:blood) {
    fout.write(s.id,uint8_t(s.kind),uint8_t(s.blood),uint8_t(s.surface),s.indoor,s.variant,
               s.pos,s.normal,s.dir,s.radiusCm,uint64_t(s.bornAt),s.bodyId);
    }
  }

void World::loadBloodStains(Serialize& fin) {
  // Read with blood off too (bloodStains() and the traces stay empty then): the stains and the
  // id counter come back when it is turned on again.
  if(!fin.setEntry("worlds/",wname,"/blood-stains"))
    return; // an older save has no blood: none
  try {
    uint32_t magic=0, count=0, next=0;
    uint16_t schema=0;
    std::string worldName;
    fin.read(magic,schema,worldName,count,next);
    if(magic!=0x31444C42 || schema!=1 || worldName!=wname || count>BloodStains::Limit) {
      Tempest::Log::e("blood stains: invalid saved entry, the world starts without blood");
      return;
      }
    const auto finite = [](const Tempest::Vec3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); };
    std::vector<BloodStains::Stain> stains;
    uint32_t last = 0;
    for(uint32_t i=0;i<count;++i) {
      BloodStains::Stain s;
      uint8_t kind=0, type=0, surface=0;
      uint64_t born=0;
      fin.read(s.id,kind,type,surface,s.indoor,s.variant,s.pos,s.normal,s.dir,s.radiusCm,born,s.bodyId);
      if(s.id==0 || kind>uint8_t(BloodStains::Kind::Smear) || type>uint8_t(BloodStains::Blood::Stone) ||
         surface>uint8_t(BloodStains::Surface::Snow) || born>uint64_t(INT64_MAX) || !finite(s.pos) ||
         !finite(s.normal) || !finite(s.dir) || !std::isfinite(s.radiusCm) || s.radiusCm<0)
        continue;
      s.kind    = BloodStains::Kind(kind);
      s.blood   = BloodStains::Blood(type);
      s.surface = BloodStains::Surface(surface);
      s.bornAt  = int64_t(born);
      last      = std::max(last,s.id);
      stains.push_back(s);
      }
    blood            = std::move(stains);
    nextBloodStainId = std::max(next!=0 ? next : 1u,last+1);
    }
  catch(const std::exception& e) {
    blood.clear();
    Tempest::Log::e("blood stains load: ",e.what());
    }
  }

void World::sweepBodiesAt(int64_t now) {
  // Rays only for bodies past their lifetime and away from the hero.
  const Npc* hero = player();
  // A body that reached ZS_Dead past Npc::onNoHealth (a script's AI_StartState(ZS_Dead)) gets
  // its record here, as a body of an older save does at loading: whatever the flag says.
  for(size_t i=0;i<wobj.npcCount();++i) {
    auto& npc = wobj.npc(i);
    if(&npc==hero || npc.bodyTrace().id!=0 || !npc.isDead())
      continue;
    Npc::BodyTrace trace;
    trace.id        = allocBodyTraceId();
    trace.clockFrom = now;
    npc.setBodyTrace(std::move(trace));
    }
  if(!Settings::physicsFlags().bodyTraces || hero==nullptr)
    return;
  // Stands and training hold their actors by pointer: an arena, navigation demos and any
  // bench but the one that asks for the sweep (body_traces) keep every body.
  if(SimHooks::arenaEnabled() || SimHooks::arenaFrozenWorld() || SimHooks::navDemosRunning() ||
     (Bench::isActive() && !Bench::bodySweepAllowed()))
    return;
  std::vector<Npc*> gone;
  for(size_t i=0;i<wobj.npcCount();++i) {
    auto& npc = wobj.npc(i);
    if(&npc==hero || !npc.isDead())
      continue;
    if(SimHooks::arenaIsActor(npc) || SimHooks::navDemosFullSimulation(npc) || BodyController::owns(npc))
      continue;
    auto rule = bodyRule(npc,hero);
    if(!BodyTraces::removableUnseen(rule))
      continue;
    rule.heroSees = heroSeesBody(*hero,npc);
    if(BodyTraces::removable(rule))
      gone.push_back(&npc);
    }
  for(auto* npc:gone) {
    const auto symbol = rules().symbolName(npc->instanceSymbol());
    Tempest::Log::i("body traces: ",bodyTraceId(*npc)," (",symbol.empty() ? std::string_view("?") : symbol,
                    ") leaves the world with its inventory");
    wobj.removeNpc(*npc);
    }
  }

void World::saveBodyTraces(Serialize& fout) const {
  fout.setEntry("worlds/",wname,"/body-traces");
  fout.write(uint32_t(0x31535442),uint16_t(1),wname,nextBodyTraceId);
  }

void World::loadBodyTraces(Serialize& fin) {
  nextBodyTraceId = 1;
  if(fin.setEntry("worlds/",wname,"/body-traces")) {
    try {
      uint32_t magic=0, next=0;
      uint16_t schema=0;
      std::string worldName;
      fin.read(magic,schema,worldName,next);
      if(magic==0x31535442 && schema==1 && worldName==wname && next!=0 && next!=uint32_t(-1))
        nextBodyTraceId = next; else
        Tempest::Log::e("body traces: invalid saved counter, continuing after the saved bodies");
      }
    catch(const std::exception& e) {
      Tempest::Log::e("body traces load: ",e.what());
      }
    }
  uint32_t last = 0;
  wobj.forEachStoredNpc([&](Npc& npc) {
    if(npc.isDead())
      last = std::max(last,npc.bodyTrace().id);
    });
  nextBodyTraceId = std::max(nextBodyTraceId,last+1);
  // Bodies of a save from before body traces: an identity now, in save order; the age
  // stays unknown (npc_view age: null) and the three-day lifetime starts at this load.
  const auto now = gameMinute();
  size_t legacy = 0;
  wobj.forEachStoredNpc([&](Npc& npc) {
    if(!npc.isDead() || npc.bodyTrace().id!=0)
      return;
    Npc::BodyTrace trace;
    trace.id        = nextBodyTraceId++;
    trace.clockFrom = now;
    npc.setBodyTrace(std::move(trace));
    ++legacy;
    });
  if(legacy>0)
    Tempest::Log::i("body traces: ",legacy," bodies of an older save; age unknown, lifetime from now");
  }

void World::updateStuckArrows(uint64_t dt) {
  for(auto i=stuckArrows.begin();i!=stuckArrows.end();) {
    // the arrow's effect fades, the arrow stays (graphics/itemview)
    i->mesh.tick(dt);
    if(!i->attached) {
      ++i;
      continue;
      }
    auto pose = i->movable.lock();
    if(pose==nullptr || pose->broken) {
      i = stuckArrows.erase(i);
      continue;
      }
    auto matrix = pose->transform;
    matrix.mul(i->local);
    i->mesh.setObjMatrix(matrix);
    ++i;
    }
  }

void World::saveStuckArrows(Serialize& fout) const {
  if(!Settings::physicsFlags().arrowSticking || (stuckArrows.empty() && nextArrowTraceId==1))
    return;
  std::vector<const StuckArrow*> pins;
  for(const auto& pin:stuckArrows) {
    auto pose = pin.movable.lock();
    if(pin.visual.empty() || (pin.attached && (pose==nullptr || pose->broken || pose->zenId==uint32_t(-1))))
      continue;
    pins.push_back(&pin);
    }
  fout.setEntry("worlds/",wname,"/stuck-arrows");
  fout.write(uint32_t(0x31524157),uint16_t(2),wname,uint32_t(pins.size()),nextArrowTraceId);
  for(const auto* pin:pins) {
    fout.write(pin->visual,pin->local,pin->attached);
    if(auto pose = pin->movable.lock(); pin->attached && pose!=nullptr)
      fout.write(pose->zenId,pose->visual,pose->origin);
    fout.write(pin->traceId,uint64_t(pin->appearedAt+1),pin->culprit,pin->surface,pin->sightPoint);
    }
  }

void World::loadStuckArrows(Serialize& fin) {
  if(!Settings::physicsFlags().arrowSticking || !fin.setEntry("worlds/",wname,"/stuck-arrows"))
    return;
  try {
    uint32_t magic=0,count=0;
    uint16_t schema=0;
    std::string worldName;
    fin.read(magic,schema,worldName,count);
    if(magic!=0x31524157 || (schema!=1 && schema!=2) || worldName!=wname || count>512)
      return;
    if(schema>=2) {
      uint64_t nextId=1;
      fin.read(nextId);
      if(nextId==0 || nextId==UINT64_MAX)
        return;
      nextArrowTraceId = nextId;
      }
    std::vector<StuckArrow> pins;
    for(uint32_t i=0;i<count;++i) {
      StuckArrow pin;
      fin.read(pin.visual,pin.local,pin.attached);
      pin.traceId = uint64_t(i)+1;
      pin.sightPoint = Tempest::Vec3(pin.local.at(3,0),pin.local.at(3,1),pin.local.at(3,2));
      bool matches=true;
      if(pin.attached) {
        uint32_t id=uint32_t(-1);
        std::string visual;
        Tempest::Matrix4x4 origin;
        fin.read(id,visual,origin);
        auto pose = wdynamic->movableVobPose(id);
        matches = pose!=nullptr && pose->visual==visual && PhysicsSave::sameTransform(pose->origin,origin);
        pin.movable = pose;
        if(const auto* rule = MovableVobs::classifyVisual(visual))
          pin.surface = rule->className;
        }
      if(schema>=2) {
        uint64_t appeared=0;
        fin.read(pin.traceId,appeared,pin.culprit,pin.surface,pin.sightPoint);
        pin.appearedAt = appeared>0 && appeared<=uint64_t(INT64_MAX) ? int64_t(appeared-1) : -1;
        }
      if(!matches || pin.visual.empty() || pin.visual.size()>512 || !PhysicsSave::validTransform(pin.local) ||
         pin.traceId==0 || pin.traceId==UINT64_MAX || pin.culprit.size()>512 || pin.surface.size()>64 ||
         !std::isfinite(pin.sightPoint.x) || !std::isfinite(pin.sightPoint.y) || !std::isfinite(pin.sightPoint.z))
        continue;
      // a loaded arrow has no effect: the save keeps none
      pin.mesh = ItemView(addView(pin.visual));
      if(pin.mesh.isEmpty())
        continue;
      pin.mesh.setObjMatrix(pin.local);
      nextArrowTraceId = std::max(nextArrowTraceId,pin.traceId+1);
      pins.push_back(std::move(pin));
      }
    stuckArrows = std::move(pins);
    updateStuckArrows();
    }
  catch(const std::exception& e) {
    Tempest::Log::e("world arrows load: ",e.what());
    }
  }

uint32_t World::mobsiId(const Interactive* ptr) const {
  return wobj.mobsiId(ptr);
  }

Interactive* World::mobsiById(uint32_t id) {
  if(id<wobj.mobsiCount())
    return &wobj.mobsi(id);
  return nullptr;
  }

uint32_t World::itmId(const void *ptr) const {
  return wobj.itmId(ptr);
  }

Item *World::itmById(uint32_t id) {
  if(id<wobj.itmCount())
    return &wobj.itm(id);
  return nullptr;
  }

modkit::EntityId World::allocEntityId() {
  if(auto* gen = GameHost::inst().sessionModIds(game))
    return gen->allocEntity();
  return fallbackModIds.allocEntity();
  }

void World::observeEntityId(modkit::EntityId id) {
  if(auto* gen = GameHost::inst().sessionModIds(game))
    gen->observeEntity(id); else
    fallbackModIds.observeEntity(id);
  }

modkit::ItemUid World::allocItemUid() {
  if(auto* gen = GameHost::inst().sessionModIds(game))
    return gen->allocItem();
  return fallbackModIds.allocItem();
  }

void World::observeItemUid(modkit::ItemUid uid) {
  if(auto* gen = GameHost::inst().sessionModIds(game))
    gen->observeItem(uid); else
    fallbackModIds.observeItem(uid);
  }

modkit::ContentRegistry& World::contentRegistry() {
  if(auto* reg = GameHost::inst().sessionContentRegistry(game))
    return *reg;
  return fallbackRegistry;
  }

const modkit::ContentRegistry& World::contentRegistry() const {
  if(const auto* reg = GameHost::inst().sessionContentRegistry(game))
    return *reg;
  return fallbackRegistry;
  }

modkit::ModHost* World::modHost() {
  return GameHost::inst().sessionModHost(game);
  }

const modkit::ModHost* World::modHost() const {
  return GameHost::inst().sessionModHost(game);
  }

void World::syncModQuest(const modkit::QuestRuntimeState& quest, std::string_view newEntry) {
  GameHost::inst().syncModQuest(game, quest, newEntry);
  }

bool World::setModNpcRoutine(Npc& npc, std::string_view routineName) {
  return GameHost::inst().setModNpcRoutine(game, npc, routineName);
  }

void World::runEffect(Effect&& e) {
  wobj.runEffect(std::move(e));
  }

void World::stopEffect(const VisualFx& root) {
  auto* vfx = &root;
  while(vfx!=nullptr) {
    globFx->stopEffect(*vfx);
    vfx = vfx->emFXCreate;
    }
  wobj.stopEffect(root);
  }

GlobalFx World::addGlobalEffect(std::string_view what, uint64_t len, const std::string* argv, size_t argc) {
  return globFx->startEffect(what,len,argv,argc);
  }

MeshObjects::Mesh World::addView(std::string_view visual) const {
  return addView(visual,0,0,0);
  }

MeshObjects::Mesh World::addView(std::string_view visual, int32_t headTex, int32_t teetTex, int32_t bodyColor) const {
  if(Resources::isHeadless()) {
    if(auto mesh=Resources::loadMesh(visual))
      return MeshObjects::Mesh(cpuObjects,*mesh,headTex,teetTex,bodyColor,false);
    return MeshObjects::Mesh();
    }
  return view()->addView(visual,headTex,teetTex,bodyColor);
  }

MeshObjects::Mesh World::addView(const ItemRecord& itm) {
  if(Resources::isHeadless())
    return addView(itm.visual,itm.material,0,itm.material);
  return view()->addView(itm.visual,itm.material,0,itm.material);
  }

MeshObjects::Mesh World::addView(const ProtoMesh* visual) {
  if(Resources::isHeadless())
    return visual!=nullptr ? MeshObjects::Mesh(cpuObjects,*visual,0,0,0,false) : MeshObjects::Mesh();
  return view()->addView(visual);
  }

MeshObjects::Mesh World::addAtachView(const ProtoMesh::Attach& visual, const int32_t version) {
  if(Resources::isHeadless())
    return MeshObjects::Mesh(cpuObjects,visual,version,false);
  return view()->addAtachView(visual,version);
  }

MeshObjects::Mesh World::addStaticView(const ProtoMesh* visual, bool staticDraw) {
  if(Resources::isHeadless())
    return visual!=nullptr ? MeshObjects::Mesh(cpuObjects,*visual,0,0,0,staticDraw) : MeshObjects::Mesh();
  return view()->addStaticView(visual,staticDraw);
  }

MeshObjects::Mesh World::addStaticView(std::string_view visual) {
  if(Resources::isHeadless())
    return addStaticView(Resources::loadMesh(visual),true);
  return view()->addStaticView(visual);
  }

MeshObjects::Mesh World::addDecalView(const asset::VisualDecal& decal) {
  if(Resources::isHeadless())
    return MeshObjects::Mesh();
  return view()->addDecalView(decal);
  }

LightGroup::Light World::addLight(const asset::VLight& vob) {
  if(Resources::isHeadless())
    return LightGroup::Light();
  return view()->addLight(vob, tickCount());
  }

LightGroup::Light World::addLight(const asset::LightPreset& preset) {
  if(Resources::isHeadless())
    return LightGroup::Light();
  return view()->addLight(preset, tickCount());
  }

LightGroup::Light World::addLight(std::string_view preset) {
  if(Resources::isHeadless())
    return LightGroup::Light();
  return view()->addLight(preset, tickCount());
  }

void World::updateAnimation(uint64_t dt) {
  wobj.updateAnimation(dt);
  if(wdynamic!=nullptr)
    wdynamic->finishCloth();
  if(wview!=nullptr && FoliageActors::enabled()) {
    std::array<Tempest::Vec4,FoliageActors::MaxActors> packed = {};
    uint32_t count = 0;
    if(npcPlayer!=nullptr) {
      const auto p = npcPlayer->position();
      const auto c = npcPlayer->navigationCapsule();
      const auto hero = FoliageActors::packCapsule(p, c.x, c.y);
      std::vector<FoliageActors::Candidate> near;
      wobj.detectNpc(p.x, p.y, p.z, FoliageActors::MaxRangeCm, [&](Npc& n) {
        if(&n==npcPlayer || n.isDead())
          return;
        const auto np = n.position();
        const auto d  = np - p;
        const auto nc = n.navigationCapsule();
        near.push_back({FoliageActors::packCapsule(np, nc.x, nc.y), d.quadLength()});
        });
      count = FoliageActors::select(&hero, near.data(), near.size(), packed);
      }
    wview->setFoliageActors(packed.data(), count);
    }
  }

void World::catchUpAnimation() {
  updateSocietyInterest();
  wobj.catchUpAnimation();
  if(societyProjection)
    societyProjection->writeProfile();
  }

void World::resetPositionToTA() {
  wobj.resetPositionToTA();
  }

std::unique_ptr<Npc> World::takeHero() {
  return wobj.takeNpc(npcPlayer);
  }

Item* World::findItemByInstance(size_t instance, size_t n) {
  return wobj.findItemByInstance(instance,n);
  }

Npc *World::findNpcByInstance(size_t instance, size_t n) {
  return wobj.findNpcByInstance(instance,n);
  }

std::string_view World::roomAt(const Tempest::Vec3& p) {
  if(bsp.nodes.empty())
    return "";

  const auto* node=&bsp.nodes[0];

  while(true) {
    const auto v    = node->plane;
    float        sgn  = v.x*p.x + v.y*p.y + v.z*p.z - v.w;
    uint32_t     next = (sgn>0) ? uint32_t(node->front_index) : uint32_t(node->back_index);
    if(next>=bsp.nodes.size())
      break;

    node = &bsp.nodes[next];
    }

  if(node->bbox.min.x <= p.x && p.x <node->bbox.max.x &&
     node->bbox.min.y <= p.y && p.y <node->bbox.max.y &&
     node->bbox.min.z <= p.z && p.z <node->bbox.max.z) {
    return roomAt(*node);
    }

  return "";
  }

std::string_view World::roomAt(const asset::BspNode& node) {
  const std::string* ret=nullptr;
  size_t       count=0;
  auto         id = &node-bsp.nodes.data();(void)id;

  for(auto& i:bsp.sectors) {
    for(auto r:i.node_indices)
      if(r<bsp.leaf_node_indices.size()){
        size_t idx = bsp.leaf_node_indices[r];
        if(idx>=bsp.nodes.size())
          continue;
        if(&bsp.nodes[idx]==&node) {
          ret = &i.name;
          count++;
          }
        }
    }
  if(count==1) {
    // TODO: portals
    return *ret;
    }
  static std::string empty;
  return empty;
  }

bool World::isIndoor(const Tempest::Vec3& point) const {
  return windRooms.isIndoor(point);
  }

auto World::bspBounds() const -> std::pair<Tempest::Vec3,Tempest::Vec3> {
  if(bsp.nodes.empty())
    return {};
  const auto& b=bsp.nodes[0].bbox;
  return {Tempest::Vec3(b.min.x,b.min.y,b.min.z),Tempest::Vec3(b.max.x,b.max.y,b.max.z)};
  }

World::BspSector* World::portalAt(std::string_view tag) {
  if(tag.empty())
    return nullptr;

  for(size_t i=0;i<bsp.sectors.size();++i)
    if(bsp.sectors[i].name==tag)
      return &bsp.sectorsData[i];
  return nullptr;
  }

void World::scaleTime(uint64_t& dt) {
  globFx->scaleTime(dt);
  }

void World::tick(uint64_t dt) {
  wdynamic->setTraceTime(traceTime(*this));
  wdynamic->setFurniturePartsEnabled(Settings::physicsFlags().furnitureParts);
  wdynamic->setMovableVobsEnabled(Settings::physicsFlags().movableVobs);
  wdynamic->setPhysicsNoiseEnabled(Settings::physicsFlags().physicsNoise);
  wdynamic->setDestructionEnabled(Settings::physicsFlags().destruction);
  wdynamic->setBuoyancyEnabled(Settings::physicsFlags().buoyancy);
  wdynamic->setClothEnabled(Settings::physicsFlags().cloth);
  wdynamic->setItemWakeEnabled(Settings::physicsFlags().itemWake);
  wdynamic->setItemDeepestContactEnabled(Settings::physicsFlags().itemDeepestContact);
  wdynamic->setRagdollBirthGuardEnabled(Settings::physicsFlags().ragdollBirthGuard);
  if(!Settings::physicsFlags().arrowSticking)
    stuckArrows.clear();
  static bool doTicks=true;
  if(!doTicks)
    return;
  if(residents)
    residents->tick(*this);
  if(societyProjection) {
    societyProjection->writeProfile();
    if(!societyProjection->advance(*this)) {
      societyProjection->wakeAll(*this);
      societyProjection.reset();
      }
    }
  tickSpellFields(dt);
  { FrameProfile::Scope timing(FrameProfile::Zone::WorldLogic); wobj.tick(dt,dt); }
  { FrameProfile::Scope timing(FrameProfile::Zone::Prepare); wobj.prepareRagdolls(); }
  if(const auto* pl=player())
    wdynamic->setFragmentObserver(pl->position());
  tickElemental(dt);
  { FrameProfile::Scope timing(FrameProfile::Zone::Physics); wdynamic->tick(dt,true); }
  updateStuckArrows(dt);
  { FrameProfile::Scope timing(FrameProfile::Zone::Sync); wobj.syncRagdolls(); }
  tickClothGpu(dt);
  sweepBodies();
  if(societyProjection)
    societyProjection->sample(*this);
  FrameProfile::Scope timing(FrameProfile::Zone::WorldMisc);
  if(auto pl = player(); pl!=nullptr && !SimHooks::arenaFrozenWorld())
    wsound.tick(*pl);
  globFx->tick(dt);
  }

uint64_t World::implTickCount() const {
  return GameHost::inst().sessionTickCount(game);
  }

void World::setDayTime(int32_t h, int32_t min) {
  wobj.releaseSocietyWalks();
  wobj.wakeAllFarIdle();
  // The script sets the clock and repositions all native routines; the startup projection
  // cannot follow that discontinuity from its captured world.
  if(societyProjection) {
    Tempest::Log::i("Society shadow stopped: native routine placement reset");
    societyProjection->wakeAll(*this);
    societyProjection.reset();
    }
  gtime now     = GameHost::inst().sessionTime(game);
  auto  day     = now.day();
  gtime dayTime = now.timeInDay();
  gtime next    = gtime(h,min);

  if(dayTime<=next){
    GameHost::inst().setSessionTime(game,gtime(day,h,min));
    } else {
    GameHost::inst().setSessionTime(game,gtime(day+1,h,min));
    }
  wobj.resetPositionToTA();
  }

gtime World::time() const {
  return GameHost::inst().sessionTime(game);
  }

Focus World::validateFocus(const Focus &def) {
  Focus ret = def;
  ret.npc         = wobj.validateNpc(ret.npc);
  ret.interactive = wobj.validateInteractive(ret.interactive);
  ret.item        = wobj.validateItem(ret.item);

  return ret;
  }

Focus World::findFocus(const Npc &pl, const Focus& def) {
  auto  opt      = WorldObjects::NoFlg;
  auto  collAlgo = TARGET_COLLECT_FOCUS;
  auto  collType = TARGET_TYPE_ALL;
  auto& policy   = searchPolicy(pl,collAlgo,collType,opt);

  WorldObjects::SearchOpt optNpc {policy.npc_range1,  policy.npc_range2,  policy.npc_azi,  collAlgo, collType, opt};
  WorldObjects::SearchOpt optMob {policy.mob_range1,  policy.mob_range2,  policy.mob_azi,  collAlgo};
  WorldObjects::SearchOpt optItm {policy.item_range1, policy.item_range2, policy.item_azi, collAlgo, collType};

  if(pl.weaponState()==WeaponState::NoWeapon) {
    // used only for dialogs it seems
    optNpc.rangeMax = std::max(optNpc.rangeMax, policy.npc_longrange);
    }

  auto n     = policy.npc_prio <0 ? nullptr : wobj.findNpcNear    (pl,def.npc,        optNpc);
  auto it    = policy.item_prio<0 ? nullptr : wobj.findItem       (pl,def.item,       optItm);
  auto inter = policy.mob_prio <0 ? nullptr : wobj.findInteractive(pl,def.interactive,optMob);
  auto ws = pl.weaponState();
  if(ws==WeaponState::Bow || ws==WeaponState::CBow) {
    optMob.flags = WorldObjects::SearchFlg(WorldObjects::FcOverride | WorldObjects::NoRay);
    inter = wobj.findInteractive(pl,def.interactive,optMob);
    }

  if(policy.npc_prio>=policy.item_prio &&
     policy.npc_prio>=policy.mob_prio) {
    if(n)
      return Focus(*n);
    if(policy.item_prio>=policy.mob_prio && it)
      return Focus(*it);
    return inter ? Focus(*inter) : Focus();
    }

  if(policy.mob_prio>=policy.item_prio &&
     policy.mob_prio>=policy.npc_prio) {
    if(inter)
      return Focus(*inter);
    if(policy.npc_prio>=policy.item_prio && n)
      return Focus(*n);
    return it ? Focus(*it) : Focus();
    }

  if(policy.item_prio>=policy.mob_prio &&
     policy.item_prio>=policy.npc_prio) {
    if(it)
      return Focus(*it);
    if(policy.npc_prio>=policy.mob_prio && n)
      return Focus(*n);
    return inter ? Focus(*inter) : Focus();
    }

  return Focus();
  }

Focus World::findFocus(const Focus &def) {
  if(npcPlayer==nullptr || npcPlayer->interactive()!=nullptr)
    return Focus();
  return findFocus(*npcPlayer,def);
  }

bool World::testFocusNpc(Npc* def) {
  auto  opt      = WorldObjects::NoFlg;
  auto  collAlgo = TARGET_COLLECT_FOCUS;
  auto  collType = TARGET_TYPE_ALL;
  auto& policy   = searchPolicy(*npcPlayer,collAlgo,collType,opt);

  WorldObjects::SearchOpt optNpc{policy.npc_range1, policy.npc_range2, policy.npc_azi, collAlgo, collType, opt};
  return wobj.testFocusNpc(*npcPlayer,def,optNpc);
  }

Interactive *World::availableMob(const Npc &pl, std::string_view name) {
  return wobj.availableMob(pl,name);
  }

Interactive* World::findInteractive(const Npc& pl) {
  WorldObjects::SearchOpt optMvMob;
  optMvMob.rangeMax = 100;
  optMvMob.flags    = WorldObjects::SearchFlg::NoAngle;

  return wobj.findInteractive(pl,nullptr,optMvMob);
  }

void World::triggerEvent(const TriggerEvent &e) {
  wobj.triggerEvent(e);
  }

void World::execTriggerEvent(const TriggerEvent& e) {
  if(e.timeBarrier > this->tickCount()) {
    triggerEvent(std::move(e));
    return;
    }

  bool emitted = wobj.execTriggerEvent(e);
  if(!emitted) {
    emitted = wsound.execTriggerEvent(e);
    }

  if(!emitted) {
    if(e.target=="EVT_LEFT_ROOM_01_TRAP_MOVER_FOR_DMG_MASTER" ||
       e.target=="EVT_LEFT_UP_01_TOGGLE_TRIGGER_01" ||
       e.target=="EVT_RIGHT_ROOM_01_SPAWN_ROT_02_SOUND" ||
       e.target=="NULL")
      return; // known problem on dragonisland.zen, skip for now
    Tempest::Log::d("unable to process trigger: \"",e.target,"\"");
    }
  }

void World::enableDefTrigger(AbstractTrigger& t) {
  wobj.enableDefTrigger(t);
  }

void World::enableTicks(AbstractTrigger& t) {
  wobj.enableTicks(t);
  }

void World::disableTicks(AbstractTrigger& t) {
  wobj.disableTicks(t);
  }

void World::setCurrentCs(CsCamera* cs) {
  wobj.setCurrentCs(cs);
  }

CsCamera* World::currentCs() const {
  return wobj.currentCs();
  }

bool World::isCutsceneLock() const {
  if(auto cs = wobj.currentCs())
    return !cs->isPlayerMovable();
  return false;
  }

void World::enableCollizionZone(CollisionZone& z) {
  wobj.enableCollizionZone(z);
  }

void World::disableCollizionZone(CollisionZone& z) {
  wobj.disableCollizionZone(z);
  }

void World::triggerChangeWorld(std::string_view world, std::string_view wayPoint) {
  GameHost::inst().changeWorld(game,world,wayPoint);
  }

void World::setMobRoutine(gtime time, std::string_view scheme, int32_t state) {
  wobj.setMobRoutine(time,scheme,state);
  }

void World::marchInteractives(DbgPainter &p) const {
  wobj.marchInteractives(p);
  }

void World::marchPoints(DbgPainter& p) const {
  wmatrix->marchPoints(p);
  }

void World::marchCsCameras(DbgPainter& p) const {
  wobj.marchCsCameras(p);
  }

void World::drawMeleeShadow(DbgPainter& p) const {
  wobj.drawMeleeShadow(p);
  }

void World::drawVobBoxNpcNear(DbgPainter& p) const {
  wobj.drawVobBoxNpcNear(p);
  }

AiOuputPipe *World::openDlgOuput(Npc &player, Npc &npc) {
  return GameHost::inst().openDlgOuput(player,npc);
  }

void World::aiOutputSound(Npc &player, std::string_view msg) {
  wsound.aiOutput(player.position(),msg);
  }

bool World::isInDialog() const {
  return GameHost::inst().isInDialog();
  }

bool World::isTargeted(Npc& npc) {
  return wobj.isTargeted(npc);
  }

Npc *World::addNpc(std::string_view name, std::string_view at) {
  size_t id = rules().findSymbolIndex(name);
  if(id==size_t(-1))
    return nullptr;
  return wobj.addNpc(id,at);
  }

Npc *World::addNpc(size_t npcInstance, std::string_view at) {
  return wobj.addNpc(npcInstance,at);
  }

Npc* World::addNpc(size_t npcInstance, const Tempest::Vec3& at) {
  return wobj.addNpc(npcInstance,at);
  }

void World::removeNpc(Npc& npc) {
  return wobj.removeNpc(npc);
  }

Item *World::addItem(size_t itemInstance, std::string_view at) {
  return wobj.addItem(itemInstance,at);
  }

Item* World::addItem(const asset::VItem& vob) {
  return wobj.addItem(vob);
  }

Item* World::addItem(size_t itemInstance, const Tempest::Vec3& pos) {
  return wobj.addItem(itemInstance, pos);
  }

Item* World::addItemDyn(size_t itemInstance, const Tempest::Matrix4x4& pos, size_t owner) {
  return wobj.addItemDyn(itemInstance, pos, owner);
  }

std::unique_ptr<Item> World::takeItem(Item &it) {
  return wobj.takeItem(it);
  }

void World::removeItem(Item& it) {
  wobj.removeItem(it);
  }

size_t World::hasItems(std::string_view tag, size_t itemCls) {
  return wobj.hasItems(tag,itemCls);
  }

void World::applySpellImpact(int32_t spellId, const Tempest::Vec3& point, Npc* caster, Npc* target) {
  using namespace Tempest;
  if(!Settings::physicsFlags().spellPhysics)
    return;
  const auto kind = rules().physicalSpell(spellId);
  const bool wind = kind==::PhysicalSpell::WindFist;
  if(!wind && kind!=::PhysicalSpell::Fireball)
    return;
  if(wind && caster==nullptr)
    return;
  const Vec3 center = wind ? caster->collosionCenter() : point;
  const float radius = wind ? 1000.f : 400.f;
  auto forward = point-center;
  if(forward.length()<1.e-3f && caster!=nullptr)
    forward = Vec3(std::cos(caster->rotationRad()),0,std::sin(caster->rotationRad()));
  if(forward.length()>1.e-3f)
    forward = Vec3::normalize(forward);
  auto clearPath = [&](const Vec3& to) {
    const auto delta = to-center;
    if(delta.length()<4.f)
      return true;
    const auto hit = physic()->ray(center+Vec3::normalize(delta)*2.f,to);
    return !hit.hasCol || (hit.v-to).length()<8.f;
    };
  auto impulseAt = [&](const Vec3& to, bool testOcclusion=true) {
    const auto delta = to-center;
    const float distance = delta.length();
    if(distance>=radius || (testOcclusion && !clearPath(to)))
      return Vec3();
    const auto radial = distance>1.e-3f ? delta/distance : Vec3(0,1,0);
    if(wind && Vec3::dotProduct(radial,forward)<0.819152f) // 35 degree cone
      return Vec3();
    const float falloff = 1.f-distance/radius;
    auto direction = wind ? forward+Vec3(0,0.35f,0) : radial+Vec3(0,0.35f,0);
    return Vec3::normalize(direction)*((wind ? 450.f : 300.f)*falloff);
    };
  size_t npcHits = 0, itemHits = 0;
  detectNpc(center,radius,[&](Npc& npc) {
    if(&npc==caster || (wind && &npc!=target))
      return;
    const auto impulse = impulseAt(npc.collosionCenter());
    // A heavy creature resists this finite wind impulse. The threshold is a
    // delta velocity, so object scale and species mass use the same rule.
    if(impulse.quadLength()<=0.f || (wind && impulse.length()/npc.physicsMass()<1.f))
      return;
    if(!npc.addSpellImpulse(impulse,true,caster))
      return;
    ++npcHits;
    if(Bench::isActive()) {
      const auto who = Bench::who(&npc);
      char buf[256];
      std::snprintf(buf,sizeof(buf),"spell physics %s %.*s mass %.9g impulse %.9g %.9g %.9g",
                    wind ? "wind" : "fireball",int(who.size()),who.data(),double(npc.physicsMass()),
                    double(impulse.x),double(impulse.y),double(impulse.z));
      Bench::note(buf);
      }
    });
  detectItem(center,radius,[&](Item& item) {
    const auto impulse = impulseAt(item.midPosition());
    if(impulse.quadLength()>0.f && item.addSpellImpulse(impulse,caster))
      ++itemHits;
    });
  const auto vobHits = physic()->applyMovableVobImpulse(center,radius,[&](const Vec3& to, float mass) {
    auto impulse = impulseAt(to,false);
    // Small vessels should scatter through the room. The same finite blast
    // impulse as furniture would launch a light cup at kilometres per second.
    const float limit = mass*10.f; // at most 10 m/s of added velocity
    const float length = impulse.length();
    if(length>limit)
      impulse *= limit/length;
    return impulse;
    },caster);
  if(Bench::isActive()) {
    char buf[256];
    std::snprintf(buf,sizeof(buf),"spell physics impact id %d at %.9g %.9g %.9g npc %zu items %zu vobs %zu",
                  spellId,double(point.x),double(point.y),double(point.z),npcHits,itemHits,vobHits);
    Bench::note(buf);
    }
  }

void World::startSpellField(int32_t spellId, const Tempest::Vec3& point, Npc* caster, Npc* target) {
  if(!Settings::physicsFlags().spellPhysics ||
     rules().physicalSpell(spellId)!=::PhysicalSpell::Whirlwind)
    return;
  const int seconds = rules().whirlwindDuration();
  if(spellFields.size()>=16)
    spellFields.erase(spellFields.begin());
  spellFields.push_back({point,caster,target,tickCount()+uint64_t(seconds)*1000,spellId});
  if(Bench::isActive()) {
    char buf[192];
    std::snprintf(buf,sizeof(buf),"spell physics field start id %d at %.9g %.9g %.9g duration %d",
                  spellId,double(point.x),double(point.y),double(point.z),seconds);
    Bench::note(buf);
    }
  }

void World::tickSpellFields(uint64_t dt) {
  using namespace Tempest;
  if(!Settings::physicsFlags().spellPhysics) {
    spellFields.clear();
    return;
    }
  for(auto i=spellFields.begin();i!=spellFields.end();) {
    if(tickCount()<i->until) {
      ++i;
      continue;
      }
    if(Bench::isActive()) {
      char buf[192];
      std::snprintf(buf,sizeof(buf),"spell physics field end id %d at %.9g %.9g %.9g",i->spellId,
                    double(i->center.x),double(i->center.y),double(i->center.z));
      Bench::note(buf);
      }
    i = spellFields.erase(i);
    }
  const float seconds = float(std::min<uint64_t>(dt,50))*0.001f;
  if(seconds<=0.f)
    return;
  for(const auto& field:spellFields) {
    auto* caster = wobj.validateNpc(field.caster);
    auto impulseAt = [&](const Vec3& position) {
      const auto r = position-field.center;
      const float distance = Vec3(r.x,0,r.z).length();
      if(distance>=350.f || r.y>400.f || r.y< -100.f)
        return Vec3();
      const auto from = field.center+Vec3(0,75,0);
      if(physic()->ray(from,position+Vec3(0,30,0)).hasCol)
        return Vec3();
      const float falloff = 1.f-distance/350.f;
      // World-space force in newtons: lift loses strength above the vortex,
      // while the horizontal component turns inward and around its centre.
      const Vec3 force(-r.z*4.f-r.x*2.f+80.f,
                       std::clamp(1800.f-r.y*6.f,-750.f,1800.f),
                       r.x*4.f-r.z*2.f);
      return force*(seconds*falloff);
      };
    detectNpc(field.center,550.f,[&](Npc& npc) {
      if(&npc==field.target && &npc!=field.caster)
        npc.addSpellImpulse(impulseAt(npc.position()),false,caster);
      });
    detectItem(field.center,550.f,[&](Item& item) {
      const auto impulse = impulseAt(item.position());
      if(impulse.quadLength()>0.f)
        item.addSpellImpulse(impulse,caster);
      });
    }
  }

Bullet& World::shootSpell(const Item &itm, const Npc &npc, const Npc *target) {
  Tempest::Vec3   dir     = {1.f,0.f,0.f};
  auto            pos     = npc.collosionCenter();
  const VisualFx* vfx     = rules().spellVfx(itm.spellId());
  float           tgRange = vfx==nullptr ? 0 : vfx->emTrjTargetRange;

  if(target!=nullptr) {
    auto tgPos = target->collosionCenter();
    if(vfx!=nullptr && !vfx->emTrjOriginNode.empty()) {
      pos = npc.mapBone(vfx->emTrjOriginNode);
      }
    if(vfx!=nullptr && !vfx->emTrjTargetNode.empty()) {
      tgPos = target->mapBone(vfx->emTrjTargetNode);
      }
    dir = tgPos-pos;
    } else {
    float a = npc.rotationRad();
    dir.x = std::cos(a);
    dir.z = std::sin(a);
    pos  = npc.mapWeaponBone();
    }

  auto& b = wobj.shootBullet(itm, pos, dir, tgRange, DynamicWorld::spellSpeed);
  b.setTarget(target);
  return b;
  }

Tempest::Vec3 World::bulletVelocity(const Tempest::Vec3& from, const Tempest::Vec3& to) {
  Tempest::Vec3 dir = to - from;

  float lxz   = std::sqrt(dir.x*dir.x+0*0+dir.z*dir.z);
  float speed = DynamicWorld::bulletSpeed;
  float t     = lxz/speed;

  dir/=t;
  dir.y += 0.5f*DynamicWorld::gravity*t;
  return dir;
  }

Bullet& World::shootBullet(const Item &itm, const Npc &npc, const Npc *target, const Interactive* inter) {
  Tempest::Vec3 dir = {1.f,0.f,0.f};
  auto          pos = npc.mapWeaponBone();

  if(target!=nullptr) {
    dir = bulletVelocity(pos,target->collosionCenter());
    } else
  if(inter!=nullptr) {
    dir = bulletVelocity(pos,inter->position());
    } else {
    float a = npc.rotationRad();
    dir.x = std::cos(a);
    dir.z = std::sin(a);
    }

  auto& b = wobj.shootBullet(itm, pos, dir, 0, DynamicWorld::bulletSpeed);
  b.setTarget(target);
  return b;
  }

Bullet& World::shootArrow(const Item& itm, const Tempest::Vec3& pos, const Tempest::Vec3& dir, float speed) {
  auto& b = wobj.shootBullet(itm, pos, dir, 0, speed);
  b.setTarget(nullptr);
  return b;
  }

bool World::hasActiveProjectileFrom(const Npc& npc) const {
  return wobj.hasActiveProjectileFrom(npc);
  }

void World::sendPassivePerc(Npc &self, Npc &other, int32_t perc) {
  wobj.sendPassivePerc(self,other,nullptr,nullptr,perc);
  }

void World::sendPassivePerc(Npc& self, Npc& other, Npc& victim, int32_t perc, std::shared_ptr<HeroDeed> deed) {
  wobj.sendPassivePerc(self,other,&victim,nullptr,perc,std::move(deed));
  }

void World::sendPassivePerc(Npc& self, Npc& other, Npc& victim, Item& item, int32_t perc) {
  wobj.sendPassivePerc(self,other,&victim,&item,perc);
  }

void World::sendPassivePerc(Npc &self, Npc &other, Item& item, int32_t perc, std::shared_ptr<HeroDeed> deed) {
  wobj.sendPassivePerc(self,other,nullptr,&item,perc,std::move(deed));
  }

void World::sendImmediatePerc(Npc& self, Npc& other, Npc& victim, int32_t perc) {
  wobj.sendImmediatePerc(self,other,victim,nullptr,perc);
  }

void World::sendImmediatePerc(Npc& self, Npc& other, Npc& victim, Item& item, int32_t perc) {
  wobj.sendImmediatePerc(self,other,victim,&item,perc);
  }

Sound World::addWeaponHitEffect(Npc& src, const Bullet* srcArrow, Npc& reciver) {
  auto p0 = src.centerPosition();
  auto p1 = reciver.centerPosition();

  Tempest::Matrix4x4 pos;
  pos.identity();
  pos.translate((p0+p1)*0.5f);

  const char* armor = "FL";
  if(auto a = reciver.currentArmor()) {
    auto m = ItemMaterial(a->handle().material);
    // NOTE: in vanilla only those sfx are defined for armor
    if(m==ItemMaterial::MAT_METAL || m==ItemMaterial::MAT_WOOD)
      armor = materialTag(m);
    }

  if(srcArrow!=nullptr && !srcArrow->isSpell()) {
    auto m = ItemMaterial(srcArrow->itemMaterial());
    return addHitEffect(materialTag(m),armor,"IAM",pos);
    }

  if(auto w = src.inventory().activeWeapon()) {
    auto m = ItemMaterial(w->handle().material);
    return addHitEffect(materialTag(m),armor,"IAM",pos);
    }

  if(src.isMonster())
    return addHitEffect("JA",armor,"MAM",pos); else
    return addHitEffect("FI",armor,"MAM",pos);
  }

Sound World::addLandHitEffect(ItemMaterial src, asset::MaterialGroup reciver, const Tempest::Matrix4x4& pos) {
  // IHI - item hits item
  // IHL - Item hits Level
  return addHitEffect(materialTag(src),materialTag(reciver),"IHL",pos);
  }

void World::emitPhysicsNoise(const PhysicsNoise& noise) {
  // Gothic has no CS_IHL_CL_* instances. Its existing clay contact samples are
  // named for the reverse pair (wood/metal/stone hitting clay).
  const auto surface = noise.surface==asset::MaterialGroup::UNDEFINED || noise.surface==asset::MaterialGroup::NONE ?
                       "ST" : materialTag(noise.surface);
  const auto claySurface = noise.surface==asset::MaterialGroup::WOOD ? "WO" :
                           noise.surface==asset::MaterialGroup::METAL ? "ME" : "ST";
  const bool splash = noise.surface==asset::MaterialGroup::WATER;
  // Reuse the native splash sample already used by MoveAlgo::emitWaterSplash.
  std::string name = splash ? "CS_INTRO_WATERSPLASH.WAV" :
                     noise.material==MAT_CLAY ? std::string("CS_IHL_")+claySurface+"_CL.wav" :
                                               std::string("CS_IHL_")+materialTag(noise.material)+'_'+surface;
  auto sound = Sound(*this,Sound::T_Regular,name,noise.position,noise.radius,false);
  // Some Gothic installations reference clay samples without shipping them.
  // Reuse the existing vessel impact in that case, keeping the event's material.
  if(sound.isEmpty() && noise.material==MAT_CLAY && !splash) {
    name = std::string("CS_IHL_GL_")+surface;
    sound = Sound(*this,Sound::T_Regular,name,noise.position,noise.radius,false);
    }
  sound.setVolume(sound.volume()*noise.volume);
  sound.play();
  if(Bench::isActive() || Bench::isPhysicsNoiseDebug())
    Bench::physicsNoise(noise,name,!sound.isEmpty());
  if(wview!=nullptr && noise.what.size()>=6 && noise.what.compare(noise.what.size()-6, 6, " break")==0) {
    wview->emitBreakDebris(noise.position, noise.surface, noise.impulse);
    if(noise.what.size()>=12 && noise.what.compare(noise.what.size()-12, 12, " frost break")==0)
      wview->emitGpuParticles(GpuPfx::preset(GpuPfx::Kind::DebrisIce, noise.position + Tempest::Vec3(0.f, 18.f, 0.f), 84u));
    else if(noise.what.size()>=11 && noise.what.compare(noise.what.size()-11, 11, " burn break")==0)
      wview->emitGpuParticles(GpuPfx::preset(GpuPfx::Kind::Embers, noise.position + Tempest::Vec3(0.f, 20.f, 0.f), 48u));
    }
  wobj.emitPhysicsNoise(noise);
  }

Sound World::addWeaponBlkEffect(ItemMaterial src, ItemMaterial reciver, const Tempest::Matrix4x4& pos) {
  // IAI - item attacks item
  return addHitEffect(materialTag(src),materialTag(reciver),"IAI",pos);
  }

Sound World::addHitEffect(std::string_view src, std::string_view dst, std::string_view scheme, const Tempest::Matrix4x4& pos) {
  Tempest::Vec3 pos3;
  pos.project(pos3);

  string_frm sound("CS_",scheme,'_',src,'_',dst);
  auto ret = Sound(*this,::Sound::T_Regular,sound,pos3,2500.f,false);

  string_frm buf("CPFX_",scheme,'_',src,'_',dst);
  if(GameServices::inst().loadParticleFx(buf,true)==nullptr) {
    if(dst=="ME")
      buf = string_frm("CPFX_",scheme,"_METAL");
    else if(dst=="WO")
      buf = string_frm("CPFX_",scheme,"_WOOD");
    else if(dst=="ST")
      buf = string_frm("CPFX_",scheme,"_STONE");
    else
      return ret;
    }
  if(GameServices::inst().loadParticleFx(buf,true)==nullptr)
    return ret;

  Effect e(PfxEmitter(*this,buf),"");
  e.setObjMatrix(pos);
  e.setActive(true);
  runEffect(std::move(e));
  return ret;
  }

bool World::isInSfxRange(const Tempest::Vec3& pos,float margin) const {
  return wsound.isInListenerRange(pos,WorldSound::talkRange+margin);
  }

bool World::isInPfxRange(const Tempest::Vec3& p) const {
  if(Resources::isHeadless() && hasHeadlessViewer)
    return (headlessViewer-p).quadLength()<PfxObjects::viewRage*PfxObjects::viewRage;
  if(Resources::isHeadless())
    return true; // Effects may carry gameplay collision/perception callbacks.
  return wview->isInPfxRange(p);
  }

void World::addDlgSound(std::string_view s, const Tempest::Vec3& pos, float range, uint64_t& timeLen,
                        std::shared_ptr<LipSync::Track>* voice) {
  auto sfx = wsound.addDlgSound(s,pos,range,timeLen,voice);
  sfx.play();
  }

void World::detectMover(const std::function<void(MoveTrigger&)>& f) {
  wobj.detectMover(f);
  }

void World::addTrigger(AbstractTrigger* trigger) {
  wobj.addTrigger(trigger);
  }

void World::addInteractive(Interactive* inter) {
  wobj.addInteractive(inter);
  }

void World::addRootVob(const std::shared_ptr<asset::VirtualObject>& vob, bool startup) {
  wobj.addRoot(vob, startup);
  }

void World::addStartPoint(const Tempest::Vec3& pos, const Tempest::Vec3& dir, std::string_view name) {
  wmatrix->addStartPoint(pos,dir,name);
  }

void World::addFreePoint(const Tempest::Vec3& pos, const Tempest::Vec3& dir, std::string_view name) {
  wmatrix->addFreePoint(pos,dir,name);
  }

void World::addSound(const asset::VirtualObject& vob) {
  if(vob.type==asset::VirtualObjectType::zCVobSound || vob.type==asset::VirtualObjectType::zCVobSoundDaytime) {
    wsound.addSound(reinterpret_cast<const asset::VSound&>(vob));
    }
  else if(vob.type==asset::VirtualObjectType::oCZoneMusic) {
    wsound.addZone(reinterpret_cast<const asset::VZoneMusic&>(vob));
    }
  else if(vob.type==asset::VirtualObjectType::oCZoneMusicDefault) {
    wsound.setDefaultZone(reinterpret_cast<const asset::VZoneMusicDefault&>(vob));
    }
  }

void World::invalidateVobIndex() {
  wobj.invalidateVobIndex();
  }

const FocusRecord& World::searchPolicy(const Npc& pl, TargetCollect& collAlgo, TargetType& collType, WorldObjects::SearchFlg& opt) const {
  opt      = WorldObjects::NoFlg;
  collAlgo = TARGET_COLLECT_FOCUS;
  collType = TARGET_TYPE_ALL;

  switch(pl.weaponState()) {
    case WeaponState::Fist:
    case WeaponState::W1H:
    case WeaponState::W2H:
      opt = WorldObjects::NoDeath;
      return rules().focusMelee();
    case WeaponState::Bow:
    case WeaponState::CBow:
      opt = WorldObjects::SearchFlg(WorldObjects::NoDeath | WorldObjects::NoUnconscious);
      return rules().focusRange();
    case WeaponState::Mage:{
      if(auto weapon = pl.inventory().activeWeapon()) {
        int32_t id  = weapon->spellId();
        auto&   spl = rules().spellDesc(id);
        collAlgo = TargetCollect(spl.target_collect_algo);
        collType = TargetType(spl.target_collect_type);
        }
      opt = WorldObjects::SearchFlg(WorldObjects::NoDeath | WorldObjects::NoUnconscious);
      return rules().focusMage();
      }
    case WeaponState::NoWeapon:
      return rules().focusNorm();
    }
  return rules().focusNorm();
  }

void World::triggerOnStart(bool firstTime) {
  wobj.triggerOnStart(firstTime);
  }

const WayPoint *World::findPoint(std::string_view name, bool inexact) const {
  return wmatrix->findPoint(name,inexact);
  }

const WayPoint* World::findWayPoint(std::string_view name) const {
  return wmatrix->findWayPoint(name);
  }

void World::forEachWayPoint(const std::function<void(const WayPoint&)>& f) const {
  wmatrix->forEachPoint(f);
  }

const WayPoint* World::findWayPoint(const Tempest::Vec3& pos) const {
  return wmatrix->findWayPoint(pos,[](const WayPoint&){ return true; });
  }

const WayPoint* World::findWayPoint(const Tempest::Vec3& pos, const std::function<bool(const WayPoint&)>& f) const {
  return wmatrix->findWayPoint(pos,f);
  }

const WayPoint* World::findWayPoint(const Tempest::Vec3& pos, std::string_view name) const {
  return wmatrix->findWayPoint(pos,[name](const WayPoint& wp) -> bool {
    if(wp.isLocked())
      return false;
    if(!wp.checkName(name,false))
      return false;
    return true;
    });
  }

const WayPoint* World::findFreePoint(const Npc &npc, std::string_view name, std::vector<const WayPoint*>* occupied) const {
  if(auto p = npc.currentWayPoint()){
    if(p->isFreePoint() && p->checkName(name)) {
      return p;
      }
    }

  const auto pos = npc.centerPosition();
  return wmatrix->findFreePoint(pos,name,[&](const WayPoint& wp) {
    if(wp.isLocked()) {
      if(occupied)
        occupied->push_back(&wp);
      return false;
      }
    return npc.canRayHitPoint(Tempest::Vec3(wp.pos.x,wp.pos.y+10,wp.pos.z));
    });
  }

const WayPoint* World::findFreePoint(const Tempest::Vec3& pos, std::string_view name) const {
  return wmatrix->findFreePoint(pos,name,[](const WayPoint& wp) -> bool {
    if(wp.isLocked())
      return false;
    return true;
    });
  }

const WayPoint* World::findNextFreePoint(const Npc &npc, std::string_view name) const {
  auto pos = npc.centerPosition();
  auto cur = npc.currentWayPoint();
  if(cur!=nullptr && !cur->checkName(name)) {
    cur = nullptr;
    }
  auto filter = [&](const WayPoint& wp) {
    if(wp.isLocked() || &wp==cur)
      return false;
    if(!npc.canRayHitPoint(Tempest::Vec3(wp.pos.x,wp.pos.y+10,wp.pos.z)))
      return false;
    return true;
    };
  auto wp  = wmatrix->findFreePoint(pos, name, filter);
  return wp;
  }

const WayPoint* World::findNextWayPoint(const Npc &npc) const {
  auto pos     = npc.centerPosition();
  auto nearest = npc.currentWayPoint();
  if(nearest==nullptr || nearest->isFreePoint()) {
    nearest = findWayPoint(pos);
    }
  auto filter  = [&](const WayPoint& wp) {
    if(!npc.canRayHitPoint(Tempest::Vec3(wp.pos.x,wp.pos.y+10,wp.pos.z)))
      return false;
    return nearest != &wp;
    };
  return nearest ? findWayPoint(pos, filter) : nullptr;
  }

const WayPoint *World::findNextPoint(const WayPoint &pos) const {
  return wmatrix->findNextPoint(pos.position());
  }

const WayPoint& World::startPoint() const {
  return wmatrix->startPoint();
  }

const WayPoint& World::deadPoint() const {
  return wmatrix->deadPoint();
  }

void World::detectNpcNear(std::function<void (Npc &)> f) {
  wobj.detectNpcNear(f);
  }

void World::detectNpc(const Tempest::Vec3& p, const float r, const std::function<void(Npc&)>& f) {
  wobj.detectNpc(p.x,p.y,p.z,r,f);
  }

void World::detectItem(const Tempest::Vec3& p, const float r, const std::function<void(Item&)>& f) {
  wobj.detectItem(p.x,p.y,p.z,r,f);
  }

void World::enableCharacterItems(const Tempest::Vec3& p, float r, bool skipPlaced) {
  wobj.enableCharacterItems(p,r,skipPlaced);
  }

WayPath World::wayTo(const WayPoint& begin, const WayPoint& end) const {
  const auto* first = &begin;
  return wmatrix->wayTo(&first,1,begin.position(),end);
  }

const WayHeights::Profile* World::tryGroundProfile(const Tempest::Vec3& from,const Tempest::Vec3& to,
                                                   uint32_t guild,std::string* error) const {
  const auto& values=rules().guildVal();
  if(guild>=GuildRecord::count)
    throw std::out_of_range("invalid ground profile guild");
  const float step=values.step_height[guild]>0 ? float(values.step_height[guild]) : 50.f;
  const float slope=std::clamp(std::sin((90.f-float(values.slide_angle[guild]))*(float(M_PI)/180.f)),0.f,1.f);
  return wmatrix->tryGroundProfile(from,to,step,slope,error);
  }

const WayHeights::Profile& World::groundProfile(const Tempest::Vec3& from,const Tempest::Vec3& to,
                                               uint32_t guild) const {
  std::string error;
  if(const auto* found=tryGroundProfile(from,to,guild,&error))
    return *found;
  throw std::runtime_error(error);
  }

WayPath World::wayTo(const Npc &npc, const WayPoint &end) const {
  const auto npcPos = npc.centerPosition();

  auto begin = npc.currentWayPoint();
  if(begin==&end && MoveAlgo::isClose(npc,end)) {
    return WayPath();
    }
  if(begin==&end && !end.isConnected() && npc.canRayHitPoint(end.position()+Tempest::Vec3(0,10,0))) {
    WayPath ret;
    ret.add(end);
    return ret;
    }
  if(begin && begin->isConnected() && MoveAlgo::isClose(npc,*begin)) {
    return wmatrix->wayTo(&begin,1,npcPos,end);
    }
  auto near = wmatrix->findWayPoint(npcPos, [&npc](const WayPoint &wp) {
    if(!npc.canRayHitPoint(wp.pos))
      return false;
    return true;
    });

  if(near==nullptr) {
    // fallback to any closest point
    near = wmatrix->findWayPoint(npcPos, [](const WayPoint &wp) { return true; });
    }

  if(MoveAlgo::isClose(npc,*near) && near==&end)
    return WayPath();

  std::vector<const WayPoint*> wpoint;
  wpoint.push_back(near);
  for(auto& i:near->connections()) {
    auto p = i.point->position();
    if(npc.canRayHitPoint(Tempest::Vec3(p.x,p.y+10,p.z)))
      wpoint.push_back(i.point);
    }

  return wmatrix->wayTo(wpoint.data(),wpoint.size(),npcPos,end);
  }

GameScript& World::script() const {
  return *GameHost::inst().sessionScript(game);
  }

bool World::hasScript() const {
  return GameHost::inst().sessionScript(game) != nullptr;
  }

void World::assignRoomToGuild(std::string_view r, int32_t guildId) {
  auto room = std::string(r);
  for(auto& i:room)
    i = GothicText::asciiUpper(i);

  if(auto rx=portalAt(room)){
    rx->guild=guildId;
    return;
    }

  Tempest::Log::d("room not found: ",room);
  }

int32_t World::guildOfRoom(const Tempest::Vec3& pos) {
  std::string_view tg = roomAt(pos);
  if(auto room=portalAt(tg)) {
    if(room->guild==int32_t(guildTraits().publicGuild)) //FIXME: proper portal implementation
      return room->guild;
    }
  return int32_t(guildTraits().none);
  }

int32_t World::guildOfRoom(std::string_view portalName) {
  size_t b = portalName.find(':');
  if(b==std::string::npos)
    return -1;
  b++;

  size_t e=portalName.find('_');
  if(e==std::string::npos || b>e)
    return -1;

  auto name = portalName.substr(b,e-b);

  for(size_t i=0;i<bsp.sectors.size();++i) {
    auto& s = bsp.sectors[i].name;
    if(s==name)
      return bsp.sectorsData[i].guild;
    }
  return int32_t(guildTraits().none);
  }


void World::probeMemory(std::string_view stage) const {
  if(!LoadProbe::enabled()) return;
  Resources::probeMemory(stage);
  if(wview) wview->probeMemory(stage);
  Tempest::Log::i("[loadprobe-owner] stage=",stage," name=waynet_cpu bytes=",wmatrix->probeCpuBytes());
  Tempest::Log::i("[loadprobe-owner] stage=",stage," name=vob_objects_cpu bytes=",wobj.probeVobBytes());
  Tempest::Log::i("[loadprobe-owner] stage=",stage," name=script_state_payload_cpu bytes=",
                 rules().scriptStatePayloadSize());
  }

void World::animationPfx(const Animation::MdsParticleEffect& p, MdlVisual& visual, bool inPfxRange) {
  if(p.pfxStop) {
    visual.stopEffect(p.index);
    }
  else if(!p.name.empty()) {
    if(p.name==visual.mutedPfx())
      return;
    // a looped one (FIRE_HOT of the forge) emits and lives until its stop, its slot's next effect, its object's rest
    // or its visual's end; the others live their own time (docs/map/engine.md). Far a looped one starts too: it burns
    // when the viewer comes, its emitter makes no particles out of range. Its particles' own light (particles.d
    // "light") goes with it. Its particles' "node" puts it on that node of the object instead of the event's (a
    // forge's fire on its still root, not on the bone the bellows toss)
    const auto* decl = GameServices::inst().loadParticleFx(p.name);
    const bool  loop = decl!=nullptr && decl->ppsIsLooping;
    if(!inPfxRange && !loop)
      return;
    Effect e(*this,decl,decl!=nullptr && !decl->node.empty() ? std::string_view(decl->node) : std::string_view(p.position));
    e.setActive(true);
    e.setLooped(loop);
    visual.startEffect(*this,std::move(e),p.index,false,loop);
    }
  }
