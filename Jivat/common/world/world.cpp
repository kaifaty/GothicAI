#include "world.h"
#include "worldchunkcatalogue.h"
#include "world/waymatrix.h"
#include "game/worldstatestorage.h"

#include "camera.h"
#include "entitysimulation.h"
#include "frameprofile.h"
#include "game/gamehost.h"
#include "game/gamerules.h"
#include "game/gamesession.h"
#include "game/gametime.h"
#include "game/globaleffects.h"
#include "game/guildtraits.h"
#include "game/rpgvocabulary.h"
#include "game/serialize.h"
#include "graphics/clothvisual.h"
#include "graphics/foliageactorselection.h"
#include "graphics/grass/grassauto.h"
#include "graphics/grass/grassfield.h"
#include "graphics/landscapestart.h"
#include "graphics/mesh/submesh/packedmesh.h"
#include "graphics/riverstate.h"
#include "graphics/watermap.h"
#include "graphics/waterfallstream.h"
#include "graphics/worldview.h"
#include "loadprobe.h"
#include "modkit/contentregistry.h"
#include "modkit/modv2schemas.h"
#include "modkit/worldadapter.h"
#include "objects/attachmentgroup.h"
#include "physics/cloth.h"
#include "physics/collisionworld.h"
#include "physics/dynamicworld.h"
#include "physics/physicsdemand.h"
#include "physics/physicsnoise.h"
#include "physics/terrainobjects.h"
#include "physics/terrainqueries.h"
#include "physics/watervelocityfield.h"
#include "physics/worldcloth.h"
#include "physics/worldcollisionmesh.h"
#include "resources.h"
#include "scenecomponents.h"
#include "settings.h"
#include "staticobjects.h"
#include "triggers/movetrigger.h"
#include "utils/workers.h"
#include "world/bullet.h"
#include "world/chunkresidency.h"
#include "world/componentstream.h"
#include "world/npcsimtier.h"
#include "world/objects/interactive.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/residentdistrict.h"
#include "world/simhooks.h"
#include "world/societyprojection.h"
#include "world/worldobjects.h"
#include "worldbase.h"
#include "worldchunkcookedsource.h"
#include "worldsoundcomponents.h"

#include <Tempest/Log>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <future>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

World::ObjectStorage::ObjectStorage(World& world) : ptr(new WorldObjects(world)) {
  }

World::ObjectStorage::~ObjectStorage() {
  delete ptr;
  }

static bool hasLocalView(GameSession& session) {
  return !Resources::isHeadless() || GameHost::inst().sessionCamera(session)!=nullptr;
  }

namespace {
struct WorldStreaming {
  const char* cell=std::getenv("JIVAT_TERRAIN_QUERY_CELL");
  NpcSimTiers::Mode tier=NpcSimTiers::mode();
  bool compatible=tier==NpcSimTiers::Mode::Auto || tier==NpcSimTiers::Mode::Physics;

  bool canPair() const {
    return !Resources::isStandaloneMode() && !Resources::isHeadless() && !GameHost::inst().isBenchmarkMode() &&
           ChunkResidency::enabled() && worldCatalogueEnabled() && compatible &&
           (!cell || !*cell) && collisionMeshEnabled() &&
           WorldRegions::installedPassages().oreTrail;
    }
  };

template<class Add>
void forEachPeer(const WorldRegionLayout::Catalogue& catalogue,Add add) {
  const auto& regions=catalogue.graph.regions;
  const auto& home=regions[catalogue.entry];
  for(size_t i=0;i<regions.size();++i) {
    if(i==catalogue.entry)
      continue;
    const auto offset=home.toLocal(regions[i].origin);
    add(catalogue.sets[i],Tempest::Vec3(float(offset.x),float(offset.y),float(offset.z)));
    }
  }

void openRegionalLandscapes(std::vector<LandscapeRegion>& landscapes,const WorldRegionLayout::Catalogue& catalogue) {
  forEachPeer(catalogue,[&](const CookedSet& set,Tempest::Vec3 shift) {
    auto& region=landscapes.emplace_back();
    region.shift=shift;
    const auto manifest=readWorldChunkManifest(set.dir);
    region.mesh=startWorldChunks(set.dir,{},manifest,region.chunks,true,{},true);
    const auto& source=*region.chunks.source;
    if(source.catalogue()->set().indexSha256!=set.indexSha256)
      throw std::runtime_error("Regional landscape changed during load: "+set.dir.string());
    region.chunks.source->cooked().configureClusterLod(!Settings::has("INTERNAL","clusterLod") ||
                                                       Settings::getI("INTERNAL","clusterLod")!=0);
    });
  }
}

std::future<std::shared_ptr<PreparedWorld>> World::prepare(std::string_view file,bool allowPair) {
  if(file.empty() || Resources::isStandaloneMode() || Resources::isHeadless() || GameHost::inst().isBenchmarkMode())
    return {};
  const bool paired=allowPair && WorldRegions::find(file) && WorldStreaming{}.canPair();
  return prepareWorld(file,paired);
  }

World::World(GameSession& game, GameRules& rules, std::string_view file, bool startup,
             std::function<void(int)> loadProgress, bool allowPair, std::shared_ptr<PreparedWorld> prepared, bool allowAddon)
  :wname(std::move(file)), game(game), tickCountPtr(GameHost::inst().sessionTickCountPtr(game)), gameRules(&rules), guildKinds(rules.guildTraits()),
   wsound(game,*this), objectStorage(*this) {
  const auto loadStarted = std::chrono::steady_clock::now();
  // Keep the entire fresh roster in collision queries until routine placement
  // has finished. The session clock can already be running on a level change.
  placingNpcs = startup;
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
    const auto* active=WorldRegions::find(wname);
    const WorldStreaming streaming;
    const auto* cell=streaming.cell;
    const bool paired=allowPair && active && streaming.canPair();
    // Keep active and parked snapshots under the same name as regional-story.
    // Existing single-world saves retain their original directory-qualified path.
    if(paired && startup)
      wname=active->world;
    packageRegions=loadWorld(world,worldMesh,wname,&chunks,paired,prepared.get());
    // Launchers and level changes can pass a lower-case filename. Bind packages
    // using the same canonical world as the imported placement keys.
    simulation=std::make_unique<WorldEntities::Simulation>(world.source.world);
    if(LoadProbe::enabled())
      LoadProbe::mark("world_read_total",LoadProbe::msSince(loadStarted));
    // Without a view every chunk would stay Outside, suspending NPC bodies.
    if(hasLocalView(game))
      residency = ChunkResidency::create(chunks);
    loadProgress(20);
    auto worldCloth=WorldCloth::extract(worldMesh,&chunks);
    const bool clothBundle=WorldCloth::lastPath()==WorldCloth::Path::Bundle;
    // With the ray scene a chunk brings its BLAS when it is published (Landscape) and takes them when it goes
    // A headless client may still own a camera for queries. Its simulation
    // needs prepared terrain just as a server without a camera does.
    const bool headlessPhysics=Resources::isHeadless() && ChunkResidency::enabled();
    const bool streamLandscape=residency && !Resources::isHeadless() && !GameHost::inst().isBenchmarkMode();
    const bool regionalPhysics=packageRegions && packageRegions->sets.size()>1;
    if(regionalPhysics && (!ChunkResidency::enabled() || !streaming.compatible || (cell && *cell) || !collisionMeshEnabled()))
      throw std::runtime_error("Regional packages require moving terrain and streamed NPC physics");
    if(regionalPhysics && !Resources::isHeadless() && !streamLandscape)
      throw std::runtime_error("Regional packages require landscape streaming and cannot use the built-in benchmark");
    if(residency && !Resources::isHeadless() && !streamLandscape)
      Tempest::Log::i("Landscape streaming disabled: built-in benchmark requires the complete landscape");

    // Keep the active ZEN's coordinates for scripts, saves and live objects.
    // Neighbouring terrain and authored objects share the same translation.
    std::vector<LandscapeRegion> landscapes;
    Tempest::Vec3 shift={},addonShift={};
    if(paired) {
      if(!streamLandscape ||
         !chunks.source || !chunks.source->catalogue())
        throw std::runtime_error("Regional streaming requires streamed graphics and cooked physics");
      layout=GameHost::inst().sessionRegions(game);
      if(!layout)
        throw std::runtime_error("Cannot open the shared region index");
      auto& peer=landscapes.emplace_back();
      peer.mesh=layout->openNeighbour(*active,peer.chunks,shift,prepared.get());
      peer.shift=shift;
      passages=WorldRegions::passages(chunks,peer.chunks);
      pairedNeighbourWorld_ = std::string(layout->neighbour(*active).world);
      pairedNeighbourShift_ = shift;
      if(allowAddon && layout->addonFits()) {
        auto& island=landscapes.emplace_back();
        island.mesh=layout->openAddon(*active,island.chunks,addonShift);
        island.shift=addonShift;
        joinedAddon=true;
        }
      }
    const auto ocean=joinedAddon ? layout->oceanIn(*active) : std::vector<OceanPatch>{};
    const bool probeSerial = LoadProbe::serial();
    const auto probeLaunch = probeSerial ? std::launch::deferred : std::launch::async;
    double probePhysicsMs = 0, probeViewMs = 0;
    std::string probeInput;
    auto wdynamicFut = std::async(probeLaunch, [&]() {
      Workers::setThreadName("Loading: BVH thread");
      const auto t = LoadProbe::now();
      WorldCollisionSource collision(chunks,clothBundle,worldMesh); // read and built only if the collision cache misses
      std::unique_ptr<DynamicWorld> ret;
      if(cell && *cell) {
        ret=TerrainQueries::createBench(*this,chunks,clothBundle,worldCloth.original,cell,probeInput);
        } else {
        ret=std::make_unique<DynamicWorld>(this,std::ref(collision),&worldCloth.original,nullptr);
        probeInput=collision.probe();
        const bool automatic=(streamLandscape || headlessPhysics) && streaming.compatible &&
                             world.physicsStreaming && collisionMeshEnabled();
        if(paired || regionalPhysics || automatic) {
          std::vector<TerrainQueries::Peer> peers;
          if(regionalPhysics) {
            forEachPeer(*packageRegions,[&](const CookedSet& set,Tempest::Vec3 offset) {
              peers.push_back({CollisionPages::open(set),offset});
              });
            }
          else {
            for(const auto& region:landscapes)
              peers.push_back({TerrainQueries::openPages(region.chunks,true),region.shift});
            }
          TerrainQueries::startGame(*ret,chunks,clothBundle,!peers.empty(),probeInput,peers);
          }
        }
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
          if(regionalPhysics)
            openRegionalLandscapes(landscapes,*packageRegions);
          view=streamingWorldView(worldMesh,chunks,wname,landscapes);
          }
        else if(chunks.source && chunks.source->catalogue()) {
          // Non-streaming complete landscape (-benchmark, JIVAT_STREAMING=0) from .wcb without a whole WorldMesh (Д3 task 9).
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

    const auto currents=WaterVelocityField::load(Resources::worldOverrideDir(wname));
    double probeWaterMs = 0;
    std::shared_ptr<const RiverStateLoad> riverState;
    auto waterFut = std::async(probeLaunch, [&]() -> std::shared_ptr<const WaterMap> {
      Workers::setThreadName("Loading: water thread");
      const auto t = LoadProbe::now();
      try {
        const auto key = WaterMap::gameCache(wname,GameHost::inst().ungroupedGround());
        auto water = WaterMap::load(wname,chunks,worldMesh,key,GameHost::inst().ungroupedGround());
        if(GameHost::inst().simulatesWater(wname))
          riverState = std::make_shared<const RiverStateLoad>(water,key,Resources::isHeadless());
        probeWaterMs = LoadProbe::msSince(t);
        return water;
        }
      catch(const std::exception& e) {
        // Swimming then asks the collision; the shore band and river flow stay off.
        Tempest::Log::e("[water-map] ",std::string(wname),": ",e.what());
        }
      return nullptr;
      });

    loadProgress(30);

    bsp.init(world);
    world.bsp=asset::BspTree();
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
      }
    if(LoadProbe::enabled() && !streamLandscape)
      LoadProbe::mark("landscape_view",probeViewMs,"wait_ms="+std::to_string(LoadProbe::msSince(probeT)));
    loadProgress(60);

    probeT = LoadProbe::now();
    wdynamic = wdynamicFut.get();
    wdynamic->demand().begin(startup ? PhysicsDemand::Phase::Startup : PhysicsDemand::Phase::Restore);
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
    wdynamic->setWaterVelocityField(currents);
    hydrateWaterVolumes();
    {
    const auto waited=LoadProbe::now();
    auto water=waterFut.get();
    if(LoadProbe::enabled())
      LoadProbe::mark("water_map",probeWaterMs,"wait_ms="+std::to_string(LoadProbe::msSince(waited)));
    const bool simulated=GameHost::inst().simulatesWater(wname);
    const auto live=simulated && water!=nullptr ? std::make_shared<LiveWater>() : nullptr;
    if(live!=nullptr)
      live->setRivers(riverState);
    wsound.setRivers(riverState);
    if(wview)
      wview->setWaterMap(water,simulated,live,riverState);
    wdynamic->setWaterMap(std::move(water),live);
    wdynamic->setOcean(ocean);
    }
    auto streams = std::make_shared<WaterfallStream>();
    streams->load(Resources::worldOverrideDir(wname));
    if(!streams->empty()) {
      wdynamic->collision().setStreams(streams);
      if(wview)
        wview->setStreams(streams);
      }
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
    const auto addonSource=joinedAddon ? landscapes[1].chunks.source : nullptr;
    const auto neighbourSource=hasJoinedPass() ? landscapes.front().chunks.source : nullptr;
    if(streamLandscape) {
      wview->startLandscapeStreaming(std::move(worldMesh),*residency,probeViewMs);
      for(auto& region:landscapes)
        wview->startNeighbour(std::move(region.mesh),std::move(region.chunks),region.shift);
      wview->startOcean(ocean);
      if(auto* grass=wview->grassField())
        grass->setItems([this](float x0, float z0, float x1, float z1, std::vector<Grass::Disc>& out) {
          for(size_t i=0; i<wobj().itmCount(); ++i)
            if(const auto p=wobj().itm(i).position(); p.x>=x0 && p.x<=x1 && p.z>=z0 && p.z<=z1)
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
    decltype(world.scene) neighbour,addonScene;
    WorldEntities::Mechanisms neighbourMechanisms;
    std::shared_ptr<const WorldEntities::Catalogue> other,addonCatalogue;
    if(paired) {
      const auto dir=Resources::worldBaseDir(WorldRegions::neighbour(*active).world);
      other=WorldEntities::Simulation::loadCatalogue(dir,readWorldChunkManifest(dir));
      WorldData::Data rooms;
      neighbour=layout->neighbourObjects(*active,world,passages,*other,neighbourMechanisms,&rooms,prepared.get());
      neighbourBsp.init(rooms);
      }
    if(joinedAddon) {
      const auto dir=Resources::worldBaseDir(WorldRegions::addon().world);
      addonCatalogue=WorldEntities::Simulation::loadCatalogue(dir,readWorldChunkManifest(dir));
      WorldData::Data rooms;
      addonScene=layout->addonObjects(*active,world,*addonCatalogue,neighbourMechanisms,&rooms);
      addonBsp.init(rooms);
      }
    wmatrix.reset(new WayMatrix(*this, *world.waynet));
    if(LoadProbe::enabled())
      LoadProbe::mark("waynet",LoadProbe::msSince(probeT));
    double probeVobsMs=0;
    {
    LoadProbe::Vobs::Stage probe;
    {
    Resources::TextureLoadScope textureLoadScope{bool(residency)};
    const bool stream=streamLandscape || (residency && !wview);
    if(!world.scene.empty() || other) {
      const auto& catalogue=simulation->openCatalogue(Resources::worldBaseDir(wname));
      if(stream && other) simulation->attachNeighbour(WorldRegions::neighbour(*active).world,other);
      if(stream && addonCatalogue) simulation->attachNeighbour(WorldRegions::addon().world,addonCatalogue);
      if(stream && wview) wsound.enableComponentStream();
      staticParts=std::make_unique<WorldEntities::StaticObjects>(catalogue,bool(wview),wsound.streamSources()!=nullptr);
      }
    if(stream) {
      using Stream=WorldEntities::ComponentStream;
      auto* audio=wsound.streamSources();
      constexpr uint64_t block=1024*1024;
      componentStream=std::make_unique<Stream>(components(),Stream::Limits{512,8*block,block},
                                               audio ? audio->owner() : Stream::Owner{});
      if(wview) wview->startVisualStreaming(*residency,*componentStream);
      }
    for(const auto& placement:world.authored)
      scene().add(placement);
    wobj().installScene(world.scene,startup);
    if(other) {
      staticParts->addCatalogue(*other,bool(wview),wsound.streamSources()!=nullptr);
      components().mechanisms().merge(neighbourMechanisms);
      if(!neighbourMechanisms.empty())
        throw std::runtime_error("Conflicting regional placement keys");
      wobj().installScene(neighbour,startup,PlacedObject::Neighbour);
      neighbour.clear();
      other.reset();
      }
    if(addonCatalogue) {
      staticParts->addCatalogue(*addonCatalogue,bool(wview),wsound.streamSources()!=nullptr);
      wobj().installScene(addonScene,startup,PlacedObject::Neighbour | PlacedObject::Addon);
      addonScene.clear();
      addonCatalogue.reset();
      }
    scene().addPackagePlacements();
    if(staticParts) staticParts->report();
    if(Resources::isStandaloneMode())
      modkit::spawnStandaloneWorldMobs(*this,startup);
    }
    probeVobsMs=probe.stop();
    }
    if(LoadProbe::enabled())
      LoadProbe::mark("vobs",probeVobsMs,
                      "items="+std::to_string(wobj().itmCount())+" mobsi="+std::to_string(wobj().mobsiCount()));
    probeT = LoadProbe::now();
    wdynamic->finalizeMovableVobs();
    if(LoadProbe::enabled())
      LoadProbe::mark("movable_vobs",LoadProbe::msSince(probeT));

    probeT = LoadProbe::now();
    wobj().finalizePlacedItems();
    if(startup) bindComponents(nullptr);
    if(LoadProbe::enabled()) {
      // Tempest limits a log line to 255 bytes: census timings get their own record.
      const auto& census=wobj().placedCensusLoad();
      LoadProbe::mark("placed_items",LoadProbe::msSince(probeT),"census="+census.status);
      char line[240];
      std::snprintf(line,sizeof(line),"[loadprobe-placed-census] status=%s items=%zu key_ms=%.3f read_ms=%.3f "
                    "build_ms=%.3f write_ms=%.3f check_ms=%.3f",census.status.c_str(),census.items,census.keyMs,
                    census.readMs,census.censusMs,census.writeMs,census.checkMs);
      Tempest::Log::i(line);
      }

    probeT = LoadProbe::now();
    wmatrix->buildIndex(neighbourSource ? neighbourSource->cooked().cookedSet() : nullptr,shift,
                        addonSource ? addonSource->cooked().cookedSet() : nullptr,addonShift);
    if(auto* terrain=wdynamic->collision().terrainQueries()) {
      if(terrain->starting())
        for(size_t i=0;i<wobj().mobsiCount();++i)
          wobj().mobsi(i).prepareInteractionFloor();
      terrain->finishBench();
      if(auto* objects=terrain->objects()) objects->setComponentQueue(componentStream.get());
      }
    if(LoadProbe::enabled())
      TerrainQueries::reportStartup(*wdynamic);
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

WorldEntities::Mechanism* World::mechanism(const WorldEntities::SceneEntry& source) {
  if(source.placement.path.empty()) return nullptr;
  auto& state=components().mechanisms()[source.placement];
  if(source.role==WorldEntities::Role::Level && state.signal) {
    const auto& target=state.signal->destination;
    if(!target.empty() && (joinedAddon || (!(hasJoinedPass() && WorldRegions::find(target)) &&
       Resources::worldContentDir({},target)!=Resources::worldContentDir({},wname)))) {
      const auto path=std::string_view(source.placement.path);
      const bool other=hasJoinedPass() && path.substr(0,path.find('/'))!=components().activeWorld();
      levelPortals.push_back({source.bounds,&state,other});
      }
    }
  return &state;
  }

std::string_view World::nearbyPortal(const Tempest::Vec3& p,float radius) const {
  float nearest=radius*radius;
  std::string_view result;
  for(const auto& portal:levelPortals) {
    if(portal.neighbour!=storyInNeighbour || portal.mechanism->receiver.disabled)
      continue;
    const auto& b=portal.bounds;
    const Tempest::Vec3 closest(std::clamp(p.x,b.min.x,b.max.x),std::clamp(p.y,b.min.y,b.max.y),
                               std::clamp(p.z,b.min.z,b.max.z));
    const auto distance=(p-closest).quadLength();
    if(distance<=nearest) {
      nearest=distance;
      result=portal.mechanism->signal->destination;
      }
    }
  return result;
  }

void World::bindComponents(Serialize* saved) {
  // Native IDs have been assigned (or restored) by WorldObjects at this point.
  std::vector<modkit::EntityId> retired;
  auto* const probe = bindComponentsProbe;
  std::unordered_map<std::string_view, modkit::EntityId>               mobsiByKey;
  bool                                                                 mobsiIndexBuilt = false;
  std::unordered_map<std::string_view, const WorldObjects::PlacedItem*> pickupByKey;
  bool                                                                 pickupIndexBuilt = false;
  auto resolve=[this,probe,&retired,&mobsiByKey,&mobsiIndexBuilt,&pickupByKey,&pickupIndexBuilt](const WorldEntities::Key& key,modkit::EntityId previous) -> modkit::EntityId {
    const auto* catalogue=components().catalogueFor(key);
    const auto* row=catalogue ? catalogue->find(key) : nullptr;
    if(!row && !scene().contains(key)) return {};
    if(row && row->has(WorldEntities::Kind::Interaction)) {
      if(bindComponentsBypass) {
        for(size_t i=0;i<wobj().mobsiCount();++i) {
          if(probe) ++probe->searchSteps;
          if(wobj().mobsi(i).placementKey()==key) return wobj().mobsi(i).entityId();
          }
        return {};
        }
      if(!mobsiIndexBuilt) {
        mobsiIndexBuilt=true;
        const size_t count=wobj().mobsiCount();
        mobsiByKey.reserve(count);
        for(size_t i=0;i<count;++i) {
          const auto& mob=wobj().mobsi(i);
          mobsiByKey.try_emplace(std::string_view(mob.placementKey().path), mob.entityId());
          }
        if(probe) {
          ++probe->indexBuilds;
          probe->searchSteps+=uint64_t(count);
          probe->mobsiEntries=uint64_t(mobsiByKey.size());
          }
        }
      if(probe) ++probe->searchSteps;
      const auto it=mobsiByKey.find(std::string_view(key.path));
      return it!=mobsiByKey.end() ? it->second : modkit::EntityId{};
      }
    if(row && row->has(WorldEntities::Kind::Pickup)) {
      if(bindComponentsBypass) {
        const auto& items=wobj().placedItemCensus();
        const WorldObjects::PlacedItem* found=nullptr;
        for(const auto& entry:items) {
          if(probe) ++probe->searchSteps;
          if(entry.placement==key.path) {
            found=&entry;
            break;
            }
          }
        if(!found) return {};
        if(found->item) return found->item->entityId();
        if(!previous) return {};
        retired.push_back(previous);
        }
      else {
        if(!pickupIndexBuilt) {
          pickupIndexBuilt=true;
          const auto& items=wobj().placedItemCensus();
          pickupByKey.reserve(items.size());
          for(const auto& entry:items)
            pickupByKey.try_emplace(std::string_view(entry.placement), &entry);
          if(probe) {
            ++probe->indexBuilds;
            probe->searchSteps+=uint64_t(items.size());
            probe->pickupEntries=uint64_t(pickupByKey.size());
            }
          }
        if(probe) ++probe->searchSteps;
        const auto it=pickupByKey.find(std::string_view(key.path));
        if(it==pickupByKey.end()) return {};
        if(it->second->item) return it->second->item->entityId();
        if(!previous) return {};
        retired.push_back(previous);
        }
      }
    if(!previous) return allocEntityId();
    if(findInteractiveByEntityId(previous) || findNpcByEntityId(previous) || findItemByEntityId(previous))
      throw std::runtime_error("component entity id already in use: "+key.path);
    observeEntityId(previous);
    return previous;
    };
  auto open=[this](modkit::EntityId id) {
    auto* target=findInteractiveByEntityId(id);
    if(!target || !target->isDoor() || target->userCount()!=0) return false;
    if(!target->setMobState(target->schemeName(),std::max(1,target->stateCount()))) return false;
    target->setAsCracked(true);
    return true;
    };
  simulation->bindSession(modHost(),saved,resolve,open);
  // A picked-up stack no longer owns its placement, including after reload.
  for(auto id:retired) simulation->remove(id);
  }

void World::adoptComponentThread() {
  if(componentStream) componentStream->adoptOwnerThread();
  }

World::~World() {
  // Join reads and shape jobs before detaching the component queue or its owners.
  if(wdynamic->movingTerrain())
    wdynamic->terrainWindow().stop();
  wobj().releaseSocietyWalks();
  if(societyProjection)
    societyProjection->wakeAll(*this);
  wobj().wakeAllFarIdle();
  Resources::resetAnimationReads();
  if(componentStream) {
    if(wview) wview->detachVisualQueue();
    if(auto* terrain=wdynamic->collision().terrainQueries())
      if(auto* objects=terrain->objects()) objects->setComponentQueue(nullptr);
    }
  }

bool World::landscapeReady() const {
  return !wview || wview->landscapeReady();
  }

void World::pumpComponents() {
  if(staticParts && wdynamic->movingTerrain()) staticParts->releaseIdleShapes();
  for(auto* group:attachments) group->tick();
  auto* audio=SimHooks::arenaFrozenWorld() ? nullptr : wsound.streamSources();
  if(audio) audio->request(*componentStream);
  using Stream=WorldEntities::ComponentStream;
  constexpr uint64_t block=1024*1024;
  const bool jump=transfer.phase==Transfer::Idle && (textureLoadingPending || residency->viewJumped());
  const Stream::Frame frame{block,block,Stream::Clock::now()+std::chrono::milliseconds(1),jump};
  componentStream->pump(frame);
  if(audio) {
    FrameProfile::Scope sound(FrameProfile::Zone::VobSoundLoad);
    audio->update(*componentStream,time(),frame);
    }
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
    std::vector<LiveWater::Body> wetActors;
    std::vector<WaterActor>      nowNear;
    auto                         impacts = wdynamic->takeWaterImpacts();
    std::vector<WaterImpact>     steps; // only seen, they push nothing around
    const float sinceLast = float(tickCount()-waterActorsTime)*.001f;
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
      // During teleport the camera can still see actors outside the new physics window.
      if(!wdynamic->terrainReady(p,p))
        return;
      auto& dst = riverActors[riverActorCount++];
      dst.id       = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(&npc));
      dst.pos      = p;
      dst.radiusCm = 38.f;
      const float level = npc.waterLevel();
      const bool  wet   = std::isfinite(level) && p.y<level;
      Tempest::Vec3 speed;
      const auto was = std::find_if(waterActors.begin(),waterActors.end(),[&](const WaterActor& a){ return a.id==dst.id; });
      if(was!=waterActors.end() && sinceLast>0.f)
        speed = (p-was->pos)*(.01f/sinceLast);
      if(speed.length()>25.f)
        speed = {}; // a teleport
      auto& now = nowNear.emplace_back(WaterActor{dst.id,p,speed,wet});
      // The water may have caught him within this frame. Physics reports a falling ragdoll.
      const bool touch  = wet && was!=waterActors.end() && sinceLast>0.f && !npc.hasRagdoll();
      if(touch && !was->wet)
        impacts.push_back({{p.x,level,p.z},was->speed.y<speed.y ? was->speed : speed,WaterImpact::ActorRadius,ActorMass});
      // Out of the water it drips off the clothes, less and less.
      if(const auto soaked = npc.bodyWetness(); !wet && soaked.x>0.3f && sinceLast>0.f) {
        const float rate = 25.f*(soaked.x-0.3f)*std::min(soaked.y/100.f,1.f); // drops a second
        const auto  rnd  = [&] { return float(waterDrips()&0xFFFFu)/65536.f; };
        if(rnd()<rate*sinceLast) {
          const float a = rnd()*6.2832f;
          wview->dripWater(p+Tempest::Vec3(std::cos(a)*18.f,10.f+rnd()*std::min(soaked.y,90.f),std::sin(a)*18.f));
          }
        }
      // Who wades splashes with each foot that goes under. In deeper water the feet stay below.
      if(wet && level-p.y<WadeDepth && !npc.isSwim()) {
        const std::array feet = {npc.mapBone("BIP01 L FOOT"),npc.mapBone("BIP01 R FOOT")};
        for(size_t i=0;i<feet.size();++i) {
          now.sole[i] = feet[i].y-AnkleHeight-level;
          if(touch && was->sole[i]>0.f && now.sole[i]<=0.f)
            steps.push_back(WaterImpact::ofStep(feet[i],level,(was->sole[i]-now.sole[i])*(.01f/sinceLast),speed));
          }
        }
      // A swimmer moves the water around, a diver far below it does not.
      const float share = npc.isDive() ? 0.f : npc.waterImmersion();
      if(share<=0.f)
        return;
      if(speed.length()>8.f)
        speed = {}; // still falling
      wetActors.push_back(LiveWater::body(p,npc.waterLevel(),dst.radiusCm,ActorVolume*share,speed,LiveWater::SwimDrag));
      };
    if(npcPlayer!=nullptr)
      pushRiverActor(*npcPlayer);
    wobj().detectNpcNear([&](Npc& npc) {
      if(&npc == npcPlayer)
        return;
      pushRiverActor(npc);
      });
    wview->setRiverActors(riverActors.data(), riverActorCount);
    wview->splashWater(impacts,steps);
    if(sinceLast>0.f || nowNear.empty()) {
      waterActors     = std::move(nowNear);
      waterActorsTime = tickCount();
      }
    { FrameProfile::Scope timing(FrameProfile::Zone::Water); wdynamic->advanceWater(camOrigin,tickCount(),std::move(wetActors),impacts); }
    }
  const bool hasFocus = npcPlayer || camera.isFree();
  if(!residency || !hasFocus) {
    if(textureLoadingPending && hasFocus) {
      Resources::finishTextureLoading();
      textureLoadingPending=false;
      textureStartup.end();
      }
    Resources::updateTextures(nullptr);
    return;
    }
  if(wview)
    wview->prepareLandscapeWork(transfer.phase!=Transfer::Idle);
  residency->setLookAhead(Resources::textureLookAhead());
  // While casting, keep the old camera cell and preload the destination as Near.
  const auto focus=!npcPlayer ? camera.originLwc() :
                   transfer.phase==Transfer::Idle ? npcPlayer->position() : transfer.goal();
  residency->update(focus,teleporting() ? focus : camera.originLwc(),camera.zFar());
  if(staticParts && wview) wobj().detectMover([](MoveTrigger& mover){ mover.updateView(); });
  // Rendering has joined. Collect the latest camera, mover and attachment
  // demand before publishing anything, including while a teleport waits.
  if(componentStream && wview) pumpComponents();
  if(wview)
    wview->finishLandscapeUpdate();
  if(componentStream && wview) componentStream->predictModels(wview->predictedModels());
  if(textureLoadingPending) {
    if(wview)
      wview->flushTextureDemand();
    textureStartup.end();
    Resources::finishTextureLoading();
    textureLoadingPending=false;
    }
  else if(transfer.phase==Transfer::Idle && residency->viewJumped() && Resources::textureScreenMips()) {
    // A teleport: every owner due is evaluated now and the textures left far short complete before the frame.
    if(wview)
      wview->flushTextureDemand();
    Resources::completeTextureJump();
    }
  Resources::updateTextures(residency.get());
  }

bool World::npcPhysicsStreaming() const {
  if(placingNpcs)
    return false;
  const auto mode=NpcSimTiers::mode();
  return mode==NpcSimTiers::Mode::Physics || (mode==NpcSimTiers::Mode::Auto && wdynamic && (wdynamic->movingTerrain() || !otherPlayers.empty()));
  }

void World::createPlayer(std::string_view cls) {
  if(!hasLocalView(game))
    throw std::logic_error("Server sessions cannot create a local player");
  size_t id = rules().findSymbolIndex(cls);
  if(id==size_t(-1))
    return;
  std::string_view waypoint = wmatrix->startPoint().name;
  auto             npc      = std::make_unique<Npc>(*this, id, waypoint, NpcProcessPolicy::Player);
  npcPlayer = wobj().insertPlayer(std::move(npc), waypoint);
  rules().setInstanceNPC("HERO",*npcPlayer);
  }

void World::insertPlayer(std::unique_ptr<Npc> &&npc, std::string_view waypoint) {
  if(!hasLocalView(game))
    throw std::logic_error("Server sessions cannot create a local player");
  if(npc==nullptr)
    return;
  npcPlayer = wobj().insertPlayer(std::move(npc),waypoint);
  rules().setInstanceNPC("HERO",*npcPlayer);
  }

Npc* World::player(PlayerId id) const {
  if(id==PlayerId::Local)
    return npcPlayer;
  auto it = otherPlayers.find(id);
  return it==otherPlayers.end() ? nullptr : it->second;
  }

bool World::emptyPhysicsWindow() const {
  return !hasPlayers() && wdynamic && wdynamic->movingTerrain() && !wdynamic->collision().terrainQueries()->starting();
  }

bool World::inPlayerPhysicsRange(const Tempest::Vec3& position) const {
  if(npcPlayer && NpcSimTiers::inPhysicsRange(physicsFocus(),position))
    return true;
  for(const auto& entry:otherPlayers)
    if(NpcSimTiers::inPhysicsRange(entry.second->position(),position))
      return true;
  return false;
  }

// Preview a handoff or a teleport without changing ownership before publication.
std::span<const TerrainDemand> World::playerAreas(PlayerId replace,const Tempest::Vec3& target) {
  physicsAreas.clear();
  const auto add=[&](const Tempest::Vec3& pos) {
    physicsAreas.push_back(terrainDemand(pos,NpcSimTiers::PhysicsRadius,0,0,0));
    };
  if(replace==PlayerId::Local)
    add(target);
  else if(npcPlayer)
    add(npcPlayer->position());
  for(const auto& [id,npc]:otherPlayers)
    add(id==replace ? target : npc->position());
  if(replace!=PlayerId{} && replace!=PlayerId::Local && !otherPlayers.contains(replace))
    add(target);
  return physicsAreas;
  }

bool World::assignPlayer(PlayerId id, Npc& npc) {
  if(id==PlayerId::Local && !hasLocalView(game))
    return false;
  if(id==PlayerId{} || !wobj().validateNpc(&npc) || findNpcByEntityId(npc.entityId())!=&npc)
    return false;
  auto* old = player(id);
  if(old==&npc)
    return true;
  if(npc.isPlayer() || npc.isExternalControl() || npc.isDown())
    return false;
  if(transfer.phase!=Transfer::Idle)
    return false;
  // Never give up the current player for an actor without a safe first step.
  if((old || id!=PlayerId::Local || !otherPlayers.empty()) && wdynamic->movingTerrain()) {
    auto& window=wdynamic->terrainWindow();
    const auto areas=playerAreas(id,npc.position());
    if(wdynamic->collision().terrainQueries()->starting())
      wmatrix->prepareFreePointVisibility();
    if(!std::all_of(areas.begin(),areas.end(),[&](const auto& area){ return window.coversStep(area); }) &&
       !window.tryPrime(areas)) {
      window.cancelPreparation();
      return false;
      }
    }

  if(old!=nullptr)
    releasePlayer(id);
  npc.setProcessPolicy(NpcProcessPolicy::Player);
  npc.clearState(true);
  npc.clearAiQueue();
  npc.clearPerceptions();
  if(id==PlayerId::Local)
    npcPlayer = &npc;
  else
    otherPlayers.emplace(id,&npc);
  if(npcPhysicsStreaming())
    wobj().updateSimTiers();
  if(wdynamic->movingTerrain() && !wdynamic->collision().terrainQueries()->starting())
    lastCoveredPosition[&npc]=npc.position();
  return true;
  }

bool World::releasePlayer(PlayerId id) {
  auto* npc = player(id);
  if(!npc || (id==PlayerId::Local && transfer.phase!=Transfer::Idle))
    return false;
  forgetPlayer(*npc);
  npc->setProcessPolicy(NpcProcessPolicy::AiNormal);
  if(!npc->isDown())
    npc->resumeAiRoutine();
  return true;
  }

void World::forgetPlayer(Npc& npc) {
  lastCoveredPosition.erase(&npc);
  if(npcPlayer==&npc) {
    if(residency) residency->predictArrival({});
    npcPlayer = nullptr;
    }
  else if(!otherPlayers.empty())
    std::erase_if(otherPlayers,[&](const auto& entry){ return entry.second==&npc; });
  }

void World::requireSinglePlayer() const {
  // A standalone world snapshot has no session roster.
  if(!otherPlayers.empty())
    throw std::runtime_error("Additional players must leave before saving or changing worlds");
  }

void World::postInit() {
  // NOTE: level inspector override player stats globaly
  // lvlInspector.reset(new Npc(*this,rules().getSymbolIndex("PC_Levelinspektor"),""));

  // game.rules()->inserNpc("Snapper",wmatrix->startPoint().name);
  }

void World::load(Serialize &fin) {
  wobj().releaseSocietyWalks();
  if(societyProjection)
    societyProjection->wakeAll(*this);
  wobj().wakeAllFarIdle();
  societyProjection.reset();
  spellFields.clear();
  stuckArrows.clear();
  nextArrowTraceId = 1;
  blood.clear();
  nextBloodStainId = 1;
  fin.setContext(this);
  fin.setEntry("worlds/",wname,"/world");

  const auto loadRooms=[&](BspTreeState& tree) {
    uint32_t sz=0;
    fin.read(sz);
    std::string tag;
    for(size_t i=0;i<sz;++i) {
      int32_t guild=GuildNone;
      fin.read(tag,guild);
      if(auto p=tree.portalAt(tag))
        p->guild=guild;
      }
    };
  loadRooms(bsp);
  if(hasJoinedPass()) {
    if(!fin.setEntry("worlds/",wname,"/regional-rooms"))
      throw std::runtime_error("Missing regional rooms");
    loadRooms(neighbourBsp);
    const auto saved=RegionalSave::read(fin,*WorldRegions::find(wname));
    if(saved.pair!=passages)
      throw std::runtime_error("Regional save does not match the loaded terrain pair");
    if(saved.addon!=joinedAddon || (joinedAddon && saved.ocean!=layout->hasOcean()))
      throw std::runtime_error("Regional save requires matching portal terrain");
    if(joinedAddon) {
      if(!fin.setEntry("worlds/",wname,"/addon-rooms"))
        throw std::runtime_error("Missing portal rooms");
      loadRooms(addonBsp);
      }
    storyInAddon=saved.inAddon;
    visitedAddon=saved.visitedAddon;
    storyInNeighbour=saved.other;
    visitedNeighbour=saved.visited;
    }
  loadTeleport(fin);
  // Loading replaces the NPCs. Pose updates must not sample the previous hero.
  lastCoveredPosition.clear();
  npcPlayer = nullptr;
  otherPlayers.clear();
  wobj().load(fin);
  bindComponents(&fin);
  npcPlayer = wobj().findHero();
  if(transfer.phase!=Transfer::Idle && (!npcPlayer || !transfer.owns(npcPlayer->entityId())))
    throw std::runtime_error("teleport save belongs to another actor");
  if(teleporting())
    detachTraveller();
  bodySweepMinute = -1;
  loadBodyTraces(fin);
  wdynamic->setTraceTime(gameMinute());
  wdynamic->loadDynamicGroups(fin);
  loadElementalField(fin);
  loadWaterState(fin);
  clearClothGpu();
  loadStuckArrows(fin);
  loadBloodStains(fin);
  residents=ResidentDistrict::load(fin,*this);
  if(npcPhysicsStreaming())
    wobj().updateSimTiers();
  if(const char* env=std::getenv("JIVAT_PLACED_CENSUS_DIGEST"); env!=nullptr && std::string_view(env)=="1") {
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
  requireSinglePlayer();
  saveSnapshot(fout);
  }

void World::saveSnapshot(Serialize& fout) {
  if(!wobj().walkEnds.empty())
    Tempest::Log::i("Society walk: materializing ",wobj().walkEnds.size()," intervals for save");
  wobj().releaseSocietyWalks();
  // The pose is saved with its solved bones: no NPC may still owe frames to the animation LOD.
  if(persistentSocietyEnabled())
    societyProjection->wakeAll(*this);
  wobj().wakeAllFarIdle();
  wobj().syncDeferredAnimation();
  fout.setContext(this);
  fout.setEntry("worlds/",wname,"/world");

  const auto saveRooms=[&](const BspTreeState& tree) {
    fout.write(uint32_t(tree.sectorsData.size()));
    for(size_t i=0;i<tree.sectorsData.size();++i)
      fout.write(tree.sectors[i].name,tree.sectorsData[i].guild);
    };
  saveRooms(bsp);
  if(hasJoinedPass()) {
    fout.setEntry("worlds/",wname,"/regional-rooms");
    saveRooms(neighbourBsp);
    if(joinedAddon) {
      fout.setEntry("worlds/",wname,"/addon-rooms");
      saveRooms(addonBsp);
      }
    }

  wobj().save(fout);
  regionalSave().save(fout);
  saveTeleport(fout);
  wdynamic->saveDynamicGroups(fout);
  saveElementalField(fout);
  saveWaterState(fout);
  saveStuckArrows(fout);
  wobj().savePlacedItems(fout);
  saveBodyTraces(fout);
  saveBloodStains(fout);
  if(residents)
    residents->save(fout,*this);
  }

void World::updateAnimation(uint64_t dt) {
  wobj().updateAnimation(dt);
  if(wdynamic!=nullptr)
    wdynamic->finishCloth();
  if(wview!=nullptr && FoliageActors::enabled()) {
    std::array<Tempest::Vec4,FoliageActors::MaxActors> packed = {};
    uint32_t count = 0;
    if(npcPlayer!=nullptr) {
      const auto p = npcPlayer->position();
      const auto c = npcPlayer->navigationCapsule();
      const auto hero = FoliageActors::packCapsule(p, c.x, c.y);
      auto& close = foliageNear;
      close.clear();
      wobj().detectNpc(p.x, p.y, p.z, FoliageActors::MaxRangeCm, [&](Npc& n) {
        if(&n==npcPlayer || n.isDead())
          return;
        const auto np = n.position();
        const auto d  = np - p;
        const auto nc = n.navigationCapsule();
        close.push_back({FoliageActors::packCapsule(np, nc.x, nc.y), d.quadLength()});
        });
      count = FoliageActors::select(&hero, close.data(), close.size(), packed);
      }
    wview->setFoliageActors(packed.data(), count);
    }
  }

void World::catchUpAnimation() {
  updateSocietyInterest();
  wobj().catchUpAnimation();
  if(societyProjection)
    societyProjection->writeProfile();
  }

void World::resetPositionToTA(bool restoringWorld) {
  wobj().resetPositionToTA(restoringWorld);
  }

std::unique_ptr<Npc> World::takeHero() {
  if(residency) residency->predictArrival({});
  lastCoveredPosition.erase(npcPlayer);
  return wobj().takeNpc(npcPlayer);
  }

void World::scaleTime(uint64_t& dt) {
  globFx->scaleTime(dt);
  }

bool World::preparePhysicsStep(uint64_t dt,uint64_t& installed) {
  installed=0;
  if(emptyPhysicsWindow() && !physicsAreas.empty()) {
    wdynamic->terrainWindow().reset();
    physicsAreas.clear();
    }
  if(hasPlayers() && wdynamic->movingTerrain()) {
    auto& window=wdynamic->terrainWindow();
    // Only rewind uncovered actors. Keep gravity and input running at the edge.
    const auto recover=[&](Npc& npc) {
      const auto covered=[&](const auto& p) {
        return window.coversStep(terrainDemand(p,NpcSimTiers::PhysicsRadius,0,0,0));
        };
      if(covered(npc.position()))
        return true;
      auto last=lastCoveredPosition.find(&npc);
      if(last==lastCoveredPosition.end() || !covered(last->second))
        return false;
      auto pos=last->second;
      const bool airborne=npc.isInAir() || npc.isFalling();
      if(airborne)
        pos.y=npc.position().y;
      if(!npc.setPosition(pos))
        return false;
      if(!airborne)
        npc.clearSpeed();
      npc.updateTransform();
      return true;
      };
    // The local transfer owns the pending terrain batch. Other players
    // can still walk on published ground while the destination is loading.
    if(transfer.phase!=Transfer::Idle) {
      for(auto& entry:otherPlayers) {
        if(!recover(*entry.second))
          return false;
        lastCoveredPosition[entry.second]=entry.second->position();
        }
      return true;
      }
    const auto started=LoadProbe::now();
    const auto areas=playerAreas();
    const auto demandMs=LoadProbe::msSince(started);
    const auto before=LoadProbe::enabled() ? window.installs() : 0;
    if(wdynamic->collision().terrainQueries()->starting()) {
      if(npcPhysicsStreaming())
        wmatrix->prepareFreePointVisibility();
      if(!window.tryPrime(areas))
        throw std::runtime_error(window.error());
      }
    else {
      const auto step=window.walk(areas);
      if(step==TerrainWindow::State::Loading)
        return false;
      if(step==TerrainWindow::State::Failed) {
        if(npcPlayer && !recover(*npcPlayer))
          return false;
        for(auto& entry:otherPlayers)
          if(!recover(*entry.second))
            return false;
        }
      }
    // Only completed steps advance the velocity sample. Retries reuse it.
    forecasts.clear();
    const auto observe=[&](Npc* actor) {
      const auto p=actor->position();
      const auto last=lastCoveredPosition.find(actor);
      const auto delta=last==lastCoveredPosition.end() ? Tempest::Vec3{} : p-last->second;
      const auto arrival=predictArrival(p,delta,previousStepMs);
      if(actor==npcPlayer && residency)
        residency->predictArrival(arrival);
      if(arrival)
        forecasts.push_back(terrainDemand(*arrival,NpcSimTiers::PhysicsRadius,0,0,0));
      lastCoveredPosition[actor]=p;
      };
    if(npcPlayer)
      observe(npcPlayer);
    for(auto& entry:otherPlayers)
      observe(entry.second);
    previousStepMs=dt;
    window.prefetch(forecasts);
    if(LoadProbe::enabled() && before!=window.installs())
      installed=window.installs();
    if(LoadProbe::enabled() && tickCount()%500<dt) {
      const auto s=window.stats();
      Tempest::Log::i("[physics-window] tick=",tickCount()," demand_ms=",demandMs," installs=",s.installs,
                      " prefetch_reads=",s.prefetchReads," prefetch_hits=",s.prefetchHits,
                      " pending_max=",s.pendingMax," stalls=",s.stalls," cancelled=",s.cancelled,
                      " peak_pair=",s.peakSurfaceBytes," peak_pages=",s.peakBytes);
      }
    }
  return true;
  }

void World::tick(uint64_t dt,uint64_t installed) {
  if(LoadProbe::enabled() && tickCount()%500<dt) {
    double rss=0,footprint=0;
    LoadProbe::processMb(rss,footprint);
    const auto p=wdynamic->physicsStats();
    Tempest::Log::i("[physics-sample] tick=",tickCount()," rss_mb=",rss," footprint_mb=",footprint,
                    " bodies=",p.bodies," step_ms=",p.stepMilliseconds);
    }
  wdynamic->setTraceTime(gameMinute());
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
  { FrameProfile::Scope timing(FrameProfile::Zone::WorldLogic); wobj().tick(dt,dt); }
  { FrameProfile::Scope timing(FrameProfile::Zone::Prepare); wobj().prepareRagdolls(); }
  if(const auto* pl=player())
    wdynamic->setFragmentObserver(pl->position());
  tickElemental(dt);
  { FrameProfile::Scope timing(FrameProfile::Zone::Physics); wdynamic->tick(dt,true); }
  if(installed)
    Tempest::Log::i("[physics-after-install] id=",installed," tick=",tickCount(),
                    " step_ms=",wdynamic->physicsStats().stepMilliseconds);
  if(auto* streams=wdynamic->collision().waterfall()) {
    FrameProfile::Scope waterContacts(FrameProfile::Zone::WaterContacts);
    streams->beginContacts();
    auto actor = [&](Npc& npc) {
      streams->obstacle(uint64_t(reinterpret_cast<uintptr_t>(&npc)),
                        npc.position()+Tempest::Vec3(0,88,0),{38,88,38},{},true);
      };
    if(npcPlayer)
      actor(*npcPlayer);
    wobj().detectNpcNear([&](Npc& npc) { if(&npc!=npcPlayer) actor(npc); });
    for(const auto& b:wdynamic->collision().flowBodies())
      streams->obstacle(b.id,b.center,b.halfSize,b.velocity,false);
    waterContacts.finish();
    streams->advance(wdynamic.get(),tickCount());
    }
  updateStuckArrows(dt);
  { FrameProfile::Scope timing(FrameProfile::Zone::Sync); wobj().syncRagdolls(); }
  tickClothGpu(dt);
  sweepBodies();
  if(societyProjection)
    societyProjection->sample(*this);
  FrameProfile::Scope timing(FrameProfile::Zone::WorldMisc);
  if(auto pl = player(); pl!=nullptr && !SimHooks::arenaFrozenWorld())
    wsound.tick(*pl);
  if(!componentStream) {
    for(auto* group:attachments) group->tick();
    }
  else if(!wview)
    pumpComponents();
  globFx->tick(dt);
  tickTeleport();
  }

uint64_t World::implTickCount() const {
  return GameHost::inst().sessionTickCount(game);
  }

void World::setDayTime(int32_t h, int32_t min) {
  wobj().releaseSocietyWalks();
  wobj().wakeAllFarIdle();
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
  wobj().resetPositionToTA();
  }

gtime World::time() const {
  return GameHost::inst().sessionTime(game);
  }

void World::probeMemory(std::string_view stage) const {
  if(!LoadProbe::enabled()) return;
  if(wdynamic && wdynamic->demand().enabled()) {
    const auto stats=wdynamic->demand().stats();
    const auto shape=wdynamic->staticCollisionStats();
    Tempest::Log::i("[loadprobe-demand] stage=",stage," queries=",stats.queries," cells=",stats.cells,
                    " outside=",stats.outside," wakes=",stats.wakes," shape_bytes=",shape.shapeBytes,
                    " triangles=",shape.triangles);
    }
  Resources::probeMemory(stage);
  if(wview) wview->probeMemory(stage);
  Tempest::Log::i("[loadprobe-owner] stage=",stage," name=waynet_cpu bytes=",wmatrix->probeCpuBytes());
  Tempest::Log::i("[loadprobe-owner] stage=",stage," name=vob_objects_cpu bytes=",wobj().probeVobBytes());
  Tempest::Log::i("[loadprobe-owner] stage=",stage," name=script_state_payload_cpu bytes=",
                 rules().scriptStatePayloadSize());
  }

bool World::hasBodyForOwner(std::string_view id, uint32_t ownerTag) const {
  if(wdynamic == nullptr)
    return false;
  return wdynamic->waterVolumes().findBody(id, ownerTag) != nullptr;
  }

bool World::hasPortForOwner(std::string_view id, bool isSink, uint32_t ownerTag) const {
  if(wdynamic == nullptr)
    return false;
  const auto& vols = wdynamic->waterVolumes();
  return isSink ? (vols.findSink(id, ownerTag) != nullptr)
                : (vols.findSource(id, ownerTag) != nullptr);
  }

std::string_view World::waterOwnerWorld(uint32_t tag) const {
  if(tag==0)
    return name();
  if(tag==1)
    return pairedNeighbourWorld_;
  return tag==2 && joinedAddon ? layout->addonFrame().world : std::string_view{};
  }

Tempest::Vec3 World::waterOwnerShift(uint32_t tag) const {
  if(tag==1)
    return pairedNeighbourShift_;
  if(tag==2 && joinedAddon)
    return layout->addonFrame().origin-regionOrigin();
  return {};
  }

void World::hydrateWaterVolumes() {
  if(wdynamic == nullptr)
    return;

  std::vector<WaterVolumes::Body> bodies;
  std::vector<WaterVolumes::Port> sources;
  std::vector<WaterVolumes::Port> sinks;

  auto appendWater = [&](const modkit::WorldWaterDef& def, const Tempest::Vec3& shift, uint32_t ownerTag) {
    bodies.reserve(bodies.size() + def.bodies.size());
    for(const auto& src : def.bodies) {
      WaterVolumes::Body dst;
      dst.id = src.id;
      switch(src.shape) {
        case modkit::WaterBodyShape::Box:      dst.shape = WaterVolumes::Shape::Box; break;
        case modkit::WaterBodyShape::Cylinder: dst.shape = WaterVolumes::Shape::Cylinder; break;
        case modkit::WaterBodyShape::Sphere:   dst.shape = WaterVolumes::Shape::Sphere; break;
        }
      dst.center       = Tempest::Vec3(src.center.x, src.center.y, src.center.z) + shift;
      dst.halfExtents  = Tempest::Vec3(src.halfExtents.x, src.halfExtents.y, src.halfExtents.z);
      dst.radius       = src.radius;
      dst.halfHeight   = src.halfHeight;
      dst.level        = src.level + shift.y;
      dst.defaultLevel = src.defaultLevel + shift.y;
      dst.minLevel     = src.minLevel + shift.y;
      dst.maxLevel     = src.maxLevel + shift.y;
      dst.viscosity    = src.viscosity;
      dst.recoveryRate = src.recoveryRate;
      dst.flow         = Tempest::Vec3(src.flow.x, src.flow.y, src.flow.z);
      dst.persistent   = src.persistent;
      dst.ownerTag     = ownerTag;
      bodies.push_back(std::move(dst));
      }

    auto appendPorts = [&](const std::vector<modkit::WaterPortDef>& in,
                           std::vector<WaterVolumes::Port>& out) {
      out.reserve(out.size() + in.size());
      for(const auto& src : in) {
        WaterVolumes::Port dst;
        dst.id         = src.id;
        dst.bodyId     = src.bodyId;
        dst.pos        = Tempest::Vec3(src.pos.x, src.pos.y, src.pos.z) + shift;
        dst.radius     = src.radius;
        dst.rate       = src.rate;
        dst.flow       = Tempest::Vec3(src.flow.x, src.flow.y, src.flow.z);
        dst.enabled    = src.enabled;
        dst.persistent = src.persistent;
        dst.ownerTag   = ownerTag;
        out.push_back(std::move(dst));
        }
      };

    appendPorts(def.sources, sources);
    appendPorts(def.sinks,   sinks);
    };

  for(uint32_t tag=0;tag<waterOwnerCount();++tag)
    if(const auto* def=game.contentRegistry().findWorldByFile(waterOwnerWorld(tag)))
      appendWater(def->water,waterOwnerShift(tag),tag);

  wdynamic->waterVolumes().setBodiesAndPorts(
      std::move(bodies), std::move(sources), std::move(sinks));
  }

modkit::WaterOverrideState World::exportPersistentWaterState(uint32_t ownerTag) const {
  modkit::WaterOverrideState out;
  if(wdynamic == nullptr)
    return out;
  const auto& vols = wdynamic->waterVolumes();
  for(const auto& b : vols.bodies()) {
    if(!b.persistent || b.ownerTag!=ownerTag)
      continue;
    modkit::WaterBodyOverride ov;
    ov.id           = b.id;
    ov.hasLevel     = true;
    ov.level        = b.level-waterOwnerShift(ownerTag).y;
    ov.hasViscosity = true;
    ov.viscosity    = b.viscosity;
    ov.hasFlow      = true;
    ov.flow         = modkit::Vec3f{b.flow.x, b.flow.y, b.flow.z};
    ov.persistent   = true;
    ov.reset        = false;
    out.bodies.push_back(std::move(ov));
    }
  auto exportPorts = [&](const std::vector<WaterVolumes::Port>& ports, bool isSink) {
    for(const auto& p : ports) {
      if(!p.persistent || p.ownerTag!=ownerTag)
        continue;
      modkit::WaterPortOverride ov;
      ov.id         = p.id;
      ov.isSink     = isSink;
      ov.hasEnabled = true;
      ov.enabled    = p.enabled;
      ov.hasRate    = true;
      ov.rate       = p.rate;
      ov.hasFlow    = true;
      ov.flow       = modkit::Vec3f{p.flow.x, p.flow.y, p.flow.z};
      ov.hasRadius  = true;
      ov.radius     = p.radius;
      ov.persistent = true;
      out.ports.push_back(std::move(ov));
      }
    };
  exportPorts(vols.sources(), false);
  exportPorts(vols.sinks(), true);
  return out;
  }

void World::applyWaterOverrides(const modkit::WaterOverrideState& state,
                                std::optional<uint32_t> ownerTag) {
  if(wdynamic == nullptr)
    return;
  auto& vols = wdynamic->waterVolumes();
  for(const auto& ov : state.bodies) {
    if(ov.reset) {
      vols.resetBody(ov.id, /*immediate=*/true, ownerTag);
      if(!ov.hasLevel && !ov.hasViscosity && !ov.hasFlow)
        continue;
      }
    auto* b = vols.findBody(ov.id, ownerTag);
    if(b == nullptr)
      continue;
    bool appliedAny = false;
    if(ov.hasLevel && std::isfinite(ov.level)) {
      const float clamped = std::clamp(ov.level, b->minLevel, b->maxLevel);
      vols.setBodyLevel(ov.id, clamped, ov.persistent, ownerTag);
      appliedAny = true;
      }
    if(ov.hasViscosity && std::isfinite(ov.viscosity) && ov.viscosity >= 0.f) {
      vols.setBodyViscosity(ov.id, ov.viscosity, ov.persistent, ownerTag);
      appliedAny = true;
      }
    if(ov.hasFlow && std::isfinite(ov.flow.x) && std::isfinite(ov.flow.y) && std::isfinite(ov.flow.z)) {
      vols.setBodyFlow(ov.id, Tempest::Vec3(ov.flow.x, ov.flow.y, ov.flow.z), ov.persistent, ownerTag);
      appliedAny = true;
      }
    if(!appliedAny)
      vols.setBodyLevel(ov.id, b->level, ov.persistent, ownerTag);
    }
  for(const auto& ov : state.ports) {
    std::optional<bool> en = ov.hasEnabled ? std::optional<bool>(ov.enabled) : std::nullopt;
    std::optional<float> rt = (ov.hasRate && std::isfinite(ov.rate) && ov.rate >= 0.f)
        ? std::optional<float>(ov.rate) : std::nullopt;
    std::optional<Tempest::Vec3> fl = (ov.hasFlow && std::isfinite(ov.flow.x) &&
                                       std::isfinite(ov.flow.y) && std::isfinite(ov.flow.z))
        ? std::optional<Tempest::Vec3>(Tempest::Vec3(ov.flow.x, ov.flow.y, ov.flow.z))
        : std::nullopt;
    std::optional<float> rad = (ov.hasRadius && std::isfinite(ov.radius) && ov.radius > 0.f)
        ? std::optional<float>(ov.radius) : std::nullopt;
    vols.setPortState(ov.isSink, ov.id, en, rt, fl, rad, ov.persistent, ownerTag);
    }
  }

void World::saveWaterState(SaveArchive& fout) const {
  if(wdynamic == nullptr)
    return;
  const auto& vols = wdynamic->waterVolumes();
  std::vector<const WaterVolumes::Body*> bodies;
  for(const auto& b : vols.bodies()) {
    if(b.persistent)
      bodies.push_back(&b);
    }
  struct PortRef {
    const WaterVolumes::Port* port = nullptr;
    bool isSink = false;
    };
  std::vector<PortRef> ports;
  for(const auto& p : vols.sources()) {
    if(p.persistent)
      ports.push_back({&p, false});
    }
  for(const auto& p : vols.sinks()) {
    if(p.persistent)
      ports.push_back({&p, true});
    }
  if(bodies.empty() && ports.empty())
    return;

  fout.setEntry("worlds/", wname, "/water-state");
  fout.write(uint32_t(0x31545757u), uint16_t(2u), wname); // "WWT1", schema 2
  fout.write(uint32_t(bodies.size()));
  for(const auto* b : bodies) {
    fout.write(b->id, b->ownerTag, b->level, b->viscosity, b->flow, b->persistent);
    }
  fout.write(uint32_t(ports.size()));
  for(const auto& pr : ports) {
    const auto* p = pr.port;
    fout.write(p->id, p->ownerTag, uint8_t(pr.isSink ? 1 : 0), p->enabled, p->rate,
               p->flow, p->radius, p->persistent);
    }
  }

void World::loadWaterState(SaveArchive& fin) {
  hydrateWaterVolumes();
  if(!fin.setEntry("worlds/", wname, "/water-state"))
    return;
  try {
    const size_t       kMaxWorldStateBodies = modkit::kMaxWaterBodiesPerWorld * waterOwnerCount();
    const size_t       kMaxWorldStatePorts  = (modkit::kMaxWaterSourcesPerWorld + modkit::kMaxWaterSinksPerWorld) * waterOwnerCount();
    constexpr size_t   kMaxWaterIdLen       = modkit::kMaxWaterIdLength;
    constexpr uint64_t kMaxWaterEntryBytes  = 4ull * 1024ull * 1024ull;
    if(fin.remainingBytes() > kMaxWaterEntryBytes) {
      Tempest::Log::e("water state load: entry exceeds budget");
      return;
      }

    auto readBoundedStr = [&](std::string& out, size_t maxLen) -> bool {
      uint32_t sz = 0;
      fin.read(sz);
      if(size_t(sz) > maxLen || uint64_t(sz) > fin.remainingBytes())
        return false;
      out.resize(sz);
      if(sz > 0)
        fin.readBytes(&out[0], sz);
      return true;
      };

    uint32_t magic = 0;
    uint16_t schema = 0;
    std::string savedWorld;
    fin.read(magic, schema);
    if(magic != 0x31545757u || (schema != 1u && schema != 2u))
      return;
    if(!readBoundedStr(savedWorld, kMaxWaterIdLen)) {
      Tempest::Log::e("water state load: invalid world name");
      return;
      }

    const uint64_t minBodyBytes = (schema >= 2u) ? 29ull : 25ull;
    const uint64_t minPortBytes = (schema >= 2u) ? 31ull : 27ull;

    std::vector<modkit::WaterOverrideState> states(waterOwnerCount());
    uint32_t bodyCount = 0;
    fin.read(bodyCount);
    if(size_t(bodyCount) > kMaxWorldStateBodies ||
       uint64_t(bodyCount) * minBodyBytes > fin.remainingBytes()) {
      Tempest::Log::e("water state load: invalid body count");
      return;
      }
    for(uint32_t i = 0; i < bodyCount; ++i) {
      modkit::WaterBodyOverride b;
      uint32_t ownerTag = 0;
      Tempest::Vec3 fl{};
      if(!readBoundedStr(b.id, kMaxWaterIdLen) || b.id.empty()) {
        Tempest::Log::e("water state load: invalid body id");
        return;
        }
      if(schema >= 2u)
        fin.read(ownerTag, b.level, b.viscosity, fl, b.persistent);
      else
        fin.read(b.level, b.viscosity, fl, b.persistent);
      b.hasLevel     = true;
      b.hasViscosity = true;
      b.hasFlow      = true;
      b.flow         = modkit::Vec3f{fl.x, fl.y, fl.z};
      if(ownerTag>=states.size()) {
        Tempest::Log::e("water state load: invalid owner");
        return;
        }
      states[ownerTag].bodies.push_back(std::move(b));
      }
    uint32_t portCount = 0;
    fin.read(portCount);
    if(size_t(portCount) > kMaxWorldStatePorts ||
       uint64_t(portCount) * minPortBytes > fin.remainingBytes()) {
      Tempest::Log::e("water state load: invalid port count");
      return;
      }
    for(uint32_t i = 0; i < portCount; ++i) {
      modkit::WaterPortOverride p;
      uint32_t ownerTag = 0;
      uint8_t sinkFlag = 0;
      Tempest::Vec3 fl{};
      if(!readBoundedStr(p.id, kMaxWaterIdLen) || p.id.empty()) {
        Tempest::Log::e("water state load: invalid port id");
        return;
        }
      if(schema >= 2u)
        fin.read(ownerTag, sinkFlag, p.enabled, p.rate, fl, p.radius, p.persistent);
      else
        fin.read(sinkFlag, p.enabled, p.rate, fl, p.radius, p.persistent);
      p.isSink     = (sinkFlag != 0);
      p.hasEnabled = true;
      p.hasRate    = true;
      p.hasFlow    = true;
      p.hasRadius  = true;
      p.flow       = modkit::Vec3f{fl.x, fl.y, fl.z};
      if(ownerTag>=states.size()) {
        Tempest::Log::e("water state load: invalid owner");
        return;
        }
      states[ownerTag].ports.push_back(std::move(p));
      }
    for(uint32_t tag=0;tag<states.size();++tag)
      if(!states[tag].empty())
        applyWaterOverrides(states[tag],schema>=2u ? std::optional<uint32_t>(tag) : std::nullopt);
    }
  catch(const std::exception& e) {
    Tempest::Log::e("water state load: ", e.what());
    }
  }
