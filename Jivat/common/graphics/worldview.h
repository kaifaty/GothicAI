#pragma once

#include <Tempest/Device>
#include <span>
#include <vector>
#include <Tempest/Shader>

#include "graphics/vsmgrid.h"
#include "asset/worldtypes.h"

#include "graphics/mesh/landscape.h"
#include "graphics/meshobjects.h"
#include "graphics/hair/hairrenderer.h"
#include "graphics/mesh/protomesh.h"
#include "graphics/pfx/pfxobjects.h"
#include "graphics/clothgpu.h"
#include "graphics/envfield.h"
#include "graphics/pfx/gpuparticles.h"
#include "graphics/sky/sky.h"
#include "lightsource.h"
#include "lightgroup.h"
#include "houselamps.h"
#include "aquaticfield.h"
#include "forestfield.h"
#include "worlddecaldata.h"
#include "watershore.h"
#include "farriver.h"
#include "watersolver.h"
#include "waterdebris.h"
#include "waterrain.h"
#include "landscapeseamfield.h"
#include "waterfallstream.h"
#include "graphics/waterfalls.h"
#include "riverflow.h"
#include "graphics/grass/grassauto.h"
#include "graphics/grass/grassbend.h"
#include "sceneglobals.h"
#include "visualobjects.h"

namespace Tempest { class Painter; }
namespace WorldEntities { class ComponentQueue; }
class World;
class Camera;
class ParticleFx;
class PackedMesh;
class ChunkResidency;
class LandscapePages;
class WaterMap;
class StreamedVisual;
class GrassField;
struct ChunkId;
struct ChunkTable;
struct OceanPatch;
namespace asset { struct WorldMesh; }

class WorldView {
  public:
    void probeMemory(std::string_view stage) const;

    WorldView(const PackedMesh& wmesh, std::string_view skyPreset);
    WorldView(std::pair<Tempest::Vec3,Tempest::Vec3> bounds, std::string_view skyPreset);
    ~WorldView();

    void startLandscapeStreaming(asset::WorldMesh&& mesh, ChunkResidency& residency, double preloadMs);
    void startNeighbour(asset::WorldMesh&& mesh, ChunkTable&& chunks, Tempest::Vec3 shift);
    void startOcean(std::span<const OceanPatch> sheets);
    const ChunkResidency* neighbourResidency(size_t index=0) const;
    // Region zero is the primary landscape. Neighbours follow in registration order.
    size_t residentLandscapeCells(size_t region) const;
    // Loads every non-empty landscape chunk from the catalogue (.wcb) into paged GPU storage without stitching a whole WorldMesh (Д3 task 9).
    void loadCompleteLandscape(const asset::WorldMesh& landscape, const ChunkTable& chunks);
    void startVisualStreaming(ChunkResidency& residency, WorldEntities::ComponentQueue& queue);
    void retireStatic(std::shared_ptr<ProtoMesh> model);
    void detachVisualQueue();
    void addStreamedVisual(StreamedVisual& visual, ChunkId id);
    void removeStreamedVisual(StreamedVisual& visual, bool release = true);
    void moveStreamedVisual(StreamedVisual& visual, ChunkId id);
    void replaceStreamedVisual(StreamedVisual& previous, StreamedVisual& next);
    void setTextureResidency(ChunkResidency* residency) { visuals.setTextureResidency(residency); }
    // every owner's distance demand due now, before the first frame's synchronous texture loading
    void flushTextureDemand() { visuals.updateTextureView(true); }
    void dumpTextureOwners(const std::filesystem::path& file) const { visuals.dumpTextureOwners(file); }
    std::span<const std::string_view> predictedModels() const;
    void prepareLandscapeWork(bool preparingArrival=false);
    void finishLandscapeUpdate();
    bool landscapeReady() const;
    enum class Arrival { Pending, Ready, Failed };
    Arrival arrivalView(const Tempest::Vec3& at) const;
    // the grass round the camera (graphics/grass/grassfield.h); nullptr: no streamed landscape, or switched off
    GrassField* grassField() const { return grass.get(); }
    std::string landscapeWaitState() const;

    const LightSource&        mainLight() const;
    const Tempest::Vec3&      ambientLight() const;
    std::pair<Tempest::Vec3, Tempest::Vec3> bbox() const;

    bool isInPfxRange(const Tempest::Vec3& pos) const;

    void preFrameUpdate(const Camera& camera, uint64_t tickCount, uint8_t fId);
    void postFrameupdate();

    void prepareGlobals(Tempest::Encoder<Tempest::CommandBuffer> &cmd, uint8_t fId);

    void setGbuffer(const Tempest::Texture2d& diffuse, const Tempest::Texture2d& norm, Tempest::Size output);
    void setShadowMaps (const Tempest::Texture2d* shadow[]);
    void setVirtualShadowMap(bool enabled,
                             const Tempest::ZBuffer& pageData,
                             const Tempest::StorageImage& pageTbl,
                             const Tempest::StorageImage& pageHiZ,
                             const Tempest::StorageBuffer& pageList);
    void setHiZ(const Tempest::Texture2d& hiZ);
    void setSceneImages(const Tempest::Texture2d& clr, const Tempest::Texture2d& depthAux, const Tempest::ZBuffer& depthNative);
    // TAA: the sub-pixel shift of the main projection for the next preFrameUpdate (nullptr: none)
    void setJitter(const Tempest::Matrix4x4* jitter) { sGlobal.setJitter(jitter); }
    void setMipBias(float bias) { sGlobal.setMipBias(bias); }
    void setTaaFrame(bool taa, bool lampTaa, uint32_t frame) { sGlobal.setTaaFrame(taa, lampTaa, frame); }
    void setLandscapeMask(bool enabled) { sGlobal.setLandscapeMask(enabled); }
    // motion vectors of objects (graphics plan 1b): the previous copy of the instance buffer and the scene's part;
    // before preFrameUpdate, so that this frame's commit already keeps the history
    void setMotionVectors(bool enabled, const Tempest::Matrix4x4& reprojectClip, const Tempest::Matrix4x4& viewProjectPrev);
    void setTaaReactiveLref(float lref);
    void setVsmLampNear(float cm) { sGlobal.setVsmLampNear(cm); }
    void setLampNearKnee(float knee) { sGlobal.setLampNearKnee(knee); }
    void setVsmLampSides(uint32_t sides) { sGlobal.setVsmLampSides(sides); }
    void setVsmStudy(uint32_t bits) { sGlobal.setVsmStudy(bits); }
    void setFoliageActors(const Tempest::Vec4* actors, uint32_t count) { sGlobal.setFoliageActors(actors, count); }
    void setReflectionsFlags(bool probeSpecular, bool surfaceRefl) { sGlobal.setReflectionsFlags(probeSpecular, surfaceRefl); }
    void setSkinSss(bool enabled) { sGlobal.setSkinSss(enabled); }
    void setParallax(bool enabled, float scaleMul = 1.f) { sGlobal.setParallax(enabled, scaleMul); }
    void setClouds(const Tempest::Vec4& params, const Tempest::Vec4& wind) { sGlobal.setClouds(params, wind); }
    void setGrassBender(const Tempest::Vec3& pos, float radiusCm) { sGlobal.setGrassBender(pos, radiusCm); }
    void setWindEnabled(bool enabled, uint64_t period);
    void setFog(const Tempest::StorageImage& lut, const Tempest::StorageImage& lutMs);
    void setFogOcclusion(const Tempest::StorageImage* occlusion) { sGlobal.setFogOcclusion(occlusion); }
    void setIrradianceLut(const Tempest::StorageImage& lut);
    void setClothWind(bool enabled, float scale);
    void setOriginalClothMesh(const PackedMesh& mesh);
    void setOriginalClothVisible(bool visible);

    void dbgLights      (DbgPainter& p) const;

    bool updateLights(int64_t gameTime);
    void updateRtScene(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId);

    void updateFrustrum (const Frustrum fr[]);
    void visibilityPass (Tempest::Encoder<Tempest::CommandBuffer>& cmd, int pass, bool history = false,
                         bool visBufferActive = false, bool skipVisEligible = false);
    bool hasPagedVisBufferInstances(uint32_t hiddenTypes = 0u) const;
    bool hasSkinnedVisBufferCmds(uint32_t hiddenTypes = 0u) const;
    const VisualObjects& visualObjects() const { return visuals; }
    DrawCommands& treeHistoryCommands() { return visuals.treeHistoryCommands(); }
    void visibilityStats(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId);
    void visibilityVsm  (Tempest::Encoder<Tempest::CommandBuffer>& cmd, const Tempest::StorageBuffer* geometryStats,
                         const Tempest::StorageBuffer* vsmPageListOverride = nullptr,
                         DrawCommands::VsmPassMode mode = DrawCommands::VsmPassMode::All,
                         const Tempest::StorageBuffer* vsmStaticDirtyInd = nullptr);
    uint32_t vsmClusterCount() const;

    void drawHiZ        (Tempest::Encoder<Tempest::CommandBuffer>& cmd);
    void drawShadow     (Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t frameId, uint8_t layer);
    void drawVsm        (Tempest::Encoder<Tempest::CommandBuffer>& cmd,
                         const Tempest::StorageBuffer* vsmPageListOverride = nullptr);
    void prepareGrass   (Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t frameId,
                         const Tempest::Texture2d& hiZ, float depthRoundoff = 0.f);
    void prepareGrassCpu(uint8_t frameId);
    void prepareHair    (uint8_t frameId);
    void prepareClothGpu    (uint8_t frameId);
    void prepareGpuParticles(uint8_t frameId);
    void simulateHair   (Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t frameId);
    void simulateClothGpu(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t frameId);
    ClothGpu*           clothGpuRenderer() const { return clothGpu.get(); }
    void simulateGpuParticles(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t frameId);
    GpuParticles*       gpuParticles() const { return gpuPfx.get(); }
    void                emitGpuParticles(const GpuPfx::SpawnParams& params);
    void                emitBreakDebris (const Tempest::Vec3& pos, asset::MaterialGroup surface, float impulse);
    void                emitFireGpuSparks(const Tempest::Vec3& pos, float rateScale, float dtSec, uint32_t emitterId, float sizeScale = 1.f);
    bool hasOitHair     () const;
    void drawHairOitDepth(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t frameId) const;
    void drawHairOit    (Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t frameId,
                         const Tempest::StorageImage& skyIrradiance,
                         const Tempest::Attachment& skyViewLut,
                         const Tempest::Sampler& skySampler,
                         const Tempest::ZBuffer& hairDepth) const;
    void setHairWeatherWetness(const Wetness::State& state, bool instantOverride, float sunY);
    HairRenderer*       hairRenderer() const { return hair.get(); }
    HairRenderer::Item  addHair(const HairAsset* asset, const Tempest::Texture2d* rampOverride = nullptr);
    void drawGBuffer    (Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t frameId, bool landscapeOnly,
                         DrawCommands::HistoryDraw history = DrawCommands::HistoryDraw::Off,
                         uint32_t skipSkinnedVisBeforeCmdId = 0u);
    bool hasVisibleWater(const Frustrum& fr);
    void drawWater      (Tempest::Encoder<Tempest::CommandBuffer>& cmd);
    void drawMultiply   (Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t frameId);
    void drawTranslucent(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t frameId);
    // the shimmer of hot air (particles.d "haze"): drawn last, over a copy of the frame
    bool hasHaze        (uint8_t frameId) const;
    void setHazeImage   (const Tempest::Texture2d& frame);
    void drawHaze       (Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t frameId);
    FireHaze::Stats     fireHazeStats(uint8_t frameId = 0) const;

    MeshObjects::Mesh   addView      (std::string_view visual, int32_t headTex, int32_t teethTex, int32_t bodyColor);
    MeshObjects::Mesh   addView      (const ProtoMesh* visual, int32_t material = 0);
    MeshObjects::Mesh   addItmView   (std::string_view visual, int32_t material);
    MeshObjects::Mesh   addAtachView (const ProtoMesh::Attach& visual, const int32_t version);
    MeshObjects::Mesh   addStaticView(const ProtoMesh* visual, bool staticDraw = false,
                                      const Tempest::Matrix4x4* placement = nullptr);
    MeshObjects::Mesh   addStaticView(std::string_view visual);
    // A paged material can have its own lifetime independently of the rest of the mesh.
    VisualObjects::Item addPagedPart(const StaticMesh& mesh, uint32_t index, const Tempest::Matrix4x4& at,
                                     uint32_t capacity, const ClusterPageAsset* sector = nullptr) {
      const auto& sub = mesh.sub.at(index);
      return visuals.get(mesh,sub.material,sub.iboOffset,sub.iboLength,true,index,&at,sector,capacity);
      }
    MeshObjects::Mesh   addDecalView (const asset::VisualDecal& vob);
    LightGroup::Light   addLight     (std::string_view preset, const uint64_t timeOffset);
    LightGroup::Light   addLight     (const asset::LightPreset& preset, const uint64_t timeOffset);

    void                dbgClusters(Tempest::Painter& p, Tempest::Vec2 wsz);

    void setTreeOcclusionProbe(bool verify) { sGlobal.setTreeOcclusionProbe(verify); }
    void writeTreeOcclusionProbe(std::ostream& out, std::ostream& decisions) { visuals.writeTreeOcclusionProbe(out, decisions); }
    void writeTreeLevels(std::ostream& out) { visuals.writeTreeLevels(out); }
    void logVsmShadowProbe(uint64_t frameNo) const { visuals.logVsmShadowProbe(frameNo); }

    SceneGlobals&       sceneGlobals()       { return sGlobal; }
    const SceneGlobals& sceneGlobals() const { return sGlobal; }
    const Sky&          sky() const { return gSky; }
    const LightGroup&   lights() const { return gLights; }
    // the lamps of the world's houses, which go out before the house's bedtime (graphics/houselamps.h)
    HouseLamps&         houseLamps() { return houses; }
    // World-space single-species aquatic flora planner & spatial deconfliction (graphics/aquaticfield.h).
    AquaticField&       aquaticField()       { return aquatic; }
    const AquaticField& aquaticField() const { return aquatic; }
    // World-space single-species forest undergrowth planner & spatial deconfliction (graphics/forestfield.h).
    ForestField&        forestField()        { return forest; }
    const ForestField&  forestField()  const { return forest; }
    // Projected PBR world decals loaded from content/worlds/<WORLD>/decals.d/*.json (step D5).
    const std::vector<WorldDecalData::Decal>& worldDecals() const { return decals; }
    void                setWorldDecals(std::vector<WorldDecalData::Decal> list);
    // The world's water: set once while the world loads, before the first frame.
    void setWaterMap(std::shared_ptr<const WaterMap> map, bool simulated, std::shared_ptr<LiveWater> live,
                     std::shared_ptr<const RiverStateLoad> rivers) {
      flowing=simulated;
      const auto looks = map!=nullptr ? WaterSolver::looksOf(*map) : nullptr;
      shore.setMap(map);
      riverSys.setMap(map);
      solver.setMap(map, looks);
      rain.setWater(map, simulated ? live : nullptr);
      solver.setLive(std::move(live));
      farRivers.setWater(map, looks, rivers);
      debris.setRivers(rivers);
      solver.setRivers(std::move(rivers));
      water=std::move(map);
      setWaterOptics();
      }
    float               cameraDepth() const; // of the camera under the world's water, cm
    // Water shoreline height/proximity map for wet shore band & shore effects (Stage 6 / B8).
    WaterShore&         waterShore()       { return shore; }
    const WaterShore&   waterShore() const { return shore; }
    // Stage 3 ElementalField (CPU fire/ice/water) + EnvField (GPU clipmap)
    ElementalField&       elementalField()       { return elemField; }
    const ElementalField& elementalField() const { return elemField; }
    EnvField&             envField()             { return envMap; }
    const EnvField&       envField() const       { return envMap; }
    uint32_t              elementalFireLightCount() const { return uint32_t(elemLights.size()); }
    // Procedural waterfalls, plunge-pool mist emitters & wet spray zone.
    void setStreams(std::shared_ptr<WaterfallStream> s); // after setWaterMap()
    const WaterfallStream& streams() const { return *streamSys; }
    // Between the solver and the baked falls, once a frame.
    void exchangeFalls();
    WaterfallSystem&       waterfalls()       { return waterfallSys; }
    const WaterfallSystem& waterfalls() const { return waterfallSys; }
    // Stage 2: Rivers, mountain streams & progressive 2.5D GPU flow solver.
    RiverSystem&           rivers()           { return riverSys; }
    const RiverSystem&     rivers() const     { return riverSys; }
    // Whether the solver's water takes the place of the sheets near the camera in this world.
    bool                   simulatesWater() const { return flowing; }
    // Shallow water around the camera on the bed of the water map.
    WaterSolver&           waterSolver()       { return solver; }
    const WaterSolver&     waterSolver() const { return solver; }
    // Rings and splashes of rain (0..1) on the water near the camera.
    void                   updateWaterRain(const Tempest::Vec3& camera, uint64_t tickCount, float strength);
    // Drops and foam of a frame: where things and characters fall into the water, then of those who wade.
    void                   splashWater(std::span<const WaterImpact> falls, std::span<const WaterImpact> steps);
    // One drop off a wet character.
    void                   dripWater(const Tempest::Vec3& at);
    // The rivers beyond the solver's window.
    FarRiver&              farRiver()          { return farRivers; }
    const FarRiver&        farRiver() const    { return farRivers; }
    void                   setRiverActors(const RiverFlow::ActorInput* actors, size_t count) {
      riverSys.setActors(actors, count);
      std::array<GrassBend::ActorInput, GrassBend::MaxActors> gActors;
      const size_t gn = std::min(count, gActors.size());
      for(size_t i = 0; i < gn; ++i) {
        gActors[i].id       = actors[i].id;
        gActors[i].x        = actors[i].pos.x;
        gActors[i].y        = actors[i].pos.y;
        gActors[i].z        = actors[i].pos.z;
        gActors[i].radiusCm = Grass::BendRadiusCm;
        }
      grassBend.setActors(gActors.data(), gn);
      }
    const DrawClusters& clusters() const;
    const DrawBuckets&  drawBuckets() const;

  private:
    void setWaterOptics(); // from the content of the world and its water map
    std::pair<Tempest::Vec3, Tempest::Vec3> aabb;
    SceneGlobals  sGlobal;
    VsmSunGrid::Anchor vsmSunAnchor;
    Sky           gSky;
    LightGroup    gLights;
    HouseLamps    houses;
    std::vector<WorldDecalData::Decal> decals;
    std::shared_ptr<const WaterMap> water;
    WaterShore         shore;
    ElementalField     elemField;
    EnvField           envMap;
    uint64_t           elemLastTick = 0u;
    std::vector<LightGroup::Light> elemLights;
    // the lists of one tick, here only to keep their memory
    std::vector<ElementalField::VfxEvent>  elemVfx;
    std::vector<ElementalField::FireLight> elemFires;
    LandscapeSeamField landscapeSeams;
    WaterfallSystem    waterfallSys;
    std::vector<WetZones::Zone> wetZones;
    std::shared_ptr<WaterfallStream> streamSys = std::make_shared<WaterfallStream>();
    RiverSystem        riverSys;
    bool                                flowing = false;
    WaterSolver        solver;
    FarRiver           farRivers;
    WaterRain          rain;
    WaterDebris        debris;
    GrassBendField     grassBend;
    VisualObjects      visuals;

    MeshObjects   objGroup;
    AquaticField  aquatic; // declared after objGroup so spawned MeshObjects::Mesh destroy before objGroup
    ForestField   forest;  // declared after objGroup so spawned MeshObjects::Mesh destroy before objGroup
    PfxObjects    pfxGroup;
    std::unique_ptr<Landscape> land;
    std::unique_ptr<Landscape> ocean;
    std::unique_ptr<LandscapePages>         staticPages;
    std::vector<std::unique_ptr<Landscape>> staticLandChunks;
    std::unique_ptr<Landscape> originalCloth;
    std::filesystem::path       worldContent; // of the content's world: the ground it gives to the grass
    std::unique_ptr<GrassField> grass; // before `streaming`: the packing gives it the chunks
    std::unique_ptr<HairRenderer> hair;
    std::unique_ptr<ClothGpu>     clothGpu;
    std::unique_ptr<GpuParticles> gpuPfx;
    struct LandscapeStreaming;
    std::unique_ptr<LandscapeStreaming> streaming;
    struct Neighbour;
    std::vector<std::unique_ptr<Neighbour>> neighbours;
    struct VisualStreaming;
    std::shared_ptr<VisualStreaming> visualStreaming;

    bool needToUpdateCmd(uint8_t frameId) const;
    void invalidateCmd();

  friend class LightGroup::Light;
  friend class PfxEmitter;
  friend class TrlObjects;
  friend struct MeshGltfTest;
  };
